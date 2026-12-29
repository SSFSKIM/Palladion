// N5: what a draw paints a pixel with, and how that meets what lies below; the same bits as coverage2d's paint.cpp,
// whose words these are. `table` is the paint table, `places` those of its pictures (paint_layout.h).
//
// The one fetch of a draw's colour is `drawnBy`. The kernels are built twice: for steps of solid, normal draws alone, as
// they were, and with PAINTS for every other step.
#pragma once
#include "coverage2d_arith.slang"
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/paint_layout.h"

#ifndef PAINTS
#define PAINTS 0
#endif
// LEANS: of a PixelPlace, whether the drawing is on a plane, where a pixel spans any stretch of it. Only what draws those knows how.
#ifdef LIGHT
#include "coverage2d_light.slang"
#define LEANS(p) ((p).leans)
#else
#define LEANS(p) false
#endif

// A draw at a pixel.
struct Drawn {
    uint4 color;
    float4 keep;  // what it lets through of a 3D sample it covers, by position
    uint mode;   // BLEND_*
    bool replaces() { return (PAINTS == 0 || mode == BLEND_NORMAL) && color.w == kOne; }
};

// A solid's: `v` its colour, `keep` 1 less its alpha.
Drawn solidOf(uint4 v, float keep, uint what) {
    Drawn r = { v, float4(keep), BLEND_NORMAL };
    if (PAINTS != 0) r.mode = PAINT_BLEND(what);
    if (r.mode != BLEND_NORMAL) r.keep = float4(BLEND_KEEPS(r.mode) ? 1.0f : float(kOne - v.w) * asfloat(0x33800000u));
    return r;
}

// What a point still lets through, `below`, once a draw is laid on it that itself lets `k` through.
float lets(uint mode, float below, float k) { return PAINTS != 0 && BLEND_SUMS(mode) ? max(below - (1.0f - k), 0.0f) : below * k; }

// Is the mean of blends the blend of the means (paint.h)? Under any other a tile's pixels are complex from one edge on.
bool linearBlend(uint mode) { return PAINTS == 0 || BLEND_LINEAR(mode); }

#if PAINTS
static const uint BLEND_SCALE = 31u;  // no draw's: the colour below times the alpha (a mask)

// A draw's row (paint_layout.h).
struct Row {
    uint4 color;
    uint4 rest;
    float keep() { return asfloat(rest[PAINT_KEEP - 4]); }
    uint at() { return rest[PAINT_AT - 4]; }
    uint entity() { return rest[PAINT_ENTITY - 4]; }
    uint what() { return rest[PAINT_WHAT - 4]; }
    uint more() { return rest[PAINT_MORE - 4]; }
};

int64_t word64(uint2 p) { return int64_t(uint64_t(p.x) | (uint64_t(p.y) << 32)); }

// floor(sqrt(v)), v < 2^63. The device's own root is an estimate, whose error the exact remainder takes away; two
// compares settle the last unit.
uint isqrt(uint64_t v) {
    if (v == 0ul) return 0u;
    uint64_t r = uint64_t(uint(min(sqrt(float(v)), 4294967040.0f)));
    r = max(r, 1ul);
    // One step takes an error e to e^2 / 2r and the rounding of a quotient below 2^11.
    const float rest = float(int64_t(v) - int64_t(r * r));
    r = uint64_t(int64_t(r) + int64_t(rest / (2.0f * float(r))));
    [ForceUnroll] for (uint k = 0u; k < 2u; ++k) if (r * r > v) --r;
    [ForceUnroll] for (uint k = 0u; k < 2u; ++k) if ((r + 1ul) * (r + 1ul) <= v) ++r;
    return uint(r);
}

// Gradients and pictures are read in binary32, in the operations and the order of paint.cpp's words.
float partOf(uint bits23) { return asfloat(bits23 | 0x3F800000u) - 1.0f; }
float2 cellsOf(uint pair) { return float2(partOf((pair & 0xFFFFu) << 7), partOf((pair >> 16) << 7)); }
float4 cellsOf(uint2 pairs) { return float4(cellsOf(pairs.x), cellsOf(pairs.y)); }
uint fixedOf(float v) { return (asuint(v + 1.0f) - 0x3F800000u) << 1; }
uint4 fixed4Of(float4 v) { return uint4(fixedOf(v.x), fixedOf(v.y), fixedOf(v.z), fixedOf(v.w)); }
static const float kWhole = 1.0000152587890625f;  // a cell's 65535 to one

float inverse(float v) {  // 1 / v
    float y = asfloat(0x7EF311C7u - asuint(v));
    [ForceUnroll] for (uint i = 0u; i < 3u; ++i) y = y * (2.0f - v * y);
    return y;
}
float inverseRoot(float v) {  // 1 / sqrt(v)
    const float half_ = 0.5f * v;
    float y = asfloat(0x5F3759DFu - (asuint(v) >> 1));
    [ForceUnroll] for (uint i = 0u; i < 3u; ++i) y = y * (1.5f - (half_ * y) * y);
    return y;
}
float rootOf(float v) { return v * inverseRoot(v); }

// The table is read four words at a time, as paint.cpp holds it to be laid out.
struct Piece {
    float from_, per, to_;
    float4 c0, c1;
    float4 at(float q) { return c0 + ((q - from_) * per) * (c1 - c0); }
};
struct List {
    uint4* w;
    uint n, bits, spread;

