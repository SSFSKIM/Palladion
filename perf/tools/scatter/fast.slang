// The fine part as the engine should do it: the same filter as detail.slang on packed textures, both chains in one pass a level.
#define THROUGH 1
#include "detail.slang"
RWTexture2D<uint2> outK;                    // depth of the surface at the pixel's middle; its thing (8 bits) and its triangle's normal (12 + 12)
RWTexture2D<float4> outD, outT, outS;       // fine part, other side's fine part + thickness, sum
Texture2D<uint2> tK;
Texture2D<float4> tD, tT, tS, tH;
StructuredBuffer<float4> sDetR;
RWStructuredBuffer<float4> sOut;
uint packN(float3 n) { n /= abs(n.x) + abs(n.y) + abs(n.z); float2 o = n.z >= 0 ? n.xy : (1 - abs(n.yx)) * select(n.xy >= 0, float2(1), float2(-1)); uint2 q = uint2(saturate(o * .5 + .5) * 4095 + .5); return q.x << 12 | q.y; }
float3 unpackN(uint k) { float2 o = float2(k >> 12 & 4095, k & 4095) / 4095 * 2 - 1; float3 n = float3(o, 1 - abs(o.x) - abs(o.y)); if (n.z < 0) n.xy = (1 - abs(n.yx)) * select(n.xy >= 0, float2(1), float2(-1)); return normalize(n); }
float3 rayAt(int2 q) { float2 u = (float2(q) + .5) / float2(P.size) * 2 - 1; return P.rx.xyz * (u.x * P.rx.w) - P.ry.xyz * (u.y * P.ry.w) - P.rz.xyz; }
[shader("compute")][numthreads(8, 8, 1)]
void csKey(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= P.size)) return; uint i = id.y * P.size.x + id.x; outK[id.xy] = 0; outD[id.xy] = 0; outT[id.xy] = 0; outS[id.xy] = 0; if (!any1(i)) return; Surf s = surf(i); if (objs[s.obj].look.y != 1) return;
    float3 r = rayAt(int2(id.xy)), v = s.p - P.eye.xyz; float a = dot(r, s.g), z = -dot(v, P.rz.xyz), t = abs(a) > .05 * length(r) ? dot(v, s.g) / a : z; if (abs(t - z) > 3 * s.px) t = z; outK[id.xy] = uint2(asuint(t), (s.obj + 1) % 255 + 1 << 24 | packN(s.g)); outD[id.xy] = float4(sDetR[i].rgb, 1); outT[id.xy] = sThruR[i];
}
[shader("compute")][numthreads(8, 8, 1)]
void csLevel(uint3 id : SV_DispatchThreadID) {  // P.b.x: level l; b.y: levels: adds what level l holds to the sum and makes level l + 1
    if (any(id.xy >= P.size)) return; uint2 k = tK[id.xy]; if (k.y == 0) return; uint i = id.y * P.size.x + id.x; Obj o = objs[asuint(sG[i].w)]; float3 c = sC[i].rgb; int l = int(P.b.x), n = int(P.b.y), step = 1 << l; float z = asfloat(k.x), px = z * 2 * P.ry.w / P.size.y; float3 g = unpackN(k.y), kap = kappaOf(clamp(c, 0, .999), o.mfp.rgb);
    float lo = l == 0 ? 0 : l == 1 ? .5 : sqrt(sigmaPx(l - 1) * sigmaPx(l)), hi = l == 0 ? .5 : sqrt(sigmaPx(l) * sigmaPx(l + 1)); float3 w = share(kap, hi * px) - (l == 0 ? 0 : share(kap, lo * px)); float3 add = w * tD[id.xy].rgb; float h = tH[id.xy].w;
    if (h > 0) { float3 v = widthThrough(c, o.mfp.rgb, h) / px; v = clamp(v * v, 0, (exp2(2.0 * n) - 1) / 3); float a = l == 0 ? -1 : (exp2(2.0 * (l - 1)) - 1) / 3, m = (exp2(2.0 * l) - 1) / 3, b = (exp2(2.0 * (l + 1)) - 1) / 3; add += select(v < m, saturate((v - a) / (m - a)), saturate((b - v) / (b - m))) * tT[id.xy].rgb; }
    outS[id.xy] = float4(tS[id.xy].rgb + c * add, 1); if (l == n || l == int(P.b.z)) return;  // b.z: the last level at the picture's own size
    static const float f[3] = { 3. / 8, 1. / 4, 1. / 16 }; float3 r0 = rayAt(int2(id.xy)), v = r0 * z, sumD = 0, sumT = 0; float all = 0, vg = min(dot(v, g), -.05 * length(v)), iz = 1 / (2 * px * px * step * step); float3 ax = P.rx.xyz * (2 * P.rx.w / P.size.x), ay = P.ry.xyz * (-2 * P.ry.w / P.size.y);
    for (int y = -2; y <= 2; ++y) for (int x = -2; x <= 2; ++x) {
        int2 q = int2(id.xy) + int2(x, y) * step; float q0 = f[abs(x)] * f[abs(y)]; float3 a = (ax * x + ay * y) * step, r = r0 + a; float flat2 = dot(a, a) * z * z, t = vg / min(dot(r, g), -.05 * length(r)); float3 e = r * t - v; all += q0 * exp(-max(dot(e, e) - flat2, 0) * iz);
        if (any(q < 0) || any(q >= int2(P.size))) continue; uint2 u = tK[q]; if (u.y >> 24 != k.y >> 24) continue; float3 d = r * asfloat(u.x) - v; float ww = q0 * exp(-max(dot(d, d) - flat2, 0) * iz) * sameSide(unpackN(u.y), g); sumD += tD[q].rgb * ww; sumT += tT[q].rgb * ww;
    }
    outD[id.xy] = float4(sumD / max(all, 1e-6), 1); outT[id.xy] = float4(sumT / max(all, 1e-6), 1);
}
[shader("compute")][numthreads(8, 8, 1)]
void csPut(uint3 id : SV_DispatchThreadID) { if (any(id.xy >= P.size)) return; uint i = id.y * P.size.x + id.x; if (tK[id.xy].y != 0) sOut[i].rgb += tS[id.xy].rgb; }
// Wide levels on smaller pictures: level l > 2 has one texel for 2^(l - 2) pixels a side, which stands for one of them, the first that is on a body. Its light is spread over 2.3 texels there at least, so the way back up shows nothing of the grid.
RWTexture2D<uint4> cK; RWTexture2D<float4> cC, cD, cT, cS;   // place from the eye + key; colour + thickness; as above
Texture2D<uint4> fK, uK; Texture2D<float4> fC, fD, fT, uS;   // of the next finer size; of the next coarser one
struct Texel { bool ok; float3 v; uint k; };
Texel fine(int2 q) {
    Texel t;
#ifdef FULL
    uint2 u = tK[q]; t.ok = u.y != 0; t.k = u.y; t.v = rayAt(q) * asfloat(u.x);
#else
    uint4 u = fK[q]; t.ok = u.w != 0; t.k = u.w; t.v = asfloat(u.xyz);
#endif
    return t;
}
[shader("compute")][numthreads(8, 8, 1)]
void csDown(uint3 id : SV_DispatchThreadID) {  // P.b.x: level l made here, b.y: levels; b.zw: the finer picture's size
    int2 size = int2(P.b.zw); if (any(int2(id.xy) * 2 >= size)) return; cK[id.xy] = 0; cC[id.xy] = 0; cD[id.xy] = 0; cT[id.xy] = 0; cS[id.xy] = 0; int l = int(P.b.x), n = int(P.b.y); int2 at = 0; Texel s; s.ok = false;
    for (int k = 0; k < 4 && !s.ok; ++k) { at = int2(id.xy) * 2 + int2(k & 1, k >> 1); if (any(at >= size)) continue; s = fine(at); } if (!s.ok) return; float3 way = objs[(s.k >> 24) - 2].mfp.rgb;  // (the study's key holds 254 things)
#ifdef FULL
    uint i = at.y * P.size.x + at.x; float4 C = float4(sC[i].rgb, tH[at].w);
#else
    float4 C = fC[at];
#endif
    static const float f[3] = { 3. / 8, 1. / 4, 1. / 16 }; float3 v = s.v, g = unpackN(s.k), sumD = 0, sumT = 0; float z = -dot(v, P.rz.xyz), px = z * 2 * P.ry.w / P.size.y, wide = exp2(float(l - 1)), all = 0, vg = min(dot(v, g), -.05 * length(v)), iz = 1 / (2 * px * px * wide * wide); float3 ax = P.rx.xyz * (2 * P.rx.w / P.size.x) * wide, ay = P.ry.xyz * (-2 * P.ry.w / P.size.y) * wide, r0 = v / z;
    for (int y = -2; y <= 2; ++y) for (int x = -2; x <= 2; ++x) {
        int2 q = at + int2(x, y) * 4; float q0 = f[abs(x)] * f[abs(y)]; float3 a = ax * x + ay * y, r = r0 + a; float flat2 = dot(a, a) * z * z, t = vg / min(dot(r, g), -.05 * length(r)); float3 e = r * t - v; all += q0 * exp(-max(dot(e, e) - flat2, 0) * iz);
        if (any(q < 0) || any(q >= size)) continue; Texel u = fine(q); if (u.k >> 24 != s.k >> 24) continue; float3 d = u.v - v; float ww = q0 * exp(-max(dot(d, d) - flat2, 0) * iz) * sameSide(unpackN(u.k), g);
#ifdef FULL
        sumD += tD[q].rgb * ww; sumT += tT[q].rgb * ww;
#else
        sumD += fD[q].rgb * ww; sumT += fT[q].rgb * ww;
#endif
    }
    sumD /= max(all, 1e-6); sumT /= max(all, 1e-6); float3 c = C.rgb, kap = kappaOf(clamp(c, 0, .999), way); float lo = sqrt(sigmaPx(l - 1) * sigmaPx(l)), hi = sqrt(sigmaPx(l) * sigmaPx(l + 1)); float3 add = (share(kap, hi * px) - share(kap, lo * px)) * sumD;
    if (C.w > 0) { float3 w = widthThrough(c, way, C.w) / px; w = clamp(w * w, 0, (exp2(2.0 * n) - 1) / 3); float a = (exp2(2.0 * (l - 1)) - 1) / 3, m = (exp2(2.0 * l) - 1) / 3, b = (exp2(2.0 * (l + 1)) - 1) / 3; add += select(w < m, saturate((w - a) / (m - a)), saturate((b - w) / (b - m))) * sumT; }
    cK[id.xy] = uint4(asuint(v), s.k); cC[id.xy] = C; cD[id.xy] = float4(sumD, 1); cT[id.xy] = float4(sumT, 1); cS[id.xy] = float4(add, 1);
}
// What the coarser picture holds at a texel of the finer one: between its four texels, over what is the same surface.
float3 up(int2 at, float3 v, uint k, int2 size, float wide) {
    float3 g = unpackN(k), sum = 0; float all = 0, z = -dot(v, P.rz.xyz), px = z * 2 * P.ry.w / P.size.y * wide; int2 b = at >> 1; float2 f = float2(at & 1) * .5;
    for (int j = 0; j < 4; ++j) { int2 q = b + int2(j & 1, j >> 1); if (any(q >= size)) continue; uint4 u = uK[q]; if (u.w >> 24 != k >> 24) continue; float w = ((j & 1) != 0 ? f.x : 1 - f.x) * ((j >> 1) != 0 ? f.y : 1 - f.y) + 1e-3; float d = dot(asfloat(u.xyz) - v, g) / px; w *= exp(-d * d * 2) * sameSide(unpackN(u.w), g) + 1e-6; sum += uS[q].rgb * w; all += w; }
    return all > 1e-5 ? sum / all : 0;
}
[shader("compute")][numthreads(8, 8, 1)]
void csUp(uint3 id : SV_DispatchThreadID) { int2 size = int2(P.b.zw); if (any(int2(id.xy) >= size)) return; uint4 u = fK[id.xy]; if (u.w == 0) return; cS[id.xy] += float4(up(int2(id.xy), asfloat(u.xyz), u.w, (size + 1) / 2, P.b.x), 0); }
[shader("compute")][numthreads(8, 8, 1)]
void csPutUp(uint3 id : SV_DispatchThreadID) { if (any(id.xy >= P.size)) return; uint i = id.y * P.size.x + id.x; uint2 u = tK[id.xy]; if (u.y == 0) return; sOut[i].rgb += tS[id.xy].rgb + sC[i].rgb * up(int2(id.xy), rayAt(int2(id.xy)) * asfloat(u.x), u.y, (int2(P.size) + 1) / 2, 2); }
