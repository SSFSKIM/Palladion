// Many local lamps for the price of a few (LAMPS.md): a pixel's rays belong to the pixel, not to a lamp, and go to the lamps by what each gives there.
// Every lamp's own light is worked out exactly; rays only find what share of the whole arrives, one for the matte light (red, green, blue) and one for the mirrored.
// Passes: csMFirst, csMNeed, csMNear, csMRest, csMKnow, csMPlain, csEdges (fast.slang), csMAlone, csOwnArgs, csMOwn, csMGather twice; then csMShade.
#define TILED 0
#include "fast.slang"
#include "light.slang"
#ifndef TILEDM
#define TILEDM 0
#endif
#ifndef MIXED  // the share of the first rays that is spread evenly over the lamps that give anything, so that a weak one is not left unasked
#define MIXED 0.25
#endif
#ifndef ALLC   // 1: every lamp counts as contested everywhere: no first look
#define ALLC 0
#endif
#ifndef FLAT   // first rays go by this power of what a lamp gives
#define FLAT 1.0
#endif
#ifndef EVEN   // the part of a pixel's rays that its contested lamps share evenly
#define EVEN 0.5
#endif
#ifndef TOLD   // neighbours that differ by less than this part of the light are one
#define TOLD 0.06
#endif
#ifndef RISK   // rays that agree are believed where the light at stake is less than this part of what arrives
#define RISK 0.2
#endif
#ifndef SPECULAR
#define SPECULAR 1
#endif

static const float3 kLum = float3(.2126, .7152, .0722);
// ---- one lamp at one point
float fadeOf(Lamp L, float r2) { float c = L.fit.z; if (c <= 0) return 1; float q = r2 / (c * c); q = saturate(1 - q * q); return q * q; }
float3 edgeFast(float3 a, float3 b) { float x = dot(a, b), y = abs(x), v = (.8543985 + (.4965155 + .0145206 * y) * y) / (3.4175940 + (4.1616724 + y) * y); return cross(a, b) * (x > 0 ? v : .5 * rsqrt(max(1 - x * x, 1e-7)) - v); }  // Heitz and Hill 2017: the angle by a fraction
// What a surface with normal n gets of it, for an E of one: irradiance.
float gets(Lamp L, float3 p, float3 n) {
    if (L.at.w > 1.5) {
        float3 c = L.at.xyz - p; float r2 = max(dot(c, c), L.u.w * L.u.w * 1.02), one = rsqrt(r2), up = dot(n, c) * one, a = L.u.w * one; if (up <= -a) return 0;
        float nl = up < a ? (up + a) * (up + a) / (4 * a) : up; return nl / r2 * rimOf(L, -dot(L.w.xyz, c) * one) * fadeOf(L, r2);
    }
    if (L.at.w > 0) { float up = -dot(n, L.w.xyz), a = L.u.w; return up <= -a ? 0 : up < a ? (up + a) * (up + a) / (4 * a) : up; }
    float3 U = L.u.xyz * L.u.w, W = L.v.xyz * L.v.w, o = L.at.xyz - p; if (dot(-o, L.w.xyz) <= 0) return 0; float f = fadeOf(L, dot(o, o)); if (f <= 0) return 0;
    float3 q0 = normalize(o - U - W), q1 = normalize(o + U - W), q2 = normalize(o + U + W), q3 = normalize(o - U + W), E = edgeFast(q0, q1) + edgeFast(q1, q2) + edgeFast(q2, q3) + edgeFast(q3, q0); if (dot(E, o) < 0) E = -E;
    float len = length(E), c = dot(n, E) / max(len, 1e-6); return kPi * f * max((len * len + c) / (len + 1), 0) * len;
}
struct Skin { float3 n, v, cd, f0; float a, nv; };
Skin skinOf(uint tri, float3 p, float3 n) {
    Mat m = mats[M[tri]]; Skin s; s.v = normalize(P.eye.xyz - p); if (dot(n, s.v) < 0) n = normalize(n - 1.01 * dot(n, s.v) * s.v); s.n = n; s.cd = m.color.rgb * (1 - m.color.w); s.f0 = lerp(float3(.04), m.color.rgb, m.color.w); s.a = max(m.em.w * m.em.w, .002); s.nv = max(dot(n, s.v), 1e-3); return s;
}
// What it mirrors towards the eye, for an E of one: the lamp's nearest point to the mirrored view, its lobe widened by the lamp (Karis 2013).
float3 mirrors(Lamp L, float3 p, Skin s) {
    float3 o = L.at.xyz - p, R = reflect(-s.v, s.n), x; float size, k;
    if (L.at.w > 1.5) { float r = L.u.w, r2 = max(dot(o, o), r * r * 1.02); float3 c = R * max(dot(o, R), 0) - o; x = o + c * saturate(r / max(length(c), 1e-6)); size = r; k = rimOf(L, -dot(L.w.xyz, o) * rsqrt(r2)) * fadeOf(L, r2); }
    else if (L.at.w > 0) { x = -L.w.xyz; float nl = dot(s.n, x); if (nl <= 0) return 0; float3 h = normalize(x + s.v); return F0schlick(s.f0, saturate(dot(s.v, h))) * (ggx(saturate(dot(s.n, h)), s.nv, nl, s.a) * nl); }
    else { if (dot(-o, L.w.xyz) <= 0) return 0; float t = dot(o, L.w.xyz) / min(dot(R, L.w.xyz), -1e-3); float3 h0 = R * abs(t) - o; x = o + L.u.xyz * clamp(dot(h0, L.u.xyz), -L.u.w, L.u.w) + L.v.xyz * clamp(dot(h0, L.v.xyz), -L.v.w, L.v.w); size = (L.u.w + L.v.w) * .5; k = 4 * L.u.w * L.v.w * max(-dot(L.w.xyz, normalize(x)), 0) * fadeOf(L, dot(o, o)); }
    if (k <= 0) return 0; float d = length(x); x /= d; float nl = dot(s.n, x); if (nl <= 0) return 0; float an = saturate(s.a + size / (2 * d)); float3 h = normalize(x + s.v);
    return F0schlick(s.f0, saturate(dot(s.v, h))) * (ggx(saturate(dot(s.n, h)), s.nv, nl, s.a) * (s.a * s.a) / (an * an) * nl * k / (d * d));
}
struct Gives { float3 matte, shine; float weight; };  // the matte light before the surface's colour; the mirrored one; what counts for the rays
Gives gives(Lamp L, float3 p, Skin s, float cd) {
    Gives g; g.matte = L.E.rgb * (gets(L, p, s.n) / kPi);
#if SPECULAR
    g.shine = L.E.rgb * mirrors(L, p, s);
#else
    g.shine = 0;
#endif
    g.weight = dot(g.matte, kLum) * cd + dot(g.shine, kLum); return g;
}

