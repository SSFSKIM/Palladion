// A view's lines (engine.lines), each straight piece drawn once for the step's whole part of the shutter: ledger
// 2026-12-25-3d-picture-study-lines.md. A pixel's middle belongs to one piece of a line, by the planes that halve the angles at
// its joints, so a line neither doubles nor gaps. The piece answers for how much of the pixel and of the time its line covers:
// the pixel's square, the line's width and its way across itself are three boxes laid over one another, whose integral is a
// cubic by pieces. Where the line ends, the ends cut the time. The way goes over where the line is at the middle.
//
// THREADS: the same over a shutter that is looked up in few views (regions/shutter_lines.slang), once for all of it, in four parts of the
// time. That file says what hides a line then.
#include "lines.h.slang"
#include "../tier1/half16.slang"
#include "../common/palladion/msaa.slang"
#ifndef THREADS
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
BodyAt* viewBodies() { return g.bodies; }
#endif
static const float kSame = 1e-3;  // px: two rows that lie no farther apart are at one place
static const float kTiny = 1e-6, kHalfTurn = 1.57079632679;

static const uint JOINED_FIRST = 1u << 16, JOINED_LAST = 1u << 17;  // above lines.h's flags
struct Piece {
    float4 at : SV_Position;
    nointerpolation float4 l0 : A0;    // the line at the opening: its normal, how far the normal's line is off, and how far along the piece begins
    nointerpolation float4 l1 : A1;    // at the close
    nointerpolation float4 lm : A2;    // at the middle
    nointerpolation float4 ja : A3;    // the planes of its joints at the middle; how long the piece is then,
    nointerpolation float4 jb : A4;    // and at the opening
    nointerpolation float4 ends : A5;  // the whole line's length at the opening and the close, and the way from its start to this piece's
    nointerpolation float4 z : A6;     // the distance at both ends, and half of the width there
    nointerpolation float4 more : A7;  // and at the close; how its distance changes; when, of the shutter, the middle is, and how long half of it takes
    nointerpolation float4 ca : A8;    // the colour as its column has it, and its opacity, at both ends
    nointerpolation float4 cb : A9;
    nointerpolation float4 tint : A10; // the node's own, and its opacity
    nointerpolation float4 light : A11; // its light at both ends, and which part of the way between the two rows it is
    nointerpolation uint flags : A12;
    nointerpolation float4 way : A13;  // how far from there its joints are at the opening and at the close: the first, and the second
    nointerpolation float2 during : A14;  // from when to when it is there, 0 to 1
};
float2 across(float2 u) { return float2(-u.y, u.x); }
float2 way(float2 a, float2 b, float2 other) {
    const float2 d = b - a;
    const float l = length(d);
    return l > 0.02 ? d / l : other;
}
// Whether a line that comes from a to b goes back the way it came: no plane halves that, and both pieces are round there.
bool returns(float2 a, float2 b, float2 c) {
    const float2 u = b - a, v = c - b;
    const float lu = length(u), lv = length(v);
    return lu >= kSame && lv >= kSame && length(u / lu + v / lv) < 0.02;
}
// The plane through b that halves the angle of a, b, c: the same numbers for the two pieces that meet there. Of three that are one: across `other`.
float3 joint(float2 a, float2 b, float2 c, float2 other) {
    const float2 u = b - a, v = c - b;
    const float lu = length(u), lv = length(v);
    float2 m = u / max(lu, kTiny) + v / max(lv, kTiny);
    if (lu < kSame) m = v;
    else if (lv < kSame) m = u;
    const float l = length(m);
    m = l > 1e-3 ? m / l : lu >= kSame ? u / lu : other;
    return float3(m, dot(m, b));
}
static const float4 kNotInIt = float4(0.0, 0.0, -1.0, 1.0);
// Where the line is on the other side of its piece's end at b, which `i` is: past rows that lie on the same place.
float2 beside(LinesHead* h, uint i, uint end, bool on, float near, float2 b) {
    float2 p = b;
    for (uint k = 0; k < 16u; ++k) {
        const LinePoint q = linePoints(h)[i];
        if (q.pm[2] < near) return b;
        p = pixelOf(h, v3(q.pm));
        if (distance(p, b) >= kSame || i == end) break;
        i = on ? i + 1u : i - 1u;
    }
    return p;
}

