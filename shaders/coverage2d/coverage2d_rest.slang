// N5: where a pixel lies on the drawing at rest, through a net of triangles (paint_layout.h): the same bits as coverage2d's
// rest.cpp. `coverage2d_paint.slang` includes it, after `Row`.
#pragma once
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/sample_layout.h"

struct RestPlace {
    float2 at;    // the pixel's number there, or the pixel's own
    float4 turn;  // what it gains by a pixel along x, then along y
};

// The word of a bent paint's net.
uint netOf(uint* table, uint4* places, Row row, uint kind) {
    if (kind == PAINT_FIELD) return places[row.more() + FIELD_NET / 4][FIELD_NET % 4];
    if (kind == PAINT_FORM) return table[row.at() + FORM_NET];
    return kind == PAINT_PICTURE || kind == PAINT_IMAGE || kind == PAINT_SOFT ? row.more() : table[row.more() + PLACE_NET];
}

// The square of how far a place is from the stretch that goes from 0 to `e`.
float offStretch(float2 q, float2 e) {
    const float s = clamp((q.x * e.x + q.y * e.y) * inverse((e.x * e.x + e.y * e.y) + asfloat(0x21800000u)), 0.0f, 1.0f);
    const float2 d = q - s * e;
    return d.x * d.x + d.y * d.y;
}

float2 placeIn(float4 b, float4 c, float l1, float l2) { return clamp((b.zw + l1 * c.xy) + l2 * c.zw, float2(-NET_FAR), float2(NET_FAR)); }

// A triangle of a net at a pixel: its words, and the pixel's shares in it.
struct InNet {
    uint at;
    float4 a, b;
    float l1, l2;
    __init(uint4* triangles, uint name, float2 p) {
        at = (TRIANGLE_WORDS / 4u) * name;
        a = asfloat(triangles[at]);
        b = asfloat(triangles[at + 1u]);
        l1 = (a.x * p.x + a.y * p.y) + a.z;
        l2 = (a.w * p.x + b.x * p.y) + b.y;
    }
    float det() { return a.x * b.x - a.y * a.w; }
};

// What a pixel shows of one of two parts of a drawing that lie over one another in it.
struct Side {
    InNet in_;           // of its triangles the one that most samples see,
    float2 place;        // the place at rest of the pixel's centre by that,
    uint samples, most;  // how many see any of them, and this one,
    int2 sum;            // and the sum of their places
    float off(float2 p) {
        const float2 d = p - place;
        return d.x * d.x + d.y * d.y;
    }
    [mutating] void take(InNet i, float2 p, uint own, int2 places) {
        if (own > most) {
            most = own;
            in_ = i;
            place = p;
        }
        samples += own;
        sum += places;
    }
    InNet middle() {
        const float2 o = float2(sum) * (inverse(float(samples)) * asfloat(0x3C000000u));
        InNet i = in_;
        i.l1 = (i.l1 + i.a.x * o.x) + i.a.y * o.y;
        i.l2 = (i.l2 + i.a.w * o.x) + i.b.x * o.y;
        return i;
    }
};

// What a pixel shows of a part of the drawing: `at` its triangle, `l` its place by the shares there, and how much it counts, of 64. Where the
// drawing is squeezed it is read at `count.x` by `count.y` places, `steps` apart: along the way it is squeezed most, and across.
struct RestPart {
    uint at;
    float2 l;
    uint counts;
    uint2 count;
    float4 steps;
    // A pixel goes over more of a squeezed drawing than one place stands for: over so many as the gain by a pixel is, side by side. Of a part
    // that has less of the pixel, less.
    [mutating] void spread(uint4* triangles) {
        const float4 a = asfloat(triangles[at]), b = asfloat(triangles[at + 1u]), c = asfloat(triangles[at + 2u]);
        const float xx = a.x * c.x + a.w * c.z, xy = a.x * c.y + a.w * c.w, yx = a.y * c.x + b.x * c.z, yy = a.y * c.y + b.x * c.w;
        const float aa = xx * xx + xy * xy, bb = xx * yx + xy * yy, cc = yx * yx + yy * yy;
        const float half_ = 0.5f * (aa - cc), square = half_ * half_ + bb * bb, root = square * inverseRoot(square + asfloat(0x21800000u));
        const float most = 0.5f * (aa + cc) + root, gain = most * inverseRoot(most + asfloat(0x21800000u));
        if (gain <= NET_SQUEEZED) return;
        const float less = abs(xx * yy - xy * yx) * inverse(gain), wide = float(counts) * asfloat(0x3C800000u);
        count.x = min(uint(clamp(ceil(gain * wide - (NET_SQUEEZED - 1.0f)), 1.0f, float(NET_ALONG))), counts);
        count.y = uint(clamp(ceil(less * wide - (NET_SQUEEZED - 1.0f)), 1.0f, float(NET_ACROSS)));
        if (count.x * count.y > counts) count.y = 1u;
        float2 d = half_ >= 0.0f ? float2(half_ + root, bb) : float2(bb, root - half_);
        if (!(d.x * d.x + d.y * d.y > asfloat(0x2B800000u))) d = float2(1.0f, 0.0f);  // squeezed alike every way
        const float per = wide * inverseRoot(d.x * d.x + d.y * d.y), one = per * inverse(float(count.x)), other = per * inverse(float(count.y));
        steps = float4(d.x * one, d.y * one, -(d.y * other), d.x * other);
    }
};

