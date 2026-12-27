// The output kinds' GPU tests' fixtures (cpp/render/loop/tests/output_gpu_test.cpp), in no production graph.
#include "../tier1/half16.slang"

// The picture, copied from stream data the test wrote: every float as given, so the kinds read a closed-form input.
struct PicturePush {
    float4* pixels;  // width * height texels, row-major
    uint width;
    uint height;
    uint pad0;
    uint pad1;
    DescriptorHandle<RWTexture2D<float4>> picture;  // RGBA32Float
};
[[vk::push_constant]] ConstantBuffer<PicturePush> gPicture;

[shader("compute")]
[numthreads(8, 8, 1)]
void csPicture(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gPicture.width || t.y >= gPicture.height) return;
    gPicture.picture[t.xy] = gPicture.pixels[t.y * gPicture.width + t.x];
}

// The picture read back as it is, every float of it.
struct KeepPush {
    float4* texels;  // width * height, row-major
    uint width;
    uint height;
    uint pad0;
    uint pad1;
    DescriptorHandle<Texture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<KeepPush> gKeep;

[shader("compute")]
[numthreads(8, 8, 1)]
void csKeepPicture(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gKeep.width || t.y >= gKeep.height) return;
    gKeep.texels[t.y * gKeep.width + t.x] = gKeep.picture.Load(int3(int2(t.xy), 0));
}

// The surface kind's planes, written into frame-local textures in place of a surface's, read back one word a byte: the
// luma plane's codes, row-major, then the CbCr plane's, Cb before Cr. A load of an 8-bit code k gives k / 255, so the
// code is the nearest integer to 255 times it; of a 16-bit plane, to 65535 times it.
struct CapturePush {
    uint* bytes;
    uint width;   // the luma plane's extent (the even extent)
    uint height;
    uint most;    // 255, or 65535 for 16-bit planes
    uint pad1;
    DescriptorHandle<Texture2D<float>> luma;
    DescriptorHandle<Texture2D<float2>> chroma;
};
[[vk::push_constant]] ConstantBuffer<CapturePush> gCapture;

uint codeOf(float v) { return uint(floor(v * float(gCapture.most) + 0.5)); }

[shader("compute")]
[numthreads(8, 8, 1)]
void csCapturePlanes(uint3 t : SV_DispatchThreadID) {
    const uint w = gCapture.width, h = gCapture.height;
    if (t.x >= w || t.y >= h) return;
    gCapture.bytes[t.y * w + t.x] = codeOf(gCapture.luma.Load(int3(int2(t.xy), 0)));
    if (t.x >= w / 2u || t.y >= h / 2u) return;
    const float2 c = gCapture.chroma.Load(int3(int2(t.xy), 0));
    const uint i = w * h + (t.y * (w / 2u) + t.x) * 2u;
    gCapture.bytes[i] = codeOf(c.x);
    gCapture.bytes[i + 1u] = codeOf(c.y);
}

// ---- The composite's inputs ---------------------------------------------------------------------------------------

// A view (graph::kY10) and an overlay (motion.overlay.v1) of values drawn from each pixel's index, for the forms that
// compose and code in one pass: every branch of the composite's arithmetic, at neighbouring pixels.
#include "../regions/overlay_tiles_check.slang"
uint pcg(uint v) {
    const uint state = v * 747796405u + 2891336453u;
    const uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}
// The k-th value of pixel i, in [0, 1].
float draw(uint i, uint k) { return float(pcg(pcg(i) + k) & 0xffffu) / 65535.0; }
uint2 halves(float4 v) {
    return uint2(f2h(v.x) | (f2h(v.y) << 16), f2h(v.z) | (f2h(v.w) << 16));
}

struct ViewPush {
    uint4* store;
    uint width;
    uint height;
    uint records;  // the store holds four samples for each
    uint pad;
    DescriptorHandle<RWTexture2D<float4>> ow;
    DescriptorHandle<RWTexture2D<float4>> s;
    DescriptorHandle<RWTexture2D<uint>> edge;
};
[[vk::push_constant]] ConstantBuffer<ViewPush> gView;

