// One view of engine.shutter (view3d/shutter.h) from its raster: each pixel's light, as the stored view has it, and beside
// it the nearest sample's motion on the screen over the view's part of the shutter and its depth, which tells which of two
// surfaces is nearer. Every triangle of a draw moves as the draw does, so a place's motion follows from its depth and its
// draw, and the raster interpolates nothing for it; of a draw that changes its shape, shape.slang has drawn it. A group is a tile, whose distinct motions it lists.
#include "half16.slang"
#include "palladion/msaa.slang"
#include "draw_code.slang"
#include "distinct.slang"
#include "tail_route.slang"
#include "tail_enqueue.slang"
#include "places.slang"
import palladion.gpu.bump;
#ifdef VIEW_AIR
#include "air.slang"
#endif

// Where the draw's surface at p = (x px, y px, depth, 1) is at one end of the interval: (x + dot(dx, p), y + dot(dy, p))
// / (1 + dot(dw, p)) with dx, dy as x' - x: all zero for one that stands still.
struct End { float4 dx, dy, dw; };
struct DrawMotion { End from, to; };  // a large from.dw.w: the draw changes its shape
bool changes(DrawMotion d) { return d.from.dw.w > 1e29; }
// Of the draw with this code at a pixel, by shape.slang: its nearest sample's.
float2 shapeMotion(DescriptorHandle<Texture2DMS<float4>> shapes, int2 xy, float code) {
    float2 motion = float2(0);
    float near = -1.0;
    for (int k = 0; k < 4; ++k) {
        const float4 s = loadMS(shapes, xy, k);
        if (s.w == abs(code) && s.z > near) { near = s.z; motion = s.xy; }
    }
    return motion;
}
struct MotionPush {
    DrawMotion* draws;
    uint2 size;
    float scale;  // of the way between the two ends, where the later one is short of the interval's
    float tolerance;  // px between motions that count as one
    List* own;        // the tile's list, row after row; csUnder's: the tiles it resolves, a word each
    uint* heads;      // csMotionGlass': the transparent surfaces' lists and their lengths, for `target` px (the height in the high half), then the tickets
    BumpCounter* queues;  // of those lists, for the view's own kernels (resolve_store.slang, tail.slang)
    uint* seen;       // the tiles that have one: a dispatch's three words, one more, the tiles
    uint2* air;       // with VIEW_AIR what lies in the air at the view's instant (air.slang)
    float range;      // draw_code.slang's
    uint target;
    DescriptorHandle<Texture2DMS<float4>> color;
    DescriptorHandle<Texture2DMS<float>> depth;
    DescriptorHandle<WTexture2D<float4>> ow;
    DescriptorHandle<WTexture2D<float4>> s;  // not bound with one light (regions/shutter.slang's ONE_LIGHT)
    DescriptorHandle<WTexture2D<float2>> motion;
    DescriptorHandle<WTexture2D<float2>> near;  // the depth and the draw's code, 0 where there is none
    DescriptorHandle<Texture2DMS<float4>> shapes;  // shape.slang's, where some draw changes its shape
};
[[vk::push_constant]] ConstantBuffer<MotionPush> g;

float2 shift(End e, float4 p) {
    const float w = dot(e.dw, p);
    return (float2(dot(e.dx, p), dot(e.dy, p)) - p.xy * w) / max(1.0 + w, 1e-3);  // behind the camera there: far off
}

