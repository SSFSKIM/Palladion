// Many soft copies, each a flat picture: one quad a copy that covers its way through one slice of the shutter (SLICES of them, a target each), far to near with the raster's blending.
// At a pixel the way of the picture under it is a straight stretch in the picture's own coordinates, or PARTS of them. How much of that stretch lies in the picture, softened by the pixel's square, is worked
// out in closed form; the picture is read once along it by the sampler's anisotropic filter.
#include "lib.slang"
#include "look.slang"
#ifdef T_PLAIN      // for timing: one plain read of the mip that fits
#define READ(at, a, c) SampleGrad(smp[3], at, c, c)
#else
#define READ(at, a, c) SampleGrad(smp[3], at, a, c)
#endif
#ifndef PARTS
#define PARTS 1
#endif
#ifndef STILL       // 1: nothing moves within the shutter
#define STILL 0
#endif
#ifndef ACROSS      // the sampler's tent over a texel of b pixels spreads by b b / 4, the pixel's square by 1 / 12: b = 0.577
#define ACROSS 0.577
#endif
#ifndef ALONG
#define ALONG 1.0
#endif
#ifndef LOW
#define LOW 1
#endif
#ifndef LEAST
#define LEAST 4.0
#endif
#ifndef HEAVY       // behind what is so opaque a plain read is enough
#define HEAVY 0.996
#endif
#ifndef CORE        // from which opacity on a copy parts what lies before it from what lies behind
#define CORE 0.5
#endif
struct Key { float3 a, b, c, col; };
struct Own { float op, pic, plus, pad; };
struct Push { Key* keys; Own* own; uint* order; float4* back; float4* depth; float4* mid; uint w, h, nkeys, slice, slices, pics; float2 middle; float focal; uint flags; float3 bg; uint to; uint n; uint coarse, coarseOut, weight, reach; float texel; uint from[8]; };
[[vk::push_constant]] ConstantBuffer<Push> g;
static const uint NOHIDE = 1; static const float NEAR = 0.02;     // depth is NEAR over the distance
struct V {
    precise float4 at : SV_Position;
    noperspective float3 q[PARTS + 1] : Q;     // the picture's coordinates and 1, over the depth: planes over the pixels
    nointerpolation float4 col : C;
    nointerpolation uint2 what : W;            // the picture; whether it is light alone
};
Key pose(uint i, float t) {
    Key* k = g.keys + i * g.nkeys; Key o;
    if (g.nkeys == 3) { const float a = (1 - t) * (1 - 2 * t), b = 4 * t * (1 - t), c = t * (2 * t - 1); o.a = k[0].a * a + k[1].a * b + k[2].a * c, o.b = k[0].b * a + k[1].b * b + k[2].b * c, o.c = k[0].c * a + k[1].c * b + k[2].c * c, o.col = k[0].col * a + k[1].col * b + k[2].col * c; return o; }
    const float x = t * float(g.nkeys - 1); const uint j = min(uint(x), g.nkeys - 2); const float u = x - float(j); o.a = lerp(k[j].a, k[j + 1].a, u), o.b = lerp(k[j].b, k[j + 1].b, u), o.c = lerp(k[j].c, k[j + 1].c, u), o.col = lerp(k[j].col, k[j + 1].col, u); return o;
}
float2 onto(float3 p) { return p.xy / p.z * g.focal + g.middle; }
float3x3 inverseOf(Key k) {     // rows: what a pixel (x, y, 1) is taken to
    const float3 r0 = cross(k.b, k.c), r1 = cross(k.c, k.a), r2 = cross(k.a, k.b); float det = dot(k.a, r0); const float least = 1e-3 * length(r2) * length(k.c); if (abs(det) < least) det = det < 0 ? -least : least;
    const float3x3 m = float3x3(r0, r1, r2) / det; float3x3 o; for (uint i = 0; i < 3; ++i) o[i] = float3(m[i].xy / g.focal, m[i].z - dot(m[i].xy, g.middle) / g.focal); return o;
}
float partTime(uint i) { return (float(g.slice) + float(i) / float(PARTS)) / float(g.slices); }
[shader("vertex")]
V main_vs(uint v : SV_VulkanVertexID) {
    const uint i = g.order[v / 6], c = v % 6, e = c < 3 ? c : c == 3 ? 2 : c == 4 ? 1 : 3; V o; const Own own = g.own[i];
    if ((g.flags & 16) != 0) {      // the weighing: what is small has no depth to speak of and hides little
        const Key k = pose(i, STILL ? 0.5 : (float(g.slice) + 0.5) / float(g.slices)); if (own.plus > 0.5 || own.op < CORE || max(dot(k.a, k.a), dot(k.b, k.b)) * g.focal * g.focal < k.c.z * k.c.z * LEAST * LEAST) { o = (V)0; o.at = float4(0, 0, -1, 1); return o; }
    }
    float2 p[(PARTS + 1) * 4]; float near = 1e9; float3x3 inv[PARTS + 1]; Key mid = {};
    for (uint j = 0; j <= PARTS; ++j) {
#if STILL
        const Key k = pose(i, 0.5);
#else
        const Key k = pose(i, partTime(j));
#endif
        inv[j] = inverseOf(k); for (uint q = 0; q < 4; ++q) { const float3 x = k.c + ((q & 1) != 0 ? k.a : 0) + ((q & 2) != 0 ? k.b : 0); near = min(near, x.z), p[j * 4 + q] = onto(x); }
        mid.col += k.col / float(PARTS + 1);
    }
    // a rectangle round all of it: along its way where that is the longer, else along its longer side
    const float2 m0 = (p[0] + p[3]) * 0.5, m1 = (p[PARTS * 4] + p[PARTS * 4 + 3]) * 0.5, ea = p[1] - p[0], eb = p[2] - p[0], go = m1 - m0; const float la = dot(ea, ea), lb = dot(eb, eb), lg = dot(go, go); const float2 d = lg > max(la, lb) ? go : la > lb ? ea : eb; const float l = length(d); const float2 best = l < 1e-3 ? float2(1, 0) : d / l; float2 lo = 1e9, hi = -1e9;
    for (uint q = 0; q < (PARTS + 1) * 4; ++q) { const float2 x = float2(dot(p[q], best), dot(p[q], float2(-best.y, best.x))); lo = min(lo, x), hi = max(hi, x); }
    lo -= 0.7, hi += 0.7;
    const float2 x = float2((e & 1) != 0 ? hi.x : lo.x, (e & 2) != 0 ? hi.y : lo.y), at = best * x.x + float2(-best.y, best.x) * x.y;
    for (uint j = 0; j <= PARTS; ++j) o.q[j] = mul(inv[j], float3(at, 1));
    const float deep = PARTS % 2 == 0 ? o.q[PARTS / 2].z : 0.5 * (o.q[PARTS / 2].z + o.q[(PARTS + 1) / 2].z); o.at = near > NEAR ? float4(at / float2(g.w, g.h) * 2 - 1, deep * NEAR, 1) : float4(0, 0, -1, 1); o.col = float4(mid.col * own.op, own.op); o.what = uint2(uint(own.pic + 0.5), uint(own.plus + 0.5)); return o;
}
// ---- how much of a stretch lies in the picture
float half2(float x) { x = max(x, 0.0); return 0.5 * x * x; }
float ramp(float c, float s) { return c >= 0.5 * s ? c : c <= -0.5 * s ? 0.0 : half2(c + 0.5 * s) / s; }     // the integral of a step at 0 softened over s
float upto(float c, float s) { c = clamp(c, -1.0 - s, 2.0 + s); return ramp(c, s) - ramp(c - 1.0, s); }      // the share of the time 0 to 1 before c, softened over s
float inside(float x, float w) { return (clamp(x + 0.5 * w, 0.0, 1.0) - clamp(x - 0.5 * w, 0.0, 1.0)) / w; }  // how much of a width w round x lies in 0 to 1
void axes(float2 jx, float2 jy, float2 dd, out float2 along, out float2 across) {     // the pixel's square and the stretch as one ellipse
    const float xx = jx.x * jx.x + jy.x * jy.x + dd.x * dd.x, xy = jx.x * jx.y + jy.x * jy.y + dd.x * dd.y, yy = jx.y * jx.y + jy.y * jy.y + dd.y * dd.y, h = 0.5 * (xx + yy), k = sqrt(max(0.25 * (xx - yy) * (xx - yy) + xy * xy, 0.0)), l1 = h + k, l2 = max(h - k, 1e-12);
    float2 e = abs(xy) > 1e-12 ? normalize(float2(l1 - yy, xy)) : xx >= yy ? float2(1, 0) : float2(0, 1); const float b = max(ACROSS * sqrt(l2), g.texel); across = float2(-e.y, e.x) * b; along = e * max(ALONG * sqrt(max(l1 - l2, 0.0)), b);
}
struct Part { float cover; float2 uv, along, across; float t; };
Part stretch(float2 a, float2 b, float2 jx, float2 jy) {
    Part o; const float2 d = b - a, f = max(sqrt(jx * jx + jy * jy), 1e-6), r = abs(d) / f; float2 dd = d; float t1 = 0, t2 = 1;
    if (max(r.x, r.y) < 0.1) { const float2 m = (a + b) * 0.5; o.cover = inside(m.x, f.x) * inside(m.y, f.y); o.t = 0.5; }
    else {
        const bool s = r.y > r.x; const float2 A = s ? a.yx : a, D = s ? d.yx : d, F = s ? f.yx : f;      // x: the way that is faster
        const float c0 = -A.x / D.x, c1 = (1 - A.x) / D.x, soft = F.x / abs(D.x), ca = min(c0, c1), cb = max(c0, c1), len = upto(cb, soft) - upto(ca, soft); if (len <= 0) { o.cover = 0; return o; }
        t1 = clamp(ca, 0.0, 1.0), t2 = clamp(cb, 0.0, 1.0); const float my = A.y + D.y * 0.5 * (t1 + t2), wy = sqrt(F.y * F.y + D.y * D.y * (t2 - t1) * (t2 - t1)); o.cover = len * inside(my, wy);
        if (abs(D.y) > 1e-9) { const float e0 = -A.y / D.y, e1 = (1 - A.y) / D.y, q1 = max(t1, min(e0, e1)), q2 = min(t2, max(e0, e1)); if (q2 > q1) t1 = q1, t2 = q2; else { const float n = clamp(0.5 * (e0 + e1), t1, t2); t1 = t2 = n; } }
        o.t = 0.5 * (t1 + t2), dd = d * (t2 - t1);
    }
    o.uv = saturate(a + d * o.t);
    axes(jx, jy, dd, o.along, o.across); return o;
}
[shader("compute")] [numthreads(8, 8, 1)]
void nearfar(uint3 id : SV_DispatchThreadID) {       // of 8 x 8 pixels: the nearest and the farthest solid
    const uint2 size = (uint2(g.w, g.h) + 7) / 8; if (any(id.xy >= size)) return; float2 o = float2(1e9, 0);
    for (uint y = 0; y < 8; ++y) for (uint x = 0; x < 8; ++x) { const uint2 q = min(id.xy * 8 + uint2(x, y), uint2(g.w, g.h) - 1); const float4 d = g.depth[q.y * g.w + q.x]; o = float2(min(o.x, min(min(d.x, d.y), min(d.z, d.w))), max(o.y, max(max(d.x, d.y), max(d.z, d.w)))); }
    O2[g.coarseOut][id.xy] = float4(o, 0, 0);
}
[shader("compute")] [numthreads(8, 8, 1)]
void wider(uint3 id : SV_DispatchThreadID) {         // the same of all that lies within the way that the camera moves things: along x (flags 4), then along y
    const int2 size = int2((uint2(g.w, g.h) + 7) / 8); if (any(int2(id.xy) >= size)) return; float2 o = float2(1e9, 0); const int r = int(g.reach); const bool x = (g.flags & 4) != 0;
    for (int k = -r; k <= r; ++k) { const float2 d = T2[g.coarse].Load(int3(clamp(int2(id.xy) + (x ? int2(k, 0) : int2(0, k)), 0, size - 1), 0)).xy; o = float2(min(o.x, d.x), max(o.y, d.y)); }
    O2[g.coarseOut][id.xy] = float4(o, 0, 0);
}
float seenAtOnce(float2 x, float z0, float z1) {      // 1: before all that is solid thereabouts, 0: behind it all, -1: has to be asked
#ifdef T_NOSEEN
    return 1;
#endif
    const float2 d = T2[g.coarse].Load(int3(int2(x) / 8, 0)).xy; return max(z0, z1) < d.x ? 1 : min(z0, z1) >= d.y ? 0 : -1;
}
float2 there(float2 x, float z, float t) {      // where the middle of the shutter shows the place in the world that is under x at t
    const float s = 2 * t - 1; const uint e = s > 0 ? 3 : 0; const float4 v = float4((x - g.middle) / g.focal * z, z, 1); return onto(lerp(v.xyz, float3(dot(g.mid[e], v), dot(g.mid[e + 1], v), dot(g.mid[e + 2], v)), abs(s)));
}
float seen(float2 x, float z, float t) {      // of the raster's four places at the middle of the shutter, how many see the copy there: its own place in the world, looked up in that view
    if ((g.flags & NOHIDE) != 0) return 1;
#ifdef T_NOSEEN
    return 1;
#endif
    const float s = 2 * t - 1; const uint e = s > 0 ? 3 : 0; const float4 v = float4((x - g.middle) / g.focal * z, z, 1); const float3 w = lerp(v.xyz, float3(dot(g.mid[e], v), dot(g.mid[e + 1], v), dot(g.mid[e + 2], v)), abs(s));
    const int2 q = clamp(int2(floor(onto(w))), 0, int2(g.w, g.h) - 1); return dot(float4(w.z < g.depth[q.y * g.w + q.x]), 0.25);
}
float4 shade(V i, out float area) {
    float4 sum = 0; float touched = 0; area = 0; const float known = (g.flags & NOHIDE) != 0 || LOW > 1 ? 1 : seenAtOnce(i.at.xy, 1 / i.q[0].z, 1 / i.q[PARTS].z); if (known == 0) discard; float when = 0, z = 0; const float share = 1.0 / float(PARTS);
#if STILL
    { const float3 q = i.q[0], qx = ddx(q), qy = ddy(q); const float2 uv = q.xy / q.z, jx = (qx.xy - uv * qx.z) / q.z, jy = (qy.xy - uv * qy.z) / q.z, f = max(sqrt(jx * jx + jy * jy), 1e-6); const float c = inside(uv.x, f.x) * inside(uv.y, f.y); if (c <= 0) discard;
      float2 al, ac; axes(jx, jy, 0, al, ac); sum = TA[NonUniformResourceIndex(g.pics)].READ(float3(saturate(uv), float(i.what.x)), al, ac) ; const float vary = ddx(sum.a) * ddx(sum.a) + ddy(sum.a) * ddy(sum.a); touched = c * sum.a * sum.a / max(sum.a * sum.a + vary / 12.0, 1e-12); sum *= c; when = 0.5 * sum.a, z = sum.a / q.z; }
#else
    float3 q0 = i.q[0]; float2 a = q0.xy / q0.z;
    for (uint p = 0; p < PARTS; ++p) {
        const float3 q1 = i.q[p + 1], m = 0.5 * (q0 + q1), mx = ddx(m), my = ddy(m); const float2 b = q1.xy / q1.z, uv = m.xy / m.z, jx = (mx.xy - uv * mx.z) / m.z, jy = (my.xy - uv * my.z) / m.z; const Part s = stretch(a, b, jx, jy);
        if (s.cover > 0) { const float4 c = TA[NonUniformResourceIndex(g.pics)].READ(float3(s.uv, float(i.what.x)), s.along, s.across) * (s.cover * share); sum += c, when += c.a * (float(p) + s.t) * share, z += c.a / lerp(q0.z, q1.z, s.t); }
        q0 = q1, a = b;
    }
#endif
    area = touched; if (sum.a <= 1e-5) discard; const float t = (float(g.slice) + when / sum.a) / float(g.slices); if (known < 0) sum *= seen(i.at.xy, z / sum.a, STILL ? 0.5 : t); if (sum.a <= 0) discard;
    return float4(sum.rgb * i.col.rgb, i.what.y != 0 ? 0.0 : sum.a * i.col.a);
}
#if LOW > 1
struct Out { float4 near : SV_Target0; float4 far : SV_Target1; };
[shader("fragment")]
Out main_fs(V i) {
    float area; const float3 q = 0.5 * (i.q[0] + i.q[PARTS]); const float z = 1 / q.z; const float4 c = shade(i, area); const float t = STILL ? 0.5 : (float(g.slice) + 0.5) / float(g.slices); const float2 d = T2[g.weight].Load(int3(clamp(int2(there(i.at.xy * LOW, z, t)) / LOW, 0, (int2(g.w, g.h) + LOW - 1) / LOW - 1), 0)).xy;
    Out o; o.near = z < d.x ? c : 0; o.far = z < d.y ? c : 0; if (o.far.a <= 0 && all(o.far.rgb <= 0)) discard; return o;
}
#elif defined(AREA)
struct Out {  float4 light : SV_Target0; float4 area : SV_Target1; };
[shader("fragment")]
Out main_fs(V i) { Out o; o.light = shade(i, o.area.x); o.area = o.area.x; return o; }
#else
[shader("fragment")]
float4 main_fs(V i) : SV_Target0 {
#ifdef FLOOR     // what the quads cost before any thought
    return float4(0.001, 0.001, 0.001, 0.001);
#endif
    float area; return shade(i, area);
}
#endif
// What has weight, first: where each copy is in the middle of the slice, one read, its depth, and how opaque the nearest one is.
// The same vertices as the passes after it, so that a copy's depth is the same number in all.
float opaque(float3 q, uint p) {      // how opaque the copy is over the whole pixel at the least: 0 where the picture's edge crosses it
    const float2 uv = q.xy / q.z; const float3 qx = ddx(q), qy = ddy(q); const float2 jx = (qx.xy - uv * qx.z) / q.z, jy = (qy.xy - uv * qy.z) / q.z, room = 0.5 * (abs(jx) + abs(jy)); if (any(uv < room) || any(uv > 1 - room)) return 0; return TA[NonUniformResourceIndex(g.pics)].SampleGrad(smp[2], float3(uv, float(p)), jx, jy).a;
}
[shader("fragment")]
float weigh_fs(V i) : SV_Target0 {
    const float3 q = PARTS % 2 == 0 ? i.q[PARTS / 2] : 0.5 * (i.q[PARTS / 2] + i.q[(PARTS + 1) / 2]); const float2 uv = q.xy / q.z; if (i.what.y != 0) discard; const float2 at = saturate(uv);
    const float a = TA[NonUniformResourceIndex(g.pics)].Sample(smp[2], float3(at, float(i.what.x))).a * i.col.a; if (a < CORE || any(uv != at)) discard; if (a < HEAVY) return 0;
#if STILL
    return opaque(q, i.what.x) * i.col.a;
#else
    return min(opaque(i.q[0], i.what.x), opaque(i.q[PARTS], i.what.x)) * i.col.a;
#endif
}
[shader("fragment")]
float4 behind_fs(V i) : SV_Target0 {      // nothing shows through what is opaque, and little through what nearly is
    const float over_ = T2[g.weight].Load(int3(int2(i.at.xy), 0)).x; if (over_ > 0.996) discard; float area; if (over_ < HEAVY) return shade(i, area);
    const float known = seenAtOnce(i.at.xy, 1 / i.q[0].z, 1 / i.q[PARTS].z); if (known == 0) discard; const float3 q = 0.5 * (i.q[0] + i.q[PARTS]); const float2 uv = q.xy / q.z, at = saturate(uv); const float4 c = TA[NonUniformResourceIndex(g.pics)].Sample(smp[2], float3(at, float(i.what.x))); if (any(uv != at)) discard;
    return float4(c.rgb * i.col.rgb, i.what.y != 0 ? 0.0 : c.a * i.col.a) * (known < 0 ? seen(i.at.xy, 1 / q.z, STILL ? 0.5 : (float(g.slice) + 0.5) / float(g.slices)) : 1);
}
struct F { float4 at : SV_Position; };
[shader("vertex")]
F full_vs(uint v : SV_VertexID) { F o; o.at = float4(v == 1 ? 3 : -1, v == 2 ? 3 : -1, 1, 1); return o; }
[shader("fragment")]
void full_fs(F i) { if (T2[g.from[0]].Load(int3(int2(i.at.xy), 0)).a > 1.0 / 512) discard; }
[shader("compute")] [numthreads(8, 8, 1)]
void lowdepth(uint3 id : SV_DispatchThreadID) {      // of LOW x LOW pixels: the nearest and the farthest solid
    const uint2 size = (uint2(g.w, g.h) + LOW - 1) / LOW; if (any(id.xy >= size)) return; float2 o = float2(1e9, 0);
    for (uint y = 0; y < LOW; ++y) for (uint x = 0; x < LOW; ++x) { const uint2 q = min(id.xy * LOW + uint2(x, y), uint2(g.w, g.h) - 1); const float4 d = g.depth[q.y * g.w + q.x]; o = float2(min(o.x, min(min(d.x, d.y), min(d.z, d.w))), max(o.y, max(max(d.x, d.y), max(d.z, d.w)))); }
    O2[g.coarseOut][id.xy] = float4(o, 0, 0);
}
float4 raised(uint2 px) {       // the coarse picture at a pixel: of each coarse neighbour the answer whose solid is this pixel's
    const float2 at = (float2(px) + 0.5) / LOW - 0.5; const int2 b = int2(floor(at)), size = (int2(g.w, g.h) + LOW - 1) / LOW; const float2 f = at - float2(b); const float4 mine = g.depth[px.y * g.w + px.x]; float2 span[4]; int2 q[4]; bool plain = true; const float dn = min(min(mine.x, mine.y), min(mine.z, mine.w)), df = max(max(mine.x, mine.y), max(mine.z, mine.w));
    float4 N[4], F[4]; float w[4]; float4 o = 0; for (uint k = 0; k < 4; ++k) { q[k] = clamp(b + int2(k & 1, k >> 1), 0, size - 1); span[k] = T2[g.weight].Load(int3(q[k], 0)).xy; w[k] = ((k & 1) != 0 ? f.x : 1 - f.x) * ((k & 2) != 0 ? f.y : 1 - f.y); N[k] = T2[g.from[0]].Load(int3(q[k], 0)), F[k] = T2[g.from[1]].Load(int3(q[k], 0)); }
    for (uint p = 0; p < 4; ++p) { const float d = mine[p]; float4 c = 0; float all = 0; for (uint k = 0; k < 4; ++k) { const float en = abs(log(d / span[k].x)), ef = abs(log(d / span[k].y)); const float v = w[k] / (0.02 + min(en, ef)); c += v * (en < ef ? N[k] : F[k]), all += v; } o += 0.25 * c / all; }
    return o;
}
// A second depth, for what lies behind: where the nearest is opaque, one that nothing passes, so the hardware leaves out whole blocks of what is hidden.
[shader("fragment")]
float shut_fs(F i) : SV_Depth { const int3 q = int3(int2(i.at.xy), 0); return T2[g.weight].Load(q).x > 0.996 ? 0.0 : T2[g.coarse].Load(q).x; }
[shader("vertex")]
F shutAll_vs(uint v : SV_VertexID) { F o; o.at = float4(v == 1 ? 3 : -1, v == 2 ? 3 : -1, 0, 1); return o; }      // the depth that nothing lies behind
[shader("fragment")]
void shutAll_fs(F i) { if (T2[g.from[0]].Load(int3(int2(i.at.xy), 0)).a > 1.0 / 512) discard; }
// ---- the pixel put together: the solids, finished with their blur, and the crowd over them
float3 place(float3 L, float w) { w = saturate(w); const float3 k = saturate(g.bg); return (1 - w) * g.bg + (1 - k) * developed(DEVELOP_FILM, L) + k * w * developed(DEVELOP_FILM, L / max(w, 1e-6)); }
[shader("compute")] [numthreads(8, 8, 1)]
void lay(uint3 id : SV_DispatchThreadID) {
    if (id.x >= g.w || id.y >= g.h) return; const float4 back = g.back[id.y * g.w + id.x]; float4 l = 0; for (uint k = 0; k < g.slices; ++k) { 
#if LOW > 1
        float4 c = raised(id.xy);
#else
        float4 c = T2[g.from[k]].Load(int3(id.xy, 0));
#endif
        if ((g.flags & 8) != 0) c.a = 1 - c.a; l += float4(back.rgb * (1 - c.a) + c.rgb, 1 - (1 - back.a) * (1 - c.a)) / float(g.slices); }
    if (g.slices == 1 && (g.flags & 2) != 0) {      // the part of the pixel that the crowd stands on, and the rest
        const float4 c = T2[g.from[0]].Load(int3(id.xy, 0)); const float e = saturate(max(T2[g.from[1]].Load(int3(id.xy, 0)).x, c.a)); if (e > 0.004) { const float A = c.a / e; O2[g.to][id.xy] = float4((1 - e) * place(back.rgb, back.a) + e * place(back.rgb * (1 - A) + c.rgb / e, 1 - (1 - back.a) * (1 - A)), 1); return; }
    }
    O2[g.to][id.xy] = float4(place(l.rgb, l.a), 1);
}