// Of a piece at a moment, what lies before the camera: how much of it is off at each end; false where all of it is behind.
bool cutOff(inout float3 b, inout float3 c, float near, out float2 off) {
    off = float2(0.0);
    if (b.z < near && c.z < near) return false;
    if (b.z < near) off.x = (near - b.z) / (c.z - b.z), b = lerp(b, c, off.x);
    else if (c.z < near) off.y = (near - c.z) / (b.z - c.z), c = lerp(c, b, off.y);
    return true;
}
// A piece at the opening or the close, of which `bm` and `cm` are the middle. Where it is behind the camera then and comes before it on the way,
// `late` is how much of the way is over by then, and it begins where it would if it went on evenly from there.
struct Pose {
    float2 b, c;
    float z, late;  // the sum of the distances
    bool2 cut;      // whether that end is not the row's own place
};
Pose poseOf(LinesHead* h, float3 b, float3 c, float3 bm, float3 cm, float near, float2 Bm, float2 Cm, float zm) {
    Pose o = { Bm, Cm, zm, 0.0, bool2(true, true) };
    float share = 0.0;
    if (b.z < near && c.z < near) {
        o.late = min(bm.z > near ? (near - b.z) / (bm.z - b.z) : 1.0, cm.z > near ? (near - c.z) / (cm.z - c.z) : 1.0);
        if (!(o.late < 0.98)) {
            o.late = 1.0;
            return o;
        }
        share = 0.5 + 0.5 * o.late;  // some way before the camera
        b = lerp(b, bm, share), c = lerp(c, cm, share);
    }
    float2 off;
    if (!cutOff(b, c, near, off)) return o;
    o.b = pixelOf(h, b), o.c = pixelOf(h, c), o.z = b.z + c.z;
    if (share == 0.0) {
        o.cut = off > 0.0;
        return o;
    }
    const float on = 1.0 / (1.0 - share);
    o.b = Bm + on * (o.b - Bm), o.c = Cm + on * (o.c - Cm), o.z = zm + on * (o.z - zm);
    return o;
}

