// The chosen way, written for speed: shares of a lamp's points among neighbours by rays, rays of its own where a pixel is alone.
// Passes: csPack (what a raster stage leaves), csFirst, csNeed, csRest, csEdges, csAlone, csOwn, csGather twice. csAgain: the second view of a blurred frame takes the first one's light.
#include "surfaces.slang"
#ifndef SAMPLES
#define SAMPLES 4
#endif
#ifndef LAMPS
#define LAMPS 1
#endif
#ifndef OWN
#define OWN 16
#endif
#ifndef LEAST
#define LEAST 0.5
#endif
#ifndef KEEN
#define KEEN 0.5
#endif
#ifndef ALL  // every ray in every tile: to see what leaving them out does
#define ALL 0
#endif
#ifndef NEAREST  // 1: the nearest thing in the way tells the edge's width, whatever the shape of the structure; 0: any
#define NEAREST 0
#endif
#ifndef SHORT  // the fill alone: rays no longer than its reach
#define SHORT 0
#endif
#ifndef CALM  // so many rays that agree are enough to ask no more
#define CALM 16
#endif
#ifndef ALONG
#define ALONG 1
#endif
#ifndef HORIZON
#define HORIZON 1
#endif
#ifndef FG  // a side of the groups of the first rays
#define FG 8
#endif
#ifndef UP
#define UP 4
#endif
#ifndef PART  // the half sphere in two: 1: what stands nearer than a sixth of the reach, asked at every pixel by rays no longer; 2: the light of the rays that get past it, which is smooth, asked coarsely; 0: all at once
#define PART 0
#endif
#ifndef COARSE  // the passes run on one pixel in COARSE x COARSE of the picture; P.size is then the coarse size
#define COARSE 1
#endif
#ifndef NEARPX  // a hit nearer than so many (coarse) pixels is a contact's
#define NEARPX 2.0
#endif
#ifndef CONTACT  // from this share of such hits on a pixel asks for itself
#define CONTACT 0.25
#endif
#ifndef TILED
#define TILED 0
#endif
#ifndef GLASS
#define GLASS 0
#define GLASSALPHA 0
#endif
#ifndef KNOWN
#define KNOWN 0
#endif
struct Pat { float2 lamp, px; float4 more; };
StructuredBuffer<Pat> pat;
RaytracingAccelerationStructure tlas;
#ifndef MOVE  // 1: a still surface asks what the moving things take from it (tlas holds them alone; a ray that meets one asks the still scene, tlasC, what it would have brought), a moving one asks for all of its light (tlasB)
#define MOVE 0
#endif
#ifndef COUNT
#define COUNT 0
#endif
RWStructuredBuffer<uint> count;
#ifndef CHOSEN  // 1: only the surfaces marked by z ask, w = 0; the others hold their light already, w = 1
#define CHOSEN 0
#endif
RaytracingAccelerationStructure tlasB, tlasC;
#ifndef MANY  // more groups than the packed surface has bits for: read by the triangle
#define MANY 0
#endif
#ifndef EACH  // a structure for each moment instead of one with a mask
#define EACH 0
#endif
RaytracingAccelerationStructure tlasE[8];
Texture2DArray<float4> tP, tG, tN;
Texture2D<uint> tC;
RWTexture2DArray<uint2> outK, outS;
Texture2DArray<uint2> tK, tS;  // tK: depth, the triangle's normal and the number of surfaces; tS: the shading normal, the samples covered, the moving group; the triangle
Texture2DArray<float4> inV;
RWTexture2DArray<float4> outV;     // three lamps in ten bits; w in thirds: 0 shared; the pixel has asked for itself and 1 shares on along its row, 2 along its column, 3 with nobody
Texture2DArray<float3> inD;
RWTexture2DArray<float3> outD;     // the width of the edge, metres on the receiver
RWTexture2D<uint> outB;  Texture2D<uint> inB;      // by 4 x 4 pixels: lamps that some ray missed, and that some ray reached
RWTexture2D<float4> outW; Texture2D<float4> inW;   // by 4 x 4 pixels: the width of the edges
RWStructuredBuffer<uint> args, list;
StructuredBuffer<uint> tiles;

uint oct(float3 n, uint bits) { n /= abs(n.x) + abs(n.y) + abs(n.z); float2 e = n.z >= 0 ? n.xy : (1 - abs(n.yx)) * select(n.xy >= 0, 1, -1); float m = float((1u << bits) - 1); uint2 u = uint2(saturate(e * .5 + .5) * m + .5); return u.x | u.y << bits; }
float3 unoct(uint p, uint bits) { uint m = (1u << bits) - 1; float2 e = float2(p & m, p >> bits & m) / float(m) * 2 - 1; float3 n = float3(e, 1 - abs(e.x) - abs(e.y)); if (n.z < 0) n.xy = (1 - abs(n.yx)) * select(n.xy >= 0, 1, -1); return normalize(n); }
[shader("compute")][numthreads(8, 8, 1)]
void csPack(uint3 i : SV_DispatchThreadID) {
    uint n = tC[i.xy]; if (n == 0) { outK[uint3(i.xy, 0)] = 0; return; }
    for (uint k = 0; k < n; ++k) { uint3 q = uint3(i.xy, k); float4 p = tP[q], s = tN[q]; uint tri = asuint(p.w) - 1; outK[q] = uint2(asuint(-dot(p.xyz - P.eye.xyz, P.rz.xyz)), oct(tG[q].xyz, 14) | n << 28); outS[q] = uint2(oct(s.xyz, 11) | uint(s.w + .5) << 22 | G[F[tri * 3]] << 26, tri); }
}
// The same straight from the triangles' numbers, as an engine would.
[shader("compute")][numthreads(8, 8, 1)]
void csKeys(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= P.size)) return; float4 pos[4]; float3 geo[4], shn[4]; float cov[4]; uint tri[4], mask[4]; uint n; surfaces(i.xy, n, pos, geo, shn, cov, tri, mask); if (n == 0) { outK[uint3(i.xy, 0)] = 0; return; }
    for (uint k = 0; k < n; ++k) { uint3 q = uint3(i.xy, k); outK[q] = uint2(asuint(-dot(pos[k].xyz / cov[k] - P.eye.xyz, P.rz.xyz)), oct(normalize(geo[k]), 14) | n << 28); outS[q] = uint2(oct(shn[k], 11) | mask[k] << 22 | G[F[tri[k] * 3]] << 26, tri[k]); }
}
Surf surf(uint2 px, uint k, uint2 a, out uint g) {
    uint b = tS[uint3(px, k)].x, m = b >> 22 & 15; float2 c = 0; for (uint s = 0; s < 4; ++s) if (m >> s & 1) c += kSample[s]; c /= max(countbits(m), 1);
    Surf s; s.g = unoct(a.y & 0xfffffff, 14);
#if COARSE > 1
    uint at = tS[uint3(px, k)].y; float3 mid = viewRay(float2(px) + .5), to = viewRay(float2(px) + (float2(at & 15, at >> 4 & 15) + .5) / COARSE); s.p = P.eye.xyz + to * (asfloat(a.x) * dot(mid, s.g) / dot(to, s.g));
#else
    s.p = P.eye.xyz + viewRay(float2(px) + c) * asfloat(a.x);
#endif
     s.n = unoct(b & 0x3fffff, 11); s.cov = 1; s.tri = 0;
#if KNOWN
    sKnown = known[uint3(px, k)];
#endif
#if MANY
    g = G[F[tS[uint3(px, k)].y * 3]];
#else
    g = b >> 26;
#endif
    footprint(s); return s;
}
float3 carry(float3 p, uint g, uint a, uint b) {
    if (P.kind == 2 && g == 1) return p + float3(0, 0, rippleZ(p.xy, times[b]) - rippleZ(p.xy, times[a]));
    uint i = (a * P.groups + g) * 3, j = (b * P.groups + g) * 3; float3 d = p - float3(xf[i].w, xf[i + 1].w, xf[i + 2].w); float3 r = xf[i].xyz * d.x + xf[i + 1].xyz * d.y + xf[i + 2].xyz * d.z;
    float4 q = float4(r, 1); return float3(dot(xf[j], q), dot(xf[j + 1], q), dot(xf[j + 2], q));
}
bool faces(Lamp L, Surf s) {
    float3 n = s.n; if (L.at.w > 1.5) { float3 c = L.at.xyz - s.p; float r2 = dot(c, c); return dot(c, n) > -L.u.w && (L.fit.z <= 0 || r2 < L.fit.z * L.fit.z) && rimOf(L, -dot(L.w.xyz, c) * rsqrt(r2)) > 0; } if (L.at.w > 0) return dot(-L.w.xyz, n) > -max(L.u.w, L.v.w);
    float3 d = L.at.xyz - s.p; return dot(d, n) + abs(dot(L.u.xyz, n)) * L.u.w + abs(dot(L.v.xyz, n)) * L.v.w > 0 && dot(d, L.w.xyz) < 0;
}
float ray(float3 o, float3 d, float far, uint mask, out float hit) {
    RayDesc r; r.Origin = o; r.Direction = d; r.TMin = 0; r.TMax = far; hit = 0;
#if GLASS
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q; q.TraceRayInline(tlas, RAY_FLAG_NONE, mask, r); float v = 1;
    while (q.Proceed()) { if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) { v *= 1 - GLASSALPHA; hit = max(hit, q.CandidateTriangleRayT()); } }
    if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) { hit = q.CommittedRayT(); return 0; } return v;