    // `n` is not read where every cell is plain.
    __init(uint* table, Row row, bool whole) {
        w = (uint4*)(table + row.at());
        n = whole ? w[0].x : 0u;
        bits = PAINT_BITS(row.what());
        spread = PAINT_SPREAD(row.what());
    }
    // One without a period, by its first word.
    __init(uint* words, uint bits_) {
        w = (uint4*)words;
        n = w[0].x;
        bits = bits_;
        spread = SPREAD_PAD;
    }
    uint4 entry(uint i) { return w[LIST_HEADER / 4u + (1u << bits) + 2u * i]; }
    float4 integral(uint i) { return asfloat(w[LIST_HEADER / 4u + (1u << bits) + 2u * i + 1u]); }
    uint cellAt(float q) { return min(uint(q * float(1u << bits)), (1u << bits) - 1u); }
    // Where t lies in the period.
    float within(float t) {
        if (spread == SPREAD_PAD) return clamp(t, 0.0f, 1.0f);
        if (spread == SPREAD_REPEAT) return t - floor(t);
        const float q = t - 2.0f * floor(0.5f * t);
        return q > 1.0f ? 2.0f - q : q;
    }
    // The colour at t, where its cell is plain.
    bool plain(float t, out float4 c) {
        const float q = within(t);
        const uint i = cellAt(q);
        const uint4 ends = w[LIST_HEADER / 4u + i];
        const float4 c0 = cellsOf(ends.xy), c1 = cellsOf(ends.zw);
        c = c0 + (q * float(1u << bits) - float(i)) * (c1 - c0);
        return ends.x != CELL_NOT_PLAIN || ends.y != 0u;
    }
    uint find(float q, out Piece p) {
        const uint k = cellAt(q);
        uint i = w[LIST_HEADER / 4u + (1u << bits) + 2u * n + k / 4u][k & 3u];
        uint4 e = entry(i), next = entry(min(i + 1u, n - 1u));
        while (i + 1u < n && asfloat(next.x) <= q) {
            ++i;
            e = next;
            next = entry(min(i + 1u, n - 1u));
        }
        p.from_ = asfloat(e.x);
        p.per = asfloat(e.y);
        p.to_ = asfloat(next.x);
        p.c0 = cellsOf(e.zw);
        p.c1 = cellsOf(next.zw);
        return i;
    }
    float4 sum(float q0, float q1) {
        Piece p, o;
        const uint i = find(q0, p), j = find(q1, o);
        const float4 a = p.at(q0), b = o.at(q1);
        if (i == j) return (0.5f * (a + b)) * (q1 - q0);
        const float4 r = (0.5f * (a + p.c1)) * (p.to_ - q0) + (0.5f * (o.c0 + b)) * (q1 - o.from_);
        return j == i + 1u ? r : r + (integral(j) - integral(i + 1u));
    }
    float4 mean(float t, float extent) {
        const bool pad = spread == SPREAD_PAD;
        if (!pad && extent >= 16.0f) return asfloat(w[LIST_MEAN / 4u]);
        const float middle = pad ? clamp(t, -extent, 1.0f + extent) : t;
        const float from_ = middle - 0.5f * extent, base = pad ? 0.0f : floor(from_), a = from_ - base, b = a + extent;
        const float periods = pad || b <= 1.0f ? 0.0f : floor(b), rest = b - periods;
        const bool two = periods != 0.0f;
        const bool reflect = spread == SPREAD_REFLECT;
        const bool odd = reflect && base - 2.0f * floor(0.5f * base) != 0.0f;
        const bool other = reflect && periods - 2.0f * floor(0.5f * periods) != 0.0f;
        const float lo = pad ? clamp(a, 0.0f, 1.0f) : a, hi = two ? 1.0f : pad ? clamp(b, 0.0f, 1.0f) : b;
        // One stretch, or the last of a's period and the first of b's.
        float4 s = float4(0.0f);
        [loop] for (uint i = 0u; i < (two ? 2u : 1u); ++i) {
            const float q0 = i == 0u ? lo : 0.0f, q1 = i == 0u ? hi : rest;
            const bool back = i == 0u ? odd : odd != other;
            const float4 one = sum(back ? 1.0f - q1 : q0, back ? 1.0f - q0 : q1);
            if (i == 0u) s = one;
            else s = s + one;
        }
        if (pad) {
            const float before = max(min(b, 0.0f) - a, 0.0f), after = max(b - max(a, 1.0f), 0.0f);
            const float4 first = cellsOf(entry(0u).zw), last = cellsOf(entry(n - 1u).zw);
            return ((before * first + s) + after * last) * inverse((before + (hi - lo)) + after);
        }
        if (!two) return s * inverse(b - a);
        const float between = periods - 1.0f;
        return (s + between * asfloat(w[LIST_MEAN / 4u])) * inverse(((1.0f - a) + rest) + between);
    }
};

// A gradient's coordinate.
struct Place {
    float4 t, u, v;  // a form in the first three
    uint what;
    bool radial;
    __init(uint* table, Row row) {
        t = asfloat(row.color);
        what = row.what();
        radial = (what & 15u) == PAINT_RADIAL;
        u = v = float4(0.0f, 0.0f, 0.0f, asfloat(row.more()));
        if (radial) {
            uint4* w = (uint4*)(table + row.more());
            u = asfloat(w[PLACE_U / 4]);
            v = asfloat(w[PLACE_V / 4]);
        } else if ((what & (PAINT_BENT | PAINT_PLACED)) != 0u) {
            u.w = asfloat(table[row.more() + PLACE_REACH]);
        }
    }
    static float form(float4 f, float2 p) { return (f.x * p.x + f.y * p.y) + f.z; }
    // False where nothing is painted. at: U, V and the root's square.
    bool coordinate(float2 p, out float r, out float3 at) {
        r = form(t, p);
        at = float3(0.0f);
        if (!radial) return true;
        const float x = form(u, p), y = form(v, p);
        const float square = (what & PLACE_OUTSIDE) != 0u ? (x - y) * (x + y) : x * x + y * y;
        at = float3(x, y, square + asfloat(0x21800000u));  // 2^-60
        const float root = rootOf(at.z);
        r = (what & PLACE_MINUS) != 0u ? r - root : r + root;
        return !(square < 0.0f) && !((what & PLACE_BELOW) != 0u && r > v.w) && !((what & PLACE_ABOVE) != 0u && r < v.w);
    }
    // On a plane by what a pixel gains there, `turn`, and up to any length.
    [mutating] void lean(float4 turn) {
        t.xy = float2(t.x * turn.x + t.y * turn.y, t.x * turn.z + t.y * turn.w);
        u.xy = float2(u.x * turn.x + u.y * turn.y, u.x * turn.z + u.y * turn.w);
        v.xy = float2(v.x * turn.x + v.y * turn.y, v.x * turn.z + v.y * turn.w);
        u.w = radial ? asfloat(0x5D000000u) : 0.5f * lengthOf(t.xy);  // 2^59
    }
    float extent(float3 at) {
        if (!radial) return max(2.0f * u.w, asfloat(0x35800000u));  // 2^-20
        const bool outside = (what & PLACE_OUTSIDE) != 0u;
        const float sign_ = outside ? -1.0f : 1.0f;
        const float2 d = at.x * u.xy + sign_ * (at.y * v.xy);
        float2 per = float2(0.0f);
        if (!outside) per = float2(inverseRoot(at.z));
        else [loop] for (uint k = 0u; k < 2u; ++k) {
            const float by = abs(k == 0u ? d.x : d.y);
            const float one = 2.0f * inverse(rootOf(at.z + by) + rootOf(at.z < by ? at.z : at.z - by));
            if (k == 0u) per.x = one;
            else per.y = one;
        }
        if ((what & PLACE_MINUS) != 0u) per = -per;
        const float2 e = t.xy + per * d;
        const float slope = (e.x * e.x + e.y * e.y) + asfloat(0x21800000u);
        return max(min(rootOf(slope), 2.0f * u.w), asfloat(0x35800000u));
    }
};
// `by`: the opacity, with the light on its colours.
uint4 shown(float4 c, uint what, float4 by) {
    const float alpha = (what & PAINT_OPAQUE) != 0u ? 1.0f : clamp(c.w * kWhole, 0.0f, 1.0f);
    return fixed4Of(float4(clamp(c.xyz * kWhole, float3(0.0f), float3(alpha)), alpha) * by);
}

