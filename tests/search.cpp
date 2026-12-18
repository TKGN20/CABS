#include "maintenance.hpp"
using namespace cabs_index;

#define check(pass)                                                                                \
    do {                                                                                           \
        if (!(pass))                                                                               \
            throw std::runtime_error(#pass);                                                       \
    } while (0)
int main() {
    omp_set_num_threads(2);
    Collection d(2);
    for (int j = 0; j < 8; ++j)
        d.append({{j / 4}, {1.f}});
    Options o;
    o.kmax = 2;
    o.ell = 4;
    Collection six(2);
    for (int j = 0; j < 6; ++j)
        six.append({{j / 3}, {1.f}});
    Index equal(six, o);
    build(equal, 6, 1);
    check(equal.B == 2 && equal.partition.clusters.size() == 1);
    Index idx(d, o);
    build(idx, 8, 2);
    check(idx.B == 2 && idx.partition.clusters.size() == 2);
    for (auto &c : idx.partition.clusters)
        check(c.m == 1 && c.floor == 1 && expected(idx, c, d.active_ids()) == 1.5);
    Trace t;
    auto a = search(idx, d.row(0), 0, 2, t);
    check(t.stopped && t.visited == 1 && a[0].id == 0 && a[1].id == 1);
    OwnedRow q{{0, 1}, {1.f, 1.f}};
    // Ensure a collision in each local table for the two-dimensional query.
    auto qs = idx.expansion.encode(q.row(), 1, true);
    for (int i = 0; i < 2; ++i) {
        auto &table = idx.tables[i][0];
        for (uint64_t seed = 1; idx.probe(i, qs).empty() && seed < 100; ++seed) {
            table = Table{};
            table.seed = seed;
            table.build(idx.partition.clusters[i].ids, idx.sketches);
        }
    }
    auto b = search(idx, q.row(), 1, 3, t);
    check(!t.fallback && t.visited == 2 && t.verified == 4 && b[2].id == 4);
    auto c = search(idx, q.row(), 1, 5, t);
    check(t.fallback && t.verified == 8 && c[4].id == 4);
    auto ids = d.active_ids();
    check(target(d, ids, 0, 2) == 2);
    idx.sketches.sets = {{0, 1}, {0, 1}, {0}, {0, 1}, {2}, {3}, {4}, {5}};
    check(limit(idx, ids, {0}) == 3);
    check(threshold(idx, ids, {0, 4}) == 0.25);
    check(sample(ids, 3, 12) == sample(ids, 3, 12));
    Cluster cluster;
    cluster.ids = {0, 2};
    cluster.m = 2;
    check(expected(idx, cluster, {0}) == 0.75);
    bool rejected = false;
    try {
        Index other(d, o);
        build(other, 8, 1);
    } catch (const std::runtime_error &e) {
        rejected = std::string(e.what()).find("no feasible") != std::string::npos;
    }
    check(rejected);
    // IV-A, Fig. 1. The total length remains d*ell.
    Expansion encoding;
    encoding.allocate({5, 4, 3, 2, 1, 1}, 5, 3);
    check(encoding.lengths == IDs({2, 2, 3, 3, 4, 4}));
    check(Index::hash_count(.5, .1) == 4 && Index::hash_count(.6, .1) == 3 &&
          Index::hash_count(.7, .1) == 2);
    check(Index::hash_count(1, .1) == 1);
    // IV-F. Local changes leave the routing centers and table counts fixed.
    MutableIndex live(d, o, 8, 2);
    auto mu = live.index().partition.clusters[0].mu;
    size_t B = live.index().B;
    auto old = live.insert({{0, 1}, {1, 1}});
    auto home = live.index().partition.primary[old];
    check(live.index().partition.clusters[home].norm_bound >= std::sqrt(2.0));
    check(live.index().partition.clusters[home].cover >= std::acos(1 / std::sqrt(2.0)) - 1e-10);
    auto fresh = live.update(old, {{1}, {1}});
    check(!d.records[old].active && d.records[fresh].active);
    bool invalid = false;
    try {
        live.update(fresh, {{1}, {2}});
    } catch (const std::invalid_argument &) {
        invalid = true;
    }
    check(invalid && d.records[fresh].active);
    live.erase(fresh);
    check(live.index().partition.clusters[0].mu == mu && live.index().B == B);
    live.refresh();
    for (auto &group : live.index().tables)
        for (auto &table : group)
            for (Id id : table.ids)
                check(d.records[id].active);
    auto fallback = search(live.index(), Row{}, 0, 2, t);
    check(t.fallback && t.verified == 8 && fallback[0].id == 0);
    // Small randomized queries check that stopping preserves the same top k.
    std::mt19937 rng(123);
    for (int n = 0; n < 50; ++n) {
        OwnedRow row{{0, 1}, {float(rng() % 10), float(rng() % 10)}};
        auto fast = search(live.index(), row.row(), n, 2, t);
        auto slow = search(live.index(), row.row(), n, 2, t, false);
        for (int j = 0; j < 2; ++j) {
            check(fast[j].id == slow[j].id && fast[j].score == slow[j].score);
            check(fast[j].score == dot(row.row(), d.row(fast[j].id)));
        }
    }
}
