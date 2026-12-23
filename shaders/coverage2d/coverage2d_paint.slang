// N5: what a draw paints a pixel with, and how that meets what lies below; the same bits as coverage2d's paint.cpp,
// whose words these are. `table` is the paint table (paint_layout.h).
//
// The one fetch of a draw's colour is `drawn`. The kernels are built twice: for steps of solid, normal draws alone, as
// they were, and with PAINTS for every other step.
#pragma once
#include "coverage2d_arith.slang"
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/paint_layout.h"

#ifndef PAINTS
#define PAINTS 0
#endif

// A draw at a pixel.
struct Drawn {
    uint4 color;
    float keep;  // what it lets through of a 3D sample it covers
    uint mode;   // BLEND_*
    bool replaces() { return (PAINTS == 0 || mode == BLEND_NORMAL) && color.w == kOne; }
};

// Is the mean of blends the blend of the means (paint.h)? Under any other a tile's pixels are complex from one edge on.
bool linearBlend(uint mode) { return PAINTS == 0 || mode == BLEND_NORMAL || mode == BLEND_SCREEN || mode == BLEND_MULTIPLY; }

#if PAINTS
static const uint BLEND_SCALE = 8u;  // no draw's: the colour below times the alpha (a mask)
static const int64_t kPeriod = int64_t(1) << 30;  // t = 1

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

// The table is read four words at a time, as paint.cpp holds it to be laid out.

struct List {
    uint4* w;
    uint n;
    uint spread;

    uint4 entry(uint i) { return w[LIST_HEADER / 4u + 2u * i]; }  // its first four words
    uint place(uint i) { return entry(i).x; }
    uint4 color(uint i) { return w[LIST_HEADER / 4u + 2u * i + 1u]; }
    uint find(uint q) {
        uint lo = 0u, hi = n - 1u;
        while (lo < hi) {
            const uint mid = (lo + hi + 1u) >> 1;
            if (place(mid) <= q) lo = mid;
            else hi = mid - 1u;
        }
        return lo;
    }
    uint4 at(uint i, uint q) {
        const uint4 e = entry(i);
        const uint per = e.y;
        const uint f = uint((uint64_t((q - e.x) << (per >> 26)) * uint64_t(per & 0x3FFFFFFu)) >> 32);
        const uint4 a = color(i), b = color(min(i + 1u, n - 1u));
        uint4 r;
        [ForceUnroll] for (uint k = 0u; k < 4u; ++k)
            r[k] = uint(((uint64_t(a[k]) << 24) + uint64_t(int64_t(int(b[k] - a[k])) * int64_t(int(f))) + uint64_t(kOne / 2u)) >> 24);
        return r;
    }
    uint64_t whole(uint i, uint k) {
        const uint4 v = w[(LIST_HEADER + n * ENTRY_WORDS + i * ENTRY_SUM_WORDS) / 4u + k / 2u];
        return uint64_t(word64((k & 1u) != 0u ? v.zw : v.xy));
    }
    void add(inout uint64_t to[4], uint q0, uint q1) {
        const uint i = find(q0), j = find(q1);
        const uint4 a = at(i, q0), b = at(j, q1);
        if (i == j) {
            [ForceUnroll] for (uint k = 0u; k < 4u; ++k) to[k] += uint64_t(a[k] + b[k]) * uint64_t(q1 - q0);
            return;
        }
        const uint4 c = color(i + 1u), d = color(j);
        const uint64_t first = uint64_t(place(i + 1u) - q0), last = uint64_t(q1 - place(j));
        [ForceUnroll] for (uint k = 0u; k < 4u; ++k)
            to[k] += uint64_t(a[k] + c[k]) * first + (whole(j, k) - whole(i + 1u, k)) + uint64_t(d[k] + b[k]) * last;
    }
    void add(inout uint64_t to[4], int64_t period, uint f0, uint f1) {
        const bool back = spread == SPREAD_REFLECT && (period & 1l) != 0l;
        add(to, back ? uint(kPeriod) - f1 : f0, back ? uint(kPeriod) - f0 : f1);
    }
    uint4 mean(int64_t t, uint64_t extent) {
        const int64_t a = t - int64_t(extent >> 1), b = a + int64_t(extent);
        const bool pad = spread == SPREAD_PAD;
        if (!pad && (extent >> 34) != 0ul) return w[LIST_MEAN / 4u];
        // One stretch, or the last of a's period and the first of b's.
        const int64_t p0 = pad ? 0l : a >> 30, p1 = pad ? 0l : b >> 30;
        const uint lo = pad ? uint(clamp(a, 0l, kPeriod)) : uint(a & (kPeriod - 1l));
        const uint hi = pad ? uint(clamp(b, 0l, kPeriod)) : uint(b & (kPeriod - 1l));
        uint64_t s[4] = { 0ul, 0ul, 0ul, 0ul };
        const uint shift = (extent >> 36) != 0ul ? 8u : 0u;
        const uint64_t inner = uint64_t(hi - lo);
        const uint stretches = p0 != p1 ? 2u : pad && (inner >> shift) == 0ul ? 0u : 1u;
        [loop] for (uint i = 0u; i < stretches; ++i)
            add(s, i == 0u ? p0 : p1, i == 0u ? lo : 0u, i + 1u == stretches ? hi : uint(kPeriod));
        uint4 r;
        const uint64_t over_ = pad ? max(inner, 1ul) : extent;
        [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
            if (p0 != p1) s[k] += uint64_t(p1 - p0 - 1l) * whole(n - 1u, k);
            r[k] = uint((s[k] + over_) / (2ul * over_));
        }
        if (!pad) return r;
        const uint64_t before = uint64_t(max(min(b, 0l) - a, 0l)) >> shift, after = uint64_t(max(b - max(a, kPeriod), 0l)) >> shift;
        const uint64_t in_ = inner >> shift, all_ = before + in_ + after;
        const uint4 first = color(0u), last = color(n - 1u);
        [ForceUnroll] for (uint k = 0u; k < 4u; ++k)
            r[k] = uint((uint64_t(first[k]) * before + uint64_t(r[k]) * in_ + uint64_t(last[k]) * after + (all_ >> 1)) / all_);
        return r;
    }
};

