// A view's lines (engine.lines), each straight piece drawn once for the step's whole part of the shutter: ledger
// 2026-12-25-3d-picture-study-lines.md. A pixel's middle belongs to one piece of a line, by the planes that halve the angles at
// its joints, so a line neither doubles nor gaps. The piece answers for how much of the pixel and of the time its line covers:
// the pixel's square, the line's width and its way across itself are three boxes laid over one another, whose integral is a
// cubic by pieces. Where the line ends, the ends cut the time. The way goes over where the line is at the middle.
//
// Over a shutter that is looked up in few views they are laid by tiles instead (lines_tiles.slang).
#include "lines_piece.slang"
#include "../common/palladion/msaa.slang"
import palladion.gpu.push;
#include "air.slang"
struct Push {
    LinesHead* head;
    [MayBeNull] AirHead* air;    // null: nothing lies in it
    [MayBeNull] BodyAt* bodies;  // of what a kernel has walked through in it; null: it holds none
    uint step, shown;  // which picture: of light, or of what is shown as it is
    DescriptorHandle<Texture2DMS<float>> depth;
};
[[vk::push_constant]] ConstantBuffer<Push> g;
BodyAt* viewBodies(AirHead* air) { return g.bodies; }
[shader("vertex")]
Piece vsLine(uint vid : SV_VertexID) {
    LinesHead* h = g.head;
    const uint corner = vid % 6u, e = corner < 3u ? corner : corner == 3u ? 2u : corner == 4u ? 1u : 3u;
    Piece o;
    Stand s;
    if (!pieceOf(h, g.step, g.shown, vid / 6u, o, s)) return o;
    if ((o.flags & LINE_DARK) != 0u) {
        o.at = kNotInIt;
        return o;
    }
    // The room that it can touch: along the piece at the middle, and as wide as it moves across.
    const float hw = max(max(o.z.z, o.z.w), 0.5) + 0.75;
    // No farther than the picture's own size beside it: a piece may be longer than any picture.
    const float far = 2.0 * (h->size.x + h->size.y), aside = abs(dot(0.5 * h->size - s.Bm, o.lm.xy));
    const float va = min(max(max(abs(dot(s.sB0 - s.Bm, o.lm.xy)), abs(dot(s.sB1 - s.Bm, o.lm.xy))), max(abs(dot(s.sC0 - s.Cm, o.lm.xy)), abs(dot(s.sC1 - s.Cm, o.lm.xy)))) + hw, aside + far);
    const float vl = max(abs(dot(s.B1 - s.B0, s.um)), abs(dot(s.C1 - s.C0, s.um))) * 0.5 + hw;
    const float2 ta = float2(dot(o.ja.xy, s.um), dot(o.ja.xy, o.lm.xy)), tb = float2(dot(o.jb.xy, s.um), dot(o.jb.xy, o.lm.xy));
    const float side = (e & 2u) != 0u ? va : -va;
    // Its corners lie on the joints' planes; of one that lies along the piece rather than across it, as far out as the line reaches.
    float x0 = s.openB ? -vl : ta.x > 0.71 ? -side * ta.y / ta.x - 0.01 : -va;
    float x1 = s.openC ? vl : tb.x > 0.71 ? -side * tb.y / tb.x + 0.01 : va;
    x0 -= max(abs(o.way.x), abs(o.way.y)) / max(ta.x, 0.71), x1 += max(abs(o.way.z), abs(o.way.w)) / max(tb.x, 0.71);
    if (min(dot(s.u0, s.um), dot(s.u1, s.um)) < 0.0) {  // where it turns round, either end is on the other's side too
        const float more = max(max(abs(o.way.x), abs(o.way.y)), max(abs(o.way.z), abs(o.way.w))) + (s.openB || s.openC ? vl : 0.0);
        x0 -= more, x1 += more;
    }
    x0 -= s.cutB ? s.caps.x : 0.0, x1 += s.cutC ? s.caps.y : 0.0;
    const float from = dot(0.5 * h->size - s.Bm, s.um), len = dot(s.Cm - s.Bm, s.um);
    x0 = clamp(x0, from - far, from + far), x1 = clamp(len + x1, from - far, from + far);
    if (aside > far + va) return o;
    if (x1 < x0) x0 = x1 = 0.5 * (x0 + x1);  // the planes cross before they come so far out: a triangle holds what lies between them
    const float2 x = s.Bm + s.um * ((e & 1u) != 0u ? x1 : x0) + o.lm.xy * side;
    o.at = float4(x.x / h->size.x * 2.0 - 1.0, 1.0 - x.y / h->size.y * 2.0, 0.5, 1.0);
    return o;
}

