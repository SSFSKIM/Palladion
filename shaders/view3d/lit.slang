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
    float3 turned;  // what that is more at the place in the pixel that is lit
    ManyKnown known;
#ifdef VIEW_AROUND
    float4 whole;  // allRound's `closed`
#endif
    uint2 lamps() { return (lit->kinds & kManyLit) != 0u && at.lit ? known.lamps : ~0u; }
    float2 share(uint lamp) {
        if ((lit->kinds & kManyLit) != 0u) return at.lit ? known.share(lamp) : 1.0;
        return shareAt(lit, lamp, p, at);
    }
    float3 thrown(Lit* lit) { return thrownIn(lit->thrown, p, at); }
    bool own(out float3 normal) {
        normal = any(turned != 0.0) ? normalize(at.normal + turned) : at.normal;
#ifdef VIEW_LAYERS
        return leans || any(sHeld.coatNormal != at.normal);
#else
        return leans;
#endif
    }
#ifdef VIEW_AROUND
    Round around(Lit* lit, float up) { return roundIn(lit->around, p, at, leans, up); }
    float4 mirrored(Lit* lit) { return mirrorIn(lit->mirror, p, at); }
    float4 closed() { return whole; }
    uint stands(Lit* lit) { return uint64_t(lit->mirror.rest) != 0u && at.index == kFirstSurface ? lit->mirror.stands.Load(int3(p, 0)) : 0u; }
    Come comes(Lit* lit) { return comeIn(lit->mirror, p, lit->camera->width, lit->camera->width * lit->camera->height, at); }
#endif
};

#ifdef VIEW_MATERIALS
// Where a pixel's record is that of two materials of the surface (packedPair), what it says, else 0; and which of the two is asked for.
static uint sPair;
static uint sTurn;
#endif

// What is polished and bent within a pixel sends the mean of what its places send, each by its own normal. One wider lobe instead
// (widthInPixel) has as much light on the whole, but spreads a glint over the pixels about it, and lets it come and go by a fifth as the
// thing moves by less than a pixel, where the truth holds within a fiftieth (a ball of 20 pixels, roughness .12): 4 places halve
// that, and each doubling again. 16 of them show the glints of a ring of metal nearly as 256 do (LitGpu.AGlintNarrower...).
static const float kBentBelow = 0.24;  // the widest that is asked: a gloss as rough as things have without a word (.5) isn't
// A lamp as large as the sun in the sky, or larger, is mirrored over several pixels where the normal turns by less than this from one
// to the next: there one lobe as wide as that shows it alike.
static const float kEvenTurn = 0.005;
struct Bent {  // the Scattering that scatteringOf gave last
    TurningNormal turns;  // `apart` 0: it isn't bent, or not polished
    float width;          // its own, without that
    uint places;          // that are to be asked for; 1: it alone, whose width holds how it turns
    float spread;         // how far they lie from the pixel's middle, of the whole way: 0 where one is about to do, so that no line shows there
    // What the normal is more at a place, told from the pixel's middle.
    float3 leans(float2 at) { return turns.x * at.x + turns.y * at.y; }
    // How far a place's share of the pixel's normals lies apart, thrice over: so wide its lobe reaches half way to the next place's, and
    // the light holds within a tenth where it would come and go by a third.
    float apart() { return turns.apart * (1.0 - spread * spread * (1.0 - 3.0 * lerp(1.0 / float(places * places), 1.0 / float(places), turns.round))); }
};
static Bent sBent;
// `s` as it is at a place of the pixel; false where that looks away from the eye.
bool bentTo(Scattering s, float2 at, out Scattering o) {
    o = s;
    const float3 n = s.normal + sBent.leans(at);
    if (!(dot(n, s.toEye) > 1e-3 * length(n))) return false;
    o.normal = normalize(n), o.nv = viewCosine(o.normal, o.toEye);
    return true;
}
// The `i`th of the places, from the pixel's middle: `i` along the way in which the normal turns most, each with as much of the pixel, so
// that a tube is asked at as many of its normals as there are places, however it lies; and across it no two alike.
float2 placeIn(uint i) {
    const float n = float(sBent.places), u = (float(i) + .5) / n, v = (float(reversebits(i) >> (32u - firstbithigh(sBent.places))) + .5) / n;
    const float2 way = abs(sBent.turns.most);
    const bool upright = way.y > way.x;
    const float a = max(way.x, way.y), b = max(min(way.x, way.y), 1e-4), half = min(u, 1.0 - u);
    // How far from the corner, along that way, so much of the square is left behind; then a place on the chord there.
    const float past = half < .5 * b / a ? sqrt(2.0 * a * b * half) : a * half + .5 * b, along = (u < .5 ? -1.0 : 1.0) * (.5 * (a + b) - past);
    const float y = lerp(max((along - .5 * a) / b, -.5), min((along + .5 * a) / b, .5), v), x = (along - b * y) / a;
    return select(sBent.turns.most < 0.0, -1.0, 1.0) * (upright ? float2(y, x) : float2(x, y));
}
// What the surface scatters at its point, by its draw and by what its images or its shader say there; whether one of them
// leans it from its normal; and how much of the light from all round they let to it. Not of one that has its light already, which is d.base's colour,
// nor of one whose shader has said its picture, `alone`: that is d.emission, light or, with a w of 0, as it is shown.
// `lit`: what a package's shader made of it lies there.
Scattering scatteringOf(SurfaceCamera* camera, Lit* lit, Surface f, int2 p, out Look d, out bool leans, out float open, out bool alone) {
    const Chunk chunk = chunkOf(SHADED, f.triangle);
    d = lookOf(chunk);
    leans = leansBy(chunk.looks);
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
            return (Scattering)0;
        }
        d.base.rgb = r.base, d.params.x = r.metal, d.emission = float4(r.emitted, r.roughness);
        open = r.open, spread = r.spread;
        if (r.bent) normal = towardsViewer(r.normal, toEye), leans = true;
    }
