// Zero-copy encode spike (enc-mac, spikes/s3/encode/mac): the cheap source's stamp pass, and the conversion of a
// finished frame into the two planes of a 4:2:0 biplanar encoder surface on the GPU. Conversion: BT.709 matrix on the
// sRGB-encoded R'G'B' the final pass wrote, video range, chroma the 2x2 box mean (centre-sited). The CPU reference in
// encode/mac/s3enc.mm repeats the same float arithmetic.

// Fullscreen triangle; the instance index carries the frame number (firstInstance = frame).
struct EncOut {
    float4 pos : SV_Position;
    nointerpolation uint frame : FRAMEINDEX;
};
[shader("vertex")]
EncOut vsEnc(uint vid : SV_VulkanVertexID, uint iid : SV_VulkanInstanceID) {
    EncOut o;
    float2 p = float2(float((vid << 1) & 2u), float(vid & 2u));
    o.pos = float4(p * 2.0 - 1.0, 0.0, 1.0);
    o.frame = iid;
    return o;
}

struct EncSource { Texture2D<float4> src; };
ParameterBlock<EncSource> gEnc;

// Frame barcode: 16 cells of 32x32 pixels, bit b of the frame number white or black, in three strips (top, middle,
// bottom) so a frame torn between two sources shows two numbers.
static const uint kCell = 32;
bool barcodeCell(uint2 p, uint height, uint frame, out float v) {
    uint strips[3] = {16u, height / 2u - 16u, height - 48u};
    v = 0.0;
    if (p.x < kCell || p.x >= kCell * 17u) return false;
    for (int s = 0; s < 3; ++s) {
        if (p.y >= strips[s] && p.y < strips[s] + kCell) {
            uint b = p.x / kCell - 1u;
            v = ((frame >> b) & 1u) != 0u ? 1.0 : 0.0;
            return true;
        }
    }
    return false;
}

[shader("fragment")]
float4 fsStamp(EncOut i) : SV_Target0 {
    uint2 p = uint2(i.pos.xy);
    uint w, h;
    gEnc.src.GetDimensions(w, h);
    float v;
    if (barcodeCell(p, h, i.frame, v)) return float4(v, v, v, 1.0);
    return float4(gEnc.src.Load(int3(int2(p), 0)).rgb, 1.0);
}

static const float kKr = 0.2126;
static const float kKb = 0.0722;
float lumaOf(float3 c) { return kKr * c.r + (1.0 - kKr - kKb) * c.g + kKb * c.b; }
float3 load3(int2 p) { return saturate(gEnc.src.Load(int3(p, 0)).rgb); }
float3 mean4(int2 p) {
    float3 s = load3(p) + load3(p + int2(1, 0));
    s = s + load3(p + int2(0, 1));
    s = s + load3(p + int2(1, 1));
    return s * 0.25;
}
float2 chromaOf(float3 c) {
    float y = lumaOf(c);
    return float2((c.b - y) / (2.0 * (1.0 - kKb)), (c.r - y) / (2.0 * (1.0 - kKr)));
}

// 8-bit codes: Y' 16 + 219 y, CbCr 128 + 224 c, written to unorm8 as code / 255 (exact after the unorm rounding).
[shader("fragment")]
float4 fsLuma8(EncOut i) : SV_Target0 {
    return float4(round(16.0 + 219.0 * lumaOf(load3(int2(i.pos.xy)))) / 255.0, 0.0, 0.0, 1.0);
}
[shader("fragment")]
float4 fsChroma8(EncOut i) : SV_Target0 {
    float2 c = chromaOf(mean4(int2(i.pos.xy) * 2));
    return float4(round(128.0 + 224.0 * c) / 255.0, 0.0, 1.0);
}
// 10-bit codes in the high bits of 16 ('x420'): Y' 64 + 876 y, CbCr 512 + 896 c, written as code * 64 / 65535.
[shader("fragment")]
float4 fsLuma10(EncOut i) : SV_Target0 {
    return float4(round(64.0 + 876.0 * lumaOf(load3(int2(i.pos.xy)))) * 64.0 / 65535.0, 0.0, 0.0, 1.0);
}
[shader("fragment")]
float4 fsChroma10(EncOut i) : SV_Target0 {
    float2 c = chromaOf(mean4(int2(i.pos.xy) * 2));
    return float4(round(512.0 + 896.0 * c) * 64.0 / 65535.0, 0.0, 1.0);
}