struct Place {
    uint4* w;
    uint2 pair(uint at) {
        const uint4 v = w[at / 4u];
        return (at & 2u) != 0u ? v.zw : v.xy;
    }
    // a p for p below 2^16
    int64_t times(uint2 a, int64_t p) { return int64_t(uint64_t(a.x) * uint64_t(uint(p)) + (uint64_t(a.y * uint(p)) << 32)); }
    int64_t form(uint at, uint guard, int64_t2 p) {
        return (times(pair(at), p.x) + times(pair(at + 2u), p.y) + word64(pair(at + 4u)) + (int64_t(1) << (guard - 1u))) >> guard;
    }
    bool coordinate(bool radial, int64_t2 p, out int64_t t) {
        const uint flags = w[0].x;
        t = form(PLACE_L, flags & 255u, p);
        if (!radial) return true;
        const int64_t u = form(PLACE_U, 16u, p), v = form(PLACE_V, 16u, p);
        const int64_t square = (flags & PLACE_OUTSIDE) != 0u ? u * u - v * v : u * u + v * v;
        if (square < 0l) return false;
        const int64_t root = int64_t(isqrt(uint64_t(square))) << ((flags >> 8) & 255u);
        t += (flags & PLACE_MINUS) != 0u ? -root : root;
        if ((flags & (PLACE_BELOW | PLACE_ABOVE)) == 0u) return true;
        const int64_t limit = word64(pair(PLACE_LIMIT));
        return !(((flags & PLACE_BELOW) != 0u && t > limit) || ((flags & PLACE_ABOVE) != 0u && t < limit));
    }
    uint64_t extent(int64_t2 p, int64_t t) {
        const int64_t e = word64(pair(PLACE_EXTENT));
        if (e != 0l) return uint64_t(e);
        // From the pixel's right and left, then its lower and upper half.
        uint64_t dx = 0ul, dy = 0ul;
        int64_t a = 0l;
        bool has = false;
        [loop] for (uint i = 0u; i < 4u; ++i) {
            const int64_t d = (i & 1u) == 0u ? 1l : -1l;
            int64_t b;
            const bool had = coordinate(true, p + (i < 2u ? int64_t2(d, 0l) : int64_t2(0l, d)), b);
            if ((i & 1u) == 0u) {
                a = b;
                has = had;
                continue;
            }
            const int64_t r = has && had ? a - b : has ? 2l * (a - t) : had ? 2l * (t - b) : 0l;
            const uint64_t size = uint64_t(r < 0l ? -r : r);
            if (i < 2u) dx = size;
            else dy = size;
        }
        const uint64_t most = max(dx, dy);
        const uint high = uint(most >> 31);  // t changes by less than 2^43 over a pixel
        const uint shift = high == 0u ? 0u : firstbithigh(high) + 1u;
        dx >>= shift;
        dy >>= shift;
        return max(uint64_t(isqrt(dx * dx + dy * dy)) << shift, 1ul);
    }
};

