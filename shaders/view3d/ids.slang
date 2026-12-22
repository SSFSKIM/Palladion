#include "tier1_scene.slang"
struct Out { float4 pos : SV_Position; nointerpolation uint id : ID; };
[shader("vertex")]
Out vsId(uint vid : SV_VertexID) {
    const uint base = gScene.indices[vid] * 6u;
    DrawRec d = gScene.draws[gScene.draw];
    Out o;
    o.pos = d.mvp[0] * gScene.vertices[base] + d.mvp[1] * gScene.vertices[base + 1] + d.mvp[2] * gScene.vertices[base + 2] + d.mvp[3];
    o.id = (gScene.draw + 1u) << uint(uint64_t(gScene.heads)) | vid / 3u;
    return o;
}
[shader("fragment")]
uint fsId(Out i, bool front : SV_IsFrontFace) : SV_Target0 {
    if (culled(gScene.draw, front)) discard;
    return i.id;
}
