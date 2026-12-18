#pragma once
#include "cabs/minhash/local_index.hpp"

namespace cabs_index {
struct Options {
    int ell = 24, kmax = 100, iterations = 15, threads = 4;
    double delta_h = .2, max_index_gib = 7;
    uint64_t seed = 20261007;
    std::string allocation = "idf";
    bool spillover = true, partitioned = true, local = true;
};
struct CandidateLog {
    int K;
    double floor = 0, estimated_gib = 0;
    uint32_t min_m = 0, max_m = 0;
    uint64_t memberships = 0;
};
class Index {
  public:
    Collection &data;
    Options opts;
    Expansion expansion;
    Sketches sketches;
    Partition partition;
    std::vector<std::vector<Table>> tables;
    std::vector<uint32_t> cardinal;
    size_t B = 0;

    Index(Collection &d, Options o) : data(d), opts(std::move(o)) {}
    template <class F>
    void visit_matches(int cluster, const std::vector<Slot> &q, F on_match) const {
        for (const auto &table : tables[cluster])
            table.visit(signature(q, table.seed), [&](Id id) {
                if (data.records[id].active)
                    on_match(id);
            });
    }
    std::unordered_map<Id, uint32_t> probe(int cluster, const std::vector<Slot> &q) const {
        std::unordered_map<Id, uint32_t> counts;
        visit_matches(cluster, q, [&](Id id) { ++counts[id]; });
        return counts;
    }
    static uint32_t hash_count(double floor, double delta) {
        if (!(delta > 0 && delta < 1))
            throw std::runtime_error("delta_h must lie in (0,1)");
        if (!(floor > 0 && floor <= 1))
            throw std::invalid_argument("expected a positive Jaccard threshold at most one");
        if (floor == 1)
            return 1;
        double m = std::ceil(std::log(delta) / std::log1p(-floor));
        if (m > UINT32_MAX || !std::isfinite(m))
            throw std::runtime_error("Unrepresentable hash count");
        return std::max<uint32_t>(1, m);
    }
    CandidateLog estimate() const {
        CandidateLog l;
        l.K = partition.clusters.size();
        l.min_m = UINT32_MAX;
        uint64_t bytes = sketches.bytes();
        for (auto &c : partition.clusters) {
            l.memberships += c.ids.size();
            l.min_m = std::min(l.min_m, c.m);
            l.max_m = std::max(l.max_m, c.m);
            if (c.floor > 0)
                l.floor = l.floor ? std::min(l.floor, c.floor) : c.floor;

            bytes += uint64_t(c.m) *
                     (uint64_t(c.ids.size()) * 4 +
                      uint64_t(std::min<size_t>(c.ids.size(), expansion.offset.back())) * 16 +
                      sizeof(Table));
            bytes += c.mu.capacity() * 8 + c.ids.capacity() * 4;
        }
        size_t largest = 0;
        for (const auto &c : partition.clusters)
            largest = std::max(largest, c.ids.size());
        bytes += uint64_t(opts.threads) * largest * sizeof(std::pair<Slot, Id>);
        l.estimated_gib = double(bytes) / (1ULL << 30);
        return l;
    }
    void build_tables(uint64_t domain) {
        auto l = estimate();
        if (l.estimated_gib > opts.max_index_gib)
            throw std::runtime_error(
                "Resource guard: K=" + std::to_string(l.K) + ", m_max=" + std::to_string(l.max_m) +
                ", conservative build bound=" + std::to_string(l.estimated_gib) +
                " GiB exceeds the memory guard; configuration NOT capped or skipped");
        tables.clear();
        tables.resize(partition.clusters.size());
        for (size_t c = 0; c < tables.size(); ++c) {
            auto &cl = partition.clusters[c];
            tables[c].resize(cl.m);
#pragma omp parallel for schedule(dynamic, 1) num_threads(opts.threads)
            for (uint32_t t = 0; t < cl.m; ++t) {
                auto &table = tables[c][t];
                table.seed = derive(opts.seed, derive(domain, c), t);
                table.build(cl.ids, sketches);
            }
        }
    }
};
} // namespace cabs_index

