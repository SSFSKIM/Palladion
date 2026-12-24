// The raster of see-through surfaces: a fragment is shaded where it lies in front of what is opaque on its pixel, and kept
// in four words.
#include "tier1_geometry.slang"
#include "tier1_abuf.slang"

[shader("vertex")]
VSOut vsSee(uint vid : SV_VertexID) {
    return vsMesh(vid);
}
// The fragment's four words, at the samples m.
uint4 seeWords(VSOut i, bool front, DepthPlane dp, uint m) {
    DrawRec d = gScene.draws[gScene.draw];
    const float z = depthAt(dp, float2(int2(i.pos.xy)) + 0.5);
    d.base.rgb = surfaceColour(d, i.value);
    float3 c = d.base.rgb;
    if ((d.meta.x & kFlagDisplay) == 0u) c = sceneRadiance<kLightsDynamic>(d, i.world, i.nrm, front);
    return uint4(gScene.draw << 16 | m, asuint(z), packSlopes(z, dp.slope), packLight(c));
}
[shader("fragment")]
void fsSee(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) {
    const DepthPlane dp = depthPlane(i.clip, float2(gScene.step.size.xy));
    if (culled(gScene.draw, front)) return;
    const int2 p = int2(i.pos.xy);
    const uint m = buildMask(p, gScene.draw, coverage, dp);
    if (m != 0u) putNumber(p, seeWords(i, front, dp, m));
}

// Films: radiant surfaces of so little opacity (prepare.cpp's kFilm) that their order among themselves cannot be seen: two
// in the wrong order are wrong by the product of their opacities. They are blended in the order of their draws. Only where
// a pixel has a list, which their own raster follows, they go into it, since what they lie behind or in front of there may
// be anything.
struct FilmOut {
    float4 light : SV_Target0;
    uint samples : SV_Coverage;
};
[shader("fragment")]
FilmOut fsFilm(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) {
    const DepthPlane dp = depthPlane(i.clip, float2(gScene.step.size.xy));
    if (culled(gScene.draw, front)) discard;
    const int2 p = int2(i.pos.xy);
#ifdef VIEW_GLASS
    // They are blended into the coded colours of what is opaque. A pixel that shows the background, whose light is of the
    // other kind, has its films in its list.
    const float z = depthAt(dp, float2(p) + 0.5);
    uint m = 0u;
    bool listed = false;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        const float behind = loadMS(gScene.opaqueDepth, p, int(s));
        if ((coverage >> s & 1u) != 0u && sampleDepthAt(z, dp.slope, s) >= behind) m |= 1u << s;
        if (behind == 0.0) listed = true;
    }
#else
    const uint m = buildMask(p, gScene.draw, coverage, dp);
    const bool listed = false;
#endif
    if (m == 0u) discard;
    FilmOut o;
    o.light = float4(0.0), o.samples = 0u;
    if (listed || gScene.heads[gScene.step.size.x * gScene.step.size.y + uint(p.y) * gScene.step.size.x + uint(p.x)].load() != 0u) {
        putNumber(p, seeWords(i, front, dp, m));
        return o;
    }
    DrawRec d = gScene.draws[gScene.draw];
    d.base.rgb = surfaceColour(d, i.value);
    o.light = float4(sceneRadiance<kLightsDynamic>(d, i.world, i.nrm, front) * d.base.a, d.base.a);
    o.samples = m;
    return o;
}
