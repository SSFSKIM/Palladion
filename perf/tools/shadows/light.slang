// How a lamp lights a surface, the film look, and what the study scenes need of colour.
#pragma once
#include "common.slang"
float3 F0schlick(float3 f0, float vh) { return f0 + (1 - f0) * pow(1 - vh, 5); }
float ggx(float nh, float nv, float nl, float a) { float a2 = a * a, d = nh * nh * (a2 - 1) + 1, k = nl * sqrt(nv * nv * (1 - a2) + a2) + nv * sqrt(nl * nl * (1 - a2) + a2); return a2 / (kPi * d * d) * .5 / max(k, 1e-6); }
float3 edge(float3 a, float3 b) { float c = clamp(dot(a, b), -.9999, .9999); float t = acos(c); return cross(a, b) * (t / sin(t)); }
float3 lit(Lamp L, float3 p, float3 n, float3 v, float3 cd, float3 f0, float r) {
    float a = max(r * r, .002), nv = max(dot(n, v), 1e-3);
    if (L.at.w > 0) { float3 l = -L.w.xyz; float nl = dot(n, l); if (nl <= 0) return 0; float3 h = normalize(l + v), f = F0schlick(f0, saturate(dot(v, h))); return ((1 - f) * cd / kPi + f * ggx(saturate(dot(n, h)), nv, nl, a)) * L.E.rgb * nl; }
    float3 U = L.u.xyz * L.u.w, W = L.v.xyz * L.v.w, o = L.at.xyz - p; if (dot(-o, L.w.xyz) <= 0) return 0;
    float3 q[4] = { normalize(o - U - W), normalize(o + U - W), normalize(o + U + W), normalize(o - U + W) }; float3 E = edge(q[0], q[1]) + edge(q[1], q[2]) + edge(q[2], q[3]) + edge(q[3], q[0]); E /= 2 * kPi; if (dot(E, o) < 0) E = -E;
    float len = length(E), c = dot(n, E) / max(len, 1e-6), ff = max((len * len + c) / (len + 1), 0) * len; ff = max(ff, 0);  // a sphere of the same size: smooth at the horizon
    float3 R = reflect(-v, n); float t = dot(o, L.w.xyz) / min(dot(R, L.w.xyz), -1e-3); float3 h0 = R * abs(t) - o; float3 x = o + U * clamp(dot(h0, L.u.xyz) / L.u.w, -1, 1) + W * clamp(dot(h0, L.v.xyz) / L.v.w, -1, 1); float d = length(x); x /= d;
    float an = saturate(a + (L.u.w + L.v.w) * .5 / (2 * d)); float nl = saturate(dot(n, x)); float3 h = normalize(x + v), f = F0schlick(f0, saturate(dot(v, h))); float area = 4 * L.u.w * L.v.w;
    return L.E.rgb * ((1 - f) * cd * ff + f * ggx(saturate(dot(n, h)), nv, nl, a) * (a * a) / (an * an) * nl * area * max(-dot(L.w.xyz, x), 0) / (d * d));
}
static const float3x3 T2020 = { 0.627403895934699, 0.3292830383778838, 0.043313065687417183, 0.069097289358232, 0.9195403950754588, 0.011362315566309173, 0.016391438875150224, 0.08801330787722578, 0.8955952532476239 };
static const float3x3 F2020 = { 1.660491, -0.58764114, -0.07284986, -0.12455047, 1.1328999, -0.00834942, -0.01815076, -0.1005789, 1.11872966 };
static const float3x3 INSET = { 0.856627153315983, 0.0951212405381588, 0.0482516061458583, 0.137318972929847, 0.761241990602591, 0.101439036467562, 0.11189821299995, 0.0767994186031903, 0.811302368396859 };
static const float3x3 OUTSET = { 1.1271005818144368, -0.11060664309660323, -0.016493938717834573, -0.1413297634984383, 1.157823702216272, -0.016493938717834257, -0.14132976349843826, -0.11060664309660294, 1.2519364065950405 };
float3 agx(float3 x) {
    float3 y = mul(INSET, max(mul(T2020, x), 0)); y = saturate((log2(max(y, 1e-10)) + 12.47393) / (4.026069 + 12.47393)); float3 c = 0; const float k[8] = { -17.86, 78.01, -126.7, 92.06, -28.72, 4.361, -0.1718, 0.002857 }; for (int i = 0; i < 8; ++i) c = c * y + k[i];
    c = pow(max(c, 0), P.look.x); float l = dot(c, float3(.2126, .7152, .0722)); c = l + P.look.y * (c - l); return saturate(mul(F2020, pow(max(mul(OUTSET, c), 0), 2.2)));
}
float3 enc(float3 x) { return select(x <= .0031308, 12.92 * x, 1.055 * pow(max(x, 1e-9), 1 / 2.4) - .055); }
float3 dec(float3 x) { return select(x <= .04045, x / 12.92, pow((x + .055) / 1.055, 2.4)); }
float3 ramp(float z) {
    const float at[6] = { 0, .30, .56, .74, .88, 1 }; const float3 c[6] = { float3(.0110, .0284, .552), float3(.0137, .209, .888), float3(.0356, .578, .913), float3(.392, .871, .716), float3(1, .679, .133), float3(1, .337, .0452) };
    z = saturate(z); for (int i = 0; i < 5; ++i) if (z <= at[i + 1]) return lerp(c[i], c[i + 1], (z - at[i]) / (at[i + 1] - at[i])); return c[5];
}
float gridLine(float x, float w, float step, float half_) { float d = abs(frac(x / step + .5) - .5) * step; return saturate((half_ + w * .5 - d) / w) * min(1, 2 * half_ / w); }
float3 backdrop(float2 px) { if (P.kind != 2) return dec(P.bg.rgb); float2 q = px / float2(P.size) * float2(1920, 1080); float r = saturate(length((q - float2(960, 420)) / float2(1250, 800))); return lerp(float3(.0115, .0175, .040), float3(.0022, .0034, .0085), pow(r, 1.3)); }
