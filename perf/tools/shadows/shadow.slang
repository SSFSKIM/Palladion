// How much of each lamp arrives at each of a pixel's surfaces. One kernel per way; METHOD, TAPS and the rest are defined by study.py.
#include "common.slang"
#ifndef WIDTHSTEP
#define WIDTHSTEP 3
#endif
#ifndef MAXR
#define MAXR 32.0
#endif
#ifndef RADIUS
#define RADIUS 8
#endif
#ifndef GLASSALPHA
#define GLASSALPHA 0.0
#endif
#ifndef STEP
#define STEP 0.05
#endif
#ifndef MAPSIZE
#define MAPSIZE 2048
#endif
#ifndef METHOD
#define METHOD 9
#endif
#ifndef LAMPSN
#define LAMPSN 1
#endif
#ifndef LEAST
#define LEAST 0.5
#endif
#ifndef OWN
#define OWN 16
#endif
#ifndef POINTS
#define POINTS TAPS
#endif
#ifndef PLANE
#define PLANE 0
#endif
#ifndef TAPS
#define TAPS 16
#endif
#ifndef SEARCH
#define SEARCH 0
#endif
#ifndef TURN
#define TURN 0
#endif
#ifndef MOVERS
#define MOVERS 1
#endif
#ifndef EARLY
#define EARLY 0
#endif
#ifndef GLASS
#define GLASS 0
#endif
#ifndef SAMPLES
#define SAMPLES 1
#endif
#ifndef MOVELAYERS
#define MOVELAYERS 8
#endif
#ifndef LODBIAS
#define LODBIAS 0.0
#endif
#ifndef BIAS
#define BIAS 1.5
#endif
Texture2DArray<float4> tP, tG, tN;
Texture2D<uint> tC;
Texture2D<float4> blue;
RWTexture2DArray<float4> outV, outD;
struct Pat { float2 lamp, px; float4 more; };  // a lamp point in half sizes, a place in the pixel (-.5 to .5), a moment of the shutter
StructuredBuffer<Pat> pat;

#ifndef SHARE
#define SHARE 0
#endif
#ifndef WIDE
#define WIDE 0
#endif
#ifndef KEEN  // how large a part of an edge the filter may reach over
#define KEEN 1.0
#endif
#ifndef KEENW
#define KEENW KEEN
#endif
// A pixel's share of the lamp's points: neighbours hold the others, so that any window of SHARE by SHARE pixels holds every point once.
uint share(uint2 p) {
#if SHARE == 4
    uint k = ((p.x & 1) | (p.y & 1) << 1) | ((p.x >> 1 & 1) | (p.y >> 1 & 1) << 1) << 2;
    return WIDE ? k + 16 * ((p.x >> 2 & 1) | (p.y >> 2 & 1) << 1) : k;  // the runs of 16 shares hold points of the same cells of the lamp
#elif SHARE == 2
    return (p.x & 1) | (p.y & 1) << 1;
#else
    return 0;
#endif
}
Surf surf(uint2 px, uint k) { Surf s; float4 a = tP[uint3(px, k)], b = tG[uint3(px, k)]; s.p = a.xyz; s.tri = asuint(a.w) - 1; s.g = b.xyz; s.cov = b.w; s.n = tN[uint3(px, k)].xyz; footprint(s); return s; }
bool moving(uint tri) { return G[F[tri * 3]] != 0; }
float3 carry(float3 p, uint g, uint a, uint b) {  // a surface point at moment a, where it is at moment b
    if (P.kind == 2 && g == 1) return p + float3(0, 0, rippleZ(p.xy, times[b]) - rippleZ(p.xy, times[a]));
    uint i = (a * P.groups + g) * 3, j = (b * P.groups + g) * 3; float3 d = p - float3(xf[i].w, xf[i + 1].w, xf[i + 2].w); float3 r = xf[i].xyz * d.x + xf[i + 1].xyz * d.y + xf[i + 2].xyz * d.z;
    float4 q = float4(r, 1); return float3(dot(xf[j], q), dot(xf[j + 1], q), dot(xf[j + 2], q));
}
// Whether anything of the lamp is over the surface's horizon.
bool faces(Lamp L, Surf s) {
    float3 n = s.n; if (L.at.w > 0) return dot(-L.w.xyz, n) > -max(L.u.w, L.v.w);
    float3 d = L.at.xyz - s.p; return dot(d, n) + abs(dot(L.u.xyz, n)) * L.u.w + abs(dot(L.v.xyz, n)) * L.v.w > 0 && dot(d, L.w.xyz) < 0;
}

