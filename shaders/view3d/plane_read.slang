// A drawing on a plane at any angle, read at a pixel (rule 12 of docs/doperpowers/specs/2026-12-23-c12-card-pictures-design.md;
// cpp/render/view3d's plane_place.h and plane_view.h make the words and say what they are).
#pragma once
#include "card_cells.slang"

static const uint kMostPlaces = 16u;
static const float kPlaceLost = 1.4;

// Where the plane is at a moment. Pixels are places in the picture, a pixel's middle at a half. All are polynomials in the
// poses: between two moments they are mixed, and divided after that.
struct PlaneRows {
    float4 x, y, w;  // of (pixel, 1): the drawing's two places and 1, times one number; and the three of `away`
    float4 z;        // of (pixel, 1), over its last: the raster's depth
    float at(float4 row, float2 p) { return row.x * p.x + row.y * p.y + row.z; }
    float side() { return z.w; }                                                      // below 0 where its back is seen
    float away(float2 p) { return (x.w * p.x + y.w * p.y + w.w) / z.w; }              // one over the distance ahead of the eye
    float depth(float2 p) { return at(z, p) / z.w; }
    float3 depthThere(float2 p) { return float3(at(z, p), z.x, z.y) / z.w; }          // and what it gains by a pixel
    bool shows(float2 p) { return at(w, p) / z.w > 0.0 && away(p) > 0.0; }
};
// A place of the drawing, counted from PlaneView::from, and what it gains by a pixel along x, then along y.
struct PlaneSpot {
    float2 at, x, y;
    __init(PlaneRows m, float2 p) {
        const float over = 1.0 / m.at(m.w, p);
        at = float2(m.at(m.x, p), m.at(m.y, p)) * over;
        x = (float2(m.x.x, m.y.x) - at * m.w.x) * over;
        y = (float2(m.x.y, m.y.y) - at * m.w.y) * over;
    }
};
struct PlaneLevel {
    float2 cells;  // a unit, y down
    float2 from;   // the first part's corner to the place that is counted from, in them
    uint2 parts;   // across, down
    uint2 pad;
    int2 step;
    uint2 pad1;
    // then LAYER_PART_WORDS for each part, a row after another
};
struct PlaneCard {
    uint moments;
    int leastX, leastY;
    uint stepsX, stepsY;
    int depth;  // words from here to the card whose depth it has: the first of those in its plane
    uint pad0, pad1;
};
PlaneRows planeRows(PlaneCard* card, uint moment) { return ((PlaneRows*)(card + 1))[moment]; }
// At a moment of the shutter, 0 to 1, of a card with several: straight on between two of them, and outside them.
PlaneRows planeRowsAt(PlaneCard* card, float t) {
    const uint n = card->moments;
    if (n < 2u) return planeRows(card, 0u);
    const float s = t * float(n) - 0.5;
    const uint j = uint(clamp(s, 0.0, float(n) - 1.5));
    const float f = s - float(j);
    const PlaneRows a = planeRows(card, j), b = planeRows(card, j + 1u);
    PlaneRows to;
    to.x = lerp(a.x, b.x, f), to.y = lerp(a.y, b.y, f), to.w = lerp(a.w, b.w, f), to.z = lerp(a.z, b.z, f);
    return to;
}

