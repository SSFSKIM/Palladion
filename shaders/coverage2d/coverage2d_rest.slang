// N5: where a pixel lies on the drawing at rest, through a net of triangles (paint_layout.h): the same bits as coverage2d's
// rest.cpp. `coverage2d_paint.slang` includes it, after `Row`.
#pragma once
#include "../../cpp/render/coverage2d/include/palladion/render/coverage2d/sample_layout.h"

struct RestPlace {
    float2 at;    // the pixel's number there, or the pixel's own
    float4 turn;  // what it gains by a pixel along x, then along y
};

// Where a pixel lies: in the frame that the draw is laid out in, which is the output's or on a plane; and in its paint,
// through its own net. `bent`: what that net alone gives.
struct PixelPlace {
    RestPlace at;
    float4 bent;
    RestPlace on;
    bool leans;
};
// What a pixel gains through two maps, one after the other.
float4 through(float4 first, float4 then) { return float4(then.xy * first.x + then.zw * first.y, then.xy * first.z + then.zw * first.w); }
// A pixel's parallelogram as an ellipse of the same spread: its longer side and the way along it, and its shorter.
struct Ellipse { float most, least; float2 way; };
Ellipse ellipseOf(float4 m) {
    const float a = m.x * m.x + m.z * m.z, b = m.x * m.y + m.z * m.w, c = m.y * m.y + m.w * m.w, d = 0.5f * (a - c);
    const float h = lengthOf(float2(d, b)), square = (0.5f * (a + c) + h) + asfloat(0x21800000u);  // 2^-60
    Ellipse e;
    e.most = rootOf(square);
    e.least = abs(m.x * m.w - m.y * m.z) * inverse(e.most);
    const float2 w = d >= 0.0f ? float2(h + d, b) : float2(b, h - d);
    e.way = w * inverseRoot((w.x * w.x + w.y * w.y) + asfloat(0x21800000u));
    return e;
}

// The word of a bent paint's net.
uint netOf(uint* table, uint4* places, Row row, uint kind) {
    if (kind == PAINT_FIELD) return places[row.more() + FIELD_NET / 4][FIELD_NET % 4];
    if (kind == PAINT_FORM) return table[row.at() + FORM_NET];
    return kind == PAINT_PICTURE || kind == PAINT_IMAGE || kind == PAINT_SOFT ? row.more() : table[row.more() + PLACE_NET];
}

float2 heldAt(float2 v) { return clamp(v, float2(-2.0f * NET_FAR), float2(2.0f * NET_FAR)); }
RestPlace planeAt(uint* net, float2 p) {
    const float4 q = asfloat(((uint4*)net)[PLANE_Q / 4]);
    const float3 u = asfloat(((uint4*)net)[PLANE_U / 4].xyz), v = asfloat(((uint4*)net)[PLANE_V / 4].xyz);
    const float per = inverse(max((q.x * p.x + q.y * p.y) + q.z, q.w));
    RestPlace r;
    r.at = heldAt(float2((u.x * p.x + u.y * p.y) + u.z, (v.x * p.x + v.y * p.y) + v.z) * per);
    r.turn = float4(heldAt((float2(u.x, v.x) - r.at * q.x) * per), heldAt((float2(u.y, v.y) - r.at * q.y) * per));
    return r;
}

// The square of how far a place is from the stretch that goes from 0 to `e`.
float offStretch(float2 q, float2 e) {
    const float s = clamp((q.x * e.x + q.y * e.y) * inverse((e.x * e.x + e.y * e.y) + asfloat(0x21800000u)), 0.0f, 1.0f);
    const float2 d = q - s * e;
    return d.x * d.x + d.y * d.y;
}

float2 placeIn(float4 b, float4 c, float l1, float l2) { return clamp((b.zw + l1 * c.xy) + l2 * c.zw, float2(-NET_FAR), float2(NET_FAR)); }