// ---- maps
SamplerComparisonState cmp;
SamplerState pointS, linS;
Texture2DArray<float> still, movers;
Texture2D<float> stillA[5], moversA[5];  // the same maps cut into tiles of 126 texels with a border, all points of a place side by side: one page of memory serves a place
#ifndef ATLAS
#define ATLAS 0
#endif
#if ATLAS
static const uint kSide = ATLAS;  // points a side of a place's block
float4 tap(Texture2D<float> a, float2 b, uint layer, float size) {  // b: the lower corner texel of the four
    float2 t = floor((b + .5) / 126); float2 q = b - t * 126 + 2; uint l = layer % (kSide * kSide), lamp = layer / (kSide * kSide); uint2 o = uint2(t) * (kSide * 128) + uint2(l % kSide, l / kSide) * 128; float2 dim; a.GetDimensions(dim.x, dim.y);
    return a.Gather(pointS, (float2(o) + q + float2(0, lamp * dim.y / LAMPSN)) / dim);
}
#endif
Texture2DArray<float> stillM[5], moversM[5];  // the levels one by one: a gather reads the first level of what it is given
Texture2DArray<float2> glassMap;  // what a whole line of glass lets through, and the nearest glass
static const float kMap = MAPSIZE;
float arrives(Lamp L, float2 x, float z, uint layer, uint mlayer, float lod) {
    float2 uv = mapUV(L, x); if (any(uv <= 0) || any(uv >= 1)) return 1; float d = mapZ(L, z);
    float v = still.SampleCmpLevel(cmp, float3(uv, layer), d, lod);
#if MOVERS
    v *= movers.SampleCmpLevel(cmp, float3(uv, mlayer), d, lod);
#endif
#if GLASS
    float2 g = glassMap.SampleLevel(linS, float3(uv, layer), 0); v *= d > g.y ? g.x : 1;
#endif
    return v;
}
// The receiver's plane as depth over the reference plane, seen from the lamp's point a.
float2 planeSlope(Lamp L, float2 x, float z, float2 a, float3 gl) {
    float D = L.w.w, n = L.E.w, f = L.z.x;
    if (L.at.w > 0) { float k = gl.z - dot(gl.xy, a); return -gl.xy / (abs(k) < .02 ? (k < 0 ? -.02 : .02) : k) / (f - n); }
    float2 xz = a + (x - a) * z / D; float k = dot(gl, float3(xz, z)) - dot(gl.xy, a); return -gl.xy / (D * (abs(k) < .02 * z ? (k < 0 ? -.02 : .02) * z : k)) * f * n / (f - n);
}
// One tap: each of the four texels against the receiver's plane where that texel is, so flat things need no offset. x: bottom left, y: bottom right, z: top right, w: top left; 1 where light passes.
float4 four(Lamp L, float2 x, float z, float2 a, float3 gl, uint layer, uint mlayer, float lod, out float2 w, inout float near) {
    w = 0; float2 uv = mapUV(L, x); if (any(uv <= 0) || any(uv >= 1)) return 1; float d = mapZ(L, z); float size = kMap * exp2(-lod); float2 slope = planeSlope(L, x, z, a, gl);
    float2 q = uv * size - .5, b = floor(q); w = q - b; float2 st = slope * float2(2, -2) * L.fit.zw / size; float d00 = d - dot(slope, w * float2(2, -2) * L.fit.zw / size); float4 r = min(d00 + float4(st.y, st.x + st.y, st.x, 0), 1) - 2e-5;
    float3 c = float3((b + 1) / size, layer); 
#if ATLAS
    if (any(b < 0) || any(b >= size - 1)) return 1; float4 h = tap(stillA[NonUniformResourceIndex(uint(lod))], b, layer, size);
#else
    float4 h = stillM[NonUniformResourceIndex(uint(lod))].Gather(pointS, c);
#endif
#if MOVERS
#if ATLAS
    h = min(h, tap(moversA[NonUniformResourceIndex(uint(lod))], b, mlayer, size));
#else
    c.z = mlayer; h = min(h, moversM[NonUniformResourceIndex(uint(lod))].Gather(pointS, c));
#endif  // joined before the compare, so a thing may change from one map to the other
#endif
    float4 bl = select(h < r, h, 0); near = max(near, max(max(bl.x, bl.y), max(bl.z, bl.w))); return select(h < r, 0, 1);
}
float arrivesPlane(Lamp L, float2 x, float z, float2 a, float3 gl, uint layer, uint mlayer, float lod, inout float near) {
    float2 w; float4 v = four(L, x, z, a, gl, layer, mlayer, clamp(round(lod), 0, 4), w, near);
#if GLASS
    { float2 uv = mapUV(L, x); if (all(uv > 0) && all(uv < 1)) { float2 g = glassMap.SampleLevel(linS, float3(uv, layer), 0); v *= mapZ(L, z) > g.y ? g.x : 1; } }
#endif
    return lerp(lerp(v.w, v.z, w.x), lerp(v.x, v.y, w.x), w.y);
}
float nearestAt(Lamp L, float2 x, uint layer, uint mlayer, float lod) {
    float2 uv = saturate(mapUV(L, x)); float d = still.SampleLevel(pointS, float3(uv, layer), lod);
#if MOVERS
    d = min(d, movers.SampleLevel(pointS, float3(uv, mlayer), lod));
#endif
    return d;
}