// How a pixel reads, plane_view.cpp's plane_read: at how many places along the longer of its sides, and there from which cells.
struct PlaneTaps {
    uint places;
    float2 stride;  // of the pixel, from one to the next
    __init(PlaneSpot s) {
        const float2 sum = float2(length(float2(s.x.x, s.y.x)), length(float2(s.x.y, s.y.y)));
        const float lost = sum.x * sum.y / max(abs(s.x.x * s.y.y - s.x.y * s.y.x), 1e-30);
        places = uint(clamp(ceil(lost / kPlaceLost), 1.0, float(kMostPlaces)));
        stride = select(dot(s.x, s.x) > dot(s.y, s.y), float2(1, 0), float2(0, 1)) / float(places);
    }
    // One place's part of the pixel.
    PlaneSpot part(PlaneSpot s) {
        if (stride.x != 0.0) s.x *= stride.x;
        else s.y *= stride.y;
        return s;
    }
};
PlaneLevel* planeLevel(PlaneCard* card, PlaneSpot part) {
    const float2 k = ceil(1.0 - 0.5 * log2(part.x * part.x + part.y * part.y));
    const uint2 at = uint2(clamp(k - float2(float(card->leastX), float(card->leastY)), float2(0.0), float2(float(card->stepsX), float(card->stepsY)) - 1.0));
    uint* table = (uint*)(card + 1) + 16u * card->moments;
    return (PlaneLevel*)((uint*)card + table[at.y * card->stepsX + at.x]);
}
// A tile, counted from the first part's corner; `word` is LAYER_EMPTY where there is none.
struct PlaneTile { uint word; uint* words; float2 q; };
PlaneTile planeWord(PlaneLevel* level, uint64_t* products, uint2 tile) {
    PlaneTile to;
    to.word = LAYER_EMPTY, to.words = nullptr, to.q = float2(0);
    const uint2 of = tile / uint(LAYER_PART);
    uint4* part = (uint4*)(level + 1) + LAYER_PART_WORDS / 4 * (of.y * level->parts.x + of.x);
    const uint4 where = part[0];
    const uint2 own = tile - where.xy;
    if (own.x >= where.z || own.y >= where.w) return to;
    uint* words = (uint*)products[part[1].x];
    to.word = words[own.y * where.z + own.x], to.words = words + (to.word >> 4);
    return to;
}
// That in which a place lies, and where in it.
PlaneTile planeTile(PlaneLevel* level, uint64_t* products, float2 at) {
    PlaneTile to;
    to.word = LAYER_EMPTY, to.words = nullptr, to.q = float2(0);
    const float2 p = at * level->cells + level->from;
    if (!(all(p >= 0.0) && all(p < float2(level->parts * uint(LAYER_PART * LAYER_TILE))))) return to;
    const uint2 tile = uint2(p) / uint(LAYER_TILE);
    to = planeWord(level, products, tile);
    to.q = p - float2(tile * uint(LAYER_TILE));
    return to;
}
// The mean light of the cells under a place, light times alpha and alpha: each by how much of it lies between the place's
// two pairs of sides, along them, as if a cell were a square there.
float4 planeCells(PlaneTile t, float2 a, float2 b) {
    const uint kind = t.word & 7u;
    if (kind == LAYER_EMPTY) return float4(0);
    float4 v = float4(0);
    if (kind != LAYER_FULL) {
        if (kind == LAYER_ONE) v = layerWide(*(uint2*)t.words);
        else {
            const float3 x = layerParabola((t.q.x - 0.5) * 0.125), y = layerParabola((t.q.y - 0.5) * 0.125);
            [ForceUnroll] for (uint r = 0u; r < 3u; ++r)
                [ForceUnroll] for (uint c = 0u; c < 3u; ++c) v += (x[c] * y[r]) * layerWide(((uint2*)t.words)[3u * r + c]);
        }
        return cardLightOf(clamp(v * (1.0 / 65535.0), float4(0), float4(1)));
    }
    const uint4 ends = ((uint4*)t.words)[0];
    uint* cells = t.words + 4;
    float d = a.x * b.y - a.y * b.x;
    if (abs(d) < 1e-9) d = d < 0.0 ? -1e-9 : 1e-9;
    const float2 onX = float2(b.y, -b.x) / d, onY = float2(-a.y, a.x) / d;  // of an offset in cells, along the sides
    const float2 half_ = 0.5 * float2(length(onX), length(onY)), reach = 0.5 * (abs(a) + abs(b));
    const int2 wide = int2(floor(t.q - reach)), far = int2(ceil(t.q + reach)) - 1;
    const int2 lo = max(wide, int2(-LAYER_BORDER)), hi = min(far, int2(LAYER_TILE + LAYER_BORDER - 1));
    const float4 low = layerWide(ends.xy) * (1.0 / 65535.0), span = layerWide(ends.zw) * (1.0 / (255.0 * 65535.0));
    float sum = 0.0;
    for (int r = lo.y; r <= hi.y; ++r)
        for (int c = lo.x; c <= hi.x; ++c) {
            const float2 o = float2(float(c), float(r)) + 0.5 - t.q, p = float2(dot(o, onX), dot(o, onY));
            const float2 w = clamp(min(p + half_, 0.5) - max(p - half_, -0.5), 0.0, 1.0);
            const float one = w.x * w.y;
            if (one <= 0.0) continue;
            sum += one;
            v += one * cardLightOf(clamp(low + span * layerBytes(cells[(r + LAYER_BORDER) * LAYER_PITCH + c + LAYER_BORDER]), float4(0), float4(1)));
        }
    // Of a place larger than the cells that there are, what it lies over beside them is empty.
    if (any(wide < lo) || any(far > hi)) sum = max(sum, 4.0 * half_.x * half_.y * abs(d));
    return sum > 0.0 ? v / sum : float4(0);
}
// A drawing at a pixel's middle: light times alpha, and alpha. Nothing where it doesn't show.
float4 planeLight(PlaneCard* card, PlaneRows m, uint64_t* products, float2 pixel) {
    if (card->stepsX == 0u || !m.shows(pixel)) return float4(0);
    const PlaneSpot middle = PlaneSpot(m, pixel);
    const PlaneTaps taps = PlaneTaps(middle);
    float4 sum = float4(0);
    for (uint k = 0u; k < taps.places; ++k) {
        const float2 at = pixel + (float(k) + 0.5 - 0.5 * float(taps.places)) * taps.stride;
        if (!m.shows(at)) continue;
        PlaneSpot s = middle;
        if (taps.places > 1u) s = PlaneSpot(m, at);
        s = taps.part(s);
        PlaneLevel* level = planeLevel(card, s);
        sum += planeCells(planeTile(level, products, s.at), s.x * level->cells, s.y * level->cells);
    }
    return sum / float(taps.places);
}
// Whether some pixel between two corners, which are `lo` and `hi`, may read a tile that isn't empty.
bool planeMeets(PlaneCard* card, PlaneRows m, uint64_t* products, float2 lo, float2 hi) {
    if (card->stepsX == 0u) return false;
    float2 from = float2(1e30), to = float2(-1e30);
    int2 least = int2(0x7fffffff), most = int2(-0x7fffffff);
    uint seen = 0u;
    [ForceUnroll] for (uint c = 0u; c < 5u; ++c) {
        const float2 p = c == 4u ? 0.5 * (lo + hi) : float2((c & 1u) != 0u ? hi.x : lo.x, (c & 2u) != 0u ? hi.y : lo.y);
        if (!m.shows(p)) continue;
        ++seen;
        const PlaneSpot s = PlaneSpot(m, p);
        from = min(from, s.at), to = max(to, s.at);
        const int2 step = planeLevel(card, PlaneTaps(s).part(s))->step;
        least = min(least, step), most = max(most, step);
    }
    if (seen == 0u) return false;
    if (seen < 5u) return true;  // a horizon
    // A pixel in between may read at another number of places: from cells a step finer or coarser.
    uint* table = (uint*)(card + 1) + 16u * card->moments;
    const int2 first = int2(card->leastX, card->leastY), last = first + int2(card->stepsX, card->stepsY) - 1;
    least = max(least - 1, first), most = min(most + 1, last);
    for (int v = least.y; v <= most.y; ++v)
        for (int u = least.x; u <= most.x; ++u) {
            PlaneLevel* level = (PlaneLevel*)((uint*)card + table[uint(v - first.y) * card->stepsX + uint(u - first.x)]);
            if (any(level->step != int2(u, v))) continue;
            const float2 a = from * level->cells + level->from, b = to * level->cells + level->from;
            const int2 t0 = int2(floor(clamp(min(a, b) - 0.01, -1e8, 1e8) / float(LAYER_TILE))), t1 = int2(floor(clamp(max(a, b) + 0.01, -1e8, 1e8) / float(LAYER_TILE)));
            const int2 end = int2(level->parts * uint(LAYER_PART)) - 1, c0 = max(t0, int2(0)), c1 = min(t1, end);
            if (any(c0 > c1)) continue;
            if ((c1.x - c0.x + 1) * (c1.y - c0.y + 1) > 64) return true;
            for (int y = c0.y; y <= c1.y; ++y)
                for (int x = c0.x; x <= c1.x; ++x)
                    if ((planeWord(level, products, uint2(x, y)).word & 7u) != LAYER_EMPTY) return true;
        }
    return false;
}
