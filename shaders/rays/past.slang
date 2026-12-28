// Rays from a draw that they would meet again (surfaces.slang, LeftDraw): of their hits those on that draw are passed over, as far as
// its places may be off. Whatever else is there is met.
#pragma once
#include "nearest.slang"
#include "../view3d/surfaces.slang"

bool isOwn(LeftDraw own, Thing met, float within) { return met.instance == own.draw && met.geometry == 0u && met.at <= within; }
// Where a ray goes on that has passed over a hit.
float onward(float hit, float within) { return max(asfloat(asuint(hit) + 2u), 1e-6 * within); }
// nearestThing's, of a ray along `way` that begins on a surface with the side `flat`.
Thing nearestPast<let solid : bool = false>(CastScene scene, float3 from, float3 way, float end, uint mask, LeftDraw own, float3 flat) {
    const float within = own.within(way, flat);
    float begin = 0.0;
    for (uint k = 0; k < 16u && begin < end; ++k) {
        const Thing met = nearestThing<solid>(scene, from, way, begin, end, mask);
        if (met.at < 0.0 || !isOwn(own, met, within)) return met;
        begin = onward(met.at, within);
    }
    return { -1.0, 0u, 0u };
}
