// How much of a mark is at a place in its own space, but for its side: for a pixel (marks.slang) and for a ray that asks how much light it
// stops (rays/let_by.slang).
// A guard and not #pragma once: a kernel may meet it under two paths.
#ifndef PALLADION_MARK_COVER
#define PALLADION_MARK_COVER
#include "cutter.slang"
#include "surface_image.slang"
struct MarkShape {       // view3d/abi.h's
    float2 half;         // of its width and its height; 0: it has no edge
    float near, far;     // along its z
    float soft;          // how far its edge fades inwards
    float full, none;    // cosines of how far a surface leans from it: there wholly, and no longer
    uint pad[5];
};
// How much of a stretch `wide` about a place `inside` an edge lies within; or by how far inside, where the edge fades.
PER_PIXEL float markEdge(float inside, float wide, float soft) {
    return soft > wide ? saturate(inside / soft) : saturate(inside / max(wide, 1e-30) + 0.5);
}
// How much there is, from its middle to `y` off it, of one that is `half` wide to either side, its edges fading over `soft` of that.
PER_PIXEL float markUpTo(float y, float half, float soft) {
    const float whole = max(half - soft, 0.0), at = min(abs(y), half), faded = max(at, whole);
    const float o = min(at, whole) + ((half - whole) * (half - whole) - (half - faded) * (half - faded)) / (2.0 * max(soft, 1e-30));
    return y < 0.0 ? -o : o;
}
// Of a stretch `wide` about `at`, the part between both edges: it may be wider than the mark.
PER_PIXEL float markAcross(float at, float half, float wide, float soft) {
    if (wide < 1e-3 * half) return markEdge(half - abs(at), wide, soft);  // where the difference would be rounding
    return saturate((markUpTo(at + 0.5 * wide, half, soft) - markUpTo(at - 0.5 * wide, half, soft)) / max(wide, 1e-30));
}
PER_PIXEL float markWithin(MarkShape s, float3 q, float3 x, float3 y) {
    const float3 wide = max(abs(x) + abs(y), 1e-7 * abs(q));
    float o = saturate(markEdge(s.far - q.z, wide.z, 0.0) + markEdge(q.z - s.near, wide.z, 0.0) - 1.0);
    if (s.half.x > 0.0) o *= markAcross(q.x, s.half.x, wide.x, s.soft) * markAcross(q.y, s.half.y, wide.y, s.soft);
    return o;
}
// The cosine of the angle between a normal and the way that the mark faces, in the mark's space; 0 where it is flattened.
PER_PIXEL float markLeans(CutterPlace to, float3 normal) {
    const float3 a = to.rows[0].xyz, b = to.rows[1].xyz, c = to.rows[2].xyz;
    const float3 n = float3(dot(cross(b, c), normal), dot(cross(c, a), normal), dot(cross(a, b), normal));
    return n.z * (dot(a, cross(b, c)) < 0.0 ? -1.0 : 1.0) / max(length(n), 1e-30);
}
PER_PIXEL float markFacing(MarkShape s, float leans) { return leans >= s.full ? 1.0 : saturate((leans - s.none) / max(s.full - s.none, 1e-6)); }
PER_PIXEL float4 markPicture(SurfaceImage m, MarkShape s, float3 q, float3 x, float3 y) {
    const float2 by = 0.5 / s.half, dx = x.xy * by, dy = y.xy * by;
    float4 c = nonuniform(m.image).SampleGrad(nonuniform(m.sampler), imageAt(m, q.xy * by + 0.5),
                                              clamp(float2(dot(m.u.xy, dx), dot(m.v.xy, dx)), -8.0, 8.0), clamp(float2(dot(m.u.xy, dy), dot(m.v.xy, dy)), -8.0, 8.0));
    if ((m.bits & 2u) == 0u) c.a = 1.0;
    return c;
}
#endif