[shader("compute")][numthreads(8, 8, 1)]
void csMaps(uint3 i : SV_DispatchThreadID) {
    uint n = tC[i.xy];
    for (uint k = 0; k < n; ++k) {
        Surf s = surf(i.xy, k); float4 o = 1, ew = 0; uint g = G[F[s.tri * 3]];
        for (uint j = 0; j < P.lamps; ++j) {
            Lamp L = lamps[j]; if (!faces(L, s)) { o[j] = 1; continue; }
            float3 c = toLamp(L, s.p); float D = L.w.w, texel = 2 * L.fit.z / kMap; float k1 = L.at.w > 0 ? 1 : c.z / D;  // a map's texel at the receiver
            float3 dx = float3(dot(s.dx, L.u.xyz), dot(s.dx, L.v.xyz), dot(s.dx, L.w.xyz)), dy = float3(dot(s.dy, L.u.xyz), dot(s.dy, L.v.xyz), dot(s.dy, L.w.xyz)); float3 gl = float3(dot(s.g, L.u.xyz), dot(s.g, L.v.xyz), dot(s.g, L.w.xyz)), nl = float3(dot(s.n, L.u.xyz), dot(s.n, L.v.xyz), dot(s.n, L.w.xyz));
            float foot = max(length(dx.xy), length(dy.xy)) / k1; float lod0 = max(log2(foot / texel) + LODBIAS, 0);
            float3 off = gl * (texel * k1 * BIAS * sqrt(saturate(1 - gl.z * gl.z)) + 2e-4 * abs(c.z));
#if METHOD == 0  // one map from the lamp's centre: find the blockers, then a filter as wide as they ask
            float turn = 0;
#if TURN
            turn = blue[i.xy & 63][j] * 2 * kPi;
#endif
            float2x2 R = float2x2(cos(turn), -sin(turn), sin(turn), cos(turn)); float zb = 0, nb = 0; float2 half_ = float2(L.u.w, L.v.w); float wide = spread(L, c.z, max(L.z.y, L.E.w));
            float2 x0 = mapXY(L, c + off, 0), xx = mapXY(L, c + off + dx, 0) - x0, xy = mapXY(L, c + off + dy, 0) - x0;
            // the receiver's plane, as depth over the map
            float3 e1 = L.at.w > 0 ? float3(1, 0, -gl.x / gl.z) : 0; float2 slope; { float gz = gl.z; float az = abs(gz) < .05 ? (gz < 0 ? -.05 : .05) : gz; slope = -gl.xy / az; slope = clamp(slope, -8, 8); }
            float lodS = max(log2(wide * max(half_.x, half_.y) * 2 / 4 / texel), 0);
            for (uint t = 0; t < SEARCH; ++t) {
                float2 a = mul(R, pat[t].lamp) * half_ * wide; float2 x = x0 + a; float zr = L.at.w > 0 ? c.z + dot(slope, a) : c.z + dot(slope, a * c.z / D); float d = nearestAt(L, x, j, j * MOVELAYERS + t % MOVELAYERS, min(lodS, 3)); float z = mapZinv(L, d);
                if (z < min(zr, c.z + 4 * texel) - texel * 3 && d < 1) { zb += z; nb++; }
            }
            if (nb == 0) { o[j] = 1; continue; }
            float w = spread(L, c.z, zb / nb); float v = 0; float lod = max(lod0, log2(w * max(half_.x, half_.y) * 2 / sqrt(float(TAPS)) / texel) - .5);
#if PLANE
            float nr = 0; float3 q1 = c + off;
            for (uint t = 0; t < TAPS; ++t) {
                float2 x = x0 + mul(R, pat[SEARCH + t].lamp) * half_ * w + xx * pat[SEARCH + t].px.x + xy * pat[SEARCH + t].px.y; float zr; if (L.at.w > 0) zr = q1.z + dot(slope, x - q1.xy); else { float k = dot(gl, float3(x / D, 1)), m = dot(gl, q1); zr = abs(k) < 1e-3 || m / k < 0 ? q1.z : m / k; }
                v += arrivesPlane(L, x, clamp(zr, q1.z - 2, q1.z + 2), 0, gl, j, j * MOVELAYERS + t % MOVELAYERS, min(lod, 4), nr);
            }
            o[j] = v / TAPS; continue;
#endif
            for (uint t = 0; t < TAPS; ++t) {
                float2 a = mul(R, pat[SEARCH + t].lamp) * half_ * w; float2 f = pat[SEARCH + t].px; float zr = L.at.w > 0 ? c.z + off.z + dot(slope, a) : c.z + off.z + dot(slope, a * c.z / D); zr += f.x * dx.z + f.y * dy.z;
                v += arrives(L, x0 + a + xx * f.x + xy * f.y, min(zr, c.z + off.z + length(a)), j, j * MOVELAYERS + t % MOVELAYERS, min(lod, 4));
            }
            o[j] = v / TAPS;
#else            // a map from each of the lamp's points, one tap each; the points share the pixel's area and the shutter between them
            float3 q0 = c + off; float2 half_ = float2(L.u.w, L.v.w); float lod = lod0; float num = 0, den = 0, nr = 0;
#if SEARCH
            { float zb = 0, nb = 0; for (uint t = 0; t < SEARCH; ++t) { uint u = t * TAPS / SEARCH; float d = nearestAt(L, mapXY(L, q0, pat[u].lamp), j * TAPS + u, j * TAPS + u, lod0); if (d < mapZ(L, q0.z)) { zb += mapZinv(L, d); nb++; } }
              if (nb > 0) lod = max(lod, log2(spread(L, c.z, zb / nb) * max(half_.x, half_.y) * 2 * STEP / texel)); }
#endif
#if EARLY
            { float le = clamp(ceil(max(log2(spread(L, c.z, max(L.z.y, L.E.w)) * max(half_.x, half_.y) * 2 / sqrt(float(EARLY)) / texel), lod)), 0, 4); float sum = 0, near = 0; float3 m0 = g == 0 ? 0 : s.p;
              for (uint t = 0; t < EARLY; ++t) { float3 q = q0; if (g != 0) q = toLamp(L, carry(m0, g, P.moment, 8 + t)) + off; float2 w, e = pat[t].lamp * half_; sum += dot(four(L, mapXY(L, q, pat[t].lamp), q.z, e, gl, j * TAPS + t, j * TAPS + t, le, w, near), 1); }
              if (sum == 0) { o[j] = 0; continue; } if (sum == 4 * EARLY) { o[j] = 1; continue; }
#ifdef WIDEN
              lod = max(lod, log2(spread(L, c.z, mapZinv(L, near)) * max(half_.x, half_.y) * WIDEN / texel));  // as coarse as the gap between the lamp's points, seen through the nearest blocker
#endif
            }
#endif
            for (uint t = 0; t < TAPS; ++t) {
                uint l = SHARE > 0 ? share(i.xy) * TAPS + t : t; Pat a = pat[l]; float3 q;
                if (g == 0) q = q0 + dx * a.px.x + dy * a.px.y; else { float3 m = carry(s.p + s.dx * a.px.x + s.dy * a.px.y, g, P.moment, 8 + l); q = toLamp(L, m) + off; }
                float2 e = a.lamp * half_; float w; if (L.at.w > 0) w = max(dot(nl, float3(e, -1)), 0); else { float3 d = float3(e, 0) - c; float r2 = dot(d, d); w = max(dot(nl, d), 0) * -d.z / (r2 * r2); }
                if (w > 0) { 
#if PLANE
                    num += w * arrivesPlane(L, mapXY(L, q, a.lamp), q.z, e, gl, j * POINTS + l, j * POINTS + l, lod, nr);
#else
                    num += w * arrives(L, mapXY(L, q, a.lamp), q.z, j * POINTS + l, j * POINTS + l, lod);
#endif
                    den += w; }
#ifdef TAPSHOW
                if (t == TAPSHOW) { o = float4(mapUV(L, mapXY(L, q, a.lamp)), mapZ(L, q.z), arrives(L, mapXY(L, q, a.lamp), q.z, t, t, 0)); num = o.x; den = 1; outV[uint3(i.xy, k)] = o; return; }
#endif
            }
            o[j] = den > 0 ? num / den : 1; if (nr > 0) ew[j] = spread(L, c.z, mapZinv(L, nr)) * k1 * (half_.x + half_.y);
#endif
        }
#if SHARE
        outD[uint3(i.xy, k)] = ew;
#endif
        outV[uint3(i.xy, k)] = o;
    }
}

