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

[shader("vertex")]
float4 vsOpen(uint v : SV_VertexID, uint i : SV_VulkanInstanceID) : SV_Position {
    const uint tile = g.tiles[i];
    const uint2 corner = uint2(v == 1u || v == 2u || v == 4u ? 1u : 0u, v == 2u || v == 4u || v == 5u ? 1u : 0u);
    const float2 p = float2((uint2(tile % g.across, tile / g.across) + corner) * 16u) / float2(g.target);
    return float4(p.x * 2.0 - 1.0, 1.0 - p.y * 2.0, 0.0, 1.0);
}
[shader("fragment")]
float4 fsOpen() : SV_Target0 { return float4(g.background.rgb, 0.0); }
