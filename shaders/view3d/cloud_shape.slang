// The grids of a frame's clouds (cloud.slang), from the balls that they are made of: (1 - r^2)^2 of each, added up to no more
// than one. A dispatch for each cloud, a thread a cell, slice beside slice.
struct Ball { float3 at; float radius; };  // in cells
struct Push {
    Ball* balls;
    uint cellsX, cellsY, cellsZ, perRow;
    uint2 at;
    uint count, pad;
    DescriptorHandle<WTexture2D<float2>> grids;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

[shader("compute")]
[numthreads(8, 8, 1)]
void csCloudShape(uint3 t : SV_DispatchThreadID) {
    const uint2 slice = t.xy / uint2(g.cellsX, g.cellsY), in = t.xy % uint2(g.cellsX, g.cellsY);
    const uint z = slice.y * g.perRow + slice.x;
    if (slice.x >= g.perRow || z >= g.cellsZ) return;
    const float3 p = float3(uint3(in, z)) + 0.5;
    float thick = 0.0, away = 1e30;
    for (uint i = 0u; i < g.count; ++i) {
        const Ball b = g.balls[i];
        const float3 d = p - b.at;
        const float square = dot(d, d), left = saturate(1.0 - square / (b.radius * b.radius));
        thick += left * left, away = min(away, sqrt(square) - b.radius);
    }
    g.grids.Store(t.xy + g.at, float2(min(thick, 1.0), max(away, 0.0)));
}
