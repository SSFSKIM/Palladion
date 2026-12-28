// Rays asked of a frame's scene one by one, for the tests and the timings of cpp/render/rays.
struct AskPush {
    float4* rays;   // three a ray: origin and least distance; direction and greatest; its mask, as bits, in x
    float* alphas;  // one a draw
    uint* hits;     // four a ray: the nearest opaque hit's instance and one, or 0, with its geometry in the upper 16 bits;
                    // its distance; how many triangles that are not opaque lie before it; the share of light they let through
    uint n;
    uint pad;
    DescriptorHandle<RaytracingAccelerationStructure> scene;
};
[[vk::push_constant]] ConstantBuffer<AskPush> gAsk;

[shader("compute")]
[numthreads(64, 1, 1)]
void csAsk(uint3 id: SV_DispatchThreadID) {
    if (id.x >= gAsk.n) return;
    const float4 a = gAsk.rays[3 * id.x], b = gAsk.rays[3 * id.x + 1];
    const uint mask = asuint(gAsk.rays[3 * id.x + 2].x);
    RayDesc r;
    r.Origin = a.xyz;
    r.TMin = a.w;
    r.Direction = b.xyz;
    r.TMax = b.w;
    RayQuery<RAY_FLAG_CULL_NON_OPAQUE> solid;
    solid.TraceRayInline(gAsk.scene, RAY_FLAG_CULL_NON_OPAQUE, mask, r);
    while (solid.Proceed()) {}
    uint* h = gAsk.hits + 4 * id.x;
    const bool met = solid.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
    if (met) r.TMax = solid.CommittedRayT();
    h[0] = met ? solid.CommittedInstanceID() + 1 | solid.CommittedGeometryIndex() << 16 : 0;
    h[1] = met ? asuint(r.TMax) : 0;
    RayQuery<RAY_FLAG_CULL_OPAQUE> glass;
    glass.TraceRayInline(gAsk.scene, RAY_FLAG_CULL_OPAQUE, mask, r);
    uint count = 0;
    float through = 1;
    while (glass.Proceed())
        if (glass.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) {
            ++count;
            through *= 1 - gAsk.alphas[glass.CandidateInstanceID() + glass.CandidateGeometryIndex()];
        }
    h[2] = count;
    h[3] = asuint(through);
}

struct ShadowPush {
    float4 corner, across, down;  // a picture's rays towards a plane: the first pixel's point there and a pixel's steps
    float4 eye, light;            // the point rays leave from; the direction of the light
    uint* out;
    uint width, height;
    DescriptorHandle<RaytracingAccelerationStructure> scene;
};
[[vk::push_constant]] ConstantBuffer<ShadowPush> gShadow;

// A ray from the eye and one from what it met towards the light, a pixel, at moments that turn from pixel to pixel.
[shader("compute")]
[numthreads(8, 8, 1)]
void csShadow(uint3 id: SV_DispatchThreadID) {
    if (id.x >= gShadow.width || id.y >= gShadow.height) return;
    const uint mask = 1u << ((id.x * 5 + id.y * 3) & 7);
    RayDesc r;
    r.Origin = gShadow.eye.xyz;
    r.TMin = 0.01;
    r.Direction = normalize(gShadow.corner.xyz + id.x * gShadow.across.xyz + id.y * gShadow.down.xyz - r.Origin);
    r.TMax = 1e6;
    uint seen = 0;
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(gShadow.scene, RAY_FLAG_NONE, mask, r);
    while (q.Proceed())
        if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) q.CommitNonOpaqueTriangleHit();
    if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT) {
        seen = 1;
        r.Origin += r.Direction * (q.CommittedRayT() * 0.9999);
        r.Direction = gShadow.light.xyz;
        RayQuery<RAY_FLAG_NONE> s;
        s.TraceRayInline(gShadow.scene, RAY_FLAG_NONE, mask, r);
        while (s.Proceed())
            if (s.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) s.CommitNonOpaqueTriangleHit();
        if (s.CommittedStatus() == COMMITTED_TRIANGLE_HIT) seen = 2;
    }
    gShadow.out[id.y * gShadow.width + id.x] = seen;
}