[shader("vertex")]
Piece vsLine(uint vid : SV_VertexID) {
    LinesHead* h = g.head;
    const uint corner = vid % 6u, e = corner < 3u ? corner : corner == 3u ? 2u : corner == 4u ? 1u : 3u;
    uint i = vid / 6u;
    if (h->ordered != 0u) i = ((uint*)h)[h->orderAt + g.step * h->points + i];
    i += g.step * h->points;
    Piece o = (Piece)0;
    o.at = kNotInIt;
    const LinePoint b = linePoints(h)[i];
    if (b.width < 0.0) return o;
    const LineSlid sb = lineSlid(h)[i];
    const LineDraw d = lineDraw(h, sb);
    if (d.shown != g.shown || sb.whole[0] < 0.0) return o;
    const bool closed = lineRound(sb), dot_ = b.last == b.first;
    if (i == b.last && !closed && !dot_) return o;
    const uint inext = dot_ ? i : i < b.last ? i + 1u : b.first, ibefore = i > b.first ? i - 1u : closed ? b.last : i;
    const uint iafter = inext == i ? i : inext < b.last ? inext + 1u : closed ? b.first : inext;
    const LinePoint c = linePoints(h)[inext];
    const LineSlid sc = lineSlid(h)[inext];
    const LineCamera camera = lineCamera(h, g.step);
    const float near = camera.near;
    // What goes behind the camera ends at the nearest distance that is seen, and there it neither slides nor joins.
    const float3 bmid = v3(b.pm), cmid = v3(c.pm);
    float3 bm = bmid, cm = cmid;
    float2 off;
    if (!cutOff(bm, cm, near, off) || !(min(bm.z, cm.z) >= 0.5 * near)) return o;
    const float2 Bm = pixelOf(h, bm), Cm = pixelOf(h, cm), part = float2(off.x, 1.0 - off.y);
    const Pose opens = poseOf(h, v3(b.p0), v3(c.p0), bmid, cmid, near, Bm, Cm, bm.z + cm.z), shuts = poseOf(h, v3(b.p1), v3(c.p1), bmid, cmid, near, Bm, Cm, bm.z + cm.z);
    const float2 B0 = opens.b, C0 = opens.c, B1 = shuts.b, C1 = shuts.c;
    const float2 isB = unpackHalf2(b.during), isC = unpackHalf2(c.during);
    o.during = float2(max(max(isB.x, isC.x), 0.5 * opens.late), min(min(isB.y, isC.y), 1.0 - 0.5 * shuts.late));
    if (o.during.y <= o.during.x) return o;
    const bool cutB = off.x > 0.0, cutC = off.y > 0.0;
    const float2 sB0 = opens.cut.x ? B0 : v2(sb.a0), sB1 = shuts.cut.x ? B1 : v2(sb.a1), sC0 = opens.cut.y ? C0 : v2(sc.a0), sC1 = shuts.cut.y ? C1 : v2(sc.a1);
    const float2 mv = (B1 + C1 - B0 - C0) * 0.5, still = length(mv) > 0.02 ? normalize(mv) : float2(1.0, 0.0);
    const float whole = max(sb.whole[0], sb.whole[1]);
    // A ring that is there in part has ends of its own, and is not joined where its last row goes on to its first.
    const bool cut = min(sb.whole[0], sb.whole[1]) < kEndless;
    const bool first = ibefore == i || cutB || (cut && i == b.first), last = iafter == inext || cutC || (cut && inext == b.first);
    const float2 A = first ? Bm : beside(h, ibefore, ibefore < i ? b.first : i + 1u, false, near, Bm);
    const float2 F = last ? Cm : beside(h, iafter, iafter > inext ? b.last : inext, true, near, Cm);
    float2 um = way(Bm, Cm, float2(0.0));
    const bool spot = whole < 0.5;
    if (dot(um, um) == 0.0) um = way(A, F, way(sB0, sC0, still));  // one that turns round by way of a point goes on as it began
    if (spot) um = still;
    const float2 u0 = spot ? um : way(sB0, sC0, um), u1 = spot ? um : way(sB1, sC1, um), n0 = across(u0), n1 = across(u1), nm = across(um);
    o.l0 = float4(n0, dot(n0, sB0), dot(u0, sB0)), o.l1 = float4(n1, dot(n1, sB1), dot(u1, sB1));
    const bool same = distance(Bm, Cm) < kSame;  // then the piece's two joints are one
    const float2 onB = same ? F : Cm, toC = same ? A : Bm;
    const bool openB = !cutB && (first || returns(A, Bm, onB)), openC = !cutC && (last || returns(toC, Cm, F));
    // One that ends at the nearest distance has its end there, and as far on as its caps go.
    const float2 caps = (d.flags >> LINE_CAP & 3u) == 0u ? float2(0.0) : max(0.5 * float2(b.width, c.width), 0.5) + 0.5;
    const float3 ja = cutB ? float3(um, dot(um, Bm) - caps.x) : openB ? float3(0.0, 0.0, -1e9) : joint(A, Bm, onB, um);
    const float3 jb = cutC ? float3(um, dot(um, Cm) + caps.y) : openC ? float3(0.0, 0.0, 1e9) : joint(toC, Cm, F, um);
    // A joint is where its point stands at the opening and at the close, and goes straight on between.
    o.way = float4(dot(ja.xy, sB0 - Bm), dot(ja.xy, sB1 - Bm), dot(jb.xy, sC0 - Cm), dot(jb.xy, sC1 - Cm));
    o.ja = float4(ja, distance(Bm, Cm)), o.jb = float4(jb, distance(sB0, sC0)), o.lm = float4(nm, dot(nm, Bm), dot(um, Bm));
    o.ends = float4(sb.whole[0], sb.whole[1], sb.arc[0], sb.arc[1]);
    // What of the piece lies behind the camera is no part of its line's length: it begins as far before its other end as it shows.
    if (opens.cut.x) o.ends.z += pieceLength(h, v3(b.p0), v3(c.p0), near) - distance(sB0, sC0);
    if (shuts.cut.x) o.ends.w += pieceLength(h, v3(b.p1), v3(c.p1), near) - distance(sB1, sC1);
    // One that is behind it all then has as much of its line before it and after it as it has at the other end of the time.
    if (opens.late > 0.0) o.ends.xz = float2(sb.whole[1] - distance(sB1, sC1) + distance(sB0, sC0), o.ends.w);
    else if (shuts.late > 0.0) o.ends.yw = float2(sb.whole[0] - distance(sB0, sC0) + distance(sB1, sC1), o.ends.z);
    o.z = float4(bm.z, cm.z, 0.5 * b.width, 0.5 * c.width);
    const float step = 1.0 / float(h->steps), blur = 0.5 * (b.blur + c.blur);
    o.more = float4(distance(sB1, sC1), 0.5 * (shuts.z - opens.z), 0.5 + blur * ((float(g.step) + 0.5) * step - 0.5), 0.5 * blur * step);
    o.ca = float4(unpackHalf2(b.color[0]), unpackHalf2(b.color[1])), o.cb = float4(unpackHalf2(c.color[0]), unpackHalf2(c.color[1]));
    o.tint = float4(d.color[0], d.color[1], d.color[2], d.color[3]), o.flags = d.flags | (first ? 0u : JOINED_FIRST) | (last ? 0u : JOINED_LAST);
    o.light = float4(b.light, c.light, part);
    // The room that it can touch: along the piece at the middle, and as wide as it moves across.
    const float hw = max(max(o.z.z, o.z.w), 0.5) + 0.75;
    // No farther than the picture's own size beside it: a piece may be longer than any picture.
    const float far = 2.0 * (h->size.x + h->size.y), aside = abs(dot(0.5 * h->size - Bm, nm));
    const float va = min(max(max(abs(dot(sB0 - Bm, nm)), abs(dot(sB1 - Bm, nm))), max(abs(dot(sC0 - Cm, nm)), abs(dot(sC1 - Cm, nm)))) + hw, aside + far);
    const float vl = max(abs(dot(B1 - B0, um)), abs(dot(C1 - C0, um))) * 0.5 + hw;
    const float2 ta = float2(dot(ja.xy, um), dot(ja.xy, nm)), tb = float2(dot(jb.xy, um), dot(jb.xy, nm));
    const float side = (e & 2u) != 0u ? va : -va;
    // Its corners lie on the joints' planes; of one that lies along the piece rather than across it, as far out as the line reaches.
    float x0 = openB ? -vl : ta.x > 0.71 ? -side * ta.y / ta.x - 0.01 : -va;
    float x1 = openC ? vl : tb.x > 0.71 ? -side * tb.y / tb.x + 0.01 : va;
    x0 -= max(abs(o.way.x), abs(o.way.y)) / max(ta.x, 0.71), x1 += max(abs(o.way.z), abs(o.way.w)) / max(tb.x, 0.71);
    if (min(dot(u0, um), dot(u1, um)) < 0.0) {  // where it turns round, either end is on the other's side too
        const float more = max(max(abs(o.way.x), abs(o.way.y)), max(abs(o.way.z), abs(o.way.w))) + (openB || openC ? vl : 0.0);
        x0 -= more, x1 += more;
    }
    x0 -= cutB ? caps.x : 0.0, x1 += cutC ? caps.y : 0.0;
    const float from = dot(0.5 * h->size - Bm, um), len = dot(Cm - Bm, um);
    x0 = clamp(x0, from - far, from + far), x1 = clamp(len + x1, from - far, from + far);
    if (aside > far + va) return o;
    if (x1 < x0) x0 = x1 = 0.5 * (x0 + x1);  // the planes cross before they come so far out: a triangle holds what lies between them
    const float2 x = Bm + um * ((e & 1u) != 0u ? x1 : x0) + nm * side;
    o.at = float4(x.x / h->size.x * 2.0 - 1.0, 1.0 - x.y / h->size.y * 2.0, 0.5, 1.0);
    return o;
}

