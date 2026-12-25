// Seeing, lighting, the exact answer, and the picture.
#ifdef VIEW
#define SURFOUT 1
#endif
#include "common.slang"
#ifdef VIEW
RWStructuredBuffer<uint> count;
[shader("compute")][numthreads(8, 8, 1)]
void csView(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= P.size)) return;
    static const float2 at[4] = { float2(.375, .125), float2(.875, .375), float2(.125, .625), float2(.625, .875) };
    Surf s[4] = {}; float cov[4] = {}; uint n = 0;
    for (uint k = 0; k < 4; ++k) {
        float2 u = (float2(i.xy) + at[k]) / float2(P.size) * 2 - 1; float3 d = P.rx.xyz * u.x * P.rx.w - P.ry.xyz * u.y * P.ry.w - P.rz.xyz; float l = length(d); Hit h = nearest(P.eye.xyz, d / l, 1e3, 255); if (!h.ok) continue;
        Obj o = objs[h.obj]; uint tri = h.tri + uint(o.look.w); Spot y = spot(tri, h.bary); if (dot(y.g, d) > 0) { y.g = -y.g; y.n = -y.n; } if (dot(y.n, d) > 0) y.n = normalize(y.n - d * (1.001 * dot(y.n, d) / dot(d, d)));
        uint m = 0; for (; m < n; ++m) if (s[m].obj == h.obj && dot(s[m].g, y.g) > .5 && abs(dot(s[m].g, y.p - s[m].p)) < 2 * 2 * P.ry.w / P.size.y * h.t + 1e-9) break;
        if (m == n) { Surf z; z.p = y.p; z.g = y.g; z.n = y.n; z.rest = y.rest; z.tri = tri; z.obj = h.obj; z.cov = 0; z.px = h.t / l * 2 * P.ry.w / P.size.y; z.c = colourAt(o, y.uv); z.rough = o.color.w; s[n] = z; cov[n] = 0; ++n; }
        cov[m] += .25;
    }
    uint px = i.y * P.size.x + i.x, base = 0; if (n > 1) InterlockedAdd(count[0], n - 1, base);
    for (uint a = 1; a < n; ++a) for (uint b = a; b > 0 && cov[b] > cov[b - 1]; --b) { float c = cov[b]; cov[b] = cov[b - 1]; cov[b - 1] = c; Surf z = s[b]; s[b] = s[b - 1]; s[b - 1] = z; }  // the widest first
    more[px] = base << 2 | (n > 1 ? n - 1 : 0); if (n == 0) sP[px] = 0;
    for (uint k = 0; k < n; ++k) { uint q = k == 0 ? px : P.size.x * P.size.y + base + k - 1; sP[q] = float4(s[k].p, asfloat(s[k].tri + 1)); sN[q] = float4(s[k].n, cov[k]); sG[q] = float4(s[k].g, asfloat(s[k].obj)); sR[q] = float4(s[k].rest, s[k].px); sC[q] = float4(s[k].c, s[k].rough); }
}
#else
RWStructuredBuffer<float4> sE, sBack, sS;   // light on the surface, on its other side, and what is mirrored
float ggx(float nh, float nv, float nl, float a) { float a2 = a * a, d = nh * nh * (a2 - 1) + 1, k = nl * sqrt(nv * nv * (1 - a2) + a2) + nv * sqrt(nl * nl * (1 - a2) + a2); return a2 / (kPi * d * d) * .5 / max(k, 1e-6); }
float schlick(float f, float c) { return f + (1 - f) * pow(1 - c, 5); }
// n rays a lamp, spread evenly, the same for a pixel in every frame.
[shader("compute")][numthreads(64, 1, 1)]
void csLight(uint3 id : SV_DispatchThreadID) {
    uint i = id.x + P.pass; if (i >= uint(P.a.x) || !any1(i)) return; Surf s = surf(i); Obj o = objs[s.obj]; Rng q = start(i, 17, P.seed); float3 E = 0, B = 0, S = 0, v = normalize(P.eye.xyz - s.p), x = s.p + s.g * lift(s.p); bool sheet = o.look.y > 1.5; float nv = saturate(dot(s.n, v)) + 1e-4, a = max(s.rough * s.rough, .002);
    for (uint j = 0; j < P.lamps; ++j) {
        float2 r = next2(q);
        for (uint k = 0; k < P.n; ++k) {
            float2 u = frac(r + float2(k * .7548776662 + .5 / P.n, (k + .5) / P.n)); float3 d; float dist; float3 e = towards(lamps[j], s.p, s.n, u, d, dist);
            if (any(e > 0) && dot(d, s.g) > 0 && reaches(x, d, dist * .9999)) { E += e; float3 h = normalize(d + v); S += e * (ggx(saturate(dot(s.n, h)), nv, saturate(dot(s.n, d)), a) * schlick(o.look.x, saturate(dot(v, h)))); }
            if (sheet) { e = towards(lamps[j], s.p, -s.n, u, d, dist); if (any(e > 0) && dot(d, s.g) < 0 && reaches(s.p - s.g * lift(s.p), d, dist * .9999)) B += e; }
        }
    }
    if (any(P.skyUp.rgb > 0)) { float2 r = next2(q); for (uint k = 0; k < P.n; ++k) { float2 u = frac(r + float2(k * .7548776662 + .5 / P.n, (k + .5) / P.n)); float3 d = cosine(s.n, u); if (dot(d, s.g) > 0 && reaches(x, d, 1e3)) E += sky(d) * kPi; if (sheet) { d = cosine(-s.n, u); if (dot(d, s.g) < 0 && reaches(s.p - s.g * lift(s.p), d, 1e3)) B += sky(d) * kPi; } } }
    sE[i] = float4(E / P.n, 1); sBack[i] = float4(B / P.n, 1); sS[i] = float4(S / P.n, 1);
}
// The exact answer: P.n walks for each surface of a medium, each ending in one ray a lamp. Kept as a sum.
RWStructuredBuffer<float4> sT;
[shader("compute")][numthreads(64, 1, 1)]
void csWalk(uint3 id : SV_DispatchThreadID) {
    uint i = id.x + P.pass; if (i >= uint(P.a.x) || !any1(i)) return; Surf s = surf(i); Obj o = objs[s.obj]; if (o.look.y != 1) return; Rng q = start(i, 101, P.seed); float3 al = albedo(s.c, o.mfp.w), B = 0; float n = 0;
    for (uint k = 0; k < P.n; ++k) { Exit e = walk(s.obj, o, s.p, s.g, s.n, al, q); n += 1; if (!e.ok) continue; Spot y = spot(e.tri, e.bary); B += e.w * arrives(y.p, y.n, y.g, q); }
    sT[i] += float4(B, n);
}
static const float3x3 T2020 = { 0.627403895934699, 0.3292830383778838, 0.043313065687417183, 0.069097289358232, 0.9195403950754588, 0.011362315566309173, 0.016391438875150224, 0.08801330787722578, 0.8955952532476239 };
static const float3x3 F2020 = { 1.660491, -0.58764114, -0.07284986, -0.12455047, 1.1328999, -0.00834942, -0.01815076, -0.1005789, 1.11872966 };
static const float3x3 INSET = { 0.856627153315983, 0.0951212405381588, 0.0482516061458583, 0.137318972929847, 0.761241990602591, 0.101439036467562, 0.11189821299995, 0.0767994186031903, 0.811302368396859 };
static const float3x3 OUTSET = { 1.1271005818144368, -0.11060664309660323, -0.016493938717834573, -0.1413297634984383, 1.157823702216272, -0.016493938717834257, -0.14132976349843826, -0.11060664309660294, 1.2519364065950405 };
float3 agx(float3 x) {
    float3 y = mul(INSET, max(mul(T2020, x), 0)); y = saturate((log2(max(y, 1e-10)) + 12.47393) / (4.026069 + 12.47393)); float3 c = 0; const float k[8] = { -17.86, 78.01, -126.7, 92.06, -28.72, 4.361, -0.1718, 0.002857 }; for (int i = 0; i < 8; ++i) c = c * y + k[i];
    c = pow(max(c, 0), 1.2); float l = dot(c, float3(.2126, .7152, .0722)); c = l + 1.18 * (c - l); return saturate(mul(F2020, pow(max(mul(OUTSET, c), 0), 2.2)));
}
float3 enc(float3 x) { return select(x <= .0031308, 12.92 * x, 1.055 * pow(max(x, 1e-9), 1 / 2.4) - .055); }
StructuredBuffer<float4> sB;     // the light that leaves, before / pi: colour included
RWTexture2D<float4> outA;
float3 shadeOne(uint i) {
    Surf s = surf(i); Obj o = objs[s.obj]; float3 v = normalize(P.eye.xyz - s.p); float f = 1 - schlick(o.look.x, saturate(dot(s.n, v)) * .8 + .2);
    float3 B = o.look.y == 1 ? sB[i].rgb / max(sB[i].w, 1e-9) : s.c * sE[i].rgb; if (o.look.y > 1.5) B = s.c * sE[i].rgb + o.pass.rgb * sBack[i].rgb; if ((P.flags & 2) != 0) return B / kPi; return B * f / kPi + ((P.flags & 1) != 0 ? 0 : sS[i].rgb);
}
[shader("compute")][numthreads(8, 8, 1)]
void csShade(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= P.size)) return; uint px = id.y * P.size.x + id.x; float3 sum = 0; float left = 1; bool raw = (P.flags & 2) != 0; if (any1(px)) { uint m = more[px], n = m & 3; for (uint k = 0; k <= n; ++k) { uint i = k == 0 ? px : P.size.x * P.size.y + (m >> 2) + k - 1; float c = sN[i].w; float3 l = shadeOne(i); sum += c * (raw ? l : agx(l * P.bg.w)); left -= c; } }
    if (raw) { outA[id.xy] = float4(sum, 1); return; } sum += max(left, 0) * agx(P.bg.rgb * P.bg.w); outA[id.xy] = float4(enc(saturate(sum)), 1);
}
#endif
