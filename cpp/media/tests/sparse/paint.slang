// Procedural final-colour fixture, not a second compositor. Opaque rectangles
// over a fixed background. The strip has no full-frame input.
struct Paint {
    uint* ids;
    uint width;
    uint height;
    uint columns;
    uint edit;
    DescriptorHandle<WTexture2D<float4>> target;
};
[[vk::push_constant]] ConstantBuffer<Paint> p;

uint3 rgb(uint x, uint y, uint tile) {
    if (p.edit != 0 && tile == 31) return uint3(7, 19, 37); // erase to background
    if (x < 2 && y < 2) {
        if (y == 0) return x == 0 ? uint3(45,116,103) : uint3(166,147,28);
        return x == 0 ? uint3(165,180,171) : uint3(19,220,122);
    }
    if (x == 2 && y == 0) return uint3(9,198,149);
    uint seed = (x + 8191u * y + 937u * p.edit) * 2654435761u;
    return uint3(seed, seed >> 8, seed >> 16) & 255u;
}

[shader("compute")]
[numthreads(8,8,1)]
void materialize(uint3 t : SV_DispatchThreadID) {
    if (t.x >= p.width || t.y >= p.height) return;
    uint x = t.x, y = t.y;
    uint tile = y / 4 * p.columns + x / 64;
    if (p.edit != 0) {
        tile = p.ids[y / 4];
        x += (tile % p.columns) * 64;
        y = (tile / p.columns) * 4 + y % 4;
    }
    p.target.Store(t.xy, float4(float3(rgb(x, y, tile)) / 255.0, 1.0));
}