// The same, nearly and cheaply, luminance alone: matte and mirrored. Which lamp a ray asks hangs on it, and the pictures of shares are kept as multiples of its sum; how bright anything is does not.
float2 roughly(Lamp L, float3 p, Skin s) {
    float3 c = L.at.xyz - p, x = c; float r2 = dot(c, c), k, one, up = dot(s.n, c);
    if (L.at.w > 1.5) { r2 = max(r2, L.u.w * L.u.w * 1.02); one = rsqrt(r2); up = up * one + L.u.w * one; k = rimOf(L, -dot(L.w.xyz, c) * one) * fadeOf(L, r2); x *= one; }
    else if (L.at.w > 0) { c = x = -L.w.xyz; r2 = 1; one = 1; up = dot(s.n, c) + L.u.w; k = 1; }
    else { float A = 4 * L.u.w * L.v.w, z = -dot(L.w.xyz, c); if (z <= 0) return 0; k = z * A * fadeOf(L, r2); r2 += A / kPi; one = rsqrt(r2); k *= one; up = (up + abs(dot(s.n, L.u.xyz)) * L.u.w + abs(dot(s.n, L.v.xyz)) * L.v.w) * one;
        float3 R = reflect(-s.v, s.n), h = R * (z / max(-dot(R, L.w.xyz), .05 * z * one + 1e-4)) - c; x = c + L.u.xyz * clamp(dot(h, L.u.xyz), -L.u.w, L.u.w) + L.v.xyz * clamp(dot(h, L.v.xyz), -L.v.w, L.v.w); x *= rsqrt(dot(x, x)); }
    if (up <= 0 || k <= 0) return 0; k *= dot(L.E.rgb, kLum) / r2; up = min(up, 1);
    float3 h = normalize(x + s.v); float an = saturate(s.a + max(L.u.w, L.v.w) * .5 * one), nh = saturate(dot(s.n, h)), d = nh * nh * (an * an - 1) + 1, f = 1 - saturate(dot(s.v, h)), nl = saturate(dot(s.n, x)); f *= f * f * f * f; float f0 = max(max(s.f0.x, s.f0.y), s.f0.z);
    return float2(up / kPi, s.a * s.a / (kPi * d * d) * nl * .5 / max(lerp(2 * nl * s.nv, nl + s.nv, s.a), .01) * (1 + (1 - f0) * f / f0)) * k;
}
float heed(Lamp L, float w) { return L.at.w == 0 || L.at.w == 1 || L.w.w == 0 ? w : w * L.w.w; }  // rays go to a lamp by its full level, so that the others' rays stay where they are while it dims
float weigh(float2 r, float cd, float f0) { return r.x * cd + r.y * f0; }  // the mirrored one is before the surface's colour as well
// ---- the sets of lamps: 64 bits
struct Bits { uint2 b; [mutating] uint next() { uint j; if (b.x != 0) { j = firstbitlow(b.x); b.x &= b.x - 1; } else { j = 32 + firstbitlow(b.y); b.y &= b.y - 1; } return j; } bool any_() { return (b.x | b.y) != 0; } }
uint2 bit(uint j) { return j < 32 ? uint2(1u << j, 0) : uint2(0, 1u << (j - 32)); }
Bits bits(uint2 b) { Bits o; o.b = b; return o; }

// Can the lamp give anything inside this box?
bool reaches(Lamp L, float3 lo, float3 hi) {
    if (L.at.w == 1) return true; if (L.z.w <= 0) return false; float c = L.fit.z; float3 d = max(max(lo - L.at.xyz, L.at.xyz - hi), 0); if (c > 0 && dot(d, d) >= c * c) return false;
    float3 m = (lo + hi) * .5, h = (hi - lo) * .5, v = m - L.at.xyz; float along = dot(v, L.w.xyz);
    if (L.at.w < 1.5) return along + dot(abs(L.w.xyz), h) > 0; if (L.fit.y <= 0) return true;
    float R = length(h), co = L.fit.x, so = sqrt(max(1 - co * co, 0)); return co * sqrt(max(dot(v, v) - along * along, 0)) - along * so <= R;
}

StructuredBuffer<uint2> tileActive; RWStructuredBuffer<uint2> outActive;  // by tile: the lamps that can give anything there
Texture2D<uint4> inSeen; RWTexture2D<uint4> outSeen, outSeen2;                       // by 4 x 4: the lamps that some first ray missed (xy), and reached (zw)
Texture2D<uint4> inTile; RWTexture2D<uint4> outTile;                       // by tile: the lamps that all rays reached (xy), and those they disagree on (zw)
Texture2DArray<float4> inS; RWTexture2DArray<float4> outS2;               // the mirrored light's share, and its weight for the filter
uint tilesX() { return (P.size.x + 7) / 8; }
uint2 tileAt(uint3 id, uint3 group, uint3 lane) {
#if TILEDM
    uint t = tiles[group.x + P.n]; return uint2(t & 0x3fff, t >> 14 & 0x3fff) * 8 + lane.xy;
#else
    return id.xy;
#endif
}
float bayer(uint2 p) { uint x = p.x ^ p.y, y = p.y, r = 0; for (uint k = 0; k < 3; ++k) { r = r << 2 | ((x >> k & 1) << 1 | (y >> k & 1)); } return (float(r) + .5) / 64; }  // the rank of a place in 8 x 8: any run of ranks lies evenly
uint turnOf(uint sh) { return (sh ^ sh >> 2) & 3; }
// One ray to point a of lamp L from the surface; width: of the edge of what is in the way, metres on the surface.
// w: what that point of the lamp gives beside the mean of its points.
bool open(Lamp L, Surf s, uint g, Pat a, float3 matte, out float width, out float w) {
    float3 p = s.p + s.dx * a.px.x + s.dy * a.px.y; uint m = uint(a.more.x * 8); if (g != 0) p = carry(p, g, P.moment, m);
    float dist, hit; float3 d = towards(L, p, lampPoint(L, a.lamp * .5 + .5), s.n, dist, w); width = 0; if (w <= 0) return true; tell(16); w *= (L.at.w < .5 ? 4 * L.u.w * L.v.w * fadeOf(L, dot(L.at.xyz - s.p, L.at.xyz - s.p)) : L.at.w > 1.5 ? fadeOf(L, dot(L.at.xyz - s.p, L.at.xyz - s.p)) : 1) * dot(L.E.rgb, kLum) / kPi / max(dot(matte, kLum), 1e-20); w = clamp(w, 1e-3, 4);
    float v = ray(p + s.g * (5e-4 + s.z * 1e-4), d, dist, 1u << m, hit); if (hit > 0) width = L.at.w == 1 ? hit * L.u.w * 2 : max(L.u.w, L.v.w) * 2 * hit / max(dist - hit, .05); return v > .5;
}

