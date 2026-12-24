// A kept layer as a draw's paint: the mean of its cells over a pixel, as layer_read.cpp's LayerView::at, in its operations
// and their order. The words are layer_layout.h's; `products` holds where each of the step's layers is.
#pragma once
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/layer_layout.h"

float4 layerWide(uint2 c) { return float4(float(c.x & 0xFFFFu), float(c.x >> 16), float(c.y & 0xFFFFu), float(c.y >> 16)); }
float4 layerBytes(uint c) { return float4(float(c & 255u), float((c >> 8) & 255u), float((c >> 16) & 255u), float(c >> 24)); }
float3 layerParabola(float x) { return float3((0.5f * (x - 1.0f)) * (x - 2.0f), x * (2.0f - x), (0.5f * x) * (x - 1.0f)); }

// The cells' weights from cell `first` on, for the mean over [a, a + r), 2 <= r < 3: 5 or 6 of them.
struct LayerTaps {
    float w[6];
    int first;
    uint count;
    __init(float a, float r, float per) {
        const float b = a + r, c0 = floor(a), c1 = floor(b), s = a - c0, e = b - c1;
        const float ja = (0.25f * s) * (1.0f - s), jb = (0.25f * e) * (1.0f - e);  // what a slope adds to a cell that is covered in part
        const bool wide = c1 - c0 > 2.5f;
        first = int(c0) - 1;
        w[0] = -ja * per;
        w[1] = (1.0f - s) * per;
        w[2] = wide ? (1.0f + ja) * per : ((1.0f + ja) + jb) * per;
        w[3] = wide ? (1.0f + jb) * per : e * per;
        w[4] = wide ? e * per : -jb * per;
        w[5] = wide ? -jb * per : 0.0f;
        count = wide ? 6u : 5u;
    }
};
float2 layerIn(float2 v) { return clamp(v, float2(0.0f), float2(1.0f)); }
float2 layerLine(float2 t) { return 0.25f * (t * t - t); }
float2 layerUnder(float2 x) { return (layerIn(x + 0.5f) + layerLine(layerIn(x + 1.5f))) - layerLine(layerIn(x - 0.5f)); }
// The weights of a cell whose middle lies d from a turned pixel's, along both of its axes, by half of its side.
float2 layerWeight(float2 d, float half_) { return layerUnder(half_ - d) - layerUnder(-half_ - d); }