// The surfaces read and nothing asked: what every kernel here pays before its own work.
[shader("compute")][numthreads(8, 8, 1)]
void csNothing(uint3 i : SV_DispatchThreadID) { uint n = tC[i.xy]; for (uint k = 0; k < n; ++k) { Surf s = surf(i.xy, k); outV[uint3(i.xy, k)] = float4(s.p + s.g + s.n + s.dx + s.dy, 1); } }

StructuredBuffer<uint> tileIn;
#ifndef TILED
#define TILED 0
#endif
uint2 pixelOf(uint3 i, uint3 g, uint3 l) {
#if TILED
    uint t = tileIn[g.x + P.n]; return uint2(t & 0xffff, t >> 16) * 8 + l.xy;
#else
    return i.xy;
#endif
}
RWTexture2DArray<float4> addV, addD;
// ---- rays
#ifndef FIRST
#define FIRST 0
#endif
#ifndef SKY
#define SKY 0
#endif
#ifndef SKYWIDE
#define SKYWIDE 1.0
#endif
#ifndef SKYLIFT
#define SKYLIFT 0.3
#endif
#ifndef SLICES
#define SLICES 2
#define STEPS 8
#endif
#ifndef SPLIT  // 1: the first ray of every pixel; 2: the others, where the first ones near by did not agree
#define SPLIT 0
#endif
#ifndef PATS
#define PATS 0
#endif
Texture2DArray<float4> inV, inD;
RaytracingAccelerationStructure tlas;
StructuredBuffer<float> triAlpha;
float ray(float3 o, float3 d, float far, uint mask, out float hit) {
    RayDesc r; r.Origin = o; r.Direction = d; r.TMin = 0; r.TMax = far; hit = 0;
#if GLASS
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q; q.TraceRayInline(tlas, RAY_FLAG_NONE, mask, r); float v = 1;
    while (q.Proceed()) { if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) { v *= 1 - GLASSALPHA; hit = max(hit, q.CandidateTriangleRayT()); } }  // the light left is the product over the layers, in any order
    if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) { hit = q.CommittedRayT(); return 0; } return v;
#else
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_FORCE_OPAQUE> q; q.TraceRayInline(tlas, FIRST ? RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH : RAY_FLAG_NONE, mask, r); q.Proceed();
    if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) { hit = q.CommittedRayT(); return 0; } return 1;
