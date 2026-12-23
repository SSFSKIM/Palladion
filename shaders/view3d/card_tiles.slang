// Draws the runs of tiles that sort_cards.slang found: opaque ones into the raster of triangle numbers, by the card's one
// number, the others as one entry a pixel. The push block is raster.slang's: `vertices` has the runs, `glyphs` the cards'
// records, and `draw` is zero, or the list's length where runs are read from its end.
#include "tier1_geometry.slang"
#include "tier1_depth.slang"
#include "card_picture.slang"

struct TileOut {
    float4 pos : SV_Position;
    nointerpolation uint card : CARD;
    nointerpolation uint id : ID;
};
[shader("vertex")]
TileOut vsTiles(uint vid : SV_VulkanVertexID, uint instance : SV_VulkanInstanceID) {
    const bool opaque = gScene.draw == 0u;
    const uint2 run = ((uint2*)gScene.vertices)[opaque ? instance : gScene.draw - 1u - instance];
    const uint2 corner = uint2(vid == 1u || vid == 2u || vid == 4u ? 1u : 0u, vid == 2u || vid == 4u || vid == 5u ? 1u : 0u);
    float2 cell = float2(uint2(run.y & 0xffffu, run.y >> 16) + corner * uint2(run.x & 0xffffu, 1u)) * float(LAYER_TILE);
    // Its neighbours' corners lie on its sides, not at its own corners, and may be rounded to the other side of a sample.
    // What is opaque is so for some cells beyond itself, and what is drawn twice there is of one colour.
    if (opaque) cell += (float2(corner) * 2.0 - 1.0) / 32.0;
    const CardPicture c = ((CardPicture*)gScene.glyphs)[run.x >> 16];
    TileOut o;
    o.pos = mulCols(gScene.draws[c.draw].mvp, float3(cell * c.plane.xy + c.plane.zw, 0.0), 1.0);
    o.card = run.x >> 16;
    o.id = c.id;
    return o;
}

#ifndef VIEW_COUNT_LINKS
[shader("fragment")]
uint fsTileId(TileOut i) : SV_Target0 { return i.id; }
#else
#include "tier1_abuf.slang"
[shader("fragment")]
void fsTileEntry(TileOut i, uint coverage : SV_Coverage) {
    const uint trial = gScene.doubleSided;
    if (trial == 1u) return;
    const int2 p = int2(i.pos.xy);
    const uint draw = ((CardPicture*)gScene.glyphs)[i.card].draw;
    const DrawRec q = gScene.draws[gScene.draws[draw].meta.w];  // the card's depth plane
    const float3 z = cardPlaneDepth(q.mvp[0], q.mvp[1], q.mvp[2], q.mvp[3], p);
    DepthPlane dp;
    dp.at = float3(float2(p) + 0.5, z.x);
    dp.slope = z.yz;
    const uint m = buildMask(p, draw, coverage, dp);
    if (m == 0u || trial == 2u) return;
    const float4 c = cardPicture(gScene.shaded, i.card, uint2(p));
    if (((f2h(c.r) | f2h(c.g) | f2h(c.b) | f2h(c.a)) & 0x7fffu) == 0u) return;
    if (trial == 3u && c.a > 2.0) return;
    if (trial == 3u && c.a > -1.0) return;
    buildWrite(p, draw << 16, c, dp, m);
}
#endif
