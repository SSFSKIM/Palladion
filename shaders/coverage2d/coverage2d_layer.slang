// A kept layer as a draw's paint: the mean of its cells over a pixel, as layer_read.cpp's LayerView::at, in its operations
// and their order. The words are layer_layout.h's; `products` holds where each of the step's layers is.
#pragma once
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/layer_layout.h"

float4 layerWide(uint2 c) { return float4(float(c.x & 0xFFFFu), float(c.x >> 16), float(c.y & 0xFFFFu), float(c.y >> 16)); }
float4 layerBytes(uint c) { return float4(float(c & 255u), float((c >> 8) & 255u), float((c >> 16) & 255u), float(c >> 24)); }
float3 layerParabola(float x) { return float3((0.5f * (x - 1.0f)) * (x - 2.0f), x * (2.0f - x), (0.5f * x) * (x - 1.0f)); }

// Which cells of a line [a, a + r) lies in, 1 < r < 3: up to four from `first` on, by their shares of it in 256ths.
struct LayerSpan {
    int first;
    int more;  // cells after the first
    float s;   // where it begins in the first
    float e;   // where it ends in the last
    uint w[4];
    __init(float a, float r, float per) {
        const float b = a + r, c0 = floor(a), c1 = min(floor(b), c0 + 3.0f);
        s = a - c0, e = b - c1, first = int(c0), more = int(c1 - c0);
        const uint3 until = min(uint3(((float3(1.0f, 2.0f, 3.0f) - s) * per) * 256.0f + 0.5f), uint3(256u));
        w[0] = until.x, w[1] = until.y - until.x, w[2] = until.z - until.y, w[3] = 256u - until.z;
    }
};
float layerDot(float4 a, float4 b) { return ((a.x * b.x + a.y * b.y) + a.z * b.z) + a.w * b.w; }
// How much more the cell c2 holds up to t than its mean times t, by the two before it and the two behind. Between cells
// that hold still on both sides it holds an edge, which lies where the mean says; along a ramp it has a slope; and what is
// between the two is some of each. A cell that is as one beside it is flat. All channels have one edge.
float4 layerHeld(float4 c0, float4 c1, float4 c2, float4 c3, float4 c4, float t) {
    const float4 d = c3 - c1, up = c2 - c1, before = c1 - c0, behind = c4 - c3;
    const float by = inverse(layerDot(d, d) + LAYER_STILL), along = layerDot(up, d), far = layerDot(up, up), way = along * by;
    const float both = (along - far) * by, beside = far - along * way;  // how far its colour is off those between the two
    const float moves = ((layerDot(before, before) + layerDot(behind, behind)) + beside) * by;
    const float slope = min(8.0f * abs(both), 1.0f) * (0.25f * (t * t - t));
    const float edge = both >= 0.0f ? clamp(1.0f - 4.0f * moves, 0.0f, 1.0f) : 0.0f;
    // Of the line between the two beside it alone: so it is none at both ends, where the next cell's begins.
    const float rest = clamp(way, 0.0f, 1.0f), rise = max(t - (1.0f - rest), 0.0f) - rest * t;  // no 1 - clamp(1 - way): a driver folds it
    return d * (slope + edge * (rise - slope));
}
// What a pixel's two sides cut off a line of eight cells, the first of them two before its first, other than by their shares.
float4 layerSides(float4 c[8], LayerSpan of) {
    float4 t[5];
    [ForceUnroll] for (int k = 0; k < 5; ++k) t[k] = of.more > 2 ? c[k + 3] : of.more > 1 ? c[k + 2] : c[k + 1];
    return layerHeld(t[0], t[1], t[2], t[3], t[4], of.e) - layerHeld(c[0], c[1], c[2], c[3], c[4], of.s);
}
int layerInside(int c) { return clamp(c, -LAYER_BORDER, LAYER_TILE + LAYER_BORDER - 1); }
uint2 layerPairs(uint c) { return uint2(c & 0x00FF00FFu, (c >> 8) & 0x00FF00FFu); }  // r and b, g and a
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
            // The cells by their shares; and what the pixel's four sides cut off other than that, each by the line of cells
            // across it that the pixel sees: so an edge along one side is as exact as one that is read by itself.
            const LayerSpan x = LayerSpan(q.x - 0.5f * r, r, head.w), y = LayerSpan(q.y - 0.5f * v_.x, v_.x, v_.y);
            uint* own = cells + uint((y.first + LAYER_BORDER) * LAYER_PITCH + x.first + LAYER_BORDER);
            uint2 cols[8], rows[8];  // sums of 16 bits a channel
            [ForceUnroll] for (int k = 0; k < 8; ++k) cols[k] = rows[k] = uint2(0u);
            [ForceUnroll] for (int k = 0; k < 8; ++k) {
                const bool core = k >= 2 && k < 6;
                const int col = core ? k - 2 : layerInside(x.first - 2 + k) - x.first, row = (core ? k - 2 : layerInside(y.first - 2 + k) - y.first) * LAYER_PITCH;
                [ForceUnroll] for (int o = 0; o < 4; ++o) {
                    const uint2 c = layerPairs(own[row + o]);
                    rows[k] += x.w[o] * c;
                    if (core) cols[o + 2] += y.w[k - 2] * c;
                    else cols[k] += y.w[o] * layerPairs(own[o * LAYER_PITCH + col]);
                }
            }
            const float4 unit = layerWide(ends.zw) * (1.0f / 65280.0f);
            float4 across[8], down[8];
            [ForceUnroll] for (int k = 0; k < 8; ++k) {
                across[k] = float4(float(cols[k].x & 0xFFFFu), float(cols[k].y & 0xFFFFu), float(cols[k].x >> 16), float(cols[k].y >> 16)) * unit;
                down[k] = float4(float(rows[k].x & 0xFFFFu), float(rows[k].y & 0xFFFFu), float(rows[k].x >> 16), float(rows[k].y >> 16)) * unit;
            }
            const float4 mean = (((float(x.w[0]) * across[2] + float(x.w[1]) * across[3]) + float(x.w[2]) * across[4]) + float(x.w[3]) * across[5]) * (1.0f / 256.0f);
            v = layerWide(ends.xy) + (mean + (layerSides(across, x) * head.w + layerSides(down, y) * v_.y));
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
            v = layerWide(ends.xy) + ((v * inverse(sum)) * layerWide(ends.zw)) * (1.0f / 255.0f);
        }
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