#endif
}
float lift(Surf s) { return 5e-4 + s.z * 1e-4; }
// The sky and the fill from one ray of the half sphere over a surface, by the cosine: x: the sky is seen; y: how far the way is free, up to the reach. hit: 0 where nothing is met.
float2 skyRay(Surf s, float3 p, float3 t, float3 b, float2 u, uint mask, out float hit) {
    float r = sqrt(u.x), f = 2 * kPi * u.y; float3 d = normalize(t * (r * cos(f)) + b * (r * sin(f)) + s.n * sqrt(1 - u.x)); float v = ray(p + s.g * lift(s), d, 1e4, mask, hit);
    return float2(v, v > 0 || hit > P.fill.w ? 1 : hit / P.fill.w * .5);
}
[shader("compute")][numthreads(8, 8, 1)]
void csSkyRays(uint3 i : SV_DispatchThreadID) {
    uint n = tC[i.xy];
    for (uint k = 0; k < n; ++k) {
        Surf s = surf(i.xy, k); float3 t, b; basis(s.n, t, b); float2 o = 0, wide = 0, nb = 0;
        for (uint q = 0; q < SAMPLES; ++q) { Pat a = pat[share(i.xy) * SAMPLES + q]; float hit; o += skyRay(s, s.p + s.dx * a.px.x + s.dy * a.px.y, t, b, a.lamp * .5 + .5, 1u << P.moment, hit); if (hit > 0) { wide += float2(1, hit < P.fill.w ? 1 : 0) * hit; nb += float2(1, hit < P.fill.w ? 1 : 0); } }
        outV[uint3(i.xy, k)] = float4(o / SAMPLES, 1, 0); outD[uint3(i.xy, k)] = float4(wide / max(nb, 1) * SKYWIDE, 0, 0);
    }
}
// The sky from maps of many directions, one a layer: each a sun of its own.
StructuredBuffer<Lamp> dirs;
[shader("compute")][numthreads(8, 8, 1)]
void csSkyMaps(uint3 i : SV_DispatchThreadID) {
    uint n = tC[i.xy];
    for (uint k = 0; k < n; ++k) {
        Surf s = surf(i.xy, k); float num = 0, den = 0;
        for (uint t = 0; t < (SHARE ? P.n / 16 : P.n); ++t) {
            uint j = SHARE ? t * 16 + (share(i.xy) & 15) * 7 % 16 : t; Lamp L = dirs[j]; float c = -dot(s.n, L.w.xyz); if (c <= 0) continue; den += c; float3 gl = float3(dot(s.g, L.u.xyz), dot(s.g, L.v.xyz), dot(s.g, L.w.xyz)); if (gl.z >= 0) continue;
            float3 q = toLamp(L, s.p + s.g * (lift(s) + L.fit.z * 2 / kMap * SKYLIFT)); float texel = 2 * L.fit.z / kMap; float lod = log2(max(max(length(s.dx), length(s.dy)) / texel, 1)); float near = 0; num += c * arrivesPlane(L, mapXY(L, q, 0), q.z, 0, gl, j, j, lod, near);
        }
#if SHARE  // what arrives and what could, apart: the filter evens out both, csRatio divides
        outV[uint3(i.xy, k)] = float4(num, den, 1, 0); outD[uint3(i.xy, k)] = 1e3; continue;
#endif
        outV[uint3(i.xy, k)] = float4(den > 0 ? num / den * (1 + s.n.z) * .5 : 0, 1, 1, 0);  // under the horizon there is ground
    }
}
[shader("compute")][numthreads(8, 8, 1)]
void csRatio(uint3 i : SV_DispatchThreadID) { uint n = tC[i.xy]; for (uint k = 0; k < n; ++k) { float4 v = inV[uint3(i.xy, k)]; outV[uint3(i.xy, k)] = float4(v.y > 0 ? v.x / v.y * (1 + tN[uint3(i.xy, k)].z) * .5 : 0, 1, 1, 0); } }
// What the picture's own depth can tell, for comparing: horizons in SLICES directions, STEPS places to each side, up to the reach.
[shader("compute")][numthreads(8, 8, 1)]
void csSkyScreen(uint3 i : SV_DispatchThreadID) {
    uint n = tC[i.xy]; float turn = blue[i.xy & 63].x, off = blue[i.xy & 63].y;
    for (uint k = 0; k < n; ++k) {
        Surf s = surf(i.xy, k); float3 v = normalize(P.eye.xyz - s.p); float o = 0; float R = P.fill.w; float rpx = min(R / (2 * P.ry.w / P.size.y * s.z), P.size.y * .5);
        for (uint a = 0; a < SLICES; ++a) {
            float f = (a + turn) / SLICES * kPi; float2 dir = float2(cos(f), sin(f)); float3 dw = P.rx.xyz * dir.x - P.ry.xyz * dir.y; float3 ax = normalize(cross(dw, v)), pd = normalize(dw - v * dot(dw, v)); float3 pn = s.n - ax * dot(s.n, ax); float pl = max(length(pn), 1e-5); float g = sign(dot(pd, pn)) * acos(clamp(dot(pn, v) / pl, -1, 1)); float2 h;
            for (int sd = 0; sd < 2; ++sd) { float sg = sd == 0 ? -1 : 1; float best = -1; for (uint t = 0; t < STEPS; ++t) { float x = (t + off) / STEPS; int2 q = int2(float2(i.xy) + .5 + dir * sg * (1 + x * x * rpx)); if (any(q < 0) || any(q >= int2(P.size)) || tC[q] == 0) continue; float3 e = tP[uint3(q, 0)].xyz - s.p; float l = length(e); if (l < 1e-5) continue; float fall = saturate(2 - 2 * l / R); best = max(best, lerp(-1, dot(e, v) / l, fall)); }
                h[sd] = sg * acos(clamp(best, -1, 1)); }
            h.x = g + max(h.x - g, -kPi / 2); h.y = g + min(h.y - g, kPi / 2);
            o += pl * .25 * ((-cos(2 * h.x - g) + cos(g) + 2 * h.x * sin(g)) + (-cos(2 * h.y - g) + cos(g) + 2 * h.y * sin(g)));
        }
        o = saturate(o / SLICES); outV[uint3(i.xy, k)] = float4(o, o, 1, 0);
    }
}
// SAMPLES rays a pixel, a surface and a lamp. outV: what arrives; outD: how wide the edge is at the receiver, in metres, by the blockers met.
[shader("compute")][numthreads(8, 8, 1)]
void csRays(uint3 id : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) {
    uint2 i = pixelOf(id, gid, lid); if (any(i >= P.size)) return;
    uint n = tC[i]; float4 b = blue[i & 63], b2 = blue[(i + uint2(23, 41)) & 63];
    for (uint k = 0; k < n; ++k) {
        Surf s = surf(i, k); uint g = G[F[s.tri * 3]]; float4 o = 1, e = 0;
        for (uint j = 0; j < P.lamps; ++j) {
            Lamp L = lamps[j]; if (!faces(L, s)) continue; float num = 0, den = 0, wide = 0, nb = 0;
            for (uint t = 0; t < (SPLIT == 1 ? 1 : SAMPLES); ++t) {
                
#if SHARE
                // the first rays of neighbours lie in different quarters of the lamp
                uint sh = share(i); Pat a = pat[sh * SAMPLES + (t ^ (sh ^ sh >> 2) & SAMPLES - 1) + P.flags * PATS]; float2 u = a.lamp * .5 + .5, f = a.px; uint m = uint(a.more.x * 8);
#else
                float2 u = frac(pat[t].lamp * .5 + .5 + b.xy + j * float2(.754878, .569840)); float2 f = frac(pat[t].px + .5 + b.zw + j * float2(.819173, .671044)) - .5; uint m = uint(frac(pat[t].more.x + b2.x + j * .618034) * 8);
#endif
                float3 p = s.p + s.dx * f.x + s.dy * f.y; if (g != 0) p = carry(p, g, P.moment, m);
                float dist, w; float3 d = towards(L, p, lampPoint(L, u), s.n, dist, w); if (w <= 0) continue;
#if SPLIT == 2
                if (t == 0) { float4 v0 = addV[uint3(i, k)], d0 = addD[uint3(i, k)]; num = w * v0[j]; den = w; float e0 = d0[j]; if (e0 > 0) { wide = e0; nb = 1; } continue; }  // the first ray has gone before
#endif
                float hit; float v = ray(p + s.g * lift(s), d, dist - .001, 1u << m, hit); num += w * v; den += w;
                if (hit > 0) { wide += L.at.w > 0 ? hit * L.u.w * 2 : max(L.u.w, L.v.w) * 2 * hit / max(dist - hit, .05); nb++; }
            }
            o[j] = den > 0 ? num / den : 1; e[j] = nb > 0 ? wide / nb : 0;
        }
#if SPLIT == 2
        addV[uint3(i, k)] = o; addD[uint3(i, k)] = e;
#else
        outV[uint3(i, k)] = o; outD[uint3(i, k)] = e;
#endif
    }
}
bool same(Surf s, uint2 q, uint j, out float w) { float3 r = tP[uint3(q, j)].xyz; w = saturate(1 - abs(dot(r - s.p, s.g)) / (length(s.dx) * 1.5 + 1e-4)) * (dot(tG[uint3(q, j)].xyz, s.g) > .9 ? 1 : 0); return w > 0; }
// The width of the edge near a pixel: the widest nearby would leak into sharp ones, the mean keeps contacts sharp.
[shader("compute")][numthreads(8, 8, 1)]
void csWidth(uint3 i : SV_DispatchThreadID) {
    uint n = tC[i.xy];
    for (uint k = 0; k < n; ++k) {
        Surf s = surf(i.xy, k); float4 a = 0, c = 0;
        for (int y = -2; y <= 2; ++y) for (int x = -2; x <= 2; ++x) { int2 q = int2(i.xy) + int2(x, y) * WIDTHSTEP; if (any(q < 0) || any(q >= int2(P.size))) continue; float w; if (tC[q] == 0 || !same(s, q, 0, w)) continue; float4 d = inD[uint3(q, 0)]; float4 h = select(d > 0, 1, 0); a += d * h; c += h; }
        outD[uint3(i.xy, k)] = a / max(c, 1);
    }
}
// One direction of a filter that follows the surface: P.pass 0 across, 1 down. RADIUS taps to each side, as far apart as the edge is wide.
[shader("compute")][numthreads(8, 8, 1)]
void csFilter(uint3 i : SV_DispatchThreadID) {
    uint n = tC[i.xy]; int2 dir = P.pass == 0 ? int2(1, 0) : int2(0, 1);
    for (uint k = 0; k < n; ++k) {
        Surf s = surf(i.xy, k); float4 v0 = inV[uint3(i.xy, k)], wd = inD[uint3(i.xy, k)]; float px = length(P.pass == 0 ? s.dx : s.dy); float4 r = clamp(wd * .5 / px, 0, MAXR); float rm = max(r.x, max(r.y, r.z)); if (rm < .5) { outV[uint3(i.xy, k)] = v0; continue; }
        float4 sum = v0, W = 1; float st = max(rm / RADIUS, 1);
        for (int t = 1; t <= RADIUS; ++t) for (int sg = -1; sg <= 1; sg += 2) {
            float x = t * st; if (x > rm + .5) break; int2 q = int2(i.xy) + dir * int(round(x)) * sg; if (any(q < 0) || any(q >= int2(P.size))) continue; uint c = tC[q];
            for (uint j = 0; j < c; ++j) { float w; if (!same(s, q, j, w)) continue; float4 g = w * exp(-1.5 * x * x / max(r * r, 1e-3)); sum += inV[uint3(q, j)] * g; W += g; break; }
        }
        outV[uint3(i.xy, k)] = sum / W;
    }
}

