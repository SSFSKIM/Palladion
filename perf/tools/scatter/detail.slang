// What kept light is too coarse for: the fine part of the light on a surface, spread as the medium spreads it, over what the view sees.
#include "common.slang"
StructuredBuffer<float4> sD;              // rgb: the light's difference from the kept light, a: 1 where there is one
RWStructuredBuffer<float4> sDo, sSum;
float erf1(float x) { float t = 1 / (1 + .3275911 * x); return 1 - ((((1.061405429 * t - 1.453152027) * t + 1.421413741) * t - .284496736) * t + .254829592) * t * exp(-x * x); }
// How much of the medium's spread (Christensen and Burley's sum of two exponentials) is made of Gaussians narrower than sigma, by colour. It is exact: exp(-k r) / r is a gamma mixture of Gaussians.
float3 share(float3 kappa, float sigma) { float3 x = kappa * sigma * .70710678; return .25 * float3(erf1(x.x), erf1(x.y), erf1(x.z)) + .75 * float3(erf1(x.x / 3), erf1(x.y / 3), erf1(x.z / 3)); }
// A layer of the medium, h thick, in diffuse light: what it sends back and what it lets through (Kubelka and Munk's two streams; the rate bent so that dark media agree with walks to 2 or 3 parts in 100).
void layer(float3 c, float3 mfp, float g, float h, out float3 back, out float3 through) { c = clamp(c, .02, .995); float3 k = .75 * (1 - g) * (1 - c * c) / (2 * c); k = k / sqrt(1 + k * k / 1.82) * h / mfp; float3 e = exp(-k), d = 1 - c * c * e * e; back = c * (1 - e * e) / d; through = (1 - c * c) * e / d; }
float3 widthThrough(float3 c, float3 mfp, float h) { float3 t = h / mfp; return h * (.72 + .28 * c) * pow(max(t, .1), -(.34 - .15 * c)); }  // sigma of the spot a point of light makes on the other side
float3 kappaOf(float3 c, float3 mfp) { return (1.9 - c + 3.5 * (c - .8) * (c - .8)) / mfp; }
// P.b.x: the level; b.y: levels; b.z: 1: keep only what is known, as ordinary engines do
float sigmaPx(int l) { return sqrt((exp2(2.0 * l) - 1) / 3); }
[shader("compute")][numthreads(8, 8, 1)]
void csAdd(uint3 id : SV_DispatchThreadID) {  // adds the level's share of the detail to the light that leaves
    if (any(id.xy >= P.size)) return; uint i = id.y * P.size.x + id.x; if (!any1(i)) return; Surf s = surf(i); Obj o = objs[s.obj]; if (o.look.y != 1) return; int l = int(P.b.x), n = int(P.b.y); float3 k = kappaOf(clamp(s.c, 0, .999), o.mfp.rgb);
    float lo = l == 0 ? 0 : l == 1 ? .5 : sqrt(sigmaPx(l - 1) * sigmaPx(l)), hi = l == 0 ? .5 : sqrt(sigmaPx(l) * sigmaPx(l + 1)); float3 w = share(k, hi * s.px) - (l == 0 ? 0 : share(k, lo * s.px)); sSum[i] += float4(s.c * w * sD[i].rgb, 0);
}
StructuredBuffer<float4> sThruR;
[shader("compute")][numthreads(8, 8, 1)]
void csAddThrough(uint3 id : SV_DispatchThreadID) {  // the same for what came through: one Gaussian a colour, as wide as the layer spreads it
    if (any(id.xy >= P.size)) return; uint i = id.y * P.size.x + id.x; if (!any1(i)) return; float h = sThruR[i].w; if (h <= 0) return; Surf s = surf(i); Obj o = objs[s.obj]; int l = int(P.b.x), n = int(P.b.y); float3 v = widthThrough(s.c, o.mfp.rgb, h) / s.px; v = clamp(v * v, 0, (exp2(2.0 * n) - 1) / 3); float a = l == 0 ? -1 : (exp2(2.0 * (l - 1)) - 1) / 3, m = (exp2(2.0 * l) - 1) / 3, b = (exp2(2.0 * (l + 1)) - 1) / 3;
    float3 w = select(v < m, saturate((v - a) / (m - a)), saturate((b - v) / (b - m))); sSum[i] += float4(s.c * w * sD[i].rgb, 0);
}
[shader("compute")][numthreads(8, 8, 1)]
void csSpread(uint3 id : SV_DispatchThreadID) {  // one step of a filter with holes: 5 x 5, the holes doubling
    if (any(id.xy >= P.size)) return; uint i = id.y * P.size.x + id.x; if (!any1(i)) { sDo[i] = 0; return; } Surf s = surf(i); if (objs[s.obj].look.y != 1) { sDo[i] = 0; return; } int step = 1 << int(P.b.x); static const float h[3] = { 3. / 8, 1. / 4, 1. / 16 }; float3 sum = 0; float all = 0, got = 0;
    float3 v = s.p - P.eye.xyz; float vg = min(dot(v, s.g), -.05 * length(v)); float iz = 1 / (2 * s.px * s.px * step * step);
    for (int y = -2; y <= 2; ++y) for (int x = -2; x <= 2; ++x) {
        int2 q = int2(id.xy) + int2(x, y) * step; float k = h[abs(x)] * h[abs(y)]; float3 a = (P.rx.xyz * x - P.ry.xyz * y) * (s.px * step), r = v + a; float t = vg / min(dot(r, s.g), -.05 * length(v)); float3 e = r * t - v; float flat2 = dot(a, a); all += k * exp(-max(dot(e, e) - flat2, 0) * iz);
        if (any(q < 0) || any(q >= int2(P.size))) continue; uint j = q.y * P.size.x + q.x; float4 d = sD[j]; if (d.w == 0) continue; Surf u = surf(j); if (u.obj != s.obj) continue; float3 f = u.p - s.p; float ww = k * exp(-max(dot(f, f) - flat2, 0) * iz) * sameSide(u.n, s.n); sum += d.rgb * ww; got += ww;
    }
    sDo[i] = float4(sum / max(P.b.w > 0 ? got : all, 1e-6), 1);
}
// The way of most engines: the light about, over what the view sees, weighed by the medium's spread and by what was found.
#ifndef THROUGH
StructuredBuffer<float4> sE;
[shader("compute")][numthreads(8, 8, 1)]
void csScreen(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= P.size)) return; uint i = id.y * P.size.x + id.x; if (!any1(i)) return; Surf s = surf(i); Obj o = objs[s.obj]; if (o.look.y != 1) return; float3 k = kappaOf(clamp(s.c, 0, .999), o.mfp.rgb); float R = 12 / min(k.x, min(k.y, k.z)); float3 sum = 0, all = 0; uint n = P.n; float turn = P.b.z > 0 ? 6.2831853 * frac(52.9829189 * frac(dot(float2(id.xy), float2(.06711056, .00583715)))) : 0;
    for (uint a = 0; a < n; ++a) { float u = (a + .5) / n, r = R * u * u * u, ph = a * 2.39996323 + turn; float area = 2 * 3.14159265 * r * 3 * R * u * u / n; float2 q = r / s.px * float2(cos(ph), sin(ph)); int2 c = int2(id.xy) + int2(round(q)); if (any(c < 0) || any(c >= int2(P.size))) continue; uint j = c.y * P.size.x + c.x; if (!any1(j)) continue; Surf t = surf(j); if (t.obj != s.obj) continue; float d = max(distance(t.p, s.p), .25 * s.px); float3 w = (exp(-k * d) + exp(-k * d / 3)) * k / (8 * 3.14159265 * d) * area; sum += w * sE[j].rgb; all += w; }
    sSum[i] = float4(all.x > 0 ? s.c * sum / all : s.c * sE[i].rgb, 1);
}
#endif
