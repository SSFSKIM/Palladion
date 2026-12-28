// engine.lens2d: a part of a kept picture as the lens blurs it, by a disc of one width (C4; world_layout.h says what it
// holds). Two passes and one that looks at the outcome:
//   lensLight   the picture as light, averaged over the copy's cells, as far around the part as the disc reaches;
//   lensGather  each cell's disc, row by row: as wide as the disc's share of that row, its ends within cells by their part.
//               A group of 16 x 16 cells loads what all of them reach once, and sums it along the rows;
//   lensTiles   what each tile of the copy is.
#include "world_read.slang"

struct Lens {
    uint* table;         // Copy::table: the picture's parts, then the disc
    uint64_t* products;  // the picture's parts
    uint2* light;        // halves
    uint* copy;
    float2 from;         // where `light` begins, in the picture's cells from the first part's corner
    float2 step;         // and a cell of it, in those
    uint2 parts;         // of the picture
    uint2 size;          // cells of `light`
    uint2 reach;
    uint adding;
    uint disc;           // the word of the table where the disc begins
    uint tiles;          // of the copy, across, and down in the high half
    float most;          // WORLD_MOST
    // Or the picture is one drawn for the frame, whose pixels and tiles are the two products: its first tile, and its size.
    uint tile;
    uint width;
    uint height;
    // What world_read.slang asks for, and nothing here uses.
    uint reads;
    uint copies;
    uint lit;  // of a picture that is lit: the word of the table where that is said, COPY_LIT_WORDS
};
[[vk::push_constant]] ConstantBuffer<Lens> g;

uint2 packed(float4 v) { return uint2(packHalf2(v.x, v.y), packHalf2(v.z, v.w)); }
// A tile of the picture, and a cell of it, encoded; of one that is smooth, any place in it.
struct Source {
    uint word;
    uint* at;
    uint2 first;  // cell of the picture, of one drawn for the frame
    __init(int2 tile) {
        first = 16u * uint2(tile);
        if (g.width != 0u) {
            word = LAYER_EMPTY, at = nullptr;
            if (any(tile < 0) || any(first >= uint2(g.width, g.height))) return;
            const uint4 same = ((uint4*)g.products[1])[g.tile + uint(tile.y) * ((g.width + 15u) / 16u) + uint(tile.x)];
            word = same.x >= OVERLAY_OPAQUE ? LAYER_FULL : all(same.xy == 0u) ? LAYER_EMPTY : LAYER_ONE;
            if (kind() == LAYER_ONE) first = same.xy;
            return;
        }
        uint* w = tileWord(0u, g.parts, 0u, tile, uint(LAYER_PART));
        word = w == nullptr ? LAYER_EMPTY : *w;
        at = nullptr;
        if (kind() == LAYER_EMPTY) return;
        const uint2 of = uint2(tile) / uint(LAYER_PART);
        uint4* part = (uint4*)g.table + LAYER_PART_WORDS / 4 * (of.y * g.parts.x + of.x);
        at = (uint*)g.products[part[1].x] + (word >> 4);
    }
    uint kind() { return word & 7u; }
    float4 finished(float4 v) {
        v = clamp(v * (1.0f / 65535.0f), float4(0.0f), float4(1.0f));
        if ((word & LAYER_OPAQUE) != 0u) v.w = 1.0f;
        return v;
    }
    float4 smooth(float2 in) {
        if (kind() == LAYER_EMPTY) return float4(0.0f);
        if (g.width != 0u) return halves4(first);
        if (kind() == LAYER_ONE) return finished(layerWide(*(uint2*)at));
        const float3 x = layerParabola((in.x - 0.5f) * 0.125f), y = layerParabola((in.y - 0.5f) * 0.125f);
        float4 v = float4(0.0f);
        [ForceUnroll] for (uint b = 0u; b < 3u; ++b)
            [ForceUnroll] for (uint a = 0u; a < 3u; ++a) v += (x[a] * y[b]) * layerWide(((uint2*)at)[3u * b + a]);
        return finished(v);
    }
    float4 cell(uint2 in) {
        if (g.width != 0u) {
            const uint2 xy = first + in;
            if (any(xy >= uint2(g.width, g.height))) return float4(0.0f);  // there is another's
            return halves4(overlayRecord((uint4*)g.products[0] + 256u * g.tile, (uint4*)g.products[1] + g.tile, xy, g.width).xy);
        }
        const uint4 ends = ((uint4*)at)[0];
        return finished(layerWide(ends.xy) + (layerBytes(layerCell(word, at + 4, in.x + LAYER_BORDER, in.y + LAYER_BORDER)) * layerWide(ends.zw)) * (1.0f / 255.0f));
    }
};

