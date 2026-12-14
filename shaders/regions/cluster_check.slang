// Same indexed mesh for the original draw and each of its surviving runs.
#include "mesh.slang"
struct ClusterPush {
    float* vertices;
    uint* indices;
    float4 clip[4];
    uint firstIndex;
    uint firstPrimitive;
    uint drawID;
    uint mapOffset;
};
[[vk::push_constant]] ConstantBuffer<ClusterPush> gDraw;

struct Vertex {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
    nointerpolation uint id : DRAWIDX;
};

[shader("vertex")]
Vertex vsCluster(uint vid : SV_VertexID) {
    uint original = gDraw.firstIndex + vid;
    if (gDraw.mapOffset != 0u) original = originalIndex(gDraw.indices, gDraw.mapOffset, vid);
    uint at = 3u * gDraw.indices[original];
    float3 p = float3(gDraw.vertices[at], gDraw.vertices[at + 1u], gDraw.vertices[at + 2u]);
    Vertex o;
    o.position = gDraw.clip[0] * p.x + gDraw.clip[1] * p.y + gDraw.clip[2] * p.z + gDraw.clip[3];
    o.uv = p.xy / float2(128.0, 32.0);
    // Each triangle's three vertices agree, including when clipped. This fixture has 8192 triangles per draw.
    o.id = (gDraw.drawID << 16u) | (gDraw.mapOffset == 0u ? gDraw.firstPrimitive + vid / 3u : original / 3u);
    return o;
}

struct Targets {
    float4 colour : SV_Target0;
    uint id : SV_Target1;
};

[shader("fragment")]
Targets fsCluster(Vertex i) {
    Targets o;
    o.colour = float4(i.uv, 0.5, 1.0);
    o.id = i.id;
    return o;
}
