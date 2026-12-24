// Opens a view's targets again in the tiles where engine.shutter wants what lies under the nearest surfaces: the pass
// clears the depth to the nearest there is, so that nothing is drawn, and here it gets the farthest and the colour the
// background's, one square a tile.
struct OpenPush {
    float4 background;
    uint2 target;   // px of the textures
    uint across;    // tiles in a row of the view
    uint pad;
    uint* tiles;
};
[[vk::push_constant]] ConstantBuffer<OpenPush> g;

float4 cornerOf(uint2 tile, uint v) {
    const uint2 corner = uint2(v == 1u || v == 2u || v == 4u ? 1u : 0u, v == 2u || v == 4u || v == 5u ? 1u : 0u);
    const float2 p = float2((tile + corner) * 16u) / float2(g.target);
    return float4(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0, 0.0, 1.0);
}

[shader("vertex")]
float4 vsOpen(uint v : SV_VertexID, uint i : SV_VulkanInstanceID) : SV_Position {
    const uint tile = g.tiles[i];
    return cornerOf(uint2(tile % g.across, tile / g.across), v);
}
[shader("fragment")]
float4 fsOpen() : SV_Target0 { return float4(g.background.rgb, 0.0); }

// The same for a raster of triangles' numbers (engine.surfaces.under.wide), whose tiles come as x | y << 16.
[shader("vertex")]
float4 vsOpenPlace(uint v : SV_VertexID, uint i : SV_VulkanInstanceID) : SV_Position {
    return cornerOf(uint2(g.tiles[i] & 0xffffu, g.tiles[i] >> 16), v);
}
[shader("fragment")]
uint fsOpenIds() : SV_Target0 { return 0u; }
