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
#ifndef STRONG   // a lamp that may give more than this part of what arrives is in dispute where the 40 x 40 pixels about a tile disagree
#define STRONG 0.3
#endif
#ifndef FITS     // a surface takes a block's light of the weak lamps where the blocks about lie as it does by this much; else it works them out itself
#define FITS 0.3
#endif
#ifndef SURE     // how much of a lamp may arrive for all that a block believes: a surface that would get much of it asks
#define SURE 0
#endif
#ifndef LIKE    // 1: light is shared less and less between surfaces whose measures differ by more than four times
#define LIKE 1
#endif
#ifndef WIDEN
#define WIDEN 1
#endif
#ifndef FARFREE  // 1: a lamp that no ray of the 24 x 24 pixels about a tile reached, but one a little farther out did, is kept: how much of it arrives falls off by blocks and not with the tile
#define FARFREE 1
#endif
#ifndef RISK   // rays that agree are believed where the light at stake is less than this part of what arrives
#define RISK 0.1
#endif
#ifndef SPECULAR
#define SPECULAR 1
#endif

static const float3 kLum = float3(.34, .46, .20);  // what a lamp counts for: not its luminance, by which a red or blue one that colours a place would count for little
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
    else { if (dot(-o, L.w.xyz) <= 0) return 0; float t = dot(o, L.w.xyz) / min(dot(R, L.w.xyz), -1e-3); float3 h0 = R * abs(t) - o; x = o + L.u.xyz * clamp(dot(h0, L.u.xyz), -L.u.w, L.u.w) + L.v.xyz * clamp(dot(h0, L.v.xyz), -L.v.w, L.v.w); size = (L.u.w + L.v.w) * .5; { float A = 4 * L.u.w * L.v.w, r2 = dot(x, x); k = A * max(-dot(L.w.xyz, normalize(x)), 0) * fadeOf(L, dot(o, o)) * r2 / (r2 + A / kPi); } }  // however near, it fills no more than the half sphere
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

