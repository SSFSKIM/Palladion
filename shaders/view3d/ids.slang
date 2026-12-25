// The opaque raster of a view whose surfaces a kernel shades (shade.slang): the number of the nearest triangle at each
// sample, and nothing else. The positions are tier1_geometry.slang's, which transparent surfaces are drawn with too.
#include "tier1_geometry.slang"
#include "draw_code.slang"
#ifdef VIEW_OVER
#include "tier1_depth.slang"
#endif

struct IdOut {
    float4 pos : SV_Position;
    nointerpolation uint id : ID;
    nointerpolation uint faces : FACES;  // thingOf << 2 | whether its back faces are left out << 1 | its front faces
#ifdef VIEW_OVER
    float4 clip : CLIP;
#endif
};
[shader("vertex")]
IdOut vsId(uint vid : SV_VertexID) {
    const RasterCorner corner = rasterCorner(vid);
    IdOut o;
    o.id = corner.triangle + 1u;
    o.pos = kNowhere;
#ifdef VIEW_OVER
    o.clip = kNowhere;
#endif
    o.faces = 0u;
    if (corner.at == nullptr) return o;
    const Placed place = corner.placed();
    o.pos = clipAt(gScene.step, place.point(float3(corner.at[0], corner.at[1], corner.at[2])));
#ifdef VIEW_OVER
    o.clip = o.pos;
#endif
    o.faces = thingOf(corner.chunk.draw, corner.chunk.place) << 2 | culledFaces(corner.chunk, place);
#ifdef VIEW_BEHIND
    if (gScene.apart.y != 0.0) o.faces |= place.mirrored ? 1u : 2u;  // trial: every thing is closed
#endif
    return o;
}
#if defined(VIEW_BEHIND)
// Whether a fragment is of the pixel's nearest surface, or before what comes after it. That one goes on through the pixel, as
// steeply as the fragment: what lies no farther behind it than its own depth changes there is taken for it.
bool leftOut(IdOut i) {
    const float slope = abs(ddx(i.pos.z)) + abs(ddy(i.pos.z)), nearest = asfloat(gScene.nearest.Load(int3(int2(i.pos.xy), 0)).x & ~15u);  // poses.slang's shownDepth
    return i.pos.z + slope + max(gScene.apart.x, 4e-7 * nearest) >= nearest;
}
#elif defined(VIEW_UNDER)
bool leftOut(IdOut i) { return gScene.nearest.Load(int3(int2(i.pos.xy), 0)).y == (i.faces >> 2) + 1u; }
#endif
#ifndef VIEW_OVER
[shader("fragment")]
uint fsId(IdOut i, bool front : SV_IsFrontFace) : SV_Target0 {
#ifdef VIEW_UNDER
    const bool out = leftOut(i);
    if (out) discard;
#endif
    if ((i.faces & (front ? 1u : 2u)) != 0u) discard;
    return i.id;
}
#endif
// Of a draw that an image cuts holes into.
struct IdCut {
    uint id : SV_Target0;
    uint cover : SV_Coverage;
};
#ifndef VIEW_OVER
[shader("fragment")]
IdCut fsIdCut(IdOut i, bool front : SV_IsFrontFace) {
    IdCut o;
    o.id = i.id;
    o.cover = (i.faces & (front ? 1u : 2u)) != 0u ? 0u : coverAt(i.id - 1u, i.pos);
#ifdef VIEW_UNDER
    if (leftOut(i)) o.cover = 0u;
#endif
    if (o.cover == 0u) discard;
    return o;
}
#else
// Of what is drawn over an opaque raster that is there already, whose depth is read and not written: the samples that it
// lies before, or where that is, of which see_through.slang keeps no other either.
IdCut over(IdOut i, bool front, uint coverage) {
    const DepthPlane dp = depthPlane(i.clip, float2(gScene.step.size.xy));
    const int2 p = int2(i.pos.xy);
    const float z = depthAt(dp, float2(p) + 0.5);
    IdCut o;
    o.id = i.id, o.cover = 0u;
    if ((i.faces & (front ? 1u : 2u)) != 0u) return o;
    [ForceUnroll] for (uint s = 0; s < 4; ++s)
        if ((coverage >> s & 1u) != 0u && sampleDepthAt(z, dp.slope, s) >= loadMS(gScene.opaqueDepth, p, int(s))) o.cover |= 1u << s;
    return o;
}
[shader("fragment")]
IdCut fsId(IdOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) {
    const IdCut o = over(i, front, coverage);
    if (o.cover == 0u) discard;
    return o;
}
[shader("fragment")]
IdCut fsIdCut(IdOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) {
    IdCut o = over(i, front, coverage);
    if (o.cover != 0u) o.cover &= coverAt(i.id - 1u, i.pos);
    if (o.cover == 0u) discard;
    return o;
}
#endif