Texture2DArray<float2> inRef; RWTexture2DArray<float2> outRef;  // the sums of what all lamps would roughly give, matte and mirrored: the measure of the two shares
// What each lamp gives a surface by the rough measure, worked out once and read again: a row a thread.
groupshared float gRough[4096]; static uint sRow = 0;
void keep(uint j, float w) { gRough[sRow * 64 + j] = w; }
float kept(uint j) { return gRough[sRow * 64 + j]; }
float flat_(float w) { return FLAT == .5 ? sqrt(w) : pow(w, FLAT); }
// Ray r of c that pixel share sh sends to a lamp, from the set for 1, 2 or 4 rays.
Pat dealt(Lamp L, Surf s, uint sh, uint r, uint c) { return point(L, s, c <= 1 ? sh : c == 2 ? 64 + sh * 2 + r : 192 + sh * 4 + (r & 3)); }
// A lamp that few pixels ask is asked by the same places of every 8 x 8, so these would always send to the same few points of it: tiles take turns, four by four.
uint turnTile(uint2 t) { return (t.x & 1) | (t.y & 1) << 1 | (t.x >> 1 & 1) << 2 | (t.y >> 1 & 1) << 3; }
#ifndef BLOCKS // 1: the rays of the 4 x 4 about a pixel tell which lamps are open or dark there
#define BLOCKS 1
#endif
#ifndef FAINT  // a lamp's edge counts in full from this part of the light on (one over it)
#define FAINT 8.0
#endif
#ifndef HALF   // 1: first rays from every other pixel, as on a chessboard
#define HALF 1
#endif
#ifndef TURN1
#define TURN1 1
#endif
groupshared uint gM[2], gSome[2], gN; groupshared int gBox[6]; groupshared uint gHit[4][2], gMiss[4][2];
int order(float x) { int i = asint(x); return i < 0 ? i ^ 0x7fffffff : i; }
float unorder(int i) { return asfloat(i < 0 ? i ^ 0x7fffffff : i); }
// One ray a surface, to one of its lamps by what they give: where do the shadows' edges lie? A thread of the group each looks whether a lamp can reach the tile.
[shader("compute")][numthreads(8, 8, 1)]
void csMFirst(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    sRow = at; uint2 i = id.xy; if (at < 2) gM[at] = gSome[at] = 0; if (at == 0) gN = 0; if (at < 6) gBox[at] = at < 3 ? 0x7fffffff : int(0x80000000); if (at < 4) { gHit[at][0] = gHit[at][1] = gMiss[at][0] = gMiss[at][1] = 0; } GroupMemoryBarrierWithGroupSync();
    uint n = 0; Surf s0; uint g0 = 0; bool in_ = all(i < P.size); float3 lo = 1e9, hi = -1e9;
    if (in_) { uint2 a = tK[uint3(i, 0)]; n = a.y >> 28; for (uint k = 0; k < n; ++k) { if (k > 0) a = tK[uint3(i, k)]; uint g; Surf s = surf(i, k, a, g); lo = min(lo, s.p); hi = max(hi, s.p); if (k == 0) { s0 = s; g0 = g; } } }
    lo = WaveActiveMin(lo); hi = WaveActiveMax(hi); if (WaveIsFirstLane()) { for (uint c = 0; c < 3; ++c) { InterlockedMin(gBox[c], order(lo[c])); InterlockedMax(gBox[3 + c], order(hi[c])); } }
    GroupMemoryBarrierWithGroupSync();
    if (at < P.lamps && gBox[0] < gBox[3] + 1) { float3 l = float3(unorder(gBox[0]), unorder(gBox[1]), unorder(gBox[2])), h = float3(unorder(gBox[3]), unorder(gBox[4]), unorder(gBox[5])); if (reaches(lamps[at], l, h)) InterlockedOr(gM[at >> 5], 1u << (at & 31)); }
    GroupMemoryBarrierWithGroupSync();
    uint2 all_ = uint2(gM[0], gM[1]); uint q = (lane.x >> 2) + (lane.y >> 2) * 2; uint sh = share(i); float u = bayer(i); uint2 some_ = 0;
    for (uint k = 0; k < n; ++k) {
        uint g = g0; Surf s = s0; if (k > 0) s = surf(i, k, tK[uint3(i, k)], g); Skin sk = skinOf(tS[uint3(i, k)].y, s.p, s.n); float cd = dot(sk.cd, kLum), f0 = dot(sk.f0, kLum);
        float W = 0, many = 0; float2 ref = 0; uint2 mine = 0; Bits b = bits(all_); while (b.any_()) { uint j = b.next(); float2 r = roughly(lamps[j], s.p, sk); float w = heed(lamps[j], weigh(r, cd, f0)); if (w <= 0) continue; ref += r; w = flat_(w); keep(j, w); W += w; many++; mine |= bit(j); } outRef[uint3(i, k)] = ref; some_ |= mine;
#if !ALLC
        if (W <= 0 || (HALF != 0 && ((i.x ^ i.y) & 1) != 0)) continue; float to = frac(u * (1 + HALF) + k * .618) * W, plus = MIXED * W / many, run = 0; uint pick = 0; b = bits(mine); while (b.any_()) { pick = b.next(); run += kept(pick) * (1 - MIXED) + plus; if (run >= to) break; }
        float width, w; bool v = open(lamps[pick], s, g, point(lamps[pick], s, sh ^ (TURN1 ? turnTile(group.xy) : 0)), 1, width, w); if (w <= 0) continue; uint h = pick >> 5, o = 1u << (pick & 31); if (v) InterlockedOr(gHit[q][h], o); else InterlockedOr(gMiss[q][h], o);
#endif
    }
    some_ = WaveActiveBitOr(some_); if (WaveIsFirstLane()) { InterlockedOr(gSome[0], some_.x); InterlockedOr(gSome[1], some_.y); }
    GroupMemoryBarrierWithGroupSync();
    if (at == 0) outActive[group.x + group.y * tilesX()] = uint2(gSome[0], gSome[1]);
    if (at < 4) { uint2 b = group.xy * 2 + uint2(at & 1, at >> 1); if (all(b < (P.size + 3) / 4)) { outSeen[b] = outSeen2[b] = uint4(gMiss[at][0], gMiss[at][1], gHit[at][0], gHit[at][1]); outW[b] = 0; } }
}
// What the first rays in a tile and the ring about it say of each lamp. One that they all reached, or all missed, is believed to be open or dark if being wrong would not show:
// what it gives, over the number of rays that asked it, beside the light that arrives. A thread a lamp.
groupshared float gGive[64][4]; groupshared float2 gSum[4]; groupshared uint2 gLit, gCon; groupshared float gArrive;
[shader("compute")][numthreads(64, 1, 1)]
void csMNeed(uint3 group : SV_GroupID, uint j : SV_GroupIndex) {
    uint2 tn = (P.size + 7) / 8, t = group.xy; if (any(t >= tn)) return; uint2 on = tileActive[t.x + t.y * tn.x]; if (j == 0) { gLit = gCon = 0; gArrive = 0; } if (j < 4) gSum[j] = 0; for (uint q = 0; q < 4; ++q) gGive[j][q] = 0; GroupMemoryBarrierWithGroupSync();
#if ALLC
    if (j == 0) outTile[t] = uint4(0, 0, on);
#else
    int2 b = int2(t) * 2, lim = int2((P.size + 3) / 4) - 1; uint4 m = 0; for (int y = -1; y <= 2; ++y) for (int x = -1; x <= 2; ++x) m |= inSeen[clamp(b + int2(x, y), 0, lim)];
    bool here = any((on & bit(j)) != 0); float most = 0; float4 give = 0;
    if (here) for (uint q = 0; q < 4; ++q) { uint2 i = min(t * 8 + uint2(q & 1, q >> 1) * 4 + 2, P.size - 1); uint2 a = tK[uint3(i, 0)]; if (a.y >> 28 == 0) continue; uint g; Surf s = surf(i, 0, a, g); Skin sk = skinOf(tS[uint3(i, 0)].y, s.p, s.n); give[q] = weigh(roughly(lamps[j], s.p, sk), dot(sk.cd, kLum), dot(sk.f0, kLum)); }
    bool hit = any((m.zw & bit(j)) != 0), miss = any((m.xy & bit(j)) != 0); most = max(max(give.x, give.y), max(give.z, give.w));
    gGive[j][0] = give.x; gGive[j][1] = give.y; gGive[j][2] = give.z; gGive[j][3] = give.w; GroupMemoryBarrierWithGroupSync();
    if (j < 4) { float2 c = 0; for (uint l = 0; l < P.lamps; ++l) { float w = gGive[l][j]; if (w > 0) c += float2(flat_(heed(lamps[l], w)), 1); } gSum[j] = c; }
    if (j == 4) { float c = 0; for (uint l = 0; l < P.lamps; ++l) { bool h = any((m.zw & bit(l)) != 0), n = any((m.xy & bit(l)) != 0); if (h) c += max(max(gGive[l][0], gGive[l][1]), max(gGive[l][2], gGive[l][3])) * (n ? .5 : 1); } gArrive = c; }
    GroupMemoryBarrierWithGroupSync();
    if (here) {
        float chance = 0; for (uint q = 0; q < 4; ++q) if (give[q] > 0) chance += ((1 - MIXED) * flat_(heed(lamps[j], give[q])) / gSum[q].x + MIXED / gSum[q].y) * .25; bool believed = most <= RISK * (gArrive + .003 / P.bg.w) * (chance * (HALF ? 128 : 256) + 1);
        if (hit != miss && believed) { if (hit) { InterlockedOr(gLit.x, bit(j).x); InterlockedOr(gLit.y, bit(j).y); } } else { InterlockedOr(gCon.x, bit(j).x); InterlockedOr(gCon.y, bit(j).y); }
    }
    GroupMemoryBarrierWithGroupSync(); if (j == 0) outTile[t] = uint4(gLit, gCon);
#endif
}
// The tiles to work on: those with a contested lamp, and their neighbours, which the filter reads.
[shader("compute")][numthreads(8, 8, 1)]
void csMNear(uint3 i : SV_DispatchThreadID) {
    int2 tn = int2((P.size + 7) / 8); if (any(int2(i.xy) >= tn)) return; bool on = false; for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) on |= any(inTile[clamp(int2(i.xy) + int2(x, y), 0, tn - 1)].zw != 0);
    uint o; if (on) { InterlockedAdd(args[0], 1, o); list[o] = i.x | i.y << 14; } else { InterlockedAdd(args[4], 1, o); list[tn.x * tn.y + o] = i.x | i.y << 14; }
}