#ifndef PANELS // 1: rectangles are weighed by their exact light: seen from near, their highlight is nothing like that of their middle
#define PANELS 1
#endif
// The same, nearly and cheaply, luminance alone: matte and mirrored. Which lamp a ray asks hangs on it, and the pictures of shares are kept as multiples of its sum; how bright anything is does not.
float2 roughly(Lamp L, float3 p, Skin s) {
    if (PANELS && L.at.w <= 0) { float g = gets(L, p, s.n); return float2(g / kPi, dot(mirrors(L, p, s), 1) / max(dot(s.f0, 1), 1e-3)) * dot(L.E.rgb, kLum); }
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
StructuredBuffer<uint> inStake; RWStructuredBuffer<uint> outStake;         // by tile and lamp: the greatest part it may have in the light of one of the surfaces that stand for the tile, were nothing in the way, and the chance that a first ray asks it (two halves)
Texture2D<uint4> inSeen; RWTexture2D<uint4> outSeen, outSeen2;             // by 4 x 4: the lamps that some ray missed (xy), and reached (zw)
Texture2D<uint4> inTile; RWTexture2D<uint4> outTile;                       // by tile: the lamps that need no more rays (xy), and those in dispute (zw)
Texture2D<uint4> inPure; RWTexture2D<uint4> outPure;                       // by 4 x 4: the same for the first rays of the surfaces that lie as the one that stands for the block does
Texture2D<uint2> inStand; RWTexture2D<uint2> outStand;                     // that surface: its depth, its normal and its place in the block (15: none)
Texture2D<uint4> inVisA, inVisB; RWTexture2D<uint4> outVisA, outVisB;      // by 4 x 4: how much of each lamp arrives at that surface, four bits a lamp: 0 not known, 1 to 15 for none to all
Texture2D<uint2> inFaint; RWTexture2D<uint2> outFaint;                     // by tile: the lamps so weak there that a block works out their light, not a surface
Texture2D<float4> inFar, inFarS; RWTexture2D<float4> outFar, outFarS;      // by 4 x 4: the light of these, exposed: matte, and mirrored before f0; their fourth: how rough that surface is
Texture2D<uint2> inBig; RWTexture2D<uint2> outBig;                         // by tile: the lamps that would give a good part of the light if nothing stood in the way, and that sum: the measure of what is shared between neighbours
Texture2D<float> inTotal; RWTexture2D<float> outTotal;
Texture2D<float> inOpen; RWTexture2D<float> outOpen;                       // by tile: about what the lamps not in dispute give, beside what those in dispute might
Texture2DArray<uint> inEdge; RWTexture2DArray<uint> outEdge;               // the lamps with an edge at a surface: up to four, six bits each, and from bit 24 how many; 7: more of them, or doubt
Texture2DArray<float4> inLit, inLitS; RWTexture2DArray<float4> outLit, outLitS;  // the light of all the others there, in the same measure
Texture2DArray<float2> inRef; RWTexture2DArray<float2> outRef; [format("rg16f")] RWTexture2DArray<float2> ioRef;             // the measure
Texture2DArray<float> inRough; RWTexture2DArray<float> outRough;           // how rough a surface is: the mirrored light of two that differ is not shared
Texture2DArray<float4> inS; RWTexture2DArray<float4> outS2;               // the mirrored light, and its weight for the filter
uint tilesX() { return (P.size.x + 7) / 8; }
uint2 tileAt(uint3 id, uint3 group, uint3 lane) {
#if TILEDM
    uint t = tiles[group.x + P.n]; return uint2(t & 0x3fff, t >> 14 & 0x3fff) * 8 + lane.xy;
#else
    return id.xy;
#endif
}
float bayer(uint2 p) { uint x = p.x ^ p.y, y = p.y, r = 0; for (uint k = 0; k < 3; ++k) { r = r << 2 | ((x >> k & 1) << 1 | (y >> k & 1)); } return (float(r) + .5) / 64; }  // the rank of a place in 8 x 8: any run of ranks lies evenly
// One ray to point a of lamp L from the surface; width: of the edge of what is in the way, metres on the surface.
// w: what that point of the lamp gives beside the mean of its points.
bool open(Lamp L, Surf s, uint g, Pat a, float3 matte, out float width, out float w) {
    float3 p = s.p + s.dx * a.px.x + s.dy * a.px.y; uint m = uint(a.more.x * 8); if (g != 0) p = carry(p, g, P.moment, m);
    float dist, hit; float3 d = towards(L, p, lampPoint(L, a.lamp * .5 + .5), s.n, dist, w); width = 0; if (w <= 0) return true; tell(16); w *= (L.at.w < .5 ? 4 * L.u.w * L.v.w * fadeOf(L, dot(L.at.xyz - s.p, L.at.xyz - s.p)) : L.at.w > 1.5 ? fadeOf(L, dot(L.at.xyz - s.p, L.at.xyz - s.p)) : 1) * dot(L.E.rgb, kLum) / kPi / max(dot(matte, kLum), 1e-20); w = clamp(w, 1e-3, 4);
    float v = ray(p + s.g * (5e-4 + s.z * 1e-4), d, dist, 1u << m, hit); if (hit > 0) width = L.at.w == 1 ? hit * L.u.w * 2 : max(L.u.w, L.v.w) * 2 * hit / max(dist - hit, .05); return v > .5;
}

float flat_(float w) { return FLAT == .5 ? sqrt(w) : pow(w, FLAT); }
// Ray r of c that pixel share sh sends to a lamp, from the set for 1, 2, 4 or 8 rays.
Pat dealt(Lamp L, Surf s, uint sh, uint r, uint c) { return point(L, s, c <= 1 ? sh : c == 2 ? 64 + sh * 2 + r : c <= 4 ? 192 + sh * 4 + (r & 3) : 448 + sh * 8 + (r & 7)); }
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
#ifndef WEAK   // a lamp that gives less than this part of what arrives is not asked again: how much of it arrives is known by the tile
#define WEAK 0.05
#endif
#ifndef CAP    // nor may all such lamps of a tile together give more than this, the weakest counted first; 0: no such limit
#define CAP 0.08
#endif
#ifndef RING   // 1: a lamp is in dispute where the 24 x 24 pixels about a tile disagree, not only the 16 x 16
#define RING 1
#endif
#ifndef DOUBT  // a surface asks for itself where a lamp that its tile did not think much of gives it more than this part of its light, and the tile's rays do not agree
#define DOUBT 0.06
#endif
#ifndef SMALL  // a lamp not in dispute that gives less than this part of what arrives in a tile is worked out by 4 x 4 pixels
#define SMALL 0.05
#endif
#ifndef SMOOTH // surfaces less rough than this mirror every lamp for themselves
#define SMOOTH 0.08
#endif
#ifndef BIG
#define BIG 0.02
#endif
#ifndef TRIES
#define TRIES 2
#endif
float expo() { return P.bg.w; }
float floor_() { return .003 / P.bg.w; }  // light that does not show
// What each lamp in dispute gives a surface by the rough measure, worked out once and read again: a row a thread, two lamps a word. Kept small: a group's own memory is taken from the caches (16 KB of it cost a third more time).
#ifndef ROWS   // lamps a surface can keep; 64: any
#define ROWS 32
#endif
groupshared uint gRough[32 * ROWS]; static uint sRow = 0; static uint2 sKept = 0;  // the lamps kept
uint placeOf(uint j) {
#if ROWS == 64
    return j;
#else
    return min(j < 32 ? countbits(sKept.x & ((1u << j) - 1)) : countbits(sKept.x) + countbits(sKept.y & ((1u << (j - 32)) - 1)), ROWS - 1);
#endif
}
void keep(uint j, float w) { uint p = placeOf(j), a = sRow * (ROWS / 2) + (p >> 1), s = 16 * (p & 1); gRough[a] = gRough[a] & 0xffff0000u >> s | f32tof16(min(w, 6e4)) << s; }
float kept(uint j) { uint p = placeOf(j); return f16tof32(gRough[sRow * (ROWS / 2) + (p >> 1)] >> 16 * (p & 1) & 0xffff); }

groupshared uint gHitP[4][2], gMissP[4][2]; groupshared float3 gFlat[4]; groupshared uint gM[2]; groupshared int gBox[6]; groupshared uint gHit[4][2], gMiss[4][2], gRep[4], gOdd, gSecond; groupshared float3 gP[6], gN[6], gC[6]; groupshared uint gIs[6]; groupshared float gUp[65], gMost[64], gW6[64][6], gS6[6];
int order(float x) { int i = asint(x); return i < 0 ? i ^ 0x7fffffff : i; }
float unorder(int i) { return asfloat(i < 0 ? i ^ 0x7fffffff : i); }
uint oct28(float3 n) { n /= abs(n.x) + abs(n.y) + abs(n.z); float2 e = n.z >= 0 ? n.xy : (1 - abs(n.yx)) * select(n.xy >= 0, 1, -1); uint2 q = uint2(saturate(e * .5 + .5) * 16383 + .5); return q.x | q.y << 14; }
// Do two surfaces lie alike, some pixels apart? 0 to 1. g: the first's own plane; turned: the cosine between their normals.
float alike(float3 p, float3 g, float px, float3 q, float turned) { return saturate(4 * turned - 3) * saturate(2 - abs(dot(q - p, g)) / (px * 1.5 + 1e-4)); }
// Six surfaces stand for a tile when lamps are weighed: one of each quarter, the one turned farthest from the first, and the second of a pixel that has two.
void standsFor(uint c, Surf s, Skin sk) { gP[c] = s.p; gN[c] = sk.n; gC[c] = float3(dot(sk.cd, kLum), dot(sk.f0, kLum), sk.a); gIs[c] = 1; }
// One ray from every other surface, to a lamp chosen for its whole tile by what each may give: where do the shadows' edges lie? The 64 threads of a tile are its pixels, and then its lamps.
[shader("compute")][numthreads(8, 8, 1)]
void csMFirst(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    uint2 i = id.xy; if (at < 2) gM[at] = 0; if (at < 6) gBox[at] = at < 3 ? 0x7fffffff : int(0x80000000); if (at < 6) gIs[at] = 0; if (at == 0) { gOdd = 0; gSecond = ~0u; } if (at < 4) { gRep[at] = ~0u; gHit[at][0] = gHit[at][1] = gMiss[at][0] = gMiss[at][1] = gHitP[at][0] = gHitP[at][1] = gMissP[at][0] = gMissP[at][1] = 0; } GroupMemoryBarrierWithGroupSync();
    uint n = 0; Surf s0; uint g0 = 0; bool in_ = all(i < P.size); float3 lo = 1e9, hi = -1e9; uint q = (lane.x >> 2) + (lane.y >> 2) * 2, mine = (all((lane.xy & 3) == 3) ? 16 : (lane.x * 5 + lane.y * 3 + 2) & 15) << 8 | at;
    if (in_) { uint2 a = tK[uint3(i, 0)]; n = a.y >> 28; for (uint k = 0; k < n; ++k) { if (k > 0) a = tK[uint3(i, k)]; uint g; Surf s = surf(i, k, a, g); lo = min(lo, s.p); hi = max(hi, s.p); if (k == 0) { s0 = s; g0 = g; } } }
    lo = WaveActiveMin(lo); hi = WaveActiveMax(hi); if (WaveIsFirstLane()) { for (uint c = 0; c < 3; ++c) { InterlockedMin(gBox[c], order(lo[c])); InterlockedMax(gBox[3 + c], order(hi[c])); } } if (n > 0) InterlockedMin(gRep[q], mine); if (n > 1) InterlockedMin(gSecond, mine);
    GroupMemoryBarrierWithGroupSync();
    Skin sk0; if (n > 0) sk0 = skinOf(tS[uint3(i, 0)].y, s0.p, s0.n); if (gRep[q] == mine && n > 0) { standsFor(q, s0, sk0); gFlat[q] = s0.g; }
    if (n > 1 && gSecond == mine) { uint g; Surf s = surf(i, 1, tK[uint3(i, 1)], g); standsFor(5, s, skinOf(tS[uint3(i, 1)].y, s.p, s.n)); }
    bool can = at < P.lamps && gBox[0] < gBox[3] + 1; if (can) { float3 l = float3(unorder(gBox[0]), unorder(gBox[1]), unorder(gBox[2])), h = float3(unorder(gBox[3]), unorder(gBox[4]), unorder(gBox[5])); can = reaches(theLamps[at], l, h); if (can) InterlockedOr(gM[at >> 5], 1u << (at & 31)); }
    GroupMemoryBarrierWithGroupSync();
    uint odd = 0; if (n > 0) { float3 n0 = gIs[0] != 0 ? gN[0] : gIs[1] != 0 ? gN[1] : gIs[2] != 0 ? gN[2] : gN[3]; float x = 1 - dot(sk0.n, n0); if (x > .05) { odd = uint(x * 1023) << 8 | at; InterlockedMax(gOdd, odd); } } GroupMemoryBarrierWithGroupSync(); if (odd != 0 && gOdd == odd) standsFor(4, s0, sk0); GroupMemoryBarrierWithGroupSync();
    for (uint c = 0; c < 6; ++c) { float w = 0; if (can && gIs[c] != 0) { Skin sk; sk.n = gN[c]; sk.v = normalize(P.eye.xyz - gP[c]); sk.nv = max(dot(sk.n, sk.v), 1e-3); sk.a = gC[c].z; sk.f0 = gC[c].y; sk.cd = gC[c].x; w = weigh(roughly(theLamps[at], gP[c], sk), gC[c].x, gC[c].y); } gW6[at][c] = w; } GroupMemoryBarrierWithGroupSync();
    if (at < 6) { float W = 0; for (uint l = 0; l < P.lamps; ++l) W += gW6[l][at]; gS6[at] = W; } GroupMemoryBarrierWithGroupSync();
    float most = 0, sum = 0; if (can) { for (uint c = 0; c < 6; ++c) if (gS6[c] > 0) { float w = gW6[at][c] / gS6[c]; most = max(most, w); sum += w; } sum = flat_(heed(theLamps[at], sum)); }
    gUp[at] = sum; gMost[at] = can ? 1 : 0; GroupMemoryBarrierWithGroupSync();
    if (at == 0) { float W = 0, many = 0; uint l; for (l = 0; l < P.lamps; ++l) { W += gUp[l]; many += gMost[l]; } float run = 0; for (l = 0; l < P.lamps; ++l) { float w = gUp[l]; gUp[l] = run; run += many > 0 ? (W > 0 ? w / W * (1 - MIXED) + MIXED * gMost[l] / many : gMost[l] / many) : 0; } gUp[64] = run; for (l = P.lamps; l < 64; ++l) gUp[l] = run; }
    GroupMemoryBarrierWithGroupSync();
    uint tile = group.x + group.y * tilesX(); outStake[tile * 64 + at] = f32tof16(most) | f32tof16(gUp[at + 1] - gUp[at]) << 16; uint sh = share(i); float u = bayer(i);
#if !ALLC
    for (uint k = 0; k < n; ++k) {
        if (gUp[64] <= 0 || (HALF != 0 && ((i.x ^ i.y) & 1) != 0)) continue; uint g = g0; Surf s = s0; Skin sk = sk0; if (k > 0) { s = surf(i, k, tK[uint3(i, k)], g); sk = skinOf(tS[uint3(i, k)].y, s.p, s.n); }
        float to = frac(u * (1 + HALF) + k * .618); uint pick = 0; float r = 0;
        for (uint y = 0; y < TRIES && r <= 0; ++y) { float x = min(to, .9999) * gUp[64]; pick = 0; for (uint b = 32; b > 0; b >>= 1) if (gUp[pick + b] <= x) pick += b; r = roughly(theLamps[pick], s.p, sk).x; to = frac(to + .382); }
        if (r <= 0) continue; float width, w; bool v = open(theLamps[pick], s, g, point(theLamps[pick], s, sh ^ turnTile(group.xy)), r, width, w); if (w <= 0) continue; uint h = pick >> 5, o = 1u << (pick & 31); if (v) InterlockedOr(gHit[q][h], o); else InterlockedOr(gMiss[q][h], o);
        if (alike(gP[q], gFlat[q], length(s.dx), s.p, dot(sk.n, gN[q])) > 0) { if (v) InterlockedOr(gHitP[q][h], o); else InterlockedOr(gMissP[q][h], o); }
    }
#endif
    GroupMemoryBarrierWithGroupSync();
    if (at == 0) outTotal[group.xy] = max(max(max(gS6[0], gS6[1]), max(gS6[2], gS6[3])), max(gS6[4], gS6[5]));
    if (at == 0) outActive[tile] = uint2(gM[0], gM[1]);
    if (at < 4) { uint2 b = group.xy * 2 + uint2(at & 1, at >> 1); if (all(b < (P.size + 3) / 4)) { outSeen[b] = uint4(gMiss[at][0], gMiss[at][1], gHit[at][0], gHit[at][1]); outW[b] = 0; outPure[b] = outSeen2[b] = uint4(gMissP[at][0], gMissP[at][1], gHitP[at][0], gHitP[at][1]);
        uint r = gRep[at]; uint2 c = uint2(r & 7, r >> 3 & 7); outStand[b] = r == ~0u || r >> 8 == 16 ? uint2(0, 15u << 28) : uint2(tK[uint3(group.xy * 8 + c, 0)].x, oct28(gN[at]) | ((c.x & 3) | (c.y & 3) << 2) << 28); } }
}
// What the first rays in a tile and about it say of each lamp, a thread a lamp. In dispute is one that some reached and some missed, or that too few asked for what is at stake (what it gives, over the number of rays that asked it,
// beside the light that arrives). A lamp too weak for its edges to show is never in dispute: the part of its rays that arrived will do.
groupshared uint4 gB[36], gFar; groupshared float gA[64], gUnsure[64]; groupshared uint gFlag[8]; groupshared float gThere, gAll[64];
[shader("compute")][numthreads(64, 1, 1)]
void csMNeed(uint3 group : SV_GroupID, uint j : SV_GroupIndex) {
    uint2 tn = (P.size + 7) / 8, t = group.xy; if (any(t >= tn)) return; uint2 on = tileActive[t.x + t.y * tn.x]; int2 lim = int2((P.size + 3) / 4) - 1; if (j < 36) gB[j] = inSeen[clamp(int2(t) * 2 + int2(j % 6, j / 6) - 2, 0, lim)]; if (j < 8) gFlag[j] = 0; GroupMemoryBarrierWithGroupSync();
    // the blocks one tile farther out, for lamps so strong that a small part of one shows
    { uint4 f = 0; for (uint b = j; b < 100; b += 64) { int2 c = int2(b % 10, b / 10); if (all(c >= 2 && c < 8)) continue; f |= inSeen[clamp(int2(t) * 2 + c - 4, 0, lim)]; } f = WaveActiveBitOr(f); if (j == 0) gFar = 0; GroupMemoryBarrierWithGroupSync(); if (WaveIsFirstLane()) { InterlockedOr(gFar.x, f.x); InterlockedOr(gFar.y, f.y); InterlockedOr(gFar.z, f.z); InterlockedOr(gFar.w, f.w); } GroupMemoryBarrierWithGroupSync(); }
#if ALLC
    if (j == 0) { outTile[t] = uint4(0, 0, on); outOpen[t] = 0; outFaint[t] = 0; outBig[t] = on; }
#else
    bool here = any((on & bit(j)) != 0); uint h = j >> 5, o = 1u << (j & 31); float hit = 0, asked = 0; bool any1 = false, any0 = false;
    if (here) for (uint b = 0; b < 36; ++b) { uint2 c = uint2(b % 6, b / 6); bool y = (gB[b][2 + h] & o) != 0, x = (gB[b][h] & o) != 0; float2 e = select(c == 0 || c == 5, .1, select(c == 1 || c == 4, .4, .75)); float w = e.x * e.y; if (x || y) asked += w; hit += x ? y ? w * .5 : 0 : y ? w : 0; any1 = any1 || y; any0 = any0 || x; }
    uint z = inStake[(t.x + t.y * tn.x) * 64 + j]; float most = here ? f16tof32(z & 0xffff) : 0, chance = f16tof32(z >> 16), part = asked > 0 ? hit / asked : .5; gA[j] = most * part; gAll[j] = most; GroupMemoryBarrierWithGroupSync();
    if (j == 0) { float c = 0; float d = 0; for (uint l = 0; l < P.lamps; ++l) { c += gA[l]; d += gAll[l]; } gThere = c / max(d, 1e-6) + floor_() / max(inTotal[t], 1e-20); } GroupMemoryBarrierWithGroupSync();
    if (most > STRONG * gThere) { any1 = any1 || (gFar[2 + h] & o) != 0; any0 = any0 || (gFar[h] & o) != 0; }
    // Weak lamps in doubt are left to the blocks, the weakest first, as long as all of them together do not show: eight that share one shadow do.
    bool unsure = here && (any1 == any0 || most > RISK * gThere * (chance * (HALF ? 128 : 256) + 1)); gUnsure[j] = unsure ? most : 0; GroupMemoryBarrierWithGroupSync();
    float below = 0; if (unsure) for (uint l = 0; l < P.lamps; ++l) if (gUnsure[l] < most || (gUnsure[l] == most && l <= j)) below += gUnsure[l];
    bool dispute = unsure && (most > WEAK * gThere || (CAP > 0 && below > CAP * gThere));
    if (here && most > BIG) InterlockedOr(gFlag[6 + h], o);
    if (here) { if (dispute) InterlockedOr(gFlag[2 + h], o); else if (any1 || !any0 || (FARFREE && (gFar[2 + h] & o) != 0)) InterlockedOr(gFlag[most < SMALL * gThere ? 4 + h : h], o); } gA[j] = dispute ? 0 : most * part; GroupMemoryBarrierWithGroupSync();
    if (j == 0) { float c = 0, d = 0; for (uint l = 0; l < P.lamps; ++l) { c += gA[l]; if ((gFlag[2 + (l >> 5)] >> (l & 31) & 1) != 0) d += gAll[l]; } outOpen[t] = d > 0 ? c / d : 0; outTile[t] = uint4(gFlag[0], gFlag[1], gFlag[2], gFlag[3]); outFaint[t] = uint2(gFlag[4], gFlag[5]); outBig[t] = uint2(gFlag[6], gFlag[7]); }
#endif
}
float setOf(uint2 b) { return float(hash(b.x ^ hash(b.y)) & 1023); }  // two tiles with the same faint lamps
// How much of a lamp arrives where a block lies: what part of the 4 x 4 about it, of those on the same surface, was reached. Counted for all lamps at once, a column of bits a lamp.
float3 standing(int2 b, uint2 r) { uint c = r.y >> 28; return P.eye.xyz + viewRay(float2(b * 4 + int2(c & 3, c >> 2)) + .5) * asfloat(r.x); }
void tally(inout uint2 n[5], uint2 b) { for (uint k = 0; k < 5; ++k) { uint2 c = n[k] & b; n[k] ^= b; b = c; } }
uint counted(uint2 n[5], uint j) { uint v = 0; for (uint k = 0; k < 5; ++k) v |= (n[k][j >> 5] >> (j & 31) & 1) << k; return v; }
[shader("compute")][numthreads(8, 8, 1)]
void csMBlock(uint3 i : SV_DispatchThreadID) {
    int2 lim = int2((P.size + 3) / 4) - 1, b = int2(i.xy); if (any(b > lim)) return; uint2 r = inStand[b]; uint v[8] = {}; float3 far = 0, farS = 0; float rough = 0;
    if (r.y >> 28 != 15) {
        float3 p = standing(b, r), g = unoct(r.y & 0xfffffff, 14); Surf s; s.p = p; s.g = unoct(tK[uint3(b * 4 + int2(r.y >> 28 & 3, r.y >> 30), 0)].y & 0xfffffff, 14); footprint(s); float px = length(s.dx) * 3; uint2 hit[5] = {}, miss[5] = {};
        for (int y = -2; y <= 2; ++y) for (int x = -2; x <= 2; ++x) { int2 q = b + int2(x, y); if (any(q < 0) || any(q > lim)) continue; uint2 o = inStand[q]; if (o.y >> 28 == 15 || alike(p, s.g, px, standing(q, o), dot(g, unoct(o.y & 0xfffffff, 14))) <= 0) continue; uint4 m = inPure[q]; tally(miss, m.xy); tally(hit, m.zw); }
        Bits a = bits(tileActive[b.x / 2 + b.y / 2 * tilesX()]); while (a.any_()) { uint j = a.next(), h = counted(hit, j), n = counted(miss, j) + h; if (n > 0) v[j >> 3] |= (1 + uint(float(h) / n * 14 + .5)) << 4 * (j & 7); }
        uint2 faint = inFaint[b / 2]; if (any(faint != 0)) { uint c = r.y >> 28; Skin sk = skinOf(tS[uint3(b * 4 + int2(c & 3, c >> 2), 0)].y, p, g); rough = sk.a; a = bits(faint); while (a.any_()) { uint j = a.next(), h = counted(hit, j), n = counted(miss, j) + h; if (n > 0 && h == 0) continue; Gives e = gives(theLamps[j], p, sk, 1); float w = n > 0 ? float(h) / n : .5; far += e.matte * w; farS += e.shine * w; } far *= expo(); farS *= expo() / sk.f0; }
    }
    outFar[b] = float4(far, rough); outFarS[b] = float4(farS, setOf(inFaint[b / 2])); outVisA[b] = uint4(v[0], v[1], v[2], v[3]); outVisB[b] = uint4(v[4], v[5], v[6], v[7]);
}
// The lamps that rays reached and missed in the 12 x 12 about a block, from surfaces that lie as its own does.
[shader("compute")][numthreads(8, 8, 1)]
void csMWide(uint3 i : SV_DispatchThreadID) {
    int2 lim = int2((P.size + 3) / 4) - 1, b = int2(i.xy); if (any(b > lim)) return; uint2 r = inStand[b]; uint4 m = 0; float w = inW[b].x;
    if (r.y >> 28 != 15) {
        Surf s; s.p = standing(b, r); s.g = unoct(tK[uint3(b * 4 + int2(r.y >> 28 & 3, r.y >> 30), 0)].y & 0xfffffff, 14); footprint(s); float3 g = unoct(r.y & 0xfffffff, 14); float px = length(s.dx) * 3; m = inSeen[b];
        for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) { int2 q = b + int2(x, y); if ((x | y) == 0 || any(q < 0) || any(q > lim)) continue; uint2 o = inStand[q]; if (o.y >> 28 != 15 && alike(s.p, s.g, px, standing(q, o), dot(g, unoct(o.y & 0xfffffff, 14))) > 0) { m |= inSeen[q]; float x1 = inW[q].x; if (WIDEN && x1 > 0) w = w > 0 ? min(w, x1) : x1; } }
    }
    outSeen[b] = m; outW[b] = float4(w, 0, 0, 0);  // the narrowest edge about sets how far light is shared; a block where rays agree shares as its neighbours do, or it would stand out
}
// The tiles to work on: those with a contested lamp, and their neighbours, which the filter reads.
[shader("compute")][numthreads(8, 8, 1)]
void csMNear(uint3 i : SV_DispatchThreadID) {
    int2 tn = int2((P.size + 7) / 8); if (any(int2(i.xy) >= tn)) return; bool on = false; for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) on |= any(inTile[clamp(int2(i.xy) + int2(x, y), 0, tn - 1)].zw != 0);
    uint o; if (on) { InterlockedAdd(args[0], 1, o); list[o] = i.x | i.y << 14; } else { InterlockedAdd(args[4], 1, o); list[tn.x * tn.y + o] = i.x | i.y << 14; }
}