#else
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_FORCE_OPAQUE> q; q.TraceRayInline(
#if EACH
        tlasE[NonUniformResourceIndex(firstbitlow(mask))]
#else
        tlas
#endif
        , NEAREST ? RAY_FLAG_NONE : RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH, EACH ? 255 : mask, r); q.Proceed();
    if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) { hit = q.CommittedRayT(); return 0; } return 1;
#endif
}
uint share(uint2 p) { uint k = ((p.x & 1) | (p.y & 1) << 1) | ((p.x >> 1 & 1) | (p.y >> 1 & 1) << 1) << 2; return k + 16 * ((p.x >> 2 & 1) | (p.y >> 2 & 1) << 1); }
// One ray to point a of lamp L. num, den: what arrives and what could; wide, met: the widths of the edges of what is in the way.
float ray2(float3 o, float3 d, float far, uint mask, out float hit) {  // against what moves alone
    RayDesc r; r.Origin = o; r.Direction = d; r.TMin = 0; r.TMax = far; hit = 0; RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_FORCE_OPAQUE> q; q.TraceRayInline(tlasB, RAY_FLAG_NONE, mask, r); q.Proceed(); if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) { hit = q.CommittedRayT(); return 0; } return 1;
}
void tell(uint i) {
#if COUNT
    InterlockedAdd(count[i], 1);
#endif
}
void ask(Lamp L, Surf s, uint g, Pat a, inout float num, inout float den, inout float wide, inout float met) {
    float3 p = s.p + s.dx * a.px.x + s.dy * a.px.y; uint m = uint(a.more.x * 8); if (g != 0) p = carry(p, g, P.moment, m);
    float dist, w; float3 d = towards(L, p, lampPoint(L, a.lamp * .5 + .5), s.n, dist, w); if (w <= 0) return;
    float hit = 0, v; float3 o = p + s.g * (5e-4 + s.z * 1e-4);
#if KNOWN
    uint b = sKnown >> 3 * sLamp & 7;
    if ((b & 2) != 0) v = 0; else if (b == 1) v = 1; else if (b == 5) { v = ray2(o, d, dist - .001, 1u << m, hit); tell(17); } else { v = ray(o, d, dist - .001, 1u << m, hit); tell(16); }
#else
    v = ray(o, d, dist - .001, 1u << m, hit); tell(16);
#endif
    num += w * v; den += w;
    if (hit > 0) { wide += L.at.w == 1 ? hit * L.u.w * 2 : max(L.u.w, L.v.w) * 2 * hit / max(dist - hit, .05); met++; }
}
// Point k of the pattern, or the next one of its run that the surface can see: a lamp half under a surface's horizon leaves some pixels no point of their own, and "nothing asked" must not be averaged in as light.
Pat point(Lamp L, Surf s, uint k) {
    Pat a = pat[k]; if (!HORIZON) return a;
    for (uint q = 1; q < 16; ++q) { float dist, w; towards(L, s.p, lampPoint(L, a.lamp * .5 + .5), s.n, dist, w); if (w > 0) return a; a = pat[(k & ~63u) | (k + q * 37 & 63)]; }
    return a;
}
// The sky and the fill instead of lamps, from one ray over the half sphere by the cosine. x: the sky is seen; y: how far the way is free, up to the reach.
#ifndef SKY
#define SKY 0
#endif
void askSky(Surf s, uint g, float3 t, float3 b, Pat a, inout float3 o, inout float3 wide, inout float3 met) {  // o.z: hits so near that a coarse pixel cannot tell their edge
    float3 p = s.p + (s.dx * a.px.x + s.dy * a.px.y) / COARSE; uint m = uint(a.more.x * 8); if (g != 0) p = carry(p, g, P.moment, m); float2 u = a.lamp * .5 + .5; float r = sqrt(u.x), f = 2 * kPi * u.y;
    RayDesc q; q.Origin = p + s.g * (5e-4 + s.z * 1e-4); q.Direction = normalize(t * (r * cos(f)) + b * (r * sin(f)) + s.n * sqrt(1 - u.x)); q.TMin = 0; q.TMax = PART == 1 ? P.fill.w / 6 : SHORT ? P.fill.w : 1e4;
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_FORCE_OPAQUE> c;
#if MOVE
    if (g != 0) c.TraceRayInline(tlasB, RAY_FLAG_NONE, 1u << m, q);
    else {
        c.TraceRayInline(tlas, RAY_FLAG_NONE, 1u << m, q); c.Proceed(); if (c.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return; float h = c.CommittedRayT();
        RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_FORCE_OPAQUE> c2; c2.TraceRayInline(tlasC, RAY_FLAG_NONE, 255, q); c2.Proceed(); bool open = c2.CommittedStatus() != COMMITTED_TRIANGLE_HIT; float far = open ? 1e9 : c2.CommittedRayT(), R = P.fill.w; if (far <= h) return;
        o.xy += float2(open ? 1 : 0, (far < R ? far / R * .5 : 1) - (h < R ? h / R * .5 : 1)); wide += float3(h, min(h, R), 0); met += float3(1, 1, 0); return;
    }
#else
    c.TraceRayInline(tlas, RAY_FLAG_NONE, 1u << m, q);
#endif
    c.Proceed(); if (c.CommittedStatus() != COMMITTED_TRIANGLE_HIT) { o += PART == 1 ? float3(1, 0, 0) : PART == 2 ? float3(1, 1, 1) : float3(1, 1, 0); return; }
    float h = c.CommittedRayT();
#if PART == 1  // x: got past; y: the fill of those that did not, in sixths
    o.y += h / P.fill.w * 6; wide += float3(h, h, 0); met += float3(1, 1, 0); return;
#elif PART == 2  // z: got past
    if (h < P.fill.w / 6) return; o.z += 1;
#endif
     bool in_ = h < P.fill.w; 
#if PART == 0
    o.z += h < NEARPX * length(s.dx) ? 1 : 0;
#endif
    o.y += in_ ? h / P.fill.w * .5 : 1; wide += float3(h, in_ ? h : 0, 0); met += float3(1, in_ ? 1 : 0, 0);
}
// How much of a surface's half sphere the moving things can cover at most: each one's box seen from there, and no more than its height over the horizon lets it.
// Of each surface and lamp, 3 bits a lamp: the key views saw it and all about it lit; dark; something moving may stand between.
Texture2DArray<uint> known; static uint sKnown = 0, sLamp = 0;
bool3 decided(uint3 at) {
#if KNOWN
    uint3 b = known[at] >> uint3(0, 3, 6) & 7; return b != 0 && b != 5;
#else
    return false;
#endif
}
struct Box { float4 c, h; };  // by group, in its own space
StructuredBuffer<Box> boxes;
#ifndef FADE0
#define FADE0 0.1
#define FADE1 0.3
#endif
float near_(Surf s) {
    float b = 0;
    for (uint g = 1; g < P.groups; ++g) {
        Box x = boxes[g]; uint k = (P.moment * P.groups + g) * 3; float3 A = xf[k].xyz, B = xf[k + 1].xyz, C = xf[k + 2].xyz, d = s.p - float3(xf[k].w, xf[k + 1].w, xf[k + 2].w), q = A * d.x + B * d.y + C * d.z - x.c.xyz, n = A * s.n.x + B * s.n.y + C * s.n.z, h = x.h.xyz;
        float up = dot(abs(n), h) - dot(n, q); if (up <= 0) continue; float3 o = max(abs(q) - h, 0), e = abs(q) / max(length(q), 1e-6); float d2 = dot(o, o), area = 4 * (h.y * h.z * e.x + h.x * h.z * e.y + h.x * h.y * e.z); b += area / (area + kPi * d2) * saturate(up / sqrt(max(d2, 1e-8)));
    }
    return b;
}
float fade(float b) { return smoothstep(FADE0, FADE1, b); }
static uint tileLamps = 7;  // a tile's entry: 14 and 14 bits, and the lamps that it is listed for
uint2 tileOf(uint3 id, uint3 group, uint3 lane) {
#if TILED
    uint t = tiles[group.x + P.n]; tileLamps = t >> 28; return uint2(t & 0x3fff, t >> 14 & 0x3fff) * 8 + lane.xy;
#else
    return id.xy;
#endif
}
groupshared uint seen[FG * FG / 16];
groupshared float3 gLo[64], gHi[64], gWide[64], gMet[64];

// The first ray of every pixel; neighbours' first rays go to different quarters of a lamp.
[shader("compute")][numthreads(FG, FG, 1)]
void csFirst(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    
#if FG == 16
    lane.xy = uint2(at & 7, at >> 3 & 7) + 8 * uint2(at >> 6 & 1, at >> 7); id.xy = group.xy * 16 + lane.xy;  // 8 x 8 after 8 x 8: threads that run together stand together
#endif
    uint2 i = tileOf(id, group, lane); if (at < FG * FG / 16) seen[at] = 0; GroupMemoryBarrierWithGroupSync(); uint bits = 0;
    if (all(i < P.size)) {
        uint2 a = tK[uint3(i, 0)]; uint n = a.y >> 28, sh = share(i);
        for (uint k = 0; k < n; ++k) {
            if (k > 0) a = tK[uint3(i, k)]; uint g; Surf s = surf(i, k, a, g); float3 o = 1, e = 0;
            for (uint j = 0; j < LAMPS; ++j) { sLamp = j; Lamp L = lamps[j]; if (!faces(L, s)) continue; uint b = sKnown >> 3 * j & 7; if (KNOWN && b != 0 && b != 5) { o[j] = b == 1 ? 1 : 0; bits |= (b == 1 ? 16u : 1u) << j; continue; } float num = 0, den = 0, wide = 0, met = 0; ask(L, s, g, point(L, s, sh * SAMPLES + ((sh ^ sh >> 2) & (SAMPLES - 1))), num, den, wide, met); if (den > 0) { o[j] = num / den; e[j] = wide; bits |= (o[j] < .999 ? 1u << j : 0) | (o[j] > .001 ? 16u << j : 0); } }
            outV[uint3(i, k)] = float4(o, 0); outD[uint3(i, k)] = e;
        }
    }
    uint q = (lane.x >> 2) + (lane.y >> 2) * (FG / 4); if (bits != 0) InterlockedOr(seen[q], bits); GroupMemoryBarrierWithGroupSync();
    if (at < FG * FG / 16) { uint2 b = i / FG * (FG / 4) + uint2(at % (FG / 4), at / (FG / 4)); if (all(b < (P.size + 3) / 4)) { outB[b] = seen[at]; outW[b] = 0; } }
}
// All of a pixel's rays to the sky.
[shader("compute")][numthreads(8, 8, 1)]
void csSkyAll(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    uint2 i = id.xy; float3 lo = 1, hi = 0, W = 0, M = 0;
    if (all(i < P.size)) {
        uint2 a = tK[uint3(i, 0)]; uint n = a.y >> 28, sh = share(i);
        for (uint k = 0; k < n; ++k) {
            if (k > 0) a = tK[uint3(i, k)]; uint g; Surf s = surf(i, k, a, g); float3 o = 0, wide = 0, met = 0, t, b; basis(s.n, t, b); for (uint q = 0; q < SAMPLES; ++q) askSky(s, g, t, b, pat[sh * SAMPLES + q], o, wide, met); o /= SAMPLES;
            outV[uint3(i, k)] = float4(o, 0); lo = min(lo, o); hi = max(hi, o); W += wide / max(met, 1); M += select(met > 0, 1.0, 0.0);
        }
    }
    gLo[at] = lo; gHi[at] = hi; gWide[at] = W; gMet[at] = M; GroupMemoryBarrierWithGroupSync();
    if (at < 4) { lo = 1; hi = 0; W = 0; M = 0; uint2 c = uint2(at & 1, at >> 1) * 4; for (uint y = 0; y < 4; ++y) for (uint x = 0; x < 4; ++x) { uint q = c.x + x + (c.y + y) * 8; lo = min(lo, gLo[q]); hi = max(hi, gHi[q]); W += gWide[q]; M += gMet[q]; }
        uint2 b = group.xy * 2 + uint2(at & 1, at >> 1); if (all(b < (P.size + 3) / 4)) outW[b] = float4(select(hi - lo > 2e-3, W / max(M, 1), 0), 0); }
}
[shader("compute")][numthreads(1, 1, 1)] void csZero(uint3 i : SV_DispatchThreadID) { for (uint k = 0; k < 16; ++k) args[k] = (k & 3) == 0 ? 0 : 1; }
// The tiles where first rays near by disagree.
[shader("compute")][numthreads(8, 8, 1)]
void csNeed(uint3 i : SV_DispatchThreadID) {
    uint2 tn = (P.size + 7) / 8; if (any(i.xy >= tn)) return; int2 b = int2(i.xy) * 2, lim = int2((P.size + 3) / 4) - 1; uint m = 0; for (int y = -1; y <= 2; ++y) for (int x = -1; x <= 2; ++x) m |= inB[clamp(b + int2(x, y), 0, lim)];
    uint l = ALL ? 7 : m & m >> 4 & 7; if (l != 0) { uint o; InterlockedAdd(args[0], 1, o); list[o] = i.x | i.y << 14 | l << 28; }
}
// The other rays there, and how wide the edges are by 4 x 4 pixels.
[shader("compute")][numthreads(8, 8, 1)]
void csRest(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    uint2 i = tileOf(id, group, lane); float3 lo = 1, hi = 0, W = 0, M = 0;
    if (all(i < P.size)) {
        uint2 a = tK[uint3(i, 0)]; uint n = a.y >> 28, sh = share(i);
        for (uint k = 0; k < n; ++k) {
            if (k > 0) a = tK[uint3(i, k)]; uint g; Surf s = surf(i, k, a, g); float3 o = 1, e = 0, v0 = outV[uint3(i, k)].xyz, e0 = outD[uint3(i, k)];
            for (uint j = 0; j < LAMPS; ++j) { sLamp = j; Lamp L = lamps[j]; if (!faces(L, s)) continue; if ((tileLamps >> j & 1) == 0 || (KNOWN && (sKnown >> 3 * j & 7) != 0 && (sKnown >> 3 * j & 7) != 5)) { o[j] = v0[j]; continue; } float num = 0, den = 0, wide = 0, met = 0; uint first = (sh ^ sh >> 2) & (SAMPLES - 1);
                { Pat f = point(L, s, sh * SAMPLES + first); float3 p = s.p + s.dx * f.px.x + s.dy * f.px.y; if (g != 0) p = carry(p, g, P.moment, uint(f.more.x * 8)); float dist, w; towards(L, p, lampPoint(L, f.lamp * .5 + .5), s.n, dist, w); if (w > 0) { num = w * v0[j]; den = w; wide = e0[j]; met = e0[j] > 0 ? 1 : 0; } }
                for (uint t = 1; t < SAMPLES; ++t) ask(L, s, g, point(L, s, sh * SAMPLES + (t ^ first)), num, den, wide, met);
                if (den > 0) o[j] = num / den; e[j] = met > 0 ? wide / met : 0; }
            outV[uint3(i, k)] = float4(o, 0); lo = min(lo, o); hi = max(hi, o); W += e; M += select(e > 0, 1.0, 0.0);
        }
    }
    gLo[at] = lo; gHi[at] = hi; gWide[at] = W; gMet[at] = M; GroupMemoryBarrierWithGroupSync();
    if (at < 4) { lo = 1; hi = 0; W = 0; M = 0; uint2 c = uint2(at & 1, at >> 1) * 4; for (uint y = 0; y < 4; ++y) for (uint x = 0; x < 4; ++x) { uint q = c.x + x + (c.y + y) * 8; lo = min(lo, gLo[q]); hi = max(hi, gHi[q]); W += gWide[q]; M += gMet[q]; }
        uint2 b = i / 8 * 2 + uint2(at & 1, at >> 1); if (all(b < (P.size + 3) / 4)) outW[b] = float4(select(hi - lo > 2e-3, W / max(M, 1), 0), 0); }
}
// The tiles that hold an edge; after them those the pass across must also do for the pass down.
[shader("compute")][numthreads(8, 8, 1)]
void csEdges(uint3 i : SV_DispatchThreadID) {
    uint2 tn = (P.size + 7) / 8; if (any(i.xy >= tn)) return; int2 b = int2(i.xy) * 2, lim = int2((P.size + 3) / 4) - 1; bool here = false, near = false;
    for (int y = -3; y <= 4; ++y) for (int x = -1; x <= 2; ++x) if (any(inW[clamp(b + int2(x, y), 0, lim)].xyz > 0)) { near = true; if (y >= -1 && y <= 2) here = true; }
    uint o; uint id = i.x | i.y << 14, cap = tn.x * tn.y; if (here) { InterlockedAdd(args[0], 1, o); list[o] = id; } if (near) { InterlockedAdd(args[4], 1, o); list[cap + o] = id; }
}
float3 widthAt(int2 p) {
    float3 wd = 0, wc = 0; int2 t = (p - 2) >> 2; for (int y = 0; y < 2; ++y) for (int x = 0; x < 2; ++x) { int2 q = clamp(t + int2(x, y), 0, (int2(P.size) + 3) / 4 - 1); float2 d = 1 - abs((float2(p) + .5) / 4 - (float2(q) + .5)); float3 v = inW[q].xyz, g = max(d.x * d.y, 1e-3) * select(v > 0, 1.0, 0.0); wd += v * g; wc += g; } return wd / max(wc, 1e-6);
}
struct Near { float3 g; float d, tol; };
// The plane of a surface, and a pixel's two sides on it: all a neighbour must agree with.
Near near(uint2 i, uint2 a, out float2 side) {
    float3 r = viewRay(float2(i) + .5) * asfloat(a.x); Surf s; s.g = unoct(a.y & 0xfffffff, 14); s.p = P.eye.xyz + r; footprint(s); side = float2(length(s.dx), length(s.dy));
    Near m; m.g = s.g; m.d = dot(r, s.g); m.tol = 1 / (side.x * 1.5 + 1e-4); return m;
}
uint match(Near m, int2 q, out float w) {
    w = 0; uint2 a = tK[uint3(q, 0)]; uint n = a.y >> 28; float3 r = viewRay(float2(q) + .5);
    for (uint j = 0; j < n; ++j) { if (j > 0) a = tK[uint3(q, j)]; w = saturate(1 - abs(dot(r, m.g) * asfloat(a.x) - m.d) * m.tol); if (w > 0 && dot(unoct(a.y & 0xfffffff, 14), m.g) > .9) return j; }
    w = 0; return 4;
}
// 1 2 2 2 1 along a line, 1 2 1 or less where the edge is narrow, 1 2 2 2 2 2 2 2 1 where it is wide.
float3 weight(int a, float3 three, float3 five, float3 nine) { return a == 1 ? three * (1 + five) : a == 2 ? five * (1 + nine) : a == 3 ? 2 * nine : nine; }
void reach(float3 wd, float px, out float3 three, out float3 five, out float3 nine) { float3 x = wd / px * KEEN; three = saturate(x - .5); five = saturate(x * .5 - 1); nine = saturate(x * .125 - 1); }
// Where too few neighbours lie on the surface, or the edge is too narrow to share, and the rays seen do not all agree.
// They are listed, a surface of a pixel an entry with its lamps, and nothing else is written: what a pixel decides must not hang on which of its neighbours came first.
RWStructuredBuffer<uint2> own; StructuredBuffer<uint2> owns;
void listOwn(uint2 i, uint k, uint which, uint along) { uint o; InterlockedAdd(args[8], 1, o); own[o] = uint2(i.x | i.y << 16, k | which << 2 | along << 5); }
[shader("compute")][numthreads(8, 8, 1)]
void csAlone(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    uint2 i = tileOf(id, group, lane); if (any(i >= P.size)) return; float3 wd = widthAt(i); if (!any(wd > 0)) return;
    uint2 a = tK[uint3(i, 0)]; uint n = a.y >> 28;
    for (uint k = 0; k < n; ++k) {
        if (CHOSEN && inV[uint3(i, k)].w > .5) continue; if (k > 0) a = tK[uint3(i, k)]; float2 side; Near m = near(i, a, side); float3 cover = 1, lo = inV[uint3(i, k)].xyz, hi = lo, part[2]; uint many = 1;
        for (uint ax = 0; ax < 2; ++ax) { int2 dir = ax == 0 ? int2(1, 0) : int2(0, 1); float3 three, five, nine; reach(wd, side[ax], three, five, nine); float3 W = 2;
            for (int x = -2; x <= 2; ++x) { if (x == 0) continue; int2 q = int2(i) + dir * x; if (any(q < 0) || any(q >= int2(P.size))) continue; float w; uint j = match(m, q, w); if (j == 4) continue; float3 v = inV[uint3(q, j)].xyz; lo = min(lo, v); hi = max(hi, v); many++; W += w * weight(abs(x), three, five, 0); } part[ax] = W / 8; cover *= part[ax]; }
        bool3 ask3 = cover < LEAST && wd > 0 && !decided(uint3(i, k)); if (many * SAMPLES >= CALM) ask3 = ask3 && hi - lo > 2e-3; if (!any(ask3)) continue;
        bool row = ALONG && all(part[0] >= .9 || !ask3), col = ALONG && all(part[1] >= .9 || !ask3); listOwn(i, k, dot(uint3(ask3), uint3(1, 2, 4)), row ? 1 : col ? 2 : 3);  // a floor seen flat has neighbours along its rows, a leg along its columns
    }
}
[shader("compute")][numthreads(1, 1, 1)] void csOwnArgs(uint3 i : SV_DispatchThreadID) { args[12] = (args[8] + 63) / 64; args[13] = args[14] = 1; args[9] = args[8]; }
[shader("compute")][numthreads(64, 1, 1)]
void csOwn(uint3 id : SV_DispatchThreadID) {
    // Those that share on hold four sets of points between them, the others all the same one: other points would leave a pattern.
    if (id.x >= args[8]) return; uint2 e = owns[id.x]; uint2 i = uint2(e.x & 0xffff, e.x >> 16); uint k = e.y & 3, along = e.y >> 5, set = along == 1 ? i.x & 3 : along == 2 ? i.y & 3 : 0, g; Surf s = surf(i, k, tK[uint3(i, k)], g); float3 v = outV[uint3(i, k)].xyz;
#if SKY
    { float3 o = 0, wide = 0, met = 0, t, b; basis(s.n, t, b); for (uint q = 0; q < OWN; ++q) askSky(s, g, t, b, pat[set * 16 + q], o, wide, met); o /= OWN;
#if MOVE
    if (g == 0) o *= fade(near_(s));
#endif
    outV[uint3(i, k)] = float4(o, along / 3.); return; }
#endif
    for (uint j = 0; j < LAMPS; ++j) { if ((e.y >> (2 + j) & 1) == 0) continue; sLamp = j; Lamp L = lamps[j]; if (!faces(L, s)) continue; float num = 0, den = 0, wide = 0, met = 0; for (uint t = 0; t < OWN; ++t) ask(L, s, g, pat[set * 16 + t], num, den, wide, met); v[j] = den > 0 ? num / den : 1; }
    outV[uint3(i, k)] = float4(v, along / 3.); outD[uint3(i, k)] = float3(e.y >> 2 & 1, e.y >> 3 & 1, e.y >> 4 & 1);
}
[shader("compute")][numthreads(8, 8, 1)]
void csGather(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    uint2 i = tileOf(id, group, lane); if (any(i >= P.size)) return; uint2 a = tK[uint3(i, 0)]; uint n = a.y >> 28; int2 dir = P.pass == 0 ? int2(1, 0) : int2(0, 1); float3 wd = widthAt(i); bool any_ = any(wd > 0);
    for (uint k = 0; k < n; ++k) {
        float4 v0 = inV[uint3(i, k)]; uint along = uint(v0.w * 3 + .5); bool3 on = any_ && (along == 0 || along == 1 + P.pass);
#if !SKY
        if (any_ && !all(on)) on = inD[uint3(i, k)] < .5;  // a lamp with a narrow edge was asked for by itself; another's few rays are nothing without the neighbours'
        on = on && !decided(uint3(i, k));
#endif
        if (!any(on)) { outV[uint3(i, k)] = v0; continue; }
        if (k > 0) a = tK[uint3(i, k)]; float2 side; Near m = near(i, a, side); float3 three, five, nine; reach(wd, side[P.pass], three, five, nine); int far = any(nine > 0) ? 4 : any(five > 0) ? 2 : 1; float3 sum = v0.xyz * 2, W = 2;
        for (int x = -far; x <= far; ++x) { if (x == 0) continue; int2 q = int2(i) + dir * x; if (any(q < 0) || any(q >= int2(P.size))) continue; float w; uint j = match(m, q, w); if (j == 4) continue; float3 f = w * weight(abs(x), three, five, nine); sum += inV[uint3(q, j)].xyz * f; W += f; }
        outV[uint3(i, k)] = float4(select(on, sum / W, v0.xyz), v0.w);
    }
}
// The second view of a blurred frame: each surface looks where it stood in the first one. w: 1 where it was found; csOwn asks for the rest.
#ifndef BOTH
#define BOTH 0
#endif
Texture2DArray<float4> oldA; RWTexture2DArray<float4> outA;  // the sky's light goes along
Texture2DArray<uint2> oldK; Texture2DArray<float4> oldV; float4 was, wrx, wry, wrz; uint wasMoment;
[shader("compute")][numthreads(8, 8, 1)]
void csAgain(uint3 i : SV_DispatchThreadID) {
    uint2 a = tK[uint3(i.xy, 0)]; uint n = a.y >> 28; if (any(i.xy >= P.size)) return;
    for (uint k = 0; k < n; ++k) {
        if (k > 0) a = tK[uint3(i.xy, k)]; uint g; Surf s = surf(i.xy, k, a, g); float3 p = s.p; if (g != 0) p = carry(p, g, P.moment, wasMoment);
        float3 d = p - was.xyz; float z = -dot(d, wrz.xyz); float2 u = (float2(dot(d, wrx.xyz) / (z * wrx.w), -dot(d, wry.xyz) / (z * wry.w)) * .5 + .5) * float2(P.size) - .5; int2 b = int2(floor(u)); float2 f = u - b; float4 sum = 0; float2 amb = 0; float tol = 1 / (length(s.dx) * 1.5 + 1e-4);
        for (int c = 0; c < 4; ++c) { int2 q = b + int2(c & 1, c >> 1); if (any(q < 0) || any(q >= int2(P.size))) continue; float wb = ((c & 1) != 0 ? f.x : 1 - f.x) * ((c >> 1) != 0 ? f.y : 1 - f.y); if (wb < .02) continue; uint2 o = oldK[uint3(q, 0)]; uint on = o.y >> 28; float2 ru = (float2(q) + .5) / float2(P.size) * 2 - 1; float3 r = wrx.xyz * ru.x * wrx.w - wry.xyz * ru.y * wry.w - wrz.xyz;
            for (uint j = 0; j < on; ++j) { if (j > 0) o = oldK[uint3(q, j)]; float w = saturate(1 - abs(dot(r * asfloat(o.x) - d, s.g)) * tol); if (w > 0 && dot(unoct(o.y & 0xfffffff, 14), s.g) > .9) { sum += float4(oldV[uint3(q, j)].xyz, 1) * wb * w;
#if BOTH
                amb += oldA[uint3(q, j)].xy * wb * w;
#endif
                break; } } }
        bool ok = sum.w > .2;
#if BOTH
        outA[uint3(i.xy, k)] = float4(ok ? amb / sum.w : 1, 0, 1);
#endif
        outV[uint3(i.xy, k)] = float4(ok ? sum.xyz / sum.w : 1, ok ? 1 : 0); if (!ok) listOwn(i.xy, k, 7, 3);
    }
}

// ---- the sky on a coarse picture. A coarse pixel holds one surface: the nearest of its pixels', or the farthest, in turn like a chessboard, so that both sides of an edge have one near by.
Texture2DArray<uint2> hiK, hiS;
float3 fineRay(float2 px) { float2 u = px / float2(P.size * COARSE) * 2 - 1; return P.rx.xyz * u.x * P.rx.w - P.ry.xyz * u.y * P.ry.w - P.rz.xyz; }
[shader("compute")][numthreads(8, 8, 1)]
void csCoarse(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= P.size)) return; bool far = ((i.x ^ i.y) & 1) != 0; float best = far ? 0 : 1e9; uint2 at = 0, key = 0;
    for (uint y = COARSE / 4; y < COARSE; y += max(COARSE / 2, 1)) for (uint x = COARSE / 4; x < COARSE; x += max(COARSE / 2, 1)) { uint2 a = hiK[uint3(i.xy * COARSE + uint2(x, y), 0)]; if (a.y >> 28 == 0) continue; float z = asfloat(a.x); if (far ? z > best : z < best) { best = z; at = uint2(x, y); key = a; } }
    if (key.y == 0) { outK[uint3(i.xy, 0)] = 0; return; }
    float3 g = unoct(key.y & 0xfffffff, 14), mid = viewRay(float2(i.xy) + .5), to = fineRay(float2(i.xy * COARSE + at) + .5); float d = dot(mid, g); float z = best * dot(to, g) / (abs(d) < 1e-3 ? -1e-3 : d);
    outK[uint3(i.xy, 0)] = uint2(asuint(z > 0 ? z : best), (key.y & 0xfffffff) | 1u << 28); outS[uint3(i.xy, 0)] = uint2(hiS[uint3(i.xy * COARSE + at, 0)].x, at.x | at.y << 4);
}
// Up to every pixel and surface: the four coarse ones about it that lie on its plane. Those that find none, and those at a contact, are listed. Here P.size is the picture's.
Texture2DArray<uint2> loK; Texture2DArray<float4> loV;
[shader("compute")][numthreads(8, 8, 1)]
void csUp(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= P.size)) return; uint2 a = tK[uint3(i.xy, 0)]; uint n = a.y >> 28; int2 size = int2(P.size / UP); float2 u = (float2(i.xy) + .5) / UP - .5; int2 b = int2(floor(u)); float2 f = u - b;
    for (uint k = 0; k < n; ++k) {
        if (k > 0) a = tK[uint3(i.xy, k)]; float2 side; Near m = near(i.xy, a, side); m.tol /= UP * .5; float3 sum = 0; float W = 0;
        for (int c = 0; c < 4; ++c) { int2 q = clamp(b + int2(c & 1, c >> 1), 0, size - 1); uint2 o = loK[uint3(q, 0)]; if (o.y == 0) continue; float w = saturate(1 - abs(dot(viewRay((float2(q) + .5) * UP), m.g) * asfloat(o.x) - m.d) * m.tol); float d = dot(unoct(o.y & 0xfffffff, 14), m.g); w *= saturate(d * 5 - 4) * (((c & 1) != 0 ? f.x : 1 - f.x) * ((c >> 1) != 0 ? f.y : 1 - f.y) + .02); if (w <= 0) continue; sum += loV[uint3(q, 0)].xyz * w; W += w; }
        sum /= max(W, 1e-6);
#if PART == 2
        float2 near_ = inV[uint3(i.xy, k)].xy, far_ = sum.xy / max(sum.z, 1e-3); outV[uint3(i.xy, k)] = float4(near_.x * far_.x, near_.x * far_.y + near_.y / 12, 0, 0); if (W < .1) listOwn(i.xy, k, 7, 3);
#else
        outV[uint3(i.xy, k)] = float4(sum.xy, 0, 0); if (W < .1 || sum.z > CONTACT) listOwn(i.xy, k, 7, 3);
#endif
    }
}

