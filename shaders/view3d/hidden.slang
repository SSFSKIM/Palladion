//! targets spirv
// Which pixels of a view show nothing of its opaque surfaces, since what stands before them hides them whole (view3d/surfaces.h, kHidden).
#include "surfaces.slang"

struct Hidden {
    uint4* rest;  // the surfaces that hide
    DescriptorHandle<Texture2D<uint2>> k, s;
    DescriptorHandle<Texture2D<uint>> more;
    uint* bits;   // hiddenAt's
    uint width, height;
    uint first;   // 1: nothing is there yet
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<Hidden> g;

[shader("compute")]
[numthreads(1, 8, 1)]
void csHide(uint3 t : SV_DispatchThreadID) {
    const uint across = (g.width + 31u) / 32u;
    if (t.x >= across || t.y >= g.height) return;
    const Surfaces all = { g.rest, g.k, g.s, g.more };
    uint word = 0u;
    [loop] for (uint x = 32u * t.x; x < min(32u * t.x + 32u, g.width); ++x) {
        const int2 p = int2(int(x), int(t.y));
        const uint count = surfaceCount(all, p);
        uint samples = 0u;
        [loop] for (uint k = 0; k < count && samples != 15u; ++k) samples |= surfaceAt(all, p, k).samples;
        if (samples == 15u) word |= 1u << (x & 31u);
    }
    uint* to = g.bits + t.y * across + t.x;
    *to = g.first != 0u ? word : *to | word;
}
