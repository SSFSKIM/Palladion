// The opaque raster of a view whose surfaces a kernel shades (shade.slang): the number of the nearest triangle at each
// sample, and nothing else. The positions are tier1_geometry.slang's, which transparent surfaces are drawn with too.
#include "tier1_geometry.slang"

struct IdOut {
    float4 pos : SV_Position;
    nointerpolation uint id : ID;
};
[shader("vertex")]
IdOut vsId(uint vid : SV_VertexID) {
    const DrawRec d = gScene.draws[gScene.draw];
    const uint base = gScene.indices[vid] * 6u;
    const float3 at = float3(gScene.vertices[base], gScene.vertices[base + 1], gScene.vertices[base + 2]);
    IdOut o;
    o.pos = mulCols(d.mvp, at, 1.0);
    o.id = gScene.firstId + vid / 3u;
    return o;
}
[shader("fragment")]
uint fsId(IdOut i, bool front : SV_IsFrontFace) : SV_Target0 {
    if (culled(gScene.draw, front)) discard;
    return i.id;
}
// Of a draw that an image cuts holes into.
[shader("fragment")]
uint fsIdCut(IdOut i, bool front : SV_IsFrontFace, out uint cover : SV_Coverage) : SV_Target0 {
    cover = culled(gScene.draw, front) ? 0u : coverAt(i.id - gScene.firstId, i.pos);
    if (cover == 0u) discard;
    return i.id;
}