namespace cabs_index {
using IDs = std::vector<Id>;
using Hits = std::vector<Hit>;

inline IDs sample(const IDs &ids, size_t count, uint64_t seed) {
    IDs out;
    std::mt19937_64 rng(seed);
    std::sample(ids.begin(), ids.end(), std::back_inserter(out), std::min(count, ids.size()), rng);
    return out;
}

inline Id target(const Collection &data, const IDs &ids, Id q, size_t rank) {
    Hits hits;
    hits.reserve(ids.size());
    std::vector<double> dense(data.dim);
    Row row = data.row(q);
    for (size_t j = 0; j < row.size; ++j)
        dense[row.indices[j]] = row.values[j];
    for (Id x : ids)
        if (x != q)
            hits.push_back({x, dense_dot(data.row(x), dense)});
    if (!rank || hits.size() < rank)
        throw std::invalid_argument("rank unavailable");
    auto it = hits.begin() + (rank - 1);
    std::nth_element(hits.begin(), it, hits.end(), better);
    return it->id;
}

// IV-E uses actual overlaps of the cached data encodings.
inline size_t limit(const Index &idx, const IDs &ids, const IDs &samples) {
    size_t B = idx.opts.kmax;
    const auto &sets = idx.sketches.sets;
    std::vector<unsigned char> mask(idx.expansion.offset.empty() ? 0 : idx.expansion.offset.back());
    for (Id q : samples) {
        Id t = target(idx.data, ids, q, idx.opts.kmax);
        size_t score = overlap(sets[q], sets[t]);
        if (!score)
            continue;
        if (!mask.empty())
            for (Slot pos : sets[q])
                mask[pos] = 1;
        size_t rank = 1;
        for (Id x : ids)
            if (x != q) {
                size_t z = 0;
                if (mask.empty())
                    z = overlap(sets[q], sets[x]);
                else
                    for (Slot pos : sets[x])
                        z += mask[pos];
                if (z > score || (z == score && x < t))
                    ++rank;
            }
        B = std::max(B, rank);
        if (!mask.empty())
            for (Slot pos : sets[q])
                mask[pos] = 0;
    }
    return B;
}

// IV-C. Each sample contributes one pair, including zero similarity.
inline double threshold(const Index &idx, const IDs &ids, const IDs &local) {
    const auto &sets = idx.sketches.sets;
    double sum = 0;
    for (Id q : local) {
        Id x = target(idx.data, ids, q, idx.opts.kmax);
        sum += jaccard(sets[q], sets[x]);
    }
    return sum / local.size();
}

inline double expected(const Index &idx, const Cluster &c, const IDs &global) {
    const auto &sets = idx.sketches.sets;
    double sum = 0;
    for (Id q : global)
        for (Id x : c.ids)
            if (q != x) {
                double j = jaccard(sets[q], sets[x]);
                sum += j == 1 ? 1 : -std::expm1(c.m * std::log1p(-j));
            }
    return sum / global.size();
}

inline void build(Index &idx, size_t count, int maxK) {
    auto ids = idx.data.active_ids();
    auto &o = idx.opts;
    if (!count || maxK < 1 || o.kmax < 1 || ids.size() <= size_t(o.kmax))
        throw std::invalid_argument("need samples > 0, maxK > 0 and 1 <= k_max < n");
    if (!(o.delta_h > 0 && o.delta_h < 1))
        throw std::invalid_argument("invalid delta_h");
    if (o.threads < 1 || o.iterations < 1)
        throw std::invalid_argument("invalid build settings");

    auto &e = idx.expansion;
    e.seed = derive(o.seed, 0x454e434f4445ULL, 1);
    e.scale = 0;
    for (Id id : ids) {
        Row x = idx.data.row(id);
        for (size_t j = 0; j < x.size; ++j)
            e.scale = std::max(e.scale, double(x.values[j]));
    }
    e.allocate(idx.data.df, ids.size(), o.ell, o.allocation);
    idx.sketches.build(idx.data, e);
    idx.cardinal.resize(idx.data.records.size());
    for (Id id : ids)
        idx.cardinal[id] = idx.sketches.sets[id].size();
    IDs global = sample(ids, count, derive(o.seed, 1));
    idx.B = limit(idx, ids, global);
    std::cerr << "B=" << idx.B << " global_samples=" << global.size() << '\n';
    // Global samples stay fixed across partitions. Cache their intersections once.
    const size_t stride = idx.data.records.size();
    std::vector<uint32_t> cache;
    if (global.size() <= 64000000 / stride) {
        cache.resize(stride * global.size());
#pragma omp parallel for
        for (size_t j = 0; j < global.size(); ++j) {
            auto &sets = idx.sketches.sets;
            std::vector<unsigned char> mask(e.offset.back());
            for (auto pos : sets[global[j]])
                mask[pos] = 1;
            for (Id id : ids)
                if (id != global[j]) {
                    uint32_t z = 0;
                    for (auto pos : sets[id])
                        z += mask[pos];
                    cache[j * stride + id] = z;
                }
        }
    }
    auto mean_count = [&](const Cluster &c) {
        if (cache.empty())
            return expected(idx, c, global);
        double sum = 0;
        for (size_t j = 0; j < global.size(); ++j)
            for (Id id : c.ids) {
                auto z = cache[j * stride + id];
                if (!z)
                    continue;
                double sim = double(z) / (size_t(idx.cardinal[global[j]]) + idx.cardinal[id] - z);
                sum += sim == 1 ? 1 : -std::expm1(c.m * std::log1p(-sim));
            }
        return sum / global.size();
    };
    auto &p = idx.partition;
    for (int K = 1; K <= (o.partitioned ? maxK : 1) && size_t(K) <= ids.size(); ++K) {
        try {
            p.build(idx.data, K, derive(o.seed, 2, K), o.iterations, o.spillover);
        } catch (const EmptyCluster &) {
            std::cerr << "empty primary cluster at K=" << K << '\n';
            continue;
        }
        bool ok = true;
        std::vector<int> order(K);
        std::iota(order.begin(), order.end(), 0);
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
            return p.clusters[a].ids.size() > p.clusters[b].ids.size();
        });
        for (int i : order) {
            auto &c = p.clusters[i];
            std::cerr << "K=" << K << " cluster=" << i << " size=" << c.ids.size();
            if (c.ids.size() <= size_t(o.kmax)) {
                std::cerr << " rank unavailable\n";
                ok = false;
                break;
            }
            auto local = sample(c.ids, count, derive(derive(o.seed, 3, K), 4, i));
            c.floor = threshold(idx, c.ids, local);
            if (!(c.floor > 0)) {
                std::cerr << " zero mean Jaccard\n";
                ok = false;
                break;
            }
            c.m = Index::hash_count(c.floor, o.delta_h);
            std::cerr << " mean=" << c.floor << "\n";
            if (o.local && o.partitioned) {
                double avg = mean_count(c);
                if (avg > idx.B) {
                    std::cerr << "expected=" << avg << " exceeds B=" << idx.B << "\n";
                    ok = false;
                    break;
                }
            }
        }
        if (!ok)
            continue;
        if (!o.local) {
            uint32_t m = 1;
            for (auto &c : p.clusters)
                m = std::max(m, c.m);
            for (auto &c : p.clusters)
                c.m = m;
        }
        if (!o.local)
            for (auto &c : p.clusters) {
                double avg = mean_count(c);
                std::cerr << " J=" << c.floor << " m=" << c.m << " expected=" << avg << '\n';
                if (o.partitioned && avg > idx.B) {
                    ok = false;
                    break;
                }
            }
        if (ok) {
            cache = std::vector<uint32_t>();
            idx.build_tables(derive(o.seed, 5, K));
            std::cerr << "selected K=" << K << '\n';
            return;
        }
    }
    throw std::runtime_error("no feasible K in requested range");
}

