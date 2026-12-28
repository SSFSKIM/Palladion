// Which texels of the copies that an author's shader paints are to be worked out (cpp's crowd.h, engine.crowd.marks): a tile for each
// such copy that is seen, in the order in which the list counts them. A tile has a texel for each pixel that its copy takes in the
// middle of the shutter; where all of them wouldn't fit into the room, all are as much coarser as it takes.
//
// marksWant says of each 64 copies seen how many texels they want at each of the scales; marksFit takes the first scale at which all
// fit and says where each 64 begin; marksWrite writes the tiles.
#include "crowd.h.slang"
#include "crowd_tiles.h.slang"
static const uint kScales = 12u;           // each a half of the texels of the one before
static const float kMostSide = 1024.0;     // texels
static const uint kLots = 1u << 30;        // sums stay there: the order in which they are added changes nothing
struct MarksGroup { uint tiles; uint texels[kScales]; };  // of 64 copies; from marksFit on where they begin: the first tile, and in texels[0] the first texel
struct Push {
    CrowdHead* head;
    float* copies;
    uint* seen;
    CrowdTiles* tiles;
    uint* blocks;
    MarksGroup* groups;
    uint room;           // texels
    uint most;           // tiles
};
[[vk::push_constant]] ConstantBuffer<Push> gPush;

float2 sidesOf(Leaf l) {  // px
    float2 at[4];
    [ForceUnroll] for (uint c = 0; c < 4; ++c) {
        const float3 p = l.corner + ((c & 1) != 0 ? l.across : 0.0) + ((c & 2) != 0 ? l.up : 0.0);
        if (!(p.z > gPush.head->near)) return kMostSide;
        at[c] = crowdOnto(gPush.head, p);
    }
    return float2(max(distance(at[0], at[1]), distance(at[2], at[3])), max(distance(at[0], at[2]), distance(at[1], at[3])));
}
uint2 sizeOf(float2 sides, uint scale) {
    const float2 n = clamp(ceil(sides * exp2(-0.5 * float(scale)) - 0.25), 1.0, kMostSide);
    return select(n > 1.0, uint2(n) + 2u, 1u);  // tileShare's one more past each end
}
// The copy's place in `copies`, and whether a shader paints it.
bool paintedAt(uint copy, out uint at) {
    at = 0;
    if (copy >= crowdFound(gPush.head)->seen) return false;
    at = gPush.seen[copy];
    const uint which = ((uint*)gPush.copies)[at * crowdStride(gPush.head->poses) + 9 * gPush.head->poses + 4];
    return (crowdWears(gPush.head)[crowdDrawOf(which)].flags & kCrowdPainted) != 0;
}
Leaf middleOf(uint at) { return leafAt(gPush.copies, gPush.head->poses, at, gPush.head->poses / 2); }

