// The colours of a view's pixels from their surfaces (surfaces.slang) and from how much of each lamp arrives at them
// (shadows/arrives.slang): engine.lit3d's shading, in the place of shade.slang's, which shades triangles without shadow.
// Each surface is shaded once, at its own point and normal, with the lamps' own functions (light/lamps.slang).
#pragma once
#ifdef VIEW_MATERIALS
import palladion.shader;
#endif
#include "lamps_of.slang"
#include "moved_place.slang"
#ifndef MOVED_OF
#define MOVED_OF lit->moved  // where the view's hits were moved to, or null
#endif
#ifndef MATERIAL_OF
#define MATERIAL_OF lit  // what has the three words of Lit that say where the records of a package's materials are
#endif

#ifdef VIEW_LAYERS
static Layers sHeld;  // what lies over the surface whose Scattering scatteringOf gave last
#endif
struct ArrivesAt : IArriving {
    Lit* lit;
    Surface at;
    int2 p;
    bool leans;  // an image or a shader leans the surface from its normal
    ManyKnown known;
    uint2 lamps() { return (lit->kinds & kManyLit) != 0u && at.lit ? known.lamps : ~0u; }
    float2 share(uint lamp) {
        if ((lit->kinds & kManyLit) != 0u) return at.lit ? known.share(lamp) : 1.0;
        return shareAt(lit, lamp, p, at);
    }
    float3 thrown(Lit* lit) { return thrownIn(lit->thrown, p, at); }
    bool own(out float3 normal) {
        normal = at.normal;
#ifdef VIEW_LAYERS
        return leans || any(sHeld.coatNormal != at.normal);
#else
        return leans;
#endif
    }
#ifdef VIEW_AROUND
    Round around(Lit* lit, float up) { return roundIn(lit->around, p, at, leans, up); }
    Round behind(Lit* lit, float up) { return behindIn(lit->behind, p, at, leans, up); }
    float4 mirrored(Lit* lit) { return mirrorIn(lit->mirror, p, at); }
#endif
};

#ifdef VIEW_MATERIALS
// Where a pixel's record is that of two materials of the surface (packedPair), what it says, else 0; and which of the two is asked for.
static uint sPair;
static uint sTurn;
#endif

