#pragma once
#include "palladion/gpu/device_class.h"
#include <vector>
#include <span>

namespace palladion::sparse {
using U = std::uint32_t;
using B = std::uint64_t;
struct Rank { U mask, before; };
enum class Route { Invalid, Dense, Patch };
struct Plan {
    Route route = Route::Invalid;
    std::vector<Rank> rank;
};
static_assert(sizeof(Rank) == 8);

// Whole fixed-transform frames only. A caller with an offset crop, a different
// background or a pick request cannot use this final-colour representation.
enum class Sink { Scatter, Ranked };
inline Route route(const gpu::DeviceLimits& l, U w, U h, U pitch, std::span<const U> ids, Sink sink) {
    if (!w || !h || w % 4 || h % 2 || pitch < w || pitch % 4 ||
        w > l.maxTextureExtent || h > l.maxTextureExtent ||
        B(pitch) * h > UINT32_MAX / 3 * 2 || B(pitch) * h * 3 / 2 > l.maxSlotBytes ||
        (B(w) + 7) / 8 > l.maxDispatch[0] || (B(h) + 7) / 8 > l.maxDispatch[1] || !l.maxDispatch[2])
        return Route::Invalid;
    const U tiles = ((w + 63) / 64) * ((h + 3) / 4);

    for (size_t i = 0; i < ids.size(); ++i)
        if (ids[i] >= tiles || (i && ids[i - 1] >= ids[i])) return Route::Invalid;
    if (ids.empty() || ids.size() == tiles || 64 > l.maxTextureExtent ||
        ids.size() > l.maxTextureExtent / 4 || 8 > l.maxDispatch[0] ||
        (sink == Sink::Scatter ? ids.size() : (ids.size() + 1) / 2) > l.maxDispatch[1] ||
        ids.size_bytes() > l.maxSlotBytes)
        return Route::Dense;
    return Route::Patch;
}

inline Plan plan(const gpu::DeviceLimits& l, U w, U h, U pitch, std::span<const U> ids) {
    const auto r = route(l,w,h,pitch,ids,Sink::Ranked);
    if (r != Route::Patch) return {r,{}};
    const U tiles = ((w + 63) / 64) * ((h + 3) / 4);
    const U blocks = (tiles + 31) / 32;
    if (blocks * sizeof(Rank) > l.maxSlotBytes) return {Route::Dense, {}};
    Plan p{Route::Patch, std::vector<Rank>(blocks)};
    U before = 0;
    for (U i = 0; i < blocks; ++i) {
        p.rank[i].before = before;
        while (before < ids.size() && ids[before] / 32 == i)
            p.rank[i].mask |= 1u << (ids[before++] % 32);
    }
    return p;
}
}
