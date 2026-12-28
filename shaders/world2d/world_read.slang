// How the kernels read a layer in the world (world_layout.h): where the frame's pixels lie in its pictures, what those hold
// there as light, and which of their tiles say so beforehand. `L` is the layer's record, in the frame's table.
//
// The including kernel declares its push block `g` with `uint64_t cells`, where the handles of the copies' textures lie,
// `smooth`, which reads between their cells, and `uint* table`, `uint64_t* products` (where the pictures are: the
// kept parts, the copies, then the pixels and the tiles of those drawn for the frame), and `reads` and
// `copies`, how many there are of the first two.
#pragma once
#define LAYER_READ_ALONE 1
#include "../../cpp/render/world2d/include/palladion/render/world2d/world_layout.h"
#include "../coverage2d/coverage2d_arith.slang"
float inverse(float v) {  // 1 / v, as coverage2d_paint.slang's: a kept layer reads the same here and there
    float y = asfloat(0x7EF311C7u - asuint(v));
    [ForceUnroll] for (uint i = 0u; i < 3u; ++i) y = y * (2.0f - v * y);
    return y;
}
#include "../coverage2d/coverage2d_layer.slang"
#include "../regions/overlay_record.slang"
#include "../tier1/half16.slang"

float decode1(float x) { return x <= 0.04045f ? x * (1.0f / 12.92f) : pow((x + 0.055f) * (1.0f / 1.055f), 2.4f); }
float3 decode3(float3 v) { return float3(decode1(v.x), decode1(v.y), decode1(v.z)); }
// Premultiplied colour as light, still premultiplied. What a colour has beyond its alpha is a colour above white, up to
// `most`; or, where the picture holds draws that add light, that light.
float4 lightOf(float4 v, bool adding, float most) {
    const float a = v.w;
    float3 c = v.xyz;
    if (adding) {
        const float3 in = min(c, float3(a));
        return float4((a > 0.0f ? a * decode3(in * (1.0f / a)) : float3(0.0f)) + (decode3(c) - decode3(in)), a);
    }
    if (!(a > 0.0f)) return float4(0.0f);
    if (a < 1.0f) c *= 1.0f / a;
    return float4(a * decode3(min(c, float3(most))), a);  // the filters go a little past what is there
}
float4 halves4(uint2 v) { return float4(unpackHalf2(v.x), unpackHalf2(v.y)); }

// What a tile of a lens's copy is (SEEN_SHOWS, SEEN_FINE, SEEN_HIDES) lies in one of its cells, in the lowest bits of the
// halves of the three colours: a thousandth of that light at most. No other tile's group looks at that cell.
static const uint kCopyWordAt = 8u;
float4 withCopyWord(float4 v, uint word) {
    const uint2 h = uint2(packHalf2(v.x, v.y), packHalf2(v.z, v.w));
    return halves4(uint2((h.x & ~0x10001u) | ((word & SEEN_SHOWS) != 0u ? 1u : 0u) | ((word & SEEN_FINE) != 0u ? 0x10000u : 0u),
                         (h.y & ~1u) | ((word & SEEN_HIDES) != 0u ? 1u : 0u)));
}
uint copyWord(float4 v) {
    const uint2 h = uint2(packHalf2(v.x, v.y), packHalf2(v.z, v.w));
    return ((h.x & 1u) != 0u ? SEEN_SHOWS : 0u) | ((h.x & 0x10000u) != 0u ? SEEN_FINE : 0u) | ((h.y & 1u) != 0u ? SEEN_HIDES : 0u);
}

// Where a tile of a picture's parts lies: in which product, and there; or nowhere.
struct PartTile {
    bool there;
    uint product, wide;
    uint2 own;
    __init(uint partsAt, uint2 parts, int2 tile, uint side) {
        there = false, product = wide = 0u, own = uint2(0u);
        if (any(tile < 0)) return;
        const uint2 of = uint2(tile) / side;
        if (any(of >= parts)) return;
        uint4* part = (uint4*)(g.table + partsAt) + LAYER_PART_WORDS / 4 * (of.y * parts.x + of.x);
        const uint4 where = part[0];
        own = uint2(tile) - where.xy, wide = where.z, product = part[1].x;
        there = all(own < where.zw);
    }
};
// A kept picture's tile's word: null where it has none.
uint* tileWord(uint partsAt, uint2 parts, int2 tile) {
    const PartTile at = PartTile(partsAt, parts, tile, uint(LAYER_PART));
    if (!at.there) return nullptr;
    return (uint*)g.products[at.product] + at.own.y * at.wide + at.own.x;
}

