// Lines in space, each straight piece drawn once for the whole shutter. A pixel's middle belongs to one piece of a curve (the planes that halve
// the angle at its joints, at the middle of the shutter), so a curve neither doubles nor gaps. The piece answers for how much of the pixel and of
// the shutter its line covers: the pixel's square, the line's width and the way it moves across itself are three boxes laid over one another, whose
// integral is a cubic by pieces. Where the curve ends, the ends cut the time.
#include "lib.slang"
#include "look.slang"
#ifndef PASSES      // drawn so many times, at moments, in place of the closed form (for comparison)
#define PASSES 1
#endif
#ifndef SLIDES
#define SLIDES 2
#endif
#ifndef INSTANTS    // at how many instants of its passage a line asks whether something stands before it
#define INSTANTS 4
#endif
struct Pt { float4 p0, p1, c; float2 arc, whole; uint2 ends; };      // ends: its curve's first and last point
struct Slid { float2 a0, a1, arc; };      // where the curve meets this point's cross-section at the opening and at the close, and how far along itself that is
struct Pc { uint4 q; };     // the point before, its two ends, the point after
struct Push { Pt* pts; Pc* pcs; float4* back; float4* depth; float4* panes; uint w, h, npane, flags; float2 solid; float scale, haze; float3 hcol; uint t0, t1, to; float3 bg; uint n, t3; Slid* slid; };
[[vk::push_constant]] ConstantBuffer<Push> g;
static const float TINY = 1e-6;
struct V {
    float4 at : SV_Position;
    nointerpolation float4 l0 : A0;        // the line at the opening: its normal's angle as (n.x, n.y), distance of the origin, along-offset
    nointerpolation float4 l1 : A1;        // at the close
    nointerpolation float3 ja : A2;        // the planes of its joints at the middle
    nointerpolation float3 jb : A3;
    nointerpolation float4 ends : A4;      // the whole curve's length at both, and the way from its start to this piece's
    nointerpolation float4 z : A5;         // depth at both ends of the piece (middle), half widths there
    nointerpolation float4 len : A6;       // this piece's length at both and at the middle; how the depth moves
    nointerpolation float4 ca : A7;
    nointerpolation float4 cb : A8;
};
float2 across(float2 u) { return float2(-u.y, u.x); }
float2 way(float2 a, float2 b, float2 other) { const float2 d = b - a; const float l = length(d); return l > 0.02 ? d / l : other; }
float3 joint(float2 a, float2 b, float2 c) {     // the plane through b that halves the angle of a, b, c; the same numbers for both pieces
    const float2 u = b - a, v = c - b; const float lu = length(u), lv = length(v); float2 m = u / max(lu, TINY) + v / max(lv, TINY);
    if (lu < 1e-3) m = v; else if (lv < 1e-3) m = u;
    const float l = length(m); m = l > 1e-3 ? m / l : u / max(lu, TINY); return float3(m, dot(m, b));
}
#if PASSES > 1
float moment(uint i) { return (float(i) + 0.5) / float(PASSES); }
#endif
// A curve that runs along itself shows at one place of the picture one stretch of itself after the other. So a point looks where the curve stands on
// its cross-section at the opening and at the close: that much farther along as the point itself has run.
float2 at(uint i, uint j) { return (j == 0 ? g.pts[i].p0.xy : g.pts[i].p1.xy) * g.scale; }
float arcAt(uint i, uint j) { return g.pts[i].arc[j] * g.scale; }
float2 along(uint first, uint last, uint j, float s) {
    uint lo = first, hi = last; while (hi - lo > 1) { const uint m = (lo + hi) / 2; if (arcAt(m, j) <= s) lo = m; else hi = m; }
    const float a = arcAt(lo, j), b = arcAt(hi, j); const float2 p = at(lo, j), q = at(hi, j); return b - a > 1e-3 ? p + (q - p) * ((s - a) / (b - a)) : p;
}
[shader("compute")] [numthreads(64, 1, 1)]
void slide(uint3 id : SV_DispatchThreadID) {
    if (id.x >= g.n) return; const uint i = id.x; const Pt p = g.pts[i]; const float2 a0 = at(i, 0), a1 = at(i, 1); const uint b = max(i, p.ends.x + 1) - 1, e = min(i + 1, p.ends.y);
    Slid o; o.a0 = a0, o.a1 = a1, o.arc = p.arc * g.scale; const float2 d = at(e, 0) + at(e, 1) - at(b, 0) - at(b, 1); const float l = length(d);
    if (l > 1e-2 && max(p.whole.x, p.whole.y) * g.scale >= 1.0) {      // two steps, since the way across turns with the curve
        const float2 m = 0.5 * (a0 + a1), u = d / l; float s0 = o.arc.x, s1 = o.arc.y;
        for (uint k = 0; k < SLIDES; ++k) { s0 += dot(m - o.a0, u), s1 += dot(m - o.a1, u); o.a0 = along(p.ends.x, p.ends.y, 0, s0), o.a1 = along(p.ends.x, p.ends.y, 1, s1); }
        o.arc = float2(s0, s1);
    }
    g.slid[i] = o;
}
[shader("vertex")]
V main_vs(uint v : SV_VertexID) {
    const uint k = v / 6, c = v % 6, e = c < 3 ? c : c == 3 ? 2 : c == 4 ? 1 : 3; const Pc pc = g.pcs[k / PASSES]; Pt P[4]; for (uint i = 0; i < 4; ++i) P[i] = g.pts[pc.q[i]];
    const float s = g.scale; Slid S1 = g.slid[pc.q.y], S2 = g.slid[pc.q.z];
#if PASSES > 1
    { const float t = moment(k % PASSES); for (uint i = 0; i < 4; ++i) { P[i].p0 = lerp(P[i].p0, P[i].p1, t), P[i].p1 = P[i].p0; P[i].arc = lerp(P[i].arc.x, P[i].arc.y, t), P[i].whole = lerp(P[i].whole.x, P[i].whole.y, t); } S1.a0 = S1.a1 = P[1].p0.xy * s, S2.a0 = S2.a1 = P[2].p0.xy * s, S1.arc = P[1].arc * s, S2.arc = P[2].arc * s; }
#endif
    const float2 a0 = P[1].p0.xy * s, b0 = P[2].p0.xy * s, a1 = P[1].p1.xy * s, b1 = P[2].p1.xy * s, am = (a0 + a1) * 0.5, bm = (b0 + b1) * 0.5;
    const float2 mv = (a1 + b1 - a0 - b0) * 0.5; const float whole = max(P[1].whole.x, P[1].whole.y) * s;
    float2 um = way(am, bm, float2(0)); const bool spot = whole < 0.5 || dot(um, um) == 0;
    if (spot) um = way((P[0].p0.xy + P[0].p1.xy) * s * 0.5, (P[3].p0.xy + P[3].p1.xy) * s * 0.5, length(mv) > 0.02 ? normalize(mv) : float2(1, 0));
    if (whole < 0.5) um = length(mv) > 0.02 ? normalize(mv) : float2(1, 0);
    const float2 u0 = whole < 0.5 ? um : way(S1.a0, S2.a0, um), u1 = whole < 0.5 ? um : way(S1.a1, S2.a1, um), n0 = across(u0), n1 = across(u1);
    V o; o.l0 = float4(n0, dot(n0, S1.a0), dot(u0, S1.a0)), o.l1 = float4(n1, dot(n1, S1.a1), dot(u1, S1.a1));
    const bool first = pc.q.x == pc.q.y, last = pc.q.w == pc.q.z;
    o.ja = joint((P[0].p0.xy + P[0].p1.xy) * s * 0.5, am, bm), o.jb = joint(am, bm, (P[3].p0.xy + P[3].p1.xy) * s * 0.5);
    if (first) o.ja = float3(0, 0, 1e9) * -1; if (last) o.jb = float3(0, 0, 1e9);
    o.ends = float4(P[1].whole * s, S1.arc); o.len = float4(length(b0 - a0), length(b1 - a1), length(bm - am), (P[1].p1.z + P[2].p1.z - P[1].p0.z - P[2].p0.z) * 0.5);
    o.z = float4((P[1].p0.z + P[1].p1.z) * 0.5, (P[2].p0.z + P[2].p1.z) * 0.5, (P[1].p0.w + P[1].p1.w) * 0.25 * s, (P[2].p0.w + P[2].p1.w) * 0.25 * s);
    o.ca = P[1].c, o.cb = P[2].c;
    // the room it can touch: along the piece at the middle, and as wide as it moves across
    const float2 nm = across(um); const float hw = max(max(o.z.z, o.z.w), 0.5) + 0.75; const float va = max(max(abs(dot(S1.a0 - am, nm)), abs(dot(S1.a1 - am, nm))), max(abs(dot(S2.a0 - bm, nm)), abs(dot(S2.a1 - bm, nm)))) + hw, vl = max(abs(dot(a1 - a0, um)), abs(dot(b1 - b0, um))) * 0.5 + hw;
    const float2 ta = float2(dot(o.ja.xy, um), dot(o.ja.xy, nm)), tb = float2(dot(o.jb.xy, um), dot(o.jb.xy, nm)); const float side = (e & 2) != 0 ? va : -va;
    // the corners lie on the joints' planes, but not farther out than the line could reach
    float x0 = first ? -vl : ta.x > 0.2 ? clamp(-side * ta.y / ta.x, -va, va) - 0.01 : -va, x1 = last ? vl : tb.x > 0.2 ? clamp(-side * tb.y / tb.x, -va, va) + 0.01 : va;
    const float2 x = (e & 1) != 0 ? bm + um * x1 + nm * side : am + um * x0 + nm * side;
    o.at = float4(x / float2(g.w, g.h) * 2.0 - 1.0, 0.5, 1); if (min(P[1].p0.z, min(P[2].p0.z, min(P[1].p1.z, P[2].p1.z))) < 0.02) o.at = float4(0, 0, -1, 1);
    return o;
}
// ---- the pixel's square seen along a direction: the integral of its integral (cubic by pieces), and the integral
struct Box { float p, q, k; };
Box square(float2 n) { const float a = max(abs(n.x), abs(n.y)), b = max(min(abs(n.x), abs(n.y)), 0.06); Box o; o.p = 0.5 * (a + b), o.q = 0.5 * (a - b), o.k = 1.0 / (6.0 * a * b); return o; }
float cube(float x) { x = max(x, 0.0); return x * x * x; }
float area2(Box b, float x) {    // zero far below, x far above
    const float y = clamp(x, -b.p, b.p); return (cube(y + b.p) - cube(y + b.q) - cube(y - b.q)) * b.k + max(x - b.p, 0.0);
}
float area1(Box b, float x) { const float y = clamp(x, -b.p, b.p); const float3 m = max(float3(y + b.p, y + b.q, y - b.q), 0.0); return (m.x * m.x - m.y * m.y - m.z * m.z) * b.k * 3.0; }
float strip(Box b, float d, float hw) { return area1(b, d + hw) - area1(b, d - hw); }
// the mean over the way from d0 to d1 of how much of the square a strip covers
float swept(Box b, float d0, float d1, float hw) {
    const float v = d1 - d0; if (abs(v) < 0.08) return strip(b, 0.5 * (d0 + d1), hw);
    return ((area2(b, d1 + hw) - area2(b, d1 - hw)) - (area2(b, d0 + hw) - area2(b, d0 - hw))) / v;
}
float cap(float x, float r) { x = clamp(x, -r, r); return x * sqrt(max(r * r - x * x, 0.0)) + r * r * asin(clamp(x / r, -1.0, 1.0)); }     // half a disc's area up to x, from its middle
float upto(float x, float len, float r) { return x < 0 ? cap(x, r) + PI2 * r * r : x < len ? PI2 * r * r + 2 * r * x : PI2 * r * r + 2 * r * len + cap(x - len, r); }
struct Cover { float c, tau, s, t; float2 span; };
Cover covers(V i, float2 x) {
    Cover o; o.c = 0;
    if (dot(i.ja.xy, x) < i.ja.z || dot(i.jb.xy, x) >= i.jb.z) return o;       // another piece's
    float d0 = dot(i.l0.xy, x) - i.l0.z, d1 = dot(i.l1.xy, x) - i.l1.z; const float s0 = dot(float2(i.l0.y, -i.l0.x), x) - i.l0.w, s1 = dot(float2(i.l1.y, -i.l1.x), x) - i.l1.w;
    const float f = saturate(0.5 * (s0 + s1) / max(i.len.z, 1e-3)), hw = lerp(i.z.z, i.z.w, f), r = max(hw, 0.5); o.s = f;
    const Box b = square(normalize(i.l0.xy + i.l1.xy));
    // when the curve's own ends are past the pixel
    const float a0 = s0 + i.ends.z, a1 = s1 + i.ends.w, e0 = i.ends.x - a0, e1 = i.ends.y - a1; float t0 = 0, t1 = 1; const float R = r + 0.5;     // way from the start, way to the end
    { const float v = a1 - a0; if (a0 + R < 0 && a1 + R < 0) return o; if (a0 + R < 0) t0 = max(t0, (-R - a0) / v); else if (a1 + R < 0) t1 = min(t1, (-R - a0) / v); }
    { const float v = e1 - e0; if (e0 + R < 0 && e1 + R < 0) return o; if (e0 + R < 0) t0 = max(t0, (-R - e0) / v); else if (e1 + R < 0) t1 = min(t1, (-R - e0) / v); }
    if (t1 <= t0) return o;
    const float tm = 0.5 * (t0 + t1), am = lerp(a0, a1, tm), len = lerp(i.ends.x, i.ends.y, tm), half = 0.5 * max(1.0, abs(a1 - a0) * (t1 - t0));
    float w = 2 * r; const bool atEnd = am < r + half || len - am < r + half;
    if (atEnd) w = (upto(am + half, len, r) - upto(am - half, len, r)) / (2 * half);
    const float da = lerp(d0, d1, t0), db = lerp(d0, d1, t1); o.c = swept(b, da, db, 0.5 * w) * (t1 - t0) * (hw / r); const float thin = (hw / r) * (len < 1.0 ? lerp(hw / r, 1.0, len) : 1.0); o.c *= len < 1.0 ? lerp(hw / r, 1.0, len) : 1.0;
    // for how much of the shutter a place under it is under it
    const float vc = abs(d1 - d0), va = abs(a1 - a0), W = 2 * r; const float across_ = vc > W ? (W / vc) * (1 - W / (3 * vc)) : 1 - vc / (3 * W); o.tau = min(across_, min(1.0, (max(i.ends.x, i.ends.y) + W) / max(va, 1e-3))) * thin;
    // the instants of its passage
    const float vs = d1 - d0; float p0 = t0, p1 = t1; if (abs(vs) > 1e-3) { const float x0 = (-R - d0) / vs, x1 = (R - d0) / vs; p0 = clamp(min(x0, x1), t0, t1), p1 = clamp(max(x0, x1), t0, t1); } o.span = float2(p0, p1); o.t = 0.5 * (p0 + p1); return o;
}
struct Out { float4 light : SV_Target0; float4 more : SV_Target1; };
float hidden(V i, Cover o, float2 x) {     // how much of its passage, and of the pixel's places, it is in sight
    const float z = lerp(i.z.x, i.z.y, o.s); float seen = 0;
    for (uint k = 0; k < INSTANTS; ++k) { const float t = lerp(o.span.x, o.span.y, (float(k) + 0.5) / float(INSTANTS)) - 0.5; const int2 q = clamp(int2(floor((x - g.solid * g.scale * t) / g.scale)), 0, int2(float2(g.w, g.h) / g.scale) - 1); const float4 d = g.depth[q.y * int(float(g.w) / g.scale) + q.x]; seen += dot(float4(z + i.len.w * t < d), 0.25); }
    return seen / float(INSTANTS);
}
[shader("fragment")]
Out main_fs(V i) {
    Out o; Cover k = covers(i, i.at.xy); if (k.c <= 0) discard; k.c *= hidden(i, k, i.at.xy) / float(PASSES); if (k.c <= 0) discard;
    const float4 c = lerp(i.ca, i.cb, k.s); const float a = saturate(k.c) * c.a, z = lerp(i.z.x, i.z.y, k.s); float3 l = c.rgb; if (g.haze > 0) { const float D = exp(-g.haze * z); l = l * D + g.hcol * (1 - D); }
    o.light = float4(l * a, a); o.more = float4(k.tau * a, z * a, 0, a); return o;
}
// ---- the pixel put together: what lies behind, the lines, a pane before or behind them
float3 place(float4 b, float3 L, float W) {      // the root's picture at a place: light and how much it covers, before what is shown as it is
    const float3 S = b.rgb * (1 - W) + L; const float w = saturate(b.a * (1 - W) + W); const float3 k = saturate(g.bg); return (1 - w) * g.bg + (1 - k) * developed(DEVELOP_FILM, S) + k * w * developed(DEVELOP_FILM, S / max(w, 1e-6));
}
[shader("compute")] [numthreads(8, 8, 1)]
void resolve(uint3 id : SV_DispatchThreadID) {
    if (id.x >= g.w || id.y >= g.h) return; const uint2 q = uint2(float2(id.xy) / g.scale); const uint at = q.y * uint(float(g.w) / g.scale) + q.x;
    float4 back = g.back[at]; float4 l = T2[g.t0].Load(int3(id.xy, 0)), m = T2[g.t1].Load(int3(id.xy, 0)); const float2 x = (float2(id.xy) + 0.5) / g.scale; float3 c;
    if (l.a <= 0) c = place(back, 0, 0);
    else {
        const float over_ = max(l.a, 1.0); l /= over_, m /= over_; const float tau = clamp(m.x / l.a, 1e-3, 1.0), A = (g.flags & 1) != 0 ? 1.0 : min(1.0, l.a / tau), z = m.y / l.a; float3 L = l.rgb / A; float W = l.a / A; float3 L0 = 0; float W0 = 0;
        // panes, which the picture behind already holds: a pane before the lines dims them and nothing else changes
        for (uint p = 0; p < g.npane; ++p) { const float4 r = g.panes[3 * p]; const float4 zc = g.panes[3 * p + 1]; const float al = g.panes[3 * p + 2].x; if (x.x >= r.x && x.x < r.z && x.y >= r.y && x.y < r.w && zc.x < z) { const float D = exp(-g.haze * zc.x); const float3 pl = al * (zc.yzw * D + g.hcol * (1 - D)); back.rgb = (back.rgb - pl) / (1 - al); L = L * (1 - al), L0 = L0 * (1 - al) + pl; back.rgb *= (1 - al); 
            c = 0; const float3 S1 = back.rgb * (1 - W) + L + L0, S0 = back.rgb + L0; c = A * place(float4(S1, 1), 0, 0) + (1 - A) * place(float4(S0, 1), 0, 0); O2[g.to][id.xy] = float4(c, 1); return; } }
        c = A * place(back, L, W) + (1 - A) * place(back, 0, 0);
    }
    O2[g.to][id.xy] = float4(c, 1);
}
