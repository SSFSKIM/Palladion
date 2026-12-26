// The final target's sRGB-encoded R'G'B' to 8-bit Y'CbCr 4:2:0 for a video encoder (C1 FD12). The matrix and the range
// come from videoTags (cpp/media/include/palladion/media/video.h) through the uniforms; they apply to the encoded values
// as stored. Chroma is the mean of each 2x2 block, sited at the block's centre; or in a buffer for a video of 10 bits at its
// left, between the rows, by 1 2 1 across. Two destinations: the two planes of an
// encoder's surface (VideoToolbox's '420v'), and NV12 in a buffer (NVENC, readbacks).
struct ConvertUniforms {
    float4 yRow;   // code = dot(rgb, row.xyz) + row.w, then rounded and clamped to 0..255
    float4 cbRow;
    float4 crRow;
    uint4 size;    // x: width (a multiple of 4), y: height (even), z: the buffer form's row pitch in bytes (a multiple of 4),
                   // w: whether the buffer form's chroma sits at the left
};
struct SourceParams {
    ConstantBuffer<ConvertUniforms> u;
    Texture2D<float4> src;
};
ParameterBlock<SourceParams> gSource;

struct PlaneParams {
    RWTexture2D<float> luma;     // R8Unorm, full size
    RWTexture2D<float2> chroma;  // RG8Unorm (Cb, Cr), half size
};
ParameterBlock<PlaneParams> gPlanes;

struct BufferParams {
    RWStructuredBuffer<uint> nv12;  // luma rows, then interleaved CbCr rows, `pitch` bytes apart, four bytes a word
};
ParameterBlock<BufferParams> gBuffer;

uint code(float v) { return uint(clamp(floor(v + 0.5), 0.0, 255.0)); }
uint lumaCode(float3 c) { return code(dot(c, gSource.u.yRow.xyz) + gSource.u.yRow.w); }
uint2 chromaCode(float3 sum4) {
    float3 m = sum4 * 0.25;
    return uint2(code(dot(m, gSource.u.cbRow.xyz) + gSource.u.cbRow.w), code(dot(m, gSource.u.crRow.xyz) + gSource.u.crRow.w));
}
float3 texel(uint x, uint y) { return gSource.src.Load(int3(int(x), int(y), 0)).rgb; }

// One thread per 2x2 block: four luma samples and one chroma pair.
[shader("compute")]
[numthreads(8, 8, 1)]
void csPlanes(uint3 t : SV_DispatchThreadID) {
    uint bx = t.x * 2, by = t.y * 2;
    if (bx >= gSource.u.size.x || by >= gSource.u.size.y) return;
    float3 sum = float3(0, 0, 0);
    for (uint j = 0; j < 2; ++j)
        for (uint i = 0; i < 2; ++i) {
            float3 c = texel(bx + i, by + j);
            gPlanes.luma[uint2(bx + i, by + j)] = float(lumaCode(c)) / 255.0;
            sum += c;
        }
    gPlanes.chroma[t.xy] = float2(chromaCode(sum)) / 255.0;
}

// One thread per 4x2 block: two luma words and one CbCr word.
[shader("compute")]
[numthreads(16, 8, 1)]
void csBuffer(uint3 t : SV_DispatchThreadID) {
    uint w = gSource.u.size.x, h = gSource.u.size.y, pitch = gSource.u.size.z;
    uint bx = t.x * 4, by = t.y * 2;
    if (bx >= w || by >= h) return;
    uint y0 = 0, y1 = 0, uv = 0;
    for (uint p = 0; p < 2; ++p) {
        float3 sum = float3(0, 0, 0);
        for (uint i = 0; i < 2; ++i) {
            uint x = bx + p * 2 + i;
            float3 a = texel(x, by), b = texel(x, by + 1);
            y0 |= lumaCode(a) << (8 * (p * 2 + i));
            y1 |= lumaCode(b) << (8 * (p * 2 + i));
            sum += a + b;
            if (gSource.u.size.w != 0u && i == 0u) sum += a + b;
        }
        if (gSource.u.size.w != 0u) {
            const uint x = max(bx + p * 2, 1u) - 1u;
            sum = (sum + (texel(x, by) + texel(x, by + 1))) * 0.5;
        }
        uint2 c = chromaCode(sum);
        uv |= (c.x | (c.y << 8)) << (16 * p);
    }
    gBuffer.nv12[(by * pitch + bx) / 4] = y0;
    gBuffer.nv12[((by + 1) * pitch + bx) / 4] = y1;
    gBuffer.nv12[(pitch * h + (by / 2) * pitch + bx) / 4] = uv;
}