// A tile's cells around p, for one of many reads of a layer that moves: the plain mean over a square along the cells' axes,
// a cell counted by how much of it lies there. What that spreads more than layerIn's better sums, a cell's own square and
// a little for its shape, the square is smaller by. A quarter of the cells.
float4 roughIn(uint4* L, uint word, uint* w, float2 p) {
    const float wide = asfloat(L[(WORLD_PLACE + LAYER_FROM) / 4]).z, side = min(sqrt(wide * wide - 1.5f), 3.0f);
    const uint4 ends = ((uint4*)w)[0];
    uint* cells = w + 4;
    const float2 a = p - 0.5f * side, b = a + side, first = floor(a);
    // Of the four cells from the first one on; the last may be out of it.
    const float4 at = float4(0.0f, 1.0f, 2.0f, 3.0f);
    const float4 x = clamp(min(b.x - first.x - at, 1.0f) - max(a.x - first.x - at, 0.0f), 0.0f, 1.0f);
    const float4 y = clamp(min(b.y - first.y - at, 1.0f) - max(a.y - first.y - at, 0.0f), 0.0f, 1.0f);
    uint row = uint(int(first.y) + LAYER_BORDER) * uint(LAYER_PITCH) + uint(int(first.x) + LAYER_BORDER);
    float4 v = float4(0.0f);
    [ForceUnroll] for (uint j = 0u; j < 4u; ++j, row += uint(LAYER_PITCH)) {
        if (y[j] <= 0.0f) break;
        float4 line = x[0] * layerBytes(cells[row]) + x[1] * layerBytes(cells[row + 1u]) + x[2] * layerBytes(cells[row + 2u]);
        if (x[3] > 0.0f) line += x[3] * layerBytes(cells[row + 3u]);
        v += y[j] * line;
    }
    v = layerWide(ends.xy) + (v * (1.0f / (side * side)) * layerWide(ends.zw)) * (1.0f / 255.0f);
    v = clamp(v * (1.0f / 65535.0f), float4(0.0f), float4(1.0f));
    if ((word & LAYER_OPAQUE) != 0u) v.w = 1.0f;
    return v;
}
#ifndef WORLD_READ_PICTURES_ALONE
// The kept picture at q, a place among the frame's pixels: its mean over a pixel there. ROUGH: one of many reads.
float4 keptAt<let TURNS : bool, let ROUGH : bool>(uint4* L, float2 q) {
    const float4 turn = asfloat(L[(WORLD_PLACE + LAYER_TURN) / 4]);
    const float2 p = (turn.xy * q.x + turn.zw * q.y) + asfloat(L[(WORLD_PLACE + LAYER_FROM) / 4]).xy;
    const int2 tile = int2(floor(p * (1.0f / float(LAYER_TILE))));
    if (any(tile < 0)) return float4(0.0f);
    const uint2 parts = L[(WORLD_PLACE + LAYER_ACROSS) / 4].xy, of = uint2(tile) / uint(LAYER_PART);
    if (any(of >= parts)) return float4(0.0f);
    uint4* part = (uint4*)(g.table + L[WORLD_FLAGS / 4].y) + LAYER_PART_WORDS / 4 * (of.y * parts.x + of.x);
    const uint4 where = part[0];
    const uint2 own = uint2(tile) - where.xy;
    if (any(own >= where.zw)) return float4(0.0f);
    uint* words = (uint*)g.products[part[1].x];
    const uint word = words[own.y * where.z + own.x];
    if ((word & 7u) == LAYER_EMPTY) return float4(0.0f);
    if (ROUGH && (word & 7u) == LAYER_FULL) return roughIn(L, word, words + (word >> 4), p - float2(tile * LAYER_TILE));
    return layerIn<TURNS>(L, word, words + (word >> 4), p - float2(tile * LAYER_TILE));
}

