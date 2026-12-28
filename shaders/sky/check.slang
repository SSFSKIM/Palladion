// The light from all round of every surface by many rays of its own, for the tests and for pictures to compare with: a
// pass asks 64 more of each, and for its Opens 64 of its own, evenly over the half sphere. Which one it is, is in `edge`;
// the sums are in `work`, four a surface.
#include "around.slang"
float4 many(uint n, uint2 px, uint k) {  // evenly over four dimensions, set aside anew in each surface
    uint h = px.x * 0x9e3779b1u ^ px.y * 0x85ebca77u ^ k * 0xc2b2ae3du;
    float4 aside;
    [ForceUnroll] for (uint i = 0; i < 4; ++i) {
        h ^= h >> 15, h *= 0x2c1b3c6du, h ^= h >> 12, h *= 0x297a2d39u, h ^= h >> 15;
        aside[i] = float(h >> 8) / 16777216.0;
    }
    const uint4 step = uint4(0xdb4f0b91u, 0xbbe05633u, 0xa0f2ec75u, 0x89e18285u);  // of the sequence R4
    return frac(aside + float4((step * (n + 1u)) >> 8) / 16777216.0);
}
// What gets by along a way, of the sky and of a fill, by the rule as it is written and in plain numbers: nothing of `ask` is
// in it. A thing leaves t / 2R of a fill where it stands t off, within .7 of the reach R, all of it past 16/13 of that, and
// between them as much as a straight line does. What of each
// thing is seen from the surface, past those before it and as far as it is opaque itself, comes with what it leaves.
#ifdef GLASS
// The part that all before `end` let through; and the nearest at which an image lets nothing through.
float seenAt(uint mask, float3 from, float3 way, float end, inout float blocks) {
    float seen = 1.0;
    RayQuery<RAY_FLAG_CULL_OPAQUE> q;
    q.TraceRayInline(g.scene, RAY_FLAG_NONE, mask, rayOf(from, way, end));
    while (q.Proceed()) {
        if (q.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE || q.CandidateTriangleRayT() >= end) continue;
        const uint take = takes(q.CandidateInstanceID() + q.CandidateGeometryIndex(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics(), q.CandidateObjectRayOrigin() + q.CandidateTriangleRayT() * q.CandidateObjectRayDirection(), q.CandidateObjectToWorld3x4(), q.CandidateTriangleRayT());
        if (take >= kTakesAll) blocks = min(blocks, q.CandidateTriangleRayT());
        else seen *= exp2(-float(take) / 1048576.0);
    }
    return seen;
}
#endif
float loses(float t, float reach) { return t < .7 * reach ? 1.0 - t / (2.0 * reach) : max(.65 * (16.0 / 13.0 * reach - t) / ((16.0 / 13.0 - .7) * reach), 0.0); }
float2 gets(uint mask, float3 from, float3 way) {
    const float reach = g.frame->reach;
    float far = 1e9;
#ifdef GLASS
    RayQuery<RAY_FLAG_CULL_NON_OPAQUE> solid;
#else
    RayQuery<RAY_FLAG_FORCE_OPAQUE> solid;
#endif
    solid.TraceRayInline(g.scene, RAY_FLAG_NONE, mask, rayOf(from, way, 1e6));
    solid.Proceed();
    if (solid.CommittedStatus() == COMMITTED_TRIANGLE_HIT) far = solid.CommittedRayT();
    float seen = 1.0, lost = 0.0;
#ifdef GLASS
    seenAt(mask, from, way, min(far, 1e6), far);
    float none = 1e9;
    seen = seenAt(mask, from, way, min(far, 1e6), none);
    RayQuery<RAY_FLAG_CULL_OPAQUE> thin;
    thin.TraceRayInline(g.scene, RAY_FLAG_NONE, mask, rayOf(from, way, min(far, 1.25 * reach)));
    while (thin.Proceed()) {
        if (thin.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE) continue;
        const float t = thin.CandidateTriangleRayT();
        const uint take = takes(thin.CandidateInstanceID() + thin.CandidateGeometryIndex(), thin.CandidatePrimitiveIndex(), thin.CandidateTriangleBarycentrics(), thin.CandidateObjectRayOrigin() + t * thin.CandidateObjectRayDirection(), thin.CandidateObjectToWorld3x4(), t);
        if (t < min(far, 1.25 * reach) && take != 0u) lost += seenAt(mask, from, way, t, none) * (1.0 - exp2(-float(take) / 1048576.0)) * loses(t, reach);
    }
#endif
    lost += seen * loses(far, reach);
    return float2(far < 1e9 ? 0.0 : seen, 1.0 - lost);
}
// Which moment such a ray is of, of all the shutter's where that is asked for.
uint momentOf(uint n, uint2 px, uint k) {
    uint h = (px.x * 0x85ebca77u ^ px.y * 0xc2b2ae3du ^ k * 0x9e3779b1u) * 0x2c1b3c6du;
    return (h ^ h >> 15) + n * 0x9e3779b9u >> 29;
}
struct Leaving { float3x3 axes; Spot spot; uint mask; };
Leaving leaving(Spot s, uint mover, uint moment) {
    Leaving o = { openFrame(s.normal), s, g.frame->mask };
    if ((g.frame->flags & kOverShutter) == 0u) return o;
    o.mask = mover == kShapes ? momentIn(g.frame->mask, moment) : 1u << moment;
    if (mover != 0u && mover != kShapes) o.spot = spotThen(s, mover, moment), o.axes = openFrame(o.spot.normal);
    return o;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csExact(uint3 id : SV_DispatchThreadID) {
    const uint turn = uint(uint64_t(g.edge)), first = turn & 0xffffu, last = turn >> 16;
    const uint2 px = uint2(id.x, id.y + uint(uint64_t(g.edge) >> 32));  // from the row where this dispatch begins
    if (any(px >= size())) return;
    const int2 p = int2(px);
    const Pixel x = pixelAt(p);
    if (first == last && x.count == 0u) setLight(p, 0.0);
    for (uint k = 0; k < x.count; ++k) {
        const Surface s = surfaceIn(x, p, k);
        float4 a = 0.0, b = 0.0;
        Opens opens = (Opens)0;
        const uint at = workAt(p, s.index), then = betweenAt(p, s.index);
        if (first != 0u) a = asfloat(g.work[at]), b = asfloat(g.work[then]), opens.a = asfloat(g.work[besides() + at]), opens.b = asfloat(g.work[besides() + then]);
        if (s.lit) {
            const Spot spot = spotOf(px, s);
            const uint mover = (g.frame->flags & kOverShutter) != 0u ? moverOf(drawOf(s)) : 0u;
            for (uint n = 0; n < 64u; ++n) {
                const float4 u = many(first * 64u + n, px, k);
                const Leaving its = leaving(spot, mover, momentOf(first * 64u + n, px, k));
                const float r = sqrt(u.x), t = 6.28318531 * u.y;
                const float3 way = mul(float3(r * cos(t), r * sin(t), sqrt(max(1.0 - u.x, 0.0))), its.axes);
                if (dot(way, its.spot.flat) <= 0.0) continue;  // of no way under the triangle's own plane is anything said
                const float2 got = gets(its.mask, its.spot.start(u.zw - .5), way);
                const float3 band = bands(way.z);
                a += float4(band * got.x, got.y), b += float4(band, 1.0);
            }
            for (uint n = 0; n < 64u; ++n) {
                const float4 u = many(first * 64u + n, px, k + 8u);
                const Leaving its = leaving(spot, mover, momentOf(first * 64u + n, px, k + 8u));
                const float r = sqrt(1.0 - u.x * u.x), t = 6.28318531 * u.y;
                const float3 about = float3(r * cos(t), r * sin(t), u.x), way = mul(about, its.axes);
                float open = (a.x + a.y + a.z) / max(b.x + b.y + b.z, 1.0);  // under the plane as elsewhere
                if (dot(way, its.spot.flat) > 0.0) open = gets(its.mask, its.spot.start(u.zw - .5), way).x;
                opens = plus(opens, opensAlong(about), 6.28318531 * open);
            }
        }
        g.work[at] = asuint(a), g.work[then] = asuint(b), g.work[besides() + at] = asuint(opens.a), g.work[besides() + then] = asuint(opens.b);
        if (first != last) continue;
        const float few = 1e-4;  // a light that no way above the plane goes to follows the others
        const float4 light = s.lit ? float4(openSky(s.normal.z) * saturate((a.xyz + few * (a.x + a.y + a.z)) / max(b.xyz + few * (b.x + b.y + b.z), 1e-9)), saturate(a.w / max(b.w, 1e-6))) : 0.0;
        setProduct(p, s.index, light, times(opens, 1.0 / float((last + 1u) * 64u)));
    }
}
