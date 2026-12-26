//! targets spirv
// Which pixels of a view at half its size (coarser.slang) answer for each surface of the view: of the four about it there,
// those that show its own thing and plane, and by which of their surfaces. Once for a view, for no lamp is in it: whatever is
// asked at half the size is read by the same words (from_coarser.slang).
#include "../view3d/surfaces.slang"

struct Joining {
    SurfaceCamera camera, coarse;
};  // then view3d::chunk_draws
struct JoinPush {
    Joining* frame;
    uint4* others;
    uint4* coarseOthers;
    uint* rest;        // by Surface::index, a word like a pixel's
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<Texture2D<uint2>> coarseK;
    DescriptorHandle<Texture2D<uint2>> coarseS;
    DescriptorHandle<Texture2D<uint>> coarseMore;
    DescriptorHandle<RWTexture2D<uint>> joins;
    uint room, pad;
};
[[vk::push_constant]] ConstantBuffer<JoinPush> gJoin;

// A word: for each of the four, three bits: 0 no surface of it, or 1 + which; in a pixel's own how many surfaces it has, over
// 12 bits; and over 15 whether it is lit.
static const uint kCountAt = 12u, kLitAt = 15u;

uint joinOf(uint* chunks, Surface s, int2 p) {
    if (!s.lit) return 0u;
    const SurfaceCamera c = gJoin.frame->camera, d = gJoin.frame->coarse;
    const float2 px = float2(p) + s.place;
    const float3 way = sight(c, px), at = c.origin + way * s.depth + (c.perspective == 0.0 ? c.across * px.x + c.down * px.y : 0.0);
    const float near = 1.5 * c.pixel * (c.perspective != 0.0 ? s.depth : 1.0);
    const uint bits = chunks[0] & 31u, chunk = (s.triangle - 1u) >> bits;
    const int2 corner = (p - 1) >> 1;
    uint word = 1u << kLitAt, draw = ~0u;
    [ForceUnroll] for (uint k = 0; k < 4; ++k) {
        const int2 q = corner + int2(k & 1u, k >> 1);
        if (any(q < 0) || any(q >= int2(d.width, d.height))) continue;
        uint2 key = gJoin.coarseK.Load(int3(q, 0)), it = gJoin.coarseS.Load(int3(q, 0));
        const uint many = key.y >> 28, more = many > 1u ? gJoin.coarseMore.Load(int3(q, 0)) : 0u;
        for (uint j = 0; j < many; ++j) {
            if (j != 0u) {
                const uint4 r = gJoin.coarseOthers[more + j - 1u];
                key = r.xy, it = r.zw;
            }
            // Things lie on others by less than a pixel, and one's light says nothing of the other's.
            if ((it.y - 1u) >> bits != chunk) {
                if (draw == ~0u) draw = drawIn(chunks, s.triangle);
                if (drawIn(chunks, it.y) != draw) continue;
            }
            const Surface o = unpackSurface(key, it, 0u);
            const float2 there = float2(q) + o.place;
            const float3 other = d.origin + sight(d, there) * o.depth + (d.perspective == 0.0 ? d.across * there.x + d.down * there.y : 0.0);
            if (abs(dot(other - at, s.flat)) >= near || dot(o.flat, s.flat) <= .9) continue;
            word |= (j + 1u) << 3u * k;
            break;
        }
    }
    return word;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csJoin(uint3 id : SV_DispatchThreadID) {
    const SurfaceCamera c = gJoin.frame->camera;
    if (any(id.xy >= uint2(c.width, c.height))) return;
    uint* chunks = (uint*)(gJoin.frame + 1);
    const int2 p = int2(id.xy);
    const uint2 key = gJoin.k.Load(int3(p, 0));
    const uint count = key.y >> 28;
    uint first = 0u;
    if (count != 0u) first = joinOf(chunks, unpackSurface(key, gJoin.s.Load(int3(p, 0)), kFirstSurface), p) | count << kCountAt;
    gJoin.joins.Store(p, first);
    if (count < 2u) return;
    const uint more = gJoin.more.Load(int3(p, 0));
    for (uint k = 0; k + 1u < count; ++k) {
        if (more + k >= gJoin.room) break;
        const uint4 r = gJoin.others[more + k];
        gJoin.rest[more + k] = joinOf(chunks, unpackSurface(r.xy, r.zw, more + k), p);
    }
}