// The colour at t between its two stops, where it goes over in grain; `w`: the gradient's place.
float4 grainedAt(List list, uint4* w, float t, float extent, float light, float left) {
    const float q = list.within(t);
    const uint n = w[PLACE_NET / 4u][PLACE_STOPS - PLACE_NET];
    float from_ = 0.0f, to_ = 0.0f;
    uint i = 0u;
    [loop] while (i < n) {
        to_ = asfloat(w[(PLACE_FIRST + i) / 4u][(PLACE_FIRST + i) & 3u]);
        if (q < to_) break;
        from_ = to_;
        ++i;
    }
    if (i == 0u) from_ = 1.0f;
    if (i == n) to_ = 0.0f;
    const float half_ = 0.5f * extent;
    if (!(q - half_ >= from_ && q + half_ <= to_)) return list.mean(t, extent);  // over a stop, where it may jump
    const float wide = to_ - from_, per = inverse(wide), part = extent * per;
    const float much = (asfloat(w[PLACE_STRENGTH / 4u][PLACE_STRENGTH & 3u]) * left) * (1.0f - part), over_ = inverse(max(1.0f - much, part));
    const float f = clamp(0.5f + (((q - from_) * per - 0.5f) + much * (light - 0.5f)) * over_, 0.0f, 1.0f);
    const float at = min(from_ + f * wide, asfloat(asuint(to_) - 1u));
    Piece p;
    list.find(at, p);
    return p.at(at);
}

// Without RARE of one that is not PAINT_RARE.
uint4 gradientAt<let RARE : bool, let DRAWN : bool>(uint* table, uint4* places, Row row, PixelPlace p) {
    const float2 pixel = p.at.at;
    Place place = Place(table, row);
    const List list = List(table, row, RARE);
    float t;
    float3 at;
    const bool shows = place.coordinate(pixel, t, at);
    if (RARE && !shows) return uint4(0u);
    float4 c = float4(0.0f);
    uint4* w = (uint4*)(table + row.more());
    const bool placed = DRAWN && (place.what & PAINT_PLACED) != 0u;
    uint4 rest = uint4(0u);  // from PLACE_NET on
    if (placed) rest = w[PLACE_NET / 4u];
    const bool grained = placed && rest[PLACE_STOPS - PLACE_NET] != 0u;
    const bool plain = (!RARE || (!grained && (place.what & PLACE_PLAIN) != 0u)) && list.plain(t, c);
    if (RARE && !plain) {
        if (LEANS(p)) place.lean(p.at.turn);
        const float extent = place.extent(at);
        if (grained) {
            const float2 g = grainOn(places + rest[PLACE_GRAIN - PLACE_NET], p);
            c = grainedAt(list, w, t, extent, g.x, g.y);
        } else c = list.mean(t, extent);
    }
    float4 by = float4(asfloat(row.color.w));
    if (placed) by.xyz = by.w * asfloat(rest[PLACE_LIGHT - PLACE_NET]);
    return shown(c, place.what, by);
}

// The weights of three by three cells and of their slopes.
struct Weights {
    float a, e, b, f;
    float3 p, q;
    float cross;
    __init(float2 at, float3 spread) {
        a = at.x;
        b = at.y;
        e = 1.0f - a;
        f = 1.0f - b;
        const float p0 = 0.5f * (e * e) + spread.x, p2 = 0.5f * (a * a) + spread.x;
        const float q0 = 0.5f * (f * f) + spread.y, q2 = 0.5f * (b * b) + spread.y;
        p = float3(p0, (1.0f - p0) - p2, p2);
        q = float3(q0, (1.0f - q0) - q2, q2);
        cross = spread.z;
    }
};
// The mean of the cells that ROW gives, a row at a time so that few are held.
#define SPLINE(T, W, ROW)                                                                                            \
    T mean = T(0.0f);                                                                                                \
    [ForceUnroll] for (uint m = 0u; m < 3u; ++m) {                                                                   \
        T c0, c1, c2;                                                                                                \
        ROW                                                                                                          \
        const float across = W.cross * (m == 0u ? -W.f : m == 1u ? W.f - W.b : W.b);                                 \
        const float w0 = W.q[m] * W.p.x - across * W.e, w1 = W.q[m] * W.p.y + across * (W.e - W.a);                  \
        mean = mean + ((w0 * c0 + w1 * c1) + (W.q[m] * W.p.z + across * W.a) * c2);                                  \
    }                                                                                                                \
    return mean;

uint* addressOf(uint2 pair) { return (uint*)(uint64_t(pair.x) | (uint64_t(pair.y) << 32)); }

// Cells by their address and words a row (paint_layout.h).
struct Cells {
    uint* first;
    uint row;
    __init(uint2 address, uint width, bool colour) {
        first = addressOf(address);
        row = colour ? 2u * width : (width + 1u) >> 1;
    }
    float4 colour(uint word) { return cellsOf(*(uint2*)(first + word)); }
    float4 colourAt(uint2 at) { return colour(at.y * row + 2u * at.x); }
    float alphaAt(uint2 at) { return partOf(((first[at.y * row + (at.x >> 1)] >> ((at.x & 1u) << 4)) & 0xFFFFu) << 7); }
    float alphaMean(uint2 at, Weights w) {
        uint word = at.y * row + (at.x >> 1);
        const uint odd = (at.x & 1u) << 4;
        SPLINE(float, w,
            const uint64_t four = ((uint64_t(first[word + 1u]) << 32) | uint64_t(first[word])) >> odd;
            const float2 two = cellsOf(uint(four));
            c0 = two.x;
            c1 = two.y;
            c2 = partOf((uint(four >> 32) & 0xFFFFu) << 7);
            word += row;)
    }
    float4 colourMean(uint2 at, Weights w) {
        uint word = at.y * row + 2u * at.x;
        SPLINE(float4, w,
            c0 = colour(word);
            c1 = colour(word + 2u);
            c2 = colour(word + 4u);
            word += row;)
    }
};

uint4 pictureShown(uint what, float4 c, float4 tint) {
    if ((what & PICTURE_COLOUR) == 0u) {
        const float alpha = clamp(c.w * kWhole, 0.0f, 1.0f);
        c = float4((what & PICTURE_INVERSE) != 0u ? 1.0f - alpha : alpha);
    } else {
        c = clamp(c * kWhole, float4(0.0f), float4(1.0f));
    }
    return fixed4Of(c * tint);
}

