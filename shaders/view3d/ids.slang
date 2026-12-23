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
#if PQ_IDF == 0
uint fsId(IdOut i, bool front : SV_IsFrontFace) : SV_Target0 {
    if (culled(gScene.draw, front)) discard;
    return i.id;
#else
float4 fsId(IdOut i, bool front : SV_IsFrontFace) : SV_Target0 {
    if (culled(gScene.draw, front)) discard;
#if PQ_IDF == 1
    return float4(float(i.id), 0, 0, 0);
#else
    return float4(float(i.id & 2047u), float(i.id >> 11), 0, 0);
#endif
#endif
}
