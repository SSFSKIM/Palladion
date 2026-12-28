// The raster of see-through surfaces: a fragment is shaded where it lies in front of what is opaque on its pixel, and kept
// in four words.
#ifdef VIEW_MATERIALS
import palladion.shader;
#endif
#include "tier1_geometry.slang"
#include "tier1_abuf.slang"

[shader("vertex")]
VSOut vsSee(uint vid : SV_VertexID) { return vsMesh(vid); }

// A thin sheet of a clear stuff, a pane or a soap bubble (scene::Clear): its two faces stand at one place, what is between them has the look's
// colour straight on, and the light that goes to and fro between them is counted (light's page, `thin`). What lies behind is held by one
// opacity for the three channels, by that which gets through least; of the others' more the sheet shows what a grey thing behind it would send.
// It becomes the look of a surface that mirrors and scatters just so much, over the share that it takes, which is given back.
bool thinSheet(Look d) { return (d.meta.x & (kFlagTranslucent | kFlagGlass | kFlagDisplay)) == (kFlagTranslucent | kFlagGlass) && d.meta.w == 0u && d.params.y >= 1.0; }
float film(inout Look d, float3 world, float3 normal) {
    const float3 toEye = gScene.step.camPos.w > 0.5 ? normalize(gScene.step.camPos.xyz - world) : gScene.step.camBack.xyz;
    const float ior = d.params.y, c = max(abs(dot(normalize(normal), toEye)), 1e-3), within = sqrt(max(1.0 - (1.0 - c * c) / (ior * ior), 1e-4));
    const float p = (c - ior * within) / (c + ior * within), q = (ior * c - within) / (ior * c + within), back = 0.5 * (p * p + q * q), once = (ior - 1.0) / (ior + 1.0);
    const float3 keeps = pow(clamp(d.base.rgb, 1e-4, 1.0), 1.0 / within), by = back * keeps, through = (1.0 - back) * (1.0 - back) * keeps / (1.0 - by * by);
    const float least = min(min(through.r, through.g), through.b), takes = max(1.0 - least, 1e-3);
    d.params = float4(0.0, 0.0, d.params.z, once * once / 0.04 * (1.0 + dot(keeps * through, float3(1.0 / 3.0))) - 1.0);
    d.base = float4(0.5 * (through - least), d.base.a * takes);
    return takes;
}
// What a fragment shows at the samples m: its straight colour, and its opacity.
// Each colour is held by itself: one that is below none, or no number, which a mesh whose normals have no length makes and one
// blend after another would carry on, is none. `shown`: it is the colour of a painted surface, display-linear.
float4 seeColour(VSOut i, bool front, uint m, out bool shown) {
    shown = false;
    Look d = lookAt(i);
    d.base.rgb = surfaceColour(d, i.value);
    wearAt(d, i);
    holdMaterial(d);
    if ((d.meta.x & kFlagDisplay) != 0u) return float4(underShade(d.base.rgb, true), d.base.a);
#ifdef VIEW_LIT_THROUGH
    shadingAt(int2(i.pos.xy), i.draw, m);
    if (clearSolid(d.meta.x)) return clearLight(d, i.world, i.nrm, front);
#endif
#ifdef VIEW_MATERIALS
    if (wearsShader(d)) {
        Lit* lit = litOf(gScene.shaded);
        const uint worn = throughAt(lit->throughHeads, lit->throughEntries, gScene.step[0].size.x, uint2(i.pos.xy), i.triangle + 1u);
        if (worn == 0u) return float4(0.0);
        const MaterialRecord r = unpackMaterial(lit->throughLooks[worn - 1u], i.nrm);
        d.base.a *= r.opacity;
        shown = r.shown;
        if (r.alone) {
            float3 e = r.emitted;
#ifdef VIEW_IMAGES
            if (sMarked.any) {  // as scatteringOf has it (lit.slang)
                e = r.shown ? painted(sMarked, e, false) : toLight(fromLight(e) * sMarked.times) + sMarked.glow;
                const MarkedPaint on = paintOf(sMarked);
                if (!r.shown && on.covers > 0.0) {
                    d.base.rgb = toLight(on.base), d.params = float4(on.metal, d.params.yz, 0.0), d.emission = float4(0.0, 0.0, 0.0, on.rough);
                    e += on.covers * sceneRadiance<kLightsDynamic>(d, i.world, i.nrm, front);
                }
                e = underShade(e, r.shown);
            }
#endif
            return float4(select(e >= 0.0, min(e, 65024.0), float3(0.0)), d.base.a);
        }
        d.base.rgb = r.base, d.params.x = r.metal, d.emission = float4(r.emitted, r.roughness), d.params.z = 1.0 - r.open;
#ifdef VIEW_IMAGES
        if (sMarked.any) wearMarks(d, sMarked, true);
#endif
        sNormal = r.normal, sBent = r.bent, sSpread = r.spread;
    }
#endif
    const float takes = thinSheet(d) ? film(d, i.world, i.nrm) : 1.0;  // no paint lies on one
    const float3 c = underShade(sceneRadiance<kLightsDynamic>(d, i.world, i.nrm, front)) / takes;
    return float4(select(c >= 0.0, min(c, 65024.0), float3(0.0)), d.base.a);
}
#ifdef VIEW_AIR
#include "air.slang"
AirHead* viewAir() { return (AirHead*)(gScene.step + 1); }
AirSum airBefore(int2 p, DepthPlane dp) {
    AirHead* air = viewAir();
    const float z = depthAt(dp, float2(p) + 0.5);
    return airSum(air, float2(p) + 0.5, airDistance(air, z), true, float4(airLean(air, z, dp.slope), 0.0, 0.0));
}
#endif
// Keeps it for them.
void keepSeen(VSOut i, float4 seen, DepthPlane dp, uint m, bool shown) {
    const int2 p = int2(i.pos.xy);
    const float z = depthAt(dp, float2(p) + 0.5);
#ifdef VIEW_AIR
    // Seen through the air before it; one that is lit, where that shows light as it is too, as two fragments (air.slang).
    const AirSum before = airBefore(p, dp);
    if (shown || displayReferred(i.draw)) seen.rgb = airOnShown(viewAir(), before).over(seen.rgb);
    else {
        const AirFragment f = throughFragment(airOver(before), seen.rgb, seen.a);
        seen = float4(f.colour, seen.a * f.share);
        const uint other = packOpacity(f.opacity);
        const float behind = z - abs(z) * 0x1p-20;
        if (other != 0u) keepFragment(p, uint4(viewAir()->own << 16 | other | m, asuint(behind), packSlopes(behind, dp.slope), packLight(f.other)));
    }
#endif
    const uint opacity = packOpacity(seen.a);
    if (opacity != 0u) keepFragment(p, uint4(i.draw << 16 | opacity | m, asuint(z), packSlopes(z, dp.slope), shown ? packShown(seen.rgb) : packLight(seen.rgb)));
}
void see(VSOut i, bool front, uint coverage) {
    const DepthPlane dp = depthPlane(i.clip, float2(gScene.step.size.xy));
    if (culled(i.faces, front)) return;
    if (isCut(chunkAt(i.triangle).looks)) coverage &= coverAt(i.triangle, i.pos);
    const uint m = buildMask(int2(i.pos.xy), i.draw, coverage, dp);
    if (m == 0u) return;
#ifdef VIEW_MATERIALS
    // Only the first view of engine.shutter.glass can have this bitset after the step. Mark coverage
    // before the opacity test: a clear layer now may show something in the other view.
    const uint4 size = gScene.step[0].size;
    if (size.z != 0u) {
#ifdef VIEW_AIR
        uint* paint = airEnd(viewAir());
#else
        uint* paint = (uint*)(gScene.step + 1);
#endif
        if ((paint[i.draw >> 5u] & (1u << (i.draw & 31u))) != 0u) {
            const uint2 tile = uint2(i.pos.xy) / 16u;
            gScene.heads[size.z + tile.y * ((size.x + 15u) / 16u) + tile.x].or(1u);
        }
    }
#endif
    bool shown;
    const float4 seen = seeColour(i, front, m, shown);
    keepSeen(i, seen, dp, m, shown);
}
// Metal: once for each covered sample from its first atomic on, so the first of them alone keeps it (tier1_build.slang). No depth
// test comes before it there: one that left out just that sample would take the others' fragment with it.
#ifdef VIEW_GATED
[shader("fragment")]
void fsSeeGated(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage, uint sid : SV_SampleIndex) {
    if (sid == firstCoveredSample(coverage)) see(i, front, coverage);
}
#else
// The depth test, which leaves out what lies well behind (view.cpp's over_opaque), comes first: a shader that writes to memory
// would otherwise run for every fragment.
[shader("fragment")]
[earlydepthstencil]
void fsSee(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) { see(i, front, coverage); }
#endif

