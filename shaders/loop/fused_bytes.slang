// engine.composite at one step and an output kind of whole words, in one pass (fused_picture.slang).
//   csFusedRgba8   engine.out.rgba8's bytes.
//   csFusedBlocks  NV12 in rows of whole words, `stride` words apart: engine.out.nv12 where the width is a multiple of 4,
//                  and engine.out.surface's linear plane.
//   csFusedBlocks10  engine.out.surface10's linear plane.
//   csFusedWords   engine.out.nv12 at any other even width: every texel is composed twice or more.
// csFusedRgba32 and csFusedBlocks32 are the first two for Vulkan, in groups 32 threads wide (kFusedWideGroup).
struct FusedBytesPush {
    uint* bytes;      // the product
    float* tables;
    uint4* samples;
    uint4* overlay;
    float4 yRow;
    float4 cbRow;
    float2 crRest;
    uint4* overlayTiles;
    uint extent;
    uint chunk;
    uint stride;      // words from one luma row to the next (csFusedBlocks)
    uint flags;
    uint records;
    uint pad;
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
};
[[vk::push_constant]] ConstantBuffer<FusedBytesPush> g;
#include "fused_picture.slang"

void fusedRgba8(uint3 t) {
    const uint width = low(g.extent);
    if (t.x >= width || t.y >= high(g.chunk)) return;  // the local row, before the base
    const uint2 xy = uint2(t.x, low(g.chunk) + t.y);
    const Composed picture = {};
    g.bytes[xy.y * width + xy.x] = rgba8Word(picture, xy);
}

void fusedBlocks(uint3 t) {
    const uint2 e = even();
    if (t.y >= high(g.chunk) || t.x >= (e.x + 3u) / 4u) return;
    const uint pair = low(g.chunk) + t.y;
    float3 linear;
    if (flatAt(uint2(t.x * 4u, pair * 2u), linear)) {
        nv12Flat(linear, videoRows(), g.bytes, g.stride, e.y * g.stride, pair, t.x);
        return;
    }
    const Composed picture = {};
    nv12Block(picture, source(), videoRows(), g.bytes, g.stride, e.y * g.stride, pair, t.x);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csFusedRgba8(uint3 t : SV_DispatchThreadID) { fusedRgba8(t); }

[shader("compute")]
[numthreads(32, 2, 1)]
void csFusedRgba32(uint3 t : SV_DispatchThreadID) { fusedRgba8(t); }

[shader("compute")]
[numthreads(8, 4, 1)]
void csFusedBlocks(uint3 t : SV_DispatchThreadID) { fusedBlocks(t); }

[shader("compute")]
[numthreads(32, 2, 1)]
void csFusedBlocks32(uint3 t : SV_DispatchThreadID) { fusedBlocks(t); }

[shader("compute")]
[numthreads(32, 2, 1)]
void csFusedBlocks10(uint3 t : SV_DispatchThreadID) {
    const uint2 e = even();
    if (t.y >= high(g.chunk) || t.x >= (e.x + 3u) / 4u) return;
    const uint pair = low(g.chunk) + t.y;
    const VideoRows rows = videoRows(512.0);
    float3 linear;
    if (flatAt(uint2(t.x * 4u, pair * 2u), linear)) {
        p010Flat(linear, rows, g.bytes, g.stride, e.y * g.stride, pair, t.x);
        return;
    }
    const Composed picture = {};
    p010Block(picture, source(), rows, g.bytes, g.stride, e.y * g.stride, pair, t.x);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csFusedWords(uint3 t : SV_DispatchThreadID) {
    if (t.y >= high(g.chunk)) return;
    const uint2 e = even();
    const Composed picture = {};
    nv12Word(picture, source(), videoRows(), g.bytes, e.x, e.y, low(g.chunk) + t.y, t.x);
}
