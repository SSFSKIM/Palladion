// The colour of an opaque surface at a pixel, from the number of a triangle that ids.slang has drawn there: what the
// raster's fragment would have made of it, once for each different triangle of the pixel, and at its centre as there.
//
// A triangle's number is one more than its place among the frame's (its opaque ones first), which are counted in chunks of
// 1 << bits: a draw begins a chunk, so a chunk is of one draw (view.h's number_triangles and DrawSet).
//
// The includer has tier1_scene.slang's records and defines SHADED, a Shaded*.
#pragma once
#include "places.slang"
struct Chunk {
    uint draw;
    uint place;    // in the numbers of the run that `places` names: of what stands once, the draw
    uint looks;    // the draw's run, over its flags (places.slang)
    uint places;   // the place's, over the same flags
    uint mesh;     // which of Shaded's
    uint indices;  // the first of the chunk's, among the mesh's
    uint triangles;
};
// Which of its run's looks it has.
PER_PIXEL uint lookIn(Chunk c) { return ((c.looks ^ c.places) >> kRunFrom) == 0u ? c.place : c.draw; }
struct Mesh {
    uint* vertices;  // six words each: a position and a normal
    uint* indices;
};
struct Words { uint* words; };
// What a view's kernels shade from. The addresses are known only while a frame is recorded: addresses.slang writes this,
// and after it a Mesh for each mesh and for each surface given as a formula.
struct Shaded {
    StepUniforms* step;
    DrawRec* draws;  // tier1_scene.slang's, of what is no surface
    Run* runs;
    Chunk* chunks;
    Chunk* more;     // those after the first `count`: of the cards read as pictures, whose records (card_picture.slang) follow
    Chunk* copies;   // and those after them (copies.slang)
    uint bits;
    uint count;
    uint pictures;   // of `more`
    uint pad;
};

Chunk* chunkIn(Shaded* v, uint id) {
    const uint k = (id - 1u) >> v->bits;
    if (k < v->count) return v->chunks + k;
    const uint after = k - v->count;
#ifdef VIEW_CARDS
    if (after < v->pictures) return v->more + after;
#endif
    return v->copies + (after - v->pictures);
}
Chunk chunkOf(Shaded* v, uint id) { return *chunkIn(v, id); }
uint drawOf(Shaded* v, uint id) { return chunkIn(v, id)->draw; }

#ifdef SHADED
#include "shading.slang"
#ifdef VIEW_CARDS
#include "card_picture.slang"
#endif
#include "images.slang"
float2 pictureSize() { return float2(SHADED->step[0].size.xy); }
Look lookOf(Chunk c) { return lookOf(SHADED->runs, c.looks, lookIn(c), SHADED->step); }
Placed placeOf(Chunk c) { return placeOf(SHADED->runs, c.places, c.place, SHADED->step); }
Corners cornersOf(uint id, Chunk chunk, Placed place) {
    const Mesh mesh = ((Mesh*)(SHADED + 1))[chunk.mesh];
    uint* at = mesh.indices + chunk.indices + 3u * ((id - 1u) & ((1u << SHADED->bits) - 1u));
    return cornersAt(mesh.vertices, uint3(at[0], at[1], at[2]), place, SHADED->step);
}

// Radiance with alpha 1, or display-linear light with alpha 0, rounded to halves as a target would keep them, at a place in
// the pixel. `within`: at the triangle's nearest point, where the place lies past its sides, and with `given` for its normal,
// before images lean it, where that isn't zero.
float4 triangleColour<let within : bool>(uint id, int2 p, float2 there, float3 given) {
    const Chunk chunk = chunkOf(SHADED, id);
#ifdef VIEW_CARDS
    if (chunk.mesh == kCardChunk) {  // an opaque tile, or a pixel beside one: its alpha is one but for rounding
        const float4 c = cardPicture(SHADED, chunk.indices, uint2(p));
        return float4(roundHalf3(c.rgb / max(c.a, 1.0 / 65536.0)), 0.0);
    }
#endif
    Look d = lookOf(chunk);
    const bool display = (chunk.looks & kFlagDisplay) != 0u;
    const bool images = hasImages(chunk.looks);
    if (display && d.meta.w == 0u && !images) return float4(roundHalf3(saturate(d.base.rgb)), 0.0);
    const Placed place = placeOf(chunk);
    const Corners t = cornersOf(id, chunk, place);
    d.meta.y = place.mirrored ? 1u : 0u;
    float3 w = t.shares(float2(p) + there, pictureSize());
    if (within) w = max(w, 0.0), w /= max(w.x + w.y + w.z, 1e-30);
    const float3 at = t.point(w);
    d.base.rgb = surfaceColour(d, d.meta.w == 0u ? 0.0 : dot(d.base.rgb, at) + d.params.y);
    float3 normal = within && any(given != 0.0) ? given : place.normal(t.normal(w)), leant;
    if (images && wearImages(d, place, SHADED->draws, t, float2(p) + there, pictureSize(), leant)) normal = leant;
    holdMaterial(d);
    if (display) return float4(roundHalf3(d.base.rgb), 0.0);
    return float4(roundHalf3(sceneRadiance<kLightsDynamic>(d, place.point(at), normal, t.front)), 1.0);
}

float4 triangleColour(uint id, int2 p) { return triangleColour<false>(id, p, float2(0.5), float3(0)); }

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
        [ForceUnroll] for (uint s = 0; s < 4; ++s)
            if (id[s] == which) {
                colour[s] = c;
                todo &= ~(1u << s);
            }
    }
}
#endif
