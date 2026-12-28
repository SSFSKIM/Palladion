// engine.planes2d: all that lies in one plane, laid on one another as light on the frame's pixels, from the back
// (world_layout.h, PLANE_WORDS; docs/doperpowers/specs/2026-12-24-c4-leaning-layers-design.md, "In the engine"). Each layer comes from
// engine.cards2d, drawn through the plane's map with one cell for a pixel.
#include "../../cpp/render/world2d/include/palladion/render/world2d/world_layout.h"
#include "../coverage2d/coverage2d_arith.slang"
float inverse(float v) { return 1.0f / v; }
#define LAYER_READ_ALONE 1
#define LAYER_CELLS_PLAIN 1  // its sheets are pictures of engine.cards2d
#include "../coverage2d/coverage2d_layer.slang"
#include "../coverage2d/coverage2d_light.slang"
#include "../tier1/half16.slang"
#include "plane_levels.slang"
#ifdef WORLD_LIT
#include "light_read.slang"
#endif

struct Planes2d {
    uint* sheets;   // SHEET_WORDS each
    uint* cards;
    uint* plane;    // a word for each tile, then the cells
    uint count;     // sheets
    uint across;    // tiles
    uint down;
    uint coloured;  // PLANE_IS_COLOURED
    uint columns;   // groups in a row of the dispatch
    float farX;     // PLANE_FAR, from the plane's own first pixel
    float farY;
    float far0;
    uint levels;    // how often it is halved
#ifdef WORLD_LIT
    uint* light;    // engine.world_light's
#endif
};
[[vk::push_constant]] ConstantBuffer<Planes2d> g;

// What a sheet holds at a pixel of its tile, encoded and premultiplied.
float4 sheetCell(uint word, uint* w, uint2 in) {
    const uint kind = word & 7u;
    float4 v;
    if (kind == LAYER_ONE) v = layerWide(*(uint2*)w);
    else if (kind == LAYER_EIGHTH) {
        const float3 x = layerParabola(float(in.x) * 0.125f), y = layerParabola(float(in.y) * 0.125f);
        v = float4(0.0f);
        [ForceUnroll] for (uint b = 0u; b < 3u; ++b)
            [ForceUnroll] for (uint a = 0u; a < 3u; ++a) v += (x[a] * y[b]) * layerWide(((uint2*)w)[3u * b + a]);
    } else {
        const uint4 ends = ((uint4*)w)[0];
        const uint2 at = in + uint(LAYER_BORDER);
        v = layerWide(ends.xy) + layerBytes(layerCell(word, w + 4, at.x, at.y)) * layerWide(ends.zw) * (1.0f / 255.0f);
    }
    v = clamp(v * (1.0f / 65535.0f), float4(0.0f), float4(1.0f));
    if ((word & LAYER_OPAQUE) != 0u) v.w = 1.0f;
    return v;
}

groupshared uint4 sFirst;      // the first pixel's cell
groupshared uint sShows, sFine, sOpen;
groupshared float4 sHalf[256 + 64 + 16 + 4 + 1];

