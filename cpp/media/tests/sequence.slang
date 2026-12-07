// encode-check's hand-off sequence (C1 FD12): frames that all differ, each carrying its frame counter, so a decoded
// frame's order and staleness are decidable. Optionally a long dependent chain runs first and the frame's writes
// depend on it, which delays them on purpose for the negative controls.
struct SequenceUniforms {
    uint4 p;  // x: frame; y: chain steps (0: none); z, w: width and height
};
struct SpinParams {
    ConstantBuffer<SequenceUniforms> u;
    RWStructuredBuffer<uint> acc;
};
ParameterBlock<SpinParams> gSpin;

struct FrameParams {
    ConstantBuffer<SequenceUniforms> u;
    StructuredBuffer<uint> acc;
    RWTexture2D<float4> target;  // RGBA8Unorm: sRGB-encoded values, as a final target holds them
};
ParameterBlock<FrameParams> gFrame;

[shader("compute")]
[numthreads(1, 1, 1)]
void csSpin(uint3 t : SV_DispatchThreadID) {
    uint a = gSpin.u.p.x + 1u;
    for (uint i = 0; i < gSpin.u.p.y; ++i) a = a * 1664525u + 1013904223u;
    gSpin.acc[0] = a;
}

static const float kTau = 6.28318530718;

// The colour at (x, y) of frame f. In the top half an 8x2 grid of cells holding the frame counter's low 16 bits,
// magenta for 1 and green for 0: any two frames differ in a cell, and in every plane (the two colours differ in Y', Cb
// and Cr). Below it a smooth field that moves every frame.
float3 frameColour(uint x, uint y, uint f, uint w, uint h) {
    float fx = float(x) / float(w), fy = float(y) / float(h), ff = float(f);
    if (y < h / 2) {
        uint col = x * 8 / w, row = y * 4 / h;
        uint bit = (f >> (row * 8 + col)) & 1u;
        return bit != 0 ? float3(0.85, 0.15, 0.85) : float3(0.15, 0.85, 0.15);
    }
    return float3(0.5 + 0.3 * sin(kTau * (fx * 1.3 + ff * 0.0137)),
                  0.5 + 0.3 * sin(kTau * (fy * 1.1 - ff * 0.0211)),
                  0.5 + 0.3 * sin(kTau * ((fx + fy) * 0.7 + ff * 0.0173)));
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csFrame(uint3 t : SV_DispatchThreadID) {
    uint w = gFrame.u.p.z, h = gFrame.u.p.w;
    if (t.x >= w || t.y >= h) return;
    // 0 unless the chain lands on one value in 2^32: the writes wait for the chain.
    float guard = gFrame.acc[0] == 0xFFFFFFFFu ? 1.0 : 0.0;
    float3 c = frameColour(t.x, t.y, gFrame.u.p.x, w, h);
    gFrame.target[t.xy] = float4(saturate(c + guard), 1.0);
}
