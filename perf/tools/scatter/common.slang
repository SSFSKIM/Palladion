// The scatter study: what every kernel shares. The frame, things, lamps, rays, and light that arrives at a point.
#pragma once
static const float kPi = 3.14159265;
struct Lamp { float4 at, u, v, w, E; };   // at.w: 0 rectangle (E radiance), 1 sun (E irradiance), 2 ball (E candela); u.w, v.w: half sizes, tangent of the sun's angular radius, the ball's radius
struct Obj {
    float4 color;      // w: roughness
    float4 mfp;        // mean free path by colour; w: g
    float4 look;       // x: specular at normal view, y: kind (0 plain, 1 filled with a medium, 2 thin sheet), z: picture + 1 or 0, w: the first triangle
    float4 pass;       // sheet: how much passes, by colour; w: mask of what a walk inside it can meet
    float4 inner;      // colour of what lies inside; w: index of its object + 1
    float4 pts;        // places kept: first, count, radius of reading rho, near radius r0
    float4 mean;       // mean colour; w: table of near weights
    float4 spare;
};
struct Params {
    float4 eye, rx, ry, rz;    // rx.w, ry.w: tangents of the half angles
    float4 bg, skyUp, skyDown; // bg.w: exposure
    uint2 size; uint lamps, n;
    uint seed, pass, flags, objs;
    float4 a, b;
};
ConstantBuffer<Params> P;
StructuredBuffer<Lamp> lamps;
StructuredBuffer<Obj> objs;
StructuredBuffer<float3> V, R, N;      // points now, at rest, normals now
StructuredBuffer<float2> UV;
StructuredBuffer<uint3> F;
Texture2D<float4> pictures[4];
SamplerState lin;
RaytracingAccelerationStructure tlas;

uint hash(uint x) { x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16; return x; }
struct Rng { uint s; };
Rng start(uint a, uint b, uint c) { Rng r; r.s = hash(a ^ hash(b + 0x9e3779b9u ^ hash(c + 0x7f4a7c15u))); return r; }
float next(inout Rng r) { r.s = r.s * 747796405u + 2891336453u; uint w = ((r.s >> ((r.s >> 28) + 4)) ^ r.s) * 277803737u; w = (w >> 22) ^ w; return (w >> 8) * (1.0 / 16777216.0); }
float2 next2(inout Rng r) { float a = next(r); return float2(a, next(r)); }
void basis(float3 n, out float3 t, out float3 b) { float s = n.z >= 0 ? 1.0 : -1.0, a = -1.0 / (s + n.z), c = n.x * n.y * a; t = float3(1 + s * n.x * n.x * a, s * c, -s * n.x); b = float3(c, s + n.y * n.y * a, -n.y); }
float2 disc(float2 u) { float2 o = u * 2 - 1; if (all(o == 0)) return 0; float r, f; if (abs(o.x) > abs(o.y)) { r = o.x; f = kPi / 4 * (o.y / o.x); } else { r = o.y; f = kPi / 2 - kPi / 4 * (o.x / o.y); } return r * float2(cos(f), sin(f)); }
float3 cosine(float3 n, float2 u) { float2 d = disc(u); float3 t, b; basis(n, t, b); return t * d.x + b * d.y + n * sqrt(max(1 - dot(d, d), 1e-6)); }

