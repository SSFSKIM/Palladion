//! targets spirv
// The light that comes to places of a view other than from its lamps (arrived.slang says of it what it is), by whole paths: from
// each place some ways by the cosine and some by its own lobe, and along each all that comes, as traced_walk.slang follows it. So it is right in
// the mean wherever the picture by paths is, and has grain. A way that meets a lamp brings nothing of that lamp's: what a lamp gives the place is
// found by who shades it.
//
// A cell of n x n pixels has one place: of its pixels whose first surface is lit, the one nearest its middle. What a surface's shader or its image
// says about its own lobe isn't asked: a place that wears a shader has its look's plain gloss.
//
// A thread has one place and follows its ways one after another: as one path ends the next begins.
#define MOVED_OF (uint*)nullptr
#include "view3d/traced_walk.slang"
#include "view3d/along.slang"
#include "view3d/arrived.slang"

struct Finds {             // arrived.cpp's Push
    TracedFrame* frame;
    Shaded* shaded;
    Things seen, casters, veils;
    [MayBeNull] uint64_t* rows;
    [MayBeNull] Heard* heard;
    [MayBeNull] Cell* cells;
    uint* places;          // kArrivedWords each
    DescriptorHandle<Texture2D<uint2>> k, s;  // of the view's surfaces (surfaces.slang)
    uint cell;             // how many pixels wide one is
    uint ways;             // by the cosine, and by the lobe as many
    uint first;            // of the rows of groups, this dispatch's
    uint pad;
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
    TracedMoment* now = &g.frame->moment[0];
    SurfaceCamera eye = now->camera;
    const uint2 size = uint2(eye.width, eye.height), cells = (size + g.cell - 1u) / g.cell;
    const uint2 cell = uint2(group.x, group.y + g.first) * 8u + local.xy;
    if (any(cell >= cells)) return;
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
    s.normal = f.normal, s.nv = viewCosine(s.normal, s.toEye);
    const LobeTableAt table = { (uint4*)(MET_WORDS + g.frame->lobes) };
    const Lobe lobe = lobeOf(s, table);
    Ways ways = waysOf(s, lobe);
    ways.mirrored = 1.0;
    const float3x3 axes = openFrame(s.normal);
    const bool glossy = s.width >= kArrivedGlossy && any(s.f0 > 0.0);
    const Along along = alongLobe(s.normal, s.toEye, s.width);

    // Above what the floats of its place are worth, or a ray would meet the triangle that it leaves.
    const float3 at = surfacePoint(&eye, int2(p), f), sees = sight(eye, float2(p) + f.place);
    float3 across, down;
    sides(eye, sees, f.depth, f.flat, across, down);
    const float3 large = max(abs(at), abs(eye.origin));
    const float3 from = at + lifted(sees, f.flat, max(8.0 / 8388608.0 * max(max(large.x, large.y), max(large.z, f.depth)), f.lift * sqrt(min(dot(across, across), dot(down, down)))));

    Arriving sum = {};
    const uint all = glossy ? 2u * g.ways : g.ways;
    uint n = 0u;
    bool begins = true;
    Walk w;
    Hit h;
    float3 way = 0.0;
    float mirrored = 0.0, far = 0.0;
    while (n < all) {
        const bool lobed = n >= g.ways;
        bool over = false;
        if (begins) {
            w = {};
            w.path.numbers = { lobed ? n - g.ways : n, seedOf(g.frame->seed, seedOf(p.x | p.y << 16, lobed ? 5u : 4u)) };
            w.path.moment = &g.frame->moment[0], w.path.bit = now->bit;
            w.from = from, w.end = 1e6, w.part = 1.0, w.step = 1u;
            const float2 of = w.path.numbers.pair(kSpot);
            float3 to;
            if (lobed) {
                over = !taken(ways, float3(of, 0.0), to);
                const Sends sends = sendsAlong(ways, to);
                over = over || !(sends.density > 0.0);
                mirrored = over ? 0.0 : dot(sends.mirrored, float3(1.0 / 3.0)) / sends.density;
                w.glint = 1.0, w.spread = s.width;
            } else {
                const float r = sqrt(of.y), turn = 2.0 * kLampPi * of.x;
                to = mul(float3(r * cos(turn), r * sin(turn), sqrt(max(1.0 - of.y, 0.0))), axes);
                w.spread = 1.0;
            }
            // What comes from under the triangle's own plane comes along it, and is told of as from there.
            w.way = above(to, f.flat), w.towards = w.way, way = mul(axes, to);
        }
        if (!over) {
            const uint does = follow(w, h);
            if (begins) far = h.far < 1e9 ? h.far : 0.0;
            begins = false;
            if (does == kGoesOn) continue;
        }
        const float3 light = over ? 0.0 : select(isfinite(w.found.light), w.found.light, 0.0);
        if (!lobed) sum.byCosine(way, light, far);
        else if (!over) sum.byLobe(way, light, mirrored);
        ++n, begins = true;
    }
    packArrived(sum.mean(float4(mul(axes, along.way), along.sharp)), 1u + pixel, words);
    for (uint k = 0u; k < kArrivedWords; ++k) to[k] = words[k];
}
