// The objects of acceleration structures (gpu.h, "Rays"), shared by the backends: Vulkan's handle over a range of a
// buffer, Metal's over a range of a heap. Neither has memory of its own, and making one costs the driver, so a backend
// keeps those it made, by range, until their memory is freed (whatever slots and products it served meanwhile): a frame
// whose structures lie where an earlier one's lay makes none. A list holds the ones it names until its submission has
// ended.
#pragma once

#include "core.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

namespace palladion::gpu::detail {

struct StructureKey {
    uint64_t offset = 0, bytes = 0;
    bool top = false;
    auto operator<=>(const StructureKey&) const = default;
};

inline bool samePlace(const StructureView& x, const StructureView& y) {
    return x.slot.buffer == y.slot.buffer && x.slot.offset + x.offset == y.slot.offset + y.offset && x.bytes == y.bytes;
}

// One buffer's, under its backend's lock.
template <class Object>
struct BufferStructures {
    struct Entry {
        std::shared_ptr<Object> s;
        uint64_t used = 0;  // larger: named later
    };
    std::map<StructureKey, Entry> of;
    size_t sweepAt = 256;
    // Lets go of every structure whose memory a later one took, into `gone`: what sizes that keep changing would pile up.
    // One that may still be asked, or named by a kept top-level structure, has no later one over it.
    void sweep(std::vector<std::shared_ptr<Object>>& gone) {
        std::vector<std::pair<uint64_t, StructureKey>> late;
        for (const auto& [k, e] : of) late.push_back({e.used, k});
        std::sort(late.rbegin(), late.rend());
        std::map<uint64_t, uint64_t> taken;  // disjoint ranges, first byte to past the last
        for (const auto& [used, k] : late) {
            uint64_t a = k.offset, b = k.offset + k.bytes;
            auto it = taken.upper_bound(a);
            if (it != taken.begin() && std::prev(it)->second > a) --it;
            if (it != taken.end() && it->first < b) {
                gone.push_back(std::move(of.at(k).s)), of.erase(k);
                for (; it != taken.end() && it->first < b; it = taken.erase(it)) a = std::min(a, it->first), b = std::max(b, it->second);
            }
            taken[a] = b;
        }
        sweepAt = std::max<size_t>(256, 2 * of.size());
    }
};

// A list's, by where they are: a scene names the same few thousands of times.
template <class Object>
class ListStructures {
public:
    // The object at `v`, asked of the backend (`make`) where the list has not named it yet; null when that gives none.
    template <class Make>
    Object* find(const StructureView& v, Make&& make) {
        auto& named = v.top ? top_ : bottom_;
        const Range at{v.slot.buffer, v.slot.offset + v.offset, v.bytes};
        if (auto it = named.find(at); it != named.end()) return it->second.get();
        std::shared_ptr<Object> s = make();
        if (!s) return nullptr;
        return named.emplace(at, std::move(s)).first->second.get();
    }
    void clear() { bottom_.clear(), top_.clear(); }

private:
    struct Range {
        uint64_t buffer, offset, bytes;
        bool operator==(const Range&) const = default;
        struct Hash {
            size_t operator()(const Range& r) const { return size_t((r.buffer ^ r.offset * 31) * 0x9E3779B97F4A7C15ull >> 16); }
        };
    };
    std::unordered_map<Range, std::shared_ptr<Object>, typename Range::Hash> bottom_, top_;
};

}  // namespace palladion::gpu::detail