uint4 gradientAt(uint* table, uint4 v, uint what, uint2 pixel) {
    const Place place = { (uint4*)(table + v.x) };
    const List list = { (uint4*)(table + v.y), v.z, PAINT_SPREAD(what) };
    const int64_t2 p = int64_t2(2u * pixel + 1u);
    int64_t t;
    if (!place.coordinate((what & 15u) == PAINT_RADIAL, p, t)) return uint4(0u);
    const int64_t reach = word64(place.pair(PLACE_REACH));
    const bool every = reach > int64_t(list.w[0].y);
    // The entries on either side; past an end of `pad` that end alone.
    uint i, next;
    uint q = 0u;
    int64_t left, right;
    const bool before = list.spread == SPREAD_PAD && t < 0l, after = list.spread == SPREAD_PAD && t >= kPeriod;
    if (before) {
        i = next = 0u;
    } else if (after) {
        i = next = list.n - 1u;
        q = uint(kPeriod);
    } else {
        q = uint(t & (list.spread == SPREAD_REFLECT ? 2l * kPeriod - 1l : kPeriod - 1l));
        if (q > uint(kPeriod)) q = 2u * uint(kPeriod) - q;
        i = list.find(q);
        next = min(i + 1u, list.n - 1u);
    }
    left = every ? 0l : int64_t(list.entry(i).z);
    right = every ? 0l : int64_t(list.entry(next).w);
    left += after ? t - kPeriod : int64_t(q - list.place(i));
    right += before ? -t : int64_t(list.place(next) - q);
    if ((!before && left < reach) || (!after && right < reach)) return list.mean(t, place.extent(p, t));
    return before ? list.color(0u) : list.at(i, q);
}

// Pictures are read in binary32, in the operations and the order of paint.cpp's `spline` and `read`.
float partOf(uint bits23) { return asfloat(bits23 | 0x3F800000u) - 1.0f; }
float2 cellsOf(uint pair) { return float2(partOf((pair & 0xFFFFu) << 7), partOf((pair >> 16) << 7)); }
uint fixedOf(float v) { return (asuint(v + 1.0f) - 0x3F800000u) << 1; }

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
// The mean of the cells that `cellsOfRow(m, c0, c1, c2)` gives.
#define SPLINE(T, W, ROW)                                                                                   \
    T along[3], slope[3];                                                                                   \
    [ForceUnroll] for (uint m = 0u; m < 3u; ++m) {                                                          \
        T c0, c1, c2;                                                                                       \
        ROW                                                                                                 \
        along[m] = (W.p.x * c0 + W.p.y * c1) + W.p.z * c2;                                                  \
        slope[m] = (W.a * c2 - W.e * c0) + (W.e - W.a) * c1;                                                \
    }                                                                                                       \
    T mean = (W.q.x * along[0] + W.q.y * along[1]) + W.q.z * along[2];                                      \
    if (W.cross != 0.0f) mean = mean + W.cross * ((W.b * slope[2] - W.f * slope[0]) + (W.f - W.b) * slope[1]); \
    return mean;