// ---- the pixel's square seen along a direction: the integral of its integral, a cubic by pieces, and the integral
struct Box { float p, q, k; };
Box square(float2 n) {
    const float a = max(abs(n.x), abs(n.y)), b = max(min(abs(n.x), abs(n.y)), 0.06);
    return {0.5 * (a + b), 0.5 * (a - b), 1.0 / (6.0 * a * b)};
}
float cube(float x) {
    x = max(x, 0.0);
    return x * x * x;
}
float area2(Box b, float x) {
    const float y = clamp(x, -b.p, b.p);
    return (cube(y + b.p) - cube(y + b.q) - cube(y - b.q)) * b.k + max(x - b.p, 0.0);
}
float area1(Box b, float x) {
    const float y = clamp(x, -b.p, b.p);
    const float3 m = max(float3(y + b.p, y + b.q, y - b.q), 0.0);
    return (m.x * m.x - m.y * m.y - m.z * m.z) * b.k * 3.0;
}
float strip(Box b, float d, float hw) { return area1(b, d + hw) - area1(b, d - hw); }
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
#ifdef THREADS
    float4 parts;     // the same of each of LINE_PARTS parts of that time
#endif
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
#ifdef THREADS
    // Over the middle, since what goes far may go there and back: in each half of the time.
    // Where it turns round its first joint is past its second in one of them; a line's own end is still past the pixel then.
    const float lastA = i.ja.z < -1e8 ? -ownA : ownA, firstB = i.jb.z > 1e8 ? -ownB : ownB;
    float2 owned[2];
    owned[0] = sideOf(i.l0.xy, i) > 0.0 ? ownedIn(0.0, 0.5, ownA, float2(i.way.x, 0.0), ownB, float2(i.way.z, 0.0)) : ownedIn(0.0, 0.5, firstB, float2(i.way.z, 0.0), lastA, float2(i.way.x, 0.0));
    owned[1] = sideOf(i.l1.xy, i) > 0.0 ? ownedIn(0.5, 1.0, ownA, float2(0.0, i.way.y), ownB, float2(0.0, i.way.w)) : ownedIn(0.5, 1.0, firstB, float2(0.0, i.way.w), lastA, float2(0.0, i.way.y));
    float t0 = owned[0].y > owned[0].x ? owned[0].x : owned[1].x, t1 = owned[1].y > owned[1].x ? owned[1].y : owned[0].y;
