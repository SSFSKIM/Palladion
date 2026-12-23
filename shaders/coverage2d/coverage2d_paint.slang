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

// The cells of a picture: the first one's word, the width, the height, words a row.
struct Cells {
    uint* table;
    uint4 at;
    bool colour;

    uint4 cell(int x, int y) {  // one past the edge is nothing; an alpha alone is in w
        if (uint(x) >= at.y || uint(y) >= at.z) return uint4(0u);
        uint* row = table + at.x + uint(y) * at.w;
        if (colour) {
            const uint2 c = *(uint2*)(row + 2u * uint(x));
            return uint4(c.x & 0xFFFFu, c.x >> 16, c.y & 0xFFFFu, c.y >> 16);
        }
        return uint4(0u, 0u, 0u, (row[uint(x) >> 1] >> ((uint(x) & 1u) << 4)) & 0xFFFFu);
    }
    // paint.cpp's `spline`.
    uint4 spline(int64_t u, int64_t v, int3 spread) {
        const int64_t x = (u >> 32) - 1l, y = (v >> 32) - 1l;
        if (x <= -3l || y <= -3l || x >= int64_t(at.y) || y >= int64_t(at.z)) return uint4(0u);
        const uint a = uint(u >> 17) & 32767u, b = 32768u - a, e = uint(v >> 17) & 32767u, f = 32768u - e;
        const uint p0 = (b * b + 32768u) >> 16, p2 = (a * a + 32768u) >> 16, p1 = 32768u - p0 - p2;
        const int h0 = int((((f * f + 32768u) >> 16) + 1u) >> 1), h2 = int((((e * e + 32768u) >> 16) + 1u) >> 1);
        int4 along[3], slope[3];
        int4 sum = int4(0);
        [ForceUnroll] for (int m = 0; m < 3; ++m) {
            const uint4 c0 = cell(int(x), int(y) + m), c1 = cell(int(x) + 1, int(y) + m), c2 = cell(int(x) + 2, int(y) + m);
            along[m] = int4((p0 * c0 + p1 * c1 + p2 * c2 + 16384u) >> 15);
            slope[m] = (-int(b) * int4(c0 - c1) + int(a) * int4(c2 - c1) + 16384) >> 15;
            sum += (m == 0 ? h0 : m == 1 ? 16384 - h0 - h2 : h2) * (along[m] + ((spread.x * int4(c0 - 2u * c1 + c2) + 8192) >> 14));
        }
        const int4 across = ((-int(f) >> 1) * (slope[0] - slope[1]) + (int(e) >> 1) * (slope[2] - slope[1]) + 8192) >> 14;
        sum += spread.y * (along[0] - 2 * along[1] + along[2]) + spread.z * across;
        const uint4 r = uint4(max(sum, 0));
        return min((r + (r >> 16) + 32u) >> 6, kOne);
    }
};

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

// A blurred picture as the draw's paint, whose tint and opacity are in the place.
uint4 pictureAt(uint* table, uint first, uint2 pixel) {
    const Place place = { (uint4*)(table + first) };
    const uint4 head = place.w[0];
    const uint flags = head.x, share = head.z;
    const bool colour = (flags & PICTURE_COLOUR) != 0u;
    uint4 kept = uint4(0u), narrow = uint4(0u);
    const Cells wide = { table, place.w[PICTURE_KEPT / 4u], colour }, own = { table, place.w[PICTURE_NARROW / 4u], colour };
    if (share != 0u && wide.at.x != 0u) {
        const int64_t2 p = int64_t2(2u * pixel + 1u);
        const uint reads = head.y;
        const int64_t du = word64(place.pair(PICTURE_STEP)), dv = word64(place.pair(PICTURE_STEP + 2));
        int64_t u = place.times(place.pair(PICTURE_U), p.x) + place.times(place.pair(PICTURE_U + 2), p.y) + word64(place.pair(PICTURE_U + 4)) - ((du * int64_t(reads - 1u)) >> 1);
        int64_t v = place.times(place.pair(PICTURE_V), p.x) + place.times(place.pair(PICTURE_V + 2), p.y) + word64(place.pair(PICTURE_V + 4)) - ((dv * int64_t(reads - 1u)) >> 1);
        const int3 spread = int3(place.w[PICTURE_SPREAD / 4u].xyz);
        [loop] for (uint k = 0u; k < reads; ++k) {
            kept += wide.spline(u, v, spread);
            u += du;
            v += dv;
        }
        if (reads > 1u) kept = (kept + reads / 2u) / reads;
    }
    if (share < kOne && own.at.x != 0u) {
        const int2 at = int2(pixel) - int2(place.pair(PICTURE_CORNER));
        const uint4 c = own.cell(at.x, at.y);
        narrow = (c << 8) + (c >> 8) + (c >> 15);
    }
    uint4 c = share == kOne ? kept : share == 0u ? narrow : mulFixed4(kept, share) + mulFixed4(narrow, kOne - share);
    if ((flags & PICTURE_LINEAR) != 0u) c = toEncoded(table + head.w, c);
    if ((flags & PICTURE_INVERSE) != 0u) c.w = kOne - c.w;
    if (!colour) c = uint4(c.w);
    const uint4 tint = place.w[PICTURE_TINT / 4u];
    return uint4(mulFixed(c.x, tint.x), mulFixed(c.y, tint.y), mulFixed(c.z, tint.z), mulFixed(c.w, tint.w));
}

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
        else r.color = gradientAt(table, v, what, pixel);
        if (v.w != kOne) r.color = mulFixed4(r.color, v.w);
    }
    if ((what & 255u) != 0u) r.keep = r.mode == BLEND_PLUS ? 1.0f : float(kOne - r.color.w) * asfloat(0x33800000u);
    return r;
}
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
