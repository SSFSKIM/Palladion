// The stage (stage.md) as a kernel sees it: rays through one moment of the shutter, what they hit, and what a hit is made of.
#pragma once
#include "mirrored.slang"

struct Vertex { float3 p; uint normal, color; float2 uv; float pad; };
struct Shape { uint firstVertex, vertices, firstIndex, triangles; };
struct Body { uint node, material, flags, pad; };  // flags: 1 both sides, 2 casts, 4 unlit
struct Pose { float4 r[3]; };
struct Material {
    float3 base; float metal;
    float3 emission; float rough;
    float3 absorption; float opacity;
    float transmission, ior; uint flags; float cut;  // flags: 1 thin
    float images[5]; float uv[6]; float normalStrength;
    float coat, coatRough, spare0, spare1;
};
struct Lamp { float3 at; float kind; float3 x; float size; float3 y; float flags; float3 light; float pad0; float3 way; float pad1; };
struct Camera { float3 origin; float perspective; float3 ahead; float near; float3 across; float exposure; float3 down; float aperture; float focus; float2 shift; float pad; };
struct Sky { float4 overhead, horizon, ground, background, fill, lean; };

struct Scene {
    Vertex* vertices; uint* indices; Shape* shapes; Body* bodies;
    uint* wears; Pose* poses; Material* materials; Lamp* lamps; Camera* cameras; Sky* skies;
    float* look;  // the look's curve, 4096 steps
    uint nbodies, nlamps, moments, frames;
    uint width, height, bounces, choices;
};
// choices, by bit: what the light has (the ingredient is left out where the bit is off)
static const uint kSkyLight = 1u, kFillLight = 2u, kIndirect = 4u;

[[vk::binding(0)]] RaytracingAccelerationStructure tlas[64];

static const float kPi = 3.14159265358979;

// ---- numbers by chance -----------------------------------------------------------------------------------------------------
uint pcg(uint v) { const uint s = v * 747796405u + 2891336453u; const uint w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u; return (w >> 22u) ^ w; }
struct Rng {
    uint s;
    [mutating] uint word() { s = s * 747796405u + 2891336453u; const uint w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u; return (w >> 22u) ^ w; }
    [mutating] float one() { return float(word() >> 8) * 0x1p-24; }
    [mutating] float2 two() { const float a = one(); return float2(a, one()); }
};
Rng rngOf(uint2 px, uint a, uint b) { Rng r; r.s = pcg(px.x + pcg(px.y + pcg(a + pcg(b)))); return r; }

float luminance(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }
struct Basis {
    float3 x, y, z;
    float3 outOf(float3 l) { return x * l.x + y * l.y + z * l.z; }
    float3 into(float3 w) { return float3(dot(w, x), dot(w, y), dot(w, z)); }
};
Basis basisOf(float3 n) {
    const float s = n.z >= 0.0 ? 1.0 : -1.0, a = -1.0 / (s + n.z), b = n.x * n.y * a;
    Basis o;
    o.x = float3(1.0 + s * n.x * n.x * a, s * b, -s * n.x), o.y = float3(b, s + n.y * n.y * a, -n.y), o.z = n;
    return o;
}
float2 disc(float2 u) { const float r = sqrt(u.x), a = 2.0 * kPi * u.y; return r * float2(cos(a), sin(a)); }
float3 octahedral(uint w) {
    const float2 p = max(float2(int2(int(w << 16) >> 16, int(w) >> 16)) / 32767.0, -1.0);
    float3 n = float3(p, 1.0 - abs(p.x) - abs(p.y));
    if (n.z < 0.0) n.xy = (1.0 - abs(n.yx)) * select(n.xy >= 0.0, float2(1.0), float2(-1.0));
    return normalize(n);
}
uint toOctahedral(float3 n) {
    n /= abs(n.x) + abs(n.y) + abs(n.z);
    const float2 p = n.z >= 0.0 ? n.xy : (1.0 - abs(n.yx)) * select(n.xy >= 0.0, float2(1.0), float2(-1.0));
    const int2 q = int2(round(clamp(p, -1.0, 1.0) * 32767.0));
    return (uint(q.x) & 0xffffu) | uint(q.y) << 16;
}
float3 color10(uint c) { const float3 b = float3(uint3(c, c >> 10, c >> 20) & 1023u) / 1023.0; return b * b; }

