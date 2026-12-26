// What the light from all round holds in each pixel, for the tests to read, sixteen bits a number.
// Components that another defines are read with it in one pass, which a copy can't.
import palladion.gpu.push;
#include "../view3d/surfaces.slang"
#include "parts.slang"
struct Push {
    uint* light;
    uint* a;
    uint* b;
    uint width, height;
    [MayBeNull] uint4* knots;  // Knots::at, or 0
    Texture2D<float4>.Handle from, openA, openB;
};
[[vk::push_constant]]
Push g;
void put(uint* to, float4 v) {  // f32tof16 of four would ask the device for halves of its own
    to[0] = packHalf2x16(v.xy);
    to[1] = packHalf2x16(v.zw);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csReadBack(uint3 id : SV_DispatchThreadID) {
    if (id.x >= g.width || id.y >= g.height) return;
    const int3 p = int3(int2(id.xy), 0);
    const uint at = id.y * g.width + id.x;
    float4 part = g.from.Load(p);
    Opens opens = { g.openA.Load(p), g.openB.Load(p) };
    const Knots knots = { g.knots, uint2(g.width, g.height) };
    if (uint64_t(g.knots) != 0u && !knots.apart(p.xy)) knots.between(p.xy, part, opens);
    put(g.light + 2 * at, part);
    put(g.a + 2 * at, opens.a);
    put(g.b + 2 * at, opens.b);
}
