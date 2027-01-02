//! mutation-safe
//! metal tile.metal
//! metal-entry fragment fsTileAdd gTile
//! metal-entry fragment fsTileAddWide gTile
//! metal-entry tile tkTileFold gTile
//! metal-entry tile tkTileFours gTile
// The battery's tile kernels (cpp/gpu/tests/battery/tile_test.cpp): what a Render pass with a tile stage does, seen from
// memory. Two RGBA32Uint targets at 4 samples stay in tile memory; fsTileAdd counts and mixes into the sample it draws
// over, in the order of the draws; tkTileFold reads every sample of the pass and writes a pixel's four words. Every
// index is the pixel's own, bounded by the pushed extent.
import palladion.gpu.push;
struct TilePush {
    uint* dst;            // tkTileFold: a pixel's words {fragments, mixes, values, samples}, row after row;
                          // csTileDepth: a word a pixel
    [MayBeNull]
    uint* notes;          // where fsTileAdd also writes its value, to device memory: for each value's last two bits,
                          // a word a sample; tkTileFold compares; null: neither
    uint width, height;   // the target's extent
    uint value;           // what fsTileAdd mixes in
    float z;              // the vertices' depth
    DescriptorHandle<Texture2D<float>> depth;  // csTileDepth
};
[[vk::push_constant]] ConstantBuffer<TilePush> gTile;

// Twelve words beside the position, as a vertex of the 3D view's meshes hands on (raster.slang's VSOut), so that a pass's
// geometry takes the memory it takes there. The fragment reads them all: what none reads is not kept.
struct TileVertex {
    float4 position : SV_Position;
    float4 clip : CLIPPOS;
    float3 world : WORLDPOS;
    float3 normal : NORMAL;
    nointerpolation uint adds : VALUE;
    nointerpolation uint triangle : TRIANGLE;
};
// And 47, as a vertex of its cards does (tile_draw.slang's TileCardOut).
struct TileWideVertex {
    float4 position : SV_Position;
    float3 world : WORLDPOS;
    float3 normal : NORMAL;
    nointerpolation uint adds : VALUE;
    nointerpolation float4 a : WIDEA;
    nointerpolation float4 b : WIDEB;
    nointerpolation float4 c : WIDEC;
    nointerpolation float4 d : WIDED;
    nointerpolation float4 e : WIDEE;
    nointerpolation float4 f : WIDEF;
    nointerpolation float4 g : WIDEG;
    nointerpolation float4 h : WIDEH;
    nointerpolation float4 i : WIDEI;
    nointerpolation float4 j : WIDEJ;
};
TileVertex vertexAt(float4 position, uint n) {
    TileVertex o;
    o.position = position;
    o.clip = position;
    o.world = position.xyz;
    o.normal = float3(0, 0, 1);
    o.adds = gTile.value;
    o.triangle = n;
    return o;
}

// A triangle over the whole target at depth z.
[shader("vertex")]
TileVertex vsTile(uint vid : SV_VertexID) {
    return vertexAt(float4(vid == 1 ? 3.0 : -1.0, vid == 2 ? 3.0 : -1.0, gTile.z, 1.0), 0u);
}

float4 atPixel(float2 at) {
    return float4(at.x / float(gTile.width) * 2.0 - 1.0, 1.0 - at.y / float(gTile.height) * 2.0, gTile.z, 1.0);
}
// Triangle n over three of the four samples of pixel n of the target, and over no other pixel's: pixels in order, then
// from the first again. (At the standard 4x positions the pixel's fourth and its neighbours' nearest have x + y = 1.5.)
float4 manyAt(uint vid) {
    const uint n = vid / 3, c = vid % 3;
    const uint2 p = uint2(n % gTile.width, n / gTile.width % gTile.height);
    return atPixel(float2(p) + float2(c == 1 ? 1.33 : 0.02, c == 2 ? 1.33 : 0.02));
}
[shader("vertex")]
TileVertex vsTileMany(uint vid : SV_VertexID) { return vertexAt(manyAt(vid), vid / 3); }
[shader("vertex")]
TileWideVertex vsTileManyWide(uint vid : SV_VertexID) {
    TileWideVertex o;
    o.position = manyAt(vid);
    o.world = o.position.xyz;
    o.normal = float3(0, 0, 1);
    o.adds = gTile.value;
    const float4 v = float4(o.world, float(vid / 3));
    o.a = v; o.b = v + 1.0; o.c = v + 2.0; o.d = v + 3.0; o.e = v + 4.0;
    o.f = v + 5.0; o.g = v + 6.0; o.h = v + 7.0; o.i = v + 8.0; o.j = v + 9.0;
    return o;
}
// Triangle n along the whole of row n and less than a pixel high, so that it is in every tile of the row.
[shader("vertex")]
TileVertex vsTileLong(uint vid : SV_VertexID) {
    const uint n = vid / 3, c = vid % 3;
    const float row = float(n % gTile.height) + 0.05;
    return vertexAt(atPixel(float2(c == 1 ? float(gTile.width) : 0.0, c == 2 ? row + 0.9 : row)), n);
}

// One step of the order's record: other for (a, b) than for (b, a).
export uint tileMix(uint a, uint b) { return a * 31u + b; }

[shader("compute")]
[numthreads(8, 8, 1)]
void csTileDepth(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gTile.width || t.y >= gTile.height) return;
    gTile.dst[t.y * gTile.width + t.x] = asuint(gTile.depth.Load(int3(int2(t.xy), 0)));
}