// What a blurred picture holds at a pixel, in its own light, `p` the pixel's place at rest or the pixel; an alpha alone in the
// fourth. Without RARE (PAINT_RARE) one of one read.
float4 pictureRead<let RARE : bool>(uint4* place, uint what, uint2 pixel, float2 p) {
    const bool colour = (what & PICTURE_COLOUR) != 0u;
    float4 c = float4(0.0f);
    if ((what & PICTURE_KEPT) != 0u) {
        const uint4 head = place[0], spread = place[PICTURE_SPREAD / 4];
        const uint size = spread[PICTURE_SIZE % 4];
        const float4 turn = asfloat(place[PICTURE_TURN / 4]);
        const float2 first = (turn.xy * p.x + turn.zw * p.y) + asfloat(head.zw);
        const float2 last = float2(float((size & 0xFFFFu) - 3u), float((size >> 16) - 3u));
        const Cells cells = Cells(head.xy, size & 0xFFFFu, colour);
        uint4 steps = uint4(0u);
        float2 shape = float2(0.0f);
        if (RARE) {
            steps = place[PICTURE_STEP / 4];
            shape = asfloat(place[PICTURE_HALF / 4].xy);
        }
        const uint reads = RARE ? steps[PICTURE_READS % 4] : 1u;
        [loop] for (uint k = 0u; k < reads; ++k) {
            float2 at = first;
            if (RARE && reads != 1u) at = at + float(k) * asfloat(steps.xy);
            const float2 whole = floor(at);
            // The three outermost cells on each side are 0, so all that lies past them is.
            const uint2 cell = uint2(clamp(whole, float2(0.0f), last));
            const Weights w = Weights(at - whole, asfloat(spread.xyz));
            float weight = 1.0f;
            if (RARE && reads != 1u) weight = clamp(shape.x - abs(float(k) - 0.5f * float(reads - 1u)), 0.0f, shape.y);
            if (colour) c += weight * cells.colourMean(cell, w);
            else c.w += weight * cells.alphaMean(cell, w);
            if (!RARE) break;
        }
        if (RARE && reads != 1u) c *= asfloat(steps.w);
    }
    if ((what & PICTURE_OWN) != 0u) {
        const uint4 first = place[PICTURE_CORNER / 4], rest = place[PICTURE_EXTENT / 4];
        const uint2 at = pixel - first.zw, size = uint2(rest.x & 0xFFFFu, rest.x >> 16);
        const float share = asfloat(rest[PICTURE_SHARE % 4]);
        const Cells cells = Cells(first.xy, size.x, colour);
        float4 own = float4(0.0f);
        if (all(at < size)) {
            if (colour) own = cells.colourAt(at);
            else own.w = cells.alphaAt(at);
        }
        c = (what & PICTURE_KEPT) == 0u ? own : share * c + (1.0f - share) * own;
    }
    return c;
}

// Of a picture whose blur grows (paint_layout.h GROWN_*): the step that a pixel reads and how much of the next one, below 0
// where there is none.
struct Between {
    uint step;
    float next;
    __init(uint4* head, float2 p) {
        step = 0u;
        next = -1.0f;
        const float4 above = asfloat(head[GROWN_OVER / 4]), below = asfloat(head[GROWN_UNDER / 4]);
        const float over = (above.x * p.x + above.y * p.y) + above.z, under = (below.x * p.x + below.y * p.y) + below.z;
        if (under > 0.0f) {
            const float q = clamp(max(over, 0.0f) * inverse(under), 0.0f, 1073741824.0f), square = q * q;
            const uint sharp = head[GROWN_SHARP / 4][GROWN_SHARP % 4], last = head[GROWN_COUNT / 4][GROWN_COUNT % 4] - 1u;
            next = 0.0f;
            if (square < 1.0f) {
                if (sharp != 0u && last != 0u) next = square;
            } else {
                const uint bits = asuint(square), at = sharp + (bits >> 23) - 127u;
                const float x = asfloat((bits & 0x7FFFFFu) | 0x3F800000u) - 1.0f;
                step = min(at, last);
                if (at < last) next = x * (1.0f + GROWN_BEND * (1.0f - x));
            }
        }
    }
};
// A blurred picture as the draw's paint, `p` the pixel's place at rest or the pixel. Without GROWN one whose blur does not grow.
uint4 pictureAt<let RARE : bool, let GROWN : bool>(uint4* places, Row row, uint2 pixel, float2 p) {
    uint4* place = places + row.at();
    uint what = row.what();
    float4 c = float4(0.0f);
    if (GROWN) {
        const bool grown = (what & PICTURE_GROWN) != 0u;
        float next = 0.0f;
        uint reads = 1u;
        if (grown) {
            const Between b = Between(place, p);
            next = b.next;
            reads = next < 0.0f ? 0u : next > 0.0f ? 2u : 1u;
            place = place + (1u + b.step) * (PICTURE_WORDS / 4u);
            what &= ~PICTURE_GROWN;
        }
        [loop] for (uint k = 0u; k < reads; ++k) {
            const float4 one = pictureRead<RARE>(place, grown ? what | place[PICTURE_WHAT / 4][PICTURE_WHAT % 4] : what, pixel, p);
            c = k == 0u ? one : (1.0f - next) * c + next * one;
            place = place + PICTURE_WORDS / 4u;
        }
    } else {
        c = pictureRead<RARE>(place, what, pixel, p);
    }
    return pictureShown(row.what(), c, asfloat(row.color));
}

#ifdef LIGHT
// The same on a plane: as many reads as a pixel's two sides are long, evenly over them.
float4 pictureLeanRead(uint4* place, uint what, RestPlace p) {
    const bool colour = (what & PICTURE_COLOUR) != 0u;
    float4 c = float4(0.0f);
    if ((what & PICTURE_KEPT) != 0u) {
        const uint4 head = place[0];
        const uint size = place[PICTURE_SIZE / 4][PICTURE_SIZE % 4];
        const float4 turn = asfloat(place[PICTURE_TURN / 4]);
        const Ellipse e = ellipseOf(through(p.turn, turn));
        const float reads = (what & PICTURE_SHEET) != 0u ? 0.5f : 0.25f;
        const float n = clamp(ceil(e.most * reads), 1.0f, PICTURE_ALONG), m = clamp(ceil(e.least * reads), 1.0f, PICTURE_ACROSS);
        const float l = e.most * inverse(n), s = e.least * inverse(m);
        const float a = (l * l) * 0.0416666679f, b = (s * s) * 0.0416666679f, xx = e.way.x * e.way.x, yy = e.way.y * e.way.y;
        const float3 spread = clamp(float3(a * xx + b * yy, a * yy + b * xx, (2.0f * (a - b)) * (e.way.x * e.way.y)), float3(-0.7f), float3(0.7f));
        const float2 step = l * e.way, across_ = float2(-(s * e.way.y), s * e.way.x), middle = (turn.xy * p.at.x + turn.zw * p.at.y) + asfloat(head.zw);
        const float2 last = float2(float((size & 0xFFFFu) - 3u), float((size >> 16) - 3u));
        const Cells cells = Cells(head.xy, size & 0xFFFFu, colour);
        [loop] for (uint k = 0u; k < uint(n) * uint(m); ++k) {
            const float i = float(k % uint(n)) - 0.5f * (n - 1.0f), j = float(k / uint(n)) - 0.5f * (m - 1.0f);
            const float2 at = (middle + i * step) + j * across_, whole = floor(at);
            const uint2 cell = uint2(clamp(whole, float2(0.0f), last));
            const Weights w = Weights(at - whole, spread);
            if (colour) c = c + cells.colourMean(cell, w);
            else c.w = c.w + cells.alphaMean(cell, w);
        }
        c = c * inverse(n * m);
    }
    return c;
}
uint4 pictureLean(uint4* places, Row row, RestPlace p) {
    uint4* place = places + row.at();
    const uint what = row.what();
    const bool grown = (what & PICTURE_GROWN) != 0u;
    float next = 0.0f;
    uint reads = 1u;
    if (grown) {
        const Between b = Between(place, p.at);
        next = b.next;
        reads = next < 0.0f ? 0u : next > 0.0f ? 2u : 1u;
        place = place + (1u + b.step) * (PICTURE_WORDS / 4u);
    }
    float4 c = float4(0.0f);
    [loop] for (uint k = 0u; k < reads; ++k) {
        const float4 one = pictureLeanRead(place, grown ? (what & ~PICTURE_GROWN) | place[PICTURE_WHAT / 4][PICTURE_WHAT % 4] : what, p);
        c = k == 0u ? one : (1.0f - next) * c + next * one;
        place = place + PICTURE_WORDS / 4u;
    }
    return pictureShown(what, c, asfloat(row.color));
}
#endif

