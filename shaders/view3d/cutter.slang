// A cutter (package.fbs) as every kernel asks it whether it took a place of a body away. view3d/abi.h's CutterPlace.
// A guard and not #pragma once: a kernel may meet it under two paths.
#ifndef PALLADION_CUTTER
#define PALLADION_CUTTER
#ifndef PER_PIXEL  // [ForceInline] where a call is a cost (tile_draw.slang)
#define PER_PIXEL
#endif
struct CutterPlace {
    float4 rows[3];  // from the draw's own space to the cutter's
    PER_PIXEL float3 into(float3 p) { return float3(dot(rows[0].xyz, p) + rows[0].w, dot(rows[1].xyz, p) + rows[1].w, dot(rows[2].xyz, p) + rows[2].w); }
    PER_PIXEL float3 way(float3 v) { return float3(dot(rows[0].xyz, v), dot(rows[1].xyz, v), dot(rows[2].xyz, v)); }
    // What into() can be off by at places up to `far`, and as much as the faces take to lie on a side (render/cuts, kLoose).
    PER_PIXEL float3 least(float3 far) { return 2e-6 * float3(dot(abs(rows[0]), float4(far, 1.0)), dot(abs(rows[1]), float4(far, 1.0)), dot(abs(rows[2]), float4(far, 1.0))); }
};

// Whether a cutter takes a place: for rays, which have no corners to tell whether a skin in the cutter's own surface bounds
// what is taken or what stays. They lose both: whatever goes in through a body's side without a skin meets the others.
PER_PIXEL bool inCutter(uint shape, float3 q, float3 least) {
    if (shape == 0u) return q.z > -least.z;
    if (any(abs(q) > 0.5 + least)) return false;
    const float r = 0.5 + max(max(least.x, least.y), shape == 2u ? least.z : 0.0);
    return shape == 1u || dot(q.xy, q.xy) + (shape == 2u ? q.z * q.z : 0.0) < r * r;
}

// What a cutter takes of a triangle. Where the triangle goes through a side of it the skin goes on a little past the edge of
// the cut face there, so that no sample falls between the two: for a 128th of a pixel, which is as far as the raster rounds a
// corner and the face's outline leaves out of a round, and for what both are off by.
// Where it lies in a side it goes with what it bounds: taken from a body inside, and not from one that only touches.
static const float kCutRim = 1.0 / 128.0;
struct CutterTakes {
    float3 lo, hi;
    float3 deep;  // what it must lie within its round side by along each axis, beside the rim
    uint around;  // of it: 0 where the triangle doesn't go through it, else how many of the axes count
    float3 x, y;  // what a place in the cutter changes by from a pixel to the next
    PER_PIXEL bool at(float3 q) {
        if (any(q <= lo) || any(q >= hi)) return false;
        if (around == 0u) return true;
        const float3 way = around == 3u ? q : float3(q.xy, 0.0);
        const float off = length(way), by = 1.0 / max(off, 1e-30);
        return 0.5 - off > by * (dot(abs(way), deep) + kCutRim * length(float2(dot(way, x), dot(way, y))));
    }
};
// `x`, `y`: likewise, of a place in the draw's own space.
PER_PIXEL CutterTakes cutterTakes(uint shape, CutterPlace to, float3 pa, float3 pb, float3 pc, float3 x, float3 y) {
    static const float kFar = 1e30;
    CutterTakes t;
    t.x = to.way(x), t.y = to.way(y);
    const float3 a = to.into(pa), b = to.into(pb), c = to.into(pc), out_ = to.way(cross(pb - pa, pc - pa));
    const float3 top = max(max(a, b), c), bottom = min(min(a, b), c), least = to.least(max(max(abs(pa), abs(pb)), abs(pc)));
    const float3 rim = kCutRim * sqrt(t.x * t.x + t.y * t.y) + least;
    const float3 from = shape == 0u ? float3(-kFar, -kFar, 0.0) : float3(-0.5), till = shape == 0u ? float3(kFar) : float3(0.5);
    t.lo = select(bottom < from - least, from + rim, select(or(top > from + least, out_ < 0.0), float3(-kFar), float3(kFar)));
    t.hi = select(top > till + least, till - rim, select(or(bottom < till - least, out_ > 0.0), float3(kFar), float3(-kFar)));
    t.around = 0u, t.deep = least;
    if (shape >= 2u) {
        const float3 all = float3(1.0, 1.0, shape == 2u ? 1.0 : 0.0);
        const float r = 0.5 + max(max(least.x, least.y), least.z * all.z);
        if (max(max(dot(a * a, all), dot(b * b, all)), dot(c * c, all)) > r * r) t.around = shape == 2u ? 3u : 2u;
    }
    return t;
}
#endif