#else
    const float2 owned = ownedIn(0.0, 1.0, ownA, i.way.xy, ownB, i.way.zw);
    float t0 = owned.x, t1 = owned.y;
#endif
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
#ifdef THREADS
    // Where it is at each quarter of the time, on the parabola through the three.
    const float at[5] = { d0, 0.375 * d0 + 0.75 * dm - 0.125 * d1, dm, 0.375 * d1 + 0.75 * dm - 0.125 * d0, d1 };
    const float least = min(min(d0, d1), min(min(at[1], at[3]), dm)), most = max(max(d0, d1), max(max(at[1], at[3]), dm));
    float nearest = 1e30, near = 0.5 * (t0 + t1);
    float2 when_[4], halves[2] = { float2(2.0, -1.0), float2(2.0, -1.0) };
    [ForceUnroll] for (uint q = 0; q < 4u; ++q) {
        const float2 w = float2(max(max(owned[q / 2u].x, l0), max(0.25 * float(q), q >= 2u ? gap.y : 0.0)), min(min(owned[q / 2u].y, l1), min(0.25 * float(q + 1u), q < 2u ? gap.x : 1.0)));
        when_[q] = w;
        if (w.y <= w.x) continue;
        const float v = 4.0 * (at[q + 1u] - at[q]), from = at[q] + v * (w.x - 0.25 * float(q)), to = from + v * (w.y - w.x);
        if (min(abs(from), abs(to)) < nearest) nearest = min(abs(from), abs(to)), near = abs(from) < abs(to) ? w.x : w.y;
        if (max(from, to) <= -R || min(from, to) >= R) continue;
        const float2 cross = abs(v) > 1e-3 ? w.x + clamp((float2(-R, R) - from) / v, 0.0, w.y - w.x) : w;
        const float2 was = halves[q / 2u];
        halves[q / 2u] = float2(min(was.x, min(cross.x, cross.y)), max(was.y, max(cross.x, cross.y)));
    }
    float p0 = min(halves[0].x, halves[1].x), p1 = max(halves[0].y, halves[1].y);
    if (p1 < p0) p0 = p1 = near;
    if (twice && p0 < gap.x) p1 = min(p1, gap.x);
    // One that turns round, or goes through a point, shows as it is in the longer part of that time before the middle or after it.
    float2 then_ = float2(p0, p1);
    if (bends && p0 < p1) then_ = halves[0].y - halves[0].x >= halves[1].y - halves[1].x ? halves[0] : halves[1];
