// A view's shares as engine.light_kept says them (cpp/render/kept/kept.h), made from the whole of them, for the tests and
// measurements: of those that are left to be asked it holds what no kernel may read.
import palladion.gpu.push;
#include "../kept/product.slang"
struct Push {
    uint width, height;
    uint others, pad;  // records of the pixels' other surfaces
    uint* asked;       // the node's section
    uint* shares;
    uint* rest;
    uint* fromRest;
    Texture2D<uint>.Handle from;
    Texture2D<uint2>.Handle k;
    Texture2D<uint>.Handle more;
};
[[vk::push_constant]]
Push g;
uint2 size() { return uint2(g.width, g.height); }
static const uint kNothing = 0x15555555u;  // a third of each lamp
uint without(uint word, uint lamps) {
    for (uint j = 0; j < 3; ++j)
        if ((lamps >> j & 1u) != 0u) word = word & ~(1023u << (10u * j)) | kNothing & 1023u << (10u * j);
    return word;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csOthers(uint3 id : SV_DispatchThreadID) {
    if (id.x < g.others) g.rest[id.x] = g.fromRest[id.x];
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csPixels(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= size())) return;
    Asked a = { g.asked, size(), kBitsOfLamps };
    const uint lamps = a.here(id.xy), count = g.k.Load(int3(id.xy, 0)).y >> 28;
    g.shares[id.y * size().x + id.x] = count == 0u ? 0x3fffffffu : without(g.from.Load(int3(id.xy, 0)), lamps);
    if (count < 2u || lamps == 0u) return;
    const uint more = g.more.Load(int3(id.xy, 0));
    for (uint k = more; k + 1u < more + count && k < g.others; ++k) g.rest[k] = without(g.rest[k], lamps);
}
