// Test only. Same threshold search and RGBA word as #625 (4dc3b8d80,
// shaders/loop/outputs.slang). No dither, no neighbouring reads.
#include "edit_thresholds.slang"
uint srgbCode(float x) {
    uint c = 0;
    [ForceUnroll]
    for (uint s = 128u; s > 0u; s >>= 1u)
        if (x >= asfloat(kSrgbThreshold[c + s - 1u])) c += s;
    return c;
}
struct EditPush {
    uint* bytes;
    uint width, row0, rows, x, y, pad;
    DescriptorHandle<Texture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<EditPush> gEdit;
[shader("compute")]
[numthreads(8,8,1)]
void csCodes(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gEdit.width || t.y >= gEdit.rows) return;
    uint row = t.y + gEdit.row0;
    float3 p = gEdit.picture.Load(int3(int(t.x + gEdit.x), int(row + gEdit.y), 0)).rgb;
    gEdit.bytes[row * gEdit.width + t.x] =
        srgbCode(p.x) | (srgbCode(p.y) << 8) | (srgbCode(p.z) << 16) | 0xff000000u;
}
