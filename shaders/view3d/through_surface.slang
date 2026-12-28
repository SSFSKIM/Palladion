// A view's see-through fragments (through.slang) as surfaces, for the kernels that find their points and their light.
#pragma once
#include "through.slang"
struct TrianglesOf : IDrawOf {
    uint draw(uint triangle) { return drawOf(SHADED, triangle); }
}
// A see-through fragment as a surface: its triangle's plane, and its point in the middle of its samples.
Surface throughSurface(ThroughEntry e, uint index) {
    Surface s;
    s.triangle = e.triangle, s.index = index, s.samples = s.seen = e.samples, s.lit = true, s.lift = .1;
    float2 sum = 0.0;
    [ForceUnroll] for (uint k = 0u; k < 4u; ++k)
        if ((e.samples >> k & 1u) != 0u) sum += kSurfaceSamples[k];
    s.place = sum / float(max(countbits(e.samples), 1u));
    const Chunk chunk = chunkOf(SHADED, e.triangle);
    const Placed place = placeOf(chunk);
    const Corners t = cornersOf(e.triangle, chunk, place);
    const float3 w = t.shares(float2(e.pixel & 0xffffu, e.pixel >> 16) + s.place, pictureSize()), at = place.point(t.point(w));
    const float3 eye = SHADED->step[0].camPos.xyz - at, flat = place.normal(cross(t.pb - t.pa, t.pc - t.pa));
    s.depth = dot(eye, SHADED->step[0].camBack.xyz);
    s.flat = flat / max(length(flat), 1e-30);
    if (dot(s.flat, SHADED->step[0].camPos.w > 0.5 ? eye : SHADED->step[0].camBack.xyz) < 0.0) s.flat = -s.flat;
    const float3 n = place.normal(t.normal(w));
    s.normal = n / max(length(n), 1e-30);
    s.back = t.front == place.mirrored;
    if (s.back) s.normal = -s.normal;
    return s;
}
#ifdef PAINTED_POINTS
// What arrives at it: as much as at its pixel's nearest of its class, where it is on that; and else all. At a place that it states,
// as much as there, on whatever it is: of that surface's lamps the class's own say where their shares are, as the view's have none.
Arriving throughArriving<let Longer : bool>(int2 p, Surface s, MaterialPoint at, LitSpot spot, uint uses, uint named, uint* to, uint lamps, inout Varied varied, inout bool fits) {
    Lit* lit = litOf(SHADED);
    const Chunk chunk = chunkOf(SHADED, s.triangle);
    const uint glass = (chunk.looks & kFlagGlass) != 0u ? 1u : 0u;
    if ((lit->kinds & kFrontLit << glass) != 0u) spot.told = litOfFront(lit, glass);
    Surface found;
    const TrianglesOf whose = {};
    if ((lit->kinds & kFrontLit << glass) != 0u && frontSurface(frontOf(lit)->surfaces[glass], lit->camera, whose, p, chunk.draw, s.samples, at.position, found))
        return arrivingAt<Longer>(litOfFront(lit, glass), p, found, at, spot, uses, named, to, lamps, varied, fits);
    s.lit = false;  // its index is the list's, and not a surface's of the view: nothing that is kept there is its own
    return arrivingAt<Longer>(lit, p, s, at, spot, uses, named, to, lamps, varied, fits);
}
#endif