// What a neighbour must agree with, small: depth, and the normal with the number of surfaces.
RWTexture2DArray<uint2> outK;
Texture2DArray<uint2> tK;
uint packN(float3 n, uint c) { n /= abs(n.x) + abs(n.y) + abs(n.z); float2 e = n.z >= 0 ? n.xy : (1 - abs(n.yx)) * select(n.xy >= 0, 1, -1); uint2 u = uint2(saturate(e * .5 + .5) * 16383 + .5); return u.x | u.y << 14 | c << 28; }
float3 unpackN(uint p) { float2 e = float2(p & 16383, p >> 14 & 16383) / 16383 * 2 - 1; float3 n = float3(e, 1 - abs(e.x) - abs(e.y)); if (n.z < 0) n.xy = (1 - abs(n.yx)) * select(n.xy >= 0, 1, -1); return normalize(n); }
[shader("compute")][numthreads(8, 8, 1)]
void csKeys(uint3 i : SV_DispatchThreadID) { uint n = tC[i.xy]; for (uint k = 0; k < 4; ++k) { if (k > 0 && k >= n) break; float4 g = tG[uint3(i.xy, k)]; outK[uint3(i.xy, k)] = n == 0 ? 0 : uint2(asuint(-dot(tP[uint3(i.xy, k)].xyz - P.eye.xyz, P.rz.xyz)), packN(g.xyz, n)); } }

struct Near { float3 g; float d, tol; };  // the plane of a surface from the eye: dot(g, p - eye) = d
Near near(Surf s) { Near m; m.g = s.g; m.d = dot(s.p - P.eye.xyz, s.g); m.tol = 1 / (length(s.dx) * 1.5 + 1e-4); return m; }
// Which surface of pixel q lies on the plane: its number, or 4.
uint match(Near m, int2 q, out float w) {
    w = 0; uint2 a = tK[uint3(q, 0)]; uint n = a.y >> 28; float3 r = viewRay(float2(q) + .5);
    for (uint j = 0; j < n; ++j) { if (j > 0) a = tK[uint3(q, j)]; if (dot(unpackN(a.y), m.g) > .9) { w = saturate(1 - abs(dot(r, m.g) * asfloat(a.x) - m.d) * m.tol); if (w > 0) return j; } }
    return 4;
}

