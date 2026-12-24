// The raster of see-through surfaces: a fragment is shaded where it lies in front of what is opaque on its pixel, and kept
// in four words.
#include "tier1_geometry.slang"
#include "tier1_abuf.slang"

[shader("vertex")]
VSOut vsSee(uint vid : SV_VertexID) { return vsMesh(vid); }

// What a fragment shows: its straight colour, and the share that the images on its surface leave of its draw's opacity.
// Black where a mesh whose normals have no length would make it no number, which one blend after another would carry on.
float4 seeColour<let Worn : int>(VSOut i, bool front) {
    DrawRec d = gScene.draws[gScene.draw];
    const float whole = d.base.a;
    d.base.rgb = surfaceColour(d, i.value);
    if (Worn != 0) wearAt(d, i);
    const float share = d.base.a == whole ? 1.0 : d.base.a / whole;
    if ((d.meta.x & kFlagDisplay) != 0u) return float4(d.base.rgb, share);
    const float3 c = sceneRadiance<kLightsDynamic>(d, i.world, i.nrm, front);
    return float4(all(c >= 0.0) ? min(c, 65024.0) : float3(0.0), share);
}
// Keeps it for the samples m.
void keepSeen(VSOut i, float4 seen, DepthPlane dp, uint m) {
    const int2 p = int2(i.pos.xy);
    const float z = depthAt(dp, float2(p) + 0.5);
    const uint less = packLess(seen.a);
    if (shareOf(less) > 0.0) keepFragment(p, uint4(gScene.draw << 16 | less | m, asuint(z), packSlopes(z, dp.slope), packLight(seen.rgb)));
}
void see<let Worn : int>(VSOut i, bool front, uint coverage) {
    const DepthPlane dp = depthPlane(i.clip, float2(gScene.step.size.xy));
    if (culled(gScene.draw, front)) return;
    if (Worn != 0 && isCut(gScene.draws[gScene.draw])) coverage &= coverAt(i.triangle, i.pos);
    const uint m = buildMask(int2(i.pos.xy), gScene.draw, coverage, dp);
    if (m != 0u) keepSeen(i, seeColour<Worn>(i, front), dp, m);
}

[shader("fragment")]
void fsSee(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) { see<0>(i, front, coverage); }
// With images on it.
[shader("fragment")]
void fsSeeWorn(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) { see<1>(i, front, coverage); }

// Films: radiant surfaces of so little opacity (prepare.cpp's kFilm) that their order among themselves cannot be seen. The
// hardware blends them in the order of their draws. A film may lie behind something nearer that is seen through more
// clearly: in a pixel that has a list, which the other surfaces' raster before has filled, films go into the list too.
struct FilmOut {
    float4 light : SV_Target0;
    uint samples : SV_Coverage;
};
FilmOut film<let Worn : int>(VSOut i, bool front, uint coverage) {
    const DepthPlane dp = depthPlane(i.clip, float2(gScene.step.size.xy));
    if (culled(gScene.draw, front)) discard;
    if (Worn != 0 && isCut(gScene.draws[gScene.draw])) coverage &= coverAt(i.triangle, i.pos);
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
    const float4 seen = seeColour<Worn>(i, front);
    FilmOut o;
    o.light = float4(0.0), o.samples = 0u;
    if (listed || gScene.heads[cellCount(gScene.step.size.xy) + cellOf(uint2(p), gScene.step.size.x)].load() != 0u) {
        keepSeen(i, seen, dp, m);
        return o;
    }
    const float alpha = gScene.draws[gScene.draw].base.a * seen.a;
    o.light = float4(seen.rgb * alpha, alpha), o.samples = m;
    return o;
}
[shader("fragment")]
FilmOut fsFilm(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) { return film<0>(i, front, coverage); }
[shader("fragment")]
FilmOut fsFilmWorn(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) { return film<1>(i, front, coverage); }
