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
// 12 bits; over 15 whether it is lit; and over 16 whether one that shows none of it shows what stands before its plane. There a
// shadow narrower than a place may lie, since things that touch darken what is beside them, and no place knows of it.
// And over 17 whether the sixteen places about it, four by four, all show first a thing and plane that are its own: those tell how
// light bends between the four (from_coarser.slang).
static const uint kCountAt = 12u, kLitAt = 15u, kBesideAt = 16u, kAroundAt = 17u;

// What a tile's pixels ask of the places about them, each looked up once: the first surface of 8 by 8 places,
// two beyond the tile's own on one side and one on the other.
static const int kRing = 8;
groupshared float3 groupAt[kRing * kRing], groupFlat[kRing * kRing];
groupshared bool groupEven[kRing * kRing];  // whether the sixteen about the four that begin at a place are one thing's, on its plane
groupshared uint groupDraw[kRing * kRing], groupMany[kRing * kRing], groupMore[kRing * kRing];

float3 pointOf(SurfaceCamera c, float2 px, float depth) { return c.origin + sight(c, px) * depth + (c.perspective == 0.0 ? c.across * px.x + c.down * px.y : 0.0); }
void put(uint* chunks, int2 q, uint i) {
    groupMany[i] = 0u;
    const SurfaceCamera d = gJoin.frame->coarse;
    if (any(q < 0) || any(q >= int2(d.width, d.height))) return;
    const uint2 key = gJoin.coarseK.Load(int3(q, 0));
    const uint many = key.y >> 28;
    if (many == 0u) return;
    const Surface o = unpackSurface(key, gJoin.coarseS.Load(int3(q, 0)), 0u);
    groupAt[i] = pointOf(d, float2(q) + o.place, o.depth), groupFlat[i] = o.flat, groupDraw[i] = thingIn(chunks, o.triangle), groupMany[i] = many;
    groupMore[i] = many > 1u ? gJoin.coarseMore.Load(int3(q, 0)) : 0u;
}
bool even(int2 r) {  // r: in the ring
    if (any(r < 1) || any(r + 2 >= kRing)) return false;
    const uint i = uint(r.y * kRing + r.x);
    if (groupMany[i] == 0u) return false;
    const SurfaceCamera d = gJoin.frame->coarse;
    const float near = 1.5 * d.pixel * (d.perspective != 0.0 ? dot(groupAt[i] - d.origin, d.ahead) / dot(d.ahead, d.ahead) : 1.0);
    for (int y = -1; y < 3; ++y)
        for (int x = -1; x < 3; ++x) {
            const uint o = uint((r.y + y) * kRing + r.x + x);
            if (groupMany[o] == 0u || groupDraw[o] != groupDraw[i] || abs(dot(groupAt[o] - groupAt[i], groupFlat[i])) >= near || dot(groupFlat[o], groupFlat[i]) <= .9) return false;
        }
    return true;
}
uint joinOf(uint* chunks, Surface s, int2 p, int2 ring) {
    if (!s.lit) return 0u;
    const SurfaceCamera c = gJoin.frame->camera;
    const float3 at = pointOf(c, float2(p) + s.place, s.depth);
    const float near = 1.5 * c.pixel * (c.perspective != 0.0 ? s.depth : 1.0);
    // Things lie on others by less than a pixel, and one's light says nothing of the other's.
    const uint draw = thingIn(chunks, s.triangle);
    const int2 corner = (p - 1) >> 1;
    uint word = 1u << kLitAt;
    [ForceUnroll] for (uint k = 0; k < 4; ++k) {
        const int2 q = corner + int2(k & 1u, k >> 1), r = q - ring;
        const uint i = uint(r.y * kRing + r.x), many = groupMany[i];
        if (many == 0u) continue;
        if (groupDraw[i] == draw && abs(dot(groupAt[i] - at, s.flat)) < near && dot(groupFlat[i], s.flat) > .9) {
            word |= 1u << 3u * k;
            continue;
        }
        bool found = false;
        for (uint j = 1; j < many && !found; ++j) {
            const uint4 other = gJoin.coarseOthers[groupMore[i] + j - 1u];
            if (thingIn(chunks, other.w) != draw) continue;
            const Surface o = unpackSurface(other.xy, other.zw, 0u);
            if (abs(dot(pointOf(gJoin.frame->coarse, float2(q) + o.place, o.depth) - at, s.flat)) >= near || dot(o.flat, s.flat) <= .9) continue;
            word |= (j + 1u) << 3u * k, found = true;
        }
        if (!found && dot(groupAt[i] - at, s.flat) > near) word |= 1u << kBesideAt;
    }
    const int2 r = corner - ring;
    if ((word & 0xfffu) == 0x249u && groupEven[r.y * kRing + r.x]) word |= 1u << kAroundAt;
    return word;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csJoin(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const SurfaceCamera c = gJoin.frame->camera;
    uint* chunks = (uint*)(gJoin.frame + 1);
    const int2 ring = int2(group.xy) * 4 - 2, mine = int2(lane % uint(kRing), lane / uint(kRing));
    put(chunks, ring + mine, lane);
    GroupMemoryBarrierWithGroupSync();
    groupEven[lane] = even(mine);
    GroupMemoryBarrierWithGroupSync();
    if (any(id.xy >= uint2(c.width, c.height))) return;
    const int2 p = int2(id.xy);
    const uint2 key = gJoin.k.Load(int3(p, 0));
    const uint count = key.y >> 28;
    uint first = 0u;
    if (count != 0u) first = joinOf(chunks, unpackSurface(key, gJoin.s.Load(int3(p, 0)), kFirstSurface), p, ring) | count << kCountAt;
    gJoin.joins.Store(p, first);
    if (count < 2u) return;
    const uint more = gJoin.more.Load(int3(p, 0));
    for (uint k = 0; k + 1u < count; ++k) {
        if (more + k >= gJoin.room) break;
        const uint4 r = gJoin.others[more + k];
        gJoin.rest[more + k] = joinOf(chunks, unpackSurface(r.xy, r.zw, more + k), p, ring);
    }
}
