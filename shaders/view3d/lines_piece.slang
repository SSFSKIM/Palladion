// A straight piece of a line in space (engine.lines): which pixels are its, and where it is while they see it. What a view draws them by
// (lines_draw.slang), and what a shutter that is looked up in few views does (lines_tiles.slang).
#pragma once
#include "lines.h.slang"
#include "../tier1/half16.slang"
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
// The point that comes k-th in the order in which they are laid.
uint lineAt(LinesHead* h, uint step, uint k) { return step * h->points + (h->ordered != 0u ? ((uint*)h)[h->orderAt + step * h->points + k] : k); }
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

// Where a piece's ends stand: at the middle, at the opening and at the close; there, too, where its line crosses their cross-sections. And which way
// it goes: at the middle, at the opening and at the close.
struct Stand {
    float2 Bm, Cm, B0, C0, B1, C1, sB0, sC0, sB1, sC1, um, u0, u1;
    float2 caps;          // how far past the nearest distance that is seen the caps go, of an end that lies there
    bool cutB, cutC;      // it does
    bool openB, openC;    // nothing of its line joins it there, or what does goes back the way it came
    float2 goes;          // how much farther away the line is at the close than at the opening on either end's cross-section, over how far that is in the middle
    uint there;           // LinePoint's, of both rows
    float seen;           // the share of the shutter that its line is seen for
    uint b, c;            // its two rows' points
    bool2 own;            // whether what the picture knows of either end's way is that row's own, though it may be behind the camera at first or at last
};
// From when to when it is there, one time after another, and how many those are: of more than four the last has all that is left.
uint timesThere(LinesHead* h, Stand s, out float2 times[4]) {
    times = { float2(0.0, 1.0), float2(0.0), float2(0.0), float2(0.0) };
    if (s.there == LINE_ALWAYS) return 1u;
    uint left = s.there, n = 0u;
    [loop] while (left != 0u && n < 4u) {
        const uint from = firstbitlow(left), to = n == 3u ? firstbithigh(left) + 1u : from + firstbitlow(~(left >> from));
        times[n++] = seenFor(float2(from, to) / float(min(h->given, 32u)), s.seen);
        left = to < 32u ? left & 0xFFFFFFFFu << to : 0u;
    }
    return n;
}
// The piece from the k-th point on, in the order in which they are laid. False: there is none.
bool pieceOf(LinesHead* h, uint step, uint shown, uint k, out Piece o, out Stand s) {
    o = (Piece)0, s = (Stand)0;
    o.at = kNotInIt;
    const uint i = lineAt(h, step, k);
    const LinePoint b = linePoints(h)[i];
    if (b.width < 0.0) return false;
    const LineSlid sb = lineSlid(h)[i];
    const LineDraw d = lineDraw(h, sb);
    if (d.shown != shown || sb.whole[0] < 0.0) return false;
    const bool closed = lineRound(sb), dot_ = b.last == b.first;
    if (i == b.last && !closed && !dot_) return false;
    const uint inext = dot_ ? i : i < b.last ? i + 1u : b.first, ibefore = i > b.first ? i - 1u : closed ? b.last : i;
    const uint iafter = inext == i ? i : inext < b.last ? inext + 1u : closed ? b.first : inext;
    const LinePoint c = linePoints(h)[inext];
    const LineSlid sc = lineSlid(h)[inext];
    const LineCamera camera = lineCamera(h, step);
    const float near = camera.near;
    // What goes behind the camera ends at the nearest distance that is seen, and there it neither slides nor joins.
    const float3 bmid = v3(b.pm), cmid = v3(c.pm);
    float3 bm = bmid, cm = cmid;
    float2 off;
    if (!cutOff(bm, cm, near, off) || !(min(bm.z, cm.z) >= 0.5 * near)) return false;
    const float2 Bm = pixelOf(h, bm), Cm = pixelOf(h, cm), part = float2(off.x, 1.0 - off.y);
    const Pose opens = poseOf(h, v3(b.p0), v3(c.p0), bmid, cmid, near, Bm, Cm, bm.z + cm.z), shuts = poseOf(h, v3(b.p1), v3(c.p1), bmid, cmid, near, Bm, Cm, bm.z + cm.z);
    const float2 B0 = opens.b, C0 = opens.c, B1 = shuts.b, C1 = shuts.c;
    s.there = b.there & c.there, s.seen = d.blur;
    if (inext < i && (d.flags & LINE_COMES) != 0u)  // the last row is joined to the first while none of them is missing
        [loop] for (uint r = b.first; r <= b.last && s.there != 0u; ++r) s.there &= linePoints(h)[r].there;
    if (s.there == 0u) return false;
    const float2 is = s.there == LINE_ALWAYS ? float2(0.0, 1.0) : seenFor(float2(firstbitlow(s.there), firstbithigh(s.there) + 1u) / float(min(h->given, 32u)), s.seen);
    o.during = float2(max(is.x, 0.5 * opens.late), min(is.y, 1.0 - 0.5 * shuts.late));
    if (o.during.y <= o.during.x) return false;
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
    const float part_ = 1.0 / float(h->steps), blur = 0.5 * (b.blur + c.blur);
    o.more = float4(distance(sB1, sC1), 0.5 * (shuts.z - opens.z), 0.5 + blur * ((float(step) + 0.5) * part_ - 0.5), 0.5 * blur * part_);
    o.ca = float4(unpackHalf2(b.color[0]), unpackHalf2(b.color[1])), o.cb = float4(unpackHalf2(c.color[0]), unpackHalf2(c.color[1]));
    o.tint = float4(d.color[0], d.color[1], d.color[2], d.color[3]), o.flags = d.flags | (first ? 0u : JOINED_FIRST) | (last ? 0u : JOINED_LAST);
    o.light = float4(b.light, c.light, part);
    const bool far = h->perspective == 0u;
    const float2 awayB = far ? v2(sb.near) : 1.0 / max(v2(sb.near), 1e-20), awayC = far ? v2(sc.near) : 1.0 / max(v2(sc.near), 1e-20);
    const float2 goes = float2(cutB || opens.cut.x || shuts.cut.x ? o.more.y : awayB.y - awayB.x, cutC || opens.cut.y || shuts.cut.y ? o.more.y : awayC.y - awayC.x) / o.z.xy;
    s = { Bm, Cm, B0, C0, B1, C1, sB0, sC0, sB1, sC1, um, u0, u1, caps, cutB, cutC, openB, openC, goes, s.there, s.seen, i, inext,
          { !cutB && (!opens.cut.x || opens.late > 0.0) && (!shuts.cut.x || shuts.late > 0.0), !cutC && (!opens.cut.y || opens.late > 0.0) && (!shuts.cut.y || shuts.late > 0.0) } };
    return true;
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
