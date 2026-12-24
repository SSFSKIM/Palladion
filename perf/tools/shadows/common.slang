// What every kernel of the study shares: the frame, the lamps, the moving geometry, the picture's surfaces.
#pragma once
#ifdef APPLE  // Metal has no such mark, and needs none
#define NonUniformResourceIndex(x) (x)
#endif
struct Lamp {               // sun: at = 0, half = tangent of its angular radius, E = illuminance; rectangle: half sizes, E = radiance
    float4 at;              // w: 1 for a sun
    float4 u, v, w;         // w points away from the lamp; u.w, v.w: half sizes; w.w: D, the distance of the reference plane
    float4 fit;             // the maps' window on the reference plane: centre x, y, half x, y
    float4 E;               // w: near
    float4 z;               // x: far, y: the blockers' nearest z over the shot, z: farthest
    // A local lamp (many.slang), at.w 2: a ball of radius u.w = v.w, E its candela along w. fit: the cone's outer cosine and 1 / (inner - outer), 0 for none;
    // w.w: what its full level is over its level now, for the choice of rays (0: 1);
    // the distance where it has faded to nothing (0: never); how far before its middle a ray to it ends, so that its own shade does not count. A local rectangle, at.w -1, has the last two as well. z.w: the level, for what glows with the lamp.
};
float rimOf(Lamp L, float c) { float q = saturate((c - L.fit.x) * L.fit.y); return L.fit.y > 0 ? q * q : 1; }  // c: the cosine between the axis and the way to the point
struct Params {
    float4 eye, rx, ry, rz; // camera; rx.w, ry.w: tangents of the half angles
    float4 bg, sky, fill;   // bg.w: exposure, fill.w: reach
    float4 look;            // power, saturation
    uint2 size; uint kind, lamps;
    uint n, spp, pass, moments;
    uint groups, frame, moment, flags;
    float4 a, b;            // a pass's own
};
struct Mat { float4 color, em, x; };  // color.w metal; em.w roughness; x: unlit, ripple, floor of the maths scene
ConstantBuffer<Params> P;
StructuredBuffer<Lamp> lamps;
#ifndef LAMPSET  // 1: at most 64 lamps in a constant buffer, which is quicker to read again and again
#define LAMPSET 0
#endif
#if LAMPSET
struct LampSet { Lamp v[64]; }; ConstantBuffer<LampSet> lampSet;
#define theLamps lampSet.v
#else
#define theLamps lamps
#endif
StructuredBuffer<float3> V, N;
StructuredBuffer<uint> G, F, M;
StructuredBuffer<float4> xf;     // moment x group x 3 rows
StructuredBuffer<float> times;   // by moment
StructuredBuffer<Mat> mats;
static const float kPi = 3.14159265;

float rippleZ(float2 p, float t) { float r = dot(p, p); return .75 * exp(-r / 4) * cos(3 * sqrt(r + .25) - 2.4 * t); }
float3 rippleN(float2 p, float t) { float r = dot(p, p), s = sqrt(r + .25), e = .75 * exp(-r / 4), a = 3 * s - 2.4 * t; float d = -.25 * e * cos(a) - e * sin(a) * 1.5 / s; return normalize(float3(-2 * d * p, 1)); }
float3 place(uint v, uint m) {
    uint g = G[v]; float3 p = V[v]; if (g == 0) return p;
    if (P.kind == 2 && g == 1) return float3(p.xy, rippleZ(p.xy, times[m]));
    uint k = (m * P.groups + g) * 3; float4 q = float4(p, 1); return float3(dot(xf[k], q), dot(xf[k + 1], q), dot(xf[k + 2], q));
}
float3 placeN(uint v, uint m) {
    uint g = G[v]; float3 n = N[v]; if (g == 0) return n;
    if (P.kind == 2 && g == 1) return rippleN(V[v].xy, times[m]);
    uint k = (m * P.groups + g) * 3; return float3(dot(xf[k].xyz, n), dot(xf[k + 1].xyz, n), dot(xf[k + 2].xyz, n));
}
float3 toLamp(Lamp L, float3 p) { float3 q = p - L.at.xyz; return float3(dot(q, L.u.xyz), dot(q, L.v.xyz), dot(q, L.w.xyz)); }
// The place in the maps of a point given in the lamp's frame, seen from the lamp's point s (in half sizes): all points of a lamp share one grid on the reference plane.
float2 mapXY(Lamp L, float3 q, float2 s) { float2 a = s * float2(L.u.w, L.v.w); float D = L.w.w; return L.at.w > 0 ? q.xy + a * (q.z - D) : q.xy * (D / q.z) + a * (1 - D / q.z); }
float mapZ(Lamp L, float z) { float n = L.E.w, f = L.z.x; return L.at.w > 0 ? (z - n) / (f - n) : f * (z - n) / (z * (f - n)); }
float mapZinv(Lamp L, float d) { float n = L.E.w, f = L.z.x; return L.at.w > 0 ? n + d * (f - n) : f * n / (f - d * (f - n)); }
float2 mapUV(Lamp L, float2 x) { return float2(.5, -.5) * (x - L.fit.xy) / L.fit.zw + .5; }
// How far the edge of a blocker at depth zb spreads on the reference plane for a receiver at z, per half size of the lamp.
float spread(Lamp L, float z, float zb) { return L.at.w > 0 ? max(z - zb, 0) : max(z - zb, 0) * L.w.w / (z * zb); }