// Films: radiant surfaces of so little opacity (prepare.cpp's kFilm) that their order among themselves cannot be seen. The
// hardware blends them in the order of their draws. A film may lie behind something nearer that is seen through more
// clearly: in a pixel that has a list, which the other surfaces' raster before has filled, films go into the list too.
struct FilmOut {
    float4 light : SV_Target0;
    uint samples : SV_Coverage;
};
FilmOut film(VSOut i, bool front, uint coverage, bool keeps) {
    const DepthPlane dp = depthPlane(i.clip, float2(gScene.step.size.xy));
    if (culled(i.faces, front)) discard;
    if (isCut(chunkAt(i.triangle).looks)) coverage &= coverAt(i.triangle, i.pos);
    const int2 p = int2(i.pos.xy);
#ifdef VIEW_GLASS
    // They are blended into the coded colours of what is opaque. A pixel that shows the background, whose light is of the
    // other kind, has its films in its list. Whose draw is opaque there cannot be read while it is blended into: of two in one
    // plane the film is always in front, by the 64th part that it covers at the most.
    const float z = depthAt(dp, float2(p) + 0.5);
    uint m = 0u;
    bool listed = false;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        const float behind = loadMS(gScene.opaqueDepth, p, int(s));
        if ((coverage >> s & 1u) != 0u && sampleDepthAt(z, dp.slope, s) >= behind - planeRoom(behind, dp.slope)) m |= 1u << s;
        if (behind == 0.0) listed = true;
    }
#else
    const uint m = buildMask(p, i.draw, coverage, dp);
    const bool listed = false;
#endif
    if (m == 0u) discard;
    bool shown;  // no package's material is a film
    float4 seen = seeColour(i, front, m, shown);
    FilmOut o;
    o.light = float4(0.0), o.samples = 0u;
    if (listed || gScene.heads[cellCount(gScene.step.size.xy) + cellOf(uint2(p), gScene.step.size.x)].load() != 0u) {
        if (keeps) keepSeen(i, seen, dp, m, shown);
        return o;
    }
#ifdef VIEW_AIR
    // A frame whose air shows light as it is has no films, which are all lit (prepare.cpp).
    const Air a = airOver(airBefore(p, dp));
    seen.rgb = a.left * seen.rgb + a.light;
#endif
    o.light = float4(seen.rgb * seen.a, seen.a), o.samples = m;
    return o;
}
#ifdef VIEW_GATED
[shader("fragment")]
FilmOut fsFilmGated(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage, uint sid : SV_SampleIndex) {
    return film(i, front, coverage, sid == firstCoveredSample(coverage));
}
#else
[shader("fragment")]
FilmOut fsFilm(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) { return film(i, front, coverage, true); }
#endif