// Where a pixel's middle lies, in cells.
float2 layerPoint(uint4* place, uint2 pixel) {
    const float4 turn = asfloat(place[LAYER_TURN / 4]);
    return (turn.xy * float(pixel.x) + turn.zw * float(pixel.y)) + asfloat(place[LAYER_FROM / 4]).xy;
}
// What a tile holds at q, counted in its cells from its corner; not of an empty one. `place`: the layer's; `word`: the
// tile's, `w`: what it names. Premultiplied, 0 to 1; its alpha is one exactly where the tile says that it is opaque, or all
// of the pixel is. Without TURNS of a layer that isn't turned.
float4 layerIn<let TURNS : bool>(uint4* place, uint word, uint* w, float2 q) {
    const uint kind = word & 7u;
    float4 v = float4(0.0f);
    if (kind == LAYER_ONE) v = layerWide(*(uint2*)w);
    else if (kind == LAYER_EIGHTH) {
        const float3 x = layerParabola((q.x - 0.5f) * 0.125f), y = layerParabola((q.y - 0.5f) * 0.125f);
        [ForceUnroll] for (uint b = 0u; b < 3u; ++b)
            [ForceUnroll] for (uint a = 0u; a < 3u; ++a) v += (x[a] * y[b]) * layerWide(((uint2*)w)[3u * b + a]);
    } else {
        const float4 head = asfloat(place[LAYER_FROM / 4]);
        const uint4 grid = place[LAYER_ACROSS / 4];
        const float r = head.z;
        const uint4 ends = ((uint4*)w)[0];
        uint* cells = w + 4;
        const uint4 turned = place[LAYER_TURNED / 4];
        if (!TURNS || turned.x == 0u) {
            const float2 v_ = asfloat(grid.zw);
            const LayerTaps x = LayerTaps(q.x - 0.5f * r, r, head.w), y = LayerTaps(q.y - 0.5f * v_.x, v_.x, v_.y);
            uint row = uint(y.first + LAYER_BORDER) * uint(LAYER_PITCH) + uint(x.first + LAYER_BORDER);
            for (uint b = 0u; b < y.count; ++b, row += uint(LAYER_PITCH)) {
                float4 line = float4(0.0f);
                for (uint a = 0u; a < x.count; ++a) line += x.w[a] * layerBytes(cells[row + a]);
                v += y.w[b] * line;
            }
        } else {
            const float2 axis = asfloat(turned.zw), reach = asfloat(grid.zw);
            const float half_ = 0.5f * r;
            const int2 from_ = max(int2(ceil((q - reach) - 0.5f)), int2(-LAYER_BORDER));
            const int2 to_ = min(int2(floor((q + reach) - 0.5f)), int2(LAYER_TILE + LAYER_BORDER - 1));
            float sum = 0.0f;
            for (int b = from_.y; b <= to_.y; ++b)
                for (int a = from_.x; a <= to_.x; ++a) {
                    const float2 o = (float2(float(a), float(b)) + 0.5f) - q;
                    const float2 two = layerWeight(float2(axis.x * o.x + axis.y * o.y, axis.x * o.y - axis.y * o.x), half_);
                    const float one = two.x * two.y;
                    sum += one;
                    v += one * layerBytes(cells[(b + LAYER_BORDER) * LAYER_PITCH + a + LAYER_BORDER]);
                }
            v *= inverse(sum);
        }
        v = layerWide(ends.xy) + (v * layerWide(ends.zw)) * (1.0f / 255.0f);
    }
    v = clamp(v * (1.0f / 65535.0f), float4(0.0f), float4(1.0f));  // a colour may be more than its alpha: light that was added
    if ((word & LAYER_OPAQUE) != 0u) v.w = 1.0f;
    return v;
}
// The tile that a pixel's middle lies in; `word` is zero where the layer shows nothing there.
struct LayerSpot {
    uint4* place;
    uint* words;  // that it names
    uint word;
    float2 q;     // layerIn's
};
LayerSpot layerSpot(uint* table, uint64_t* products, uint place_, uint2 pixel) {
    LayerSpot spot;
    uint4* place = (uint4*)(table + place_);
    spot.place = place, spot.words = nullptr, spot.word = 0u, spot.q = float2(0.0f);
    const float2 p = layerPoint(place, pixel);
    if (!(p.x >= 0.0f && p.y >= 0.0f)) return spot;
    const uint4 grid = place[LAYER_ACROSS / 4];
    const uint2 tile = uint2(p) / uint(LAYER_TILE), at = tile / uint(LAYER_PART);
    if (at.x >= grid.x || at.y >= grid.y) return spot;
    uint4* part = place + LAYER_PLACE_WORDS / 4 + LAYER_PART_WORDS / 4 * (at.y * grid.x + at.x);
    const uint4 where = part[0];
    const uint2 own = tile - where.xy;
    if (own.x >= where.z || own.y >= where.w) return spot;
    uint* words = (uint*)products[part[1].x];
    const uint word = words[own.y * where.z + own.x];
    if ((word & 7u) == LAYER_EMPTY) return spot;
    spot.words = words + (word >> 4), spot.word = word, spot.q = p - float2(tile * uint(LAYER_TILE));
    return spot;
}
#ifndef LAYER_READ_ALONE
float4 layerAt(uint* table, uint64_t* products, uint place, uint2 pixel) {
    const LayerSpot spot = layerSpot(table, products, place, pixel);
    return spot.word == 0u ? float4(0.0f) : layerIn<true>(spot.place, spot.word, spot.words, spot.q);
}
// With the draw's opacity and tint.
float4 layerPainted(Row row, float4 v) { return ((row.what() & PICTURE_COLOUR) != 0u ? v : float4(v.w)) * asfloat(row.color); }
float4 layerShown(uint* table, uint64_t* products, Row row, uint2 pixel) {
    return layerPainted(row, layerAt(table, products, row.at(), pixel));
}
#endif