// ---- rays ------------------------------------------------------------------------------------------------------------------
struct Hit { uint body, prim; float2 bary; float t; bool any() { return body != ~0u; } };
// The structure of a frame holds what moves once for each moment, by its mask.
Hit closest(Scene* S, uint slot, uint instant, uint moment, float3 from, float3 way, float least, float most, bool eye, inout Rng rng) {
    RayDesc r;
    r.Origin = from, r.Direction = way, r.TMin = least, r.TMax = most;
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(tlas[slot], eye ? RAY_FLAG_CULL_BACK_FACING_TRIANGLES : RAY_FLAG_NONE, 1u << moment, r);
    while (q.Proceed()) {
        const uint b = q.CandidateInstanceID();
        const uint f = S->bodies[b].flags;
        if ((f & 4u) != 0u && !eye) continue;
        const float o = S->materials[(instant / S->moments) * S->nbodies + S->bodies[b].material].opacity;
        if (o >= 1.0 || rng.one() < o) q.CommitNonOpaqueTriangleHit();
    }
    Hit h;
    h.body = ~0u, h.prim = 0u, h.bary = 0.0, h.t = most;
    if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
        h.body = q.CommittedInstanceID(), h.prim = q.CommittedPrimitiveIndex(), h.bary = q.CommittedTriangleBarycentrics(), h.t = q.CommittedRayT();
    return h;
}
// How much of what comes along a way is let through.
float open(Scene* S, uint slot, uint instant, uint moment, float3 from, float3 way, float most) {
    RayDesc r;
    r.Origin = from, r.Direction = way, r.TMin = 0.0, r.TMax = most;
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q;
    q.TraceRayInline(tlas[slot], RAY_FLAG_NONE, 1u << moment, r);
    float left = 1.0;
    while (q.Proceed()) {
        const uint b = q.CandidateInstanceID();
        const uint f = S->bodies[b].flags;
        if ((f & 6u) != 2u) continue;
        const float o = S->materials[(instant / S->moments) * S->nbodies + S->bodies[b].material].opacity;
        left *= 1.0 - o;
        if (left <= 0.0) q.CommitNonOpaqueTriangleHit();
    }
    return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? 0.0 : left;
}

float3 placed(Pose m, float3 p) { return float3(dot(m.r[0], float4(p, 1.0)), dot(m.r[1], float4(p, 1.0)), dot(m.r[2], float4(p, 1.0))); }
// The inverse transpose, but for its length.
float3 turned(Pose m, float3 n) {
    const float3 a = m.r[0].xyz, b = m.r[1].xyz, c = m.r[2].xyz, bc = cross(b, c);
    const float3 o = float3(dot(bc, n), dot(cross(c, a), n), dot(cross(a, b), n));
    return dot(a, bc) < 0.0 ? -o : o;
}

// ---- a surface: what a material returns, and light through it --------------------------------------------------------------
// A material's answer is this record and never light: it is evaluated for two directions, sampled for one, and weighed.
struct Scattering {
    float3 matte;    // what the matte part sends back, of light from all sides
    float3 f0;
    float3 bounces;  // what multiplies the mirrored part for the bounces after the first
    float3 mirrored; // what the mirrored part sends back of light from all sides
    float width;     // GGX's alpha
    float nv;
    float gloss;     // the chance that a direction is asked of the mirrored part
};
struct Surface {
    float3 at, n, g, v;  // point; shading normal and true normal on the viewer's side; to the viewer
    float3 emitted;
    Scattering s;
    uint body;
    bool unlit;
    float3 base;
    float clear, ior;    // over 0: light goes through, bent; its share
    float3 absorbs;      // of the light inside, by unit of length
    bool within;         // met from inside
};
float2 offsetSlack(float3 p) { return max(max(abs(p.x), abs(p.y)), abs(p.z)) * float2(6e-7, 0.0) + float2(2e-5, 0.0); }
float3 leaving(Surface s, float3 way) { return s.at + s.g * (dot(way, s.g) >= 0.0 ? 1.0 : -1.0) * offsetSlack(s.at).x; }

