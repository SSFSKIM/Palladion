// fused_bytes.slang's kernels over the raster of an opaque view (raster_picture.slang), for widths of whole words.
struct RasterBytesPush {
    uint* bytes;
    float* tables;
    uint4* overlay;
    DescriptorHandle<Texture2DMS<float4>> color;
    VideoRows rows;
    uint extent;
    uint chunk;
    uint stride;
    uint flags;
};
[[vk::push_constant]] ConstantBuffer<RasterBytesPush> g;
#include "raster_picture.slang"

[shader("compute")]
[numthreads(32, 2, 1)]
void csRasterRgba32(uint3 t : SV_DispatchThreadID) {
    const uint width = low(g.extent);
    if (t.x >= width || t.y >= high(g.chunk)) return;
    const uint2 xy = uint2(t.x, low(g.chunk) + t.y);
    const Composed picture = {};
    g.bytes[xy.y * width + xy.x] = rgba8Word(picture, xy);
}

[shader("compute")]
[numthreads(32, 2, 1)]
void csRasterBlocks32(uint3 t : SV_DispatchThreadID) {
    const uint2 e = even();
    if (t.y >= high(g.chunk) || t.x >= (e.x + 3u) / 4u) return;
    const Composed picture = {};
    nv12Block(picture, source(), g.rows, g.bytes, g.stride, e.y * g.stride, low(g.chunk) + t.y, t.x);
}