// A picture drawn for the frame, whose cells are its pixels: at one of them, or between four. Past its own there is nothing,
// and the next picture's.
float4 ownCell(uint4* L, int2 at, bool adding) {
    const uint4 own = L[WORLD_OWN / 4];  // its first tile, its first pixel, its width
    const int2 in = at - int2(own.yz);
    if (any(in < 0) || any(in >= int2(int(own.w), int(L[WORLD_OWN / 4 + 1].x)))) return float4(0.0f);
    uint64_t* made = g.products + g.reads + g.copies;
    return lightOf(halves4(overlayRecord((uint4*)made[0] + 256u * own.x, (uint4*)made[1] + own.x, uint2(in), own.w).xy), adding, asfloat(L[WORLD_MOST / 4].w));
}
float4 ownAt(uint4* L, float2 q, bool adding) {
    const float2 low = floor(q), part = q - low;
    const int2 at = int2(low);
    float4 v = (1.0f - part.x) * (1.0f - part.y) * ownCell(L, at, adding);
    if (part.x > 0.0f) v += part.x * (1.0f - part.y) * ownCell(L, at + int2(1, 0), adding);
    if (part.y > 0.0f) v += (1.0f - part.x) * part.y * ownCell(L, at + int2(0, 1), adding);
    if (part.x > 0.0f && part.y > 0.0f) v += part.x * part.y * ownCell(L, at + int2(1, 1), adding);
    return v;
}

// A copy's cells about one place of it.
struct CopyPart {
    uint copy;        // which of the frame's
    float2 size;      // of the part, cells, without those beside it
    float2 in;        // the place in it
    bool there;
    // `p`: a place in the copy's cells, from its first part's corner.
    __init(uint4* C, float2 p) {
        there = false, in = float2(0.0f), size = float2(0.0f), copy = 0u;
        const int2 tile = int2(floor(p * (1.0f / float(COPY_TILE))));
        const uint2 of = uint2(tile) / uint(COPY_PART), parts = C[COPY_FROM / 4].zw;
        if (any(tile < 0) || any(of >= parts)) return;
        uint4* part = (uint4*)(g.table + C[COPY_PARTS / 4].x) + LAYER_PART_WORDS / 4 * (of.y * parts.x + of.x);
        const uint4 place = part[0];
        if (any(uint2(tile) - place.xy >= place.zw)) return;
        there = true;
        copy = part[1].x;
        size = float2(place.zw * uint(COPY_TILE)), in = p - float2(int2(place.xy) * COPY_TILE);
    }
};
DescriptorHandle<Texture2D<float4>> cellsOf(CopyPart part) { return nonuniform(((DescriptorHandle<Texture2D<float4>>*)g.cells)[part.copy]); }
float2 inCopy(uint4* C, float2 q) {
    const float4 turn = asfloat(C[COPY_TURN / 4]);
    return (turn.xy * q.x + turn.zw * q.y) + asfloat(C[COPY_FROM / 4].xy);
}
// A copy at q: the quadratic spline through its cells.
float4 copyAt(uint4* C, float2 q) {
    const CopyPart part = CopyPart(C, inCopy(C, q));
    if (!part.there) return float4(0.0f);
    const float2 low = floor(part.in), f = part.in - low - 0.5f;
    const float3 x = float3(0.5f * (0.5f - f.x) * (0.5f - f.x), 0.75f - f.x * f.x, 0.5f * (0.5f + f.x) * (0.5f + f.x));
    const float3 y = float3(0.5f * (0.5f - f.y) * (0.5f - f.y), 0.75f - f.y * f.y, 0.5f * (0.5f + f.y) * (0.5f + f.y));
    float4 v = float4(0.0f);
    [ForceUnroll] for (uint b = 0u; b < 3u; ++b)
        [ForceUnroll] for (uint a = 0u; a < 3u; ++a)  // from the cell before, both ways, as the first is one beside
            v += (x[a] * y[b]) * cellsOf(part).Load(int3(int2(low) + int2(int(a), int(b)), 0));
    return asfloat(C[COPY_PARTS / 4].y) * v;
}
// Its mean over a piece of a pixel's way through it, `way` about q, both in the frame's pixels. The card's filter takes it
// in one read, along a line up to sixteen cells long.
float4 copyAlong(uint4* C, float2 q, float2 way) {
    const float4 turn = asfloat(C[COPY_TURN / 4]);
    const float2 p = inCopy(C, q), go = turn.xy * way.x + turn.zw * way.y;
    const float len = length(go), whole = max(len, 1.0f), share = asfloat(C[COPY_PARTS / 4].y);
    const float2 ahead = len > 1e-4f ? go * (1.0f / len) : float2(1.0f, 0.0f), reach = 0.5f * whole * abs(ahead);
    const CopyPart part = CopyPart(C, p);
    if (part.there && all(part.in >= reach) && all(part.in + reach <= part.size)) {
        const float2 per = 1.0f / (part.size + 2.0f);
        return share * cellsOf(part).SampleGrad(g.smooth, (part.in + 1.0f) * per, (whole * ahead) * per, float2(-ahead.y, ahead.x) * per);
    }
    // It goes past the part: by cells.
    const uint many = min(uint(ceil(whole)), 16u);
    float4 sum = float4(0.0f);
    for (uint k = 0u; k < many; ++k) {
        const CopyPart one = CopyPart(C, p + (((float(k) + 0.5f) / float(many) - 0.5f) * whole) * ahead);
        if (one.there) sum += cellsOf(one).SampleLevel(g.smooth, (one.in + 1.0f) * (1.0f / (one.size + 2.0f)), 0.0f);
    }
    return (share / float(many)) * sum;
}