struct Hit { bool ok; float t; uint tri, obj; float2 bary; };
Hit nearest(float3 o, float3 d, float tmax, uint mask) {
    RayDesc r; r.Origin = o; r.Direction = d; r.TMin = 0; r.TMax = tmax; RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_FORCE_OPAQUE> q; q.TraceRayInline(tlas, RAY_FLAG_NONE, mask, r); q.Proceed(); Hit h; h.ok = q.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
    h.t = q.CommittedRayT(); h.obj = q.CommittedInstanceID(); h.tri = q.CommittedPrimitiveIndex(); h.bary = q.CommittedTriangleBarycentrics(); return h;
}
bool reaches(float3 o, float3 d, float tmax) {
    RayDesc r; r.Origin = o; r.Direction = d; r.TMin = 0; r.TMax = tmax; RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_FORCE_OPAQUE> q; q.TraceRayInline(tlas, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH, 255, r); q.Proceed(); return q.CommittedStatus() != COMMITTED_TRIANGLE_HIT;
}
struct Spot { float3 p, rest, n, g; float2 uv; };  // g: the triangle's own normal, outwards by its winding
Spot spot(uint tri, float2 b) {
    uint3 f = F[tri]; float3 w = float3(1 - b.x - b.y, b.x, b.y); Spot s; float3 a = V[f.x], c = V[f.y], d = V[f.z]; s.p = a * w.x + c * w.y + d * w.z; s.g = normalize(cross(c - a, d - a)); s.rest = R[f.x] * w.x + R[f.y] * w.y + R[f.z] * w.z; s.n = normalize(N[f.x] * w.x + N[f.y] * w.y + N[f.z] * w.z); s.uv = UV[f.x] * w.x + UV[f.y] * w.y + UV[f.z] * w.z; if (dot(s.n, s.g) < 0) s.n = -s.n; return s;
}
float lift(float3 p) { return max(max(abs(p.x), abs(p.y)), max(abs(p.z), .05)) * 6e-6; }
// Towards a point of a lamp: its light on a surface with normal n, before the shadow. area: 0 none, the lamp's point in the unit square otherwise
float3 towards(Lamp L, float3 p, float3 n, float2 u, out float3 d, out float dist) {
    if (L.at.w > 1.5) {  // a ball that shines evenly: a disc facing the point
        float3 c = L.at.xyz - p; float r2 = max(dot(c, c), L.u.w * L.u.w * 1.02), one = rsqrt(r2); float3 t, b; basis(c * one, t, b); float2 s = disc(u); d = c + (t * s.x + b * s.y) * L.u.w; dist = length(d); d /= dist; return L.E.rgb * (max(dot(n, d), 0) / r2);
    }
    if (L.at.w > .5) { float2 s = disc(u); d = normalize(-L.w.xyz + L.u.xyz * (s.x * L.u.w) + L.v.xyz * (s.y * L.v.w)); dist = 1e3; return L.E.rgb * max(dot(n, d), 0); }
    float2 s = u * 2 - 1; d = L.at.xyz + L.u.xyz * (s.x * L.u.w) + L.v.xyz * (s.y * L.v.w) - p; float r2 = dot(d, d); dist = sqrt(r2); d /= dist; return L.E.rgb * (max(dot(n, d), 0) * max(-dot(L.w.xyz, d), 0) / r2 * (4 * L.u.w * L.v.w));
}
float3 sky(float3 d) { return lerp(P.skyDown.rgb, P.skyUp.rgb, smoothstep(-.25, .6, d.z)); }
// The light on a surface, one ray a lamp and one for the sky.
float3 arrives(float3 p, float3 n, float3 g, inout Rng q) {
    float3 o = p + g * lift(p), E = 0;
    for (uint j = 0; j < P.lamps; ++j) { float3 d; float dist; float3 e = towards(lamps[j], p, n, next2(q), d, dist); if (any(e > 0) && dot(d, g) > 0 && reaches(o, d, dist * .9999)) E += e; }
    if (any(P.skyUp.rgb > 0)) { float3 d = cosine(n, next2(q)); if (dot(d, g) > 0 && reaches(o, d, 1e3)) E += sky(d) * kPi; }
    return E;
}
float3 colourAt(Obj o, float2 uv) { if (o.look.z > 0) return pictures[uint(o.look.z) - 1].SampleLevel(lin, float2(uv.x, 1 - uv.y), 0).rgb; return o.color.rgb; }
// A medium's single-scattering albedo from the colour a thick piece of it shows (van de Hulst; OpenPBR, KHR_materials_volume_scatter).
float3 albedo(float3 c, float g) { c = clamp(c, 0, .999); float3 s = 4.09712 + 4.20863 * c - sqrt(9.59217 + 41.6808 * c + 17.7126 * c * c); return (1 - s * s) / (1 - g * s * s); }
// Which side is a neighbour's: 1 the same, 0 across an edge or a thin wall.
float sameSide(float3 a, float3 b) { return smoothstep(.1, .6, dot(a, b)); }

