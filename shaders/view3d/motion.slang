// One view of engine.shutter (view3d/shutter.h) from its raster: each pixel's light, as the stored view has it, and beside
// it the nearest sample's motion on the screen over the view's part of the shutter and its depth, which tells which of two
// surfaces is nearer. Every triangle of a draw moves as the draw does, so a place's motion follows from its depth and its
// draw, and the raster interpolates nothing for it; of a draw that changes its shape, shape.slang has drawn it. A group is a tile, whose distinct motions it lists.
import palladion.gpu.push;
#include "half16.slang"
#include "palladion/msaa.slang"
#include "draw_code.slang"
#include "moves.slang"
#include "distinct.slang"
#include "tail_route.slang"
#include "tail_enqueue.slang"
#include "palladion/tile_list.slang"
#include "fragments.slang"
import palladion.gpu.bump;

struct MotionPush {
    DrawMotion* draws;
    uint2 size;
    float scale;  // of the way between the two ends, which are inside the interval's
    float tolerance;  // px between motions that count as one
    List* own;        // the tile's list, row after row; csUnder's: the tiles it resolves, a word each
    uint* heads;      // csMotionGlass': the transparent surfaces' lists and their lengths, for `target` px, then the tickets
    BumpCounter* queues;  // of those lists, for the view's own kernels (resolve_store.slang, tail.slang)
    uint* seen;       // the tiles that have one: a dispatch's three words, one more, the tiles
    uint target;      // its width and, 16 bits up, its height
    float range;      // draw_code.slang's
    [MayBeNull] uint* tiles;  // tiles drawn, x | y << 16, or null: all. csRoute: tiles whose paint changes, or null: none
    DescriptorHandle<Texture2DMS<float4>> color;
    DescriptorHandle<Texture2DMS<float>> depth;
    DescriptorHandle<WTexture2D<float4>> ow;
    DescriptorHandle<WTexture2D<float4>> s;  // bound where a pixel can have both lights alone (regions/shutter.slang's ONE_LIGHT and NO_LIGHT)
    DescriptorHandle<WTexture2D<float2>> motion;
    DescriptorHandle<WTexture2D<float2>> near;  // the depth and the draw's code, 0 where there is none, below 0 where the samples differ
    DescriptorHandle<Texture2DMS<float4>> shapes;  // shape.slang's, where some draw changes its shape
};
[[vk::push_constant]] ConstantBuffer<MotionPush> g;

// What a pixel of the raster holds, and its motion. `lights`: which it can have, light and what is shown as it is.
static const uint kTwo = 0u, kLit = 1u, kShown = 2u;
float2 resolve<let lights : uint>(int2 xy) {
    float4 c[4];
    for (int k = 0; k < 4; ++k) c[k] = loadMS(g.color, xy, k);
    float4 ow = float4(0);
    float3 s = float3(0);
    for (int k = 0; k < 4; ++k) {
        if (lights != kShown && c[k].w > 0.0) {
            s += c[k].rgb;
            ow.w += 1.0;
        } else ow.rgb += c[k].rgb;
    }
    const bool same = all(c[1] == c[0]) && all(c[2] == c[0]) && all(c[3] == c[0]);
    float near = loadMS(g.depth, xy, 0), code = c[0].w;
    // Inside a surface one sample's depth stands for the four.
    if (any(float3(c[1].w, c[2].w, c[3].w) != code))
        for (int k = 1; k < 4; ++k) {
            const float z = loadMS(g.depth, xy, k);
            if (z > near) {
                near = z;
                code = c[k].w;
            }
        }
    float2 motion = float2(0);
    if (code != 0.0) {
        const DrawMotion d = g.draws[drawOf(code)];
        if (changes(d)) motion = shapeMotion(g.shapes, xy, code);
        else motion = motionOf(d, xy, near, g.scale);
        motion = resting(motion);
    }
    if (lights == kLit) ow.rgb = s;
    g.ow.Store(xy, roundHalf4(ow * 0.25));
    if (lights == kTwo) g.s.Store(xy, float4(roundHalf3(s * 0.25), 0.0));
    g.motion.Store(xy, motion);
    g.near.Store(xy, float2(code != 0.0 ? roundHalf(keptDepth(near, g.range)) : -1.0, same ? abs(code) : -abs(code)));  // -1: farther than any surface
    return motion;
}
// A ticket for each pixel with transparent surfaces, in the queue of its list's length (tail_route.slang). A quarter of
// the group asks at once for those of its short lists: 64 at most, as many as the queue's guard is declared for (view.cpp).
groupshared uint listedRows[8], groupBase[4];
groupshared uint groupSeen, groupLong;
void route(uint2 xy, bool ours, uint i, uint tile, uint changing = 0u) {
    if (i < 8u) listedRows[i] = 0u;
    if (i == 0u) { groupSeen = changing; groupLong = 0u; }
    GroupMemoryBarrierWithGroupSync();
    const uint across = g.target & 0xffffu, pixel = xy.y * across + xy.x;
    const uint cells = cellCount(uint2(across, g.target >> 16u)), cell = cellOf(xy, across);
    const uint links = ours ? g.heads[cells + cell] : 0u, work = tailClass(links);
    const bool listed = links != 0u && work == 0u;
    if (listed) InterlockedOr(listedRows[i / 32u], 1u << (i % 32u));
    if (links != 0u) InterlockedOr(groupSeen, 1u);
    if (work == 5u) InterlockedOr(groupLong, 1u);
    GroupMemoryBarrierWithGroupSync();
    if (groupSeen == 0u) return;
    const uint quarter = i / 64u, own = listedRows[i / 32u] & ((1u << (i % 32u)) - 1u);
    const uint before = countbits(own) + ((i / 32u & 1u) != 0u ? countbits(listedRows[2u * quarter]) : 0u);
    if (i % 64u == 0u) {
        const uint all = countbits(listedRows[2u * quarter]) + countbits(listedRows[2u * quarter + 1u]);
        if (all != 0u) groupBase[quarter] = bumpTakeGuarded(g.queues + kListQueue, 2u * all);
    }
    if (i == 0u) {
        uint n;
        InterlockedAdd(g.seen[0], 1u, n);
        g.seen[1] = 1u;
        g.seen[2] = 1u;
        g.seen[4u + n] = tile | (groupSeen & kChanging);
        // The report's word for a list past the walk's limit: just before its queues (view.cpp's Report). The address is
        // worked out as a number: an L4's driver goes elsewhere for a pointer with a negative index.
        if (groupLong != 0u) *(uint*)(uint64_t(g.queues) - 4ull) = 1u;
    }
    GroupMemoryBarrierWithGroupSync();
    if (links == 0u || work == 5u) return;
    uint ticket = 0xFFFFFFFFu;  // bumpRefused's
    if (!listed) ticket = tailTicket(g.queues, work - 1u);
    else if (!bumpRefused(groupBase[quarter])) ticket = queueStart(g.queues, kListQueue) + groupBase[quarter] + 2u * before;
    if (!bumpRefused(ticket)) putTicket(g.heads + max(2u * cells, 8u * 4096u), ticket, listed ? pixel | links << 28 : pixel, g.heads[cell]);
}