// ---- key views: the still scene seen at fixed times, its sky lit well and kept. A frame finds its still surfaces in the one before it and the one after.
#ifndef KEYS  // 0: what the pass costs without reading them
#define KEYS 1
#endif
#ifndef QUICK
#define QUICK 1
#endif
SamplerState pointS, linS;
#ifndef VERDICT
#define VERDICT 0
#endif
#ifndef STRICT  // 1: a surface of which a key view shows only some of the four pixels about it is undecided
#define STRICT 0
#endif
struct Key { float4 eye, rx, ry, rz; };
Texture2DArray<uint2> keyK[2]; Texture2DArray<float4> keyA[2]; StructuredBuffer<Key> keys;
// What view j holds of a surface: xyz the light times the weight found, w the weight; at: 0 seen, 1 outside its picture, 2 hidden there.
// P.b.xy: the key views' size.
Texture2DArray<uint> keyQ[2]; static uint sSaid;  // what the views' pixels about a surface agree on: 3 bits lit, 3 bits dark
float4 fromKey(uint j, Surf s, float tol, bool light, out uint at) {
    float2 kp = P.b.xy; Key v = keys[j]; float3 d = s.p - v.eye.xyz; float z = -dot(d, v.rz.xyz); at = 1; if (z <= 0) return 0; float2 u = (float2(dot(d, v.rx.xyz) / (z * v.rx.w), -dot(d, v.ry.xyz) / (z * v.ry.w)) * .5 + .5) * kp - .5; if (any(u < -.5) || any(u > kp - .5)) return 0;
    int2 b = int2(floor(u)); float2 f = u - b; float4 sum = 0; uint found = 0;
#if QUICK
    // Four pixels of one surface, as nearly everywhere: two gathers and one filtered read.
    if (light && all(b >= 0) && all(b + 1 < int2(kp))) {
        float2 mid = float2(b + 1) / kp; uint4 zz = keyK[j].GatherRed(pointS, float3(mid, 0)), nn = keyK[j].GatherGreen(pointS, float3(mid, 0)); float4 dd; static const int2 at4[4] = { int2(0, 1), int2(1, 1), int2(1, 0), int2(0, 0) }; bool same = all(nn >= 1u << 28);
        for (int c = 0; c < 4; ++c) { float2 ru = (float2(b + at4[c]) + .5) / kp * 2 - 1; float3 r = v.rx.xyz * ru.x * v.rx.w - v.ry.xyz * ru.y * v.ry.w - v.rz.xyz; dd[c] = dot(r, s.g) * asfloat(zz[c]) - dot(d, s.g); }
        if (same && all(abs(dd) * tol < .8)) { bool flat = all((nn & 0xfffffff) == (nn.x & 0xfffffff)); same = dot(unoct(nn.x & 0xfffffff, 14), s.g) > .9; if (!flat) for (int c = 1; c < 4; ++c) same = same && dot(unoct(nn[c] & 0xfffffff, 14), s.g) > .9; if (same) { at = 0;
#if VERDICT
            uint4 qq = keyQ[j].GatherRed(pointS, float3(mid, 0)); sSaid &= qq.x & qq.y & qq.z & qq.w;
#endif
            return float4(keyA[j].SampleLevel(linS, float3((u + .5) / kp, 0), 0).xyz, 1); } }
    }
#endif
    for (int c = 0; c < 4; ++c) { int2 q = b + int2(c & 1, c >> 1); if (any(q < 0) || any(q >= int2(kp))) continue; float wb = ((c & 1) != 0 ? f.x : 1 - f.x) * ((c >> 1) != 0 ? f.y : 1 - f.y); if (wb < .02) continue; uint2 o = keyK[j][uint3(q, 0)]; uint on = o.y >> 28; float2 ru = (float2(q) + .5) / kp * 2 - 1; float3 r = v.rx.xyz * ru.x * v.rx.w - v.ry.xyz * ru.y * v.ry.w - v.rz.xyz;
        for (uint l = 0; l < on; ++l) { if (l > 0) o = keyK[j][uint3(q, l)]; float w = saturate(1 - abs(dot(r * asfloat(o.x) - d, s.g)) * tol); if (w > 0 && dot(unoct(o.y & 0xfffffff, 14), s.g) > .9) { sum += float4(light ? keyA[j][uint3(q, l)].xyz : 0, 1) * wb * w;
#if VERDICT
            sSaid &= keyQ[j][uint3(q, l)]; found++;
#endif
            break; } } }
    at = sum.w > .2 ? 0 : 2;
#if VERDICT
    if (STRICT && at == 0 && found < 4) sSaid = 0;
#endif
    return sum;
}
[shader("compute")][numthreads(8, 8, 1)]
void csKeyCount(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= P.size)) return; uint2 a = tK[uint3(i.xy, 0)]; uint n = a.y >> 28; bool lost = false; if (n > 0) InterlockedAdd(count[0], 1);
    for (uint k = 0; k < n; ++k) {
        if (k > 0) a = tK[uint3(i.xy, k)]; uint g; Surf s = surf(i.xy, k, a, g); if (g != 0) { InterlockedAdd(count[2], 1); continue; } InterlockedAdd(count[1], 1); float tol = 1 / (length(s.dx) * 1.5 + 1e-4); uint x, y; fromKey(0, s, tol, false, x); fromKey(1, s, tol, false, y);
        if (x != 0 && y != 0) { InterlockedAdd(count[3], 1); lost = true; if (x == 1 && y == 1) InterlockedAdd(count[4], 1); } else if (x != 0 || y != 0) InterlockedAdd(count[5], 1);
    }
    if (lost) InterlockedAdd(count[6], 1);
}