// The layer's light through the lens, at q, before its opacity and brightness.
float4 throughLens<let TURNS : bool, let BLURS : bool, let ROUGH : bool>(uint4* L, uint flags, float2 q) {
    float4 v = float4(0.0f);
    if ((flags & WORLD_IS_SHARP) != 0u) {
        const bool adding = (flags & WORLD_IS_ADDING) != 0u;
        if ((flags & WORLD_IS_OWN) != 0u) v = ownAt(L, q, adding);
        else v = lightOf(keptAt<TURNS, ROUGH>(L, q), adding, asfloat(L[WORLD_MOST / 4].w));
        if (BLURS) v *= asfloat(L[WORLD_SHARE / 4].x);
    }
    if (BLURS && (flags & WORLD_IS_COPY) != 0u) v += ROUGH ? copyAlong(L + WORLD_COPY / 4, q, float2(0.0f)) : copyAt(L + WORLD_COPY / 4, q);
    if (BLURS && (flags & (2u * WORLD_IS_COPY)) != 0u) v += ROUGH ? copyAlong(L + (WORLD_COPY + COPY_WORDS) / 4, q, float2(0.0f)) : copyAt(L + (WORLD_COPY + COPY_WORDS) / 4, q);
    return v;
}
// What a pixel gains to where the middle of the shutter shows what it sees at its opening (0) and its closing (1).
float2 gain(uint4* L, uint end, float2 q) {
    const uint at = end == 0u ? WORLD_BACK : WORLD_ON;  // 16 and 22
    const float4 a = asfloat(L[at / 4]), b = asfloat(L[at / 4 + 1]);
    return end == 0u ? a.xy * q.x + a.zw * q.y + b.xy : a.zw * q.x + b.xy * q.y + b.zw;
}

uint4* layerOf(uint k) { return (uint4*)g.table + WORLD_LAYER_WORDS / 4 * k; }
uint flagsOf(uint k) { return layerOf(k)[WORLD_FLAGS / 4].x; }
// Of the layers from `top` down, those of the mask's bits: their light, and how much they cover together.
float4 together<let TURNS : bool, let BLURS : bool, let ROUGH : bool>(uint top, uint mask, float2 q) {
    float3 light = float3(0.0f);
    float left = 1.0f;
    while (mask != 0u) {
        uint4* L = layerOf(top - firstbitlow(mask));
        mask &= mask - 1u;
        const uint4 head = L[WORLD_FLAGS / 4];
        const float4 v = throughLens<TURNS, BLURS, ROUGH>(L, head.x, q);
        light += (left * asfloat(head.w)) * v.xyz;
        if ((head.x & WORLD_IS_PLUS) == 0u) left *= 1.0f - asfloat(head.z) * v.w;
        if (left <= 0.0f) break;
    }
    return float4(light, 1.0f - left);
}
// The same over a piece of its way while the shutter is open, about q: what moves is read from copies alone.
float4 throughLensAlong(uint4* L, uint flags, float2 q, float2 way) {
    float4 v = float4(0.0f);
    if ((flags & WORLD_IS_COPY) != 0u) v += copyAlong(L + WORLD_COPY / 4, q, way);
    if ((flags & (2u * WORLD_IS_COPY)) != 0u) v += copyAlong(L + (WORLD_COPY + COPY_WORDS) / 4, q, way);
    return v;
}
float4 togetherAlong(uint top, uint mask, float2 q, float2 way) {
    float3 light = float3(0.0f);
    float left = 1.0f;
    while (mask != 0u) {
        uint4* L = layerOf(top - firstbitlow(mask));
        mask &= mask - 1u;
        const uint4 head = L[WORLD_FLAGS / 4];
        const float4 v = throughLensAlong(L, head.x, q, way);
        light += (left * asfloat(head.w)) * v.xyz;
        if ((head.x & WORLD_IS_PLUS) == 0u) left *= 1.0f - asfloat(head.z) * v.w;
        if (left <= 0.0f) break;
    }
    return float4(light, 1.0f - left);
}
#endif