// How wide the edges are, by blocks of 4 x 4 pixels: a pixel whose own rays all passed learns it from its neighbours.
RWTexture2D<float4> outW;
Texture2D<float4> inW;
[shader("compute")][numthreads(8, 8, 1)]
void csBlockWidth(uint3 i : SV_DispatchThreadID) {
    float4 a = 0, c = 0, most = 0, least = 1; for (uint y = 0; y < 4; ++y) for (uint x = 0; x < 4; ++x) { uint2 q = i.xy * 4 + uint2(x, y); uint n = any(q >= P.size) ? 0 : tC[q]; for (uint k = 0; k < n; ++k) { float4 d = inD[uint3(q, k)]; float4 v = inV[uint3(q, k)]; most = max(most, v); least = min(least, v); float4 h = select(d > 0, 1, 0); a += d * h; c += h; } }
    outW[i.xy] = select(most - least > 2e-3, a / max(c, 1), 0);  // nothing to even out where all rays agree
}
// The tiles of 8 x 8 pixels that hold an edge, and those the pass across must also do for the pass down: everything else keeps what its own rays said.
RWStructuredBuffer<uint> tileArgs, tileOut;
[shader("compute")][numthreads(1, 1, 1)]
void csTilesZero(uint3 i : SV_DispatchThreadID) { for (uint k = 0; k < 8; ++k) tileArgs[k] = (k & 3) == 0 ? 0 : 1; }
[shader("compute")][numthreads(8, 8, 1)]
void csTiles(uint3 i : SV_DispatchThreadID) {
    uint2 tn = (P.size + 7) / 8; if (any(i.xy >= tn)) return; int2 b = int2(i.xy) * 2, lim = int2((P.size + 3) / 4) - 1; bool here = false, near = false;
    for (int y = -3; y <= 4; ++y) for (int x = -1; x <= 2; ++x) if (any(inW[clamp(b + int2(x, y), 0, lim)] > 0)) { near = true; if (y >= -1 && y <= 2) here = true; }
    uint o; uint id = i.x | i.y << 16, cap = tn.x * tn.y; if (here) { InterlockedAdd(tileArgs[0], 1, o); tileOut[o] = id; } if (near) { InterlockedAdd(tileArgs[4], 1, o); tileOut[cap + o] = id; }
}
// Where the first rays disagree, by blocks of 4 x 4 pixels: least and most in a word, four lamps.
RWTexture2D<uint> outB;
Texture2D<uint> inB;
[shader("compute")][numthreads(8, 8, 1)]
void csAgree(uint3 i : SV_DispatchThreadID) {
    float4 lo = 1, hi = 0; for (uint y = 0; y < 4; ++y) for (uint x = 0; x < 4; ++x) { uint2 q = i.xy * 4 + uint2(x, y); uint n = any(q >= P.size) ? 0 : tC[q]; for (uint k = 0; k < n; ++k) { float4 v = inV[uint3(q, k)]; lo = min(lo, v); hi = max(hi, v); } }
    uint4 a = uint4(lo < .999), b = uint4(hi > .001); outB[i.xy] = dot(a, uint4(1, 2, 4, 8)) | dot(b, uint4(1, 2, 4, 8)) << 4;  // some way was blocked, some was free
}
[shader("compute")][numthreads(8, 8, 1)]
void csTilesAgree(uint3 i : SV_DispatchThreadID) {
    uint2 tn = (P.size + 7) / 8; if (any(i.xy >= tn)) return; int2 b = int2(i.xy) * 2, lim = int2((P.size + 3) / 4) - 1; uint m = 0; for (int y = -1; y <= 2; ++y) for (int x = -1; x <= 2; ++x) m |= inB[clamp(b + int2(x, y), 0, lim)];
    if ((m & m >> 4 & 15) != 0) { uint o; InterlockedAdd(tileArgs[0], 1, o); tileOut[o] = i.x | i.y << 16; }
}
float4 widthAt(int2 p) {
    float4 wd = 0, wc = 0; int2 t = (p - 2) >> 2; for (int y = 0; y < 2; ++y) for (int x = 0; x < 2; ++x) { int2 q = clamp(t + int2(x, y), 0, (int2(P.size) + 3) / 4 - 1); float2 d = 1 - abs((float2(p) + .5) / 4 - (float2(q) + .5)); float4 v = inW[q], g = max(d.x * d.y, 1e-3) * select(v > 0, 1, 0); wd += v * g; wc += g; } return wd / max(wc, 1e-6);
}
// Where too few neighbours lie on a surface to complete the lamp's points, or the edge is too narrow to share them, the pixel asks more itself.
float4 inV0(uint2 q, uint k) { return addV[uint3(q, k)]; }
#ifndef CALM
#define CALM 0
#endif
#ifndef CALMN
#define CALMN 4
#endif
[shader("compute")][numthreads(8, 8, 1)]
void csMore(uint3 id : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) {
    uint2 i = pixelOf(id, gid, lid); if (any(i >= P.size)) return;
    float4 wd = widthAt(i); if (!any(wd > 0)) return; uint n = tK[uint3(i, 0)].y >> 28;
    for (uint k = 0; k < n; ++k) {
        Surf s = surf(i, k); Near m = near(s); float4 cover = 1, lo = inV0(i, k), hi = lo; uint seen = 1;
        for (uint ax = 0; ax < 2; ++ax) { int2 dir = ax == 0 ? int2(1, 0) : int2(0, 1); float px = length(ax == 0 ? s.dx : s.dy); float4 five = saturate(wd / px * (.5 * KEEN) - 1), three = saturate(wd / px * KEEN - .5), W = 2;
            for (int x = -2; x <= 2; ++x) { if (x == 0) continue; int2 q = int2(i) + dir * x; if (any(q < 0) || any(q >= int2(P.size))) continue; float w; uint mk = match(m, q, w); if (mk < 4) { float4 c4 = inV0(q, mk); lo = min(lo, c4); hi = max(hi, c4); seen++; W += w * (abs(x) == 1 ? three * (1 + five) : five); } } cover *= W / 8; }
        if (CALM > 0 && seen * CALMN >= CALM && all(hi - lo < 2e-3)) continue;  // so many rays agree: no edge here
        float4 v = addV[uint3(i, k)]; uint g = G[F[s.tri * 3]]; bool did = false;
#if SKY
        if (any(wd.xy > 0 && cover.xy < LEAST)) { did = true; float3 t, b; basis(s.n, t, b); float2 o = 0; for (uint q = 0; q < OWN; ++q) { Pat a = pat[q]; float hit; o += skyRay(s, s.p + s.dx * a.px.x + s.dy * a.px.y, t, b, a.lamp * .5 + .5, 1u << P.moment, hit); } v.xy = o / OWN; }
#else
        for (uint j = 0; j < P.lamps; ++j) { Lamp L = lamps[j]; if (wd[j] <= 0 || cover[j] >= LEAST || !faces(L, s)) continue; did = true;
            float num = 0, den = 0;
            for (uint t = 0; t < OWN; ++t) { Pat a = pat[t];  // the same points for every such pixel: neighbours with other points would leave a pattern of dots
                float3 p = s.p + s.dx * a.px.x + s.dy * a.px.y; uint mo = uint(a.more.x * 8); if (g != 0) p = carry(p, g, P.moment, mo); float dist, w; float3 d = towards(L, p, lampPoint(L, a.lamp * .5 + .5), s.n, dist, w); if (w <= 0) continue; float hit; num += w * ray(p + s.g * lift(s), d, dist - .001, 1u << mo, hit); den += w; }
            v[j] = den > 0 ? num / den : 1; }
#endif
        if (did) { v.w = 2; addV[uint3(i, k)] = v; }
#ifdef TELL
        else { float lo = 1; for (uint j = 0; j < P.lamps; ++j) if (wd[j] > 0) lo = min(lo, cover[j]); v.w = .9 * lo; addV[uint3(i, k)] = v; }
#endif
    }
}
// 1 2 2 2 1 across and down for shares of 4 x 4, 1 2 1 where the edge is narrow: every share weighs the same, so an even light leaves no pattern.
[shader("compute")][numthreads(8, 8, 1)]
void csGatherShares(uint3 id : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) {
    uint2 i = pixelOf(id, gid, lid); if (any(i >= P.size)) return;
    uint n = tK[uint3(i, 0)].y >> 28; int2 dir = P.pass == 0 ? int2(1, 0) : int2(0, 1); float4 wd = widthAt(i);
    if (!any(wd > 0)) { for (uint k = 0; k < n; ++k) outV[uint3(i, k)] = inV[uint3(i, k)]; return; }
    for (uint k = 0; k < n; ++k) {
        float4 v0 = inV[uint3(i, k)]; if (v0.w > 1.5) { outV[uint3(i, k)] = v0; continue; }  // it has asked for itself
        Surf s = surf(i, k); Near m = near(s); float px = length(P.pass == 0 ? s.dx : s.dy); float4 five = saturate(wd / px * (.5 * KEEN) - 1), three = saturate(wd / px * KEEN - .5);
        float4 nine = WIDE ? saturate(wd / px * (.125 * KEENW) - 1) : 0; int reach = any(nine > 0) ? 4 : 2;  // wide edges: 1 2 2 2 2 2 2 2 1, every one of 8 x 8 shares the same
        float4 sum = v0 * 2, W = 2;
        for (int x = -reach; x <= reach; ++x) { if (x == 0) continue; int2 q = int2(i) + dir * x; if (any(q < 0) || any(q >= int2(P.size))) continue; float w; uint j = match(m, q, w); if (j == 4) continue; int a = abs(x); float4 g = w * (a == 1 ? three * (1 + five) : a == 2 ? five * (1 + nine) : a == 3 ? 2 * nine : nine); sum += inV[uint3(q, j)] * g; W += g; }
        sum /= W; sum.w = 1;
#ifdef TELL
        sum.w = v0.w;
#endif
        outV[uint3(i, k)] = sum;
    }
}