// Its alphas at the four positions of a pixel's 3D samples.
float4 alphasRead(uint4* place, uint what, uint2 pixel, float2 p) {
    static const float kx[4] = POINTS_X, ky[4] = POINTS_Y;
    const bool colour = (what & PICTURE_COLOUR) != 0u;
    float4 a = float4(0.0f);
    if ((what & PICTURE_KEPT) != 0u) {
        const uint4 head = place[0];
        const uint size = place[PICTURE_SIZE / 4][PICTURE_SIZE % 4];
        const float4 turn = asfloat(place[PICTURE_TURN / 4]);
        const uint4 steps = place[PICTURE_STEP / 4];
        const float2 middle = ((turn.xy * p.x + turn.zw * p.y) + asfloat(head.zw)) + (0.5f * float(steps[PICTURE_READS % 4] - 1u)) * asfloat(steps.xy);
        const float2 last = float2(float((size & 0xFFFFu) - 3u), float((size >> 16) - 3u));
        const Cells cells = Cells(head.xy, size & 0xFFFFu, colour);
        [loop] for (uint j = 0u; j < 4u; ++j) {
            const float2 at = (middle + turn.xy * kx[j]) + turn.zw * ky[j], whole = floor(at);
            const uint2 cell = uint2(clamp(whole, float2(0.0f), last));
            const Weights w = Weights(at - whole, float3(0.0f));
            const float one = colour ? cells.colourMean(cell, w).w : cells.alphaMean(cell, w);
            [ForceUnroll] for (uint k = 0u; k < 4u; ++k) if (k == j) a[k] = one;
        }
    }
    if ((what & PICTURE_OWN) != 0u) {
        const uint4 rest = place[PICTURE_EXTENT / 4];
        const uint2 at = pixel - place[PICTURE_CORNER / 4].zw, size = uint2(rest.x & 0xFFFFu, rest.x >> 16);
        const float share = asfloat(rest[PICTURE_SHARE % 4]);
        float4 own = float4(0.0f);
        if (all(at < size)) own = Cells(rest.zw, size.x, true).colourAt(at);
        a = (what & PICTURE_KEPT) == 0u ? own : share * a + (1.0f - share) * own;
    }
    return a;
}
// What it paints with there, with the draw's opacity.
uint4 alphasAt<let GROWN : bool>(uint4* places, Row row, uint2 pixel, float2 p) {
    uint4* place = places + row.at();
    const uint what = row.what();
    float4 a = float4(0.0f);
    if (GROWN && (what & PICTURE_GROWN) != 0u) {
        const Between b = Between(place, p);
        const uint reads = b.next < 0.0f ? 0u : b.next > 0.0f ? 2u : 1u;
        place = place + (1u + b.step) * (PICTURE_WORDS / 4u);
        [loop] for (uint k = 0u; k < reads; ++k) {
            const float4 one = alphasRead(place, (what & ~PICTURE_GROWN) | place[PICTURE_WHAT / 4][PICTURE_WHAT % 4], pixel, p);
            a = k == 0u ? one : (1.0f - b.next) * a + b.next * one;
            place = place + PICTURE_WORDS / 4u;
        }
    } else {
        a = alphasRead(place, what, pixel, p);
    }
    a = clamp(a * kWhole, float4(0.0f), float4(1.0f));
    if ((what & PICTURE_INVERSE) != 0u) a = 1.0f - a;
    return fixed4Of(a * asfloat(row.color.w));
}

#include "coverage2d_image.slang"
#include "coverage2d_rest.slang"
#include "coverage2d_sheet.slang"
#include "coverage2d_edge.slang"
#include "coverage2d_field.slang"
#include "coverage2d_form.slang"
#include "coverage2d_layer.slang"
#include "coverage2d_soft_edge.slang"
#include "coverage2d_view.slang"

uint part(uint a, uint b, uint of) { return uint((uint64_t(a) * uint64_t(b) + uint64_t(of / 2u)) / uint64_t(of)); }  // a b / of, for b <= of
// The modes from dodge on (BLEND_FURTHER): paint.cpp's `further`.
uint3 further(uint mode, uint3 in_, uint ab, uint3 own, uint as_) {
    const uint both = mulFixed(as_, ab);
    uint3 above, below;
    [ForceUnroll] for (uint k = 0u; k < 3u; ++k) above[k] = mulFixed(own[k], ab), below[k] = mulFixed(in_[k], as_);
    const bool keeps = mode == BLEND_SATURATION || mode == BLEND_LUMINOSITY;
    int3 c = int3(keeps ? below : above);
    int l = 0, room = 0, from_ = 0;
    bool clips = false;
    if (mode >= BLEND_HUE) {
        const uint3 other = keeps ? above : below;
        const uint3 of = keeps ? in_ : own;
        const uint least = min(of.x, min(of.y, of.z)), most = max(of.x, max(of.y, of.z));
        if (mode == BLEND_HUE || mode == BLEND_SATURATION) {
            const uint width = max(other.x, max(other.y, other.z)) - min(other.x, min(other.y, other.z));
            [loop] for (uint k = 0u; k < 3u; ++k) {
                const uint v = most == least ? 0u : part((k == 0u ? of.x : k == 1u ? of.y : of.z) - least, width, max(most - least, 1u));
                if (k == 0u) c.x = int(v);
                else if (k == 1u) c.y = int(v);
                else c.z = int(v);
            }
        }
        l = lightOf(mode == BLEND_LUMINOSITY ? above : below);
        c += l - lightOf(uint3(c));
        const int low = min(c.x, min(c.y, c.z)), high = max(c.x, max(c.y, c.z));
        clips = low < 0 || high > int(both);
        room = low < 0 ? l : int(both) - l;
        from_ = low < 0 ? l - low : high - l;
    }
    uint3 r = uint3(0u);
    [loop] for (uint k = 0u; k < 3u; ++k) {
        const uint s = k == 0u ? own.x : k == 1u ? own.y : own.z, b = k == 0u ? in_.x : k == 1u ? in_.y : in_.z;
        uint t = 0u;
        if (mode >= BLEND_HUE) {
            const int v = k == 0u ? c.x : k == 1u ? c.y : c.z;
            const int by = clips ? int(part(uint(abs(v - l)), uint(room), uint(from_))) : abs(v - l);
            t = uint(v < l ? l - by : l + by);
        } else if (mode == BLEND_HARD_LIGHT) {
            const bool dark = 2u * s <= as_;
            const uint x = 2u * mulFixed(dark ? s : as_ - s, dark ? b : ab - b);
            t = dark ? x : both - min(x, both);
        } else {
            const bool dodge = mode == BLEND_COLOR_DODGE;
            const uint by = dodge ? as_ - s : s;
            const uint64_t up = uint64_t(as_) * uint64_t(dodge ? b : ab - b);
            const uint q = mulFixed(as_, up == 0ul ? 0u : up >= uint64_t(by) * uint64_t(ab) ? ab : uint((up + uint64_t(by / 2u)) / uint64_t(max(by, 1u))));
            t = dodge ? q : both - q;
        }
        if (k == 0u) r.x = t;
        else if (k == 1u) r.y = t;
        else r.z = t;
    }
    return r;
}
int lightOf(uint3 c) { return int(uint((uint64_t(c.x) * 5033165ul + uint64_t(c.y) * 9898557ul + uint64_t(c.z) * 1845494ul + (uint64_t(1) << 23)) >> 24)); }

