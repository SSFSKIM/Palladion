// Drawing the picture: what each of four samples sees, the surfaces of a pixel, shading, and comparing pictures.
#include "common.slang"
struct VO { float4 pos : SV_Position; };
[shader("vertex")] VO vsView(uint v : SV_VertexID) { float3 d = place(v, P.moment) - P.eye.xyz; VO o; o.pos = float4(dot(d, P.rx.xyz) / P.rx.w, dot(d, P.ry.xyz) / P.ry.w, .02, -dot(d, P.rz.xyz)); return o; }
[shader("fragment")] uint fsView(uint id : SV_PrimitiveID) : SV_Target0 { return id + 1; }

Texture2DMS<uint> ids;
RWTexture2DArray<float4> outP, outG, outN;
RWTexture2D<uint> outC;
static const float2 kSample[4] = { float2(.375, .125), float2(.875, .375), float2(.125, .625), float2(.625, .875) };
[shader("compute")][numthreads(8, 8, 1)]
void csSurfaces(uint3 i : SV_DispatchThreadID) {
    float4 pos[4] = {}; float3 geo[4] = {}, shn[4] = {}; uint mat[4] = {}; float cov[4] = {}; uint tri[4] = {}; uint mask[4] = {}; uint n = 0;
    for (uint s = 0; s < 4; ++s) {
        uint id = ids.Load(int2(i.xy), s); if (id == 0) continue; id--;
        uint a = F[id * 3], b = F[id * 3 + 1], c = F[id * 3 + 2]; float3 A = place(a, P.moment), B = place(b, P.moment), C = place(c, P.moment);
        float3 g = cross(B - A, C - A); if (dot(g, g) < 1e-20) continue; g = normalize(g); float3 d = viewRay(float2(i.xy) + kSample[s]); float back = dot(g, d) > 0 ? -1 : 1;
        float3 p = P.eye.xyz + d * (dot(A - P.eye.xyz, g) / dot(d, g));
        float3 e = cross(B - A, C - A); float q = dot(e, e); float u = saturate(dot(cross(C - B, p - B), e) / q), v = saturate(dot(cross(A - C, p - C), e) / q);
        float3 m = normalize(placeN(a, P.moment) * u + placeN(b, P.moment) * v + placeN(c, P.moment) * max(1 - u - v, 0) + g * 1e-4); if (dot(m, g) < 0) m = -m;
        g *= back; m *= back; uint k = 0; float px = 2 * P.ry.w / P.size.y * length(p - P.eye.xyz);
        for (; k < n; ++k) if (mat[k] == M[id] && dot(shn[k], m) > .9 && abs(dot(p - pos[k].xyz / cov[k], geo[k] / cov[k])) < px * 1.5) break;  // one surface: same thing, normals and places agree
        if (k == n) { n++; pos[k] = 0; geo[k] = 0; shn[k] = m; mat[k] = M[id]; tri[k] = id; cov[k] = 0; mask[k] = 0; }
        pos[k] += float4(p, 0); geo[k] += g; shn[k] = normalize(shn[k] * cov[k] + m); cov[k] += 1; mask[k] |= 1u << s;
    }
    outC[i.xy] = n;
    for (uint k = 0; k < 4; ++k) { if (k >= n) { outP[uint3(i.xy, k)] = 0; outG[uint3(i.xy, k)] = 0; continue; } outP[uint3(i.xy, k)] = float4(pos[k].xyz / cov[k], asfloat(tri[k] + 1)); outG[uint3(i.xy, k)] = float4(normalize(geo[k]), cov[k] / 4); outN[uint3(i.xy, k)] = float4(shn[k], mask[k]); }
}

