#pragma once
#include "cabs/clustering/spherical_partition.hpp"
namespace cabs_index {

inline Slot signature(const std::vector<Slot> &sketch, uint64_t seed) {
    Slot winner = null_slot;
    uint64_t best = UINT64_MAX;
    for (Slot slot : sketch) {
        uint64_t rank = mix(uint64_t(slot) ^ seed);
        if (winner == null_slot || rank < best) {
            best = rank;
            winner = slot;
        }
    }
    return winner;
}
struct Table {
    uint64_t seed = 0;
    std::vector<Slot> keys;
    std::vector<uint32_t> offsets;
    std::vector<Id> ids;
    std::unordered_map<Slot, std::vector<Id>> additions;
    void build(const std::vector<Id> &members, const Sketches &sketches) {
        // Order only occupied buckets. The same signature is used at query time.
        std::vector<std::pair<Slot, Id>> entries;
        entries.reserve(members.size());
        for (Id id : members) {
            Slot key = signature(sketches.sets[id], seed);
            if (key != null_slot)
                entries.emplace_back(key, id);
        }
        std::sort(entries.begin(), entries.end());
        keys.clear();
        offsets.clear();
        ids.clear();
        additions.clear();
        ids.reserve(entries.size());
        for (auto [key, id] : entries) {
            if (keys.empty() || keys.back() != key) {
                keys.push_back(key);
                offsets.push_back(ids.size());
            }
            ids.push_back(id);
        }
        offsets.push_back(ids.size());
    }
    template <class F> void visit(Slot key, F f) const {
        if (key == null_slot)
            return;
        auto it = std::lower_bound(keys.begin(), keys.end(), key);
        if (it != keys.end() && *it == key) {
            size_t p = it - keys.begin();
            for (size_t j = offsets[p]; j < offsets[p + 1]; ++j)
                f(ids[j]);
        }
        auto a = additions.find(key);
        if (a != additions.end())
            for (Id id : a->second)
                f(id);
    }
    uint64_t bytes() const {
        return keys.capacity() * 4 + offsets.capacity() * 4 + ids.capacity() * 4;
    }
};

} // namespace cabs_index
