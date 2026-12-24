// engine.lens2d: a part of a kept picture as the lens blurs it, by a disc of one width (C4; world_layout.h says what it
// holds). In three passes of its own and one that looks at the outcome:
//   lensLight   the picture as light, averaged down to the copy's cells, as far around the part as the disc reaches;
//   lensSums    along each row of those, what the cells up to each add up to, in blocks of 64;
//   lensGather  each cell's disc: of every row what it holds whole, by two of the sums, and the cells that its edge cuts,
//               each by how much of it lies inside;
//   lensTiles   what each tile of the copy is.
#include "world_read.slang"

struct Lens {
    uint* table;         // Copy::table: the picture's parts, then the disc
    uint64_t* products;  // the picture's parts
    uint4* light;        // binary32
    uint4* sums;
    uint* copy;
    int2 corner;         // the picture's cell where the first cell of `light` begins, from the first part's corner
    uint2 parts;         // of the picture
    uint2 size;          // cells of `light`
    uint2 reach;
    uint halvings;
    uint adding;
    uint disc;           // the word of the table where the disc begins
    uint tiles;          // of the copy, across, and down in the high half
    // What world_read.slang asks for, and nothing here uses.
    uint reads;
    uint copies;
};
[[vk::push_constant]] ConstantBuffer<Lens> g;

static const uint kBlock = 64u;

// A cell of the picture, encoded.
float4 pictureCell(int2 at) {
    uint* word = tileWord(0u, g.parts, 0u, at >> 4, uint(LAYER_PART));
    if (word == nullptr) return float4(0.0f);
    const uint kind = *word & 7u;
    if (kind == LAYER_EMPTY) return float4(0.0f);
    const uint2 in = uint2(at & 15);
    const uint2 tile = uint2(at >> 4), of = tile / uint(LAYER_PART);
    uint4* part = (uint4*)g.table + LAYER_PART_WORDS / 4 * (of.y * g.parts.x + of.x);
    uint* w = (uint*)g.products[part[1].x] + (*word >> 4);
    float4 v = float4(0.0f);
    if (kind == LAYER_ONE) v = layerWide(*(uint2*)w);
    else if (kind == LAYER_EIGHTH) {
        const float3 x = layerParabola(float(in.x) * 0.125f), y = layerParabola(float(in.y) * 0.125f);
        [ForceUnroll] for (uint b = 0u; b < 3u; ++b)
            [ForceUnroll] for (uint a = 0u; a < 3u; ++a) v += (x[a] * y[b]) * layerWide(((uint2*)w)[3u * b + a]);
    } else {
        const uint4 ends = ((uint4*)w)[0];
        v = layerWide(ends.xy) + (layerBytes(w[4u + (in.y + LAYER_BORDER) * LAYER_PITCH + in.x + LAYER_BORDER]) * layerWide(ends.zw)) * (1.0f / 255.0f);
    }
    v *= 1.0f / 65535.0f;
    const float a = (*word & LAYER_OPAQUE) != 0u ? 1.0f : clamp(v.w, 0.0f, 1.0f);
    return float4(clamp(v.xyz, float3(0.0f), float3(a)), a);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void lensLight(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= g.size)) return;
    const int each = 1 << int(g.halvings);
    const int2 from = g.corner + int2(t.xy) * each;
    float4 v = float4(0.0f);
    for (int y = 0; y < each; ++y)
        for (int x = 0; x < each; ++x) v += lightOf(pictureCell(from + int2(x, y)), g.adding != 0u);
    g.light[t.y * g.size.x + t.x] = asuint(v * (1.0f / float(each * each)));
}

[shader("compute")]
[numthreads(64, 1, 1)]
void lensSums(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint row = 64u * group.y + lane;
    if (row >= g.size.y) return;
    const uint first = kBlock * group.x, at = row * g.size.x;
    float4 sum = float4(0.0f);
    for (uint x = first; x < min(first + kBlock, g.size.x); ++x) {
        sum += asfloat(g.light[at + x]);
        g.sums[at + x] = asuint(sum);
    }
}
// Of the cells from a to b, at most kBlock of them, of the row that begins at `row`.
float4 rowSum(uint row, uint a, uint b) {
    float4 v = asfloat(g.sums[row + b]);
    if (a % kBlock != 0u) v -= asfloat(g.sums[row + a - 1u]);
    if (a / kBlock != b / kBlock) v += asfloat(g.sums[row + (a | (kBlock - 1u))]);
    return v;
}