// ---- the order: radix, eight bits a pass, 256 keys a group; a key is the depth's bits turned round, far first, and carries the copy's number
struct Pair { uint key, id; };
struct Sort { Key* keys; Pair* a; Pair* b; uint* table; uint* sums; uint n, shift, nkeys, near; };
[[vk::push_constant]] ConstantBuffer<Sort> r;
uint sortGroups() { return (r.n + 255) / 256; }
[shader("compute")] [numthreads(64, 1, 1)]
void sortKeys(uint3 id : SV_DispatchThreadID) { if (id.x >= r.n) return; const Key k = r.keys[id.x * r.nkeys + r.nkeys / 2]; const uint d = asuint(k.c.z + 0.5 * (k.a.z + k.b.z)); r.a[id.x].key = r.near != 0 ? d : ~d, r.a[id.x].id = id.x; }
groupshared uint gBins[256]; groupshared uint gDigit[256];
[shader("compute")] [numthreads(256, 1, 1)]
void sortCount(uint3 id : SV_DispatchThreadID, uint t : SV_GroupIndex, uint3 gid : SV_GroupID) {
    gBins[t] = 0; GroupMemoryBarrierWithGroupSync(); if (id.x < r.n) InterlockedAdd(gBins[r.a[id.x].key >> r.shift & 255], 1u); GroupMemoryBarrierWithGroupSync(); r.table[t * sortGroups() + gid.x] = gBins[t];
}
groupshared uint gSum[256];
[shader("compute")] [numthreads(256, 1, 1)]
void sortBlocks(uint t : SV_GroupIndex, uint3 gid : SV_GroupID) {     // the sum of each 1024 entries of the table
    const uint n = 256 * sortGroups(), at = gid.x * 1024 + t * 4; uint s = 0; for (uint k = 0; k < 4; ++k) if (at + k < n) s += r.table[at + k]; const uint all = WaveActiveSum(s); gSum[t] = 0; GroupMemoryBarrierWithGroupSync(); if (WaveIsFirstLane()) gSum[t / WaveGetLaneCount()] = all; GroupMemoryBarrierWithGroupSync();
    if (t == 0) { uint o = 0; for (uint k = 0; k < 256 / WaveGetLaneCount(); ++k) o += gSum[k]; r.sums[gid.x] = o; }
}
[shader("compute")] [numthreads(256, 1, 1)]
void sortBefore(uint t : SV_GroupIndex, uint3 gid : SV_GroupID) {     // what lies before each entry
    const uint n = 256 * sortGroups(), at = gid.x * 1024 + t * 4; uint v[4]; uint s = 0; for (uint k = 0; k < 4; ++k) { v[k] = at + k < n ? r.table[at + k] : 0; s += v[k]; }
    gSum[t] = s; GroupMemoryBarrierWithGroupSync(); uint o = 0; for (uint k = 0; k < t; ++k) o += gSum[k]; uint b = t < gid.x ? r.sums[t] : 0; for (uint k = t + 256; k < gid.x; k += 256) b += r.sums[k]; gDigit[t] = b; GroupMemoryBarrierWithGroupSync(); for (uint k = 0; k < 256; ++k) o += gDigit[k];
    AllMemoryBarrierWithGroupSync(); for (uint k = 0; k < 4; ++k) if (at + k < n) { r.table[n + at + k] = o; o += v[k]; }
}
[shader("compute")] [numthreads(256, 1, 1)]
void sortMove(uint3 id : SV_DispatchThreadID, uint t : SV_GroupIndex, uint3 gid : SV_GroupID) {
    Pair p = {}; uint d = 256; if (id.x < r.n) { p = r.a[id.x]; d = p.key >> r.shift & 255; } gDigit[t] = d; GroupMemoryBarrierWithGroupSync(); if (d == 256) return; uint before = 0; for (uint k = 0; k < t; ++k) before += gDigit[k] == d ? 1 : 0;
    r.b[r.table[256 * sortGroups() + d * sortGroups() + gid.x] + before] = p;
}
