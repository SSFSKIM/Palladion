// The colour of an opaque surface at a pixel, from the number of a triangle that ids.slang has drawn there: what the
// raster's fragment would have made of it, once for each different triangle of the pixel, and at its centre as there.
//
// The includer has tier1_scene.slang's records and defines SHADED, a Shaded*.
#pragma once
#include "triangles.slang"

#ifdef SHADED
#include "shading.slang"
#ifdef VIEW_WHOLE_LAMPS
#include "whole_lamps.slang"
#endif
#ifdef VIEW_CARDS
#include "card_picture.slang"
#endif
#include "images.slang"
float2 pictureSize() { return float2(SHADED->step[0].size.xy); }
Look lookOf(Chunk c) { return lookOf(SHADED->runs, c.looks, lookIn(c), SHADED->step); }
// Of that look, meta.y alone.
uint lookWord(Chunk c) {
    Run* r = SHADED->runs + (c.looks >> kRunFrom);
    return r->looks[lookIn(c) - r->first].meta.y;
}
Placed placeOf(Chunk c) { return placeOf(SHADED, c); }
Corners cornersOf(uint id, Chunk chunk, Placed place) { return cornersOf(SHADED, id, chunk, place); }

// Radiance with alpha 1, or display-linear light with alpha 0, rounded to halves as a target would keep them.
float4 triangleColour(uint id, int2 p) {
    const Chunk chunk = chunkOf(SHADED, id);
#ifdef VIEW_CARDS
    if (chunk.mesh == kCardChunk) {  // an opaque tile, or a pixel beside one: its alpha is one but for rounding
        const float4 c = cardPicture(SHADED, chunk.indices, uint2(p));
        return float4(roundHalf3(c.rgb / max(c.a, 1.0 / 65536.0)), 0.0);
    }
#endif
    forgetMarks();
    Look d = lookOf(chunk);
    const bool display = (chunk.looks & kFlagDisplay) != 0u;
    const bool images = hasImages(chunk.looks);
    if (display && d.meta.w == 0u && !images) return float4(roundHalf3(saturate(d.base.rgb)), 0.0);
    const Placed place = placeOf(chunk);
    const Corners t = cornersOf(id, chunk, place);
    d.meta.y |= place.mirrored ? 1u : 0u;
    const float3 w = t.shares(float2(p) + 0.5, pictureSize()), at = t.point(w);
    d.base.rgb = surfaceColour(d, d.meta.w == 0u ? 0.0 : dot(d.base.rgb, at) + d.params.y);
    float3 normal = place.normal(t.normal(w)), leant;
    if (images && wearImages(d, place, SHADED->draws, t, float2(p) + 0.5, pictureSize(), leant)) normal = leant;
    holdMaterial(d);
    if (display) return float4(roundHalf3(underShade(d.base.rgb, !ownLight(chunk.looks))), ownLight(chunk.looks) ? 1.0 : 0.0);
#ifdef VIEW_WHOLE_LAMPS
    if (SHADED->step[0].whole != 0u) {
        // The two differences that the raster takes across the pixel's quad, on this triangle's plane.
        const float2 by = float2(1 - 2 * (p & 1));
        const float3 dx = t.point(t.shares(float2(p) + 0.5 + float2(by.x, 0), pictureSize())) - at;
        const float3 dy = t.point(t.shares(float2(p) + 0.5 + float2(0, by.y), pictureSize())) - at;
        const PixelOn pixel = { place.way(dx) * by.x, place.way(dy) * by.y };
        return float4(roundHalf3(underShade(wholeRadiance<kLightsDynamic>(d, place.point(at), normal, t.front, chunk.draw, pixel))), 1.0);
    }
#endif
    return float4(roundHalf3(underShade(sceneRadiance<kLightsDynamic>(d, place.point(at), normal, t.front))), 1.0);
}

// The colours of a pixel's four samples; `background`, which is display-linear, where nothing opaque is drawn.
void sampleColours(uint id[4], int2 p, float3 background, out float4 colour[4]) {
    uint todo = 15u;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        colour[s] = float4(background, 0.0);
        if (id[s] == 0u) todo &= ~(1u << s);
    }
    while (todo != 0u) {
        const uint first = firstbitlow(todo), which = id[first];
        const float4 c = triangleColour(which, p);
        colour[first] = c;
        todo &= ~(1u << first);  // whatever the target reads the second time: a loop without an end hangs the card
        [ForceUnroll] for (uint s = 0; s < 4; ++s)
            if (id[s] == which) {
                colour[s] = c;
                todo &= ~(1u << s);
            }
    }
}
#endif