[shader("compute")]
[numthreads(256, 1, 1)]
void plane(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint tile = group.y * g.columns + group.x;
    if (tile >= g.across * g.down) return;
    const uint2 at = uint2(tile % g.across, tile / g.across), in = uint2(lane & 15u, lane >> 4), pixel = 16u * at + in;
    const float near = g.farX * float(pixel.x) + g.farY * float(pixel.y) + g.far0;  // 1 / z
    float3 light = float3(0.0f), through = float3(1.0f);
    for (uint k = 0u; k < g.count; ++k) {
        uint4* S = (uint4*)(g.sheets + SHEET_WORDS * k);
        const uint4 head = S[0], more = S[1], last = S[2];
        const int2 own = int2(at) - int2(head.yz);
        const uint2 size = uint2(head.w, more.x);
        if (any(own < 0) || any(uint2(own) >= size)) continue;
        uint* words = g.cards + head.x;
        const uint word = words[uint(own.y) * size.x + uint(own.x)];
        if ((word & 7u) == LAYER_EMPTY) continue;
        const float nearest = asfloat(more.w);
        // (z - nearest) / nearest, held between 0 and 1: 1 to the last digit from twice the nearest on.
        const float fades = near * nearest <= 0.5f ? 1.0f : saturate(1.0f / (near * nearest) - 1.0f);
        float4 v = lightOf(sheetCell(word, words + (word >> 4), in));
#ifdef WORLD_LIT
        if (last.y != 0u) v.xyz *= lightAt(g.light, (uint4*)(g.sheets + last.y), float2(pixel));
#endif
        const float a = v.w * (asfloat(more.y) * fades);
        const float3 c = v.xyz * (asfloat(more.z) * fades);
        if ((last.x & WORLD_IS_MULTIPLY) != 0u) light *= 1.0f - a + c, through *= 1.0f - a + c;
        else if ((last.x & WORLD_IS_PLUS) != 0u) light += c;
        else light = c + light * (1.0f - a), through *= 1.0f - a;
    }
    light = min(light, float3(65504.0f));
    const float3 covers = 1.0f - through;
    const uint sets = g.coloured != 0u ? 2u : 1u, total = levelFirst(uint2(g.across, g.down), g.levels + 1u);
    const float4 values[2] = {float4(light, (covers.x + covers.y + covers.z) * (1.0f / 3.0f)), float4(covers, 0.0f)};
    const uint4 cell = uint4(packHalf2(light.x, light.y), packHalf2(light.z, values[0].w), sets == 2u ? uint2(packHalf2(covers.x, covers.y), packHalf2(covers.z, 0.0f)) : uint2(0u));
    uint2* cells = planeCells(g.plane, uint2(g.across, g.down));
    const uint place = pixel.y * 16u * g.across + pixel.x;
    cells[place] = cell.xy;
    if (sets == 2u) cells[total + place] = cell.zw;

    if (lane == 0u) sFirst = cell, sShows = 0u, sFine = 0u, sOpen = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (any(light != 0.0f) || any(through != 1.0f)) InterlockedOr(sShows, 1u);
    if (any(cell != sFirst)) InterlockedOr(sFine, 1u);
    if (any(through != 0.0f)) InterlockedOr(sOpen, 1u);
    GroupMemoryBarrierWithGroupSync();
    [loop] for (uint set = 0u; set < (g.levels != 0u ? sets : 0u); ++set) {
        sHalf[lane] = values[set];
        GroupMemoryBarrierWithGroupSync();
        // Each level behind the one before it: 256 cells, 64, 16, 4.
        uint from = 0u, side = 16u;
        for (uint level = 1u; level <= min(g.levels, 4u); ++level) {
            const uint many = side * side, half_ = side / 2u, x = lane % half_, y = lane / half_;
            if (lane < many / 4u) {
                const uint c = from + 2u * (y * side + x);
                const float4 v = 0.25f * (sHalf[c] + sHalf[c + 1u] + sHalf[c + side] + sHalf[c + side + 1u]);
                sHalf[from + many + lane] = v;
                cells[set * total + levelFirst(uint2(g.across, g.down), level) + (at.y * half_ + y) * (g.across * half_) + at.x * half_ + x] =
                    uint2(packHalf2(v.x, v.y), packHalf2(v.z, v.w));
            }
            from += many, side = half_;
            GroupMemoryBarrierWithGroupSync();
        }
    }
    if (lane == 0u) g.plane[tile] = sShows == 0u ? 0u : SEEN_SHOWS | (sFine != 0u ? SEEN_FINE : 0u) | (sOpen == 0u ? SEEN_HIDES : 0u);
}

// The levels past the fourth, a cell of which is a tile: each from that one.
[shader("compute")]
[numthreads(64, 1, 1)]
void planeHalve(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint2 tiles = uint2(g.across, g.down);
    const uint total = levelFirst(tiles, g.levels + 1u), begin = levelFirst(tiles, 5u), at = begin + 64u * group.x + lane;
    if (at >= total) return;
    uint level = 5u, first = begin;
    for (; level < g.levels; ++level) {
        const uint2 size = levelSize(tiles, level);
        if (at < first + size.x * size.y) break;
        first += size.x * size.y;
    }
    const uint2 size = levelSize(tiles, level), cell = uint2((at - first) % size.x, (at - first) / size.x);
    const uint side = 1u << (level - 4u);
    [loop] for (uint set = 0u; set < (g.coloured != 0u ? 2u : 1u); ++set) {
        uint2* cells = planeCells(g.plane, tiles) + set * total;
        float4 v = float4(0.0f);
        for (uint y = 0u; y < side; ++y)
            for (uint x = 0u; x < side; ++x) {
                const uint2 c = cells[levelFirst(tiles, 4u) + (cell.y * side + y) * tiles.x + cell.x * side + x];
                v += float4(unpackHalf2(c.x), unpackHalf2(c.y));
            }
        v *= 1.0f / float(side * side);
        cells[at] = uint2(packHalf2(v.x, v.y), packHalf2(v.z, v.w));
    }
}
