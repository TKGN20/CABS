#pragma once
#include "cabs.hpp"
#include <memory>

namespace cabs_index {

// Section IV-F. Collection owns inserted rows. The source CSR must outlive it.
class MutableIndex {
    Collection &data;
    Options opts;
    size_t samples;
    int maxK;
    std::unique_ptr<Index> current;

  public:
    MutableIndex(Collection &d, Options options, size_t count, int cap)
        : data(d), opts(options), samples(count), maxK(cap) {
        refresh();
    }

    const Index &index() const { return *current; }

    Id insert(OwnedRow value) {
        auto &idx = *current;
        for (float v : value.values)
            if (v > idx.expansion.scale)
                throw std::invalid_argument(
                    "coordinate exceeds current SOS scale; rebuild with new data");
        Id id = data.append(std::move(value));
        try {
            auto &p = idx.partition;
            Row x = data.row(id);
            auto order = p.order(x);
            int primary = order.front(), secondary = -1;
            auto distance = [&](int i) {
                return angle(dense_dot(x, p.clusters[i].mu) / data.records[id].length);
            };
            if (opts.spillover && order.size() > 1 &&
                distance(order[1]) <= p.clusters[order[1]].radius)
                secondary = order[1];
            p.primary.resize(id + 1, -1);
            p.secondary.resize(id + 1, -1);
            p.primary[id] = primary;
            p.secondary[id] = secondary;
            auto sketch = idx.expansion.encode(x, id);
            idx.cardinal.resize(id + 1);
            idx.cardinal[id] = sketch.size();
            for (int i : {primary, secondary})
                if (i >= 0) {
                    auto &c = p.clusters[i];
                    c.ids.push_back(id);
                    c.norm_bound = std::max(c.norm_bound, outward(data.records[id].length));
                    c.cover = std::max(c.cover, outward(distance(i)));
                    if (!sketch.empty())
                        for (auto &t : idx.tables[i])
                            t.additions[signature(sketch, t.seed)].push_back(id);
                }
            return id;
        } catch (...) {
            data.erase(id);
            throw;
        }
    }
    void erase(Id id) { data.erase(id); }
    Id update(Id old, OwnedRow row) {
        if (!data.records.at(old).active)
            throw std::invalid_argument("inactive row");
        Id fresh = insert(std::move(row));
        erase(old);
        return fresh;
    }
    void refresh() {
        auto next = std::make_unique<Index>(data, opts);
        build(*next, samples, maxK);
        next->sketches = Sketches{};
        current.swap(next);
        for (auto &x : data.records)
            if (!x.active)
                x.owned = OwnedRow{};
    }
};

inline OwnedRow read_vector(std::istringstream &input) {
    OwnedRow v;
    std::string token;
    while (input >> token) {
        auto split = token.find(':');
        if (split == std::string::npos)
            throw std::invalid_argument("expected column:value");
        size_t n = 0;
        int col = std::stoi(token, &n);
        if (n != split)
            throw std::invalid_argument("invalid column");
        float value = std::stof(token.substr(split + 1), &n);
        if (n + split + 1 != token.size())
            throw std::invalid_argument("invalid value");
        v.ix.push_back(col);
        v.values.push_back(value);
    }
    return v;
}

inline void replay(MutableIndex &idx, std::istream &stream) {
    std::string line;
    size_t line_no = 0;
    while (std::getline(stream, line)) {
        ++line_no;
        std::istringstream input(line);
        std::string op, extra;
        if (!(input >> op) || op.front() == '#')
            continue;
        try {
            Id id = 0;
            if ((op == "delete" || op == "update") && !(input >> id))
                throw std::invalid_argument("missing row");
            if ((op == "delete" || op == "refresh") && (input >> extra))
                throw std::invalid_argument("extra fields");
            if (op == "insert")
                id = idx.insert(read_vector(input));
            else if (op == "update")
                id = idx.update(id, read_vector(input));
            else if (op == "delete")
                idx.erase(id);
            else if (op == "refresh")
                idx.refresh();
            else
                throw std::invalid_argument("unknown operation");
            std::cerr << op;
            if (op != "refresh")
                std::cerr << " row=" << id;
            std::cerr << '\n';
        } catch (const std::exception &e) {
            throw std::runtime_error("operation line " + std::to_string(line_no) + ": " + e.what());
        }
    }
    if (stream.bad())
        throw std::runtime_error("operations read failed");
}
} // namespace cabs_index
