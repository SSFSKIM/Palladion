// Drawing the picture: what each of four samples sees, the surfaces of a pixel, shading, and comparing pictures.
#include "surfaces.slang"
#include "light.slang"
struct VO { float4 pos : SV_Position; };
[shader("vertex")] VO vsView(uint v : SV_VertexID) { float3 d = place(v, P.moment) - P.eye.xyz; VO o; o.pos = float4(dot(d, P.rx.xyz) / P.rx.w, dot(d, P.ry.xyz) / P.ry.w, .02, -dot(d, P.rz.xyz)); return o; }
[shader("fragment")] uint fsView(uint id : SV_PrimitiveID) : SV_Target0 { return id + 1; }

RWTexture2DArray<float4> outP, outG, outN;
RWTexture2D<uint> outC;
[shader("compute")][numthreads(8, 8, 1)]
void csSurfaces(uint3 i : SV_DispatchThreadID) {
    float4 pos[4]; float3 geo[4], shn[4]; float cov[4]; uint tri[4], mask[4]; uint n; surfaces(i.xy, n, pos, geo, shn, cov, tri, mask);
    outC[i.xy] = n;
    for (uint k = 0; k < 4; ++k) { if (k >= n) { outP[uint3(i.xy, k)] = 0; outG[uint3(i.xy, k)] = 0; continue; } outP[uint3(i.xy, k)] = float4(pos[k].xyz / cov[k], asfloat(tri[k] + 1)); outG[uint3(i.xy, k)] = float4(normalize(geo[k]), cov[k] / 4); outN[uint3(i.xy, k)] = float4(shn[k], mask[k]); }
}

Texture2DArray<float4> tP, tG, tN, tVis, tAmb;  // tVis: how much of each lamp arrives; tAmb: sky and fill, how much arrives
Texture2D<uint> tC;
RWTexture2D<float4> outA;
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
