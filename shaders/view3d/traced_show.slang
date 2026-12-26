//! targets spirv
// The picture of a sum of light (traced.slang), in the form that a view is stored in (graph/forms.h): a pixel's quarters are
// its four samples, each with its light, how much of it that covers, and what is shown beside. And what the sum says of itself, to
// whoever asked for the frame (graph::kToldPoint).
#include "half16.slang"
#include "palladion/light_colour.slang"
#include "view3d/traced_state.slang"
struct Show {
    Quarters* light;
    Quarters* shown;     // 0: beside light there is only the background
    Patch* places;
    uint* store;         // sixteen words a pixel, each pixel's own place
    uint* state;
    uint* told;
    DescriptorHandle<WTexture2D<float4>> ow, s;
    DescriptorHandle<WTexture2D<uint>> edge;
    uint width, height;
    float4 background;   // display-linear
};
[[vk::push_constant]] ConstantBuffer<Show> g;

[shader("compute")]
[numthreads(64, 1, 1)]
void csTell(uint3 id : SV_DispatchThreadID) {
    const uint words = 8u + 2u * ((State*)g.state)->parts;
    if (id.x < words) g.told[id.x] = g.state[id.x];
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csShow(uint3 id : SV_DispatchThreadID) {
    if (id.x >= g.width || id.y >= g.height) return;
    const uint here = id.y * g.width + id.x, samples = g.places[id.y / 8u * ((g.width + 7u) / 8u) + id.x / 8u].samples;
    float4 ow = 0.0, first = 0.0;
    float3 s = 0.0, firstS = 0.0;
    bool differ = false;
    for (uint q = 0u; q < 4u; ++q) {
        const float by = 1.0 / float(max((samples + 3u - q) / 4u, 1u));
        const float4 light = g.light[here].of[q] * by;
        const float3 beside = uint64_t(g.shown) != 0u ? g.shown[here].of[q].rgb * by : g.background.rgb * (1.0 - light.a);
        const float4 o = roundHalf4(float4(beside, light.a));
        const float3 l = roundHalf3(light.rgb);
        uint* to = g.store + 16u * here + 4u * q;
        to[0] = packHalf2(o.r, o.g), to[1] = packHalf2(o.b, o.a), to[2] = packHalf2(l.r, l.g), to[3] = packHalf2(l.b, 0.0);
        if (q == 0u) first = o, firstS = l;
        differ = differ || any(o != first) || any(l != firstS);
        ow += o, s += l;
    }
    g.ow.Store(int2(id.xy), differ ? roundHalf4(ow * .25) : first);
    g.s.Store(int2(id.xy), float4(differ ? roundHalf3(s * .25) : firstS, differ ? roundHalf(ow.a * .25) : first.a));
    g.edge.Store(int2(id.xy), differ ? here + 1u : 0u);
}
