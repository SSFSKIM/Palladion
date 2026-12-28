#define POSED
// What engine.shutter.motion (view3d/shutter.h) takes from a view's surfaces (surfaces.slang): each pixel's nearest one, by how
// near it is and its draw, and its motion on the screen over the view's part of the shutter. A group is a tile, whose
// distinct motions it lists. And the same of the layer under the nearest surfaces, for engine.shutter.lookup, in its tiles.
import palladion.gpu.push;
#include "half16.slang"
#include "palladion/msaa.slang"
#include "draw_code.slang"
#include "surfaces.slang"
#include "moves.slang"
#ifdef POSED
// For one view in the middle of the shutter, as motion.slang has it there: which thing each pixel shows, and a tile's things.
#define LISTS_THINGS
#include "things.slang"
#else
#include "distinct.slang"
#endif
struct Chunk { uint draw, place, looks, places, mesh, indices, triangles; };  // shade.slang's
#ifdef POSED
#include "bent.slang"
#endif

struct MovedPush {
#ifdef POSED
    Posed* posed;
#else
    DrawMotion* draws;
#endif
    uint* chunks;    // view3d::chunk_draws' words
    uint4* rest;     // Surfaces', whose textures are below
#ifdef POSED
    Things* own;     // the tile's list, row after row, and two views' further on the transparent layer's
    Ways* ways;      // of what bends, where something does
#else
    List* own;       // the tile's list, row after row, and with `layers` 2 the transparent layer's, which begins as the same
    uint2 size;
    float scale;     // of the way between the two ends, where the later one is short of the interval's
    float tolerance; // px between motions that count as one
#endif
    float2 depth;    // the raster's depth at a distance (view3d::raster_depth)
    uint flags;      // 1: in perspective; bits 1–2: layers; 8: changing paint bits follow chunk_draws
    uint count;      // of `chunks`; the copies' come after them
    [MayBeNullIn("csMoved csMovedShapes")]
    uint* tiles;     // the tiles that the view is drawn in, x | y << 16 after eight words, or null: all of them
    [MayBeNull] Chunk* copies;  // null: there are none
#ifdef POSED
    [MayBeNullIn("csMoved csMovedUnder")]
    ChangingShape* bent;  // where some draw changes its shape
#endif
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    // One over the distance, for an orthographic camera too; and one more than thingOf, 0 for none. POSED:
    // poses.slang's keepShown.
    DescriptorHandle<WTexture2D<uint2>> near;
    DescriptorHandle<WTexture2D<float2>> motion;
#ifndef POSED
    DescriptorHandle<Texture2DMS<float4>> shapes;  // shape.slang's, there
#endif
};
[[vk::push_constant]] ConstantBuffer<MovedPush> g;
#ifdef POSED
uint2 sizeOf() { return g.posed->size; }
#else
uint2 sizeOf() { return g.size; }
#endif