// The lamps as a surface knows them: by its tile, and by the four blocks nearest to it that lie as it does.
Texture2D<uint4> inSeen2;
struct Know { bool lonely; uint4 seen; uint2 free, dispute, faint; uint4 a[4], b[4]; float4 w; float open_, fit, fitS; float3 far, farS; };
Know knows(uint2 i) { Know k; k.lonely = true; k.seen = 0; uint4 T = inTile[i / 8]; sKept = T.zw; k.free = T.xy; k.dispute = T.zw; k.faint = inFaint[i / 8]; k.open_ = inOpen[i / 8]; for (uint c = 0; c < 4; ++c) k.a[c] = k.b[c] = 0; k.w = 0; return k; }
void about(inout Know k, uint2 i, Surf s, Skin sk) {
    float3 p = s.p, g = s.g; float px = length(s.dx); k.far = k.farS = 0; k.fit = k.fitS = 0;
    float2 u = (float2(i) + .5) / 4 - .5; int2 t = int2(floor(u)), lim = int2((P.size + 3) / 4) - 1; float2 f = u - t; f = f * .8 + .1; k.w = float4((1 - f.x) * (1 - f.y), f.x * (1 - f.y), (1 - f.x) * f.y, f.x * f.y);
    bool far = any(k.faint != 0), free = any(k.free != 0); float set = setOf(k.faint), best = 0; int2 bq = 0;
    for (uint c = 0; c < 4; ++c) {
        int2 q = clamp(t + int2(c & 1, c >> 1), 0, lim); uint2 r = inStand[q]; if (r.y >> 28 == 15) { k.w[c] = 0; continue; } float turned = dot(unoct(r.y & 0xfffffff, 14), sk.n); k.w[c] *= alike(p, g, px, standing(q, r), turned); if (k.w[c] <= 0) continue; { float z = all(q == int2(i / 4)) ? 9 : k.w[c]; if (z > best) { best = z; bq = q; } } if (free) { k.a[c] = inVisA[q]; if (P.lamps > 32) k.b[c] = inVisB[q]; }
        if (far && turned > .995) { float4 y = inFarS[q]; if (y.w != set) continue; float4 x = inFar[q]; k.far += x.xyz * k.w[c]; k.fit += k.w[c]; if (abs(x.w - sk.a) < .01) { k.farS += y.xyz * k.w[c]; k.fitS += k.w[c]; } }
    }
    k.lonely = best <= 0; k.seen = best > 0 && any(k.dispute != 0) ? inSeen2[bq] : 0;  // where none of them lies as it does, nothing is known of its lamps: it asks them all
    if (sk.a < SMOOTH) k.fitS = 0; if (k.fit > FITS && k.fitS > FITS) { k.far /= k.fit; k.farS /= k.fitS; } else { k.far = k.farS = 0; if (far) { k.free |= k.faint; if (!free) for (uint c = 0; c < 4; ++c) if (k.w[c] > 0) { int2 q = clamp(t + int2(c & 1, c >> 1), 0, lim); k.a[c] = inVisA[q]; if (P.lamps > 32) k.b[c] = inVisB[q]; } } }  // where no block fits, it works them out itself
}
float arrives(Know k, uint j) {  // the part of a lamp not in dispute that arrives
    float s = 0, W = 1e-6; for (uint c = 0; c < 4; ++c) { uint v = (j < 32 ? k.a[c][j >> 3] : k.b[c][j - 32 >> 3]) >> 4 * (j & 7) & 15; if (v > 0) { s += k.w[c] * (v - 1); W += k.w[c]; } } return W > .002 ? s / (W * 14) : .5;
}
// The light of a surface by the lamps not in dispute.
float freely(Know k, float3 p, Skin sk, float cd, inout float3 matte, inout float3 shine) {  // returns the most that is at stake with one of them
    float stake = 0; matte += k.far / expo(); shine += k.farS * sk.f0 / expo(); Bits b = bits(k.free); while (b.any_()) { uint j = b.next(); float v = arrives(k, j); if (v <= 0 && SURE <= 0) continue; Gives e = gives(theLamps[j], p, sk, cd); matte += e.matte * v; shine += e.shine * v; stake = max(stake, e.weight * max(min(v, 1 - v), SURE)); } return stake;
}
bool doubt(float stake, float3 matte, float3 shine, float cd) { return stake > DOUBT * (dot(matte, kLum) * cd + dot(shine, kLum) + floor_()); }

