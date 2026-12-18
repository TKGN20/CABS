#include "maintenance.hpp"
#include <iomanip>
using namespace cabs_index;

static uint64_t index_bytes(const Index &idx) {
    uint64_t n = sizeof(Index);
    auto bytes = [](const auto &x) { return x.capacity() * sizeof(x[0]); };
    n += bytes(idx.cardinal) + bytes(idx.expansion.offset) + bytes(idx.expansion.lengths);
    const auto &p = idx.partition;
    n += bytes(p.primary) + bytes(p.secondary) + bytes(p.clusters) + bytes(idx.tables);
    for (size_t i = 0; i < p.clusters.size(); ++i) {
        n += bytes(p.clusters[i].ids) + bytes(p.clusters[i].mu) + bytes(idx.tables[i]);
        for (const auto &t : idx.tables[i]) {
            n += t.bytes();
            for (auto &pair : t.additions)
                n += sizeof(pair) + bytes(pair.second);
        }
    }
    return n;
}
int main(int argc, char **argv) try {
    const char *help = "cabs BASE.csr QUERIES.csr [k k_max samples maxK ell delta_h seed]\n"
                       "  [--variant full|no-idf|no-spillover|shared-m|global]\n"
                       "  [--operations PATH] [--evaluate] [--limit N] [--metrics PATH]\n";
    if (argc == 2 && std::string(argv[1]) == "--help") {
        std::cout << help;
        return 0;
    }
    if (argc < 3)
        throw std::invalid_argument(help);
    auto integer = [](std::string s) {
        size_t n;
        int x = std::stoi(s, &n);
        if (n != s.size() || x < 1)
            throw std::invalid_argument("expected positive integer");
        return x;
    };
    int pos = 3;
    auto arg = [&](std::string def) {
        return pos < argc && std::string(argv[pos]).find("--") != 0 ? std::string(argv[pos++])
                                                                    : def;
    };
    size_t k = integer(arg("50"));
    Options o;
    o.kmax = integer(arg("100"));
    int samples = integer(arg("16")), maxK = integer(arg("64"));
    o.ell = integer(arg("24"));
    std::string delta = arg("");
    o.seed = integer(arg("20261007"));
    std::string variant = "full", ops, metrics;
    bool evaluate = false;
    size_t count = SIZE_MAX;
    while (pos < argc) {
        std::string name = argv[pos++];
        if (name == "--evaluate") {
            evaluate = true;
            continue;
        }
        auto value = arg("");
        if (value.empty())
            throw std::invalid_argument(help);
        if (name == "--operations")
            ops = value;
        else if (name == "--variant")
            variant = value;
        else if (name == "--limit")
            count = integer(value);
        else if (name == "--metrics")
            metrics = value;
        else
            throw std::invalid_argument(help);
    }
    if (variant == "no-idf")
        o.allocation = "uniform";
    else if (variant == "no-spillover")
        o.spillover = false;
    else if (variant == "shared-m")
        o.local = false;
    else if (variant == "global")
        o.partitioned = false;
    else if (variant != "full")
        throw std::invalid_argument(help);
    if (!metrics.empty() && std::filesystem::exists(metrics))
        throw std::runtime_error("metrics destination already exists");
    CSR base(argv[1]);
    Collection data(base);
    o.delta_h = data.active <= 1000000 ? .2 : .1;
    if (!delta.empty()) {
        size_t n;
        o.delta_h = std::stod(delta, &n);
        if (n != delta.size() || !(o.delta_h > 0 && o.delta_h < 1))
            throw std::invalid_argument("invalid delta_h");
    }
    omp_set_num_threads(o.threads);
    double start = seconds();
    MutableIndex engine(data, o, samples, maxK);
    double it = seconds() - start;
    if (!ops.empty()) {
        std::ifstream events(ops);
        if (!events)
            throw std::runtime_error("cannot open operations file");
        replay(engine, events);
    }
    const auto &idx = engine.index();
    CSR queries(argv[2]);
    if (queries.d != base.d || k > data.active)
        throw std::invalid_argument("dimension mismatch or k exceeds active rows");
    count = std::min(count, size_t(queries.n));
    omp_set_num_threads(1);
    double elapsed = 0, recall = 0;
    size_t stopped = 0, fallback = 0;
    std::cout << "query,rank,document,score,visited,verified,stopped,fallback\n"
              << std::setprecision(17);
    for (Id q = 0; q < count; ++q) {
        Trace trace;
        auto row = queries.row(q);
        auto t = seconds();
        auto out = search(idx, row, q, k, trace);
        elapsed += seconds() - t;
        stopped += trace.stopped;
        fallback += trace.fallback;
        if (evaluate) {
            auto gt = exact(data, row, k);
            std::unordered_set<Id> truth;
            for (auto h : gt)
                truth.insert(h.id);
            for (auto h : out)
                recall += truth.count(h.id);
        }
        for (size_t j = 0; j < out.size(); ++j)
            std::cout << q << ',' << j + 1 << ',' << out[j].id << ',' << out[j].score << ','
                      << trace.visited << ',' << trace.verified << ',' << trace.stopped << ','
                      << trace.fallback << '\n';
    }
    if (!std::cout.flush())
        throw std::runtime_error("output write failed");
    std::ostringstream report;
    report << std::setprecision(12) << "{\"variant\":\"" << variant << "\",\"k\":" << k
           << ",\"k_max\":" << o.kmax << ",\"samples\":" << samples << ",\"maxK\":" << maxK
           << ",\"ell\":" << o.ell << ",\"delta_h\":" << o.delta_h << ",\"seed\":" << o.seed
           << ",\"active\":" << data.active << ",\"queries\":" << count
           << ",\"K\":" << idx.tables.size() << ",\"B\":" << idx.B << ",\"m\":[";
    for (size_t i = 0; i < idx.tables.size(); ++i)
        report << (i ? "," : "") << idx.tables[i].size();
    report << "],\"stopped\":" << stopped << ",\"fallback\":" << fallback
           << ",\"IT_seconds\":" << it << ",\"IS_GB\":" << index_bytes(idx) / 1e9
           << ",\"QPS\":" << count / std::max(elapsed, 1e-12) << ",\"Recall@" << k << "\":";
    if (evaluate)
        report << recall / (double(count) * k);
    else
        report << "null";
    report << "}\n";
    std::cerr << report.str();
    if (!metrics.empty()) {
        if (std::filesystem::exists(metrics))
            throw std::runtime_error("metrics destination already exists");
        std::ofstream file(metrics);
        if (!(file << report.str()).flush())
            throw std::runtime_error("metrics write failed");
    }
    return 0;
} catch (const std::exception &e) {
    std::cerr << "cabs: " << e.what() << '\n';
    return 1;
}
