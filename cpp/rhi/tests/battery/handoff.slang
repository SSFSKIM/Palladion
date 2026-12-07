// Battery passes for the hand-off to a hardware encoder (K2.c, C1 FD12): a deliberately long dependent chain, then a
// frame of NV12 written after it (into an IOSurface's two planes on Metal, into an exported buffer on Vulkan), so a
// consumer that reads before the producer finished sees it every time.
struct HandUniforms {
    uint4 p;  // x: frame; y: spin steps; z, w: luma width and height
};
struct SpinParams {
    ConstantBuffer<HandUniforms> u;
    RWStructuredBuffer<uint> acc;
};
ParameterBlock<SpinParams> gSpin;

[shader("compute")]
[numthreads(1, 1, 1)]
void csSpin(uint3 t : SV_DispatchThreadID) {
    uint a = gSpin.u.p.x + 1u;
    for (uint i = 0; i < gSpin.u.p.y; ++i) a = a * 1664525u + 1013904223u;
    gSpin.acc[0] = a;
}

// The frame's codes. `guard` is 0 unless the chain lands on one value in 2^32: it makes the writes depend on the spin.
uint lumaAt(uint x, uint y, uint f, uint guard) { return (x * 3u + y * 5u + f * 17u + guard) & 255u; }
uint chromaAt(uint x, uint y, uint f, uint c) { return (x * 7u + y * 11u + f * 29u + c * 101u) & 255u; }

struct SurfaceParams {
    ConstantBuffer<HandUniforms> u;
    StructuredBuffer<uint> acc;
    RWTexture2D<float> luma;     // plane 0, R8Unorm
    RWTexture2D<float2> chroma;  // plane 1, RG8Unorm, half size
};
ParameterBlock<SurfaceParams> gSurface;

[shader("compute")]
[numthreads(8, 8, 1)]
void csWriteSurface(uint3 t : SV_DispatchThreadID) {
    uint f = gSurface.u.p.x, w = gSurface.u.p.z, h = gSurface.u.p.w;
    uint guard = gSurface.acc[0] == 0xFFFFFFFFu ? 1u : 0u;
    if (t.x < w && t.y < h) gSurface.luma[t.xy] = float(lumaAt(t.x, t.y, f, guard)) / 255.0;
    if (t.x < w / 2 && t.y < h / 2)
        gSurface.chroma[t.xy] = float2(float(chromaAt(t.x, t.y, f, 0)), float(chromaAt(t.x, t.y, f, 1))) / 255.0;
}

struct BufferParams {
    ConstantBuffer<HandUniforms> u;
    StructuredBuffer<uint> acc;
    RWStructuredBuffer<uint> nv12;  // luma rows, then interleaved chroma rows, tightly packed, four bytes a word
};
ParameterBlock<BufferParams> gBuffer;

uint nv12Byte(uint b, uint f, uint w, uint h, uint guard) {
    if (b < w * h) return lumaAt(b % w, b / w, f, guard);
    uint c = b - w * h, pair = c / 2u;
    return chromaAt(pair % (w / 2u), pair / (w / 2u), f, c & 1u);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csWriteBuffer(uint3 t : SV_DispatchThreadID) {
    uint f = gBuffer.u.p.x, w = gBuffer.u.p.z, h = gBuffer.u.p.w;
    if (t.x * 4u >= w * h * 3u / 2u) return;
    uint guard = gBuffer.acc[0] == 0xFFFFFFFFu ? 1u : 0u;
    uint v = 0;
    for (uint k = 0; k < 4u; ++k) v |= nv12Byte(t.x * 4u + k, f, w, h, guard) << (8u * k);
    gBuffer.nv12[t.x] = v;
}
