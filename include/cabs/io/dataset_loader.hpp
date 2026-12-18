#pragma once
#include "cabs/common.hpp"
namespace cabs_index {

struct CSR {
    uint64_t n, d, nnz;
    std::vector<uint64_t> ptr;
    std::vector<int32_t> ix;
    std::vector<float> val;
    explicit CSR(const std::filesystem::path &path) {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file || file.tellg() < 32)
            throw std::runtime_error("Missing or truncated CSR input");
        uint64_t bytes = file.tellg();
        file.seekg(0);
        auto read = [&](auto *p, size_t count) {
            if (count && !file.read(reinterpret_cast<char *>(p), count * sizeof(*p)))
                throw std::runtime_error("Truncated CSR payload");
        };
        read(&n, 1);
        read(&d, 1);
        read(&nnz, 1);
        if (n == 0 || n >= null_slot || d == 0 || d > INT32_MAX || n > (bytes - 32) / 8 ||
            nnz > (bytes - 32) / 8)
            throw std::runtime_error("Unsupported CSR dimensions");
        if (bytes != 32 + 8 * n + 8 * nnz)
            throw std::runtime_error("CSR size does not match header");
        ptr.resize(n + 1);
        ix.resize(nnz);
        val.resize(nnz);
        read(ptr.data(), n + 1);
        read(ix.data(), nnz);
        read(val.data(), nnz);
        if (ptr[0] != 0 || ptr[n] != nnz)
            throw std::runtime_error("Bad CSR pointers");
        for (uint64_t i = 0; i < n; ++i) {
            if (ptr[i] > ptr[i + 1] || ptr[i + 1] > nnz)
                throw std::runtime_error("Nonmonotone CSR pointers");
            int32_t prev = -1;
            for (uint64_t j = ptr[i]; j < ptr[i + 1]; ++j) {
                if (ix[j] <= prev || uint64_t(ix[j]) >= d || !std::isfinite(val[j]) || val[j] < 0)
                    throw std::runtime_error(
                        "CSR requires sorted unique coordinates and finite nonnegative values");
                prev = ix[j];
            }
        }
    }
    Row row(Id i) const {
        if (i >= n)
            throw std::out_of_range("Invalid row");
        if (ptr[i] == ptr[i + 1])
            return {};
        return {ix.data() + ptr[i], val.data() + ptr[i], size_t(ptr[i + 1] - ptr[i])};
    }
};
struct OwnedRow {
    std::vector<int32_t> ix;
    std::vector<float> values;
    Row row() const { return {ix.data(), values.data(), ix.size()}; }
};
struct Record {
    Row original;
    OwnedRow owned;
    bool owning = false, active = true;
    double length = 0;
};
struct Collection {
    uint32_t dim;
    std::vector<Record> records;
    std::vector<uint64_t> df;
    size_t active = 0;
    explicit Collection(uint32_t d) : dim(d), df(d, 0) {}
    Collection(const CSR &data, size_t limit = 0) : Collection(data.d) {
        size_t n = limit ? std::min<uint64_t>(limit, data.n) : data.n;
        records.reserve(n);
        for (size_t i = 0; i < n; ++i) {
            Row x = data.row(i);
            if (norm(x) == 0)
                throw std::runtime_error("Data vector is zero");
            records.push_back({x, {}, false, true, norm(x)});
            ++active;
            for (size_t p = 0; p < x.size; ++p)
                if (x.values[p] > 0)
                    ++df[x.indices[p]];
        }
    }
    Row row(Id i) const {
        auto &r = records.at(i);
        return r.owning ? r.owned.row() : r.original;
    }
    std::vector<Id> active_ids() const {
        std::vector<Id> ids;
        for (Id i = 0; i < records.size(); ++i)
            if (records[i].active)
                ids.push_back(i);
        return ids;
    }
    Id append(OwnedRow x) {
        if (records.size() >= null_slot || x.ix.size() != x.values.size() || x.ix.empty())
            throw std::runtime_error("Invalid inserted row");
        int32_t prev = -1;
        for (size_t p = 0; p < x.ix.size(); ++p) {
            if (x.ix[p] <= prev || x.ix[p] < 0 || uint32_t(x.ix[p]) >= dim ||
                !std::isfinite(x.values[p]) || x.values[p] < 0)
                throw std::runtime_error("Invalid inserted coordinates");
            prev = x.ix[p];
        }
        if (norm(x.row()) == 0)
            throw std::runtime_error("Cannot insert zero vector");
        Record r;
        r.owned = std::move(x);
        r.owning = true;
        r.length = norm(r.owned.row());
        Id id = records.size();
        records.push_back(std::move(r));
        ++active;
        Row v = row(id);
        for (size_t p = 0; p < v.size; ++p)
            if (v.values[p] > 0)
                ++df[v.indices[p]];
        return id;
    }
    void erase(Id id) {
        auto &r = records.at(id);
        if (!r.active)
            throw std::runtime_error("Identifier already inactive");
        Row v = row(id);
        for (size_t p = 0; p < v.size; ++p)
            if (v.values[p] > 0)
                --df[v.indices[p]];
        r.active = false;
        --active;
    }
};

} // namespace cabs_index