// How the rays of a surface are dealt over the lamps in dispute: even steps along the lamps laid end to end, each as long as what it gives and a part that is the same for all. (deal keeps the weights of all of them.)
struct Deal { float step, plus, total, open_; uint n; };  // open_: about what the others give
float asks(Deal d, float w) { return min((w * (1 - EVEN) + d.plus) / d.step, 1); }  // the chance that this surface asks a lamp
Deal deal(uint2 dispute, float open_, float3 p, Skin sk, float cd, float f0, bool known = false) {
    float C = 0, K = 0; Deal d; Bits b = bits(dispute); while (b.any_()) { uint j = b.next(); float w; if (known) w = kept(j); else { w = weigh(roughly(theLamps[j], p, sk), cd, f0); keep(j, w); } w = heed(theLamps[j], w); C += w; K += w > 0 ? 1 : 0; }
    d.open_ = C * open_; d.total = C + d.open_; d.n = C > 0 ? min(uint(float(SAMPLES) * C / d.total + .999), SAMPLES) : 0; d.step = C / max(d.n, 1); d.plus = C * EVEN / max(K, 1); return d;
}
groupshared uint4 gSeen[64], gAny[64]; groupshared float2 gW[64];
Texture2DArray<uint4> inPick; RWTexture2DArray<uint4> outPick;  // a surface's rays, 16 bits each: the lamp, whether it was reached, whether there was a ray, and what that point of the lamp gives beside its mean
[shader("compute")][numthreads(8, 8, 1)]
void csMRest(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    sRow = at; uint2 i = tileAt(id, group, lane); uint4 seen_ = 0, any_ = 0; float2 W = 0; uint2 stand = inStand[i / 4]; uint2 D = inTile[i / 8].zw; sKept = D; float open_ = inOpen[i / 8];
    if (all(i < P.size)) {
        uint2 a = tK[uint3(i, 0)]; uint n = a.y >> 28, sh = share(i); float off = (float(sh & 15) + (float(sh >> 4) + .5) / 4) / 16; off = frac(off + turnTile(i / 8) / 16.);  // 64 places in 8 x 8, so that a lamp of a small share is still somebody's
        for (uint k = 0; k < n; ++k) {
            uint4 picks = 0;
            if (any(D != 0)) {
                if (k > 0) a = tK[uint3(i, k)]; uint g; Surf s = surf(i, k, a, g); Skin sk = skinOf(tS[uint3(i, k)].y, s.p, s.n); float cd = dot(sk.cd, kLum), f0 = dot(sk.f0, kLum); Deal d = deal(D, open_, s.p, sk, cd, f0); uint4 told_ = 0;
                if (d.n > 0) {
                    uint pick[8]; { float run = 0; uint t = 0, j = 0; Bits b = bits(D); while (b.any_() && t < d.n) { uint q = b.next(); float w = heed(theLamps[q], kept(q)); if (w <= 0) continue; run += w * (1 - EVEN) + d.plus; j = q; while (t < d.n && (float(t) + off) * d.step < run) pick[t++] = j; } while (t < d.n) pick[t++] = j; }
                    uint t0 = 0; for (uint t = 0; t < d.n; ++t) {
                        uint j = pick[t]; if (j != pick[t0]) t0 = t; uint c0 = t + 1; while (c0 < d.n && pick[c0] == j) ++c0; float width, w; bool v = open(theLamps[j], s, g, dealt(theLamps[j], s, sh, t - t0, c0 - t0), roughly(theLamps[j], s.p, sk).x, width, w); if (w <= 0) continue;
                        picks[t >> 1] |= (j | (v ? 64 : 0) | 128 | uint(clamp(w * 64, 1, 255)) << 8) << 16 * (t & 1); if (v) told_.zw |= bit(j); else told_.xy |= bit(j); if (width > 0) W += float2(1, min(kept(j) / d.total * FAINT, 1) / width);  // the edge of a faint lamp may be spread wider
                    }
                    any_ |= told_; if (stand.y >> 28 != 15 && alike(s.p, s.g, length(s.dx), standing(int2(i / 4), stand), dot(unoct(stand.y & 0xfffffff, 14), sk.n)) > 0) seen_ |= told_;  // a block remembers what one surface saw
                }
            }
            outPick[uint3(i, k)] = picks;
        }
    }
    gSeen[at] = seen_; gAny[at] = any_; gW[at] = W; GroupMemoryBarrierWithGroupSync();
    if (at < 4) { uint2 b = i / 8 * 2 + uint2(at & 1, at >> 1); if (all(b < (P.size + 3) / 4)) { uint4 m = inSeen[b], own_ = inPure[b]; float2 w = 0; uint2 c = uint2(at & 1, at >> 1) * 4; for (uint y = 0; y < 4; ++y) for (uint x = 0; x < 4; ++x) { uint q = c.x + x + (c.y + y) * 8; m |= gAny[q]; own_ |= gSeen[q]; w += gW[q]; } outSeen2[b] = own_; outW[b] = float4(any((m.xy & m.zw) != 0) && w.y > 0 ? w.x / w.y : 0, 0, 0, 0); } }
}
// The lamps in dispute as the 4 x 4 about a pixel know them: those that every ray there reached need no guess, those that every ray missed give nothing; an edge is left of few lamps.
uint4 split(uint2 D, uint4 m, Deal d) {
#if !BLOCKS
    return uint4(0, 0, D);
#endif
    uint2 lit = 0, edge = 0; float there = d.open_; Bits b = bits(D & m.zw); while (b.any_()) { uint j = b.next(); there += kept(j) * (any((m.xy & bit(j)) != 0) ? .5 : 1); }
    b = bits(D); while (b.any_()) { uint j = b.next(); float w = kept(j); if (w <= 0) continue; bool hit = any((m.zw & bit(j)) != 0), miss = any((m.xy & bit(j)) != 0); if (hit != miss && w <= RISK * (there + floor_()) * (asks(d, heed(theLamps[j], w)) * 64 + 1)) { if (hit) lit |= bit(j); } else edge |= bit(j); }
    return uint4(lit, edge);
}
// The measure of a surface's light, matte and mirrored: about what the big lamps would give it together, a weaker one less than its part. So a lamp that another tile leaves out counts next to nothing, and tiles with other sets measure alike;
// and it must not hang on which lamps are believed open or dark, or blocks stand out. (By weights w: the square of the sum of w^1.5 over the sum of w^2, split as the sum of r w is.)
float2 measure(uint2 i, uint2 also, float3 p, Skin sk, float cd, float f0) {  // keeps the weights of these and of `also`
    float2 m = 0; float W = 0, W2 = 0, Wh = 0; Bits b = bits(inBig[i / 8] | also); while (b.any_()) { uint j = b.next(); float2 r = roughly(theLamps[j], p, sk); float w = weigh(r, cd, f0); if (any((sKept & bit(j)) != 0)) keep(j, w); m += r * w; W += w; W2 += w * w; Wh += w * sqrt(w); } m *= Wh * Wh / max(W2 * W2, 1e-30); return (m + weigh(m, cd, f0) * .02 / max(cd + f0, .05)) * expo() + 1e-5;
}
// How unsure one surface's rays leave its light: a lamp that rays about it reached (or that none asked), and that this surface asks only now and then, is missing or counted many times over. The square of that beside what arrives, in half powers of two.
uint unsure(float vary, float light) { float u = vary / (light * light); return uint(clamp(log2(max(u, 1e-6)) * 2 + 16, 0, 31)); }
float unsureOf(uint code) { uint c = code >> 27; return c == 0 ? 0 : exp2((float(c) - 16) * .5); }
#ifndef NOISE
#define NOISE 0.1
#endif
// What arrives, now that the rays about are known: light in parts of the measure, the matte before the surface's colour, the mirrored before its f0. Fourth: how much a neighbour may lean on it, as much light as its rays stood for.
[shader("compute")][numthreads(8, 8, 1)]
void csMKnow(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    sRow = at; uint2 i = tileAt(id, group, lane); if (any(i >= P.size)) return; Know K = knows(i); uint2 a = tK[uint3(i, 0)]; uint n = a.y >> 28;
    for (uint k = 0; k < n; ++k) {
        if (k > 0) a = tK[uint3(i, k)]; uint g; Surf s = surf(i, k, a, g); Skin sk = skinOf(tS[uint3(i, k)].y, s.p, s.n); float cd = dot(sk.cd, kLum), f0 = dot(sk.f0, kLum); float3 lit = 0, litS = 0, con = 0, conS = 0, num = 0, den = 0, numS = 0, denS = 0; float vary = 0, found = 0; uint2 edges = 0; about(K, i, s, sk); uint4 m = K.seen; float2 ref = measure(i, K.dispute, s.p, sk, cd, f0); outRough[uint3(i, k)] = sk.a;
        if (K.lonely) { listOwn(i, k, 1, 3); outRef[uint3(i, k)] = ref; outEdge[uint3(i, k)] = 6 << 24; outV[uint3(i, k)] = float4(0, 0, 0, -1e-6); outS2[uint3(i, k)] = float4(0, 0, 0, -1e-6); continue; }
        float stake = freely(K, s.p, sk, cd, lit, litS);
        if (any(K.dispute != 0)) {
            Deal d = deal(K.dispute, K.open_, s.p, sk, cd, f0, true); uint4 U = split(K.dispute, m, d); uint4 picks = inPick[uint3(i, k)]; Bits b = bits(U.xy); while (b.any_()) { Gives e = gives(theLamps[b.next()], s.p, sk, cd); lit += e.matte; litS += e.shine; }
            edges = U.zw; b = bits(U.zw); while (b.any_()) {
                uint j = b.next(); Gives e = gives(theLamps[j], s.p, sk, cd); con += e.matte; conS += e.shine; float asked = 0, open_ = 0, even = 0, evenOpen = 0, q1 = asks(d, heed(theLamps[j], kept(j))); bool hit = any((m.zw & bit(j)) != 0), miss = any((m.xy & bit(j)) != 0); if (hit || !miss) { float w = hit != miss ? e.weight : e.weight * .5; if (hit) found += w; vary += w * w * (1 / max(q1, 1e-3) - 1); }
                for (uint t = 0; t < SAMPLES; ++t) { uint q = picks[t >> 1] >> 16 * (t & 1) & 0xffff; if ((q & 191) != (j | 128)) continue; float w = float(q >> 8); asked += w; even++; if ((q & 64) != 0) { open_ += w; evenOpen++; } } if (even == 0) continue;
                float c = 1 / q1; den += e.matte * c; num += e.matte * (c * open_ / asked); denS += e.shine * c; numS += e.shine * (c * evenOpen / even);
            }
        }
        float3 r = select(den > 0, num / max(den, 1e-20), 1), rS = select(denS > 0, numS / max(denS, 1e-20), r); float all_ = dot(lit + con, kLum), allS = dot(litS + conS, kLum), c = dot(con, kLum), cS = dot(conS, kLum);
        float w = c > 0 ? all_ * min(dot(den, kLum) / c, 4) : all_, wS = cS > 0 ? allS * min(dot(denS, kLum) / cS, 4) : allS; bool own1 = doubt(stake, lit + con * r, litS + conS * rS, cd); ref = max(ref, float2(dot(lit + con, kLum), dot((litS + conS) / sk.f0, kLum)) * (expo() * .3)); outRef[uint3(i, k)] = ref;  // (a lamp close by may be big for a surface and for none of those that stand for its tile)
        { uint c = 0, z = 0; Bits f = bits(edges); while (f.any_()) { uint j = f.next(); if (c < 4) z |= j << 6 * c; c++; } outEdge[uint3(i, k)] = (own1 || c > 4 ? 7 << 24 : z | c << 24) | unsure(vary, found + weigh(float2(dot(lit, kLum), dot(litS, kLum) / max(f0, 1e-6)), cd, f0) + floor_()) << 27; outLit[uint3(i, k)] = float4(lit * (expo() / ref.x), 0); outLitS[uint3(i, k)] = float4(litS * (expo() / ref.y) / sk.f0, 0); }
        if (own1) listOwn(i, k, 1, 3); outV[uint3(i, k)] = float4((lit + con * r) * (expo() / ref.x), (w * expo() + 1e-6) * (own1 ? -1 : 1)); outS2[uint3(i, k)] = float4((litS + conS * rS) * (expo() / ref.y) / sk.f0, wS * expo() + 1e-6);
    }
}
[shader("compute")][numthreads(1, 1, 1)] void csMZero() { args[0] = 0; args[4] = 0; args[15] = 0; }  // the lists of tiles begin again, that of surfaces goes on
// Tiles where nothing is in dispute.
[shader("compute")][numthreads(8, 8, 1)]
void csMPlain(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    sRow = at;    uint2 i = tileAt(id, group, lane); if (any(i >= P.size)) return; uint2 a = tK[uint3(i, 0)]; uint n = a.y >> 28; if (n == 0) return; Know K = knows(i);
    for (uint k = 0; k < n; ++k) {
        if (k > 0) a = tK[uint3(i, k)]; float3 matte = 0, shine = 0; bool d = false; if (any(tileActive[i.x / 8 + i.y / 8 * tilesX()] != 0)) { uint g; Surf s = surf(i, k, a, g); Skin sk = skinOf(tS[uint3(i, k)].y, s.p, s.n); float cd = dot(sk.cd, kLum); about(K, i, s, sk); d = K.lonely || doubt(freely(K, s.p, sk, cd, matte, shine), matte, shine, cd); outEdge[uint3(i, k)] = d ? (K.lonely ? 6 : 7) << 24 : 0; if (d) listOwn(i, k, 1, 3); outRough[uint3(i, k)] = sk.a; matte *= expo(); shine *= expo() / sk.f0; float2 ref = max(measure(i, 0, s.p, sk, cd, dot(sk.f0, kLum)), float2(dot(matte, kLum), dot(shine, kLum)) * .3); outRef[uint3(i, k)] = ref; outV[uint3(i, k)] = float4(matte / ref.x, dot(matte, kLum) + 1e-6); outS2[uint3(i, k)] = float4(shine / ref.y, dot(shine * sk.f0, kLum) + 1e-6); } else { outEdge[uint3(i, k)] = 0; outRef[uint3(i, k)] = 1; outV[uint3(i, k)] = outS2[uint3(i, k)] = float4(0, 0, 0, 1e-6); }
    }
}
#ifndef APIECE     // rays of its own a surface has for each lamp with an edge, from OWN up to 64 in all
#define APIECE 8
#endif
#ifndef DEEP     // a surface that asks for itself sends a lamp so many times its rays where they disagree
#define DEEP 1
#endif
#ifndef DARK     // so many rays more to a lamp that none reached, where it would give more than twice all other light
#define DARK 24
#endif
#ifndef LONELY   // rays of a surface that nothing about it speaks for, to all the lamps of its tile
#define LONELY 32
#endif
#ifndef SETTLED  // so many rays of one lamp that agree are enough
#define SETTLED 8
#endif
// Many rays of one surface, to the lamps in `dispute`; lit, litS: the light known already.
struct Own { float3 matte, shine; float2 weight; };
Own ownRays(Surf s, uint g, Skin sk, uint2 dispute, float open_, float3 lit, float3 litS, uint set, float off, float cd, float f0, uint most = OWN) {
    float3 con = 0, conS = 0, num = 0, den = 0, numS = 0, denS = 0; float known = dot(lit, kLum) * cd + dot(litS, kLum), C = 0, K = 0; Bits b = bits(dispute); while (b.any_()) { uint j = b.next(); float w = heed(theLamps[j], kept(j)); if (w <= 0) continue; C += w; K++; }
    if (C > 0) {
        // Lamps longer than a step are asked for certain, and count by their own light; a shorter one counts for those that were passed over (its light over its chance to be asked).
        most = clamp(APIECE * uint(K), most, max(most, 64u)); uint n = min(uint(float(most) * C / (C + open_) + .999), most); float step = C / n, plus = C * EVEN / K, run = 0; uint t = 0; b = bits(dispute);
        while (b.any_()) {
            uint j = b.next(); Lamp L = theLamps[j]; float h = heed(L, kept(j)); if (h <= 0) continue; float part = h * (1 - EVEN) + plus; run += part; Gives e = gives(L, s.p, sk, cd); con += e.matte; conS += e.shine; float open1 = 0, asked = 0, even = 0, evenOpen = 0; uint t0 = t;
            for (; t < n && (float(t) + off) * step < run; ++t) { float width, w; bool v = open(L, s, g, point(L, s, 192 + set * 16 + t - t0), e.matte, width, w); if (w <= 0) continue; asked += w; even++; if (v) { open1 += w; evenOpen++; } if (even == SETTLED && (evenOpen == even || (evenOpen == 0 && (DARK == 0 || e.weight <= 2 * (known + dot(num, kLum) * cd + dot(numS, kLum)))))) { while (t < n && (float(t) + off) * step < run) ++t; break; } }
            if (evenOpen == 0 && even > 0 && e.weight > 2 * (known + dot(num, kLum) * cd + dot(numS, kLum))) for (uint q = t - t0, to = min(q + DARK, 64); q < to; ++q) { float width, w; bool v = open(L, s, g, point(L, s, 192 + q), e.matte, width, w); if (w <= 0) continue; asked += w; even++; if (v) { open1 += w; evenOpen++; } }  // nothing else lights the place: is it really dark?
            if (DEEP > 1 && set == 0 && evenOpen > 0 && evenOpen < even) for (uint q = t - t0, to = min(q * DEEP, 64); q < to; ++q) { float width, w; bool v = open(L, s, g, point(L, s, 192 + q), e.matte, width, w); if (w <= 0) continue; asked += w; even++; if (v) { open1 += w; evenOpen++; } }  // rays that disagree: an edge, and worth more
            if (asked <= 0) continue; float c = 1 / min(part / step, 1); den += e.matte * c; num += e.matte * (c * open1 / asked); denS += e.shine * c; numS += e.shine * (c * evenOpen / even);
        }
    }
    float3 r = select(den > 0, num / max(den, 1e-20), 1), rS = select(denS > 0, numS / max(denS, 1e-20), r); Own o; o.matte = (lit + con * r) * expo(); o.shine = (litS + conS * rS) * expo() / sk.f0; o.weight = float2(dot(lit + con, kLum), dot(litS + conS, kLum)) * expo() + 1e-6; return o;
}
[shader("compute")][numthreads(8, 8, 1)]
void csMAlone(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    uint2 i = tileAt(id, group, lane); if (any(i >= P.size) || all(inTile[i / 8].zw == 0)) return; float3 wd = widthAt(i); uint2 a = tK[uint3(i, 0)]; uint n = a.y >> 28;
    if (wd.x <= 0) { for (uint k = 0; k < n; ++k) if (inV[uint3(i, k)].w >= 0 && unsureOf(inEdge[uint3(i, k)]) > NOISE * NOISE) listOwn(i, k, 1, 3); return; }  // nothing is shared there
    for (uint k = 0; k < n; ++k) {
        if (k > 0) a = tK[uint3(i, k)]; float2 side; Near m = near(i, a, side); float cover = 1, part[2]; float4 v0 = inV[uint3(i, k)]; uint code = inEdge[uint3(i, k)]; if (v0.w < 0 || (code >> 24 & 7) == 0) continue; float3 lo = v0.xyz, hi = lo; uint many = 1;
        for (uint ax = 0; ax < 2; ++ax) { int2 dir = ax == 0 ? int2(1, 0) : int2(0, 1); float3 three, five, nine; reach(wd, side[ax], three, five, nine); float W = 2;
            for (int x = -2; x <= 2; ++x) { if (x == 0) continue; int2 q = int2(i) + dir * x; if (any(q < 0) || any(q >= int2(P.size))) continue; float w; uint j = match(m, q, w); if (j == 4) continue; float4 v = inV[uint3(q, j)]; if (abs(v.w) > .1 * v0.w) { lo = min(lo, v.xyz); hi = max(hi, v.xyz); many++; } W += w * weight(abs(x), three, five, 0).x; } part[ax] = W / 8; cover *= part[ax]; }
        bool noisy = unsureOf(code) > NOISE * NOISE * 64 * cover; if (cover >= LEAST && !noisy) continue; if (!noisy && many * SAMPLES >= CALM) { float most = max(hi.x, max(hi.y, hi.z)), apart = max(hi.x - lo.x, max(hi.y - lo.y, hi.z - lo.z)), light = inRef[uint3(i, k)].x * .5; if (apart * light < TOLD * (most * light + .003)) continue; } listOwn(i, k, 1, ALONG && part[0] >= .9 ? 1 : ALONG && part[1] >= .9 ? 2 : 3);
    }
}
[shader("compute")][numthreads(64, 1, 1)]
void csMOwn(uint3 id : SV_DispatchThreadID, uint at : SV_GroupIndex) {
    sRow = at; if (id.x >= args[8]) return; uint2 e = owns[id.x]; uint2 i = uint2(e.x & 0xffff, e.x >> 16); uint k = e.y & 3, along = e.y >> 5, set = along == 1 ? i.x & 3 : along == 2 ? i.y & 3 : 0;
    uint2 a = tK[uint3(i, k)]; uint g; Surf s = surf(i, k, a, g); Skin sk = skinOf(tS[uint3(i, k)].y, s.p, s.n); float cd = dot(sk.cd, kLum), f0 = dot(sk.f0, kLum); float2 ref = ioRef[uint3(i, k)]; uint2 edges = 0; float3 lit = 0, litS = 0; uint code = inEdge[uint3(i, k)];
    bool lonely = (code >> 24 & 7) == 6; if (lonely) edges = tileActive[i.x / 8 + i.y / 8 * tilesX()]; else if ((code >> 24 & 7) != 7) {  // told by csMKnow
        for (uint c = 0; c < (code >> 24 & 7); ++c) { uint j = code >> 6 * c & 63; edges |= bit(j); } lit = inLit[uint3(i, k)].xyz * (ref.x / expo()); litS = inLitS[uint3(i, k)].xyz * sk.f0 * (ref.y / expo());
    } else {
        Know K = knows(i); Deal d = deal(K.dispute, K.open_, s.p, sk, cd, f0); about(K, i, s, sk); uint4 U = split(K.dispute, K.seen, d); float stake = freely(K, s.p, sk, cd, lit, litS); if (doubt(stake, lit, litS, cd)) { float all_ = dot(lit, kLum) * cd + dot(litS, kLum); lit = K.far / expo(); litS = K.farS * sk.f0 / expo(); Bits f = bits(K.free); while (f.any_()) { uint j = f.next(); float v = arrives(K, j); if (v <= 0 && SURE <= 0) continue; Gives y = gives(theLamps[j], s.p, sk, cd); if (y.weight * max(min(v, 1 - v), SURE) > DOUBT * .5 * (all_ + floor_())) U.zw |= bit(j); else { lit += y.matte * v; litS += y.shine * v; } } }
        Bits b = bits(U.xy); while (b.any_()) { Gives y = gives(theLamps[b.next()], s.p, sk, cd); lit += y.matte; litS += y.shine; }
        edges = U.zw;
    }
    sKept = edges; { Bits b = bits(edges); while (b.any_()) { uint j = b.next(); keep(j, weigh(roughly(theLamps[j], s.p, sk), cd, f0)); } }
    Own o = ownRays(s, g, sk, edges, dot(lit, kLum) * cd + dot(litS, kLum), lit, litS, set, along == 3 ? bayer(i) : (set + bayer(along == 1 ? uint2(i.x >> 2, i.y) : uint2(i.x, i.y >> 2))) / 4, cd, f0, lonely ? LONELY : OWN);
    ref = max(ref, float2(dot(o.matte, kLum), dot(o.shine, kLum)) * .3); ioRef[uint3(i, k)] = ref;  // (the measure is never less than the light)
    outV[uint3(i, k)] = float4(o.matte / ref.x, o.weight.x * ((along & 1) != 0 ? -1 : 1)); outS2[uint3(i, k)] = float4(o.shine / ref.y, o.weight.y * ((along & 2) != 0 ? -1 : 1));  // the signs: which way it may still be shared
}
[shader("compute")][numthreads(8, 8, 1)]
void csMGather(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    uint2 i = tileAt(id, group, lane); if (any(i >= P.size)) return; uint2 a = tK[uint3(i, 0)]; uint n = a.y >> 28; int2 dir = P.pass == 0 ? int2(1, 0) : int2(0, 1); float3 wd = widthAt(i); bool any_ = wd.x > 0;
    for (uint k = 0; k < n; ++k) {
        float4 v0 = inV[uint3(i, k)]; float4 s0 = inS[uint3(i, k)]; uint along = (v0.w < 0 ? 1 : 0) | (s0.w < 0 ? 2 : 0); if (!any_ || (along != 0 && along != 1 + P.pass)) { outV[uint3(i, k)] = v0; outS2[uint3(i, k)] = s0; continue; }
        if (k > 0) a = tK[uint3(i, k)]; float2 side; Near m = near(i, a, side); float3 three, five, nine; reach(wd, side[P.pass], three, five, nine); int far = nine.x > 0 ? 4 : five.x > 0 ? 2 : 1; float2 ref = inRef[uint3(i, k)]; float rough = inRough[uint3(i, k)], W = 2 * abs(v0.w), WS = 2 * abs(s0.w), F = 2; float3 sum = v0.xyz * W, sumS = s0.xyz * WS;
        for (int x = -far; x <= far; ++x) { if (x == 0) continue; int2 q = int2(i) + dir * x; if (any(q < 0) || any(q >= int2(P.size))) continue; float w; uint j = match(m, q, w); if (j == 4) continue; float f = w * weight(abs(x), three, five, nine).x; float4 y = inV[uint3(q, j)], z = inS[uint3(q, j)]; y.w = abs(y.w) * f; z.w = abs(inRough[uint3(q, j)] - rough) < .01 ? abs(z.w) * f : 0; if (LIKE) { float2 r1 = inRef[uint3(q, j)], u = saturate(4 * min(r1, ref) / max(r1, ref)); y.w *= u.x; z.w *= u.y; } sum += y.xyz * y.w; W += y.w; sumS += z.xyz * z.w; WS += z.w; F += f; }
        outV[uint3(i, k)] = float4(sum / W, W / F * (v0.w < 0 ? -1 : 1)); outS2[uint3(i, k)] = float4(sumS / WS, WS / F * (s0.w < 0 ? -1 : 1));
    }
}
// ---- the second view of a blurred frame: the light of the first one's surfaces where they are seen again. What finds none asks for itself.
Texture2DArray<float4> oldS; Texture2DArray<float2> oldRef;
[shader("compute")][numthreads(8, 8, 1)]
void csMAgain(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= P.size)) return; uint2 a = tK[uint3(i.xy, 0)]; uint n = a.y >> 28;
    for (uint k = 0; k < n; ++k) {
        if (k > 0) a = tK[uint3(i.xy, k)]; uint g; Surf s = surf(i.xy, k, a, g); float3 p = s.p; if (g != 0) p = carry(p, g, P.moment, wasMoment);
        float3 d = p - was.xyz; float z = -dot(d, wrz.xyz); float2 u = (float2(dot(d, wrx.xyz) / (z * wrx.w), -dot(d, wry.xyz) / (z * wry.w)) * .5 + .5) * float2(P.size) - .5; int2 b = int2(floor(u)); float2 f = u - b; float4 sum = 0; float3 sumS = 0; float tol = 1 / (length(s.dx) * 1.5 + 1e-4);
        for (int c = 0; c < 4; ++c) { int2 q = b + int2(c & 1, c >> 1); if (any(q < 0) || any(q >= int2(P.size))) continue; float wb = ((c & 1) != 0 ? f.x : 1 - f.x) * ((c >> 1) != 0 ? f.y : 1 - f.y); if (wb < .02) continue; uint2 o = oldK[uint3(q, 0)]; uint on = o.y >> 28; float2 ru = (float2(q) + .5) / float2(P.size) * 2 - 1; float3 r = wrx.xyz * ru.x * wrx.w - wry.xyz * ru.y * wry.w - wrz.xyz;
            for (uint j = 0; j < on; ++j) { if (j > 0) o = oldK[uint3(q, j)]; float w = saturate(1 - abs(dot(r * asfloat(o.x) - d, s.g)) * tol); if (w > 0 && dot(unoct(o.y & 0xfffffff, 14), s.g) > .9) { w *= wb; float2 e = oldRef[uint3(q, j)]; sum += float4(oldV[uint3(q, j)].xyz * e.x, 1) * w; sumS += oldS[uint3(q, j)].xyz * (e.y * w); break; } } }
        bool ok = sum.w > .2; outRef[uint3(i.xy, k)] = 1; outV[uint3(i.xy, k)] = float4(ok ? sum.xyz / sum.w : 0, 0); outS2[uint3(i.xy, k)] = float4(ok ? sumS / sum.w : 0, 1); if (!ok) listOwn(i.xy, k, 1, 3);
    }
}
// Its own surfaces: every lamp that reaches them is in dispute.
[shader("compute")][numthreads(64, 1, 1)]
void csMOwnAll(uint3 id : SV_DispatchThreadID, uint at : SV_GroupIndex) {
    sRow = at; if (id.x >= args[8]) return; uint2 e = owns[id.x]; uint2 i = uint2(e.x & 0xffff, e.x >> 16); uint3 q = uint3(i, e.y & 3); uint2 a = tK[q]; uint g; Surf s = surf(i, q.z, a, g); Skin sk = skinOf(tS[q].y, s.p, s.n); float cd = dot(sk.cd, kLum), f0 = dot(sk.f0, kLum); uint2 on = 0;
    for (uint j = 0; j < P.lamps; ++j) { float w = theLamps[j].z.w > 0 || theLamps[j].at.w == 1 ? weigh(roughly(theLamps[j], s.p, sk), cd, f0) : 0; keep(j, w); if (w > 0) on |= bit(j); } Own o = ownRays(s, g, sk, on, 0, 0, 0, 0, bayer(i), cd, f0); outV[q] = float4(o.matte, 0); outS2[q] = float4(o.shine, 1);
}

