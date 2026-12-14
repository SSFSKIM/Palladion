#include "mesh.slang"
struct Push {
    float* positions;
    uint* indices;
    uint* blocks;
    uint first;
    uint draw;
    float4 clip[4];
};
[[vk::push_constant]] ConstantBuffer<Push> p;
struct Vertex {
    float4 pos : SV_Position;
    float3 color : TEXCOORD0;
    nointerpolation uint id : DRAWIDX;
};

Vertex fetch(uint original) {
    uint a = p.indices[original] * 3u;
    float3 v = float3(p.positions[a],p.positions[a+1u],p.positions[a+2u]);
    Vertex o;
    o.pos = p.clip[0]*v.x + p.clip[1]*v.y + p.clip[2]*v.z + p.clip[3];
    o.color = saturate(v * .1 + .5);
    o.id = (p.draw << 24u) | (original/3u);
    return o;
}
[shader("vertex")]
Vertex vsDirect(uint i : SV_VertexID) { return fetch(p.first+i); }
[shader("vertex")]
Vertex vsPacked(uint i : SV_VertexID) { return fetch(originalIndex(p.blocks,p.first,i)); }
struct Out { float4 color : SV_Target0; uint id : SV_Target1; };
[shader("fragment")]
Out fsMesh(Vertex v) { Out o; o.color=float4(v.color,1.0); o.id=v.id; return o; }
