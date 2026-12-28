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

struct Planes2d {
    uint* sheets;   // SHEET_WORDS each
    uint* cards;
    uint* plane;    // a word for each tile, then the cells
    uint64_t* kept;  // the parts of kept pictures that the keys name
    uint count;     // sheets
    uint across;    // tiles
    uint down;
    uint coloured;  // PLANE_IS_COLOURED
    uint columns;   // groups in a row of the dispatch
    float farX;     // PLANE_FAR, from the plane's own first pixel
    float farY;
    float far0;
    uint levels;    // how often it is halved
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

// ---- What stands still, from the picture that a place near the eye's has of it (SHEET_IS_KEPT, KEY_WORDS)

struct KeyPart {
    uint* product;
    int2 first;   // its first cell, from the first square's
    uint2 tiles;
};
bool keyPart(uint* key, int2 at, out KeyPart p) {
    const int2 size = int2(int(key[KEY_ACROSS]), int(key[KEY_DOWN])), square = clamp(int2(floor(float2(at) * (1.0f / float(KEY_PART_CELLS)))), int2(0), size - 1);
    const uint4 w = ((uint4*)(key + KEY_WORDS))[square.y * size.x + square.x];
    p.product = (uint*)g.kept[w.x == KEY_NONE ? 0u : w.x];
    p.first = 16 * int2(w.yz), p.tiles = uint2(w.w & 0xffffu, w.w >> 16);
    return w.x != KEY_NONE;
}
// The cells about a pixel. `set`: 0, light and cover; 1, what it lessens of each colour.
struct KeyCells {
    uint2* cells;
    int2 first, size;
    float4 at(int x, int y) {
        const int2 c = int2(x, y) - first;
        if (any(c < 0) || any(c >= size)) return float4(0.0f);
        const uint2 v = cells[uint(c.y) * uint(size.x) + uint(c.x)];
        return float4(unpackHalf2(v.x), unpackHalf2(v.y));
    }
};
// What of cell v lies before f of it, less f times all of it: its neighbours a and b say whether an edge between their two colours
// goes through it, or it lies on a slope, and those beyond them how sure that is. No slope leaves what a cell can hold: beside
// an edge a cell of nothing would else give the pixel something, and what lays the planes asks whether they cover anything.
float4 keyBefore(float4 a2, float4 a, float4 v, float4 b, float4 b2, float f) {
    const float4 d = a - b, far = abs(a2 - a) + abs(b2 - b);
    const float ab = dot(d, d), edge = ab > 1e-12f ? saturate(1.0f - (far.x + far.y + far.z + far.w) * rsqrt(4.0f * ab)) : 0.0f;
    const float e = ab > 1e-12f ? saturate(dot(v - b, d) * inverse(ab)) : 0.0f;
    const float4 off = v - (e * a + (1.0f - e) * b), room = float4(v.xyz, min(v.w, max(1.0f - v.w, 0.0f)));
    const float4 sharp = (f < e ? a * f : a * e + b * (f - e)) + off * f, slope = v * f + clamp(0.25f * (b - a), -room, room) * (f * f - f);
    return lerp(slope, sharp, edge) - v * f;
}
// The mean of the cells under a pixel, whose middle is `at` and whose sides are `x` and `y` long, about along the cells' own:
// each row of cells between its own two ends, and at a pixel's end above and below what of each column's cell is within.
float4 keyMean(KeyCells c, float2 at, float2 x, float2 y) {
    const float2 size = float2(x.x, y.y), half_ = 0.5f * size, slant = float2(y.x * inverse(y.y), x.y * inverse(x.x));
    const float2 low = at - half_, high = at + half_;
    float4 sum = float4(0.0f);
    const int j1 = int(ceil(high.y)), i1 = int(ceil(high.x));
    [loop] for (int j = int(floor(low.y)); j < j1; ++j) {
        const float p = max(low.y, float(j)), q = min(high.y, float(j) + 1.0f), share = q - p, by = slant.x * (0.5f * (p + q) - at.y);
        const float l = low.x + by, r = high.x + by;
        const int from = int(floor(l)), to = int(floor(r));
        // Both ends' neighbours lie in from - 2 to to + 2.
        float4 a2 = c.at(from - 2, j), a = c.at(from - 1, j), v = c.at(from, j), b = c.at(from + 1, j);
        float4 row = float4(0.0f);
        [loop] for (int i = from;; ++i) {
            const float4 b2 = c.at(i + 2, j);
            row += max(min(r, float(i) + 1.0f) - max(l, float(i)), 0.0f) * v;
            if (i == from) row -= keyBefore(a2, a, v, b, b2, l - float(i));
            if (i >= to) {
                row += keyBefore(a2, a, v, b, b2, r - float(i));
                break;
            }
            a2 = a, a = v, v = b, b = b2;
        }
        sum += share * row;
    }
    [loop] for (int i = int(floor(low.x)); i < i1; ++i) {
        const float p = max(low.x, float(i)), q = min(high.x, float(i) + 1.0f), by = slant.y * (0.5f * (p + q) - at.x);
        float4 column = float4(0.0f);
        [ForceUnroll] for (uint side = 0u; side < 2u; ++side) {
            const float end = side != 0u ? high.y : low.y, own = end + by, sign = side != 0u ? 1.0f : -1.0f;
            const int j = int(floor(own));
            column += sign * keyBefore(c.at(i, j - 2), c.at(i, j - 1), c.at(i, j), c.at(i, j + 1), c.at(i, j + 2), own - float(j));
            // And the plain share that this end gains by lying aslant.
            const float a = min(end, own), z = max(end, own), way = (own > end ? 1.0f : -1.0f) * sign;
            [loop] for (int k = int(floor(a)); float(k) < z; ++k) column += (way * (min(z, float(k) + 1.0f) - max(a, float(k)))) * c.at(i, k);
        }
        sum += (q - p) * column;
    }
    return max(sum * (inverse(size.x) * inverse(size.y)), float4(0.0f));
}
// The light and the cover of a kept picture at a pixel, and of one that is coloured what it lessens of each colour.
bool keyAt(uint* key, bool coloured, uint2 pixel, out float4 light, out float3 covers) {
    light = float4(0.0f), covers = float3(0.0f);
    float* m = (float*)key;
    const float2 p = float2(pixel);
    const float w = inverse(m[6] * p.x + m[7] * p.y + m[8]);
    const float2 at = float2(m[0] * p.x + m[1] * p.y + m[2], m[3] * p.x + m[4] * p.y + m[5]) * w;
    // What a step of a pixel to the right gives, and one down.
    const float2 x = (float2(m[0], m[3]) - at * m[6]) * w, y = (float2(m[1], m[4]) - at * m[7]) * w;
    KeyPart part;
    if (!(w > 0.0f) || !(x.x > 0.0f) || !(y.y > 0.0f) || !keyPart(key, int2(floor(at)), part)) return false;
    // The tiles that it may read: of nothing, or of one value, no cell needs to be.
    const float2 reach = 0.5f * float2(x.x + abs(y.x), y.y + abs(x.y)) + 3.0f;
    const int2 low = clamp(int2(floor(at - reach)) - part.first, int2(0), 16 * int2(part.tiles) - 1) / 16, high = clamp(int2(floor(at + reach)) - part.first, int2(0), 16 * int2(part.tiles) - 1) / 16;
    uint any_ = 0u;
    for (int j = low.y; j <= high.y; ++j)
        for (int i = low.x; i <= high.x; ++i) any_ |= part.product[uint(j) * part.tiles.x + uint(i)];
    if (any_ == 0u) return false;
    KeyCells c;
    c.cells = planeCells(part.product, part.tiles), c.first = part.first, c.size = 16 * int2(part.tiles);
    const bool one = all(low == high) && (any_ & SEEN_FINE) == 0u;
    light = one ? c.at(int(floor(at.x)), int(floor(at.y))) : keyMean(c, at, x, y);
    if (coloured) {
        c.cells = c.cells + levelFirst(part.tiles, 1u);
        covers = (one ? c.at(int(floor(at.x)), int(floor(at.y))) : keyMean(c, at, x, y)).xyz;
    }
    return true;
}

groupshared uint4 sFirst;      // the first pixel's cell
groupshared uint sShows, sFine, sOpen;
groupshared float4 sHalf[256 + 64 + 16 + 4 + 1];

// `Kept`: some of its sheets are.
void lay<let Kept : bool>(uint3 group, uint lane) {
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
        float4 v;
        if (Kept && (last.x & SHEET_IS_KEPT) != 0u) {
            float3 covers;
            const bool coloured = (last.x & SHEET_IS_COLOURED) != 0u;
            if (!keyAt(g.sheets + head.x, coloured, pixel, v, covers)) continue;
            if (coloured) {  // of several layers, wholly shown
                light = v.xyz + light * (1.0f - covers), through *= 1.0f - covers;
                continue;
            }
        } else {
            uint* words = g.cards + head.x;
            const uint word = words[uint(own.y) * size.x + uint(own.x)];
            if ((word & 7u) == LAYER_EMPTY) continue;
            v = lightOf(sheetCell(word, words + (word >> 4), in));
        }
        const float nearest = asfloat(more.w);
        // (z - nearest) / nearest, held between 0 and 1: 1 to the last digit from twice the nearest on.
        const float fades = near * nearest <= 0.5f ? 1.0f : saturate(1.0f / (near * nearest) - 1.0f);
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

[shader("compute")]
[numthreads(256, 1, 1)]
void plane(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { lay<false>(group, lane); }
[shader("compute")]
[numthreads(256, 1, 1)]
void planeKept(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { lay<true>(group, lane); }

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
