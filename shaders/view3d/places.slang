// Where a frame's draws stand and what they look like, apart from one another and from the camera: what does neither move
// nor change lies on the device once, and what does is written for the step (cpp's view.h, FrameData). A draw's matrix is
// put together where it is read. The includer has tier1_scene.slang's records.
//
// Draws come in runs, each with its places and its looks wherever they lie, and draws are counted through all runs. A
// chunk of triangles (shade.slang) says in which runs its two are.
#pragma once
#ifndef PER_PIXEL  // [ForceInline] where a call is a cost (tile_draw.slang)
#define PER_PIXEL
#endif
struct Place {
    float turn[9];  // the matrix without the translation, column after column
    float high[3];  // the translation in the scene's world: the sum of these and of
    float low[3];   // what a float leaves out
    uint word;      // 1: the matrix mirrors. The other bits are its writer's
};
struct Run {
    Place* places;
    Look* looks;   // not pre-exposed, and meta.y without its bit 0: whether it mirrors on the screen is the place's
    uint first;    // the draw of the first place and look
    uint pad;
};
static const uint kRunFrom = 12u;           // of Chunk::looks and places: the run, over the flags of its draw
static const uint kFlagDoubleSided = 512u;  // among them, which are meta.x's below its images,
static const uint kFlagColoured = 1024u;    // whether meta.w is its colours by value

// A draw at a step, seen from the step's origin.
struct Placed {
    float3 x, y, z, at;
    float side;     // -1 where the matrix mirrors
    bool mirrored;  // its front faces wind clockwise on the screen
    PER_PIXEL float3 way(float3 v) { return x * v.x + y * v.y + z * v.z; }
    PER_PIXEL float3 point(float3 p) { return x * p.x + y * p.y + z * p.z + at; }
    // By the inverse transpose of the matrix, but for its size; of one that lies in a plane, that plane's.
    PER_PIXEL float3 normal(float3 n) {
        const float3 most = max(max(abs(x), abs(y)), abs(z));
        const float by = 1.0 / max(max(max(most.x, most.y), most.z), 1e-30);
        const float3 a = x * by, b = y * by, c = z * by;
        return (cross(b, c) * n.x + cross(c, a) * n.y + cross(a, b) * n.z) * side;
    }
};
PER_PIXEL Placed placedAt(Place* place, StepUniforms* step) {
    const Place p = *place;
    Placed o;
    o.x = float3(p.turn[0], p.turn[1], p.turn[2]);
    o.y = float3(p.turn[3], p.turn[4], p.turn[5]);
    o.z = float3(p.turn[6], p.turn[7], p.turn[8]);
    // The high parts of two places near each other leave no rest.
    precise float3 high = float3(p.high[0], p.high[1], p.high[2]) - step->originHigh;
    precise float3 low = float3(p.low[0], p.low[1], p.low[2]) - step->originLow;
    precise float3 at = high + low;
    o.at = at;
    o.side = (p.word & 1u) != 0u ? -1.0 : 1.0;
    o.mirrored = (p.word & 1u) != step->mirrored;
    return o;
}
PER_PIXEL Placed placeOf(Run* runs, uint run, uint place, StepUniforms* step) {
    const Run r = runs[run >> kRunFrom];
    return placedAt(r.places + (place - r.first), step);
}
// `draw`: or the place, of a copy with a look of its own (shade.slang, lookIn).
PER_PIXEL Look lookOf(Run* runs, uint run, uint draw, StepUniforms* step) {
    const Run r = runs[run >> kRunFrom];
    Look l = r.looks[draw - r.first];
    l.emission.rgb *= step->exposure;
    return l;
}
// Of a place seen from the step's origin.
PER_PIXEL float4 clipAt(StepUniforms* step, float3 at) { return step->toClip[0] * at.x + step->toClip[1] * at.y + step->toClip[2] * at.z + step->toClip[3]; }