#ifndef MOVED  // the moving things' share is in moved
#define MOVED 0
#endif
Texture2DArray<float4> moved; groupshared uint some;
void blank(uint2 group) { for (uint q = 0; q < 4; ++q) { uint2 b = group * 2 + uint2(q & 1, q >> 1); if (all(b < (P.size + 3) / 4)) outW[b] = 0; } }
// The tiles where a moving thing shows or can be felt. Everywhere: nothing taken.
[shader("compute")][numthreads(8, 8, 1)]
void csNear(uint3 i : SV_DispatchThreadID, uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    if (at == 0) some = 0; GroupMemoryBarrierWithGroupSync();
    if (all(i.xy < P.size)) { uint2 a = tK[uint3(i.xy, 0)]; uint n = a.y >> 28; bool any_ = false; for (uint k = 0; k < n; ++k) { if (k > 0) a = tK[uint3(i.xy, k)]; uint g; Surf s = surf(i.xy, k, a, g); bool on = g != 0 || near_(s) > FADE0; any_ |= on; outV[uint3(i.xy, k)] = float4(0, 0, on ? 1 : 0, on ? 0 : 1); } if (any_) InterlockedOr(some, 1); }
    GroupMemoryBarrierWithGroupSync(); if (at == 0) { blank(group.xy); if (some != 0) { uint o; InterlockedAdd(args[0], 1, o); list[o] = group.x | group.y << 14; } }
}
// Can a moving thing's box stand between a surface and any point of the lamp, at the shutter's start or its end?
bool between(Lamp L, Surf s) {
    float3 to = L.at.w > 0 ? -L.w.xyz * 1e4 : L.at.xyz - s.p; float dist = length(to); float3 d = to / dist; float spread = L.at.w > 0 ? L.u.w : length(float2(L.u.w, L.v.w)) / dist;
    for (uint g = 1; g < P.groups; ++g) for (uint m = 0; m < 8; m += 7) {
        Box x = boxes[g]; uint k = (m * P.groups + g) * 3; float3 A = xf[k].xyz, B = xf[k + 1].xyz, C = xf[k + 2].xyz, e = s.p - float3(xf[k].w, xf[k + 1].w, xf[k + 2].w), q = A * e.x + B * e.y + C * e.z - x.c.xyz, v = A * d.x + B * d.y + C * d.z;
        float reach = length(q) + length(x.h.xyz); float3 h = x.h.xyz + spread * min(reach, dist) + length(s.dx) + 2e-3; float3 inv = 1 / select(abs(v) < 1e-7, 1e-7, v), a = -q * inv - h * abs(inv), b = -q * inv + h * abs(inv); float n = max(max(a.x, a.y), a.z), f = min(min(b.x, b.y), b.z); if (n <= f && f > 0 && n < dist) return true;
    }
    return false;
}
RWTexture2DArray<uint> outKnown; RWTexture2DArray<float4> outVL; RWTexture2D<uint> outBL; RWTexture2D<float4> outWL; RWStructuredBuffer<uint> argsL, listL; groupshared uint reachedL[4], needsL;
void told(uint2 px, uint k, Surf s, uint g, bool seen_, uint quarter, inout bool rays) {
    uint o = 0; float3 v = 1; uint bits = 0; bool mine = false; tell(10);
    for (uint j = 0; j < LAMPS; ++j) {
        Lamp L = lamps[j]; if (!faces(L, s)) { tell(6); continue; } tell(0); bool lit = (sSaid >> j & 1) != 0, dark = (sSaid >> (3 + j) & 1) != 0;
        if (g != 0 || !seen_ || lit == dark) { mine = true; tell(g != 0 ? 5 : !seen_ ? 3 : 4); continue; }
        if (dark) { o |= 2u << 3 * j; v[j] = 0; bits |= 1u << j; tell(1); continue; }
        bool n = MOVED && between(L, s); o |= (n ? 5u : 1u) << 3 * j; if (n) { mine = true; tell(2); } else { bits |= 16u << j; tell(1); }
    }
    outKnown[uint3(px, k)] = o; outVL[uint3(px, k)] = float4(v, 0); if (bits != 0) InterlockedOr(reachedL[quarter], bits); if (mine) rays = true; else tell(11);
}
// What a frame takes from its two key views; P.a.x: how far it stands from the first to the second. What neither shows is marked.
[shader("compute")][numthreads(8, 8, 1)]
void csFromKeys(uint3 i : SV_DispatchThreadID, uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    if (at == 0) some = 0; uint quarter = (i.x >> 2 & 1) + (i.y >> 2 & 1) * 2; bool rays = false;
#if VERDICT
    if (at < 4) reachedL[at] = 0; if (at == 0) needsL = 0;
#endif
    GroupMemoryBarrierWithGroupSync();
    if (all(i.xy < P.size)) { uint2 a = tK[uint3(i.xy, 0)]; uint n = a.y >> 28; bool lost = false;
        for (uint k = 0; k < n; ++k) {
            if (k > 0) a = tK[uint3(i.xy, k)]; uint g; Surf s = surf(i.xy, k, a, g); uint3 q = uint3(i.xy, k); float2 m = 0;
#if MOVED
            m = moved[q].xy; if (g != 0) { outV[q] = float4(m, 0, 1);
#if VERDICT
                told(i.xy, k, s, g, false, quarter, rays);
#endif
                continue; }
#endif
            float tol = 1 / (length(s.dx) * 1.5 * max(P.size.x / P.b.x, 1) + 1e-4); uint x, y; float4 u = 0, v = 0; sSaid = 63;
#if KEYS
            u = fromKey(0, s, tol, true, x); v = fromKey(1, s, tol, true, y);
#else
            u = float4(s.n.xy, tol, 1); v = float4(s.p, 1); x = y = 0;
#endif
#if VERDICT
            told(i.xy, k, s, g, x == 0 || y == 0, quarter, rays);
#endif
            if (g != 0 || (x != 0 && y != 0)) { outV[q] = float4(1, 1, 1, 0); lost = true; continue; }
            float2 A = u.xy / max(u.w, 1e-6), B = v.xy / max(v.w, 1e-6), o; if (y != 0) o = A; else if (x != 0) o = B; else { float ca = saturate((u.w - .2) * 4 + .001) * (1 - P.a.x), cb = saturate((v.w - .2) * 4 + .001) * P.a.x; o = A + (B - A) * (cb / (ca + cb)); }
            outV[q] = float4(max(o - m, 0), 0, 1);
        }
        if (lost) InterlockedOr(some, 1);
#if VERDICT
        if (rays) InterlockedOr(needsL, 1); if (n > 0) InterlockedOr(needsL, 2);
#endif
        }
    GroupMemoryBarrierWithGroupSync();
#if VERDICT
    if (at < 4) { uint2 b = group.xy * 2 + uint2(at & 1, at >> 1); if (all(b < (P.size + 3) / 4)) { outBL[b] = reachedL[at]; outWL[b] = 0; } }
    if (at == 0) { if ((needsL & 1) != 0) { uint o; InterlockedAdd(argsL[0], 1, o); listL[o] = group.x | group.y << 14; } if (needsL & 2) tell(8); if (needsL & 1) tell(9); }
#endif
    if (at == 0) { blank(group.xy); if (some != 0) { uint o; InterlockedAdd(args[0], 1, o); list[o] = group.x | group.y << 14; } }
}
// The rays of the surfaces marked, in the tiles listed; for the rest of the way (csEdges and on) the others stand beside them as they are.
[shader("compute")][numthreads(8, 8, 1)]
void csChosen(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    uint2 i = tileOf(id, group, lane); float3 lo = 1, hi = 0, W = 0, M = 0;
    if (all(i < P.size)) {
        uint2 a = tK[uint3(i, 0)]; uint n = a.y >> 28, sh = share(i);
        for (uint k = 0; k < n; ++k) {
            float4 v = outV[uint3(i, k)]; if (v.w > .5) { lo = min(lo, float3(v.xy, 0)); hi = max(hi, float3(v.xy, 0)); continue; }
            if (k > 0) a = tK[uint3(i, k)]; uint g; Surf s = surf(i, k, a, g); float3 o = 0, wide = 0, met = 0, t, b; basis(s.n, t, b); for (uint q = 0; q < SAMPLES; ++q) askSky(s, g, t, b, pat[sh * SAMPLES + q], o, wide, met); o /= SAMPLES; o.z = 0;
#if MOVE
            if (g == 0) o.xy *= fade(near_(s));
#endif
            outV[uint3(i, k)] = float4(o, 0); lo = min(lo, o); hi = max(hi, o); W += wide / max(met, 1); M += select(met > 0, 1.0, 0.0);
        }
    }
    gLo[at] = lo; gHi[at] = hi; gWide[at] = W; gMet[at] = M; GroupMemoryBarrierWithGroupSync();
    if (at < 4) { lo = 1; hi = 0; W = 0; M = 0; uint2 c = uint2(at & 1, at >> 1) * 4; for (uint y = 0; y < 4; ++y) for (uint x = 0; x < 4; ++x) { uint q = c.x + x + (c.y + y) * 8; lo = min(lo, gLo[q]); hi = max(hi, gHi[q]); W += gWide[q]; M += gMet[q]; }
        uint2 b = i / 8 * 2 + uint2(at & 1, at >> 1); if (all(b < (P.size + 3) / 4)) outW[b] = float4(select(hi - lo > 2e-3, W / max(M, 1), 0), 0); }
}

