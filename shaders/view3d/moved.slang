// What engine.shutter.motion (view3d/shutter.h) takes from a view's surfaces (surfaces.slang): each pixel's nearest one, by how
// near it is and its draw, and its motion on the screen over the view's part of the shutter. A group is a tile, whose
// distinct motions it lists. And the same of the layer under the nearest surfaces, for engine.shutter.lookup, in its tiles.
import palladion.gpu.push;
#include "half16.slang"
#include "palladion/msaa.slang"
#include "draw_code.slang"
#include "surfaces.slang"
#include "moves.slang"
#include "cutter.slang"
#include "distinct.slang"
struct Chunk { uint draw, place, looks, places, mesh, indices, triangles, points; };  // shade.slang's

struct MovedPush {
    DrawMotion* draws;
    uint* chunks;    // view3d::chunk_draws' words
    uint4* rest;     // Surfaces', whose textures are below
    List* own;       // the tile's list, row after row, and with `layers` 2 the transparent layer's, which begins as the same
    uint2 size;
    float scale;     // of the way between the two ends, where the later one is short of the interval's
    float tolerance; // px between motions that count as one
    float2 depth;    // the raster's depth at a distance (view3d::raster_depth)
    uint flags;      // 1: in perspective; bits 1–2: layers; 8: paint bits follow chunk_draws; 16: rims after those
    uint count;      // of `chunks`; the copies' come after them
    [MayBeNullIn("csMoved csMovedShapes")]
    uint* tiles;     // the tiles that the view is drawn in, x | y << 16 after eight words, or null: all of them
    [MayBeNull] Chunk* copies;  // null: there are none
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<WTexture2D<uint2>> near;  // one over the distance, for an orthographic camera too; and one more than thingOf, 0 for none
    DescriptorHandle<WTexture2D<float2>> motion;
    DescriptorHandle<Texture2DMS<float4>> shapes;  // shape.slang's, where some draw changes its shape
};
[[vk::push_constant]] ConstantBuffer<MovedPush> g;

uint2 drawAndThing(uint triangle) {
    const uint chunk = (triangle - 1u) >> (g.chunks[0] & 31u);
    if (chunk < g.count) return uint2(g.chunks[1u + chunk]);
    const Chunk copy = g.copies[chunk - g.count];
    return uint2(copy.draw, thingOf(copy.draw, copy.place));
}
bool changesPaint(uint draw) {
    const uint end = 1u + (g.chunks[0] >> 5u);  // after the surface chunks: the card draw, then the bitset
    if (draw >= g.chunks[end]) return false;
    return (g.chunks[end + 1u + (draw >> 5u)] & (1u << (draw & 31u))) != 0u;
}

// Only a narrow band on the skin goes with a sliding edge. On its triangle the cutter's signed
// distance is a function of pixel and time. The normal velocity is -d/dt divided by its spatial
// gradient: a slice at a grazing angle can run far faster than the cutter itself.
struct Rim {
    uint next, shape, pad0, pad1;
    CutterPlace now, from, to;
};
float outside(uint shape, float3 p) {
    if (shape == 0u) return -p.z;
    if (shape == 1u) return max(max(abs(p.x), abs(p.y)), abs(p.z)) - 0.5;
    return (shape == 2u ? length(p) : max(length(p.xy), abs(p.z))) - 0.5;
}
float2 atRim(uint draw, int2 xy, Surface s) {
    uint end = 1u + (g.chunks[0] >> 5u);
    const uint draws = g.chunks[end];
    if (draw >= draws) return float2(0);
    end += 1u + ((g.flags & 8u) != 0u ? (draws + 31u) / 32u : 0u);
    uint* base = g.chunks + ((end + 3u) & ~3u);
    uint next = base[16u + draw];
    if (next == 0u) return float2(0);
    SurfaceCamera* c = (SurfaceCamera*)base;
    const float3 p = surfacePoint(c, xy, s);
    const float3 ray = c->perspective != 0.0 ? p - c->origin : c->ahead;
    const float along = dot(ray, s.flat);
    if (abs(along) < 1e-7) return float2(0);
    const float scale = c->perspective != 0.0 ? s.depth : 1.0;
    const float3 dx = scale * (c->across - ray * (dot(c->across, s.flat) / along));
    const float3 dy = scale * (c->down - ray * (dot(c->down, s.flat) / along));
    float2 change = float2(0);
    float most = 0.0;
    for (; next != 0u;) {
        Rim* r = (Rim*)(base + next);
        const float3 q = r->now.into(p);
        const float here = outside(r->shape, q);
        const float way = (outside(r->shape, r->from.into(p)) - outside(r->shape, r->to.into(p))) * g.scale;
        const float2 grad = float2(outside(r->shape, q + r->now.way(dx)), outside(r->shape, q + r->now.way(dy))) - here;
        const float single = length(grad);
        // Carry the rim, not the interior's paint. Ease back onto the skin over the next pixel or two.
        const float weight = 1.0 - smoothstep(abs(way) + single, 2.0 * abs(way) + 2.0 * single, abs(here));
        if (single > 1e-10 && weight > most && abs(way) < single * 128.0) {
            most = weight;
            change = grad * (weight * way / (single * single));
        }
        next = r->next;
    }
    return change;
}

