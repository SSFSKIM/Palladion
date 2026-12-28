//! targets spirv
// The light that comes to a view's places other than from its lamps (arrived.slang), by whole paths (traced_place.slang): right in the mean
// wherever the picture by paths is, and with grain.
//
// A cell of n x n pixels has one place: of its pixels whose first surface is lit, the one nearest its middle. What a surface's shader or its image
// says about its own lobe isn't asked: a place that wears a shader has its look's plain gloss.
#define MOVED_OF (uint*)nullptr
#include "traced_walk.slang"
#include "traced_place.slang"
#include "kept/asked_arrived.slang"

struct Finds {             // arrived.cpp's Push
    TracedFrame* frame;
    Shaded* shaded;
    Things seen, casters, veils;
    [MayBeNull] uint64_t* rows;
    [MayBeNull] Heard* heard;
    [MayBeNull] Cell* cells;
    uint* places;          // kArrivedWords each
    DescriptorHandle<Texture2D<uint2>> k, s;  // of the view's surfaces (surfaces.slang)
    [MayBeNull] uint* asked;  // ArrivedAsked's words: those places alone, a tile a group; null: every place
    uint cell;             // how many pixels wide one is
    uint ways;             // by the cosine, and by the lobe as many
    uint first;            // of the rows of groups, this dispatch's; or which of `of` dispatches that share the tiles
    uint moment;           // of the frame's, at which the view is
    uint of, pad;
};
[[vk::push_constant]] ConstantBuffer<Finds> g;

// Of a cell the pixel whose place stands for it, by rows; false: it has none.
bool placeIn(uint2 cell, uint2 size, out uint pixel, out Surface found) {
    float best = 1e9;
    pixel = 0u, found = {};
    for (uint i = 0u; i < g.cell * g.cell; ++i) {
        const uint2 at = uint2(i % g.cell, i / g.cell), p = cell * g.cell + at;
        if (any(p >= size)) continue;
        const float2 off = float2(at) + .5 - .5 * float(g.cell);
        const float far = dot(off, off);
        if (far >= best || g.k.Load(int3(p, 0)).y >> 28 == 0u || !isLit(g.s.Load(int3(p, 0)))) continue;
        best = far, pixel = i;
    }
    if (best >= 1e9) return false;
    const int3 p = int3(cell * g.cell + uint2(pixel % g.cell, pixel / g.cell), 0);
    found = unpackSurface(g.k.Load(p), g.s.Load(p), kFirstSurface);
    return true;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csArrived(uint3 group : SV_GroupID, uint3 local : SV_GroupThreadID) {
    TracedMoment* now = &g.frame->moment[g.moment];
    SurfaceCamera eye = now->camera;
    const uint2 size = uint2(eye.width, eye.height), cells = (size + g.cell - 1u) / g.cell;
    uint2 tile = uint2(group.x, group.y + g.first);
    const ArrivedAsked asked = { g.asked, (cells + 7u) / 8u };
    if (g.asked != nullptr) {
        if (group.x % g.of != g.first) return;
        tile = asked.tile(group.x);
    }
    const uint2 cell = tile * 8u + local.xy;
    if (any(cell >= cells) || (g.asked != nullptr && !asked.here(cell))) return;
    uint words[kArrivedWords];
    for (uint k = 0u; k < kArrivedWords; ++k) words[k] = 0u;
    uint* to = g.places + kArrivedWords * (cell.y * cells.x + cell.x);

    uint pixel;
    Surface f;
    if (!placeIn(cell, size, pixel, f)) {
        for (uint k = 0u; k < kArrivedWords; ++k) to[k] = 0u;
        return;
    }
    const uint2 p = cell * g.cell + uint2(pixel % g.cell, pixel / g.cell);
    Look d;
    bool leans, alone;
    float shut;
    Scattering s = scatteringOf(&eye, nullptr, f, int2(p), d, leans, shut, alone);
    s.normal = f.normal, s.nv = viewCosine(s.normal, s.toEye);  // an image or a shader may have leant it

    // Above what the floats of its place are worth, or a ray would meet the triangle that it leaves.
    const float3 at = surfacePoint(&eye, int2(p), f), sees = sight(eye, float2(p) + f.place);
    float3 across, down;
    sides(eye, sees, f.depth, f.flat, across, down);
    const float3 large = max(abs(at), abs(eye.origin));
    const float off = max(8.0 / 8388608.0 * max(max(large.x, large.y), max(large.z, f.depth)), f.lift * sqrt(min(dot(across, across), dot(down, down))));

    AskedPlace v = {};
    v.from = at + lifted(sees, f.flat, off), v.axis = f.normal, v.flat = f.flat, v.moment = g.moment, v.seed = seedOf(g.frame->seed, p.x | p.y << 16);
    v.least = cellWidth(&eye, g.cell, f.depth);
    withLobe(v, s, lobeOf(s, LobeTableAt((uint4*)(MET_WORDS + g.frame->lobes))));
    packArrived(arrivedAt(v, g.ways), 1u + pixel, words);
    for (uint k = 0u; k < kArrivedWords; ++k) to[k] = words[k];
}