#ifdef VIEW_AIR
struct SumInAir : AirSamples {
    float4 c[4];
    float4 ow;
    float3 s;
    [mutating] void seen(uint those, Air a) {
        [ForceUnroll] for (uint i = 0; i < 4; ++i) {
            if ((those >> i & 1u) == 0u) continue;
            const bool lit = c[i].w > 0.0;
            float3 shown = lit ? float3(0) : c[i].rgb, light = lit ? c[i].rgb : float3(0);
            float weight = lit ? 1.0 : 0.0;
            through(a, 1.0, shown, light, weight);
            ow += float4(shown, weight), s += light;
        }
    }
};
#endif
// What a pixel of the raster holds, and its motion.
float2 resolve<let one : bool>(int2 xy) {
    float4 c[4];
    for (int k = 0; k < 4; ++k) c[k] = loadMS(g.color, xy, k);
    float4 ow = float4(0);
    float3 s = float3(0);
#ifdef VIEW_AIR
    AirHead* air = (AirHead*)g.air;
    float along[4];
    [ForceUnroll] for (int k = 0; k < 4; ++k) along[k] = airDistance(air, loadMS(g.depth, xy, k));
    SumInAir sum = {c, ow, s};
    samplesInAir(air, float2(xy) + 0.5, along, sum);
    ow = sum.ow, s = sum.s;
#else
    for (int k = 0; k < 4; ++k) {
        if (c[k].w > 0.0) {
            s += c[k].rgb;
            ow.w += 1.0;
        } else ow.rgb += c[k].rgb;
    }
#endif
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
        const float4 p = float4(float2(xy) + 0.5, near, 1.0);
        if (changes(d)) motion = shapeMotion(g.shapes, xy, code);
        else motion = clamp((shift(d.to, p) - shift(d.from, p)) * g.scale, -8192.0, 8192.0);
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
    const uint2 target = uint2(g.target & 0xffffu, g.target >> 16u);
    const uint pixel = xy.y * target.x + xy.x;
    const uint cells = cellCount(target), cell = cellOf(xy, target.x);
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
    if (!bumpRefused(ticket)) putTicket(g.heads + max(2u * cells, 8u * 4096u), ticket, listed ? pixel | links << 28 : pixel, g.heads[cell]);
}

void tile<let one : bool, let glass : bool>(uint2 group, uint2 place, uint i) {
    const uint2 xy = group * 16u + place;
    const bool ours = all(xy < g.size);
    if (i == 0u) sharedGlass = 0u;
    sharedMotion[i] = 0u;
    if (ours) sharedMotion[i] = packed(resolve<one>(int2(xy)));
    GroupMemoryBarrierWithGroupSync();
    const uint2 tiles = (g.size + 15u) / 16u;
    const uint at = group.y * tiles.x + group.x;
    distinct(i, ours, kMost, g.tolerance, g.own + at);
    if (!glass) return;
    // The transparent layer's motions are the solid one's where it has nothing.
    if (i == 0u) g.own[tiles.x * tiles.y + at] = g.own[at];
    route(xy, ours, i, at);
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csMotion(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<false, false>(gid.xy, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csMotionOne(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<true, false>(gid.xy, lid.xy, i); }

[shader("compute")]
[numthreads(16, 16, 1)]
void csMotionGlass(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<false, true>(gid.xy, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csMotionGlassOne(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<true, true>(gid.xy, lid.xy, i); }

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
            const float4 p = float4(float2(xy) + 0.5, depthOf(near.x, layer.range), 1.0);
            if (changes(d)) motion = shapeMotion(layer.shapes, int2(xy), near.y);
            else motion = clamp((shift(d.to, p) - shift(d.from, p)) * layer.scale, -8192.0, 8192.0);
            layer.motion.Store(xy, motion);
        } else motion = layer.solid.Load(int3(xy, 0));
        sharedMotion[i] = packed(motion);
    }
    GroupMemoryBarrierWithGroupSync();
    distinct(i, ours, kMost, layer.tolerance, layer.own + tiles.x * tiles.y + at);
}

// The layer under the nearest surfaces, in the tiles that it was drawn in; its motions are listed nowhere.
void under<let one : bool>(uint group, uint2 place) {
    const uint across = (g.size.x + 15u) / 16u, at = ((uint*)g.own)[group];
    const uint2 xy = uint2(at % across, at / across) * 16u + place;
    if (all(xy < g.size)) resolve<one>(int2(xy));
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csUnder(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { under<false>(gid.x, lid.xy); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csUnderOne(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { under<true>(gid.x, lid.xy); }