[shader("compute")]
[numthreads(8, 8, 1)]
void csView(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gView.width || t.y >= gView.height) return;
    const uint i = t.y * gView.width + t.x;
    // Backdrop weights from none to whole, radiance from black to far past white.
    const float weight = floor(draw(i, 0u) * 4.0) / 3.0;
    gView.ow[t.xy] = float4((1.0 - weight) * float3(draw(i, 1u), draw(i, 2u), draw(i, 3u)), weight);
    gView.s[t.xy] = float4(weight * pow(2.0, draw(i, 4u) * 12.0 - 8.0) * float3(draw(i, 5u), draw(i, 6u), draw(i, 7u)), 0);
    // A third of the pixels are edges; some others hold an index past the store, as one left unwritten may.
    const uint kind = pcg(i ^ 0x5bd1e995u) % 12u;
    gView.edge[t.xy] = kind < 4u ? i + 1u : kind == 4u ? gView.records + 1u + (i & 7u) : kind == 5u ? 0xffffffffu : 0u;
    for (uint j = 0; j < 4u; ++j) {
        const uint k = 8u + j * 8u;
        const float w = float(pcg(i + j * 977u) & 1u);
        const float3 rgb = float3(draw(i, k), draw(i, k + 1u), draw(i, k + 2u));
        gView.store[i * 4u + j] = uint4(halves(float4((1.0 - w) * rgb, w)), halves(float4(w * 8.0 * rgb.zxy, 0)));
    }
}

struct OverlayPush {
    uint4* records;
    uint width;
    uint height;
    uint4* tiles;  // csOverlayTiled
    uint shift;    // px that the lower half of it has gone to the left
    uint fine;     // so many px a side show what one of the picture's does; 0 as 1
};
[[vk::push_constant]] ConstantBuffer<OverlayPush> gOverlay;

// In a quarter of the 16x16 tiles nothing, and in another one value.
uint4 inkAt(uint2 xy) {
    const uint fine = max(gOverlay.fine, 1u), width = gOverlay.width / fine;
    xy /= fine;
    if (xy.y >= gOverlay.height / fine / 2u) xy.x += gOverlay.shift;
    const uint tile = pcg(xy.y / 16u * 977u + xy.x / 16u);
    if (tile % 4u == 1u) return uint4(0u);
    const uint i = tile % 4u == 2u ? tile : xy.y * width + xy.x;
    // None, opaque, or in between; in between, each sample has its own coverage.
    const uint kind = pcg(i ^ 0x9e3779b9u) % 3u;
    const float a = kind == 0u ? 0.0 : kind == 1u ? 1.0 : draw(i, 40u);
    const float4 b = kind == 2u ? float4(draw(i, 41u), draw(i, 42u), draw(i, 43u), i % 5u == 0u ? 1.0 : 0.0) : float4(a);
    // Some have added light: more colour than alpha, or a colour and no alpha at all.
    const float light = pcg(i ^ 0x2545f491u) % 4u == 0u ? 1.0 : 0.0;
    const float3 rgb = a * float3(draw(i, 44u), draw(i, 45u), draw(i, 46u)) + light * float3(draw(i, 47u), draw(i, 48u), draw(i, 49u));
    return uint4(halves(float4(min(rgb, 1.0), a)), halves(b));
}
struct Ink : IInk {
    uint4 at(uint2 xy) { return inkAt(xy); }
};

[shader("compute")]
[numthreads(8, 8, 1)]
void csOverlay(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gOverlay.width || t.y >= gOverlay.height) return;
    gOverlay.records[t.y * gOverlay.width + t.x] = inkAt(t.xy);
}
// A small picture for a finish (palladion/glow_source.slang): three words a cell, some of much light and most of none.
[shader("compute")]
[numthreads(64, 1, 1)]
void csGlow(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gOverlay.width) return;  // of cells
    const float bright = pcg(t.x) % 5u == 0u ? 40.0 : 0.0;
    uint3* to = (uint3*)gOverlay.records;
    to[t.x] = uint3(halves(bright * float4(draw(t.x, 50u), draw(t.x, 51u), draw(t.x, 52u), draw(t.x, 53u))), 0u);
}
// motion.overlay.v2 of the same values.
[shader("compute")]
[numthreads(1, 1, 1)]
void csOverlayTiled(uint3 t : SV_DispatchThreadID) {
    const Ink ink = {};
    writeOverlayTile(ink, uint2(gOverlay.width, gOverlay.height), t.xy, gOverlay.records, gOverlay.tiles);
}