#endif
    Scattering s = metalRough(d.base.rgb, d.params.x, d.emission.w, d.emission.rgb, at, normal, toEye, specularOf(d));
    // The highlight of what is polished and bent is as wide as the pixel's own normals lie apart too, or it would come and go as
    // the thing moves. A rough one's is wider than that but where the thing is a few pixels large.
    sBent = (Bent)0, sBent.places = 1u;
    float narrow = s.width;
#ifdef VIEW_LAYERS
    if (sLayers.coat > 0.0) narrow = min(narrow, sLayers.coatRoughness * sLayers.coatRoughness);
#endif
    if (narrow < kBentBelow) {
        const Placed place = placeOf(chunk);
        TurningNormal t = turningAt(cornersOf(f.triangle, chunk, place), place, float2(p) + f.place, pictureSize());
        // Of a part of the pixel as much less.
        const float side = sqrt(.25 * float(countbits(f.samples))) * (dot(place.normal(cornersOf(f.triangle, chunk, place).normal(float3(1.0 / 3.0))), f.normal) < 0.0 ? -1.0 : 1.0);
        t.x *= side, t.y *= side, t.apart *= side * side * saturate(4.0 - 4.0 / kBentBelow * narrow);
        sBent.turns = t;
        const float much = t.apart / (max(narrow, kEvenTurn) * max(narrow, kEvenTurn));
        if (much > .25) sBent.places = much < 2.0 ? 4u : much < 12.0 ? 8u : 16u, sBent.spread = smoothstep(.25, 1.0, much);
    }
#ifdef VIEW_MATERIALS
    s.width = widthInPixel(s.width, 0.0, spread);
#endif
    sBent.width = s.width, s.width = widthInPixel(s.width, sBent.turns.apart, 0.0);
#ifdef VIEW_LAYERS
    sHeld = layersHeld(normal, f.normal, turned);
    sHeld.apart = sBent.turns.apart;
#endif
    return s;
}