struct Trace {
    size_t visited = 0, verified = 0;
    bool fallback = false, stopped = false;
};

// IV-D. Rank independently per cluster before deduplicating exact scores.
inline Hits search(const Index &idx, Row q, Id nonce, size_t k, Trace &trace, bool stop = true) {
    if (!k || k > idx.data.active)
        throw std::invalid_argument("invalid k");
    trace = {};
    auto qs = idx.expansion.encode(q, nonce, true);
    auto order = idx.partition.order(q);
    // The next suffix contains exactly the unvisited clusters in Eq. (5).
    std::vector<double> suffix(order.size() + 1, -INFINITY);
    for (size_t j = order.size(); j-- > 0;)
        suffix[j] = std::max(suffix[j + 1], idx.partition.upper(q, order[j]));
    std::vector<uint32_t> counts(idx.data.records.size());
    std::vector<bool> verified(idx.data.records.size());
    std::vector<double> dense(idx.data.dim);
    for (size_t p = 0; p < q.size; ++p)
        dense[q.indices[p]] = q.values[p];
    Hits local, top;
    auto verify = [&](Id id) {
        if (verified[id])
            return;
        verified[id] = true;
        ++trace.verified;
        Hit hit{id, dense_dot(idx.data.row(id), dense)};
        if (top.size() == k) {
            if (!better(hit, top.front()))
                return;
            std::pop_heap(top.begin(), top.end(), better);
            top.pop_back();
        }
        top.push_back(hit);
        std::push_heap(top.begin(), top.end(), better);
    };
    for (size_t j = 0; !qs.empty() && j < order.size(); ++j) {
        ++trace.visited;
        int i = order[j];
        local.clear();
        idx.visit_matches(i, qs, [&](Id id) {
            if (!counts[id]++)
                local.push_back({id, 0});
        });
        size_t n = std::min(idx.B, local.size());
        for (auto &hit : local) {
            if (n < local.size()) {
                double J = double(counts[hit.id]) / idx.partition.clusters[i].m;
                hit.score = J / (1 + J) * (qs.size() + idx.cardinal[hit.id]);
            }
            counts[hit.id] = 0;
        }
        if (n < local.size())
            std::nth_element(local.begin(), local.begin() + n, local.end(), better);
        for (size_t h = 0; h < n; ++h)
            verify(local[h].id);
        if (stop && j + 1 < order.size() && top.size() == k &&
            suffix[j + 1] < top.front().score) {
            trace.stopped = true;
            break;
        }
    }
    if (trace.verified < k) {
        trace.fallback = true;
        for (Id id : idx.data.active_ids())
            verify(id);
    }
    std::sort_heap(top.begin(), top.end(), better);
    return top;
}
} // namespace cabs_index