// A triangle of a net at a pixel: its words, the pixel's shares in it, and what each share gains by a pixel along x, then along y.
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
    float least() { return min(min(l1, l2), (1.0f - l1) - l2); }
    // `on`: of a pixel on a plane, where a net's pixels aren't the output's.
    float4 gain(RestPlace on, bool leans) {
        const float4 own = float4(a.x, a.y, a.w, b.x);
        if (!leans) return own;
        return float4(own.x * on.turn.x + own.y * on.turn.y, own.x * on.turn.z + own.y * on.turn.w,
                      own.z * on.turn.x + own.w * on.turn.y, own.z * on.turn.z + own.w * on.turn.w);
    }
};
// The triangles that a pixel can lie in.
struct NetCell {
    uint* names;
    uint4* triangles;
    uint count, is;  // is: NET_LAPS and NET_SQUEEZES
    uint folds;      // NET_FOLDS
    __init(uint* net, int2 pixel) {
        const uint4 head = ((uint4*)net)[0], next = ((uint4*)net)[1];
        const int2 cell = clamp((pixel - int2(head.xy)) >> int(next[NET_SHIFT % 4]), int2(0), int2(head.zw) - 1);
        const uint2 list = *(uint2*)(net + (NET_HEADER + 2u * (uint(cell.y) * head[NET_COLUMNS] + uint(cell.x))));
        names = net + (next[NET_LIST % 4] + list.x);
        triangles = (uint4*)(net + next[NET_TRIANGLES % 4]);
        count = list.y & NET_COUNT;
        is = list.y & ~NET_COUNT;
        folds = next[NET_FOLDED % 4] & NET_FOLDS;
    }
    InNet at(uint k, float2 p) { return InNet(triangles, names[k], p); }
    bool over(InNet i) { return folds != 0u && (i.det() < 0.0f) == (folds == NET_FOLDS_BACK); }  // it has folded over
    // The last that holds the pixel's centre, or the one it is least outside of, by `most`.
    InNet held(float2 p, out float most) {
        InNet best = at(count - 1u, p);
        most = best.least();
        uint k = count - 1u;
        [loop] while (k != 0u && most < -NET_SLACK) {
            --k;
            const InNet i = at(k, p);
            const float least = i.least();
            if (least > most) {
                most = least;
                best = i;
            }
        }
        return best;
    }
    // A border's pixels may lie beside all: theirs is the place in the last triangle that is within NET_BESIDE of them, or in the
    // nearest. By its shares it would be a large one, though of another limb, or what has folded over.
    InNet beside(float2 p, InNet best) {
        float near_ = 1.0e38f;
        uint k = count;
        [loop] while (k != 0u) {
            --k;
            const InNet i = at(k, p);
            const float det = i.det(), by = inverse(abs(det)), per = det < 0.0f ? -by : by;
            const float2 e = float2(i.b.x * per, -(i.a.w * per)), f = float2(-(i.a.y * per), i.a.x * per);  // its sides from the first corner
            const float2 q = i.l1 * e + i.l2 * f;
            const float far_ = min(min(offStretch(q, e), offStretch(q, f)), offStretch(q - e, f - e));
            const float off = max(far_ - NET_BESIDE * NET_BESIDE, 0.0f) + (over(i) ? 1.0f : 0.0f);
            if (off < near_) {
                near_ = off;
                best = i;
            }
        }
        return best;
    }
};