#else
    float p0 = t0, p1 = t1;
    if (abs(d1 - d0) > 1e-3) {
        const float q0 = (-R - d0) / (d1 - d0), q1 = (R - d0) / (d1 - d0);
        p0 = clamp(min(q0, q1), t0, t1), p1 = clamp(max(q0, q1), t0, t1);
    }
    const float2 then_ = float2(p0, p1);
#endif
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
#ifdef THREADS
    if (when_[0].x <= 0.0 && when_[0].y >= 0.25 && when_[1].y >= 0.5 && when_[2].x <= 0.5 && when_[2].y >= 0.75 && when_[3].x <= 0.75 && when_[3].y >= 1.0 && max(abs(d1 - d0), abs(dm - 0.5 * (d0 + d1))) < 0.25) o.parts = float4(swept(b, d0, d1, 0.5 * w));
    else
        [ForceUnroll] for (uint q = 0; q < LINE_PARTS; ++q) {  // each on one side of the middle
            const float from = when_[q].x, to = when_[q].y;
            if (to <= from) continue;
            const float v = 4.0 * (at[q + 1u] - at[q]);
            const float2 h = float2(at[q] - 0.25 * float(q) * v, v);  // its way in that quarter
            const float part = swept(b, h.x + h.y * from, h.x + h.y * to, 0.5 * w) * 4.0 * (to - from);
            // Its line's other pieces pass there before it and after it. Over one another they leave what the line as a whole leaves, of which this
            // piece has its share.
            const float first = max(max(l0, 0.25 * float(q)), q >= 2u ? gap.y : 0.0), last = min(min(l1, 0.25 * float(q + 1u)), q < 2u ? gap.x : 1.0);
            const float whole = last - first > to - from ? min(swept(b, h.x + h.y * first, h.x + h.y * last, 0.5 * w) * 4.0 * (last - first), 0.98) : part;
            o.parts[q] = whole > part ? 1.0 - pow(1.0 - whole, part / whole) : part;
        }
    if (disc >= 0.0) o.parts = lerp(share * o.parts, disc * saturate(4.0 * float4(when_[0].y - when_[0].x, when_[1].y - when_[1].x, when_[2].y - when_[2].x, when_[3].y - when_[3].x)), wide);
    else o.parts *= share;
    o.c = dot(o.parts, float4(0.25));