// How the rays of a surface are dealt over the contested lamps: even steps along the lamps laid end to end, each as long as what it gives and a part that is the same for all.
// (deal keeps the weights of all of them.)
struct Deal { float step, plus, total, open_; uint n; };  // total: what the lamps known to be open and the contested ones give, by the rough measure; open_: the first of them
float asks(Deal d, float w) { return min((w * (1 - EVEN) + d.plus) / d.step, 1); }  // the chance that this surface asks a lamp
Deal deal(uint2 on, uint4 T, float3 p, Skin sk, float cd, float f0) {
    float C = 0, K = 0; Deal d; d.open_ = 0; Bits b = bits(on & T.zw); while (b.any_()) { uint j = b.next(); float w = weigh(roughly(lamps[j], p, sk), cd, f0); keep(j, w); w = heed(lamps[j], w); C += w; K += w > 0 ? 1 : 0; } b = bits(on & T.xy); if (C > 0) while (b.any_()) { uint j = b.next(); float w = weigh(roughly(lamps[j], p, sk), cd, f0); keep(j, w); d.open_ += w; }
    d.total = C + d.open_; d.n = C > 0 ? min(uint(float(SAMPLES) * C / d.total + .999), SAMPLES) : 0; d.step = C / max(d.n, 1); d.plus = C * EVEN / max(K, 1); return d;
}
// The light of a surface by the lamps' sets, and rays to the contested ones, at most N of them, by what each gives. Lamps known to be dark are not even worked out.
// matte, shine: what arrives, in multiples of the rough sums of all lamps (inRef), which is the same measure for neighbours whose tiles know other sets.
static const float kLeast = 1e-6;
struct Share { float3 matte, shine; float2 weight; float width; uint4 seen; };
Share shareOf(uint2 i, uint k, uint2 key, uint N, bool own_, uint base, uint turn, float off, uint2 on, uint4 T, float2 ref) {
    uint g; Surf s = surf(i, k, key, g); Skin sk = skinOf(tS[uint3(i, k)].y, s.p, s.n); float cd = dot(sk.cd, kLum), f0 = dot(sk.f0, kLum); Share o; o.width = 0; o.seen = 0;
    float3 lit = 0, con = 0, litS = 0, conS = 0; float C = 0, K = 0; Bits b = bits(on & T.xy);
    while (b.any_()) { Gives e = gives(lamps[b.next()], s.p, sk, cd); lit += e.matte; litS += e.shine; }
    b = bits(on & T.zw); while (b.any_()) { uint j = b.next(); float w = heed(lamps[j], kept(j)); if (w <= 0) continue; Gives e = gives(lamps[j], s.p, sk, cd); con += e.matte; conS += e.shine; C += w; K++; }
    float3 num = 0, den = 0, numS = 0, denS = 0; float wide = 0, met = 0;
    if (C > 0) {
        // Even steps along the lamps laid end to end, each as long as what it gives and a part that is the same for all. Lamps longer than a step are asked for certain, and count by their own light;
        // a shorter one counts for those that were passed over (its light over its chance to be asked). So where every lamp is either open or dark, few rays give the exact share.
        uint n = min(uint(float(N) * C / (C + dot(lit, kLum) * cd + dot(litS, kLum)) + .999), N); float step = C / n, plus = C * EVEN / K; uint4 pick = 0; { float run = 0; uint t = 0, j = 0; b = bits(T.zw & on); while (b.any_() && t < n) { uint q = b.next(); float w = heed(lamps[q], kept(q)); if (w <= 0) continue; run += w * (1 - EVEN) + plus; j = q; while (t < n && (float(t) + off) * step < run) { pick[t >> 2] |= j << 8 * (t & 3); t++; } } for (; t < n; ++t) pick[t >> 2] |= j << 8 * (t & 3); }
        for (uint t = 0; t < n;) {
            uint j = pick[t >> 2] >> 8 * (t & 3) & 255; Lamp L = lamps[j]; Gives e = gives(L, s.p, sk, cd); uint t0 = t, c0 = 1; while (t0 + c0 < n && (pick[(t0 + c0) >> 2] >> 8 * ((t0 + c0) & 3) & 255) == j) ++c0; float lit_ = 0, asked = 0, even = 0, evenLit = 0;
            for (; t < n && (pick[t >> 2] >> 8 * (t & 3) & 255) == j; ++t) { float width, w; bool v = open(L, s, g, own_ ? point(L, s, 192 + base * 16 + t - t0) : dealt(L, s, base, t - t0, c0), e.matte, width, w); if (w <= 0) continue; asked += w; even += 1; if (v) { lit_ += w; evenLit += 1; o.seen.zw |= bit(j); } else o.seen.xy |= bit(j); if (width > 0) { wide += 1; met += 1 / width; } }
            if (asked <= 0) continue; float sure = min((heed(L, kept(j)) * (1 - EVEN) + plus) / step, 1), c = 1 / max(sure, 1e-4); den += e.matte * c; num += e.matte * (c * lit_ / asked); denS += e.shine * c; numS += e.shine * (c * evenLit / even);
        }
    }
    float3 r = select(den > 0, num / max(den, 1e-20), 1); float3 rS = select(denS > 0, numS / max(denS, 1e-20), r); o.matte = (lit + con * r) / ref.x; o.weight = float2(dot(lit + con, kLum), dot(litS + conS, kLum)); o.shine = (litS + conS * rS) / (ref.y * sk.f0); o.width = met > 0 ? wide / met : 0; return o;
}
// Tiles where nothing is asked: the lamps that all rays reached.
[shader("compute")][numthreads(8, 8, 1)]
void csMPlain(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    uint2 i = tileAt(id, group, lane); if (any(i >= P.size)) return; uint2 a = tK[uint3(i, 0)]; uint n = a.y >> 28; uint2 on = tileActive[i.x / 8 + i.y / 8 * tilesX()] & inTile[i / 8].xy;
    for (uint k = 0; k < n; ++k) {
        if (k > 0) a = tK[uint3(i, k)]; float3 matte = 0, shine = 0; float2 ref = 1, w = 0;
        if (any(on != 0)) { uint g; Surf s = surf(i, k, a, g); Skin sk = skinOf(tS[uint3(i, k)].y, s.p, s.n); Bits b = bits(on); while (b.any_()) { Gives e = gives(lamps[b.next()], s.p, sk, 1); matte += e.matte; shine += e.shine; } ref = inRef[uint3(i, k)] + kLeast; w = float2(dot(matte, kLum), dot(shine, kLum)); matte /= ref.x; shine /= ref.y * sk.f0; }
        outV[uint3(i, k)] = float4(matte, w.x + 1e-6); outS2[uint3(i, k)] = float4(shine, w.y + 1e-6);
    }
}
// The second view of a blurred frame: the light of the first one's surfaces where they are seen again. What finds none asks for itself.
Texture2DArray<float4> oldS; Texture2DArray<float2> oldRef;
[shader("compute")][numthreads(8, 8, 1)]
void csMAgain(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= P.size)) return; uint2 a = tK[uint3(i.xy, 0)]; uint n = a.y >> 28;
    for (uint k = 0; k < n; ++k) {
        if (k > 0) a = tK[uint3(i.xy, k)]; uint g; Surf s = surf(i.xy, k, a, g); float3 p = s.p; if (g != 0) p = carry(p, g, P.moment, wasMoment); Skin sk = skinOf(tS[uint3(i.xy, k)].y, s.p, s.n);
        float3 d = p - was.xyz; float z = -dot(d, wrz.xyz); float2 u = (float2(dot(d, wrx.xyz) / (z * wrx.w), -dot(d, wry.xyz) / (z * wry.w)) * .5 + .5) * float2(P.size) - .5; int2 b = int2(floor(u)); float2 f = u - b; float4 sum = 0; float3 sumS = 0; float2 sumR = 0; float tol = 1 / (length(s.dx) * 1.5 + 1e-4);
        for (int c = 0; c < 4; ++c) { int2 q = b + int2(c & 1, c >> 1); if (any(q < 0) || any(q >= int2(P.size))) continue; float wb = ((c & 1) != 0 ? f.x : 1 - f.x) * ((c >> 1) != 0 ? f.y : 1 - f.y); if (wb < .02) continue; uint2 o = oldK[uint3(q, 0)]; uint on = o.y >> 28; float2 ru = (float2(q) + .5) / float2(P.size) * 2 - 1; float3 r = wrx.xyz * ru.x * wrx.w - wry.xyz * ru.y * wry.w - wrz.xyz;
            for (uint j = 0; j < on; ++j) { if (j > 0) o = oldK[uint3(q, j)]; float w = saturate(1 - abs(dot(r * asfloat(o.x) - d, s.g)) * tol); if (w > 0 && dot(unoct(o.y & 0xfffffff, 14), s.g) > .9) { w *= wb; float2 e = oldRef[uint3(q, j)] + kLeast; sum += float4(oldV[uint3(q, j)].xyz * e.x, 1) * w; sumS += oldS[uint3(q, j)].xyz * e.y * w; sumR += e * w; break; } } }
        bool ok = sum.w > .2; outRef[uint3(i.xy, k)] = ok ? sumR / sum.w : 1; outV[uint3(i.xy, k)] = float4(ok ? sum.xyz / sumR.x : 0, 0); outS2[uint3(i.xy, k)] = float4(ok ? sumS / sumR.y : 0, 1); if (!ok) listOwn(i.xy, k, 1, 3);
    }
}
// Its own surfaces: every lamp that reaches them is contested.
[shader("compute")][numthreads(64, 1, 1)]
void csMOwnAll(uint3 id : SV_DispatchThreadID, uint at : SV_GroupIndex) {
    sRow = at;     if (id.x >= args[8]) return; uint2 e = owns[id.x]; uint2 i = uint2(e.x & 0xffff, e.x >> 16); uint k = e.y & 3; uint3 q = uint3(i, k); uint2 a = tK[q]; uint g; Surf s = surf(i, k, a, g); Skin sk = skinOf(tS[q].y, s.p, s.n); float2 ref = 0; uint2 on = 0; for (uint j = 0; j < P.lamps; ++j) { float2 r = roughly(lamps[j], s.p, sk); keep(j, weigh(r, dot(sk.cd, kLum), dot(sk.f0, kLum))); if (r.x + r.y > 0) on |= bit(j); ref += r; }
    outRef[q] = ref; Share o = shareOf(i, k, a, OWN, true, 0, 0, .5, on, uint4(0, 0, on), ref + kLeast); outV[q] = float4(o.matte, 0); outS2[q] = float4(o.shine, 1);
}
groupshared uint4 gSeen[64]; groupshared float2 gW[64];
Texture2DArray<uint2> inPick; RWTexture2DArray<uint2> outPick;  // a surface's rays, 16 bits each: the lamp, whether it was reached, whether there was a ray, and what that point of the lamp gives beside its mean
[shader("compute")][numthreads(8, 8, 1)]
void csMRest(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    sRow = at; uint2 i = tileAt(id, group, lane); uint4 seen_ = 0; float2 W = 0; uint4 T = inTile[i / 8]; uint2 on = tileActive[i.x / 8 + i.y / 8 * tilesX()];
    if (all(i < P.size)) {
        uint2 a = tK[uint3(i, 0)]; uint n = a.y >> 28, sh = share(i); float off = (float(sh & 15) + (float(sh >> 4) + .5) / 4) / 16; off = frac(off + turnTile(i / 8) / 16.);  // 64 places in 8 x 8, so that a lamp of a small share is still somebody's
        for (uint k = 0; k < n; ++k) {
            uint2 picks = 0;
            if (any((T.zw & on) != 0)) {
                if (k > 0) a = tK[uint3(i, k)]; uint g; Surf s = surf(i, k, a, g); Skin sk = skinOf(tS[uint3(i, k)].y, s.p, s.n); float cd = dot(sk.cd, kLum), f0 = dot(sk.f0, kLum); Deal d = deal(on, T, s.p, sk, cd, f0);
                if (d.n > 0) {
                    uint pick[4]; { float run = 0; uint t = 0, j = 0; Bits b = bits(T.zw & on); while (b.any_() && t < d.n) { uint q = b.next(); float w = heed(lamps[q], kept(q)); if (w <= 0) continue; run += w * (1 - EVEN) + d.plus; j = q; while (t < d.n && (float(t) + off) * d.step < run) pick[t++] = j; } while (t < d.n) pick[t++] = j; }
                    uint t0 = 0; for (uint t = 0; t < d.n; ++t) {
                        uint j = pick[t]; if (j != pick[t0]) t0 = t; uint c0 = t + 1; while (c0 < d.n && pick[c0] == j) ++c0; float width, w; bool v = open(lamps[j], s, g, dealt(lamps[j], s, sh, t - t0, c0 - t0), roughly(lamps[j], s.p, sk).x, width, w); if (w <= 0) continue;
                        picks[t >> 1] |= (j | (v ? 64 : 0) | 128 | uint(clamp(w * 64, 1, 255)) << 8) << 16 * (t & 1); if (v) seen_.zw |= bit(j); else seen_.xy |= bit(j); if (width > 0) W += float2(1, min(kept(j) / d.total * FAINT, 1) / width);  // the edge of a faint lamp may be spread wider
                    }
                }
            }
            outPick[uint3(i, k)] = picks;
        }
    }
    gSeen[at] = seen_; gW[at] = W; GroupMemoryBarrierWithGroupSync();
    if (at < 4) { uint2 b = i / 8 * 2 + uint2(at & 1, at >> 1); if (all(b < (P.size + 3) / 4)) { uint4 m = inSeen[b]; float2 w = 0; uint2 c = uint2(at & 1, at >> 1) * 4; for (uint y = 0; y < 4; ++y) for (uint x = 0; x < 4; ++x) { uint q = c.x + x + (c.y + y) * 8; m |= gSeen[q]; w += gW[q]; } outSeen2[b] = m; outW[b] = float4(any((m.xy & m.zw) != 0) && w.y > 0 ? w.x / w.y : 0, 0, 0, 0); } }
}
// The lamps of a tile as the 4 x 4 about a pixel know them: those that every ray there reached need no guess, those that every ray missed give nothing; an edge is left of few lamps.
Texture2D<uint4> inSeen2;
uint4 seenAt(uint2 i) { int2 t = (int2(i) - 2) >> 2, lim = int2((P.size + 3) / 4) - 1; return inSeen2[clamp(t, 0, lim)] | inSeen2[clamp(t + int2(1, 0), 0, lim)] | inSeen2[clamp(t + int2(0, 1), 0, lim)] | inSeen2[clamp(t + 1, 0, lim)]; }
uint4 split(uint2 on, uint4 T, uint4 m, Deal d) {
#if !BLOCKS
    return T & uint4(on, on);
#endif
    uint2 lit = on & T.xy, con = 0; float there = d.open_; Bits b = bits(on & T.zw & m.zw); while (b.any_()) { uint j = b.next(); there += kept(j) * (any((m.xy & bit(j)) != 0) ? .5 : 1); }
    b = bits(on & T.zw); while (b.any_()) { uint j = b.next(); float w = kept(j); if (w <= 0) continue; bool hit = any((m.zw & bit(j)) != 0), miss = any((m.xy & bit(j)) != 0); if (hit != miss && w <= RISK * (there + .003 / P.bg.w) * (asks(d, heed(lamps[j], w)) * 64 + 1)) { if (hit) lit |= bit(j); } else con |= bit(j); }
    return uint4(lit, con);
}
// What arrives, now that the rays about are known.
[shader("compute")][numthreads(8, 8, 1)]
void csMKnow(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    sRow = at;     uint2 i = tileAt(id, group, lane); if (any(i >= P.size)) return; uint4 T = inTile[i / 8], m = seenAt(i); uint2 on = tileActive[i.x / 8 + i.y / 8 * tilesX()], a = tK[uint3(i, 0)]; uint n = a.y >> 28;
    for (uint k = 0; k < n; ++k) {
        if (k > 0) a = tK[uint3(i, k)]; uint g; Surf s = surf(i, k, a, g); Skin sk = skinOf(tS[uint3(i, k)].y, s.p, s.n); float cd = dot(sk.cd, kLum), f0 = dot(sk.f0, kLum); Deal d = deal(on, T, s.p, sk, cd, f0); uint4 U = split(on, T, m, d); uint2 picks = inPick[uint3(i, k)];
        float3 lit = 0, litS = 0, con = 0, conS = 0, num = 0, den = 0, numS = 0, denS = 0; Bits b = bits(U.xy); while (b.any_()) { Gives e = gives(lamps[b.next()], s.p, sk, cd); lit += e.matte; litS += e.shine; }
        b = bits(U.zw); while (b.any_()) {
            uint j = b.next(); Gives e = gives(lamps[j], s.p, sk, cd); con += e.matte; conS += e.shine; float asked = 0, open_ = 0, even = 0, evenOpen = 0;
            for (uint t = 0; t < 4; ++t) { uint q = picks[t >> 1] >> 16 * (t & 1) & 0xffff; if ((q & 191) != (j | 128)) continue; float w = float(q >> 8); asked += w; even++; if ((q & 64) != 0) { open_ += w; evenOpen++; } } if (even == 0) continue;
            float c = 1 / asks(d, heed(lamps[j], kept(j))); den += e.matte * c; num += e.matte * (c * open_ / asked); denS += e.shine * c; numS += e.shine * (c * evenOpen / even);
        }
        float2 ref = inRef[uint3(i, k)] + kLeast; float3 r = select(den > 0, num / max(den, 1e-20), 1), rS = select(denS > 0, numS / max(denS, 1e-20), r); float all_ = dot(lit + con, kLum), allS = dot(litS + conS, kLum), c = dot(con, kLum), cS = dot(conS, kLum);
        // How much a neighbour may lean on it: as much light as its rays stood for.
        float w = c > 0 ? all_ * min(dot(den, kLum) / c, 4) : all_, wS = cS > 0 ? allS * min(dot(denS, kLum) / cS, 4) : allS; outV[uint3(i, k)] = float4((lit + con * r) / ref.x, w + 1e-6); outS2[uint3(i, k)] = float4((litS + conS * rS) / (ref.y * sk.f0), wS + 1e-6);
    }
}
[shader("compute")][numthreads(8, 8, 1)]
void csMAlone(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    uint2 i = tileAt(id, group, lane); if (any(i >= P.size)) return; float3 wd = widthAt(i); if (wd.x <= 0 || all(inTile[i / 8].zw == 0)) return; uint4 seen_ = seenAt(i); if (BLOCKS && all((seen_.xy & seen_.zw) == 0)) return; uint2 a = tK[uint3(i, 0)]; uint n = a.y >> 28;
    for (uint k = 0; k < n; ++k) {
        if (k > 0) a = tK[uint3(i, k)]; float2 side; Near m = near(i, a, side); float cover = 1, part[2]; float4 v0 = inV[uint3(i, k)]; float3 lo = v0.xyz, hi = lo; uint many = 1;
        for (uint ax = 0; ax < 2; ++ax) { int2 dir = ax == 0 ? int2(1, 0) : int2(0, 1); float3 three, five, nine; reach(wd, side[ax], three, five, nine); float W = 2;
            for (int x = -2; x <= 2; ++x) { if (x == 0) continue; int2 q = int2(i) + dir * x; if (any(q < 0) || any(q >= int2(P.size))) continue; float w; uint j = match(m, q, w); if (j == 4) continue; float4 v = inV[uint3(q, j)]; if (v.w > .1 * v0.w) { lo = min(lo, v.xyz); hi = max(hi, v.xyz); many++; } W += w * weight(abs(x), three, five, 0).x; } part[ax] = W / 8; cover *= part[ax]; }
        if (cover >= LEAST) continue; if (many * SAMPLES >= CALM) { float most = max(hi.x, max(hi.y, hi.z)), apart = max(hi.x - lo.x, max(hi.y - lo.y, hi.z - lo.z)), light = inRef[uint3(i, k)].x * P.bg.w * .5; if (apart * light < TOLD * (most * light + .003)) continue; } listOwn(i, k, 1, ALONG && part[0] >= .9 ? 1 : ALONG && part[1] >= .9 ? 2 : 3);
    }
}
[shader("compute")][numthreads(64, 1, 1)]
void csMOwn(uint3 id : SV_DispatchThreadID, uint at : SV_GroupIndex) {
    sRow = at;     if (id.x >= args[8]) return; uint2 e = owns[id.x]; uint2 i = uint2(e.x & 0xffff, e.x >> 16); uint k = e.y & 3, along = e.y >> 5, set = along == 1 ? i.x & 3 : along == 2 ? i.y & 3 : 0;
    uint2 on = tileActive[i.x / 8 + i.y / 8 * tilesX()], a = tK[uint3(i, k)]; uint4 T = inTile[i / 8]; float2 ref = inRef[uint3(i, k)] + kLeast; { uint g; Surf s = surf(i, k, a, g); Skin sk = skinOf(tS[uint3(i, k)].y, s.p, s.n); float cd = dot(sk.cd, kLum), f0 = dot(sk.f0, kLum); T = split(on, T, seenAt(i), deal(on, T, s.p, sk, cd, f0)); }
    Share o = shareOf(i, k, a, OWN, true, set, 0, along == 3 ? bayer(i) : (set + bayer(along == 1 ? uint2(i.x >> 2, i.y) : uint2(i.x, i.y >> 2))) / 4, on, T, ref); outV[uint3(i, k)] = float4(o.matte, (o.weight.x + 1e-6) * ((along & 1) != 0 ? -1 : 1)); outS2[uint3(i, k)] = float4(o.shine, (o.weight.y + 1e-6) * ((along & 2) != 0 ? -1 : 1));  // the signs: which way it may still be shared
}
[shader("compute")][numthreads(8, 8, 1)]
void csMGather(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    uint2 i = tileAt(id, group, lane); if (any(i >= P.size)) return; uint2 a = tK[uint3(i, 0)]; uint n = a.y >> 28; int2 dir = P.pass == 0 ? int2(1, 0) : int2(0, 1); float3 wd = widthAt(i); bool any_ = wd.x > 0;
    for (uint k = 0; k < n; ++k) {
        float4 v0 = inV[uint3(i, k)]; float4 s0 = inS[uint3(i, k)]; uint along = (v0.w < 0 ? 1 : 0) | (s0.w < 0 ? 2 : 0); if (!any_ || (along != 0 && along != 1 + P.pass)) { outV[uint3(i, k)] = v0; outS2[uint3(i, k)] = s0; continue; }
        if (k > 0) a = tK[uint3(i, k)]; float2 side; Near m = near(i, a, side); float3 three, five, nine; reach(wd, side[P.pass], three, five, nine); int far = nine.x > 0 ? 4 : five.x > 0 ? 2 : 1; float W = 2 * abs(v0.w), WS = 2 * abs(s0.w), F = 2; float3 sum = v0.xyz * W, sumS = s0.xyz * WS;
        for (int x = -far; x <= far; ++x) { if (x == 0) continue; int2 q = int2(i) + dir * x; if (any(q < 0) || any(q >= int2(P.size))) continue; float w; uint j = match(m, q, w); if (j == 4) continue; float f = w * weight(abs(x), three, five, nine).x; float4 y = inV[uint3(q, j)], z = inS[uint3(q, j)]; y.w = abs(y.w) * f; z.w = abs(z.w) * f; sum += y.xyz * y.w; W += y.w; sumS += z.xyz * z.w; WS += z.w; F += f; }
        outV[uint3(i, k)] = float4(sum / W, W / F * (v0.w < 0 ? -1 : 1)); outS2[uint3(i, k)] = float4(sumS / WS, WS / F * (s0.w < 0 ? -1 : 1));
    }
}