// Without ABOVE no colour of the step passes white (Paints::above), and no blend is one of the further ones: the code for
// it costs every kernel that has it a tenth of its time, so what needs it is drawn by the kernels with DRAWN alone.
uint4 blend<let ABOVE : bool>(uint named, uint4 d, uint4 s) {
    const bool above = ABOVE && BLEND_IS_ABOVE(named);
    const uint mode = above ? named - 32u : named;
    if (mode == BLEND_NORMAL) {
        if (s.w == kOne) return s;
        return min(over(d, s), kOne);  // a group's picture can hold more light than its alpha
    }
    if (mode == BLEND_SCALE) return mulFixed4(d, s.w);
    if (mode == BLEND_PLUS) return uint4(min(d.xyz + s.xyz, kOne), d.w);
    if (mode == BLEND_ATOP) return uint4(min(mulFixed4(s, d.w).xyz + mulFixed4(d, kOne - s.w).xyz, kOne), d.w);
    const uint as_ = s.w, ab = d.w, both = mulFixed(as_, ab);
    uint3 more = uint3(0u);
    const bool adds = ABOVE && mode == BLEND_PLUS_LIGHTER;
    if (ABOVE && BLEND_FURTHER(mode) && mode != BLEND_DIFFERENCE && mode != BLEND_EXCLUSION && !adds) {
        const uint up = above ? ABOVE_BITS : 0u, step_ = above ? 1u << ABOVE_BITS : 0u;  // within a step of its alpha: white
        const uint3 in3 = d.xyz << up, own3 = s.xyz << up;
        more = further(mode, select(in3 + step_ >= ab, uint3(ab), in3), ab, select(own3 + step_ >= as_, uint3(as_), own3), as_);
    }
    uint4 r = uint4(0u);
    // Neither loop nor switch is unrolled, here and where fragments are blended: each copy costs the driver a second.
    [loop] for (uint k = 0u; k < 3u; ++k) {
        uint cs = k == 0u ? s.x : k == 1u ? s.y : s.z, cb = k == 0u ? d.x : k == 1u ? d.y : d.z, rest = 0u;
        const bool split = above && mode != BLEND_MULTIPLY;
        if (split) {  // the formulas are for what lies up to white
            const uint over_ = cs, under = cb;
            const uint even = ~((1u << ABOVE_BITS) - 1u);  // so that what paints nothing leaves the colour below as it is
            cs = min(over_ << ABOVE_BITS, as_ & even), cb = min(under << ABOVE_BITS, ab & even);
            const uint left = under - (cb >> ABOVE_BITS);
            rest = over_ - (cs >> ABOVE_BITS) + (mode == BLEND_SCREEN || adds ? left : mulFixed(left, kOne - as_ + cs));
        }
        const uint in_ = min(cb, ab), own = min(cs, as_), a = mulFixed(cs, ab), b = mulFixed(cb, as_);
        uint t = 0u;
        if (mode == BLEND_SCREEN) t = a + b - min(mulFixed(cs, cb), b);
        else if (mode == BLEND_MULTIPLY) t = mulFixed(above ? cs << ABOVE_BITS : cs, cb);
        else if (mode == BLEND_DARKEN) t = min(a, b);
        else if (mode == BLEND_LIGHTEN) t = max(a, b);
        else if (mode == BLEND_OVERLAY) {
            const bool dark = 2u * in_ <= ab;
            const uint x = 2u * mulFixed(dark ? own : ab - in_, dark ? in_ : as_ - own);
            t = dark ? x : both - min(x, both);
        } else if (ABOVE && mode == BLEND_DIFFERENCE) t = max(a, b) - min(a, b);
        else if (ABOVE && mode == BLEND_EXCLUSION) t = a + b - 2u * mulFixed(cs, cb);
        else if (ABOVE && mode != BLEND_SOFT_LIGHT) t = k == 0u ? more.x : k == 1u ? more.y : more.z;
        else if (ab != 0u) {
            const uint x = ab == kOne ? in_ : uint(((uint64_t(in_) << 24) + uint64_t(ab / 2u)) / uint64_t(ab));
            const uint ax = mulFixed(as_, x);
            if (2u * own <= as_) t = ax - min(mulFixed(as_ - 2u * own, mulFixed(x, kOne - x)), ax);
            else {
                const uint xx = mulFixed(x, x);
                const uint up = x <= kOne / 4u ? 16u * mulFixed(x, xx) + 4u * x - min(12u * xx, 4u * x) : isqrt(uint64_t(x) << 24);
                t = ax + mulFixed(2u * own - as_, up - min(up, x));
            }
            t = mulFixed(t, ab);
        }
        t = adds ? min(cs + cb, kOne) : t + mulFixed(cs, kOne - ab) + mulFixed(cb, kOne - as_);
        if (split) t = ((t + (1u << ABOVE_BITS >> 1)) >> ABOVE_BITS) + rest;
        t = min(t, kOne);
        if (k == 0u) r.x = t;
        else if (k == 1u) r.y = t;
        else r.z = t;
    }
    r.w = adds ? min(as_ + ab, kOne) : as_ + mulFixed(kOne - as_, ab);
    return r;
}

// A shader of the package made the pixel (SHADED_*).
uint4 shadedAt(uint4* places, Row row, uint2 pixel) {
    const uint4 at = places[row.at()];
    const uint2 xy = pixel - uint2(at.z & 0xffffu, at.z >> 16), size = uint2(at.w & 0xffffu, at.w >> 16);
    if (any(xy >= size)) return uint4(0u);
    const uint2 v = ((uint2*)(uint64_t(at.x) | uint64_t(at.y) << 32))[xy.y * size.x + xy.x];
    return fixed4Of(clamp(((layerWide(v) * asfloat(0x37800000u)) * kWhole) * asfloat(row.color), float4(0.0f), float4(1.0f)));
}

