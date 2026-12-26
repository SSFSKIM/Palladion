// A frame's tile of grain (finish_picture.slang, grainAt, reads it): noise on a grid whose cell is the film's grain, a
// thousand-and-eightieth of the picture's height, seen through a cubic spline, so its size on the screen is the same at every
// size of the picture. Three quarters of it is common to the three colours. Whole numbers make the noise, so each device's is
// the same.
struct GrainPush {
    uint* tile;
    uint seed;
    float cells;  // of the noise's grid in a pixel
    float gain;
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<GrainPush> g;

static const uint TILE = 256u;

uint3 pcg3(uint3 v) {
    v = v * 1664525u + 1013904223u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z; v.y += v.z * v.x; v.z += v.x * v.y;
    return v;
}
// The sum of a word's four bytes: a bell's shape, brought to mean 0 and variance 1.
float bell(uint w) {
    const uint pairs = (w & 0x00ff00ffu) + (w >> 8 & 0x00ff00ffu);
    return (float((pairs & 0xffffu) + (pairs >> 16)) - 510.0) * (1.0 / 147.8003);
}
float3 noiseAt(uint2 cell) {
    const uint3 h = pcg3(uint3(cell, g.seed));
    const float3 v = float3(bell(h.x), bell(h.y), bell(h.z));
    return 0.425 * (v.x + v.y + v.z) + 0.25 * v;
}
float4 spline3(float t) {
    const float u = 1.0 - t;
    return float4(u * u * u * (1.0 / 6.0), 2.0 / 3.0 - t * t * (1.0 - 0.5 * t), 2.0 / 3.0 - u * u * (1.0 - 0.5 * u), t * t * t * (1.0 / 6.0));
}
uint signed10(float v) { return uint(int(floor(clamp(v * (511.0 / 4.0), -511.0, 511.0) + 0.5))) & 0x3ffu; }

[shader("compute")]
[numthreads(8, 8, 1)]
void csGrain(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= TILE)) return;
    const float2 at = (float2(t.xy) + 0.5) * g.cells + 1.5, low = floor(at);
    const float4 wx = spline3(at.x - low.x), wy = spline3(at.y - low.y);
    const uint2 first = uint2(low) - 1u;
    float3 sum = float3(0.0);
    for (uint j = 0; j < 4u; ++j) {
        float3 row = float3(0.0);
        for (uint i = 0; i < 4u; ++i) row += wx[i] * noiseAt(first + uint2(i, j));
        sum += wy[j] * row;
    }
    sum *= g.gain;
    g.tile[t.y * TILE + t.x] = signed10(sum.x) | signed10(sum.y) << 10 | signed10(sum.z) << 20;
}