// The mean over the way from d0 to d1 of how much of the square a strip covers.
float swept(Box b, float d0, float d1, float hw) {
    const float v = d1 - d0;
    if (abs(v) < 0.08) return strip(b, 0.5 * (d0 + d1), hw);
    return ((area2(b, d1 + hw) - area2(b, d1 - hw)) - (area2(b, d0 + hw) - area2(b, d0 - hw))) / v;
}
// The area of a line with its ends up to x: a strip as long as the line, between two halves of a disc, or less of them.
float cap(float x, float r) {
    x = clamp(x, -r, r);
    return x * sqrt(max(r * r - x * x, 0.0)) + r * r * asin(clamp(x / r, -1.0, 1.0));
}
float upto(uint kind, float x, float len, float r) {
    if (kind != 1u) return 2.0 * r * (kind == 0u ? clamp(x, 0.0, len) : clamp(x + r, 0.0, len + 2.0 * r));  // cut at its end, or as far past it as it is wide
    return x < 0.0 ? cap(x, r) + kHalfTurn * r * r : x < len ? kHalfTurn * r * r + 2.0 * r * x : kHalfTurn * r * r + 2.0 * r * len + cap(x - len, r);
}
// What the line does to the pixel in the whole shutter, as if it went on as it goes in this step: how much of the pixel it
// touches, how much of the pixel and of the time it covers, and how much longer than the mean of the places that it touches
// those see it that see it longest. `now`: how much of the pixel it covers at rest, for so much of the time as it `lasts`.
void inAll(Box b, float d, float v, float a, float va, float len, float r, uint kind, float now, float lasts, out float area, out float both, out float high) {
    const float steps = float(g.head->steps), from = 0.5 * steps - float(g.step) - 0.5;  // from this step's middle to the shutter's
    const float all = abs(v) * steps, along = abs(va) * steps, reach = 0.5 * max(1.0, along), moves = max(all, along);
    a += va * from, d += v * from;
    const float w = a < r + reach || len - a < r + reach ? (upto(kind, a + reach, len, r) - upto(kind, a - reach, len, r)) / (2.0 * reach) : 2.0 * r;
    area = strip(b, d, r + 0.5 * all) * lerp(w / (2.0 * r), 1.0, smoothstep(0.25, 1.0, moves));  // at rest its end covers a part of the pixel, for all the time
    const float third = kind == 1u ? pow(w / (2.0 * r), 1.0 / 3.0) : 1.0;  // as in covers()
    both = swept(b, d - 0.5 * all, d + 0.5 * all, r * third) * w / (2.0 * r * third);
    const float still = 1.0 - smoothstep(0.0, 0.5, moves);
    area = max(lerp(area, min(now / max(lasts, 0.05), 1.0), still), 1e-4), both = clamp(lerp(both, now, still), 1e-4, area);
    high = max(min(min(1.0, (len + 2.0 * r) / max(along, 1e-3)), 2.0 * r / max(all, 1e-3)) * area / both, 1.0);
}
struct Cover {
    float c;          // how much of the pixel and of the time of its step
    float area, high; // inAll()'s
    float much;       // how much of it is in this step, of what each would have if all had the same
    float s;          // where along the piece
    float2 during;    // from when to when it passes, 0 to 1
    float when;       // the middle of that
    float thin;       // of its half width to that of a pixel, up to 1
    float off;        // from its axis then, px
    float goes, slides;  // while it is there: how far across the pixel, px, and what share of the piece passes along it
};
// When of the time from `from` to `to` the pixel is this piece's: it is `a` before the first of its joints and `b` past the second, which go on
// evenly by `wa` and `wb` meanwhile. Two pieces have the same numbers of the joint between them.
float2 ownedIn(float from, float to, float a, float2 wa, float b, float2 wb) {
    float2 t = float2(from, to);
    const float2 p = a - wa, q = wb - b;
    if (max(p.x, p.y) < 0.0 || max(q.x, q.y) <= 0.0) return float2(from, from);
    if (p.x < 0.0) t.x = max(t.x, from + (to - from) * p.x / (p.x - p.y));
    else if (p.y < 0.0) t.y = min(t.y, from + (to - from) * p.x / (p.x - p.y));
    if (q.x <= 0.0) t.x = max(t.x, from + (to - from) * q.x / (q.x - q.y));
    else if (q.y <= 0.0) t.y = min(t.y, from + (to - from) * q.x / (q.x - q.y));
    return t;
}
// What is a, b and c at the opening, the middle and the close, at a time between.
float then(float a, float b, float c, float t) { return a + t * (4.0 * b - 3.0 * a - c + 2.0 * t * (a + c - 2.0 * b)); }
// The same of what `bends` in the middle: straight on to there, and straight on from there.
float then(float a, float b, float c, float t, bool bends) { return !bends ? then(a, b, c, t) : t < 0.5 ? lerp(a, b, 2.0 * t) : lerp(b, c, 2.0 * t - 1.0); }
// From when to when it is not below 0, as it goes evenly from a to b and on to c.
float2 above(float a, float b, float c) {
    return float2(a >= 0.0 ? 0.0 : b >= 0.0 ? 0.5 * a / (a - b) : c >= 0.0 ? 0.5 + 0.5 * b / (b - c) : 1.0,
                  c >= 0.0 ? 1.0 : b >= 0.0 ? 0.5 + 0.5 * b / (b - c) : a >= 0.0 ? 0.5 * a / (a - b) : 0.0);
}
// One that turns round within the time has its other side at one end of it: from the side that it shows in the middle.
float sideOf(float2 n, Piece i) { return dot(n, i.lm.xy) < 0.0 ? -1.0 : 1.0; }
// Its normal, all in all.
float2 across(Piece i) {
    const float2 n = sideOf(i.l0.xy, i) * i.l0.xy + sideOf(i.l1.xy, i) * i.l1.xy;
    return dot(n, n) > 1e-4 ? normalize(n) : i.lm.xy;
}
Cover covers(Piece i, float2 x) {
    Cover o = (Cover)0;
    const float ownA = dot(i.ja.xy, x) - i.ja.z, ownB = dot(i.jb.xy, x) - i.jb.z;
    const float2 owned = ownedIn(0.0, 1.0, ownA, i.way.xy, ownB, i.way.zw);
    float t0 = owned.x, t1 = owned.y;
    if (t1 <= t0) return o;
    const float dm = dot(i.lm.xy, x) - i.lm.z, d0 = sideOf(i.l0.xy, i) * (dot(i.l0.xy, x) - i.l0.z), d1 = sideOf(i.l1.xy, i) * (dot(i.l1.xy, x) - i.l1.z);
    const float s0 = dot(float2(i.l0.y, -i.l0.x), x) - i.l0.w, s1 = dot(float2(i.l1.y, -i.l1.x), x) - i.l1.w, sm = dot(float2(i.lm.y, -i.lm.x), x) - i.lm.w;
    const float f = saturate(sm / max(i.ja.w, 1e-3)), hw = lerp(i.z.z, i.z.w, f), r = max(hw, 0.5);
    o.s = f;
    const float2 n = across(i);
    const Box b = square(n);
    // While the line's own ends are past the pixel it is not there.
    const float a0 = s0 + i.ends.z, a1 = s1 + i.ends.w, e0 = i.ends.x - a0, e1 = i.ends.y - a1, R = r + 0.5;
    if ((a0 + R < 0.0 && a1 + R < 0.0) || (e0 + R < 0.0 && e1 + R < 0.0)) return o;
    // In the middle the line is as much shorter than half-way between as this piece of it is; one without ends has none then either.
    const float shorter = max(i.ends.x, i.ends.y) >= kEndless ? 1.0 : clamp(i.ja.w / max(0.5 * (i.jb.w + i.more.x), 1e-3), 0.0, 4.0);
    const float begins = 0.5 * (i.ends.z + i.ends.w) * shorter, whole_ = 0.5 * (i.ends.x + i.ends.y) * shorter;
    const float fromStart = sm + begins, toEnd = whole_ - fromStart;
    const float2 begun = above(a0 + R, fromStart + R, a1 + R), over_ = above(e0 + R, toEnd + R, e1 + R);
    const float l0 = max(max(begun.x, over_.x), i.during.x), l1 = min(min(begun.y, over_.y), i.during.y);
    // One that grows short in the middle, past the pixel, is there before that and after it.
    const float inside = min(fromStart, toEnd) + R, was = min(a0, e0) + R, will = min(a1, e1) + R;
    const bool twice = inside < 0.0 && was > 0.0 && will > 0.0;
    const bool bends = twice || min(sideOf(i.l0.xy, i), sideOf(i.l1.xy, i)) < 0.0;
    const float2 gap = twice ? float2(0.5 * was / (was - inside), 0.5 + 0.5 * inside / (inside - will)) : float2(0.5);
    t0 = max(t0, l0), t1 = min(t1, l1);
    if (t1 <= t0) return o;
    // From when to when it is about the pixel: it may come from far off.
    float p0 = t0, p1 = t1;
    if (abs(d1 - d0) > 1e-3) {
        const float q0 = (-R - d0) / (d1 - d0), q1 = (R - d0) / (d1 - d0);
        p0 = clamp(min(q0, q1), t0, t1), p1 = clamp(max(q0, q1), t0, t1);
    }
    const float2 then_ = float2(p0, p1);
    const float lasts = then_.y - then_.x, tm = 0.5 * (then_.x + then_.y), side = bends ? sideOf(tm < 0.5 ? i.l0.xy : i.l1.xy, i) : 1.0;  // its way along itself is the other one, too, where it has turned
    const float at_ = then(s0, side * sm, s1, tm, bends), am = at_ + then(i.ends.z, begins, i.ends.w, tm, bends), len = max(then(i.ends.x, whole_, i.ends.y, tm, bends), 0.0), reach = 0.5 * max(1.0, abs(a1 - a0) * lasts);
    const uint kind = len < 1.0 ? 1u : i.flags >> LINE_CAP & 3u;  // a point is round
    float w = 2.0 * r, share = 1.0, disc = -1.0, wide = 0.0;
    float past = am < 0.0 ? am : max(am - len, 0.0), left = 1.0, round = 1.0;  // which way, too
    if (am < r + reach || len - am < r + reach) {
        left = (upto(kind, am + reach, len, r) - upto(kind, am - reach, len, r)) / (4.0 * reach * r);
        // Of a cut end the pixel has that much along the line.
        if (kind != 1u) share = left, left = 1.0;
    }
    if (past == 0.0) {  // where a line turns it is round, as a thread is
        const float to = then(i.jb.w, i.ja.w, i.more.x, tm, bends);
        past = at_ < 0.0 && (i.flags & JOINED_FIRST) != 0u ? at_ : at_ > to && (i.flags & JOINED_LAST) != 0u ? at_ - to : 0.0;
        round = smoothstep(0.0, 0.5, abs(past));
        if (round > 0.0) left = (upto(1u, reach - abs(past), 1e3, r) - upto(1u, -reach - abs(past), 1e3, r)) / (4.0 * reach * r);
        else past = 0.0;
    }
    // Of a thin round end the line is thinner there and the pixel has less along it, both together as much (a third and two
    // thirds are nearest to a round end); a wide one that hardly moves is a disc past the line's end.
    if (left < 1.0) {
        wide = smoothstep(0.7, 1.4, r) * (1.0 - smoothstep(0.25, 1.0, max(abs(a1 - a0), abs(d1 - d0)) * lasts));
        const float third = pow(max(left, 0.0), 1.0 / 3.0), full = past != 0.0 ? 0.0 : wide;
        w *= lerp(1.0, lerp(third, 1.0, full), round), share *= lerp(1.0, lerp(third * third, 1.0, full), round);
        wide *= round;
        if (past != 0.0 && wide > 0.0) {
            const float2 to = float2(then(d0, dm, d1, tm), past);
            const float far = length(to);
            disc = area1(square((n * to.x + float2(n.y, -n.x) * to.y) / max(far, kTiny)), r - far);
        }
    }
    if (abs(dm - 0.5 * (d0 + d1)) <= 0.06) {
        const float da = lerp(d0, d1, t0), db = lerp(d0, d1, t1);
        o.c = swept(b, da, db, 0.5 * w) * (t1 - t0);
    } else {  // in two halves, over the middle
        const float da = t0 < 0.5 ? lerp(d0, dm, 2.0 * t0) : lerp(dm, d1, 2.0 * t0 - 1.0), db = t1 < 0.5 ? lerp(d0, dm, 2.0 * t1) : lerp(dm, d1, 2.0 * t1 - 1.0);
        if (t0 < 0.5 && t1 > 0.5) o.c = swept(b, da, dm, 0.5 * w) * (0.5 - t0) + swept(b, dm, db, 0.5 * w) * (t1 - 0.5);
        else o.c = swept(b, da, db, 0.5 * w) * (t1 - t0);
    }
    o.c *= share;
    if (disc >= 0.0) o.c = lerp(o.c, disc * (t1 - t0), wide);
    o.thin = hw / r;
    const float thin = o.thin * (len < 1.0 ? lerp(o.thin, 1.0, len) : 1.0);  // a point is small both ways
    o.c *= thin;
    o.much = o.high = 1.0;
    if (thin > 0.0) {
        float both;
        const float least = min(d0, d1), most = max(d0, d1);
        inAll(b, 0.5 * (least + most), d1 < d0 ? least - most : most - least, 0.5 * (a0 + a1), a1 - a0, 0.5 * (i.ends.x + i.ends.y), r, kind, o.c / thin, l1 - l0, o.area, both, o.high);
        if (g.head->steps > 1u) o.much = o.c / thin / both;
    }
    // What a line is thinner than a pixel, light has less of at each place, and what is shown has fewer places.
    if (g.shown != 0u) o.area *= thin;
    o.during = float2(p0, p1), o.when = 0.5 * (p0 + p1), o.off = then(d0, dm, d1, o.when);
    o.s = saturate(at_ / max(then(i.jb.w, i.ja.w, i.more.x, tm, bends), 1e-3));
    o.goes = abs(d1 - d0);
    o.slides = s1 / max(i.more.x, 1e-3) - s0 / max(i.jb.w, 1e-3);
    return o;
}
// How much of it is in sight, and of the pixel's places how many see it as long as any does; of its light, what comes through lit glass before it;
// how much of it what is shown before it leaves open; and of all that the pixel shows without it while it passes, how much is of what it hides:
// 1 where that is what it shows anyway.
struct Sight { float seen, places, through, open, part; };
// What the pixel shows of the line at an instant is a place in the world, looked up where the view,
// which shows the solid things in the middle of its time, has that. A thread is hidden as the thread is, not as the pixel that it
// is widened to; and it lies before its own middle by half of its width, so that one drawn on a surface shows.
Sight sight(Piece i, Cover k, float2 x, float z) {
    LinesHead* h = g.head;
    const LineCamera camera = lineCameras(h)[g.step];
    x -= across(i) * (k.off * (1.0 - k.thin));
    float3 p = float3((x - h->middle) * (h->perspective != 0u ? z : 1.0) / camera.focal, z);
    if (h->moves != 0u) {
        const float at = clamp((i.more.z + i.more.w * (2.0 * k.when - 1.0)) * float(h->steps) - 0.5, -0.5, float(h->steps) - 0.5);
        const uint j = uint(clamp(floor(at), 0.0, float(h->steps - 2u)));
        LineCamera* all = lineCameras(h);
        const float3 w = lerp(mapped(all[j].back, p), mapped(all[j + 1u].back, p), at - float(j));
        p = mapped(camera.view, w);
        if (p.z <= camera.near) return { 0.0, 0.0, 1.0, 1.0, 1.0 };
        x = pixelOf(h, float3(p.xy * camera.focal, p.z));
    }
    const float before = p.z - max(lerp(i.z.z, i.z.w, k.s), 0.5) * (h->perspective != 0u ? p.z : 1.0) / camera.focal, near = max(before, camera.near);
    const float own = camera.depth.x + (h->perspective != 0u ? camera.depth.y / near : camera.depth.y * near);
    const int2 q = clamp(int2(floor(x)), int2(0), int2(h->size) - 1);
    float seen = 0.0;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) seen += loadMS(g.depth, q, int(s)) <= own ? 0.25 : 0.0;
    return { seen, seen, 1.0, 1.0, 1.0 };
}
float3 decoded(float3 c) { return select(c <= 0.04045, c / 12.92, pow((max(c, 0.04045) + 0.055) / 1.055, 2.4)); }
struct Out {
    float4 light : SV_Target0;  // what it sends, and how much it covers
    float4 more : SV_Target1;   // Cover's `high` and `much`, or Sight's `part`, and the distance, each times the last, the area
};
[shader("fragment")]
Out fsLine(Piece i) {
    const float2 x = i.at.xy;
    Cover k = covers(i, x);
    if (k.c <= 0.0) discard;
    // Where along the piece in space, which the picture shows the shorter the farther it is; and the colour and the light there,
    // each as its column has what lies between two of its values (package.fbs ColumnKind).
    const float along = inSpace(g.head, k.s, i.z.x, i.z.y), z = lerp(i.z.x, i.z.y, along) + i.more.y * (k.when - 0.5), share = lerp(i.light.z, i.light.w, along);
    float4 c = lerp(i.ca, i.cb, share);
    if ((i.flags & LINE_ENCODED) != 0u) c.rgb = decoded(saturate(c.rgb));
    else if ((i.flags & LINE_ALPHA) != 0u) c.rgb = c.a > 0.0 ? lerp(i.ca.rgb * i.ca.a, i.cb.rgb * i.cb.a, share) / c.a : i.ca.rgb;
    c.rgb *= lerp(i.light.x, i.light.y, share);
    c *= i.tint;
    if (g.shown == 0u) c.rgb = toLight(c.rgb);  // whole now: from here on it is light
    Sight in = sight(i, k, x, z);
    // What is shown before it leaves it so much of the pixel; lit glass takes of its light. A shown one has no light but its own.
    if (g.shown != 0u) in.open *= in.through;
    else c.rgb *= in.through;
    in.part /= max(in.open, 1e-3);
    const float seen = in.seen * in.open, a = saturate(k.c) * c.a * seen;
    if (a <= 0.0) discard;
    const bool hides = (i.flags & LINE_COVERS) != 0u;
    if (g.air != nullptr && g.shown == 0u) {
        const Air o = airOver(airSum(g.air, x, z));
        c.rgb *= o.left;
        if (hides) c.rgb += o.light;
    }
    Out o;
    o.light = float4(min(c.rgb * a, 65024.0), hides ? a : 0.0);
    // The opacity of one that covers is a share of the picture, as a surface's is; of one that only adds it is a share of its light.
    const float area = saturate(k.area) * in.places * in.open * (hides ? c.a : 1.0);
    // Before what it touches, by half of its width and what a half can't tell.
    const float before = (z - max(lerp(i.z.z, i.z.w, k.s), 0.5) * (g.head->perspective != 0u ? z : 1.0) / lineCamera(g.head, g.step).focal) * 0.999;
    o.more = float4(min(k.high, 1e3), min(k.much, 1e3), clamp(before, 0.0, 65024.0), 1.0) * area;
    return o;
}
