// graph-check's defined arm (C12 N3, Component::defined_by; cpp/graph/check/kinds.cpp's register_lifetime): a product of
// 16x16 tiles whose pixels are stored only where the tile's record says so, and the reader that tests the record. Every
// value is a multiple of 1/256 below 1, so the sums are exact and the CPU gives the same words.
import testops;

float q8(uint h) { return float(h & 255u) * (1.0 / 256.0); }

// g.ink: a record a tile, {0xffffffff, first pixel, 0, 0} where the tile is stored and zeros where it is empty, and the
// 256 pixels of the stored tiles alone. The tiles are stored in reverse order: no reader finds one but by its record.
struct InkPush {
    uint4* tiles;
    float4* pixels;
    uint count;  // tiles
    uint seed;
};
[[vk::push_constant]] ConstantBuffer<InkPush> gInk;

[shader("compute")]
[numthreads(64, 1, 1)]
void csInk(uint3 t : SV_DispatchThreadID) {
    const uint tile = t.x / 256u, k = t.x % 256u;
    if (tile >= gInk.count) return;
    const bool stored = (gMix(tile, gInk.seed, 0x71E5u, 0u) & 7u) == 0u;
    const uint first = (gInk.count - 1u - tile) * 256u;
    if (k == 0u) gInk.tiles[tile] = stored ? uint4(0xffffffffu, first, 0u, 0u) : uint4(0u);
    if (!stored) return;
    const uint h = gMix(t.x, gInk.seed, 0x1Bu, 0u);
    gInk.pixels[first + k] = float4(q8(h), q8(h >> 8), q8(h >> 16), q8(h >> 24));
}

// g.inked and g.inked.false: input + ink, the ink of an empty tile nothing. With `careless` the reader takes every tile
// for stored, at the place the producer would have put it.
struct InkedPush {
    uint4* tiles;
    float4* pixels;
    uint2 extent;
    uint count;
    uint careless;
    DescriptorHandle<Texture2D<float4>> input;
    DescriptorHandle<RWTexture2D<float4>> output;
};
[[vk::push_constant]] ConstantBuffer<InkedPush> gInked;

[shader("compute")]
[numthreads(8, 8, 1)]
void csInked(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gInked.extent)) return;
    const uint tile = t.y / 16u * ((gInked.extent.x + 15u) / 16u) + t.x / 16u;
    uint4 record = gInked.tiles[tile];
    if (gInked.careless != 0u) record = uint4(0xffffffffu, (gInked.count - 1u - tile) * 256u, 0u, 0u);
    float4 v = gInked.input.Load(int3(int2(t.xy), 0));
    if (record.x != 0u) v += gInked.pixels[record.y + t.y % 16u * 16u + t.x % 16u];
    gInked.output[t.xy] = v;
}
