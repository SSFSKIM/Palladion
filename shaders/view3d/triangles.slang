// The triangles of a frame by their numbers, as ids.slang draws them: whose each is, where it stands and what its corners are.
//
// A triangle's number is one more than its place among the frame's (its opaque ones first), which are counted in chunks of
// 1 << bits: a draw begins a chunk, so a chunk is of one draw (view.h's number_triangles and DrawSet).
//
// The includer has tier1_scene.slang's records.
#pragma once
#include "places.slang"
#include "corners.slang"
struct Chunk {
    uint draw;
    uint place;    // in the numbers of the run that `places` names: of what stands once, the draw
    uint looks;    // the draw's run, over its flags (places.slang)
    uint places;   // the place's, over the same flags
    uint mesh;     // which of Shaded's
    uint indices;  // the first of the chunk's, among the mesh's
    uint triangles;
    uint points;   // words from the mesh's vertices to those that it has, where copies have forms of their own (copies.slang)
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
bool isCopy(Shaded* v, uint id) { return (id - 1u) >> v->bits >= v->count + v->pictures; }  // whose chunk's place is its own
[ForceInline] Placed placeOf(Shaded* v, Chunk c) { return placeOf(v->runs, c.places, c.place, v->step); }
[ForceInline]
Corners cornersOf(Shaded* v, uint id, Chunk chunk, Placed place) {
    const Mesh mesh = ((Mesh*)(v + 1))[chunk.mesh];
    uint* at = mesh.indices + chunk.indices + 3u * ((id - 1u) & ((1u << v->bits) - 1u));
    return cornersAt(mesh.vertices + chunk.points, uint3(at[0], at[1], at[2]), place, v->step);
}
