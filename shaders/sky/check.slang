//! targets spirv
// The light from all round of every surface by many rays of its own, for the tests and for pictures to compare with: a
// dispatch asks 64 more of each. Which one it is, is in `edge`; the sums are in `work`, two a surface.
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
// What gets by along a way, of the sky and of a fill, each thing by the rule as it is written, and in plain numbers: nothing
// of `ask` is in it. The nearest that lets nothing through leaves the sky nothing and a fill t / 2R, R its reach; one before
// it takes its opacity's part of the sky, and of a fill that part of 1 - t / 2R; what stands past R takes nothing of a fill.
float2 gets(float3 from, float3 way) {
    const float reach = g.frame->reach;
    float far = 1e9;
#ifdef GLASS
    RayQuery<RAY_FLAG_CULL_NON_OPAQUE> solid;
#else
    RayQuery<RAY_FLAG_FORCE_OPAQUE> solid;
#endif
    solid.TraceRayInline(g.scene, RAY_FLAG_NONE, g.frame->mask, rayOf(from, way, 1e6));
    solid.Proceed();
    if (solid.CommittedStatus() == COMMITTED_TRIANGLE_HIT) far = solid.CommittedRayT();
#ifdef GLASS
    // Where an image lets nothing through it blocks as well.
    for (int turn = 0; turn < 2; ++turn) {
        RayQuery<RAY_FLAG_CULL_OPAQUE> thin;
        thin.TraceRayInline(g.scene, RAY_FLAG_NONE, g.frame->mask, rayOf(from, way, min(far, 1e6)));
        float2 light = float2(far < 1e9 ? 0.0 : 1.0, far < reach ? far / (2.0 * reach) : 1.0);
        while (thin.Proceed()) {
            if (thin.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE) continue;
            const float t = thin.CandidateTriangleRayT();
            const uint take = takes(thin.CandidateInstanceID() + thin.CandidateGeometryIndex(), thin.CandidatePrimitiveIndex(), thin.CandidateTriangleBarycentrics(), thin.CandidateObjectToWorld3x4(), t);
            if (t >= far || take == 0u) continue;
            if (turn == 0) {
                if (take >= kTakesAll) far = t;
                continue;
            }
            const float opacity = 1.0 - exp2(-float(take) / 1048576.0);
            light.x *= 1.0 - opacity;
            if (t < reach) light.y *= 1.0 - opacity * (1.0 - t / (2.0 * reach));
        }
        if (turn == 1) return light;
    }
#endif
    return float2(far < 1e9 ? 0.0 : 1.0, far < reach ? far / (2.0 * reach) : 1.0);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csExact(uint3 id : SV_DispatchThreadID) {
    const uint turn = uint(uint64_t(g.edge)), first = turn & 0xffffu, last = turn >> 16;
    if (any(id.xy >= size())) return;
    const int2 p = int2(id.xy);
    const Pixel x = pixelAt(p);
    if (first == last && x.count == 0u) setLight(p, 0.0);
    for (uint k = 0; k < x.count; ++k) {
        const Surface s = surfaceIn(x, p, k);
        float4 a = 0.0, b = 0.0;
        if (first != 0u) a = asfloat(g.work[workAt(p, s.index)]), b = asfloat(g.work[betweenAt(p, s.index)]);
        if (s.lit) {
            const Spot spot = spotOf(id.xy, s);
            const float3x3 axes = framed(spot.normal);
            for (uint n = 0; n < 64u; ++n) {
                const float4 u = many(first * 64u + n, id.xy, k);
                const float r = sqrt(u.x), t = 6.28318531 * u.y;
                const float3 way = mul(float3(r * cos(t), r * sin(t), sqrt(max(1.0 - u.x, 0.0))), axes);
                if (dot(way, spot.flat) <= 0.0) continue;  // of no way under the triangle's own plane is anything said
                const float2 aside = (u.zw - .5) * spot.wide;
                const float2 got = gets(spot.at + spot.across * aside.x + spot.down * aside.y + spot.flat * spot.off, way);
                const float3 band = bands(way.z);
                a += float4(band * got.x, got.y), b += float4(band, 1.0);
            }
        }
        g.work[workAt(p, s.index)] = asuint(a), g.work[betweenAt(p, s.index)] = asuint(b);
        if (first != last) continue;
        const float few = 1e-4;  // a light that no way above the plane goes to follows the others
        const float4 light = s.lit ? float4(openSky(s.normal.z) * saturate((a.xyz + few * (a.x + a.y + a.z)) / max(b.xyz + few * (b.x + b.y + b.z), 1e-9)), saturate(a.w / max(b.w, 1e-6))) : 0.0;
        if (s.index == kFirstSurface) setLight(p, light);
        else g.rest[s.index] = packAround(light);
    }
}
