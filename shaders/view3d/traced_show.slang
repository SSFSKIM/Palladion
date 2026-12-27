//! targets spirv
// The picture of a sum of light (traced.slang's csSum), in the form that a view is stored in (graph/forms.h): a pixel's quarters are
// its four samples, each with its light, how much of it that covers, and what is shown beside. Where all four show one thing they
// are one: within a surface light is averaged before it gets the look, so that a glint smaller than a pixel is as bright as its
// mean; at the edge between two things each side gets its look first.
import palladion.gpu.push;
#include "half16.slang"
#include "palladion/tile_light.slang"
struct Quarters { float4 of[4]; };
struct Told { float squares, parts; uint samples, pad; uint seen[4]; };  // traced.slang's
struct Show {
    Quarters* light;
    [MayBeNull] Quarters* shown;     // 0: beside light there is only the background
    Told* told;
    uint* store;         // sixteen words a pixel, each pixel's own place, after the tiles' light
    DescriptorHandle<WTexture2D<float4>> ow, s;
    DescriptorHandle<WTexture2D<uint>> edge;
    uint width, height;
    float4 background;   // display-linear
};
[[vk::push_constant]] ConstantBuffer<Show> g;

[shader("compute")]
[numthreads(8, 8, 1)]
void csShow(uint3 id : SV_DispatchThreadID) {
    if (id.x >= g.width || id.y >= g.height) return;
    const uint here = id.y * g.width + id.x, record = lightRecords(uint2(g.width, g.height)) + here, samples = g.told[here].samples;
    float4 ow = 0.0, first = 0.0;
    float3 s = 0.0, firstS = 0.0;
    float bright = 0.0;
    const uint seen = g.told[here].seen[0] >> 8;
    bool differ = false, one = true;
    [ForceUnroll] for (uint k = 1u; k < 4u; ++k) one = one && g.told[here].seen[k] >> 8 == seen;
    for (uint q = 0u; q < 4u; ++q) {
        const float by = 1.0 / float(max((samples + 3u - q) / 4u, 1u));
        const float4 light = g.light[here].of[q] * by;
        const float3 beside = uint64_t(g.shown) != 0u ? g.shown[here].of[q].rgb * by : g.background.rgb * (1.0 - light.a);
        const float4 o = roundHalf4(float4(beside, light.a));
        const float3 l = roundHalf3(light.rgb);
        ((uint4*)g.store)[4u * record + q] = uint4(packHalf2(o.r, o.g), packHalf2(o.b, o.a), packHalf2(l.r, l.g), packHalf2(l.b, 0.0));
        if (q == 0u) first = o, firstS = l;
        differ = differ || any(o != first) || any(l != firstS);
        ow += o, s += l;
        bright = max(bright, brightOf(o.rgb, l));
    }
    const bool mean = differ;
    differ = differ && !one;
    raiseLight(g.store, id.xy, g.width, bright);
    g.ow.Store(int2(id.xy), mean ? roundHalf4(ow * .25) : first);
    g.s.Store(int2(id.xy), float4(mean ? roundHalf3(s * .25) : firstS, mean ? roundHalf(ow.a * .25) : first.a));
    g.edge.Store(int2(id.xy), differ ? record + 1u : 0u);
}
