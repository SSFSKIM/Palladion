// The raster of see-through surfaces: a fragment is shaded where it lies in front of what is opaque on its pixel, and kept
// in four words.
#include "tier1_geometry.slang"
#include "tier1_abuf.slang"

[shader("vertex")]
VSOut vsSee(uint vid : SV_VertexID) { return vsMesh(vid); }

// What a fragment shows: its straight colour, and the share that the images on its surface leave of its draw's opacity.
// Black where a mesh whose normals have no length would make it no number, which one blend after another would carry on.
float4 seeColour(VSOut i, bool front) {
    DrawRec d = gScene.draws[gScene.draw];
    const float whole = d.base.a;
    d.base.rgb = surfaceColour(d, i.value);
    wearAt(d, i);
    const float share = d.base.a == whole ? 1.0 : d.base.a / whole;
    if ((d.meta.x & kFlagDisplay) != 0u) return float4(d.base.rgb, share);
    const float3 c = sceneRadiance<kLightsDynamic>(d, i.world, i.nrm, front);
    return float4(all(c >= 0.0) ? min(c, 65024.0) : float3(0.0), share);
}
#ifdef VIEW_AIR
#include "air.slang"
AirHead* viewAir() { return (AirHead*)(gScene.step + 1); }
Air airBefore(int2 p, DepthPlane dp) { return airTo(viewAir(), float2(p) + 0.5, airDistance(viewAir(), depthAt(dp, float2(p) + 0.5))); }
#endif
// Keeps it for the samples m.
void keepSeen(VSOut i, float4 seen, DepthPlane dp, uint m) {
    const int2 p = int2(i.pos.xy);
    const float z = depthAt(dp, float2(p) + 0.5);
#ifdef VIEW_AIR
    // Seen through the air before it; where that shows light of the other kind too, as two fragments (air.slang).
    const DrawRec d = gScene.draws[gScene.draw];
    const bool display = (d.meta.x & kFlagDisplay) != 0u;
    const AirFragment f = throughFragment(airBefore(p, dp), seen.rgb, display, d.base.a * seen.a);
    seen = float4(f.colour, seen.a * f.share);
    const uint other = packLess(f.opacity);
    const float behind = z - abs(z) * 0x1p-20;
    if (shareOf(other) > 0.0) keepFragment(p, uint4((viewAir()->kinds + (display ? 0u : 1u)) << 16 | other | m, asuint(behind), packSlopes(behind, dp.slope), packLight(f.other)));
#endif
    const uint less = packLess(seen.a);
    if (shareOf(less) > 0.0) keepFragment(p, uint4(gScene.draw << 16 | less | m, asuint(z), packSlopes(z, dp.slope), packLight(seen.rgb)));
}
[shader("fragment")]
void fsSee(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) {
    const DepthPlane dp = depthPlane(i.clip, float2(gScene.step.size.xy));
    if (culled(gScene.draw, front)) return;
    if (isCut(gScene.draws[gScene.draw])) coverage &= coverAt(i.triangle, i.pos);
    const uint m = buildMask(int2(i.pos.xy), gScene.draw, coverage, dp);
    if (m != 0u) keepSeen(i, seeColour(i, front), dp, m);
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
    if (isCut(gScene.draws[gScene.draw])) coverage &= coverAt(i.triangle, i.pos);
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
    float4 seen = seeColour(i, front);
    FilmOut o;
    o.light = float4(0.0), o.samples = 0u;
    if (listed || gScene.heads[cellCount(gScene.step.size.xy) + cellOf(uint2(p), gScene.step.size.x)].load() != 0u) {
        keepSeen(i, seen, dp, m);
        return o;
    }
#ifdef VIEW_AIR
    // A frame whose air shows light of the other kind has no films (prepare.cpp).
    const Air a = airBefore(p, dp);
    seen.rgb = a.left * seen.rgb + a.light;
#endif
    const float alpha = gScene.draws[gScene.draw].base.a * seen.a;
    o.light = float4(seen.rgb * alpha, alpha), o.samples = m;
    return o;
}
