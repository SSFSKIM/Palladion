// The raster of see-through surfaces: a fragment is shaded where it lies in front of what is opaque on its pixel, and kept
// in four words.
#include "tier1_geometry.slang"
#include "tier1_abuf.slang"

[shader("vertex")]
VSOut vsSee(uint vid : SV_VertexID) { return vsMesh(vid); }

// A fragment's straight colour; black where a mesh whose normals have no length would make it no number, which one blend
// after another would carry on.
float3 seeColour(VSOut i, bool front) {
    DrawRec d = gScene.draws[gScene.draw];
    d.base.rgb = surfaceColour(d, i.value);
    if ((d.meta.x & kFlagDisplay) != 0u) return d.base.rgb;
    const float3 c = sceneRadiance<kLightsDynamic>(d, i.world, i.nrm, front);
    return all(c >= 0.0) ? min(c, 65024.0) : float3(0.0);
}
// And its four words, at the samples m.
uint4 seeWords(VSOut i, bool front, DepthPlane dp, uint m) {
    const float z = depthAt(dp, float2(int2(i.pos.xy)) + 0.5);
    return uint4(gScene.draw << 16 | m, asuint(z), packSlopes(z, dp.slope), packLight(seeColour(i, front)));
}
[shader("fragment")]
void fsSee(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) {
    const DepthPlane dp = depthPlane(i.clip, float2(gScene.step.size.xy));
    if (culled(gScene.draw, front)) return;
    const int2 p = int2(i.pos.xy);
    const uint m = buildMask(p, gScene.draw, coverage, dp);
    if (m != 0u) keepFragment(p, seeWords(i, front, dp, m));
}

// Films: radiant surfaces of so little opacity (prepare.cpp's kFilm) that their order among themselves cannot be seen. The
// hardware blends them in the order of their draws. A film may lie behind something nearer that is seen through more
// clearly: in a pixel that has a list, which the other surfaces' raster before has filled, films go into the list too.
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
    if (listed || gScene.heads[cellCount(gScene.step.size.xy) + cellOf(uint2(p), gScene.step.size.x)].load() != 0u) {
        keepFragment(p, seeWords(i, front, dp, m));
        return o;
    }
    const float alpha = gScene.draws[gScene.draw].base.a;
    o.light = float4(seeColour(i, front) * alpha, alpha), o.samples = m;
    return o;
}
