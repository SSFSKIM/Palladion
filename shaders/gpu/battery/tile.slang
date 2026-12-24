//! mutation-safe
//! metal tile.metal
//! metal-entry fragment fsTileAdd gTile
//! metal-entry tile tkTileFold gTile
// The battery's tile kernels (cpp/gpu/tests/battery/tile_test.cpp): what a Render pass with a tile stage does, seen from
// memory. Two RGBA32Uint targets at 4 samples stay in tile memory; fsTileAdd counts and mixes into the sample it draws
// over, in the order of the draws; tkTileFold reads every sample of the pass and writes a pixel's four words. Every
// index is the pixel's own, bounded by the pushed extent.
struct TilePush {
    uint* dst;            // tkTileFold: a pixel's words {fragments, mixes, values, samples}, row after row;
                          // csTileDepth: a word a pixel
    uint* notes;          // where fsTileAdd also writes its value, to device memory: for each value's last two bits,
                          // a word a sample; tkTileFold compares; null: neither
    uint width, height;   // the target's extent
    uint value;           // what fsTileAdd mixes in
    float z;              // the vertices' depth
    DescriptorHandle<Texture2D<float>> depth;  // csTileDepth
};
[[vk::push_constant]] ConstantBuffer<TilePush> gTile;

// As much as a vertex of the 3D view hands on (raster.slang), so that a pass's geometry takes the memory it takes there.
struct TileVertex {
    float4 position : SV_Position;
    float3 world : WORLDPOS;
    float3 normal : NORMAL;
    nointerpolation uint value : VALUE;
};

// A triangle over the whole target at depth z.
[shader("vertex")]
TileVertex vsTile(uint vid : SV_VertexID) {
    TileVertex o;
    o.position = float4(vid == 1 ? 3.0 : -1.0, vid == 2 ? 3.0 : -1.0, gTile.z, 1.0);
    o.world = o.position.xyz;
    o.normal = float3(0, 0, 1);
    o.value = gTile.value;
    return o;
}

// Triangle n over three of the four samples of pixel n of the target, and over no other pixel's: pixels in order, then
// from the first again. (At the standard 4x positions the pixel's fourth and its neighbours' nearest have x + y = 1.5.)
[shader("vertex")]
TileVertex vsTileMany(uint vid : SV_VertexID) {
    const uint n = vid / 3, c = vid % 3;
    const uint2 p = uint2(n % gTile.width, n / gTile.width % gTile.height);
    const float2 at = float2(p) + float2(c == 1 ? 1.33 : 0.02, c == 2 ? 1.33 : 0.02);
    TileVertex o;
    o.position = float4(at.x / float(gTile.width) * 2.0 - 1.0, 1.0 - at.y / float(gTile.height) * 2.0, gTile.z, 1.0);
    o.world = o.position.xyz;
    o.normal = float3(0, 0, 1);
    o.value = gTile.value;
    return o;
}

// One step of the order's record: other for (a, b) than for (b, a).
export uint tileMix(uint a, uint b) { return a * 31u + b; }

[shader("compute")]
[numthreads(8, 8, 1)]
void csTileDepth(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gTile.width || t.y >= gTile.height) return;
    gTile.dst[t.y * gTile.width + t.x] = asuint(gTile.depth.Load(int3(int2(t.xy), 0)));
}