// ---- the exact answer, and the light that has no lamp: many rays, added up over passes
RWTexture2DArray<float4> acc;  // layers 0 to 3: what arrives, weighted; 4 to 7: the weights
float r1(uint i, uint d, uint2 px) { return frac((float(i & 0xffff) * float[8](.8566748, .7338919, .6287067, .5385973, .4614022, .3952712, .3386187, .2900862)[d]) + float(hash(px.x * 1973u + px.y * 9277u * 131u + d * 26699u) >> 8) / 16777216.0); }
[shader("compute")][numthreads(8, 8, 1)]
void csExact(uint3 i : SV_DispatchThreadID) {
    uint n = tC[i.xy];
    for (uint k = 0; k < n; ++k) {
        Surf s = surf(i.xy, k); uint g = G[F[s.tri * 3]]; float4 o = 0, w4 = 0;
        for (uint j = 0; j < P.lamps; ++j) { Lamp L = lamps[j]; if (!faces(L, s)) continue;
            for (uint t = 0; t < P.spp; ++t) { uint id = P.pass * P.spp + t; float2 u = float2(r1(id, 0, i.xy + j * 77), r1(id, 1, i.xy + j * 77)), f = float2(r1(id, 2, i.xy), r1(id, 3, i.xy)) - .5; uint m = g != 0 ? P.moment : (id * 5u) & 7u; float3 p = s.p + s.dx * f.x + s.dy * f.y;
                float dist, w; float3 d = towards(L, p, lampPoint(L, u), s.n, dist, w); if (w <= 0) continue; float hit; o[j] += w * ray(p + s.g * lift(s), d, dist - .001, 1u << m, hit); w4[j] += w; } }
        acc[uint3(i.xy, k)] += o; acc[uint3(i.xy, k + 4)] += w4;
    }
}
[shader("compute")][numthreads(8, 8, 1)]
void csAmbient(uint3 i : SV_DispatchThreadID) {
    uint n = tC[i.xy];
    for (uint k = 0; k < n; ++k) {
        Surf s = surf(i.xy, k); float3 t, b; basis(s.n, t, b); float2 o = 0;
        for (uint q = 0; q < P.spp; ++q) { uint id = P.pass * P.spp + q; float2 u = float2(r1(id, 0, i.xy), r1(id, 1, i.xy)); float r = sqrt(u.x), f = 2 * kPi * u.y; float3 d = normalize(t * (r * cos(f)) + b * (r * sin(f)) + s.n * sqrt(1 - u.x)); float hit; float v = ray(s.p + s.g * lift(s), d, 1e4, 1u << P.moment, hit); o += float2(v, v > 0 || hit > P.fill.w ? 1 : hit / P.fill.w * .5); }
        acc[uint3(i.xy, k)] += float4(o, 0, 0); acc[uint3(i.xy, k + 4)] += float4(P.spp.xx, 1, 1);
    }
}
Texture2DArray<float4> tAcc;
[shader("compute")][numthreads(8, 8, 1)]
void csMean(uint3 i : SV_DispatchThreadID) { float4 a = tAcc[i], w = tAcc[uint3(i.xy, i.z + 4)]; outV[i] = select(w > 0, a / max(w, 1e-30), 1); }

RWTexture2D<float> outAtlas;
#if ATLAS
[shader("compute")][numthreads(8, 8, 1)]
void csAtlas(uint3 i : SV_DispatchThreadID) {  // P.n: the level; P.a.x: its texels a side
    uint2 dim; outAtlas.GetDimensions(dim.x, dim.y); uint h = dim.y / LAMPSN; uint lamp = i.y / h; uint2 p = uint2(i.x, i.y % h); uint2 t = p / (kSide * 128), r = p % (kSide * 128), l = r / 128; int2 q = int2(t * 126 + r % 128) - 1; int s = int(P.a.x); q = clamp(q, 0, s - 1);
    outAtlas[i.xy] = stillM[P.n].Load(int4(q, int(lamp * kSide * kSide + l.y * kSide + l.x), 0));
}
#endif