uint2 cells() { return uint2(g.tiles & 0xFFFFu, g.tiles >> 16) * uint(COPY_TILE) + 2u; }
uint firstCell() { return ((g.tiles & 0xFFFFu) * (g.tiles >> 16) + 3u) & ~3u; }

[shader("compute")]
[numthreads(8, 8, 1)]
void lensGather(uint3 t : SV_DispatchThreadID) {
    const uint2 size = cells();
    if (any(t.xy >= size)) return;
    uint* disc = g.table + g.disc;
    const uint rows = 2u * g.reach.y + 1u;
    float* weights = (float*)(disc + DISC_ROW_WORDS * rows);
    const uint x = t.x + g.reach.x;
    float4 whole = float4(0.0f), edge = float4(0.0f);
    for (uint j = 0u; j < rows; ++j) {
        const int in = int(disc[DISC_ROW_WORDS * j]);
        const uint row = (t.y + j) * g.size.x, first = disc[DISC_ROW_WORDS * j + 1u], many = disc[DISC_ROW_WORDS * j + 2u];
        if (in >= 0) whole += rowSum(row, x - uint(in), x + uint(in));
        for (uint k = 0u; k < many; ++k) {
            const uint d = uint(in + 1) + k;
            float4 v = asfloat(g.light[row + x + d]);
            if (d != 0u) v += asfloat(g.light[row + x - d]);
            edge += weights[1u + first + k] * v;
        }
    }
    float4 v = max(weights[0] * whole + edge, float4(0.0f));
    v.w = v.w > 1.0f - 1.0f / 4096.0f ? 1.0f : v.w;  // the weights add up to one but for their rounding
    ((uint2*)(g.copy + firstCell()))[t.y * size.x + t.x] = uint2(packHalf2(v.x, v.y), packHalf2(v.z, v.w));
}

groupshared uint sLeast[4], sMost[4];
[shader("compute")]
[numthreads(64, 1, 1)]
void lensTiles(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint across = g.tiles & 0xFFFFu, down = g.tiles >> 16;
    if (group.x >= across || group.y >= down) return;
    if (lane < 4u) sLeast[lane] = 0xFFFFFFFFu, sMost[lane] = 0u;
    GroupMemoryBarrierWithGroupSync();
    static const uint side = COPY_TILE + 2;
    uint2* from = (uint2*)(g.copy + firstCell()) + (group.y * COPY_TILE) * cells().x + group.x * COPY_TILE;
    float4 least = float4(1e30f), most = float4(0.0f);
    for (uint i = lane; i < side * side; i += 64u) {
        const float4 v = halves4(from[i / side * cells().x + i % side]);
        least = min(least, v), most = max(most, v);
    }
    // Of numbers from 0 on, the order is their words'.
    [ForceUnroll] for (uint c = 0u; c < 4u; ++c) InterlockedMin(sLeast[c], asuint(least[c])), InterlockedMax(sMost[c], asuint(most[c]));
    GroupMemoryBarrierWithGroupSync();
    if (lane != 0u) return;
    const float4 low = float4(asfloat(sLeast[0]), asfloat(sLeast[1]), asfloat(sLeast[2]), asfloat(sLeast[3]));
    const float4 high = float4(asfloat(sMost[0]), asfloat(sMost[1]), asfloat(sMost[2]), asfloat(sMost[3]));
    const bool shows = any(high > 0.0f), fine = any(high - low > 0.02f * high);
    g.copy[group.y * across + group.x] = (shows ? SEEN_SHOWS : 0u) | (shows && fine ? SEEN_FINE : 0u) | (low.w == 1.0f ? SEEN_HIDES : 0u);
}