Scattering scatteringOf(float3 base, float metal, float rough, float ior, float nv) {
    Scattering s;
    s.width = max(rough * rough, 0.002), s.nv = nv;
    s.f0 = lerp(float3(((ior - 1.0) / (ior + 1.0)) * ((ior - 1.0) / (ior + 1.0))), base, metal);
    const MirrorShares m = mirrorShares(nv, s.width);
    s.bounces = manyBounces(m, s.f0);
    const float3 once = mirroredOnce(m, s.f0);
    s.mirrored = once * s.bounces;
    s.matte = base * (1.0 - metal) * (1.0 - once);
    const float a = luminance(s.mirrored), b = luminance(s.matte);
    s.gloss = a + b > 0.0 ? clamp(a / (a + b), 0.05, b > 0.0 ? 0.95 : 1.0) : 1.0;
    return s;
}
// `wide`: how far a lobe that the light went through before blurs what is seen here (in GGX's alpha): this one's is widened by it.
Surface surfaceOf(Scene* S, uint instant, uint body, uint prim, float2 bary, float3 v, float wide = 0.0) {
    const Body b = S->bodies[body];
    const Shape sh = S->shapes[S->wears[instant * S->nbodies + body]];
    const Pose m = S->poses[instant * S->nbodies + body];
    uint* i = S->indices + sh.firstIndex + 3u * prim;
    const Vertex c0 = S->vertices[sh.firstVertex + i[0]], c1 = S->vertices[sh.firstVertex + i[1]], c2 = S->vertices[sh.firstVertex + i[2]];
    const float3 w = float3(1.0 - bary.x - bary.y, bary);
    Surface o;
    o.body = body;
    o.v = v;
    o.at = placed(m, c0.p * w.x + c1.p * w.y + c2.p * w.z);
    o.g = normalize(turned(m, cross(c1.p - c0.p, c2.p - c0.p)));
    o.n = normalize(turned(m, octahedral(c0.normal) * w.x + octahedral(c1.normal) * w.y + octahedral(c2.normal) * w.z));
    o.within = dot(o.g, v) < 0.0;
    if (o.within) o.g = -o.g, o.n = -o.n;
    const Material x = S->materials[(instant / S->moments) * S->nbodies + b.material];
    float3 base = x.base;
    if (c0.color != ~0u) base *= color10(c0.color) * w.x + color10(c1.color) * w.y + color10(c2.color) * w.z;
    base = saturate(base);
    o.base = base;
    o.emitted = x.emission;
    o.clear = x.transmission, o.ior = x.ior, o.absorbs = x.absorption;
    o.unlit = (b.flags & 4u) != 0u;
    o.s = scatteringOf(base, x.metal, wide > 0.0 ? sqrt(min(sqrt(pow(x.rough, 4.0) + wide * wide), 1.0)) : x.rough, x.ior, max(dot(o.n, v), 1e-4));
    return o;
}
float ggxD(float nh, float a) { const float a2 = a * a, d = nh * nh * (a2 - 1.0) + 1.0; return a2 / (kPi * d * d); }
float smithV(float nv, float nl, float a) {
    const float a2 = a * a;
    return 0.5 / max(nl * sqrt(nv * nv * (1.0 - a2) + a2) + nv * sqrt(nl * nl * (1.0 - a2) + a2), 1e-7);
}
struct Answer { float3 matte, mirrored; float density; float3 all() { return matte + mirrored; } };  // times the cosine
// Evaluated and weighed.
Answer answerOf(Surface p, float3 l) {
    Answer o;
    o.matte = o.mirrored = 0.0, o.density = 0.0;
    const float nl = dot(p.n, l);
    if (nl <= 0.0) return o;
    const float3 h = normalize(p.v + l);
    const float nh = saturate(dot(p.n, h)), vh = saturate(dot(p.v, h)), a = p.s.width, a2 = a * a, nv = p.s.nv;
    const float d = ggxD(nh, a);
    const float3 F = p.s.f0 + (1.0 - p.s.f0) * pow(1.0 - vh, 5.0);
    o.mirrored = F * (d * smithV(nv, nl, a) * nl) * p.s.bounces;
    o.matte = p.s.matte * (nl / kPi);
    const float visible = 2.0 * nv / (nv + sqrt(a2 + (1.0 - a2) * nv * nv));  // G1
    const float mirrorDensity = visible * d / (4.0 * nv);
    o.density = lerp(nl / kPi, mirrorDensity, p.s.gloss);
    return o;
}
// Sampled: a direction, of which `which` says the part that was asked.
float3 directionFrom(Surface p, float which, float2 u) {
    const Basis b = basisOf(p.n);
    if (which >= p.s.gloss) { const float2 d = disc(u); return b.outOf(float3(d, sqrt(max(1.0 - dot(d, d), 0.0)))); }
    float3 v = b.into(p.v);
    v.z = max(v.z, 1e-4);
    const float a = p.s.width;
    const float3 vh = normalize(float3(a * v.xy, v.z));  // Dupuy and Benyoub 2023: a cap of the sphere
    const float phi = 2.0 * kPi * u.x, z = mad(1.0 - u.y, 1.0 + vh.z, -vh.z), s = sqrt(saturate(1.0 - z * z));
    const float3 hh = float3(s * cos(phi), s * sin(phi), z) + vh;
    const float3 h = normalize(float3(a * hh.xy, max(hh.z, 0.0)));
    return b.outOf(reflect(-v, h));
}

