// A ray pass for the tests of cpp/render/opacity: the rays of a view's pixels through their middles, which ask of everything they go through.
#include "palladion/opacity_asks.slang"

struct Seen {
    float origin[3], perspective;  // view3d::SurfaceCamera
    float ahead[3];
    uint width;
    float across[3];
    uint height;
    float down[3], pixel;
};
struct AskPush {
    Seen* seen;
    OpacityAsks* asks;
    uint* words;
    uint moment;
    uint wave, waves;  // which of the pixels, one of so many
    uint first;        // the structure's first instance
    DescriptorHandle<RaytracingAccelerationStructure> scene;
};
[[vk::push_constant]] ConstantBuffer<AskPush> gAsk;

float3 of(float v[3]) { return float3(v[0], v[1], v[2]); }

[shader("compute")]
[numthreads(8, 8, 1)]
void csAsk(uint3 t : SV_DispatchThreadID) {
    const Seen s = *gAsk.seen;
    if (t.x >= s.width || t.y >= s.height) return;
    const uint word = t.y * s.width + t.x;
    if (word % gAsk.waves != gAsk.wave) return;
    const float3 across = of(s.across), down = of(s.down), aside = across * (float(t.x) + 0.5) + down * (float(t.y) + 0.5);
    float3 axis = normalize(cross(down, across));
    if (dot(axis, of(s.ahead)) < 0.0) axis = -axis;
    RayDesc r;
    r.Origin = of(s.origin) + (s.perspective != 0.0 ? 0.0 : aside);
    r.Direction = normalize(of(s.ahead) + (s.perspective != 0.0 ? aside : 0.0));
    r.TMin = 0.0, r.TMax = 1e6;
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(gAsk.scene, RAY_FLAG_NONE, 1u << gAsk.moment, r);
    while (q.Proceed()) {
        if (q.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE) continue;
        const uint asked = asksOpacity(gAsk.asks, q.CandidateInstanceID() + q.CandidateGeometryIndex());
        if (asked == 0u) continue;
        const float far = q.CandidateTriangleRayT();
        OpacityAsk e;
        e.word = word, e.triangle = q.CandidatePrimitiveIndex(), e.corner = q.CandidateTriangleBarycentrics(), e.instance = q.CandidateInstanceIndex() + gAsk.first;
        e.look = 0u, e.wide = length(across) * (s.perspective != 0.0 ? far * dot(r.Direction, axis) : 1.0), e.way = r.Direction, e.moment = gAsk.moment;
        askOpacity(gAsk.asks, asked, e);
    }
}
