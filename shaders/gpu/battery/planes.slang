//! mutation-safe
// A frame of an encoder surface's two planes (cpp/gpu/tests/battery/import_test.cpp): 8-bit 4:2:0, every byte a closed
// form of its place and the salt. Every bound and index from the thread id and the pushed block.
import common;

struct PlanesPush {
    uint width;  // the luma plane's extent, even; the chroma plane is half of it
    uint height;
    uint salt;
    uint pad;
    DescriptorHandle<RWTexture2D<float>> luma;  // handles last (push.slang)
    DescriptorHandle<RWTexture2D<float2>> chroma;
};
[[vk::push_constant]] ConstantBuffer<PlanesPush> gPlanes;

float planesCode(uint v) { return float(v & 255u) / 255.0; }

[shader("compute")]
[numthreads(8, 8, 1)]
void csPlanes(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gPlanes.width || t.y >= gPlanes.height) return;
    gPlanes.luma[t.xy] = planesCode(pldMix(t.x, t.y, gPlanes.salt, 0u));
    if (((t.x | t.y) & 1u) != 0u) return;
    const uint c = pldMix(t.x, t.y, gPlanes.salt, 1u);
    gPlanes.chroma[t.xy / 2u] = float2(planesCode(c), planesCode(c >> 8));
}