Texture2DArray<float4> tP, tG, tN, tVis, tAmb;  // tVis: how much of each lamp arrives; tAmb: sky and fill, how much arrives
Texture2D<uint> tC;
RWTexture2D<float4> outA;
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
[shader("compute")][numthreads(8, 8, 1)]
void csShade(uint3 i : SV_DispatchThreadID) {
    float3 sum = 0; float left = 1; uint n = tC[i.xy]; float3 bg = backdrop(float2(i.xy) + .5);
    for (uint k = 0; k < n; ++k) {
        float4 q = tP[uint3(i.xy, k)], g = tG[uint3(i.xy, k)]; float3 s = tN[uint3(i.xy, k)].xyz; Mat m = mats[M[asuint(q.w) - 1]]; Surf f; f.p = q.xyz; f.g = g.xyz; footprint(f);
        float3 v = normalize(P.eye.xyz - q.xyz), c = m.color.rgb; float fade = 1; float3 em = m.em.rgb;
        if (dot(s, v) < 0) s = normalize(s - 1.01 * dot(s, v) * v);
        if (m.x.y > 0) c = ramp((q.z + .42) / .94);
        if (m.x.z > 0) { float wx = abs(f.dx.x) + abs(f.dy.x) + 1e-5, wy = abs(f.dx.y) + abs(f.dy.y) + 1e-5; float l = max(max(gridLine(q.x, wx, 1, .009), gridLine(q.y, wy, 1, .009)), .35 * max(gridLine(q.x, wx, .5, .005), gridLine(q.y, wy, .5, .005))); c = lerp(float3(.030, .040, .064), float3(.17, .44, .58), l); em = float3(.10, .36, .50) * (.16 * l); fade = 1 - smoothstep(3.2, 6.6, length(q.xy)); }
        float3 cd = c * (1 - m.color.w), f0 = lerp(float3(.04), c, m.color.w); float4 vis = tVis[uint3(i.xy, k)]; float2 amb = tAmb[uint3(i.xy, k)].xy;
        float3 L = em + (P.sky.rgb * amb.x + P.fill.rgb * amb.y) * (cd * (1 - f0) + f0) / kPi;
        for (uint j = 0; j < P.lamps; ++j) L += lit(lamps[j], q.xyz, s, v, cd, f0, m.em.w) * vis[j];
        float3 o = agx(L * P.bg.w); if ((P.flags & 1) != 0) o = dot(vis.xyz, float3(1, P.lamps > 1 ? 1 : 0, P.lamps > 2 ? 1 : 0)) / P.lamps;
        sum += lerp(bg, o, fade) * g.w; left -= g.w;
    }
    outA[i.xy] += float4(sum + bg * max(left, 0), 1);
}
Texture2D<float4> tA;
[shader("compute")][numthreads(8, 8, 1)] void csEncode(uint3 i : SV_DispatchThreadID) { float4 a = tA[i.xy]; outA[i.xy] = float4(enc(a.rgb / a.w), 1); }

float3 lab(float3 e) { float3 c = dec(e); float3 l = pow(max(float3(dot(c, float3(.4122214708, .5363325363, .0514459929)), dot(c, float3(.2119034982, .6806995451, .1073969566)), dot(c, float3(.0883024619, .2817188376, .6299787005))), 0), 1.0 / 3); return float3(dot(l, float3(.2104542553, .7936177850, -.0040720468)), dot(l, float3(1.9779984951, -2.4285922050, .4505937099)), dot(l, float3(.0259040371, .7827717662, -.8086757660))); }
Texture2D<float4> curC, curR, prevC, prevR, prevP; SamplerState lin;
float4 was, wrx, wry, wrz;  // the camera one frame before
// x: how far the picture is from the exact one; y: how far that error itself moved since the frame before, followed along still surfaces; z: 1 where y counts
[shader("compute")][numthreads(8, 8, 1)]
void csCompare(uint3 i : SV_DispatchThreadID) {
    float3 e = lab(curC[i.xy].rgb) - lab(curR[i.xy].rgb); float4 o = float4(length(e), 0, 0, 1); float4 q = tP[uint3(i.xy, 0)];
    if (tC[i.xy] == 1 && G[F[(asuint(q.w) - 1) * 3]] == 0) {
        float3 d = q.xyz - was.xyz; float z = -dot(d, wrz.xyz); float2 u = float2(dot(d, wrx.xyz) / (z * wrx.w), -dot(d, wry.xyz) / (z * wry.w)) * .5 + .5; float4 b = prevP[uint2(clamp(u, 0, .9999) * float2(P.size))];
        if (z > 0 && all(u > 0) && all(u < 1) && asuint(b.w) != 0 && distance(b.xyz, q.xyz) < z * P.ry.w * 8 / P.size.y) { o.y = length(e - (lab(prevC.SampleLevel(lin, u, 0).rgb) - lab(prevR.SampleLevel(lin, u, 0).rgb))); o.z = 1; }
    }
    outA[i.xy] = o;
}