// ---- the key view's own part: is a surface, and all about it, lit by a lamp, or dark? Rays to many points of the lamp, where it stands between the key views before and after (P.n places a lamp).
StructuredBuffer<Lamp> sweep; RWTexture2DArray<uint> outQ; Texture2DArray<uint> inQ;
[shader("compute")][numthreads(8, 8, 1)]
void csVerdict(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= P.size)) return; uint2 a = tK[uint3(i.xy, 0)]; uint n = a.y >> 28, sh = share(i.xy);
    for (uint k = 0; k < n; ++k) {
        if (k > 0) a = tK[uint3(i.xy, k)]; uint g; Surf s = surf(i.xy, k, a, g); uint o = 0;
        for (uint j = 0; j < LAMPS; ++j) { bool lit = true, dark = true;
            for (uint q = 0; q < SAMPLES && (lit || dark); ++q) {
                Lamp L = sweep[j * P.n + (q * 5 + sh * 3) % P.n]; Pat p = pat[sh * SAMPLES + q]; float3 at = s.p + s.dx * p.px.x + s.dy * p.px.y; float dist, w; float3 d = towards(L, at, lampPoint(L, p.lamp * .5 + .5), s.n, dist, w); if (w <= 0) continue;
                RayDesc r; r.Origin = at + s.g * (5e-4 + s.z * 1e-4); r.Direction = d; r.TMin = 0; r.TMax = dist - .001; RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_FORCE_OPAQUE> c; c.TraceRayInline(tlas, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH, 255, r); c.Proceed(); if (c.CommittedStatus() == COMMITTED_TRIANGLE_HIT) lit = false; else dark = false;
            }
            o |= (lit ? 1u : 0) << j | (dark ? 8u : 0) << j; }
        outQ[uint3(i.xy, k)] = o;
    }
}
#ifndef ROUND  // so many pixels of the key view to each side must say the same
#define ROUND 2
#endif
[shader("compute")][numthreads(8, 8, 1)]
void csWiden(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= P.size)) return; uint2 a = tK[uint3(i.xy, 0)]; uint n = a.y >> 28; int2 dir = P.pass == 0 ? int2(1, 0) : int2(0, 1);
    for (uint k = 0; k < n; ++k) { if (k > 0) a = tK[uint3(i.xy, k)]; float2 side; Near m = near(i.xy, a, side); uint o = inQ[uint3(i.xy, k)];
        for (int x = -ROUND; x <= ROUND && o != 0; ++x) { int2 q = int2(i.xy) + dir * x; if (x == 0 || any(q < 0) || any(q >= int2(P.size))) continue; float w; uint j = match(m, q, w); if (j < 4) o &= inQ[uint3(q, j)]; }
        outQ[uint3(i.xy, k)] = o; }
}