float alphaMean(uint* table, uint4 cells, uint2 at, Weights w) {
    uint word = cells.x + at.y * cells.w + (at.x >> 1);
    const uint odd = (at.x & 1u) << 4;
    SPLINE(float, w,
        const uint64_t four = ((uint64_t(table[word + 1u]) << 32) | uint64_t(table[word])) >> odd;
        const float2 two = cellsOf(uint(four));
        c0 = two.x;
        c1 = two.y;
        c2 = partOf((uint(four >> 32) & 0xFFFFu) << 7);
        word += cells.w;)
}
float4 colourOf(uint* table, uint word) {
    const uint2 c = *(uint2*)(table + word);
    return float4(cellsOf(c.x), cellsOf(c.y));
}
float4 colourMean(uint* table, uint4 cells, uint2 at, Weights w) {
    uint word = cells.x + at.y * cells.w + 2u * at.x;
    SPLINE(float4, w,
        c0 = colourOf(table, word);
        c1 = colourOf(table, word + 2u);
        c2 = colourOf(table, word + 4u);
        word += cells.w;)
}

// From linear light to encoded, premultiplied; what a colour has beyond its alpha is light added to it.
uint codeOf(uint* encode, uint v) {
    const bool fine = v < ENCODE_FINE;
    const uint i = fine ? v >> 2 : ENCODE_FINE / 4u + ((v - ENCODE_FINE) >> 6), part = fine ? v & 3u : v & 63u;
    return encode[i] + (fine ? ((encode[i + 1u] - encode[i]) * part + 2u) >> 2 : ((encode[i + 1u] - encode[i]) * part + 32u) >> 6);
}
uint4 toEncoded(uint* encode, uint4 c) {
    const uint a = c.w, less = max(a >> 9, 1u);
    [loop] for (uint k = 0u; k < 3u; ++k) {
        const uint of = k == 0u ? c.x : k == 1u ? c.y : c.z, in_ = min(of, a), over_ = of - in_;
        uint r = 0u;
        if (in_ != 0u) r = mulFixed(codeOf(encode, min(((in_ << 7) + (a >> 10)) / less, 65536u)), a);
        if (over_ != 0u) r = min(r + codeOf(encode, (over_ + 128u) >> 8), kOne);
        if (k == 0u) c.x = r;
        else if (k == 1u) c.y = r;
        else c.z = r;
    }
    return c;
}

// A kept picture's coordinates at a pixel.
struct Kept {
    uint4 cells;
    int4 turn;
    int64_t2 from;
    float3 spread;
    uint bits;
    __init(uint4* place, uint flags) {
        const uint4 f = place[PICTURE_FROM / 4];
        cells = place[PICTURE_KEPT / 4];
        turn = int4(place[PICTURE_TURN / 4]);
        from = int64_t2(word64(f.xy), word64(f.zw));
        spread = asfloat(place[PICTURE_SPREAD / 4].xyz);
        bits = PICTURE_BITS(flags);
    }
    int64_t2 at(uint2 pixel) {
        return int64_t2(int64_t(turn.x) * int64_t(pixel.x) + (int64_t(turn.z) * int64_t(pixel.y) + from.x),
                        int64_t(turn.y) * int64_t(pixel.x) + (int64_t(turn.w) * int64_t(pixel.y) + from.y));
    }
    // The three outermost cells on each side are 0, so all that lies past them is.
    uint2 cell(int64_t2 at) { return uint2(clamp(int2(int(at.x >> bits), int(at.y >> bits)), int2(0), int2(cells.yz))); }
    Weights weights(int64_t2 at) {
        return Weights(float2(partOf((uint(at.x) << (32u - bits)) >> 9), partOf((uint(at.y) << (32u - bits)) >> 9)), spread);
    }
};
static const float kWhole = 1.0000152587890625f;  // a cell's 65535 to one