// The place at rest by the shares `l` in a triangle.
RestPlace restBy(uint* net, uint triangle, float2 l) {
    const uint4 next = ((uint4*)net)[1];
    uint4* triangles = (uint4*)(net + next[NET_TRIANGLES % 4]);
    const float4 a = asfloat(triangles[triangle]), b = asfloat(triangles[triangle + 1u]), c = asfloat(triangles[triangle + 2u]);
    RestPlace r;
    r.at = placeIn(b, c, l.x, l.y);
    r.turn = float4(a.x * c.xy + a.w * c.zw, a.y * c.xy + b.x * c.zw);
    if ((next[NET_FOLDED % 4] & NET_SMOOTH) != 0u) {
        uint4* turns = (uint4*)net + (next[NET_TRIANGLES % 4] / 4u - (triangle + 3u));
        const float s1 = clamp(l.x, 0.0f, 1.0f), s2 = clamp(l.y, 0.0f, 1.0f - s1), s0 = (1.0f - s1) - s2;
        r.turn = (s0 * asfloat(turns[0]) + s1 * asfloat(turns[1])) + s2 * asfloat(turns[2]);
    }
    return r;
}
// Of a pixel that shows one place: a tile where one may show more is drawn by the kernels with CREASED.
RestPlace restAt(uint* net, int2 pixel, float2 p) {
    const NetCell cell = NetCell(net, pixel);
    float most;
    InNet i = cell.held(p, most);
    if (most < -NET_SLACK && cell.count > 1u) i = cell.beside(p, i);
    return restBy(net, i.at, float2(i.l1, i.l2));
}