float2 moved<let shapes : bool>(int2 xy, out bool changing) {
    changing = false;
    const uint2 k = g.k.Load(int3(xy, 0));
    const uint count = k.y >> 28;
    uint2 near = uint2(0);
    float2 motion = float2(0);
    if (count != 0u) {
        float away = asfloat(k.x);
        uint2 seen = g.s.Load(int3(xy, 0));
        uint2 surface = k;
        uint triangle = seen.y;
        const bool paint = (g.flags & 8u) != 0u;
        if (count > 1u) {
            const uint first = g.more.Load(int3(xy, 0));
            for (uint i = 0; i + 1u < count; ++i) {
                const uint4 r = g.rest[first + i];
                // Motion follows the nearest hit. Paint at any covered sample contributes to the view.
                if (paint) changing = changing || changesPaint(drawAndThing(asfloat(r.x) < away ? triangle : r.w).x);
                if (asfloat(r.x) < away) {
                    away = asfloat(r.x);
                    triangle = r.w;
                    surface = r.xy;
                    seen = r.zw;
                }
            }
        }
        const uint2 hit = drawAndThing(triangle);
        near = uint2(asuint(1.0 / max(away, 1e-6)), hit.y + 1u);
        const DrawMotion d = g.draws[hit.x];
        if (paint) changing = changing || changesPaint(hit.x);
        const bool shape = shapes && changes(d);
        changing = changing || shape;
        if (shape) motion = shapeMotion(g.shapes, xy, drawCode(hit.x, false));
        else motion = motionOf(d, xy, g.depth.x + ((g.flags & 1u) != 0u ? g.depth.y / away : g.depth.y * away), g.scale);
        if ((g.flags & 16u) != 0u) motion += atRim(hit.x, xy, unpackSurface(surface, seen, kFirstSurface));
        motion = resting(motion);
    }
    g.near.Store(xy, near);
    g.motion.Store(xy, motion);
    return motion;
}
void tile<let shapes : bool>(uint2 group, uint2 place, uint i) {
    const uint2 tiles = (g.size + 15u) / 16u;
    if (g.tiles != nullptr) group = uint2(g.tiles[8u + group.x] & 0xffffu, g.tiles[8u + group.x] >> 16u);
    const uint2 xy = group * 16u + place;
    const bool ours = all(xy < g.size);
    if (i == 0u) sharedFlags = 0u;
    sharedMotion[i] = 0u;
    bool changing = false;
    if (ours) sharedMotion[i] = packed(moved<shapes>(int2(xy), changing));
    GroupMemoryBarrierWithGroupSync();
    // The views drawn and lit separately can show different light even at the same place. csNeed reads
    // this flag only on the first view. The first barrier in distinct completes the group OR.
    if (changing) InterlockedOr(sharedFlags, kChanging);
    const uint at = group.y * tiles.x + group.x;
    distinct(i, ours, kMost, g.tolerance, g.own + at);
    if (i == 0u && (g.flags & 4u) != 0u) g.own[2u * tiles.x * tiles.y + at] = g.own[at];
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csMoved(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<false>(gid.xy, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csMovedShapes(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<true>(gid.xy, lid.xy, i); }

void under<let shapes : bool>(uint group, uint2 place) {
    const uint at = g.tiles[8u + group];
    const uint2 xy = uint2(at & 0xffffu, at >> 16u) * 16u + place;
    bool changing;
    if (all(xy < g.size)) moved<shapes>(int2(xy), changing);
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csMovedUnder(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { under<false>(gid.x, lid.xy); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csMovedUnderShapes(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { under<true>(gid.x, lid.xy); }