// ---- the picture: every lamp's own light times what arrives of all of them. P.flags & 2: every lamp of the frame asked and no set used (for pictures by many rays).
RWTexture2D<float4> outPic; Texture2DArray<float4> tAmb;
[shader("compute")][numthreads(8, 8, 1)]
void csMShade(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= P.size)) return; float3 sum = 0, bg = backdrop(float2(i.xy) + .5); float left = 1; uint n = tK[uint3(i.xy, 0)].y >> 28; bool plain = (P.flags & 2) != 0; uint2 on = plain ? uint2(P.lamps >= 32 ? ~0u : (1u << P.lamps) - 1, P.lamps > 32 ? (P.lamps >= 64 ? ~0u : (1u << (P.lamps - 32)) - 1) : 0) : tileActive[i.x / 8 + i.y / 8 * tilesX()]; uint4 T = 0; bool shares = true;
    if (!plain) T = inTile[i.xy / 8];
    if ((P.flags & 4) != 0) shares = false;
    for (uint k = 0; k < n; ++k) {
        uint g; Surf s = surf(i.xy, k, tK[uint3(i.xy, k)], g); uint2 st = tS[uint3(i.xy, k)]; Skin sk = skinOf(st.y, s.p, s.n); Mat m = mats[M[st.y]]; float3 matte = 0, shine = 0; Bits b = bits(shares && !plain ? uint2(0) : on); while (b.any_()) { Lamp L = lamps[b.next()]; matte += L.E.rgb * gets(L, s.p, sk.n); shine += L.E.rgb * mirrors(L, s.p, sk); }
        if (shares) { if (plain) { matte *= inV[uint3(i.xy, k)].xyz; shine *= inS[uint3(i.xy, k)].xyz; } else { float2 ref = inRef[uint3(i.xy, k)] + kLeast; matte = inV[uint3(i.xy, k)].xyz * ref.x * kPi; shine = inS[uint3(i.xy, k)].xyz * ref.y * sk.f0; } } float2 amb = tAmb[uint3(i.xy, k)].xy; float3 em = m.em.rgb; if (m.x.w > 0) em *= lamps[uint(m.x.w) - 1].z.w;
        float3 L = em + (P.sky.rgb * amb.x + P.fill.rgb * amb.y) * (sk.cd * (1 - sk.f0) + sk.f0) / kPi + matte / kPi * sk.cd * (1 - sk.f0) + shine; float c = countbits(st.x >> 22 & 15) / 4.; float3 o = agx(L * P.bg.w);
        if ((P.flags & 1) != 0) { uint z = countbits(T.z) + countbits(T.w); o = z == 0 ? float3(0, 0, .02 * (countbits(on.x) + countbits(on.y))) : float3(z / 12., z / 24., 0); } sum += o * c; left -= c;
    }
    outPic[i.xy] += float4(sum + bg * max(left, 0), 1);
}