#else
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
#endif
    o.thin = hw / r;
    const float thin = o.thin * (len < 1.0 ? lerp(o.thin, 1.0, len) : 1.0);  // a point is small both ways
    o.c *= thin;
#ifdef THREADS
    o.parts *= thin;
#endif
    o.much = o.high = 1.0;
    if (thin > 0.0) {
        float both;
#ifndef THREADS
        const float least = min(d0, d1), most = max(d0, d1);
#endif
        inAll(b, 0.5 * (least + most), d1 < d0 ? least - most : most - least, 0.5 * (a0 + a1), a1 - a0, 0.5 * (i.ends.x + i.ends.y), r, kind, o.c / thin, l1 - l0, o.area, both, o.high);
        if (g.head->steps > 1u) o.much = o.c / thin / both;
    }
    // What a line is thinner than a pixel, light has less of at each place, and what is shown has fewer places.
    if (g.shown != 0u) o.area *= thin;
    o.during = float2(p0, p1), o.when = 0.5 * (p0 + p1), o.off = then(d0, dm, d1, o.when);
    o.s = saturate(at_ / max(then(i.jb.w, i.ja.w, i.more.x, tm, bends), 1e-3));
#ifdef THREADS
    o.goes = most - least;
#else
    o.goes = abs(d1 - d0);
#endif
    o.slides = s1 / max(i.more.x, 1e-3) - s0 / max(i.jb.w, 1e-3);
    return o;
}
// How much of it is in sight, and of the pixel's places how many see it as long as any does; of its light, what comes through lit glass before it;
// how much of it what is shown before it leaves open; and of all that the pixel shows without it while it passes, how much is of what it hides:
// 1 where that is what it shows anyway.
struct Sight { float seen, places, through, open, part; };
#ifndef THREADS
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
#else
Sight sight(Piece i, Cover k, float2 x, float z);
#endif
float3 decoded(float3 c) { return select(c <= 0.04045, c / 12.92, pow((max(c, 0.04045) + 0.055) / 1.055, 2.4)); }
struct Out {
#ifdef THREADS
    float4 light0 : SV_Target0, light1 : SV_Target1, light2 : SV_Target2, light3 : SV_Target3;  // in each part of the time what it sends, and how much it covers
    float4 more : SV_Target4;
#else
    float4 light : SV_Target0;  // what it sends, and how much it covers
    float4 more : SV_Target1;   // Cover's `high` and `much`, or Sight's `part`, and the distance, each times the last, the area
#endif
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
#ifndef THREADS
    if (g.air != nullptr && g.shown == 0u) {
        const Air o = airOver(airSum(g.air, x, z));
        c.rgb *= o.left;
        if (hides) c.rgb += o.light;
    }
#endif
    Out o;
#ifdef THREADS
    const float4 each = saturate(k.parts) * c.a * seen;
    o.light0 = float4(min(c.rgb * each.x, 65024.0), hides ? each.x : 0.0), o.light1 = float4(min(c.rgb * each.y, 65024.0), hides ? each.y : 0.0);
    o.light2 = float4(min(c.rgb * each.z, 65024.0), hides ? each.z : 0.0), o.light3 = float4(min(c.rgb * each.w, 65024.0), hides ? each.w : 0.0);
#else
    o.light = float4(min(c.rgb * a, 65024.0), hides ? a : 0.0);
#endif
    // The opacity of one that covers is a share of the picture, as a surface's is; of one that only adds it is a share of its light.
    const float area = saturate(k.area) * in.places * in.open * (hides ? c.a : 1.0);
    // Before what it touches, by half of its width and what a half can't tell.
    const float before = (z - max(lerp(i.z.z, i.z.w, k.s), 0.5) * (g.head->perspective != 0u ? z : 1.0) / lineCamera(g.head, g.step).focal) * 0.999;
#ifdef THREADS
    k.much = in.part;
#endif
    o.more = float4(min(k.high, 1e3), min(k.much, 1e3), clamp(before, 0.0, 65024.0), 1.0) * area;
    return o;
}
