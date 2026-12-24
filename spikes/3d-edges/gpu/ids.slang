#include "scene.slang"
struct Push { Record* records; uint* vertices; uint* indices; uint draw, both, first, pad; };
[[vk::push_constant]] ConstantBuffer<Push> g;
struct Out { float4 pos : SV_Position; nointerpolation uint id : ID; };
[shader("vertex")]
Out vsId(uint v : SV_VertexID) {
    const float3 p = at3(g.vertices, g.indices[v] * 6);
    Record* d = g.records + g.draw;
    Out o;
    o.pos = d->mvp[0] * p.x + d->mvp[1] * p.y + d->mvp[2] * p.z + d->mvp[3];
    o.id = g.first + v / 3;
    return o;
}
[shader("fragment")]
uint fsId(Out i, bool front : SV_IsFrontFace) : SV_Target0 {
    if (g.both == 0 && front == (g.records[g.draw].meta.y != 0)) discard;
    return i.id;
}
