// Light kept by places on a thing: rows at build; light at places, its exchange and its reading in a frame.
#include "common.slang"
struct Place { float3 rest; uint obj; float3 n; float area; float3 colour; float reach; };
StructuredBuffer<Place> places;
StructuredBuffer<uint2> cells;       // by hash: first place and count, in the order of `inCell`
StructuredBuffer<uint> inCell;
StructuredBuffer<uint4> spotsAt;     // triangle, barycentrics as floats, lamp pattern
uint cellOf(int3 q, uint m) { uint3 u = uint3(q); return ((u.x * 73856093u) ^ (u.y * 19349663u) ^ (u.z * 83492791u)) & (m - 1); }
// P.a of these kernels: x: surfaces; b: x cell side, y cells, z spots a place, w first place of the thing
uint nearestPlace(float3 rest, float3 n, uint first, float side, uint m, uint cellBase) {
    float best = 1e30; uint at = 0xffffffff;
    for (uint z = 0; z < 2; ++z) {  // places that no camera sees stand further apart, in cells of their own
        uint2 h = cells[cellBase + (z == 0 ? cellOf(int3(floor(rest / side)), m) : (cellOf(int3(floor(rest / (side * 6))), m) ^ (0x5bd1e995u & (m - 1))))];
        for (uint k = 0; k < h.y; ++k) { uint j = inCell[h.x + k]; float3 d = places[j].rest - rest; float q = places[j].reach, r = (dot(d, d) + (1 - dot(places[j].n, n)) * q * q * .14) / (q * q); if (r < best) { best = r; at = j; } }
        if (best < .6) return at;
    }
    return at;
}
#ifdef BUILD
RWStructuredBuffer<uint> acc;        // places of this batch x places x 3, in 1 / a.x
RWStructuredBuffer<uint> lost;
#define LANES 64
[shader("compute")][numthreads(64, 1, 1)]
void csRows(uint3 id : SV_DispatchThreadID) {  // P.n walks from the place's spots; b.w: the thing; a.y first place, a.z how many places the thing has, a.w places in the batch
    uint r = id.x / LANES; if (r >= uint(P.a.w)) return; uint i = uint(P.a.y) + r;  // many threads a place: a dispatch of 256 threads alone would leave the card nearly idle
    Place pl = places[i]; Obj o = objs[pl.obj]; Rng q = start(i, 7 + id.x % LANES * 64, P.seed); float3 al = albedo(pl.colour, o.mfp.w); uint S = uint(P.b.z), N = uint(P.a.z), first = uint(o.pts.x);
    for (uint k = 0; k < P.n; ++k) {
        uint4 sp = spotsAt[i * S + (k + P.pass) % S]; Spot y = spot(sp.x, asfloat(sp.yz)); Exit e = walk(pl.obj, o, y.p, y.g, y.n, al, q); if (!e.ok) { InterlockedAdd(lost[0], 1); continue; }
        Spot x = spot(e.tri, e.bary); float3 a = R[F[e.tri].x], g = normalize(cross(R[F[e.tri].y] - a, R[F[e.tri].z] - a)); uint j = nearestPlace(x.rest, g, first, P.b.x, uint(P.b.y), uint(o.pts.w)); if (j == 0xffffffff) { InterlockedAdd(lost[0], 1); continue; }
        uint3 w = uint3(min(e.w, 16) * P.a.x + next(q)); uint at = (r * N + j - first) * 3; InterlockedAdd(acc[at], w.x); InterlockedAdd(acc[at + 1], w.y); InterlockedAdd(acc[at + 2], w.z);
    }
}
// Light that comes out at a corner of the mesh, from about it (nearer than about a.z, on its own side) and from further or from behind: P.n walks.
[shader("compute")][numthreads(64, 1, 1)]
void csFine(uint3 id : SV_DispatchThreadID) {
    uint i = id.x; if (i >= uint(P.a.w)) return; uint t = uint(P.b.w); Obj o = objs[t]; Rng q = start(i, 11, P.seed); float3 al = albedo(places[i].colour, o.mfp.w); uint S = uint(P.b.z); float3 A = 0, B = 0;
    for (uint k = 0; k < P.n; ++k) { uint4 sp = spotsAt[i * S + (k + P.pass) % S]; Spot y = spot(sp.x, asfloat(sp.yz)); Exit e = walk(t, o, y.p, y.g, y.n, al, q); if (!e.ok) continue; Spot x = spot(e.tri, e.bary); float3 d = x.rest - y.rest; float f = 1 - exp(-dot(d, d) / (P.a.z * P.a.z)) * smoothstep(-.5, .5, dot(x.g, y.g)); float3 w = min(e.w, 16); A += w * (1 - f); B += w * f; }
    uint3 u = uint3(A * P.a.x + next(q)), v = uint3(B * P.a.x + next(q)); for (uint c = 0; c < 3; ++c) { acc[i * 6 + c] += u[c]; acc[i * 6 + 3 + c] += v[c]; }
}
#else
#ifndef SKY
#define SKY 2
#endif
RWStructuredBuffer<float4> plE, plB, plL, plF;  // light on places, and on groups after them; light that leaves places
StructuredBuffer<uint2> kids;         // a group's members: first, count
StructuredBuffer<uint> kid;
StructuredBuffer<uint2> rowP;         // P.b.x entries a place: whose light (24 bits), how much of it is from far (8); its weights (9, 9, 9, exponent 5)
float3 weights(uint k) { return float3(k & 511, k >> 9 & 511, k >> 18 & 511) * exp2(float(k >> 27) - 24); }
[shader("compute")][numthreads(64, 1, 1)]
void csSpots(uint3 id : SV_DispatchThreadID) {
    uint i = id.x, S = uint(P.b.z); if (i >= uint(P.a.y)) return; float3 E = 0, A = 0;
    for (uint k = 0; k < S; ++k) {
        uint4 sp = spotsAt[i * S + k]; Spot y = spot(sp.x, asfloat(sp.yz)); float3 o = y.p + y.g * lift(y.p); float2 r = frac(i * float2(.7548776662, .5698402910));
        for (uint j = 0; j < P.lamps; ++j) { float2 u = frac(r + float2((k + .5) / S, k * .6180339887 + .25 * j)); float3 d; float dist; float3 e = towards(lamps[j], y.p, y.n, u, d, dist); if (any(e > 0) && dot(d, y.g) > 0 && reaches(o, d, dist * .9999)) E += e; }
        if (any(P.skyUp.rgb > 0)) for (uint m = 0; m < SKY; ++m) { float3 d = cosine(y.n, frac(.5 + ((i * S + k) * SKY + m) * float2(.7548776662, .5698402910))); if (dot(d, y.g) > 0 && reaches(o, d, 1e3)) A += sky(d) * (kPi / SKY); }
    }
    plE[i] = float4((E + A) / S, 1); plL[i] = float4(E / S, 1);  // the lamps' part alone as well: the sky's is too smooth to need a fine part from the other side, and a few rays for it would be grain
}
[shader("compute")][numthreads(64, 1, 1)]
void csGroups(uint3 id : SV_DispatchThreadID) {  // a.y: first group, a.z: groups. The coarser ones after the finer: one dispatch a level
    uint i = id.x; if (i >= uint(P.a.z)) return; i += uint(P.a.y); uint2 h = kids[i]; float4 s = 0; for (uint k = 0; k < h.y; ++k) { uint j = kid[h.x + k]; float a = asfloat(kid[h.x + h.y + k]); s += float4(plE[j].rgb, 1) * a; } plE[i] = float4(s.rgb / max(s.w, 1e-30), 1);
}
[shader("compute")][numthreads(64, 1, 1)]
void csExchange(uint3 id : SV_DispatchThreadID) {  
    uint i = id.x, M = uint(P.b.x); if (i >= uint(P.a.y)) return; float3 s = 0, f = 0; for (uint k = 0; k < M; ++k) { uint2 r = rowP[i * M + k]; if (r.x == 0xffffffff) break; float3 e = weights(r.y) * plE[r.x & 0xffffff].rgb; s += e; f += e * (float(r.x >> 24) / 254); } float3 c = 1 / max(places[i].colour, 1e-3); plB[i] = float4((s - f) * c, 1); plF[i] = float4(f * c, 1);
}
// Read at a surface: the light kept about it on its own side, by a smooth hat.
StructuredBuffer<float4> sE;
#ifndef READ
#define READ 1.5
#endif
StructuredBuffer<float4> plEr, plBr, plFr;
StructuredBuffer<float3> relief;  // by corner of the mesh: how much more of the near and of the far light comes out there than the places say
RWStructuredBuffer<float4> sOut, sDet;
StructuredBuffer<float4> plLr;
bool readAt(Obj o, float3 rest, float3 g, bool lampsAlone, float3 rn, float3 rf, out float3 E, out float3 B) {
    uint2 h = cells[uint(o.pts.w) + cellOf(int3(floor(rest / o.pts.z)), asuint(o.mean.w))]; float w = 0; E = 0; B = 0;
    for (uint k = 0; k < h.y; ++k) { uint j = inCell[h.x + k]; Place p = places[j]; float3 d = p.rest - rest; float q = 1 - dot(d, d) / (p.reach * p.reach); if (q <= 0) continue; float v = (q * q * sameSide(p.n, g) + 1e-5 * q) / (p.reach * p.reach); E += v * (lampsAlone ? plLr[j].rgb : plEr[j].rgb); B += v * (rn * plBr[j].rgb + rf * plFr[j].rgb); w += v; }
    if (w <= 0) return false; E /= w; B /= w; return true;
}
float3 restNormal(uint tri) { uint3 f = F[tri]; float3 a = R[f.x]; return normalize(cross(R[f.y] - a, R[f.z] - a)); }
void reliefAt(Surf s, out float3 rn, out float3 rf) {  // between the triangle's corners
    uint3 f = F[s.tri]; float3 a = R[f.x], u = R[f.y] - a, v = R[f.z] - a, w = s.rest - a; float uu = dot(u, u), uv = dot(u, v), vv = dot(v, v), wu = dot(w, u), wv = dot(w, v), d = max(uu * vv - uv * uv, 1e-30); float y = saturate((vv * wu - uv * wv) / d), z = saturate((uu * wv - uv * wu) / d), x = max(1 - y - z, 0);
    rn = relief[f.x * 2] * x + relief[f.y * 2] * y + relief[f.z * 2] * z; rf = relief[f.x * 2 + 1] * x + relief[f.y * 2 + 1] * y + relief[f.z * 2 + 1] * z;
}
[shader("compute")][numthreads(64, 1, 1)]
void csRead(uint3 id : SV_DispatchThreadID) {
    uint i = id.x; if (i >= uint(P.a.x)) return; sDet[i] = 0; if (!any1(i)) { sOut[i] = 0; return; } Surf s = surf(i); Obj o = objs[s.obj]; if (o.look.y != 1 || o.pts.y == 0) { sOut[i] = 0; return; }
    float3 E, B; float3 rn, rf; reliefAt(s, rn, rf); if (readAt(o, s.rest, restNormal(s.tri), false, rn, rf, E, B)) { sOut[i] = float4(B * s.c, 1); sDet[i] = float4(sE[i].rgb - E, 1); } else sOut[i] = float4(sE[i].rgb * s.c, 1);
}
// Nothing kept (a mesh given anew in each frame): the fine part is all the light.
[shader("compute")][numthreads(64, 1, 1)]
void csBare(uint3 id : SV_DispatchThreadID) { uint i = id.x; if (i >= uint(P.a.x)) return; sOut[i] = 0; sDet[i] = 0; if (!any1(i)) return; Surf s = surf(i); if (objs[s.obj].look.y != 1) return; sOut[i].w = 1; if (i < P.size.x * P.size.y) sDet[i] = float4(sE[i].rgb, 1); else sOut[i].rgb = s.c * sE[i].rgb; }
#ifdef THROUGH
#include "detail.slang"
RWStructuredBuffer<float4> sThru;   // the fine part of what comes through from the other side, and how far that is
[shader("compute")][numthreads(64, 1, 1)]
void csThrough(uint3 id : SV_DispatchThreadID) {
    uint i = id.x; if (i >= uint(P.a.x)) return; sThru[i] = 0; if (!any1(i)) return; Surf s = surf(i); Obj o = objs[s.obj]; if (o.look.y != 1 || o.pts.y == 0 && P.b.w == 0) return;
    float far = 5 * max(o.mfp.x, max(o.mfp.y, o.mfp.z)); Hit h = nearest(s.p - s.g * lift(s.p), -s.g, far, 1u << min(s.obj, 6)); if (!h.ok || h.obj != s.obj) return; uint tri = h.tri + uint(o.look.w); Spot y = spot(tri, h.bary); if (dot(y.g, s.g) > -.1) return;
    float3 back, thru; layer(s.c, o.mfp.rgb, o.mfp.w, h.t, back, thru); float fade = saturate(2 - 2 * h.t / far); float3 Ek = 0, Bk; if (P.b.w == 0 && !readAt(o, y.rest, restNormal(tri), true, 0, 0, Ek, Bk)) return; float3 E = 0, x = y.p + y.g * lift(y.p); uint n = P.n; uint q = hash(i); float2 r = float2(q & 0xffff, q >> 16) / 65536.;
    for (uint k = 0; k < n; ++k) for (uint j = 0; j < P.lamps; ++j) { float2 u = frac(r + float2((k + .5) / n, k * .6180339887 + .25 * j)); float3 d; float dist; float3 e = towards(lamps[j], y.p, y.n, u, d, dist); if (any(e > 0) && dot(d, y.g) > 0 && reaches(x, d, dist * .9999)) E += e; }
    if (P.b.w > 0 && any(P.skyUp.rgb > 0)) for (uint k = 0; k < n; ++k) { float3 d = cosine(y.n, frac(r + float2((k + .5) / n, k * .6180339887 + .77))); if (dot(d, y.g) > 0 && reaches(x, d, 1e3)) E += sky(d) * kPi; }
    sThru[i] = float4(thru * (E / n - Ek) * fade / max(s.c, 1e-3), h.t); sDet[i].rgb *= back / max(clamp(s.c, .02, .995), 1e-3);
}
#endif
#endif