// Clear things: the light goes on along one way, mirrored or bent, by chance of how much of it does which. No lamp is asked there: a ray that goes on may meet one.
struct Onward { float3 way, through; bool inside; };
float mirroredShare(float c, float eta) {          // exact, unpolarized; c: the cosine on the side the light comes from, eta: that side's index over the other's
    const float s2 = eta * eta * (1.0 - c * c);
    if (s2 >= 1.0) return 1.0;
    const float t = sqrt(1.0 - s2), a = (eta * c - t) / (eta * c + t), b = (c - eta * t) / (c + eta * t);
    return 0.5 * (a * a + b * b);
}
Onward onward(Surface p, float2 u, float which) {
    Surface m = p;
    m.s.gloss = 1.0;
    const float3 back = directionFrom(m, 0.0, u), h = normalize(back + p.v);
    const float c = saturate(dot(p.v, h)), eta = p.within ? p.ior : 1.0 / p.ior;
    Onward o;
    o.through = 1.0, o.inside = p.within;
    if (which < mirroredShare(c, eta)) { o.way = dot(back, p.g) > 0.0 ? back : normalize(back - p.g * (dot(back, p.g) - 1e-4)); return o; }
    o.way = normalize(h * (eta * c - sqrt(max(1.0 - eta * eta * (1.0 - c * c), 0.0))) - p.v * eta);
    if (dot(o.way, p.g) >= 0.0) o.way = normalize(o.way - p.g * (dot(o.way, p.g) + 1e-4));
    o.through = p.base, o.inside = !p.within;
    return o;
}

// ---- lamps ------------------------------------------------------------------------------------------------------------------
float3 skyFrom(Sky s, float3 d) { return d.z < 0.0 ? s.ground.rgb : lerp(s.horizon.rgb, s.overhead.rgb, d.z); }
struct Towards { float3 way; float reach; float3 light; float density; };  // light per direction, density by direction
float sunSpread(Lamp l) { const float s = sin(max(l.size, 1e-3) * 0.5); return kPi * s * s; }  // the cosine-weighted disc
Towards towardsLamp(Lamp l, float3 at, float2 u) {
    Towards o;
    if (l.kind == 0.0) {
        const float r = sin(max(l.size, 1e-3) * 0.5);
        const float2 d = disc(u) * r;
        const Basis b = basisOf(l.at);
        o.way = b.outOf(float3(d, sqrt(1.0 - dot(d, d)))), o.reach = 1e30;
        const float c = dot(o.way, l.at);
        o.density = c / (kPi * r * r), o.light = l.light / (kPi * r * r);
        return o;
    }
    const float3 to = l.at + l.x * (2.0 * u.x - 1.0) + l.y * (2.0 * u.y - 1.0) - at;
    const float d2 = dot(to, to), d = sqrt(d2);
    o.way = to / d, o.reach = d;
    const float c = -dot(o.way, l.way);
    const bool shines = c > 0.0 || (uint(l.flags) & 1u) != 0u;
    o.density = d2 / (max(abs(c), 1e-6) * l.size), o.light = shines ? l.light : 0.0;
    return o;
}
// The lamp's light along a way that chance chose, with the density by which towardsLamp would have.
bool meetsLamp(Lamp l, float3 at, float3 way, out Towards o) {
    o = {};
    o.way = way;
    if (l.kind == 0.0) {
        const float r = sin(max(l.size, 1e-3) * 0.5), c = dot(way, l.at);
        if (c <= 0.0 || 1.0 - c * c > r * r) return false;
        o.reach = 1e30, o.density = c / (kPi * r * r), o.light = l.light / (kPi * r * r);
        return true;
    }
    const float c = -dot(way, l.way);
    if (c == 0.0 || (c < 0.0 && (uint(l.flags) & 1u) == 0u)) return false;
    const float t = -dot(l.at - at, l.way) / c;
    if (t <= 0.0) return false;
    const float3 q = at + way * t - l.at;
    if (abs(dot(q, l.x)) > dot(l.x, l.x) || abs(dot(q, l.y)) > dot(l.y, l.y)) return false;
    o.reach = t, o.density = t * t / (abs(c) * l.size), o.light = l.light;
    return true;
}
// How a lamp is chosen: by about what it would bring to this point if nothing stood in its way.
float promise(Lamp l, Surface p) {
    if (l.kind == 0.0) return luminance(l.light) * max(dot(p.n, l.at), 0.05);
    const float3 to = l.at - p.at;
    const float d2 = max(dot(to, to), 0.25 * l.size), d = sqrt(d2);
    const float c = (uint(l.flags) & 1u) != 0u ? abs(dot(to, l.way)) / d : max(-dot(to, l.way) / d, 0.05);
    return luminance(l.light) * l.size * c * max(dot(p.n, to) / d + 0.2, 0.05) / d2;
}
