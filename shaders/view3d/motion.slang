// One view of engine.shutter (view3d/shutter.h) from its raster: each pixel's light, as the stored view has it, and beside
// it the nearest sample's motion on the screen over the view's part of the shutter and its depth, which tells which of two
// surfaces is nearer. Every triangle of a draw moves as the draw does, so a place's motion follows from its depth and its
// draw, and the raster interpolates nothing for it; of a draw that changes its shape, shape.slang has drawn it. A group is a tile, whose distinct motions it lists.
#include "half16.slang"
#include "palladion/msaa.slang"
#include "draw_code.slang"
#include "moves.slang"
#include "distinct.slang"
#include "tail_route.slang"
#include "tail_enqueue.slang"
import palladion.gpu.bump;

struct MotionPush {
    DrawMotion* draws;
    uint2 size;
    float scale;  // of the way between the two ends, where the later one is short of the interval's
    float tolerance;  // px between motions that count as one
    List* own;        // the tile's list, row after row; csUnder's: the tiles it resolves, a word each
    uint* heads;      // csMotionGlass': the transparent surfaces' lists and their lengths, for `target` px, then the tickets
    BumpCounter* queues;  // of those lists, for the view's own kernels (resolve_store.slang, tail.slang)
    uint* seen;       // the tiles that have one: a dispatch's three words, one more, the tiles
    uint target;      // its width and, 16 bits up, its height
    float range;      // draw_code.slang's
    uint* tiles;      // the tiles that the view is drawn in, or null: all of them
    DescriptorHandle<Texture2DMS<float4>> color;
    DescriptorHandle<Texture2DMS<float>> depth;
    DescriptorHandle<WTexture2D<float4>> ow;
    DescriptorHandle<WTexture2D<float4>> s;  // not bound with one light (regions/shutter.slang's ONE_LIGHT)
    DescriptorHandle<WTexture2D<float2>> motion;
    DescriptorHandle<WTexture2D<float2>> near;  // the depth and the draw's code, 0 where there is none
    DescriptorHandle<Texture2DMS<float4>> shapes;  // shape.slang's, where some draw changes its shape
};
[[vk::push_constant]] ConstantBuffer<MotionPush> g;

// What a pixel of the raster holds, and its motion.
// `store`: false for the motion alone.
static bool hereChanges = false;  // the pixel shows a draw that changes its shape
// A fold may have every pixel of its first view stored with the motions, where the raster is read anyway: `tiles` then has the
// two textures' numbers.
static bool keepsAll = false;
static bool shows = false;  // the pixel is not empty background alone
float2 resolve<let one : bool, let store : bool>(int2 xy) {
    float4 c[4];
    for (int k = 0; k < 4; ++k) c[k] = loadMS(g.color, xy, k);
    float4 ow = float4(0);
    float3 s = float3(0);
    for (int k = 0; k < 4; ++k) {
        if (c[k].w > 0.0) {
            s += c[k].rgb;
            ow.w += 1.0;
        } else ow.rgb += c[k].rgb;
    }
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
    shows = any(float4(c[0].w, c[1].w, c[2].w, c[3].w) != 0.0);
    if (code != 0.0) {
        const DrawMotion d = g.draws[drawOf(code)];
        hereChanges = changes(d);
        if (hereChanges) motion = shapeMotion(g.shapes, xy, code);
        else motion = motionOf(d, xy, near, g.scale);
    }
    if (!store) {
        if (keepsAll) {
            const uint2 to = uint2(uint(uint64_t(g.tiles)), uint(uint64_t(g.tiles) >> 32));
            const DescriptorHandle<WTexture2D<float4>> pixels = DescriptorHandle<WTexture2D<float4>>(uint2(to.x, 0u));
            pixels.Store(xy, roundHalf4((one ? float4(s, ow.w) : ow) * 0.25));
            if (!one) {
                const DescriptorHandle<WTexture2D<float4>> pixelsS = DescriptorHandle<WTexture2D<float4>>(uint2(to.y, 0u));
                pixelsS.Store(xy, float4(roundHalf3(s * 0.25), 0.0));
            }
        }
        return motion;
    }
    if (one) ow.rgb = s;
    g.ow.Store(xy, roundHalf4(ow * 0.25));
    if (!one) g.s.Store(xy, float4(roundHalf3(s * 0.25), 0.0));
    g.motion.Store(xy, motion);
    g.near.Store(xy, float2(code != 0.0 ? roundHalf(keptDepth(near, g.range)) : -1.0, abs(code)));  // -1: farther than any surface
    return motion;
}
// A ticket for each pixel with transparent surfaces, in the queue of its list's length (tail_route.slang). A quarter of
// the group asks at once for those of its short lists: 64 at most, as many as the queue's guard is declared for (view.cpp).
groupshared uint listedRows[8], groupBase[4];
groupshared uint groupSeen, groupLong;
void route(uint2 xy, bool ours, uint i, uint tile) {
    if (i < 8u) listedRows[i] = 0u;
    if (i == 0u) { groupSeen = 0u; groupLong = 0u; }
    GroupMemoryBarrierWithGroupSync();
    const uint across = g.target & 0xffffu, pixels = across * (g.target >> 16u), pixel = xy.y * across + xy.x;
    const uint links = ours ? g.heads[pixels + pixel] : 0u, work = tailClass(links);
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
        g.seen[4u + n] = tile;
        // The report's word for a list past the walk's limit: just before its queues (view.cpp's Report). The address is
        // worked out as a number: an L4's driver goes elsewhere for a pointer with a negative index.
        if (groupLong != 0u) *(uint*)(uint64_t(g.queues) - 4ull) = 1u;
    }
    GroupMemoryBarrierWithGroupSync();
    if (links == 0u || work == 5u) return;
    uint ticket = 0xFFFFFFFFu;  // bumpRefused's
    if (!listed) ticket = tailTicket(g.queues, work - 1u);
    else if (!bumpRefused(groupBase[quarter])) ticket = queueStart(g.queues, kListQueue) + groupBase[quarter] + 2u * before;
    if (!bumpRefused(ticket)) putTicket(g.heads + max(2u * pixels, 5u * 4096u), ticket, pixel, g.heads[pixel]);
}