RestPart partOf(InNet i, uint counts) {
    RestPart r = { i.at, float2(i.l1, i.l2), counts, uint2(1u), float4(0.0f) };
    return r;
}

// Where a pixel's paint is read: in one part of the drawing, or, where that has folded over itself, in two, the one on top first.
struct RestPlaces {
    RestPart first, second;
    bool shared;
    uint size() { return first.count.x * first.count.y + (shared ? second.count.x * second.count.y : 0u); }
};

RestPlaces placesIn(uint* net, uint2 pixel) {
    const uint4 head = ((uint4*)net)[0], next = ((uint4*)net)[1];
    const int2 cell = clamp((int2(pixel) - int2(head.xy)) >> int(next[NET_SHIFT % 4]), int2(0), int2(head.zw) - 1);
    const uint2 list = *(uint2*)(net + (NET_HEADER + 2u * (uint(cell.y) * head[NET_COLUMNS] + uint(cell.x))));
    uint* names = net + (next[NET_LIST % 4] + list.x);
    uint4* triangles = (uint4*)(net + next[NET_TRIANGLES % 4]);
    const float2 p = float2(pixel);
    const uint count = list.y & NET_COUNT, folds = next[NET_FOLDED % 4] & NET_FOLDS;
    RestPlaces r = {};
    // The last that holds the pixel's centre, or the one it is least outside of.
    InNet best = InNet(triangles, names[count - 1u], p);
    float most = -1.0e30f;
    uint k = count;
    [loop] while (k != 0u && most < -NET_SLACK) {
        --k;
        const InNet i = InNet(triangles, names[k], p);
        const float least = min(min(i.l1, i.l2), (1.0f - i.l1) - i.l2);
        if (least > most) {
            most = least;
            best = i;
        }
    }
    // Where limbs lie over one another, a pixel is that one's which lies on top only as far as this goes on in it: so many of its samples see
    // the one, and so many the next. A sample is of the last triangle that holds it. One of what has folded over, the other side of a cloth,
    // counts only where nothing else shows, for an outline ends there.
    if ((list.y & NET_LAPS) != 0u) {
        Side one, two;
        one.in_ = two.in_ = best;
        one.place = two.place = float2(0.0f);
        one.samples = one.most = two.samples = two.most = 0u;
        one.sum = two.sum = int2(0);
        const float apart = folds != 0u ? NET_CREASE : NET_ANOTHER;
        [loop] for (uint backs = 0u; backs < 2u && one.samples == 0u; ++backs) {
            uint2 left = uint2(0xFFFFFFFFu);
            k = count;
            [loop] while (k != 0u && any(left != 0u)) {
                --k;
                const InNet i = InNet(triangles, names[k], p);
                const float w1 = 0.5f * (abs(i.a.x) + abs(i.a.y)), w2 = 0.5f * (abs(i.a.w) + abs(i.b.x));  // how far shares go in a pixel
                const float l0 = (1.0f - i.l1) - i.l2, w0 = w1 + w2;
                if (min(min(i.l1 + w1, i.l2 + w2), l0 + w0) < -NET_SLACK) continue;
                uint own = 0u;
                int2 sum = int2(0);
                if (all(left == 0xFFFFFFFFu) && min(min(i.l1 - w1, i.l2 - w2), l0 - w0) >= 0.0f) {  // all of the pixel sees this one
                    own = 64u;
                    left = uint2(0u);
                }
                [loop] for (uint s = 0u; s < 64u && own < 64u; ++s) {
                    const int2 at = int2(kG2SampleX[s], kG2SampleY[s]) - 64;
                    const float2 o = float2(at) * asfloat(0x3C000000u);
                    const float a = (i.l1 + i.a.x * o.x) + i.a.y * o.y, b = (i.l2 + i.a.w * o.x) + i.b.x * o.y;
                    const uint bit = 1u << (s & 31u);
                    if ((left[s >> 5] & bit) == 0u || min(min(a, b), (1.0f - a) - b) < -NET_SLACK) continue;
                    left[s >> 5] ^= bit;
                    ++own;
                    sum += at;
                }
                const bool over = folds != 0u && (i.det() < 0.0f) == (folds == NET_FOLDS_BACK);
                if (own == 0u || over != (backs != 0u)) continue;
                const float2 place = placeIn(i.b, asfloat(triangles[i.at + 2u]), i.l1, i.l2);
                // A third part goes with the nearer of the two.
                const float first = one.samples != 0u ? one.off(place) : 0.0f, next_ = two.samples != 0u ? two.off(place) : 0.0f;
                if (first <= apart * apart || (two.samples != 0u && first <= next_)) one.take(i, place, own, sum);
                else two.take(i, place, own, sum);
            }
        }
        if (two.samples != 0u) {
            // Each is read in the middle of what is seen of it: past its border may lie the soft edge of a painting.
            const uint all_ = one.samples + two.samples, part = (64u * one.samples + all_ / 2u) / all_;
            best = one.middle();
            r.second = partOf(two.middle(), 64u - part);
            r.first.counts = part;
            r.shared = true;
            most = 0.0f;
        } else if (one.samples != 0u && most >= -NET_SLACK) {  // its centre may be seen by what doesn't count
            if (one.off(placeIn(best.b, asfloat(triangles[best.at + 2u]), best.l1, best.l2)) > apart * apart) best = one.in_;
        }
    }
    // A border's pixels may lie beside all: theirs is the place in the last triangle that is within NET_BESIDE of them, or in the
    // nearest. By its shares it would be a large one, though of another limb, or what has folded over.
    if (most < -NET_SLACK && count > 1u) {
        float near_ = 1.0e38f;
        k = count;
        [loop] while (k != 0u) {
            --k;
            const InNet i = InNet(triangles, names[k], p);
            const float det = i.det(), by = inverse(abs(det)), per = det < 0.0f ? -by : by;
            const float2 e = float2(i.b.x * per, -(i.a.w * per)), f = float2(-(i.a.y * per), i.a.x * per);  // its sides from the first corner
            const float2 q = i.l1 * e + i.l2 * f;
            const float beside = min(min(offStretch(q, e), offStretch(q, f)), offStretch(q - e, f - e));
            const bool over = folds != 0u && (det < 0.0f) == (folds == NET_FOLDS_BACK);
            const float off = max(beside - NET_BESIDE * NET_BESIDE, 0.0f) + (over ? 1.0f : 0.0f);
            if (off < near_) {
                near_ = off;
                best = i;
            }
        }
    }
    r.first = partOf(best, r.shared ? r.first.counts : 64u);
    if ((list.y & NET_SQUEEZES) != 0u) {
        r.first.spread(triangles);
        if (r.shared) r.second.spread(triangles);
    }
    return r;
}

