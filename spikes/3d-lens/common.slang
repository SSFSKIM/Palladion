// What all kernels of the lens study share: the scene, the camera behind a lens, and the light at a point by paths.
struct Material { float3 base; float metal; float3 emit; float rough; };
struct Lamp { float3 at, u, v, light; };                       // a rectangle (half sides), shining along -(u x v); or, with u = 0, a sun: towards it, half its angle in v.x
struct Eye { float3 at, right, up, ahead; float tangent, focus, radius, near; };
struct Draw { uint mesh, material, flags; };
struct Pose { float4 r[3]; };
struct MeshAt { float* v; uint* i; };
struct Scene {
    Material* materials; Lamp* lamps; Eye* eyes; Draw* draws; Pose* poses; MeshAt* meshes;
    uint2 size; uint steps, nlamps, ndraws, moments;
    float3 over, horizon, ground; float exposure;
    int2 from;                                                   // where the drawn window begins in the whole picture, whose size is `size`
};
struct Push { Scene* s; uint4 a, b, c; float4 f, g; uint2 size; uint seed, step; uint* list; float2* places; float4* glints; };
[[vk::push_constant]] ConstantBuffer<Push> p;
[[vk::binding(0)]] RaytracingAccelerationStructure tlas[8];     // 0: the middle of the shutter; 1 on: eight moments each, by mask
[[vk::binding(1)]] Texture2D<float4> tex[256];
[[vk::binding(2)]] RWTexture2D<float4> img[256];
[[vk::binding(3)]] SamplerState samplers[2];                    // the nearest; linear
static const float kPi = 3.14159265358979, kFar = 1e30;

uint pcg(inout uint s) { s = s * 747796405u + 2891336453u; const uint w = ((s >> ((s >> 28) + 4u)) ^ s) * 277803737u; return (w >> 22) ^ w; }
float rnd(inout uint s) { return float(pcg(s) >> 8) / 16777216.0; }
uint seedOf(uint2 xy, uint n) { uint s = uint(int(xy.x) + p.s->from.x) + 65536u * uint(int(xy.y) + p.s->from.y); pcg(s); s ^= n * 2654435769u; pcg(s); return s; }
float2 disc(float2 u) { const float r = sqrt(u.x), a = 2.0 * kPi * u.y; return r * float2(cos(a), sin(a)); }

// ---- the camera --------------------------------------------------------------------------------------------------------------
// A place of the picture in px from its upper left; a point of the lens on the unit disc (x right, y down). The ray's parameter is
// the depth along the axis. c(z) = K R (1/z - 1/focus) px: where the lens's point `o` sees what the eye sees at q is q - o c.
struct Ray { float3 from, way; };
float2 whole(float2 px) { return px + float2(p.s->from); }        // from a place in the window
float scaleOf(Eye e) { return float(p.s->size.y) * 0.5 / e.tangent; }
float discOf(Eye e, float z) { return scaleOf(e) * e.radius * (1.0 / z - 1.0 / e.focus); }
Eye eyeAt(float t) {                                             // t: 0 to 1 of the shutter
    const float x = t * float(p.s->steps - 1u); const uint j = min(uint(x), p.s->steps - 2u); const float f = x - float(j);
    Eye a = p.s->eyes[j]; const Eye b = p.s->eyes[j + 1u];
    a.at = lerp(a.at, b.at, f), a.right = normalize(lerp(a.right, b.right, f)), a.up = normalize(lerp(a.up, b.up, f)), a.ahead = normalize(lerp(a.ahead, b.ahead, f));
    a.tangent = lerp(a.tangent, b.tangent, f), a.focus = lerp(a.focus, b.focus, f), a.radius = lerp(a.radius, b.radius, f);
    return a;
}
Ray rayOf(Eye e, float2 px, float2 lens) {
    const float2 d = (whole(px) - float2(p.s->size) * 0.5) / scaleOf(e);
    const float3 to = e.at + (e.ahead + e.right * d.x - e.up * d.y) * e.focus, from = e.at + (e.right * lens.x - e.up * lens.y) * e.radius;
    return { from, (to - from) / e.focus };
}