#if defined(VIEW_IMAGES) && defined(VIEW_MATERIALS)
static float sPainted = 0.0;  // of one whose shader has said its picture: how much of it paint covers, whose Scattering scatteringOf gave
#endif
// What the surface scatters at its point, by its draw and by what its images or its shader say there; whether one of them
// leans it from its normal; and how much of the light from all round they let to it. Not of one that has its light already, which is d.base's colour,
// nor of one whose shader has said its picture, `alone`: that is d.emission, light or, with a w of 0, as it is shown.
// `lit`: what a package's shader made of it lies there.
Scattering scatteringOf(SurfaceCamera* camera, Lit* lit, Surface f, int2 p, out Look d, out bool leans, out float open, out bool alone) {
    const Chunk chunk = chunkOf(SHADED, f.triangle);
    forgetMarks();
    d = lookOf(chunk);
    leans = leansBy(chunk.looks);
#if defined(VIEW_IMAGES) && defined(VIEW_MATERIALS)
    sPainted = 0.0;
#endif
#ifdef VIEW_LAYERS
    sLayers = (LayersHere)0;
    bool turned = false;
#endif
    float3 normal = f.normal;
    if (d.meta.w != 0u || hasImages(chunk.looks)) {  // what is linear over the triangle; the surface's point may lie past its edge
        const Placed place = placeOf(chunk);
        const Corners t = cornersOf(f.triangle, chunk, place);
        float3 moved = t.shares(float2(p) + f.place, pictureSize());  // the shares of the surface's point, and then of the place that it was moved to
        const bool onto = unpackMoved(movedWord(MOVED_OF, uint2(pictureSize()), f, p), moved);
        if (d.meta.w != 0u) {
            float3 wx, wy;
            const float3 w = sharesAt(t, float2(p) + f.place, pictureSize(), wx, wy);
            d.base.rgb = surfaceColour(d, dot(d.base.rgb, t.point(onto ? moved : nearestIn(w, wx, wy))) + d.params.y);
        }
        float3 leant;
        if (hasImages(chunk.looks) && wearImages(d, place, SHADED->draws, t, float2(p) + f.place, pictureSize(), leant, onto, moved, t.front == place.mirrored ? -f.normal : f.normal)) {
            normal = normalize(leant);
            if (t.front == place.mirrored) normal = -normal;
        }
#ifdef VIEW_LAYERS
        turned = t.front == place.mirrored;
#endif
    }
    holdMaterial(d);
    open = 1.0 - d.params.z, alone = false;
    if (!f.lit) return (Scattering)0;
    const float3 at = surfacePoint(camera, p, f);
    const float3 toEye = SHADED->step[0].camPos.w > 0.5 ? normalize(SHADED->step[0].camPos.xyz - at) : SHADED->step[0].camBack.xyz;
#ifdef VIEW_MATERIALS
    float spread = 0.0;
    if (wearsShader(d)) {
        // Past the room for the others the frame is drawn again.
        uint4 words = f.index == kFirstSurface ? MATERIAL_OF->materialFirst.Load(int3(p, 0)) : f.index < MATERIAL_OF->materialRoom ? MATERIAL_OF->materialRest[f.index] : 0u;
        if (isPair(words)) sPair = words.x, words = words.y + sTurn < MATERIAL_OF->materialRoom ? MATERIAL_OF->materialRest[words.y + sTurn] : 0u;
        const MaterialRecord r = unpackMaterial(words, normal);
        if (r.alone) {
            d.emission = float4(r.emitted, r.shown ? 0.0 : 1.0), alone = true;
#ifdef VIEW_IMAGES
            if (sMarked.any) {  // its picture, with paint on it that is lit as paint is
                d.emission.rgb = r.shown ? painted(sMarked, d.emission.rgb, false) : toLight(fromLight(d.emission.rgb) * sMarked.times) + sMarked.glow;
                const MarkedPaint on = paintOf(sMarked);
                if (!r.shown && on.covers > 0.0) {
                    Look paint = d;
                    paint.base.rgb = toLight(on.base), paint.params = float4(on.metal, paint.params.yz, 0.0), paint.emission = float4(0.0, 0.0, 0.0, on.rough);
                    sPainted = on.covers;
#ifdef VIEW_LAYERS
                    sHeld = layersHeld(normal, f.normal, turned);
#endif
                    return metalRough(paint.base.rgb, paint.params.x, paint.emission.w, paint.emission.rgb, at, normal, toEye, specularOf(paint));
                }
            }
#endif
            return (Scattering)0;
        }
        d.base.rgb = r.base, d.params.x = r.metal, d.emission = float4(r.emitted, r.roughness);
#ifdef VIEW_IMAGES
        if (sMarked.any) wearMarks(d, sMarked, true);
#endif
        open = r.open, spread = r.spread;
        if (r.bent) normal = towardsViewer(r.normal, toEye), leans = true;
    }
#endif
    Scattering s = metalRough(d.base.rgb, d.params.x, d.emission.w, d.emission.rgb, at, normal, toEye, specularOf(d));
    if (isSheet(d)) asSheet(s, sSheet, d.params.x), asStraight(s, sStraight);
#ifdef VIEW_MATERIALS
    s.width = widthInPixel(s.width, 0.0, spread);
#endif
#ifdef VIEW_LAYERS
    sHeld = layersHeld(normal, f.normal, turned);
#endif
    return s;
}

// Radiance with alpha 1, or display-linear light with alpha 0, rounded to halves as a target would keep them.
float4 surfaceLight(Lit* lit, Surface f, int2 p) {
    Look d;
    bool leans, alone;
    float open;
    Scattering s = scatteringOf(lit->camera, lit, f, p, d, leans, open, alone);
    s.emitted *= 1.0 - asfloat(d.meta.z);  // the rest comes from the air before it (scene/description.h, Material::in_air)
#ifdef VIEW_MATERIALS
#ifdef VIEW_IMAGES
    if (alone && sPainted == 0.0)
#else
    if (alone)
#endif
        return float4(roundHalf3(underShade(d.emission.rgb, d.emission.w == 0.0)), d.emission.w);
#endif
    if (!f.lit) {
        const bool light = ownLight(chunkOf(SHADED, f.triangle).looks);
        return float4(roundHalf3(underShade(d.base.rgb, !light)), light ? 1.0 : 0.0);
    }
    ArrivesAt arriving = { lit, f, p, leans };
    if ((lit->kinds & kManyLit) != 0u) arriving.known = manyAt(lit->many, *lit->camera, p, f, s.position);
    float3 light = litLight(lit, s,
#ifdef VIEW_LAYERS
                                       sHeld,
#endif
                                       f.flat, SHADED->step[0].env.rgb, open, drawOf(SHADED, f.triangle), arriving);
#if defined(VIEW_IMAGES) && defined(VIEW_MATERIALS)
    if (alone) light = d.emission.rgb + light * sPainted;
#endif
    return float4(roundHalf3(underShade(light)), 1.0);
}

