// Draws the runs of opaque tiles that sort_cards.slang found into the raster of triangle numbers, each by its card's one
// number. The push block is raster.slang's: `vertices` has the runs, `glyphs` the cards' records.
#include "tier1_geometry.slang"
#include "card_picture.slang"

struct TileOut {
    float4 pos : SV_Position;
    nointerpolation uint id : ID;
};
[shader("vertex")]
TileOut vsTiles(uint vid : SV_VulkanVertexID, uint instance : SV_VulkanInstanceID) {
    const uint2 run = ((uint2*)gScene.vertices)[instance];
    const uint2 corner = uint2(vid == 1u || vid == 2u || vid == 4u ? 1u : 0u, vid == 2u || vid == 4u || vid == 5u ? 1u : 0u);
    float2 cell = float2(uint2(run.y & 0xffffu, run.y >> 16) + corner * uint2(run.x & 0xffffu, 1u)) * float(LAYER_TILE);
    // Its neighbours' corners lie on its sides, not at its own corners, and may be rounded to the other side of a sample.
    // What is opaque is so for some cells beyond itself.
    cell += (float2(corner) * 2.0 - 1.0) / 32.0;
    const CardPicture c = ((CardPicture*)gScene.glyphs)[run.x >> 16];
    TileOut o;
    o.pos = mulCols(gScene.draws[c.draw].mvp, float3(cell * c.plane.xy + c.plane.zw, 0.0), 1.0);
    o.id = c.id;
    return o;
}
[shader("fragment")]
uint fsTileId(TileOut i) : SV_Target0 { return i.id; }