// The i-th of a pixel's places, and how much it counts, of 64.
RestPlace restAt(uint* net, RestPlaces places, uint i, out uint counts) {
    const uint4 next = ((uint4*)net)[1];
    uint4* triangles = (uint4*)(net + next[NET_TRIANGLES % 4]);
    RestPart p = places.first;
    const uint before = p.count.x * p.count.y;
    if (i >= before) {
        p = places.second;
        i -= before;
    }
    const uint all_ = p.count.x * p.count.y;
    counts = (p.counts * (i + 1u)) / all_ - (p.counts * i) / all_;
    const float4 a = asfloat(triangles[p.at]), b = asfloat(triangles[p.at + 1u]), c = asfloat(triangles[p.at + 2u]);
    if (all_ > 1u) {
        const float u = float(i % p.count.x) - 0.5f * float(p.count.x - 1u), v = float(i / p.count.x) - 0.5f * float(p.count.y - 1u);
        const float2 o = u * p.steps.xy + v * p.steps.zw;
        p.l = float2((p.l.x + a.x * o.x) + a.y * o.y, (p.l.y + a.w * o.x) + b.x * o.y);
    }
    RestPlace r;
    r.at = placeIn(b, c, p.l.x, p.l.y);
    r.turn = float4(a.x * c.xy + a.w * c.zw, a.y * c.xy + b.x * c.zw);
    if ((next[NET_FOLDED % 4] & NET_SMOOTH) != 0u) {
        uint4* turns = (uint4*)net + (next[NET_TRIANGLES % 4] / 4u - (p.at + 3u));
        const float s1 = clamp(p.l.x, 0.0f, 1.0f), s2 = clamp(p.l.y, 0.0f, 1.0f - s1), s0 = (1.0f - s1) - s2;
        r.turn = (s0 * asfloat(turns[0]) + s1 * asfloat(turns[1])) + s2 * asfloat(turns[2]);
    }
    return r;
}

// The places of a paint's pixel, one after another: at rest if it is bent, or its own.
struct PaintPlaces {
    uint* net;
    RestPlaces rest;
    bool bent;
    uint size;
    __init(uint* table, uint4* places, Row row, uint2 pixel) {
        bent = (row.what() & PAINT_BENT) != 0u;
        net = table;
        rest = {};
        size = 1u;
        if (bent) {
            net = table + netOf(table, places, row, row.what() & 15u);
            rest = placesIn(net, pixel);
            size = rest.size();
        }
    }
    RestPlace at(uint2 pixel, uint i, out uint counts) {
        counts = 64u;
        if (bent) return restAt(net, rest, i, counts);
        RestPlace r = { float2(pixel), float4(1.0f, 0.0f, 0.0f, 1.0f) };
        return r;
    }
};
