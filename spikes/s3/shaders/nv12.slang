// R'G'B' -> Y'CbCr 4:2:0 for the video encoder (rhi.h VideoEncoder input): BT.709 matrix, limited range, 8 bits.
// The source holds sRGB-encoded values (the final target); the matrix applies to the encoded values. Chroma is the
// mean of each 2x2 block (chroma sample location type 1, centre).
// Layout: H rows of Y, then H/2 rows of interleaved Cb,Cr; every row pitch = align(W, 256) bytes. W % 4 == 0, H % 2 == 0.
// One thread per 4x2 block of pixels: two Y words and one CbCr word.
struct Nv12Params {
    Texture2D<float4> src;
    RWStructuredBuffer<uint> dst;
};
ParameterBlock<Nv12Params> gNv12;

static const float3 kLuma = float3(0.2126, 0.7152, 0.0722);

uint q8(float v) { return uint(clamp(round(v), 0.0, 255.0)); }

[shader("compute")]
[numthreads(16, 8, 1)]
void csToNv12(uint3 tid : SV_DispatchThreadID) {
    uint w, h;
    gNv12.src.GetDimensions(w, h);
    uint bx = tid.x * 4, by = tid.y * 2;
    if (bx >= w || by >= h) return;
    uint pitch = (w + 255u) & ~255u;
    uint y0 = 0, y1 = 0, uv = 0;
    float3 sum = float3(0);
    for (uint i = 0; i < 4; ++i) {
        float3 a = gNv12.src.Load(int3(int(bx + i), int(by), 0)).rgb;
        float3 b = gNv12.src.Load(int3(int(bx + i), int(by + 1), 0)).rgb;
        y0 |= q8(16.0 + 219.0 * dot(a, kLuma)) << (8 * i);
        y1 |= q8(16.0 + 219.0 * dot(b, kLuma)) << (8 * i);
        sum += a + b;
        if ((i & 1) == 1) {
            float3 m = sum * 0.25;
            float yl = dot(m, kLuma);
            uint cb = q8(128.0 + 224.0 * (m.b - yl) / 1.8556);
            uint cr = q8(128.0 + 224.0 * (m.r - yl) / 1.5748);
            uv |= (cb | (cr << 8)) << (16 * (i >> 1));
            sum = float3(0);
        }
    }
    gNv12.dst[(by * pitch + bx) / 4] = y0;
    gNv12.dst[((by + 1) * pitch + bx) / 4] = y1;
    gNv12.dst[(pitch * h + (by / 2) * pitch + bx) / 4] = uv;
}
