// The opaque raster of a view whose surfaces a kernel shades (shade.slang): the number of the nearest triangle at each
// sample, and nothing else. The positions are tier1_geometry.slang's, which transparent surfaces are drawn with too.
#include "tier1_geometry.slang"

struct IdOut {
    float4 pos : SV_Position;
    nointerpolation uint id : ID;
    nointerpolation uint faces : FACES;  // the draw << 2 | whether its back faces are left out << 1 | its front faces
};
[shader("vertex")]
IdOut vsId(uint vid : SV_VertexID) {
    const RasterCorner corner = rasterCorner(vid);
    IdOut o;
    o.id = corner.triangle + 1u;
    o.pos = kNowhere;
    o.faces = 0u;
    if (corner.at == nullptr) return o;
    const DrawRec d = gScene.draws[corner.draw];
    o.pos = mulCols(d.mvp, float3(corner.at[0], corner.at[1], corner.at[2]), 1.0);
    o.faces = corner.draw << 2 | ((d.meta.x & kFlagDoubleSided) != 0u ? 0u : d.meta.y != 0u ? 1u : 2u);
    return o;
}
[shader("fragment")]
uint fsId(IdOut i, bool front : SV_IsFrontFace) : SV_Target0 {
    if ((i.faces & (front ? 1u : 2u)) != 0u) discard;
#ifdef VIEW_UNDER
    if (gScene.nearest.Load(int3(int2(i.pos.xy), 0)).y == (i.faces >> 2) + 1u) discard;
#endif
    return i.id;
}
// Of a draw that an image cuts holes into.
struct IdCut {
    uint id : SV_Target0;
    uint cover : SV_Coverage;
};
[shader("fragment")]
IdCut fsIdCut(IdOut i, bool front : SV_IsFrontFace) {
    IdCut o;
    o.id = i.id;
    o.cover = (i.faces & (front ? 1u : 2u)) != 0u ? 0u : coverAt(i.faces >> 2, i.id - 1u, i.pos);
    if (o.cover == 0u) discard;
#ifdef VIEW_UNDER
    if (gScene.nearest.Load(int3(int2(i.pos.xy), 0)).y == (i.faces >> 2) + 1u) discard;
#endif
    return o;
}