uint hash(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x; }
void basis(float3 n, out float3 t, out float3 b) { float s = n.z >= 0 ? 1.0 : -1.0, a = -1.0 / (s + n.z), c = n.x * n.y * a; t = float3(1 + s * n.x * n.x * a, s * c, -s * n.x); b = float3(c, s + n.y * n.y * a, -n.y); }
float2 disc(float2 u) { float2 o = u * 2 - 1; if (all(o == 0)) return 0; float r, f; if (abs(o.x) > abs(o.y)) { r = o.x; f = kPi / 4 * (o.y / o.x); } else { r = o.y; f = kPi / 2 - kPi / 4 * (o.x / o.y); } return r * float2(cos(f), sin(f)); }
// A lamp's point from the unit square, in half sizes.
float2 lampPoint(Lamp L, float2 u) { return L.at.w != 0 ? disc(u) : u * 2 - 1; }
// Towards that point from p: direction, distance, and the weight of its light on a surface with normal n.
float3 towards(Lamp L, float3 p, float2 s, float3 n, out float dist, out float w) {
    if (L.at.w > 1.5) {
        float3 c = L.at.xyz - p; float r2 = max(dot(c, c), L.u.w * L.u.w * 1.02), one = rsqrt(r2); float3 t, b; basis(c * one, t, b); float3 d = c + (t * s.x + b * s.y) * L.u.w; dist = length(d); d /= dist;
        w = max(dot(n, d), 0) * rimOf(L, -dot(L.w.xyz, c * one)) / r2; dist = max(dist - L.fit.w, 0); return d;
    }
    if (L.at.w > 0) { float3 d = normalize(-L.w.xyz + L.u.xyz * (s.x * L.u.w) + L.v.xyz * (s.y * L.v.w)); dist = 1e4; w = max(dot(n, d), 0); return d; }
    float3 d = L.at.xyz + L.u.xyz * (s.x * L.u.w) + L.v.xyz * (s.y * L.v.w) - p; float r2 = dot(d, d); dist = sqrt(r2); d /= dist; w = max(dot(n, d), 0) * max(-dot(L.w.xyz, d), 0) / r2; if (L.at.w < 0) dist -= L.fit.w; return d;
}
float3 viewRay(float2 px) { float2 u = px / float2(P.size) * 2 - 1; return P.rx.xyz * u.x * P.rx.w - P.ry.xyz * u.y * P.ry.w - P.rz.xyz; }

// The picture's surfaces: up to four a pixel. pos: place and triangle + 1; geo: the triangle's normal towards the eye and coverage; shn: shading normal and the pixel's depth.
struct Surf { float3 p, g, n; float cov, z; uint tri; float3 dx, dy; };
// The pixel's two sides on the surface's plane.
void footprint(inout Surf s) {
    float3 r = s.p - P.eye.xyz; float z = -dot(r, P.rz.xyz); float3 ax = P.rx.xyz * (2 * P.rx.w / P.size.x * z), ay = P.ry.xyz * (-2 * P.ry.w / P.size.y * z);
    float c = dot(r, s.g); float lim = .06 * length(r); c = min(c, -lim);  // at grazing angles the pixel's strip on the surface has no end: 1 / .06 is the longest
    s.dx = ax - r * (dot(ax, s.g) / c); s.dy = ay - r * (dot(ay, s.g) / c); s.z = z;
}