// ---- what a ray meets -----------------------------------------------------------------------------------------------------------
struct Hit { bool any; float t; uint draw, prim; float2 share; };
struct When { uint which, mask, step; };                         // which structure, and which of its moments; the step of its poses
When middle() { return { 0u, 0xffu, p.s->steps / 2u }; }
When momentOf(uint m) { return { 1u + m / 8u, 1u << (m % 8u), 2u * m + 1u }; }
Hit trace(When w, float3 from, float3 way, float least, float most) {
    RayDesc r; r.Origin = from, r.Direction = way, r.TMin = least, r.TMax = most;
    RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
    q.TraceRayInline(tlas[NonUniformResourceIndex(w.which)], RAY_FLAG_FORCE_OPAQUE, w.mask, r);
    while (q.Proceed()) {}
    if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return { false, most, 0u, 0u, float2(0) };
    return { true, q.CommittedRayT(), q.CommittedInstanceID(), q.CommittedPrimitiveIndex(), q.CommittedTriangleBarycentrics() };
}
bool clear(When w, float3 from, float3 way, float most) {
    RayDesc r; r.Origin = from, r.Direction = way, r.TMin = 0.0, r.TMax = most;
    RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q;
    q.TraceRayInline(tlas[NonUniformResourceIndex(w.which)], RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH, w.mask, r);
    while (q.Proceed()) {}
    return q.CommittedStatus() != COMMITTED_TRIANGLE_HIT;
}
struct Spot { float3 at, normal, flat; uint material; bool back; };       // back: the ray met the surface from inside
Spot spotOf(When w, Hit h, float3 from, float3 way) {
    const Draw d = p.s->draws[h.draw]; const MeshAt m = p.s->meshes[d.mesh]; Pose q = p.s->poses[w.step * p.s->ndraws + h.draw];
    float3 a[3], n[3];
    [ForceUnroll] for (uint k = 0; k < 3u; ++k) { float* v = m.v + 6u * m.i[3u * h.prim + k]; a[k] = float3(v[0], v[1], v[2]), n[k] = float3(v[3], v[4], v[5]); }
    const float3 s = float3(1.0 - h.share.x - h.share.y, h.share), e = cross(a[1] - a[0], a[2] - a[0]), i = n[0] * s.x + n[1] * s.y + n[2] * s.z;
    Spot o;
    o.material = d.material, o.at = from + way * h.t;
    o.flat = normalize(float3(dot(q.r[0].xyz, e), dot(q.r[1].xyz, e), dot(q.r[2].xyz, e)));
    o.normal = normalize(float3(dot(q.r[0].xyz, i), dot(q.r[1].xyz, i), dot(q.r[2].xyz, i)));
    const float3 out_ = normalize(float3(dot(q.r[0].xyz, n[0] + n[1] + n[2]), dot(q.r[1].xyz, n[0] + n[1] + n[2]), dot(q.r[2].xyz, n[0] + n[1] + n[2])));
    o.back = dot(dot(o.flat, out_) < 0.0 ? -o.flat : o.flat, way) > 0.0;
    if (dot(o.flat, way) > 0.0) o.flat = -o.flat;
    if (dot(o.normal, o.flat) < 0.0) o.normal = -o.normal;
    const float3 v = -normalize(way);                            // a corner's normal that looks away from the eye is bent back
    const float nv = dot(o.normal, v);
    if (nv < 0.02) o.normal = normalize(o.normal + v * (0.02 - nv));
    return o;
}