// ---- by many rays: every lamp of the frame, no tiles, no sets
uint rnd(uint a, uint b) { return hash(a * 0x9e3779b9u ^ hash(b)); }
RWTexture2DArray<float4> acc; Texture2DArray<float4> tAcc;
[shader("compute")][numthreads(8, 8, 1)]
void csMExact(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= P.size)) return; uint n = tK[uint3(i.xy, 0)].y >> 28;
    for (uint k = 0; k < n; ++k) {
        uint g; Surf s = surf(i.xy, k, tK[uint3(i.xy, k)], g); Skin sk = skinOf(tS[uint3(i.xy, k)].y, s.p, s.n); float cd = dot(sk.cd, kLum), W = 0, many = 0; for (uint j = 0; j < P.lamps; ++j) { float w = lamps[j].z.w > 0 || lamps[j].at.w == 1 ? gives(lamps[j], s.p, sk, cd).weight : 0; W += w; many += w > 0 ? 1 : 0; } if (W <= 0) { acc[uint3(i.xy, k + 4)] += 1; acc[uint3(i.xy, k)] += 1; continue; }
        float4 num = 0, den = 0; uint seed = i.x | i.y << 13 | k << 26; float off = float(rnd(P.pass, seed) >> 8) / 16777216., run = 0; uint t = 0;
        for (uint j = 0; j < P.lamps && t < P.spp; ++j) { if (lamps[j].z.w <= 0 && lamps[j].at.w != 1) continue; Lamp L = lamps[j]; Gives e = gives(L, s.p, sk, cd); if (e.weight <= 0) continue; float w = .8 * e.weight + .2 * W / many; run += w;
            while (t < P.spp && (float(t) + off) / P.spp * W < run) {
                uint r0 = rnd(P.pass * 64 + t, seed ^ 0x55555), r1 = hash(r0 ^ 0x1234567), r2 = hash(r1 ^ 0x7654321); Pat a; a.lamp = float2(r0 >> 16, r0 & 0xffff) / 65536 * 2 - 1; a.px = float2(r1 >> 16, r1 & 0xffff) / 65536 - .5; a.more = float((r2 & 7) + .5) / 8; if (g != 0) a.more = (P.moment + .5) / 8;
                float width, q; bool v = open(L, s, g, a, e.matte, width, q); if (q > 0) { float4 c = float4(e.matte * q, dot(e.shine, kLum)) / w; den += c; if (v) num += c; } t++; }
        }
        acc[uint3(i.xy, k)] += num; acc[uint3(i.xy, k + 4)] += den;
    }
}
[shader("compute")][numthreads(8, 8, 1)]
void csMMean(uint3 i : SV_DispatchThreadID) { if (any(i.xy >= P.size)) return; for (uint k = 0; k < 4; ++k) { float4 a = tAcc[uint3(i.xy, k)], w = tAcc[uint3(i.xy, k + 4)], r = select(w > 0, a / max(w, 1e-30), 1); outV[uint3(i.xy, k)] = float4(r.xyz, 0); outS2[uint3(i.xy, k)] = float4(r.www, 1); } }
// Lamps asked one by one in sets of three (fast.slang), gathered to the same two shares. P.n: the first of the three.
[shader("compute")][numthreads(8, 8, 1)]
void csMAdd(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= P.size)) return; uint n = tK[uint3(i.xy, 0)].y >> 28;
    for (uint k = 0; k < n; ++k) { uint g; Surf s = surf(i.xy, k, tK[uint3(i.xy, k)], g); Skin sk = skinOf(tS[uint3(i.xy, k)].y, s.p, s.n); float cd = dot(sk.cd, kLum); float4 num = 0, den = 0; for (uint j = 0; j < 3 && P.n + j < P.lamps; ++j) { Gives e = gives(lamps[P.n + j], s.p, sk, cd); float4 c = float4(e.matte, dot(e.shine, kLum)); den += c; num += c * inV[uint3(i.xy, k)][j]; } acc[uint3(i.xy, k)] += num; acc[uint3(i.xy, k + 4)] += den; }
}