#ifndef LENS_COVER  // cover2d.slang takes how a picture is read, and nothing below
[shader("compute")]
[numthreads(8, 8, 1)]
void lensLight(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= g.size)) return;
    // The mean over the cell, whose edges lie anywhere in the picture's: a size of those goes in steps, and its own doesn't.
    // What is less than 1/256 of a cell is left out; but one cell counts, however narrow the copy's is.
    const float least = 1.0f / 512.0f;
    const float2 a = g.from + float2(t.xy) * g.step, b = a + g.step;
    const int2 low = int2(floor(a + 1.0f / 256.0f)), high = max(int2(ceil(b - 1.0f / 256.0f)), low + 1);
    const int2 tile = low >> 4, last = (high - 1) >> 4;
    float4 v = float4(0.0f);
    float whole = 0.0f;
    // By the tiles that it lies in, one or two each way: a smooth one is read once.
    for (int ty = tile.y; ty <= last.y; ++ty)
        for (int tx = tile.x; tx <= last.x; ++tx) {
            const int2 corner = 16 * int2(tx, ty);
            const float2 from = max(a, float2(corner)), to = min(b, float2(corner + 16));
            const float part = max(to.x - from.x, least) * max(to.y - from.y, least);
            const Source source = Source(int2(tx, ty));
            if (!layerFine(source.word)) {
                v += part * lightOf(source.smooth(0.5f * (from + to) - float2(corner)), g.adding != 0u, g.most), whole += part;
                continue;
            }
            const int2 first = max(low, corner), end = min(high, corner + 16);
            for (int y = first.y; y < end.y; ++y)
                for (int x = first.x; x < end.x; ++x) {
                    const float2 in = max(min(b, float2(x, y) + 1.0f) - max(a, float2(x, y)), float2(least));
                    v += in.x * in.y * lightOf(source.cell(uint2(x, y) & 15u), g.adding != 0u, g.most), whole += in.x * in.y;
                }
        }
    v *= 1.0f / whole;
#ifdef WORLD_LIT  // before the lens: the mean over its disc is of what is lit
    uint4* lit = (uint4*)(g.table + g.lit);
    const float4 turn = asfloat(lit[COPY_LIT_TURN / 4]);
    v.xyz *= lightAt((uint*)g.products[lit[1].z], lit, asfloat(lit[COPY_LIT_FROM / 4]).xy + turn.xy * float(t.x) + turn.zw * float(t.y));
#endif
    g.light[t.y * g.size.x + t.x] = packed(v);
}

uint2 cells() { return uint2(g.tiles & 0xFFFFu, g.tiles >> 16) * uint(COPY_TILE) + 2u; }
uint firstCell() { return ((g.tiles & 0xFFFFu) * (g.tiles >> 16) + 3u) & ~3u; }

static const uint kSide = 16u, kMost = kSide + 2u * COPY_REACH, kBlock = 8u, kPitch = kMost + 1u;
groupshared float4 sBefore[kMost * kPitch];  // by row: of all cells before each
groupshared float4 sBlock[kMost * ((kMost + kBlock - 1u) / kBlock)];
groupshared uint sDiffers;

[shader("compute")]
[numthreads(256, 1, 1)]
void lensGather(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint2 size = cells(), corner = kSide * group.xy;
    if (any(corner >= size)) return;
    if (lane == 0u) sDiffers = 0u;
    GroupMemoryBarrierWithGroupSync();
    const uint2 reach = g.reach, region = min(corner + kSide + 2u * reach, g.size) - corner;
    const uint blocks = (region.x + kBlock - 1u) / kBlock, row = lane / blocks, block = lane % blocks;
    const uint2 first = g.light[corner.y * g.size.x + corner.x];
    float4 upTo[kBlock];
    float4 sum = float4(0.0f);
    const uint many = row < region.y ? min(kBlock, region.x - block * kBlock) : 0u;
    if (row < region.y) {
        bool differs = false;
        const uint at = (corner.y + row) * g.size.x + corner.x + block * kBlock;
        for (uint i = 0u; i < many; ++i) {
            const uint2 v = g.light[at + i];
            differs = differs || any(v != first);
            sum += halves4(v);
            upTo[i] = sum;
        }
        sBlock[row * blocks + block] = sum;
        if (differs) InterlockedOr(sDiffers, 1u);
    }
    GroupMemoryBarrierWithGroupSync();
    const uint2 own = uint2(lane & 15u, lane >> 4), cell = corner + own;
    const bool inside = all(cell < size);
    uint2* to = (uint2*)(g.copy + firstCell()) + (cell.y * size.x + cell.x);
    if (sDiffers == 0u) {  // nothing there, or one colour
        if (inside) *to = first;
        return;
    }
    if (row < region.y) {
        float4 before = float4(0.0f);
        for (uint b = 0u; b < block; ++b) before += sBlock[row * blocks + b];
        const uint at = row * kPitch + block * kBlock;
        if (block == 0u) sBefore[at] = before;
        for (uint i = 0u; i < many; ++i) sBefore[at + i + 1u] = before + upTo[i];
    }
    GroupMemoryBarrierWithGroupSync();
    if (!inside) return;
    uint* disc = g.table + g.disc;
    float4 v = float4(0.0f);
    for (uint j = 0u; j <= 2u * reach.y; ++j) {
        const int in = int(disc[DISC_FIRST + DISC_ROW_WORDS * j]);
        const float part = asfloat(disc[DISC_FIRST + DISC_ROW_WORDS * j + 1u]), high = asfloat(disc[DISC_FIRST + DISC_ROW_WORDS * j + 2u]);
        const uint x = (own.y + j) * kPitch + own.x + reach.x, right = uint(int(x) + in), left = uint(int(x) - in);
        v += high * ((1.0f - part) * (sBefore[right + 1u] - sBefore[left]) + part * (sBefore[right + 2u] - sBefore[left - 1u]));
    }
    v = max(asfloat(disc[0]) * v, float4(0.0f));
    v.w = v.w > 1.0f - 1.0f / 4096.0f ? 1.0f : v.w;  // the weights add up to one but for their rounding
    *to = packed(v);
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
#endif
