// The grids of a frame's clouds (cloud.slang), from the balls that they are made of. A dispatch for each cloud, a thread a
// cell, slice beside slice.
struct Ball { float3 at; float radius; };  // in cells
struct Push {
    Ball* balls;
    uint cellsX, cellsY, cellsZ, perRow;
    uint2 at;
    uint count;
    float blend;  // over how many cells the surfaces of balls that meet run into each other; 0: a cloud of soft balls
    float floor;  // and where all of them end below
    uint pad;
    DescriptorHandle<WTexture2D<float4>> grids;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

float2 made(float3 p) {
    float sum = 0.0, away = 1e30;
    [loop] for (uint i = 0u; i < g.count; ++i) {
        const Ball b = g.balls[i];
        const float3 d = p - b.at;
        const float square = dot(d, d), out = sqrt(square) - b.radius, left = saturate(1.0 - square / (b.radius * b.radius));
        sum += g.blend > 0.0 ? (out < 3.0 * g.blend ? exp(-out / g.blend) : 0.0) : left * left;
        away = min(away, out);
    }
    if (g.blend == 0.0) return float2(min(sum, 1.0), max(away, 0.0));
    const float under = min(g.blend * log(max(sum, 1e-20)), p.z - g.floor);
    return float2(max(under, -1.0), max(away - 1.2 * g.blend, 0.0));
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csCloudShape(uint3 t : SV_DispatchThreadID) {
    const uint2 slice = t.xy / uint2(g.cellsX, g.cellsY), in = t.xy % uint2(g.cellsX, g.cellsY);
    const uint z = slice.y * g.perRow + slice.x;
    if (slice.x >= g.perRow || z >= g.cellsZ) return;
    g.grids.Store(t.xy + g.at, float4(made(float3(uint3(in, z)) + 0.5), made(float3(uint3(in, min(z + 1u, g.cellsZ - 1u))) + 0.5)));
}