groupshared Atomic<uint> gTiles;
groupshared Atomic<uint> gTexels[kScales];
[numthreads(64, 1, 1)]
void marksWant(uint3 group : SV_GroupID, uint index : SV_GroupIndex) {
    if (index == 0) gTiles.store(0u);
    if (index < kScales) gTexels[index].store(0u);
    GroupMemoryBarrierWithGroupSync();
    const uint first = group.x + 1024u * group.y;
    uint at;
    if (paintedAt(64u * first + index, at)) {
        const float2 sides = sidesOf(middleOf(at));
        gTiles.add(1u);
        [ForceUnroll] for (uint k = 0; k < kScales; ++k) {
            const uint2 n = sizeOf(sides, k);
            gTexels[k].add(n.x * n.y);
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (index == 0) gPush.groups[first].tiles = gTiles.load();
    if (index < kScales) gPush.groups[first].texels[index] = gTexels[index].load();
}

groupshared uint gSums[256][kScales + 1u];
groupshared uint gScale;
[numthreads(256, 1, 1)]
void marksFit(uint index : SV_GroupIndex) {
    const uint n = (crowdFound(gPush.head)->seen + 63u) / 64u, each = (n + 255u) / 256u;
    const uint from = min(index * each, n), until = min(from + each, n);
    uint sums[kScales + 1u];
    [ForceUnroll] for (uint k = 0; k <= kScales; ++k) sums[k] = 0;
    for (uint g = from; g < until; ++g) {
        [ForceUnroll] for (uint k = 0; k < kScales; ++k) sums[k] = min(sums[k] + gPush.groups[g].texels[k], kLots);
        sums[kScales] += gPush.groups[g].tiles;
    }
    [ForceUnroll] for (uint k = 0; k <= kScales; ++k) gSums[index][k] = sums[k];
    GroupMemoryBarrierWithGroupSync();
    if (index == 0) {
        uint scale = kScales, texels = 0, tiles = 0;
        for (uint k = 0; k < kScales && scale == kScales; ++k) {
            texels = 0;
            for (uint t = 0; t < 256u; ++t) texels = min(texels + gSums[t][k], kLots);
            if (texels <= gPush.room) scale = k;
        }
        for (uint t = 0; t < 256u; ++t) tiles += gSums[t][kScales];
        if (scale == kScales) texels = tiles = 0;  // not one of them then
        gScale = scale;
        CrowdTiles o = {};
        o.tiles = tiles, o.texels = texels, o.pad = scale;
        const uint blocks = (texels + kTileBlock - 1u) / kTileBlock;
        o.groups = uint3(min(blocks, 32768u), (blocks + 32767u) / 32768u, 1u);
        *gPush.tiles = o;
    }
    GroupMemoryBarrierWithGroupSync();
    if (gScale == kScales) return;
    uint tile = 0, texel = 0;
    for (uint t = 0; t < index; ++t) tile += gSums[t][kScales], texel += gSums[t][gScale];
    for (uint g = from; g < until; ++g) {
        MarksGroup* at = gPush.groups + g;
        const uint tiles = at->tiles, texels = at->texels[gScale];
        at->tiles = tile, at->texels[0] = texel;
        tile += tiles, texel += texels;
    }
}

groupshared uint gSizes[64];
[numthreads(64, 1, 1)]
void marksWrite(uint3 group : SV_GroupID, uint index : SV_GroupIndex) {
    const uint copy = 64u * (group.x + 1024u * group.y) + index;
    if (gPush.tiles->tiles == 0) return;
    uint at;
    const bool mine = paintedAt(copy, at);
    Leaf l = {};
    uint2 size = 0;
    if (mine) l = middleOf(at), size = sizeOf(sidesOf(l), gPush.tiles->pad);
    gSizes[index] = size.x * size.y;
    GroupMemoryBarrierWithGroupSync();
    if (!mine) return;
    const MarksGroup from = gPush.groups[copy / 64u];
    uint tile = from.tiles, first = from.texels[0];
    for (uint k = 0; k < index; ++k) tile += gSizes[k] != 0 ? 1u : 0u, first += gSizes[k];
    if (tile >= gPush.most) return;
    CrowdHead* head = gPush.head;
    const uint* look = (uint*)gPush.copies + at * crowdStride(head->poses) + 9 * head->poses;
    CrowdTile o;
    // The camera's space in the middle of the shutter to the scene's.
    [ForceUnroll] for (uint k = 0; k < 3; ++k) {
        const float4 to = head->scene[k];
        o.corner[k] = dot(to, float4(l.corner, 1)), o.across[k] = dot(to.xyz, l.across), o.up[k] = dot(to.xyz, l.up);
    }
    o.draw = crowdWears(head)[crowdDrawOf(look[4])].draw, o.row = look[8];
    o.first = first, o.size = size.x | size.y << 16, o.child = 0u, o.at = uint2(copy, 0u);
    crowdTiles(gPush.tiles)[tile] = o;
    for (uint b = (first + kTileBlock - 1u) / kTileBlock; b * kTileBlock < first + size.x * size.y; ++b) gPush.blocks[b] = tile;
}