// ---- the picture: every lamp's own light times what arrives of all of them. P.flags & 2: every lamp of the frame asked and no set used (for pictures by many rays).
RWTexture2D<float4> outPic; Texture2DArray<float4> tAmb;
[shader("compute")][numthreads(8, 8, 1)]
void csMShade(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= P.size)) return; float3 sum = 0, bg = backdrop(float2(i.xy) + .5); float left = 1; uint n = tK[uint3(i.xy, 0)].y >> 28; bool plain = (P.flags & 2) != 0; uint2 on = plain ? uint2(P.lamps >= 32 ? ~0u : (1u << P.lamps) - 1, P.lamps > 32 ? (P.lamps >= 64 ? ~0u : (1u << (P.lamps - 32)) - 1) : 0) : 0; uint4 T = 0; bool shares = true;
    if (!plain) T = inTile[i.xy / 8];
    if ((P.flags & 4) != 0) shares = false;
    for (uint k = 0; k < n; ++k) {
        uint g; Surf s = surf(i.xy, k, tK[uint3(i.xy, k)], g); uint2 st = tS[uint3(i.xy, k)]; Skin sk = skinOf(st.y, s.p, s.n); Mat m = mats[M[st.y]]; float3 matte = 0, shine = 0; Bits b = bits(shares && !plain ? uint2(0) : on); while (b.any_()) { Lamp L = theLamps[b.next()]; matte += L.E.rgb * gets(L, s.p, sk.n); shine += L.E.rgb * mirrors(L, s.p, sk); }
        if (shares) { if (plain) { matte *= inV[uint3(i.xy, k)].xyz; shine *= inS[uint3(i.xy, k)].xyz; } else { float2 ref = inRef[uint3(i.xy, k)]; matte = inV[uint3(i.xy, k)].xyz * (ref.x * kPi / P.bg.w); shine = inS[uint3(i.xy, k)].xyz * sk.f0 * (ref.y / P.bg.w); } } float2 amb = tAmb[uint3(i.xy, k)].xy; float3 em = m.em.rgb; if (m.x.w > 0) em *= theLamps[uint(m.x.w) - 1].z.w;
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
        uint g; Surf s = surf(i.xy, k, tK[uint3(i.xy, k)], g); Skin sk = skinOf(tS[uint3(i.xy, k)].y, s.p, s.n); float cd = dot(sk.cd, kLum), W = 0, many = 0; for (uint j = 0; j < P.lamps; ++j) { float w = theLamps[j].z.w > 0 || theLamps[j].at.w == 1 ? gives(theLamps[j], s.p, sk, cd).weight : 0; W += w; many += w > 0 ? 1 : 0; } if (W <= 0) { for (uint q = 0; q < 16; q += 4) acc[uint3(i.xy, k + q)] += 1; continue; }
        float3 num = 0, den = 0, numS = 0, denS = 0; uint seed = i.x | i.y << 13 | k << 26; float off = float(rnd(P.pass, seed) >> 8) / 16777216., run = 0; uint t = 0;
        for (uint j = 0; j < P.lamps && t < P.spp; ++j) { if (theLamps[j].z.w <= 0 && theLamps[j].at.w != 1) continue; Lamp L = theLamps[j]; Gives e = gives(L, s.p, sk, cd); if (e.weight <= 0) continue; float w = .8 * e.weight + .2 * W / many; run += w;
            while (t < P.spp && (float(t) + off) / P.spp * W < run) {
                uint r0 = rnd(P.pass * 64 + t, seed ^ 0x55555), r1 = hash(r0 ^ 0x1234567), r2 = hash(r1 ^ 0x7654321); Pat a; a.lamp = float2(r0 >> 16, r0 & 0xffff) / 65536 * 2 - 1; a.px = float2(r1 >> 16, r1 & 0xffff) / 65536 - .5; a.more = float((r2 & 7) + .5) / 8; if (g != 0) a.more = (P.moment + .5) / 8;
                float width, q; bool v = open(L, s, g, a, e.matte, width, q); if (q > 0) { float3 c = e.matte * q / w, cS = e.shine / w; den += c; denS += cS; if (v) { num += c; numS += cS; } } t++; }
        }
        acc[uint3(i.xy, k)] += float4(num, 0); acc[uint3(i.xy, k + 4)] += float4(den, 0); acc[uint3(i.xy, k + 8)] += float4(numS, 0); acc[uint3(i.xy, k + 12)] += float4(denS, 0);
    }
}
[shader("compute")][numthreads(8, 8, 1)]
void csMMean(uint3 i : SV_DispatchThreadID) { if (any(i.xy >= P.size)) return; for (uint k = 0; k < 4; ++k) { float4 a = tAcc[uint3(i.xy, k)], w = tAcc[uint3(i.xy, k + 4)], r = select(w > 0, a / max(w, 1e-30), 1); outV[uint3(i.xy, k)] = float4(r.xyz, 0); a = tAcc[uint3(i.xy, k + 8)]; w = tAcc[uint3(i.xy, k + 12)]; r = select(w > 0, a / max(w, 1e-30), 1); outS2[uint3(i.xy, k)] = float4(r.xyz, 1); } }
// Lamps asked one by one in sets of three (fast.slang), gathered to the same two shares. P.n: the first of the three.
[shader("compute")][numthreads(8, 8, 1)]
void csMAdd(uint3 i : SV_DispatchThreadID) {
    if (any(i.xy >= P.size)) return; uint n = tK[uint3(i.xy, 0)].y >> 28;
    for (uint k = 0; k < n; ++k) { uint g; Surf s = surf(i.xy, k, tK[uint3(i.xy, k)], g); Skin sk = skinOf(tS[uint3(i.xy, k)].y, s.p, s.n); float cd = dot(sk.cd, kLum); float3 num = 0, den = 0, numS = 0, denS = 0; for (uint j = 0; j < 3 && P.n + j < P.lamps; ++j) { Gives e = gives(theLamps[P.n + j], s.p, sk, cd); float v = inV[uint3(i.xy, k)][j]; den += e.matte; num += e.matte * v; denS += e.shine; numS += e.shine * v; } acc[uint3(i.xy, k)] += float4(num, 0); acc[uint3(i.xy, k + 4)] += float4(den, 0); acc[uint3(i.xy, k + 8)] += float4(numS, 0); acc[uint3(i.xy, k + 12)] += float4(denS, 0); }
}
// ---- one surface told lamp by lamp (probe.py): P.a.xy the pixel, P.a.z its surface
RWStructuredBuffer<float> tale;
[shader("compute")][numthreads(64, 1, 1)]
void csMTell(uint j : SV_GroupIndex) {
    uint3 q = uint3(P.a.xyz); uint2 i = q.xy; uint2 a = tK[q]; uint g; Surf s = surf(i, q.z, a, g); Skin sk = skinOf(tS[q].y, s.p, s.n); float cd = dot(sk.cd, kLum), f0 = dot(sk.f0, kLum); Know K = knows(i); about(K, i, s, sk);
    if (j < P.lamps) { Lamp L = theLamps[j]; Gives e = gives(L, s.p, sk, cd); float2 r = roughly(L, s.p, sk); float v = 0, n = 0; if (e.weight > 0) for (uint t = 0; t < 4096; ++t) { uint r0 = rnd(t, j ^ 0x55555), r1 = hash(r0 ^ 0x1234567), r2 = hash(r1 ^ 0x7654321); Pat b; b.lamp = float2(r0 >> 16, r0 & 0xffff) / 65536 * 2 - 1; b.px = float2(r1 >> 16, r1 & 0xffff) / 65536 - .5; b.more = g != 0 ? (P.moment + .5) / 8 : float((r2 & 7) + .5) / 8; float w, u; bool o = open(L, s, g, b, e.matte, w, u); if (u > 0) { n += u; if (o) v += u; } }
        tale[j * 8] = dot(e.matte, kLum) * cd; tale[j * 8 + 1] = dot(e.shine, kLum); tale[j * 8 + 2] = r.x * cd; tale[j * 8 + 3] = r.y * f0; tale[j * 8 + 4] = n > 0 ? v / n : 0; tale[j * 8 + 5] = any((K.free & bit(j)) != 0) ? arrives(K, j) : -1; tale[j * 8 + 6] = any((K.dispute & bit(j)) != 0) ? 1 : any((K.free & bit(j)) != 0) ? 2 : any((K.faint & bit(j)) != 0) ? 3 : 0; tale[j * 8 + 7] = L.z.w; }
    if (j == 0) { tale[512] = cd; tale[513] = f0; tale[514] = sk.a; tale[515] = dot(inV[q].xyz, kLum) * cd * inRef[q].x / expo(); tale[516] = dot(inS[q].xyz * sk.f0, kLum) * inRef[q].y / expo(); tale[517] = dot(K.far, kLum) * cd / expo(); tale[518] = K.fit; tale[519] = s.p.x; tale[520] = s.p.y; tale[521] = s.p.z; tale[522] = s.n.x; tale[523] = s.n.y; tale[524] = s.n.z; tale[525] = K.open_; tale[526] = dot(K.farS * sk.f0, kLum) / expo(); }
}