// What a row paints a pixel with that lies at `p` for it: any paint, `read`, but a form.
uint4 paintAt<let RARE : bool, let DRAWN : bool, let GROWN : bool>(uint* table, uint4* places, uint64_t* products, Row of, uint read, uint2 pixel, PixelPlace p) {
    uint4 color = of.color;
#ifdef LIGHT
    if (DRAWN && read == PAINT_PICTURE && p.leans) color = pictureLean(places, of, p.at);
    else
#endif
    if (DRAWN && read == PAINT_PICTURE && (of.what() & PICTURE_SHEET) != 0u) color = sheetAt(places, of, p.at);
    else if (read == PAINT_PICTURE) color = pictureAt<RARE, GROWN>(places, of, pixel, p.at.at);
    else if (DRAWN && read == PAINT_FIELD) color = fieldAt(table, places, of, p);
    else if (RARE && read == PAINT_IMAGE) color = imageOn(places + of.at(), asfloat(of.color), p);
    else if (RARE && read == PAINT_LAYER) color = fixed4Of(layerShown(table, products, of, pixel));
    else if (DRAWN && read == PAINT_SHADER) color = shadedAt(places, of, pixel);
    else if (RARE && read == PAINT_VIEW) color = viewAt(table, products, of, p.at.at);
    else if (read != PAINT_SOLID && !(DRAWN && read == PAINT_SOFT)) color = gradientAt<RARE, DRAWN>(table, places, of, p);
    return color;
}
// Under a form's lights may lie another paint: its row, else one of no colour.
Row underOf(uint* table, Row form) {
    uint4* w = (uint4*)(table + (form.at() + FORM_ROW));
    return Row(w[0], w[1]);
}
uint4 softened(uint4 c, uint4 by) { return uint4(mulFixed(c.x, by.x), mulFixed(c.y, by.y), mulFixed(c.z, by.z), mulFixed(c.w, by.w)); }

// The colours of a pixel's parts, each by how much of the pixel it has, of 64: of encoded values as a flat drawing's, or on a plane of light.
struct Parts {
    uint4 sum;
#ifdef LIGHT
    float4 light;
#endif
    [mutating] void add(uint4 c, uint counts) {
#ifdef LIGHT
        if (counts != 64u) {
            light += float(counts) * lightOfFixed(c);
            return;
        }
#endif
        sum += counts * c;
    }
    uint4 mean(bool several) {
#ifdef LIGHT
        if (several) return fixedOfLight(light * (1.0f / 64.0f));
#endif
        return sum >> 6;
    }
};

// A pixel's colour, and into `alpha` with `points` its alphas at the four positions, where it may show a bent drawing at more than one place.
// The paint, or what lies under a form's lights, is read first; then those lights and the soft edge are found, once for each part. The second
// part is found once the first is drawn, so that nothing of it is held meanwhile.
uint4 creasedAt(uint* table, uint4* places, uint64_t* products, Row row, uint* edge, bool soft, bool points, uint2 pixel, inout uint4 alpha) {
    const uint what = row.what(), kind = what & 15u;
    Row of = row;
    bool reads = true;
    if (kind == PAINT_FORM) {
        reads = table[row.at() + FORM_UNDER] != 0u;
        if (reads) of = underOf(table, row);
    }
    uint net, laid;  // the draw's own, and that of what is read
    const PixelPlace on = pixelOn(table, places, row, kind, pixel, (what & PAINT_BENT) != 0u, net);
    PixelPlace under = on;
    laid = net;
    if (kind == PAINT_FORM && reads) under = pixelOn(table, places, of, of.what() & 15u, pixel, (of.what() & PAINT_BENT) != 0u, laid);
    const float fine = LEANS(on) ? asfloat(table[netOf(table, places, row, kind) + PLANE_FINE]) : 1.0f;
    Parts all_;
    all_.sum = uint4(32u);
#ifdef LIGHT
    all_.light = float4(0.0f);
#endif
    uint4 through_ = uint4(32u);
    uint parts = 1u;
    [loop] for (uint part = 0u; part < parts; ++part) {
        RestPart lies = { 0u, float2(0.0f), 64u, uint2(1u), float4(0.0f) };
        if (net != 0u) lies = partIn(table + net, on.on, LEANS(on), part, parts);
        if (reads && SHEET_READ(of.what())) lies.count = uint2(1u);
        uint4 color = row.color;
        if (reads) {
            uint4 sum = uint4(32u), alphas = uint4(32u);
            const uint size = laid != 0u ? lies.count.x * lies.count.y : 1u;
            [loop] for (uint i = 0u; i < size; ++i) {
                uint counts = 64u;
                PixelPlace p = under;
                if (laid != 0u) p = restOn(under, restIn(table + laid, lies, i, counts));
                sum += counts * paintAt<true, true, true>(table, places, products, of, of.what() & 15u, pixel, p);
                if (points) alphas += counts * alphasAt<true>(places, row, pixel, p.at.at);
            }
            color = sum >> 6;
            through_ += lies.counts * (alphas >> 6);
        }
        if (kind == PAINT_FORM || soft) {
            PixelPlace p = on;
            if (net != 0u) p = restOn(on, restBy(table + net, lies.at, lies.l));
            if (kind == PAINT_FORM) color = formAt<0u>(table, places, row, p, color);
            if (soft) color = softened(color, softEdgeAt(table, places, edge, p, fine));
        }
        all_.add(color, lies.counts);
    }
    alpha = through_ >> 6;
    return all_.mean(parts > 1u);
}