// A walk through the thing from place p behind a surface: light enters and leaves it spread evenly over directions, nothing is mirrored back inside (the production walk). w: how much of the light at the exit counts.
struct Exit { bool ok; float3 w; uint tri; float2 bary; uint steps; };
Exit walk(uint id, Obj o, float3 p, float3 g, float3 n, float3 alpha, inout Rng q) {
    Exit e; e.ok = false; e.w = 1; e.steps = 0; float3 st = 1 / o.mfp.rgb, d = cosine(-n, next2(q)); if (dot(d, g) > 0) d -= 2 * dot(d, g) * g; float3 x = p - g * lift(p); uint mask = asuint(o.pass.w);
    for (uint k = 0; k < 4096; ++k) {
        e.steps = k + 1; float3 c = e.w / (e.w.x + e.w.y + e.w.z); float u = next(q); float s = u < c.x ? st.x : u < c.x + c.y ? st.y : st.z; float t = -log(1 - next(q)) / s, gone = 0; Hit h = nearest(x, d, t, mask); for (uint z = 0; z < 8 && h.ok && h.obj != id && h.obj + 1 != uint(o.inner.w); ++z) { x += d * (h.t + 2 * lift(x)); float past = h.t + 2 * lift(x); t = max(t - past, 0); h = nearest(x, d, t, mask); gone += past; }
        if (h.ok) {
            float3 T = exp(-st * (h.t + gone)); e.w *= T / dot(c, T); Spot y = spot(h.tri + uint(objs[h.obj].look.w), h.bary);
            if (h.obj == id) { e.ok = dot(y.g, d) > 0; e.tri = h.tri + uint(o.look.w); e.bary = h.bary; return e; }
            e.w *= o.inner.rgb; float3 f = dot(y.g, d) > 0 ? -y.g : y.g; x = y.p + f * lift(y.p); d = cosine(f, next2(q));  // a thing inside: it sends part of the light back
        } else {
            float3 T = exp(-st * (t + gone)); e.w *= alpha * st * T / dot(c, st * T); x += d * t; float z = 1 - 2 * next(q), g1 = o.mfp.w;
            if (abs(g1) > 1e-3) { float f = (1 - g1 * g1) / (1 + g1 * z); z = clamp((1 + g1 * g1 - f * f) / (2 * g1), -1, 1); float3 a, b; basis(d, a, b); float ph = 2 * kPi * next(q), r = sqrt(max(1 - z * z, 0)); d = a * (r * cos(ph)) + b * (r * sin(ph)) + d * z; }
            else { float ph = 2 * kPi * next(q), r = sqrt(max(1 - z * z, 0)); d = float3(r * cos(ph), r * sin(ph), z); }
        }
        float m = max(e.w.x, max(e.w.y, e.w.z)); if (m < .25) { float keep = max(m * 2, .02); if (next(q) >= keep) return e; e.w /= keep; }
    }
    return e;
}
// What a frame sees: surface i < pixels is the first of pixel i; others follow, listed by pixel.
struct Surf { float3 p, g, n, rest, c; float cov, px, rough; uint tri, obj; };
#ifdef SURFOUT
#define SB RWStructuredBuffer
#else
#define SB StructuredBuffer
#endif
SB<float4> sP, sN, sG, sR, sC;   // place + triangle + 1; normal + coverage; triangle's normal to the eye + object; rest + width of a pixel there; colour + roughness
SB<uint> more;                   // by pixel: first of its other surfaces << 2 | how many
Surf surf(uint i) { Surf s; float4 a = sP[i], b = sN[i], c = sG[i], d = sR[i], e = sC[i]; s.p = a.xyz; s.tri = asuint(a.w) - 1; s.n = b.xyz; s.cov = b.w; s.g = c.xyz; s.obj = asuint(c.w); s.rest = d.xyz; s.px = d.w; s.c = e.rgb; s.rough = e.w; return s; }
bool any1(uint i) { return asuint(sP[i].w) != 0; }
