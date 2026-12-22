// Drawing the maps: one instance a layer, each layer a point of a lamp, all layers in one pass.
#include "common.slang"
struct Pat { float2 lamp, px; float4 more; };
StructuredBuffer<Pat> pat;
struct VO { float4 pos : SV_Position; uint layer : SV_RenderTargetArrayIndex; };
// P.n points a lamp; P.flags 1: all from the lamp's centre, a moment each; 2: a moment each, its own
[shader("vertex")] VO vsMap(uint v : SV_VertexID, uint inst : SV_InstanceID) {
    uint j = inst / P.n, t = inst % P.n; Lamp L = lamps[j]; float2 s = (P.flags & 1) != 0 ? 0 : pat[t].lamp; uint m = (P.flags & 1) != 0 ? t : 8 + t;
    float3 q = toLamp(L, place(v, m)); float2 a = s * float2(L.u.w, L.v.w); float D = L.w.w, n = L.E.w, f = L.z.x; VO o; o.layer = inst;
    if (L.at.w > 0) { float2 x = q.xy + a * (q.z - D); o.pos = float4((x - L.fit.xy) / L.fit.zw, (q.z - n) / (f - n), 1); }
    else { float2 x = q.xy * D + a * (q.z - D); o.pos = float4((x - L.fit.xy * q.z) / L.fit.zw, f * (q.z - n) / (f - n), q.z); }
    return o;
}
[shader("fragment")] void fsMap() {}
[shader("fragment")] float2 fsGlass(VO i) : SV_Target0 { return float2(1 - P.a.x, i.pos.z); }

RWStructuredBuffer<float3> outPos;  // the moving vertices at a moment, for the ray structure
StructuredBuffer<uint> moveV;
[shader("compute")][numthreads(64, 1, 1)] void csPlace(uint3 i : SV_DispatchThreadID) { if (i.x < P.n) outPos[P.pass + i.x] = place(moveV[i.x], P.moment); }
