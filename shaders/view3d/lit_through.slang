// A transparent surface or a card of a view that engine.lit3d draws: tier1_geometry.slang's sceneRadiance with the lamps'
// own functions, as the opaque surfaces behind it have them. A surface that is its pixel's nearest of its class
// (engine.surfaces.front) takes what arrives there, as an opaque one does. The far side of the same thing gets what the near
// one lets by, where that is known in the pixel. At anything else all of the light arrives.
#pragma once
#include "lamps_of.slang"

// The fragment, where it is a surface's: its pixel, its draw and the samples it shows at. The build says so before it shades.
static int2 sPixel;
static uint sDraw = kNoDraw;
static uint sSamples = 0u;
static uint sThing = 0u;  // whose fragment it is, a card's too
#ifdef VIEW_MATERIALS
// What a package's material says of it: a normal of its own, in the scene, and how much wider the material's highlight is.
static float3 sNormal;
static bool sBent = false;
static float sSpread = 0.0;
#endif
void shadingAt(int2 p, uint draw, uint samples) { sPixel = p, sDraw = sThing = draw, sSamples = samples; }
void shadingCard(uint card) { sThing = card; }

struct TrianglesOf : IDrawOf {
    Shaded* shaded;
    uint draw(uint triangle) { return drawOf(shaded, triangle); }
}
struct FrontArrives : IArriving {
    FrontLit* front;  // of `side`, at `at`
    uint side;
    Surface at;
    bool found;
    bool leans;  // an image leans the surface from its normal
    // Of a far side, `at` is the near one. A surface is lit from the side that it is seen from, and what stands about it on that
    // side is the thing itself: light that comes to a far side has gone through the thing's near wall once, wherever its
    // lamp stands, unless that is in the thing.
    bool far;
    float takes;  // what the near one takes of it
    float alike;  // how far the two face the same way, and so have the same in their way beside each other
    float apart;  // metres between them
    Lamp* every;
    bool many;
    ManyKnown known;
    uint2 lamps() { return found && many && at.lit ? known.lamps : ~0u; }
    float2 share(uint lamp) {
        const uint place = !many && (found || far) ? lampPlace(front->shares[side].where[lamp >> 2], lamp) : 0u;
        if ((place == 0u && !(many && (found || far))) || !at.lit) return 1.0;
        float2 there;
        if (many) there = hasLamp(known.lamps, lamp) ? known.share(lamp) : 0.0;
        else there = lampArrives(front->shares[side].part[(place - 1u) / 3u], front->shares[side].room, place, sPixel, at);
        if (!far) return there;
        return every[lamp].flags >> kLampWithinFrom == sThing + 1u ? 1.0 : lerp(float2(1.0), there, alike) * (1.0 - takes);
    }
    float3 thrown(Lit* lit) { return 0.0; }
    bool own(out float3 normal) {
        normal = at.normal;
#ifdef VIEW_LAYERS
        return found && (leans || any(sLayers.coatNormal != 0.0));
#else
        return found && leans;
#endif
    }
    Round around(Lit* lit, float up) {
        if (found) return roundIn(front->around[side], sPixel, at, leans, up);
        Round o = allArrives(up);
        if (!far) return o;
        const float4 part = roundIn(front->around[side], sPixel, at, false, at.normal.z).part, all = float4(openSky(at.normal.z), 1.0);
        const float open = lerp(1.0, saturate((part.x + part.y + part.z) / (all.x + all.y + all.z)), alike) * (1.0 - takes);
        // Of a fill a thing leaves t / 2R where it stands t off along a ray, which is their distance over R from all sides.
        const float reach = ((AroundLight*)(every + lit->lamps))->fill.w;
        o.part = float4(o.part.xyz * open, lerp(1.0, part.w, alike) * (1.0 - takes * saturate(1.0 - apart / max(reach, 1e-6))));
        o.opens.a.x *= open;
        return o;
    }
    Round behind(Lit* lit, float up) { if (found) return behindIn(front->behind[side], sPixel, at, leans, up); return allArrives(up); }
    float4 mirrored(Lit* lit) { return 0.0; }
}
float3 litRadiance<let NL : int>(Look d, float3 world, float3 nIn, bool front) {
    float3 n = normalize(nIn);
    const bool back = front == mirrors(d);
    if (back) n = -n;
    const float3 toEye = gScene.step.camPos.w > 0.5 ? normalize(gScene.step.camPos.xyz - world) : gScene.step.camBack.xyz;
#ifdef VIEW_MATERIALS
    if (sBent) n = towardsViewer(sNormal, toEye);
    Scattering s = metalRough(d.base.rgb, d.params.x, d.emission.w, d.emission.rgb, world, n, toEye, specularOf(d));
    s.width = widthInPixel(s.width, 0.0, sSpread);
#else
    Scattering s = metalRough(d.base.rgb, d.params.x, d.emission.w, d.emission.rgb, world, n, toEye, specularOf(d));
#endif
    if (isSheet(d)) asSheet(s, sSheet, d.params.x), asStraight(s, sStraight);
    Lit* lit = litOf(gScene.shaded);
    FrontArrives arriving = {};
    arriving.side = (d.meta.x & kFlagGlass) != 0u ? 1u : 0u;
    arriving.leans = leansBy(d.meta.x);
#ifdef VIEW_MATERIALS
    arriving.leans = arriving.leans || sBent;
#endif
    if (sDraw != kNoDraw && (lit->kinds & kFrontLit << arriving.side) != 0u) {
        arriving.front = frontOf(lit);
        const TrianglesOf whose = { gScene.shaded };
        arriving.found = frontSurface(arriving.front->surfaces[arriving.side], lit->camera, whose, sPixel, sDraw, sSamples, world, arriving.at);
        Surface before;
        if (back && (d.meta.y & kCasts) != 0u && nearSideOf(arriving.front->surfaces[arriving.side], whose, sPixel, sDraw, before)) {
            arriving.at = before, arriving.found = false, arriving.far = true;
            arriving.takes = d.base.a;
#ifdef VIEW_IMAGES
            const Chunk chunk = chunkAt(before.triangle - 1u);
            if (hasImages(chunk.looks)) {  // the near wall's own paint is in the light's way, and not this one's
                const Placed place = placeOf(gScene.runs, chunk.places, chunk.place, gScene.step);
                uint own;
                const Corners t = cornersIn(before.triangle - 1u, chunk, place, own);
                arriving.takes = saturate(sUnpainted * paintStops(lookOf(gScene.runs, chunk.looks, lookIn(chunk), gScene.step), place, gScene.draws, t, float2(sPixel) + 0.5, float2(gScene.step.size.xy)));
            }
#endif
            arriving.every = (Lamp*)(lit->camera + 1);
            arriving.apart = abs(dot(surfacePoint(lit->camera, sPixel, arriving.at) - world, arriving.at.flat));
            arriving.alike = saturate(5.0 * dot(arriving.at.normal, n) - 4.0);
        }
        arriving.many = (arriving.found || arriving.far) && (lit->kinds & kManyLit << 1) != 0u;
        if (arriving.many) arriving.known = manyAt(arriving.front->many[arriving.side], *lit->camera, sPixel, arriving.at, surfacePoint(lit->camera, sPixel, arriving.at));
    }
#ifdef VIEW_LAYERS
    return litLight(lit, s, layersHeld(n, any(sLayers.own != 0.0) ? normalize(sLayers.own) * (back ? -1.0 : 1.0) : n, back), n, gScene.step.env.rgb, 1.0 - d.params.z, sThing, arriving);
#else
    return litLight(lit, s, n, gScene.step.env.rgb, 1.0 - d.params.z, sThing, arriving);
#endif
}
#define sceneRadiance litRadiance
// A clear solid shows, at its pixel's nearest surface, what the rays through it have found (clear.slang); nothing of it that lies behind
// that is drawn. Where no rays are followed it is a thin film.
bool clearSolid(uint flags) { return (flags & (kFlagTranslucent | kFlagDisplay | kFlagGlass)) == kFlagGlass; }
float4 clearLight(Look d, float3 world, float3 nIn, bool front) {
    Lit* lit = litOf(gScene.shaded);
    if ((lit->kinds & kClearLit) == 0u) return float4(litRadiance<kLightsDynamic>(d, world, nIn, front), .25 * d.base.a);
    FrontLit* all = frontOf(lit);
    const TrianglesOf whose = { gScene.shaded };
    Surface at;
    if (!frontSurface(all->surfaces[2], lit->camera, whose, sPixel, sDraw, sSamples, world, at)) return 0.0;
    return float4(mirrorIn(all->clear, sPixel, at).rgb, d.base.a);
}