void tile<let lights : uint, let glass : bool>(uint2 group, uint2 place, uint i) {
    const uint2 tiles = (g.size + 15u) / 16u;
    if (g.tiles != nullptr) {
        const uint listed = g.tiles[group.x];
        group = uint2(listed & 0xffffu, listed >> 16u);
    }
    const uint2 xy = group * 16u + place;
    const bool ours = all(xy < g.size);
    if (i == 0u) sharedFlags = 0u;
    sharedMotion[i] = 0u;
    if (ours) sharedMotion[i] = packed(resolve<lights>(int2(xy)));
    GroupMemoryBarrierWithGroupSync();
    const uint at = group.y * tiles.x + group.x;
    distinct(i, ours, kMost, g.tolerance, g.own + at);
    if (!glass) return;
    // The transparent layer's motions are the solid one's where it has nothing.
    if (i == 0u) g.own[2u * tiles.x * tiles.y + at] = g.own[at];
    route(xy, ours, i, at);
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csMotion(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<kTwo, false>(gid.xy, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csMotionOne(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<kLit, false>(gid.xy, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csMotionShown(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<kShown, false>(gid.xy, lid.xy, i); }

[shader("compute")]
[numthreads(16, 16, 1)]
void csMotionGlass(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<kTwo, true>(gid.xy, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csMotionGlassOne(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<kLit, true>(gid.xy, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csMotionGlassShown(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<kShown, true>(gid.xy, lid.xy, i); }

// The tickets by themselves, for a view that is given (engine.shutter.glass): of a raster of g.size.
[shader("compute")]
[numthreads(16, 16, 1)]
void csRoute(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) {
    const uint2 xy = gid.xy * 16u + lid.xy;
    const uint tile = gid.y * ((g.size.x + 15u) / 16u) + gid.x;
    uint changing = 0u;
    if (i == 0u && g.tiles != nullptr) changing = g.tiles[tile] != 0u ? kChanging : 0u;
    route(xy, all(xy < g.size), i, tile, changing);
}

// The transparent layer's motions, once glass_pixel.slang has said which of its surfaces is nearest, in the tiles that have
// one; where a pixel has none, the solid one's is listed.
struct GlassPush {
    DrawMotion* draws;
    uint2 size;
    float scale;
    float tolerance;
    List* own;
    uint* seen;
    float range;
    uint pad;
    DescriptorHandle<Texture2D<float2>> near;
    DescriptorHandle<Texture2D<float2>> solid;
    DescriptorHandle<WTexture2D<float2>> motion;
    DescriptorHandle<Texture2DMS<float4>> shapes;
    [MayBeNull] List* all_;   // apart.slang's lists of the same tiles, of all their see-through fragments; null: none parts from another in this frame
    [MayBeNull] List* apart;  // where the same tiles' are left for shutter_tiles.slang, in the order of `own`
};
[[vk::push_constant]] ConstantBuffer<GlassPush> layer;
[shader("compute")]
[numthreads(16, 16, 1)]
void csGlassMotion(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) {
    const uint2 tiles = (layer.size + 15u) / 16u;
    const uint marked = layer.seen[4u + gid.x], at = marked & ~kChanging;
    const uint2 xy = uint2(at % tiles.x, at / tiles.x) * 16u + lid.xy;
    const bool ours = all(xy < layer.size);
    if (i == 0u) sharedFlags = (marked & kChanging) != 0u ? kChanging | (1u << 31u) : 0u;
    sharedMotion[i] = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (ours) {
        const float2 near = layer.near.Load(int3(xy, 0));
        if (near.y != 0.0) InterlockedOr(sharedFlags, 1u << 31u);  // the edge of something solid before glass has a code and no layer
        float2 motion;
        if (near.x > 0.0) {
            const DrawMotion d = layer.draws[drawOf(near.y)];
            if (changes(d)) motion = shapeMotion(layer.shapes, int2(xy), near.y);
            else motion = motionOf(d, int2(xy), depthOf(near.x, layer.range), layer.scale);
            motion = resting(motion);
            layer.motion.Store(xy, motion);
        } else motion = layer.solid.Load(int3(xy, 0));
        sharedMotion[i] = packed(motion);
    }
    GroupMemoryBarrierWithGroupSync();
    List* own = layer.own + 2u * tiles.x * tiles.y + at;
    distinct(i, ours, kMost, layer.tolerance, own);
    if (i != 0u || layer.all_ == nullptr) return;
    // What lies behind the nearest and goes another way is among the tile's motions too, from which follow the tiles that read it.
    const List every = layer.all_[at];
    const uint n = every.n & 0xffu;
    layer.apart[at] = every;
    layer.apart[at].n = n;
    uint have = own->n & 0xffu;
    for (uint k = 0; k < n && have < kMost; ++k) {
        const float2 v = unpacked(every.v[k]);
        bool had = false;
        for (uint j = 0; j < have; ++j) had = had || between(unpacked(own->v[j]), v) <= layer.tolerance;
        if (had) continue;
        own->v[have++] = every.v[k];
        own->longest = max(own->longest, length(v));
    }
    own->n = (own->n & ~0xffu) | have;
}

// The finished picture of the first view, in the tiles that some reader wants it in: glass_pixel.slang has stored the pixels
// that have something transparent, whole; the others are what motion.slang stored of them.
struct FinishPush {
    uint* tiles;  // common/palladion/tile_list.slang's, of one class
    uint2 size;
    DescriptorHandle<Texture2D<float2>> near;  // the transparent layer's
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<WTexture2D<float4>> sharpOw;
    DescriptorHandle<WTexture2D<float4>> sharpS;
};
[[vk::push_constant]] ConstantBuffer<FinishPush> finish;
void finished<let one : bool>(uint group, uint2 place) {
    const uint2 xy = tileOf(finish.tiles, 0u, group) * 16u + place;
    if (any(xy >= finish.size) || finish.near.Load(int3(xy, 0)).y != 0.0) return;
    finish.sharpOw.Store(xy, finish.ow.Load(int3(xy, 0)));
    if (!one) finish.sharpS.Store(xy, finish.s.Load(int3(xy, 0)));
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csFinish(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { finished<false>(gid.x, lid.xy); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFinishOne(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { finished<true>(gid.x, lid.xy); }

// The same of a view that other nodes drew (shutter_lookup.cpp), into a picture of its own: the lit view's pixels, and
// whole ones where its transparent layer has something. Of one light it is the radiance and the coverage alone, in `outS`.
struct FinishGivenPush {
    uint* tiles;
    uint2 size;
    DescriptorHandle<Texture2D<float2>> near;
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<float4>> wholeOw;
    DescriptorHandle<Texture2D<float4>> wholeS;
    DescriptorHandle<WTexture2D<float4>> outOw;
    DescriptorHandle<WTexture2D<float4>> outS;
};
[[vk::push_constant]] ConstantBuffer<FinishGivenPush> given;
void finishedGiven<let one : bool>(uint group, uint2 place) {
    const uint2 xy = tileOf(given.tiles, 0u, group) * 16u + place;
    if (any(xy >= given.size)) return;
    const int3 on = int3(xy, 0);
    const bool whole = given.near.Load(on).y != 0.0;
    given.outS.Store(xy, whole ? given.wholeS.Load(on) : given.s.Load(on));
    if (!one) given.outOw.Store(xy, whole ? given.wholeOw.Load(on) : given.ow.Load(on));
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csFinishGiven(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { finishedGiven<false>(gid.x, lid.xy); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csFinishGivenOne(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { finishedGiven<true>(gid.x, lid.xy); }

// The layer under the nearest surfaces, in the tiles that it was drawn in; its motions are listed nowhere.
void under<let lights : uint>(uint group, uint2 place) {
    const uint at = ((uint*)g.own)[group];
    const uint2 xy = uint2(at & 0xffffu, at >> 16u) * 16u + place;
    if (all(xy < g.size)) resolve<lights>(int2(xy));
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csUnder(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { under<kTwo>(gid.x, lid.xy); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csUnderOne(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { under<kLit>(gid.x, lid.xy); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csUnderShown(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { under<kShown>(gid.x, lid.xy); }