// A blurred picture as the draw's paint, whose tint and opacity are in the place.
uint4 pictureAt(uint* table, uint first, uint2 pixel) {
    uint4* place = (uint4*)(table + first);
    const uint4 head = place[0];
    const uint flags = head.x, reads = head.y;
    const float share = asfloat(head.z);
    const bool colour = (flags & PICTURE_COLOUR) != 0u;
    float4 c = float4(0.0f);
    const Kept kept = Kept(place, flags);
    if (share != 0.0f && kept.cells.x != 0u) {
        const uint4 rest = place[PICTURE_STEP / 4];
        int64_t2 at = kept.at(pixel);
        [loop] for (uint k = 0u; k < reads; ++k) {
            const uint2 cell = kept.cell(at);
            const Weights w = kept.weights(at);
            if (colour) c += colourMean(table, kept.cells, cell, w);
            else c.w += alphaMean(table, kept.cells, cell, w);
            at += int64_t2(int64_t(int(rest.x)), int64_t(int(rest.y)));
        }
        if (reads != 1u) c *= asfloat(table[first + PICTURE_PER]);
    }
    if (share != 1.0f) {
        const uint4 narrow = place[PICTURE_NARROW / 4];
        const uint2 at = pixel - place[PICTURE_STEP / 4].zw;
        const bool inside = at.x < narrow.y && at.y < narrow.z;
        float4 own = float4(0.0f);
        if (inside && colour) own = colourOf(table, narrow.x + at.y * narrow.w + 2u * at.x);
        if (inside && !colour) own.w = partOf(((table[narrow.x + at.y * narrow.w + (at.x >> 1)] >> ((at.x & 1u) << 4)) & 0xFFFFu) << 7);
        c = share == 0.0f ? own : share * c + (1.0f - share) * own;
    }
    const float4 tint = asfloat(place[PICTURE_TINT / 4]);
    if (!colour) {
        const float alpha = clamp(c.w * kWhole, 0.0f, 1.0f);
        c = float4((flags & PICTURE_INVERSE) != 0u ? 1.0f - alpha : alpha);
    } else {
        c = clamp(c * kWhole, float4(0.0f), float4(1.0f));
        if ((flags & PICTURE_LINEAR) != 0u) {
            const uint4 e = toEncoded(table + head.w, uint4(fixedOf(c.x), fixedOf(c.y), fixedOf(c.z), fixedOf(c.w)));
            return mulFixed4(e, fixedOf(tint.w));  // it is not tinted
        }
    }
    c = c * tint;
    return uint4(fixedOf(c.x), fixedOf(c.y), fixedOf(c.z), fixedOf(c.w));
}

#include "coverage2d_image.slang"