#ifdef VIEW_AROUND
// The sky that `s` mirrors, whole, as a mirror's rays leave out what is shut of it: mirror.slang's closedSky.
float3 closedSkyOf(Lit* lit, Scattering s) {
    AroundLight* around = (AroundLight*)((Lamp*)(lit->camera + 1) + lit->lamps);
    uint4* shapes = (uint4*)(around + 1);
    GlintLight* glints = (GlintLight*)(uint64_t(shapes) + uint64_t(kLobeTableBytes));
    const bool apart = (lit->kinds & kApart) != 0u;
    const LobeTableAt table = { shapes };
    Lobe lobe = lobeOf(s);
    shapeLobe(lobe, s, table);
#ifdef VIEW_LAYERS
    if (s.widthAlong > 0.0) lobe = drawnLobe(s, (DrawnCell*)(glints + (apart ? 1 : 0)));
#endif
    return skyMirrored(around, apart, glints, s, lobe) / max(withBounces(lobe.reflected, lobe.bounces), 1e-6);
}
#endif

// Radiance with alpha 1, or display-linear light with alpha 0, rounded to halves as a target would keep them.
float4 surfaceLight(Lit* lit, Surface f, int2 p) {
    Look d;
    bool leans, alone;
    float open;
    Scattering s = scatteringOf(lit->camera, lit, f, p, d, leans, open, alone);
    s.emitted *= 1.0 - asfloat(d.meta.z);  // the rest comes from the air before it (scene/description.h, Material::in_air)
#ifdef VIEW_MATERIALS
    if (alone) return float4(roundHalf3(d.emission.rgb), d.emission.w);
#endif
    if (!f.lit) return float4(roundHalf3(d.base.rgb), ownLight(chunkOf(SHADED, f.triangle).looks) ? 1.0 : 0.0);
    ArrivesAt arriving = { lit, f, p, leans };
    arriving.turned = 0.0;
    if ((lit->kinds & kManyLit) != 0u) arriving.known = manyAt(lit->many, *lit->camera, p, f, s.position);
    const uint places = sBent.places;
    const float apart = sBent.apart(), spread = sBent.spread;
    Scattering one = s;
#ifdef VIEW_LAYERS
    Layers over = sHeld;
#endif
#ifdef VIEW_AROUND
    arriving.whole = 0.0;
    if (places != 1u && arriving.mirrored(lit).w > 0.0) {
        Scattering all = s;
#ifdef VIEW_LAYERS
        if (sHeld.coat > 0.0) all = layersOver(s, sHeld).coat, all.f0 *= sHeld.coat, all.f90 *= sHeld.coat;
        else all = drawnOut(s, sHeld);
#endif
        arriving.whole = float4(closedSkyOf(lit, all), 1.0);
    }
#endif
    float3 light = 0.0;
    float some = 0.0;
    [loop] for (uint i = 0u; i <= places; ++i) {
        arriving.turned = 0.0;
        if (i == places) {  // normals that look away from the eye all over the pixel, as on a cap that shares its corners' with a side
            if (some > 0.0) break;
            one = s;
#ifdef VIEW_LAYERS
            over = sHeld;
#endif
        } else if (places != 1u) {
            const float2 at = placeIn(i) * spread;
            if (!bentTo(s, at, one)) continue;
            one.width = widthInPixel(sBent.width, apart, 0.0), arriving.turned = sBent.leans(at);
#ifdef VIEW_LAYERS
            const float3 leans = sBent.leans(at), along = sHeld.along - one.normal * dot(one.normal, sHeld.along);
            over.coatNormal = normalize(sHeld.coatNormal + leans), over.along = along * rsqrt(max(dot(along, along), 1e-12)), over.apart = apart;
#endif
        }
        light += litLight(lit, one,
#ifdef VIEW_LAYERS
                          over,
#endif
                          f.flat, SHADED->step[0].env.rgb, open, drawOf(SHADED, f.triangle), arriving);
        some += 1.0;
    }
    return float4(roundHalf3(some > 1.0 ? light / some : light), 1.0);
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
    if (k.y >> 28 != 1u || (s.x >> 22 & 127u) != 15u) return false;  // several, or not all of the samples, or a point at one of them
    Surface f;
    f.depth = asfloat(k.x), f.flat = fromOctahedral(k.y, 14), f.normal = fromOctahedral(s.x, 11);
    f.samples = f.seen = 15u, f.place = 0.5;
    f.lit = isLit(s), f.back = false, f.lift = 0.0, f.triangle = s.y, f.index = kFirstSurface;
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