#ifdef VIEW_MATERIALS
// What a sample that two lights fall in is to have, so that it looks about as their mean does after a picture's curve. Of light and of a
// colour that no look touches there is no middle.
float4 mixedLight(float4 a, float4 b, float share) {
    if (share <= 0.0) return a;
    if (a.w != b.w) return share < 0.5 ? a : b;
    if (a.w == 0.0) return lerp(a, b, share);
    const float3 x = max(a.rgb, 0.0), y = max(b.rgb, 0.0), m = lerp(x / (1.0 + x), y / (1.0 + y), share);
    return float4(roundHalf3(m / max(1.0 - m, 1e-6)), a.w);
}
#endif

// Of a pixel whose four samples see one surface, or nothing: what litSamples gives of each. False for another pixel.
bool litWhole(Shaded* shaded, int2 p, float3 background, out float4 colour, out uint draw) {
    Lit* lit = litOf(shaded);
    colour = float4(background, 0.0);
    draw = 0u;
    const Surfaces surfaces = lit->surfaces;
    const uint2 k = surfaces.k.Load(int3(p, 0));
    if (k.y >> 28 == 0u) return true;
    const uint2 s = surfaces.s.Load(int3(p, 0));
    if (k.y >> 28 != 1u || samplesCode(s.x) != 15u) return false;  // several, or not all of the samples, or a point at one of them
    Surface f;
    f.depth = asfloat(k.x), f.flat = fromOctahedral(k.y, 14), f.normal = fromOctahedral(s.x, 11);
    f.samples = f.seen = 15u, f.place = 0.5;
    f.lit = isLit(s), f.back = false, f.sheet = isThrough(s), f.lift = 0.0, f.triangle = s.y, f.index = kFirstSurface;
#ifdef VIEW_MATERIALS
    sPair = 0u, sTurn = 0u;
#endif
    colour = surfaceLight(lit, f, p);
#ifdef VIEW_MATERIALS
    if (sPair != 0u) return false;
#endif
    draw = drawOf(shaded, f.triangle) + 1u;
    return true;
}

// The colours of a pixel's four samples; `background`, which is display-linear, where nothing opaque is. And the
// draw that the first of them sees, one more than its number: 0 where there is none.
#ifdef VIEW_AIR
static float litAlong[4];  // and how far along the view each sample's surface lies: 0 where there is none
#endif
void litSamples(Shaded* shaded, int2 p, float3 background, out float4 colour[4], out uint draw) {
    Lit* lit = litOf(shaded);
    [ForceUnroll] for (uint s = 0; s < 4; ++s) colour[s] = float4(background, 0.0);
#ifdef VIEW_AIR
    [ForceUnroll] for (uint s = 0; s < 4; ++s) litAlong[s] = 0.0;
#endif
    draw = 0u;
    const Surfaces surfaces = lit->surfaces;
    const uint count = surfaceCount(surfaces, p);
#ifdef VIEW_MATERIALS
    sPair = 0u, sTurn = 0u;
    float4 other = 0.0;
#endif
    for (uint k = 0; k < count; ++k) {
        const Surface f = surfaceAt(surfaces, p, k);
        const float4 c = surfaceLight(lit, f, p);
#ifdef VIEW_MATERIALS
        // Two materials share the samples that see their surface out among them, and at most one sample has both: so the picture's curve
        // goes over the light of each.
        if (sPair != 0u && sTurn == 0u) {
            other = c, sTurn = 1u, --k;
            continue;
        }
        float second = sPair != 0u ? float(sPair & 15u) / 16.0 * float(countbits(f.samples)) : 8.0;
        sPair = 0u, sTurn = 0u;
#endif
        [ForceUnroll] for (uint s = 0; s < 4; ++s)
            if ((f.samples >> s & 1u) != 0u) {
#ifdef VIEW_MATERIALS
                colour[s] = second >= 1.0 ? c : mixedLight(other, c, max(second, 0.0));
                second -= 1.0;
#else
                colour[s] = c;
#endif
#ifdef VIEW_AIR
                litAlong[s] = f.depth;
#endif
            }
        if ((f.samples & 1u) != 0u) draw = drawOf(shaded, f.triangle) + 1u;
    }
}