uint bitsOf() { return g.chunks[0] & 31u; }  // of a triangle's number, within its chunk
#ifdef POSED
float depthAt(float away) { return g.depth.x + ((g.flags & 1u) != 0u ? g.depth.y / max(away, 1e-6) : g.depth.y * away); }
uint drawAt(uint chunk) { return chunk < g.count ? g.chunks[1u + chunk] : g.copies[chunk - g.count].draw; }
uint setAt(uint id) { return setsOf(g.posed)[drawAt((id - 1u) >> bitsOf())]; }
#else
uint2 drawAndThing(uint triangle) {  // `triangle`: its number, less one
    const uint chunk = triangle >> bitsOf();
    if (chunk < g.count) return uint2(g.chunks[1u + chunk]);
    const Chunk copy = g.copies[chunk - g.count];
    return uint2(copy.draw, thingOf(copy.draw, copy.place));
}
bool changesPaint(uint draw) {
    const uint end = 1u + (g.chunks[0] >> 5u);  // after the surface chunks: the card draw, then the bitset
    if (draw >= g.chunks[end]) return false;
    return (g.chunks[end + 1u + (draw >> 5u)] & (1u << (draw & 31u))) != 0u;
}
// Motion follows the nearest hit. Paint at any covered sample contributes to the view.
bool paintChanges(int2 xy) {
    const uint count = g.k.Load(int3(xy, 0)).y >> 28;
    bool any = count != 0u && changesPaint(drawAndThing(g.s.Load(int3(xy, 0)).y - 1u).x);
    if (count < 2u) return any;
    const uint first = g.more.Load(int3(xy, 0));
    for (uint i = 0; i + 1u < count && !any; ++i) any = changesPaint(drawAndThing(g.rest[first + i].w - 1u).x);
    return any;
}
#endif
// The nearest of a pixel's surfaces: its triangle's number, less one, and how far away it is. False where there is none. POSED: `samples` are those of
// all surfaces that are of its thing.
bool nearestAt(int2 xy, out uint triangle, out float away, out uint samples) {
    const uint2 k = g.k.Load(int3(xy, 0));
    const uint count = k.y >> 28;
    away = asfloat(k.x);
    triangle = samples = 0u;
    if (count == 0u) return false;
    const uint2 s = g.s.Load(int3(xy, 0));
    uint id = s.y;
    samples = s.x >> 22 & 15u;
    if (count > 1u) {
        const uint first = g.more.Load(int3(xy, 0));
        for (uint i = 0; i + 1u < count; ++i) {
            const uint4 r = g.rest[first + i];
            if (asfloat(r.x) < away) {
                away = asfloat(r.x);
                id = r.w;
            }
        }
#ifdef POSED
        const uint set = setAt(id);
        if (setAt(s.y) != set || !goesOn(away, asfloat(k.x))) samples = 0u;
        for (uint i = 0; i + 1u < count; ++i) {
            const uint4 r = g.rest[first + i];
            if (setAt(r.w) == set && goesOn(away, asfloat(r.x))) samples |= r.z >> 22 & 15u;
        }
#endif
    }
    triangle = id - 1u;
    return true;
}
float2 moved<let shapes : bool>(int2 xy, out bool changing, uint i = 0u) {
    changing = false;  // POSED: one view has no other light to read
    uint2 near = uint2(0);
    float2 motion = float2(0);
    uint triangle, samples;
    float away;
    if (nearestAt(xy, triangle, away, samples)) {
#ifdef POSED
        const uint draw = drawAt(triangle >> bitsOf()), set = setsOf(g.posed)[draw];
        const float depth = depthAt(away);
        bool curved;
        float2 from;
        float4 ways = float4(0.0);
        float2 depths = float2(1.0);
        if (shapes && bends(set)) {
            const float2 target = float2(g.posed->target & 65535u, g.posed->target >> 16u);
            bentWay(g.bent + (set & 0xffffffu), triangle, bitsOf(), g.copies, g.count, float2(xy) + 0.5, target, ways, depths);
        }
        motion = wayOver(g.posed, set, float2(xy) + 0.5, depth, ways, depths, g.ways, curved, from);
        if (curved) InterlockedOr(sharedBent[i / 32u], 1u << (i % 32u));
        if (samples != 15u) InterlockedOr(sharedSplit[i / 32u], 1u << (i % 32u));
        sharedSet[i] = set;
        sharedDepth[i] = bends(set) ? asfloat(packed(from)) : depth;
        near = keepShown(depth, samples, set);
#else
        const uint2 hit = drawAndThing(triangle);
        near = uint2(asuint(1.0 / max(away, 1e-6)), hit.y + 1u);
        const DrawMotion d = g.draws[hit.x];
        const bool shape = shapes && changes(d);
        changing = shape || ((g.flags & 8u) != 0u && paintChanges(xy));
        if (shape) motion = shapeMotion(g.shapes, xy, drawCode(hit.x, false));
        else motion = motionOf(d, xy, g.depth.x + ((g.flags & 1u) != 0u ? g.depth.y / away : g.depth.y * away), g.scale);
#endif
        motion = resting(motion);
    }
#ifdef POSED
    else {
        sharedSet[i] = kNothing;
        sharedDepth[i] = 0.0;
    }
#endif
    g.near.Store(xy, near);
    g.motion.Store(xy, motion);
    return motion;
}
void tile<let shapes : bool>(uint2 group, uint2 place, uint i) {
    const uint2 tiles = (sizeOf() + 15u) / 16u;
#ifndef POSED
    if (g.tiles != nullptr) group = uint2(g.tiles[8u + group.x] & 0xffffu, g.tiles[8u + group.x] >> 16u);
#endif
    const uint2 xy = group * 16u + place;
    const bool ours = all(xy < sizeOf());
    if (i == 0u) sharedFlags = 0u;
    sharedMotion[i] = 0u;
#ifdef POSED
    if (i < 8u) sharedBent[i] = sharedSplit[i] = 0u;
    GroupMemoryBarrierWithGroupSync();
#endif
    bool changing = false;
    if (ours) sharedMotion[i] = packed(moved<shapes>(int2(xy), changing, i));
    GroupMemoryBarrierWithGroupSync();
    // The views drawn and lit separately can show different light even at the same place. csNeed reads
    // this flag only on the first view. The first barrier in distinct completes the group OR.
    if (changing) InterlockedOr(sharedFlags, kChanging);
    const uint at = group.y * tiles.x + group.x;
#ifdef POSED
    listThings(i, ours, (sharedBent[i / 32u] >> (i % 32u) & 1u) != 0u, float2(group) * 16.0 + 8.0, g.posed, g.own + at);
    keepBlocks(i, ours, (Block*)(g.own + 3u * tiles.x * tiles.y) + kBlocks * at);
    if (i == 0u && (g.flags & 4u) != 0u) g.own[2u * tiles.x * tiles.y + at].n = 0u;  // motion.slang's csGlassMotion fills it
#else
    distinct(i, ours, kMost, g.tolerance, g.own + at);
    if (i == 0u && (g.flags & 4u) != 0u) g.own[2u * tiles.x * tiles.y + at] = g.own[at];
#endif
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csMoved(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<false>(gid.xy, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csMovedShapes(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<true>(gid.xy, lid.xy, i); }

uint2 underAt(uint group, uint2 place) {
    const uint at = g.tiles[8u + group];
    return uint2(at & 0xffffu, at >> 16u) * 16u + place;
}
#ifdef POSED
// Of the surfaces behind the nearest what each pixel shows alone: `near` is cleared where they aren't drawn.
[shader("compute")]
[numthreads(16, 16, 1)]
void csMovedUnder(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) {
    const uint2 xy = underAt(gid.x, lid.xy);
    uint triangle, samples;
    float away;
    if (all(xy < sizeOf()) && nearestAt(int2(xy), triangle, away, samples)) g.near.Store(xy, keepShown(depthAt(away), samples, setsOf(g.posed)[drawAt(triangle >> bitsOf())]));
}
#else
void under<let shapes : bool>(uint group, uint2 place) {
    const uint2 xy = underAt(group, place);
    bool changing;
    if (all(xy < g.size)) moved<shapes>(int2(xy), changing);
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csMovedUnder(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { under<false>(gid.x, lid.xy); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csMovedUnderShapes(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { under<true>(gid.x, lid.xy); }
#endif