// Where a pixel lies: on the plane of the draw, whose own net is then `net`, or 0, or on the output. `bent`: it lies on a net, or in a drawing
// on a plane; not asked of a FORM_SIMPLE, which can lie on a plane alone.
PixelPlace pixelOn(uint* table, uint4* places, Row row, uint kind, uint2 pixel, bool bent, out uint net) {
    PixelPlace p;
    p.on.at = float2(pixel);
    p.on.turn = p.bent = float4(1.0f, 0.0f, 0.0f, 1.0f);
    p.leans = false;
    p.at = p.on;
    net = 0u;
    if (!bent) {
#ifdef LIGHT
        if (kind == PAINT_FORM && (row.what() & PAINT_BENT) != 0u) {
            p.leans = true;
            p.on = p.at = planeAt(table + table[row.at() + FORM_NET], float2(pixel));
        }
#endif
        return p;
    }
    net = netOf(table, places, row, kind);
#ifdef LIGHT
    if (table[net + NET_COLUMNS] == 0u) {
        p.leans = true;
        p.on = p.at = planeAt(table + net, float2(pixel));
        net = table[net + NET_WITHIN];
    }
#endif
    return p;
}
PixelPlace restOn(PixelPlace p, RestPlace at) {
    p.at = at;
    p.bent = at.turn;
    if (LEANS(p)) p.at.turn = through(p.on.turn, p.bent);
    return p;
}
PixelPlace pixelPlace(uint* table, uint4* places, Row row, uint kind, uint2 pixel, bool bent) {
    uint net;
    const PixelPlace p = pixelOn(table, places, row, kind, pixel, bent, net);
    if (net == 0u) return p;
    return restOn(p, restAt(table + net, int2(floor(p.on.at)), p.on.at));
}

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
    InNet middle(RestPlace on, bool leans) {
        const float2 o = float2(sum) * (inverse(float(samples)) * asfloat(0x3C000000u));
        const float4 g = in_.gain(on, leans);
        InNet i = in_;
        i.l1 = (i.l1 + g.x * o.x) + g.y * o.y;
        i.l2 = (i.l2 + g.z * o.x) + g.w * o.y;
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

// Where a pixel lies in a `part` of the drawing: the first, or, where that has folded over itself in the pixel, the second of the two that it
// shows (`parts`), the one on top first. On a plane (`leans`) each is read at one place, since every reader there takes in all that a pixel covers.
RestPart partIn(uint* net, RestPlace on, bool leans, uint part, out uint parts) {
    parts = 1u;
    const float2 p = on.at;
    const NetCell cell = NetCell(net, int2(floor(p)));
    uint share = 64u;
    float most;
    InNet best = cell.held(p, most);
    // Where limbs lie over one another, a pixel is that one's which lies on top only as far as this goes on in it: so many of its samples see
    // the one, and so many the next. A sample is of the last triangle that holds it. One of what has folded over, the other side of a cloth,
    // counts only where nothing else shows, for an outline ends there.
    if ((cell.is & NET_LAPS) != 0u) {
        Side one, two;
        one.in_ = two.in_ = best;
        one.place = two.place = float2(0.0f);
        one.samples = one.most = two.samples = two.most = 0u;
        one.sum = two.sum = int2(0);
        const float apart = cell.folds != 0u ? NET_CREASE : NET_ANOTHER;
        [loop] for (uint backs = 0u; backs < 2u && one.samples == 0u; ++backs) {
            uint2 left = uint2(0xFFFFFFFFu);
            uint k = cell.count;
            [loop] while (k != 0u && any(left != 0u)) {
                --k;
                const InNet i = cell.at(k, p);
                const float4 g = i.gain(on, leans);
                const float w1 = 0.5f * (abs(g.x) + abs(g.y)), w2 = 0.5f * (abs(g.z) + abs(g.w));  // how far shares go in a pixel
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
                    const float a = (i.l1 + g.x * o.x) + g.y * o.y, b = (i.l2 + g.z * o.x) + g.w * o.y;
                    const uint bit = 1u << (s & 31u);
                    if ((left[s >> 5] & bit) == 0u || min(min(a, b), (1.0f - a) - b) < -NET_SLACK) continue;
                    left[s >> 5] ^= bit;
                    ++own;
                    sum += at;
                }
                if (own == 0u || cell.over(i) != (backs != 0u)) continue;
                const float2 place = placeIn(i.b, asfloat(cell.triangles[i.at + 2u]), i.l1, i.l2);
                // A third part goes with the nearer of the two.
                const float first = one.samples != 0u ? one.off(place) : 0.0f, next_ = two.samples != 0u ? two.off(place) : 0.0f;
                if (first <= apart * apart || (two.samples != 0u && first <= next_)) one.take(i, place, own, sum);
                else two.take(i, place, own, sum);
            }
        }
        if (two.samples != 0u) {
            // Each is read in the middle of what is seen of it: past its border may lie the soft edge of a painting.
            const uint all_ = one.samples + two.samples;
            share = (64u * one.samples + all_ / 2u) / all_;
            if (part != 0u) {
                one = two;
                share = 64u - share;
            }
            best = one.middle(on, leans);
            parts = 2u;
            most = 0.0f;
        } else if (one.samples != 0u && most >= -NET_SLACK) {  // its centre may be seen by what doesn't count
            if (one.off(placeIn(best.b, asfloat(cell.triangles[best.at + 2u]), best.l1, best.l2)) > apart * apart) best = one.in_;
        }
    }
    if (most < -NET_SLACK && cell.count > 1u) best = cell.beside(p, best);
    RestPart r = partOf(best, share);
    if (!leans && (cell.is & NET_SQUEEZES) != 0u) r.spread(cell.triangles);
    return r;
}

// The i-th of the places that a part's paint is read at, and how much it counts, of 64.
RestPlace restIn(uint* net, RestPart p, uint i, out uint counts) {
    const uint all_ = p.count.x * p.count.y;
    counts = (64u * (i + 1u)) / all_ - (64u * i) / all_;
    if (all_ > 1u) {
        uint4* t = (uint4*)(net + net[NET_TRIANGLES]) + p.at;
        const float4 a = asfloat(t[0]), b = asfloat(t[1]);
        const float u = float(i % p.count.x) - 0.5f * float(p.count.x - 1u), v = float(i / p.count.x) - 0.5f * float(p.count.y - 1u);
        const float2 o = u * p.steps.xy + v * p.steps.zw;
        p.l = float2((p.l.x + a.x * o.x) + a.y * o.y, (p.l.y + a.w * o.x) + b.x * o.y);
    }
    return restBy(net, p.at, p.l);
}