// `fold`: only the tile's motions, and of those with transparent surfaces its pixels too (regions/shutter_fold.slang), and of
// those with a draw that changes its shape: another texture's motions stand where its own are when a later pass would ask.
static const uint kKeeps = 1u << 30u;  // of such a tile's list
groupshared uint groupChanges;
void tile<let one : bool, let glass : bool, let fold : bool>(uint2 group, uint2 place, uint i) {
    const uint2 tiles = (g.size + 15u) / 16u;
    keepsAll = fold && g.tiles != nullptr;
    if (!fold && g.tiles != nullptr) {
        const uint listed = g.tiles[group.x];
        group = uint2(listed % tiles.x, listed / tiles.x);
    }
    const uint2 xy = group * 16u + place;
    const bool ours = all(xy < g.size);
    if (i == 0u) sharedGlass = 0u;
    if (fold && i == 0u) groupChanges = 0u;
    sharedMotion[i] = 0u;
    if (ours) sharedMotion[i] = packed(resolve<one, !fold>(int2(xy)));
    if (fold) sharedShown[i] = shows ? 1u : 0u;
    GroupMemoryBarrierWithGroupSync();
    if (fold && hereChanges) InterlockedOr(groupChanges, 1u);
    const uint at = group.y * tiles.x + group.x;
    if (!fold || !together(i, g.tolerance, g.own + at, (Fit*)(g.own + 4u * tiles.x * tiles.y) + at)) distinct(i, ours, kMost, g.tolerance, g.own + at);
    if (fold) judge(i, g.own + at);
    if (glass) {
        // The transparent layer's motions are the solid one's where it has nothing.
        if (i == 0u) g.own[2u * tiles.x * tiles.y + at] = g.own[at];
        route(xy, ours, i, at);
    }
    if (!fold) return;
    if (groupChanges == 0u && (!glass || groupSeen == 0u)) return;
    if (ours) resolve<one, true>(int2(xy));
    if (i == 0u) g.own[at].n |= kKeeps;
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csMotion(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<false, false, false>(gid.xy, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csMotionOne(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<true, false, false>(gid.xy, lid.xy, i); }

[shader("compute")]
[numthreads(16, 16, 1)]
void csMotionGlass(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<false, true, false>(gid.xy, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csMotionGlassOne(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<true, true, false>(gid.xy, lid.xy, i); }

[shader("compute")]
[numthreads(16, 16, 1)]
void csTiles(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<false, false, true>(gid.xy, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csTilesOne(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<true, false, true>(gid.xy, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csTilesGlass(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<false, true, true>(gid.xy, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csTilesGlassOne(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<true, true, true>(gid.xy, lid.xy, i); }

// The tickets by themselves, for a view that is given (engine.shutter.glass): of a raster of g.size.
[shader("compute")]
[numthreads(16, 16, 1)]
void csRoute(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) {
    const uint2 xy = gid.xy * 16u + lid.xy;
    route(xy, all(xy < g.size), i, gid.y * ((g.size.x + 15u) / 16u) + gid.x);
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
};
[[vk::push_constant]] ConstantBuffer<GlassPush> layer;
[shader("compute")]
[numthreads(16, 16, 1)]
void csGlassMotion(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) {
    const uint2 tiles = (layer.size + 15u) / 16u;
    const uint at = layer.seen[4u + gid.x];
    const uint2 xy = uint2(at % tiles.x, at / tiles.x) * 16u + lid.xy;
    const bool ours = all(xy < layer.size);
    if (i == 0u) sharedGlass = 0u;
    sharedMotion[i] = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (ours) {
        const float2 near = layer.near.Load(int3(xy, 0));
        if (near.y != 0.0) InterlockedOr(sharedGlass, 1u);  // the edge of something solid before glass has a code and no layer
        float2 motion;
        if (near.x > 0.0) {
            const DrawMotion d = layer.draws[drawOf(near.y)];
            if (changes(d)) motion = shapeMotion(layer.shapes, int2(xy), near.y);
            else motion = motionOf(d, int2(xy), depthOf(near.x, layer.range), layer.scale);
            layer.motion.Store(xy, motion);
        } else motion = layer.solid.Load(int3(xy, 0));
        sharedMotion[i] = packed(motion);
    }
    GroupMemoryBarrierWithGroupSync();
    distinct(i, ours, kMost, layer.tolerance, layer.own + 2u * tiles.x * tiles.y + at);
}

// The layer under the nearest surfaces, in the tiles that it was drawn in; its motions are listed nowhere.
void under<let one : bool>(uint group, uint2 place) {
    const uint across = (g.size.x + 15u) / 16u, at = ((uint*)g.own)[group];
    const uint2 xy = uint2(at % across, at / across) * 16u + place;
    if (all(xy < g.size)) resolve<one, true>(int2(xy));
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csUnder(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { under<false>(gid.x, lid.xy); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csUnderOne(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { under<true>(gid.x, lid.xy); }

// The pixels of a fold's first view as a frame of one step has them, whole, for the tiles that all moves alike in: the raster's,
// or, where something transparent is, what glass_pixel.slang made of them.
struct WholePush {
    uint* tiles;
    uint2 size;
    uint glass;
    uint pad;
    DescriptorHandle<Texture2DMS<float4>> color;
    DescriptorHandle<Texture2D<float2>> near;  // the transparent layer's: no code where it has nothing
    DescriptorHandle<Texture2D<float4>> sharpOw;
    DescriptorHandle<Texture2D<float4>> sharpS;
    DescriptorHandle<WTexture2D<float4>> ow;
    DescriptorHandle<WTexture2D<float4>> s;
};
[[vk::push_constant]] ConstantBuffer<WholePush> whole;
void wholePixel<let one : bool>(uint group, uint2 place) {
    const uint across = (whole.size.x + 15u) / 16u, at = whole.tiles[group];
    const uint2 xy = uint2(at % across, at / across) * 16u + place;
    if (any(xy >= whole.size)) return;
    float4 ow = float4(0);
    float3 s = float3(0);
    if (whole.glass != 0u && whole.near.Load(int3(xy, 0)).y != 0.0) {
        ow = whole.sharpOw.Load(int3(xy, 0));
        if (!one) s = whole.sharpS.Load(int3(xy, 0)).xyz;
    } else {
        for (int k = 0; k < 4; ++k) {
            const float4 c = loadMS(whole.color, int2(xy), k);
            if (c.w > 0.0) {
                s += c.rgb;
                ow.w += 1.0;
            } else ow.rgb += c.rgb;
        }
        if (one) ow.rgb = s;
        ow = roundHalf4(ow * 0.25), s = roundHalf3(s * 0.25);
    }
    whole.ow.Store(xy, ow);
    if (!one) whole.s.Store(xy, float4(s, 0.0));
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csWhole(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { wholePixel<false>(gid.x, lid.xy); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csWholeOne(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { wholePixel<true>(gid.x, lid.xy); }
