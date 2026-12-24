// The rays cases' kernels (cpp/gpu/tests/battery/rays_test.cpp): rays given one by one and what each met, a mesh bent
// into vertices a build reads, and one shadow ray a pixel from a picture's depth, which the timed rows time.
import common;

struct AskPush {
    float4* rays;  // two a ray: origin and least distance, direction and greatest
    uint* hits;    // eight a ray (Hit in rays_test.cpp)
    uint n;
    uint mask;
    DescriptorHandle<RaytracingAccelerationStructure> scene;
};
[[vk::push_constant]] ConstantBuffer<AskPush> gAsk;

// The nearest hit among all triangles, opaque or not, and beside it the triangles that are not opaque and lie before
// the nearest opaque one, counted with the sum of their primitive indices. Two queries, since a query that takes the
// nearest triangle of any kind passes over what lies behind it.
[shader("compute")]
[numthreads(64, 1, 1)]
void csAsk(uint3 id: SV_DispatchThreadID) {
    if (id.x >= gAsk.n) return;
    RayDesc r;
    const float4 a = gAsk.rays[2 * id.x], b = gAsk.rays[2 * id.x + 1];
    r.Origin = a.xyz;
    r.TMin = a.w;
    r.Direction = b.xyz;
    r.TMax = b.w;
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(gAsk.scene, RAY_FLAG_NONE, gAsk.mask, r);
    while (q.Proceed())
        if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) q.CommitNonOpaqueTriangleHit();
    uint* h = gAsk.hits + 8 * id.x;
    const bool met = q.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
    h[0] = met ? 1 : 0;
    h[1] = met ? asuint(q.CommittedRayT()) : 0;
    h[2] = met ? q.CommittedInstanceID() : 0;
    h[3] = met ? q.CommittedGeometryIndex() : 0;
    h[4] = met ? q.CommittedPrimitiveIndex() : 0;
    RayQuery<RAY_FLAG_CULL_NON_OPAQUE> solid;
    solid.TraceRayInline(gAsk.scene, RAY_FLAG_CULL_NON_OPAQUE, gAsk.mask, r);
    while (solid.Proceed()) {}
    if (solid.CommittedStatus() == COMMITTED_TRIANGLE_HIT) r.TMax = solid.CommittedRayT();
    RayQuery<RAY_FLAG_CULL_OPAQUE> glass;
    glass.TraceRayInline(gAsk.scene, RAY_FLAG_CULL_OPAQUE, gAsk.mask, r);
    uint count = 0, sum = 0;
    while (glass.Proceed())
        if (glass.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) {
            ++count;
            sum += glass.CandidatePrimitiveIndex() + 1;
        }
    h[5] = count;
    h[6] = sum;
    h[7] = 0x600Du;
}

struct BendPush {
    float* from;  // six floats a vertex: position and normal
    float* to;
    uint vertices;
    float amount;
};
[[vk::push_constant]] ConstantBuffer<BendPush> gBend;

// Each vertex turned about the x axis by an angle that grows with x.
[shader("compute")]
[numthreads(64, 1, 1)]
void csBend(uint3 id: SV_DispatchThreadID) {
    if (id.x >= gBend.vertices) return;
    float* s = gBend.from + 6 * id.x;
    float* d = gBend.to + 6 * id.x;
    const float c = cos(gBend.amount * s[0]), n = sin(gBend.amount * s[0]);
    for (uint k = 0; k < 6; k += 3) {
        d[k] = s[k];
        d[k + 1] = c * s[k + 1] - n * s[k + 2];
        d[k + 2] = n * s[k + 1] + c * s[k + 2];
    }
}

struct EyePush {
    float* depth;  // a pixel each: the distance along its ray, 0 where it meets nothing
    uint* lit;     // a pixel each
    uint2 size;
    uint seed;
    uint pad;
    DescriptorHandle<RaytracingAccelerationStructure> scene;
};
[[vk::push_constant]] ConstantBuffer<EyePush> gEye;

// The timed rows' camera: at -6 on y, looking along it, the picture's height spanning 4 at the origin's distance.
RayDesc pldEyeRay(uint2 p) {
    const float2 at = (float2(p) + 0.5 - 0.5 * float2(gEye.size)) / float(gEye.size.y) * float2(4, -4);
    RayDesc r;
    r.Origin = float3(0, -6, 0);
    r.Direction = normalize(float3(at.x, 6, at.y));
    r.TMin = 0;
    r.TMax = 1000;
    return r;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csDepth(uint3 id: SV_DispatchThreadID) {
    if (any(id.xy >= gEye.size)) return;
    RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
    q.TraceRayInline(gEye.scene, RAY_FLAG_FORCE_OPAQUE, 0xFF, pldEyeRay(id.xy));
    while (q.Proceed()) {}
    gEye.depth[id.y * gEye.size.x + id.x] = q.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? q.CommittedRayT() : 0;
}
// One ray a pixel to a point of a square lamp of its own, drawn a pixel.
[shader("compute")]
[numthreads(8, 8, 1)]
void csLit(uint3 id: SV_DispatchThreadID) {
    if (any(id.xy >= gEye.size)) return;
    const uint at = id.y * gEye.size.x + id.x;
    const float t = gEye.depth[at];
    uint lit = 2;
    if (t > 0) {
        const RayDesc e = pldEyeRay(id.xy);
        const uint u = pldMix(at, gEye.seed, 1, 0), v = pldMix(at, gEye.seed, 2, 1);
        const float3 lamp = float3(3 + float(u & 0xFFFF) / 65535.0, -4, 5 + float(v & 0xFFFF) / 65535.0);
        RayDesc r;
        r.Origin = e.Origin + e.Direction * t;
        const float3 way = lamp - r.Origin;
        r.TMin = 1e-3 * t;
        r.TMax = length(way);
        r.Direction = way / r.TMax;
        RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_FORCE_OPAQUE> q;
        q.TraceRayInline(gEye.scene, RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_FORCE_OPAQUE, 0xFF, r);
        while (q.Proceed()) {}
        lit = q.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? 0 : 1;
    }
    gEye.lit[at] = lit;
}