uint4 blend(uint mode, uint4 d, uint4 s) {
    if (mode == BLEND_NORMAL) {
        if (s.w == kOne) return s;
        return min(over(d, s), kOne);  // a group's picture can hold more light than its alpha
    }
    if (mode == BLEND_SCALE) return mulFixed4(d, s.w);
    if (mode == BLEND_PLUS) return uint4(min(d.xyz + s.xyz, kOne), d.w);
    const uint as_ = s.w, ab = d.w, both = mulFixed(as_, ab);
    uint4 r = uint4(0u);
    // Neither loop nor switch is unrolled, here and where fragments are blended: each copy costs the driver a second.
    [loop] for (uint k = 0u; k < 3u; ++k) {
        const uint cs = k == 0u ? s.x : k == 1u ? s.y : s.z, cb = k == 0u ? d.x : k == 1u ? d.y : d.z;
        const uint in_ = min(cb, ab), own = min(cs, as_), a = mulFixed(cs, ab), b = mulFixed(cb, as_);
        uint t = 0u;
        if (mode == BLEND_SCREEN) t = a + b - min(mulFixed(cs, cb), b);
        else if (mode == BLEND_MULTIPLY) t = mulFixed(cs, cb);
        else if (mode == BLEND_DARKEN) t = min(a, b);
        else if (mode == BLEND_LIGHTEN) t = max(a, b);
        else if (mode == BLEND_OVERLAY) {
            const bool dark = 2u * in_ <= ab;
            const uint x = 2u * mulFixed(dark ? own : ab - in_, dark ? in_ : as_ - own);
            t = dark ? x : both - min(x, both);
        } else if (ab != 0u) {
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
        t = min(t + mulFixed(cs, kOne - ab) + mulFixed(cb, kOne - as_), kOne);
        if (k == 0u) r.x = t;
        else if (k == 1u) r.y = t;
        else r.z = t;
    }
    r.w = as_ + mulFixed(kOne - as_, ab);
    return r;
}

// `v` and `what`: the draw's own words of its row; `keep` holds for a solid, normal draw.
Drawn drawn(uint* table, uint4 v, float keep, uint what, uint2 pixel) {
    Drawn r;
    r.color = v;
    r.keep = keep;
    r.mode = PAINT_BLEND(what);
    if ((what & 15u) != PAINT_SOLID) {
        if ((what & 15u) == PAINT_PICTURE) r.color = pictureAt(table, v.x, pixel);
        else if ((what & 15u) == PAINT_IMAGE) r.color = imageAt(table, v.x, pixel);
        else r.color = gradientAt(table, v, what, pixel);
        if (v.w != kOne) r.color = mulFixed4(r.color, v.w);
    }
    if ((what & 255u) != 0u) r.keep = r.mode == BLEND_PLUS ? 1.0f : float(kOne - r.color.w) * asfloat(0x33800000u);
    return r;
}

// kAcross by kDown pixels of a tile, which one lane draws: what they share, nearly all that is read, is read once. A
// kernel that has other work for its lanes gains nothing by it (the front passes' tiles, measured).
static const uint kAcross = 4, kDown = 1, kBlock = kAcross * kDown;
uint2 inBlock(uint k) { return uint2(k % kAcross, k / kAcross); }
uint2 blockAt(uint lane) { return uint2(lane % (16u / kAcross) * kAcross, lane / (16u / kAcross) * kDown); }

struct Block {
    uint4 color[kBlock];
    // The colours of a draw (`drawn`) in the block whose first pixel is `origin`, where `met` has a pixel's bit.
    static Block of(uint* table, uint4 v, uint what, uint2 origin, uint met) {
        Block s;
        [ForceUnroll] for (uint k = 0u; k < kBlock; ++k) s.color[k] = v;
        const uint kind = what & 15u;
        if (kind == PAINT_SOLID) return s;
        uint4* place = (uint4*)(table + v.x);
        const uint4 head = kind == PAINT_PICTURE ? place[0] : uint4(0u);
        if (kind == PAINT_PICTURE && (head.x & PICTURE_COLOUR) == 0u && head.y == 1u && head.z == 0x3F800000u) {
            // An alpha that is read once: nearly all pictures.
            const Kept kept = Kept(place, head.x);
            const float4 tint = asfloat(place[PICTURE_TINT / 4]);
            const bool inverse = (head.x & PICTURE_INVERSE) != 0u;
            [ForceUnroll] for (uint k = 0u; k < kBlock; ++k) {
                const int64_t2 at = kept.at(origin + inBlock(k));
                float alpha = clamp(alphaMean(table, kept.cells, kept.cell(at), kept.weights(at)) * kWhole, 0.0f, 1.0f);
                if (inverse) alpha = 1.0f - alpha;
                const float4 c = alpha * tint;
                s.color[k] = uint4(fixedOf(c.x), fixedOf(c.y), fixedOf(c.z), fixedOf(c.w));
            }
            return s;
        }
        [loop] for (uint i = 0u; i < kBlock; ++i) {
            if (((met >> i) & 1u) == 0u) continue;
            const uint4 one = drawn(table, v, 1.0f, what & 0xFFFFFF0Fu, origin + inBlock(i)).color;
            [ForceUnroll] for (uint k = 0u; k < kBlock; ++k) if (k == i) s.color[k] = one;
        }
        return s;
    }
    // Lays the draw's colours over these.
    [mutating] void lay(uint mode, Block s, uint met) {
        if (mode == BLEND_NORMAL) {
            [ForceUnroll] for (uint k = 0u; k < kBlock; ++k)
                if (((met >> k) & 1u) != 0u) color[k] = s.color[k].w == kOne ? s.color[k] : min(over(color[k], s.color[k]), kOne);
            return;
        }
        [loop] for (uint i = 0u; i < kBlock; ++i) {
            if (((met >> i) & 1u) == 0u) continue;
            uint4 below = uint4(0u), own = uint4(0u);
            [ForceUnroll] for (uint k = 0u; k < kBlock; ++k) if (k == i) {
                below = color[k];
                own = s.color[k];
            }
            below = blend(mode, below, own);
            [ForceUnroll] for (uint k = 0u; k < kBlock; ++k) if (k == i) color[k] = below;
        }
    }
    // What the draw lets through of a 3D sample (`drawn`'s keep, where `keep` holds for a solid, normal draw).
    float through(uint k, uint what, float keep) {
        return (what & 255u) == 0u ? keep : PAINT_BLEND(what) == BLEND_PLUS ? 1.0f : float(kOne - color[k].w) * asfloat(0x33800000u);
    }
};
#else
uint4 blend(uint mode, uint4 d, uint4 s) { return over(d, s); }
Drawn drawn(uint* table, uint4 v, float keep, uint what, uint2 pixel) {
    const Drawn r = { v, keep, BLEND_NORMAL };
    return r;
}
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

    [mutating] void translucent(uint2 m, Drawn d) {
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
            if (met) below = blend(d.mode, below, d.color);
            [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) if (f == i) all_[f] = below;
        }
#endif
        [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) {
            const uint2 inside = mask[f] & m, outside = mask[f] & ~m;
            if (((before >> f) & 1u) == 0u || !any2(inside)) continue;
#if PAINTS
            const uint4 blended = all_[f];
#else
            const uint4 blended = blend(d.mode, color[f], d.color);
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

    [mutating] void apply(uint2 m, Drawn d) {
        if (!any2(m)) return;
        if (d.replaces()) opaque(m, d.color);
        else translucent(m, d);
    }

#if PAINTS
    [mutating] void applyAll(Drawn d) { apply(uint2(0xFFFFFFFFu, 0xFFFFFFFFu), d); }
#else
    // Every sample.
    [mutating] void applyAll(Drawn d) {
        if (d.replaces()) {
            [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) mask[f] = uint2(0u, 0u);
            mask[0] = uint2(0xFFFFFFFFu, 0xFFFFFFFFu);
            color[0] = d.color;
            return;
        }
        [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) color[f] = blend(d.mode, color[f], d.color);
    }
#endif

    uint4 mean() {
        uint4 sum = uint4(0u, 0u, 0u, 0u);
        [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) sum += bitsOf(mask[f]) * color[f];
        return (sum + 32u) >> 6;
    }
};