// ---- light, by paths -----------------------------------------------------------------------------------------------------------------
float3x3 frameOf(float3 n) { const float s = n.z >= 0.0 ? 1.0 : -1.0, a = -1.0 / (s + n.z), b = n.x * n.y * a; return float3x3(float3(1.0 + s * n.x * n.x * a, s * b, -s * n.x), float3(b, s + n.y * n.y * a, -n.y), n); }
float3 skyOf(float3 way) { const float z = normalize(way).z; return z > 0.0 ? lerp(p.s->horizon, p.s->over, z) : lerp(p.s->horizon, p.s->ground, -z); }
struct Surface { float3 n, base, f0; float metal, a; };
float schlick(float c) { const float x = saturate(1.0 - c); return x * x * x * x * x; }
float ggx(float nh, float a) { const float a2 = a * a, d = nh * nh * (a2 - 1.0) + 1.0; return a2 / (kPi * d * d); }
float g1(float nv, float a) { return 2.0 * nv / (nv + sqrt(a * a + (1.0 - a * a) * nv * nv)); }
float mirrored(Surface s, float nv) { return s.metal > 0.5 ? 1.0 : 0.25 + 0.5 * schlick(nv); }     // how often a path takes the mirrored part
float3 scattered(Surface s, float3 v, float3 l, out float chance, out float3 shiny) {                    // times the cosine; `shiny`: the mirrored part of it
    chance = 0.0, shiny = 0.0;
    const float nl = dot(s.n, l), nv = dot(s.n, v);
    if (nl <= 0.0 || nv <= 0.0) return 0.0;
    const float3 h = normalize(v + l); const float nh = saturate(dot(s.n, h)), vh = saturate(dot(v, h)), D = ggx(nh, s.a), gv = g1(nv, s.a), m = mirrored(s, nv);
    const float3 F = s.f0 + (1.0 - s.f0) * schlick(vh);
    chance = m * D * gv / (4.0 * nv) + (1.0 - m) * nl / kPi;
    shiny = F * D * gv * g1(nl, s.a) / (4.0 * nv);
    return shiny + (1.0 - F) * (1.0 - s.metal) * s.base * nl / kPi;
}
float3 along(Surface s, float3 v, inout uint seed) {
    const float3x3 f = frameOf(s.n);
    const float u0 = rnd(seed), u1 = rnd(seed), u2 = rnd(seed);
    if (u0 >= mirrored(s, dot(s.n, v))) { const float2 d = disc(float2(u1, u2)); return normalize(mul(float3(d, sqrt(max(0.0, 1.0 - dot(d, d)))), f)); }
    const float3 e = mul(f, v), k = normalize(float3(s.a * e.xy, e.z));                               // the normals that the eye sees
    const float phi = 2.0 * kPi * u1, z = (1.0 - u2) * (1.0 + k.z) - k.z, r = sqrt(saturate(1.0 - z * z));
    const float3 c = float3(r * cos(phi), r * sin(phi), z) + k, h = normalize(float3(s.a * c.xy, max(c.z, 1e-6)));
    return reflect(-v, normalize(mul(h, f)));
}
float lampChance(Lamp l, float3 from, float3 way, out float t) {                                        // the chance per angle of having picked that way; t to the lamp
    t = kFar;
    if (dot(l.u, l.u) == 0.0) { const float c = cos(l.v.x); if (dot(way, l.at) < c) return 0.0; t = 1e20; return 1.0 / (2.0 * kPi * (1.0 - c)); }
    const float3 n = cross(l.u, l.v); const float area = 4.0 * length(n);                                  // shines along -(u x v): blender's -z
    const float down = dot(way, n); if (down <= 0.0) return 0.0;                                          // it meets the side that shines
    t = dot(l.at - from, n) / down; if (t <= 0.0) { t = kFar; return 0.0; }
    const float3 q = from + way * t - l.at;
    if (abs(dot(q, l.u)) > dot(l.u, l.u) || abs(dot(q, l.v)) > dot(l.v, l.v)) { t = kFar; return 0.0; }
    return t * t / (area * (down * 4.0 / area));
}
#ifndef BOUNCES
#define BOUNCES 5
#endif
// The light that comes back along `way` from where it met `h`; `mirror`: the part of it that the surface there mirrors.
float3 lightAt(When w, Hit h, float3 from, float3 way, inout uint seed, out float3 mirror) {
    float3 sum = 0.0, by = 1.0, part = 0.0, shiny; mirror = 0.0;
    float widest = 0.0;
    way = normalize(way) ;
    for (uint b = 0; ; ++b) {
        const Spot x = spotOf(w, h, from, way);
        const Material m = p.s->materials[x.material];
        Surface s; s.n = x.normal, s.base = m.base, s.metal = m.metal, s.f0 = lerp(float3(0.04), m.base, m.metal), s.a = max(max(m.rough * m.rough, 0.002), widest);
        const float3 v = -way, off = x.at + x.flat * (1e-4 * max(1.0, length(x.at)));
        sum += by * m.emit; if (b > 0u) mirror += by * m.emit * part;
        const uint n = p.s->nlamps;
        if (n > 0u) {
            const uint k = min(uint(rnd(seed) * float(n)), n - 1u); const Lamp l = p.s->lamps[k];
            const float r0 = rnd(seed), r1 = rnd(seed); float3 to; float t;
            if (dot(l.u, l.u) == 0.0) { const float c = lerp(1.0, cos(l.v.x), r0), e = sqrt(max(0.0, 1.0 - c * c)); to = normalize(mul(float3(e * cos(2.0 * kPi * r1), e * sin(2.0 * kPi * r1), c), frameOf(l.at))); }
            else to = normalize(l.at + l.u * (2.0 * r0 - 1.0) + l.v * (2.0 * r1 - 1.0) - off);
            const float picked = lampChance(l, off, to, t) / float(n);
            float other; const float3 f = scattered(s, v, to, other, shiny);
            if (picked > 0.0 && any(f > 0.0) && dot(to, x.flat) > 0.0 && clear(w, off, to, min(t * 0.9999, 1e6))) {
                const float3 g = by * l.light / picked * (picked * picked / (picked * picked + other * other));
                sum += g * f; if (b == 0u) mirror += g * shiny; else mirror += g * f * part;
            }
        }
        const float3 to = along(s, v, seed);
        float chance; const float3 f = scattered(s, v, to, chance, shiny);
        if (chance <= 0.0 || !any(f > 0.0) || dot(to, x.flat) <= 0.0) break;
        if (b == 0u) part = shiny / max(f, 1e-9);
        by *= f / chance;
        if (b >= 2u) { const float q = min(0.95, max(by.x, max(by.y, by.z))); if (rnd(seed) >= q) break; by /= q; }
        widest = max(widest, s.metal > 0.5 ? s.a * 0.5 : (chance < 2.0 ? 0.15 : widest));                                     // after a rough thing a mirror needn't be sharp: no fireflies
        const Hit o = trace(w, off, to, 0.0, 1e6);
        for (uint k = 0; k < p.s->nlamps; ++k) {
            float t; const float picked = lampChance(p.s->lamps[k], off, to, t) / float(p.s->nlamps);
            if (picked > 0.0 && t < o.t) { const float3 g = by * p.s->lamps[k].light * (chance * chance / (chance * chance + picked * picked)); sum += g, mirror += g * part; }
        }
        if (!o.any) { sum += by * skyOf(to), mirror += by * skyOf(to) * part; break; }
        if (b + 1u >= BOUNCES) break;
        h = o, from = off, way = to;
    }
    mirror = min(mirror, 4000.0);
    return min(sum, 4000.0);
}
float3 lightAt(When w, Hit h, float3 from, float3 way, inout uint seed) { float3 mirror; return lightAt(w, h, from, way, seed, mirror); }