// Without RARE for draws that are not PAINT_RARE, without DRAWN for those that are not PAINT_DRAWN, without GROWN for pictures whose blur does
// not grow. With CREASED for the tiles where a pixel may show a bent drawing at more than one place (CREASES_*). `products`: where the step's kept layers are.
Drawn drawnBy<let RARE : bool, let DRAWN : bool, let GROWN : bool, let CREASED : bool>(uint* table, uint4* places, uint64_t* products, Row row, uint2 pixel) {
    Drawn r;
    const uint what = row.what(), kind = what & 15u;
    const bool soft = DRAWN && (what & PAINT_EDGE) != 0u, points = RARE && kind == PAINT_PICTURE && (what & PICTURE_POINTS) != 0u;
    uint* edge = table + row.more();
    if (soft) row.rest[PAINT_MORE - 4] = edge[EDGE_MORE];
    r.color = row.color;
    r.keep = float4(row.keep());
    r.mode = PAINT_BLEND(what);
    uint4 alpha = uint4(0u);
    if (CREASED) r.color = creasedAt(table, places, products, row, edge, soft, points, pixel, alpha);
    else {
        const PixelPlace p = pixelPlace(table, places, row, kind, pixel, DRAWN && (what & PAINT_BENT) != 0u);
        // What lies under a form's lights is read first, at rest or not by itself.
        Row of = row;
        PixelPlace q = p;
        uint read = kind;
        if (DRAWN && kind == PAINT_FORM) {
            read = PAINT_SOLID;
            if (table[row.at() + FORM_UNDER] != 0u) {
                of = underOf(table, row);
                read = of.what() & 15u;
                const bool bent = (of.what() & PAINT_BENT) != 0u;
#ifdef LIGHT
                q = pixelPlace(table, places, of, read, pixel, bent);  // on the plane, but with its own net there or none
#else
                if (!bent) q = pixelPlace(table, places, of, read, pixel, false);
#endif
            }
        }
        r.color = paintAt<RARE, DRAWN, GROWN>(table, places, products, of, read, pixel, q);
        if (DRAWN && kind == PAINT_FORM) r.color = formAt<0u>(table, places, row, p, r.color);
        if (soft) r.color = softened(r.color, softEdgeAt(table, places, edge, p, LEANS(p) ? asfloat(table[netOf(table, places, row, kind) + PLANE_FINE]) : 1.0f));
        if (points) alpha = alphasAt<DRAWN>(places, row, pixel, p.at.at);
    }
    if ((what & PAINT_NOT_PLAIN) != 0u) {
        if (!points) alpha = uint4(r.color.w);
        r.keep = BLEND_KEEPS(r.mode) ? float4(1.0f) : float4(kOne - alpha) * asfloat(0x33800000u);
    }
    return r;
}
#else
struct Row {
    uint4 color;
    uint4 rest;
    float keep() { return asfloat(rest[PAINT_KEEP - 4]); }
    uint entity() { return rest[PAINT_ENTITY - 4]; }
};
uint4 blend<let ABOVE : bool>(uint mode, uint4 d, uint4 s) { return over(d, s); }
Drawn drawnBy<let RARE : bool, let DRAWN : bool, let GROWN : bool, let CREASED : bool>(uint* table, uint4* places, uint64_t* products, Row row, uint2 pixel) { return solidOf(row.color, row.keep(), 0u); }
#endif

// A complex pixel: 64 samples in at most six fragments. Loops over the
// fragments are unrolled and a chosen one is written through a compare, so
// they stay in registers.
static const uint kFragments = 6u;
struct Fragments {
    uint2 mask[kFragments];
    uint4 color[kFragments];

    [mutating] void reset(uint4 base) {
        [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) {
            mask[f] = uint2(0u, 0u);
            color[f] = uint4(0u, 0u, 0u, 0u);
        }
        mask[0] = uint2(0xFFFFFFFFu, 0xFFFFFFFFu);
        color[0] = base;
    }

    [mutating] void opaque(uint2 m, uint4 c) {
        int same = -1, free = -1;
        [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) {
            mask[f] &= ~m;
            const bool used = any2(mask[f]);
            if (used && same < 0 && all(color[f] == c)) same = int(f);
            if (!used && free < 0) free = int(f);
        }
        const bool fresh = same < 0;
        int g = fresh ? free : same;
        if (g < 0) {
            uint best = 0xFFFFFFFFu;
            [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) {
                const uint d = distanceFixed(color[f], c);
                if (d < best) {
                    best = d;
                    g = int(f);
                }
            }
            const uint n = bitsOf(m);
            [ForceUnroll] for (uint f = 0u; f < kFragments; ++f)
                if (int(f) == g) {
                    color[f] = meanFixed(color[f], bitsOf(mask[f]), c, n);
                    mask[f] |= m;
                }
            return;
        }
        [ForceUnroll] for (uint f = 0u; f < kFragments; ++f)
            if (int(f) == g) {
                if (fresh) color[f] = c;
                mask[f] |= m;
            }
    }

    [mutating] void translucent<let ABOVE : bool>(uint2 m, Drawn d) {
        uint taken = 0u;
        [ForceUnroll] for (uint f = 0u; f < kFragments; ++f)
            if (any2(mask[f])) taken |= 1u << f;
        const uint before = taken;
#if PAINTS
        uint4 all_[kFragments];
        [loop] for (uint i = 0u; i < kFragments; ++i) {
            uint4 below = uint4(0u);
            bool met = false;
            [ForceUnroll] for (uint f = 0u; f < kFragments; ++f)
                if (f == i) {
                    below = color[f];
                    met = any2(mask[f] & m);
                }
            if (met) below = blend<ABOVE>(d.mode, below, d.color);
            [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) if (f == i) all_[f] = below;
        }
#endif
        [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) {
            const uint2 inside = mask[f] & m, outside = mask[f] & ~m;
            if (((before >> f) & 1u) == 0u || !any2(inside)) continue;
#if PAINTS
            const uint4 blended = all_[f];
#else
            const uint4 blended = blend<ABOVE>(d.mode, color[f], d.color);
#endif
            if (!any2(outside)) {
                color[f] = blended;
                continue;
            }
            const uint spare = ~taken & ((1u << kFragments) - 1u);
            if (spare != 0u) {
                const uint g = firstbitlow(spare);
                taken |= 1u << g;
                [ForceUnroll] for (uint k = 0u; k < kFragments; ++k)
                    if (k == g) {
                        mask[k] = inside;
                        color[k] = blended;
                    }
                mask[f] = outside;
            } else {
                color[f] = meanFixed(color[f], bitsOf(outside), blended, bitsOf(inside));
            }
        }
    }

    [mutating] void apply<let ABOVE : bool>(uint2 m, Drawn d) {
        if (!any2(m)) return;
        if (d.replaces()) opaque(m, d.color);
        else translucent<ABOVE>(m, d);
    }

#if PAINTS
    [mutating] void applyAll<let ABOVE : bool>(Drawn d) { apply<ABOVE>(uint2(0xFFFFFFFFu, 0xFFFFFFFFu), d); }
#else
    // Every sample.
    [mutating] void applyAll<let ABOVE : bool>(Drawn d) {
        if (d.replaces()) {
            [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) mask[f] = uint2(0u, 0u);
            mask[0] = uint2(0xFFFFFFFFu, 0xFFFFFFFFu);
            color[0] = d.color;
            return;
        }
        [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) color[f] = blend<ABOVE>(d.mode, color[f], d.color);
    }
#endif

    uint4 mean() {
        uint4 sum = uint4(0u, 0u, 0u, 0u);
        [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) sum += bitsOf(mask[f]) * color[f];
        return (sum + 32u) >> 6;
    }
};

// A pixel is the mean of its fragments, of encoded values as in a flat drawing, or with LIGHT of light.
uint4 meanOf(Fragments of) {
#ifdef LIGHT
    float4 sum = float4(0.0f);
    [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) {
        const uint n = bitsOf(of.mask[f]);
        if (n == 64u) return of.color[f];
        if (n != 0u) sum += float(n) * lightOfFixed(of.color[f]);
    }
    return fixedOfLight(sum * (1.0f / 64.0f));
#else
    return of.mean();
#endif
}
