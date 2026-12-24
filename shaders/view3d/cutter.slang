// A cutter (package.fbs) as every kernel asks it whether it took a place of a body away. view3d/abi.h's CutterPlace.
#pragma once
struct CutterPlace {
    float4 rows[3];  // from the draw's own space to the cutter's
    float3 into(float3 p) { return float3(dot(rows[0].xyz, p) + rows[0].w, dot(rows[1].xyz, p) + rows[1].w, dot(rows[2].xyz, p) + rows[2].w); }
    float3 way(float3 v) { return float3(dot(rows[0].xyz, v), dot(rows[1].xyz, v), dot(rows[2].xyz, v)); }
    // What into() can be off by at places up to `far`: a skin that lies in the cutter's own surface stays.
    float3 least(float3 far) { return 2e-6 * float3(dot(abs(rows[0]), float4(far, 1.0)), dot(abs(rows[1]), float4(far, 1.0)), dot(abs(rows[2]), float4(far, 1.0))); }
};

// Whether a place lies in a cutter by more than `least` a direction, on no screen: for rays.
bool inCutter(uint shape, float3 q, float3 least) {
    if (shape == 0u) return q.z > least.z;
    const float3 left = 0.5 - abs(q) - least;  // of the box about the others
    if (any(left <= 0.0)) return false;
    if (shape == 1u) return true;
    const float r = 0.5 - max(max(least.x, least.y), least.z);
    return dot(q.xy, q.xy) + (shape == 2u ? q.z * q.z : 0.0) < r * r;
}
// Whether a place lies in a cutter by more than `least` a direction, and so far in that it does even a little beside its
// place on the screen, over which it changes by `x` and `y`: the skin goes on for a 256th of a pixel, as far as the raster
// rounds a corner, over the edge of the cut face, so that no sample falls between the two.
bool withinCutter(uint shape, float3 q, float3 x, float3 y, float3 least) {
    static const float kRim = 1.0 / 256.0;
    if (shape == 0u) return q.z > least.z + kRim * length(float2(x.z, y.z));
    if (shape == 1u) return all(0.5 - abs(q) > least + kRim * sqrt(x * x + y * y));
    const float3 way = shape == 2u ? q : float3(q.xy, 0.0);
    const float off = length(way), by = 1.0 / max(off, 1e-30);
    if (!(0.5 - off > max(max(least.x, least.y), least.z) + kRim * by * length(float2(dot(way, x), dot(way, y))))) return false;
    return shape == 2u || 0.5 - abs(q.z) > least.z + kRim * length(float2(x.z, y.z));
}
