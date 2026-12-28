//! targets spirv
// The picture of a sum of light (traced.slang), in the form that a view is stored in (graph/forms.h): a pixel's quarters are
// its four samples, each with its light, how much of it that covers, and what is shown beside. And what the sum says of itself, to
// whoever asked for the frame (graph::kToldPoint).
//
// Light that is found once in many thousands of paths, as a small bright thing's by way of a dark floor, stands in the sum as a dot of one pixel
// that its neighbours don't have. Such a pixel, whose light fewer than kCarried of its samples brought, is shown no brighter than
// the brightest beside it that isn't one. So a picture leaves out what light it found by mere chance; the sum has it all, and as more
// samples find it, so has the picture. A lamp of one pixel's size is found by every sample, and stays.
import palladion.gpu.push;
#include "half16.slang"
#include "palladion/light_colour.slang"
#include "palladion/tile_light.slang"
#include "palladion/looks.slang"
#include "view3d/traced_state.slang"
struct Show {
    Lights* light;
    [MayBeNull] Quarters* shown;     // 0: beside light there is only the background
    float2* squares;
    Patch* places;
    uint* store;         // sixteen words a pixel, each pixel's own place, after the tiles' light
    uint* state;
    uint* told;
    DescriptorHandle<WTexture2D<float4>> ow, s;
    DescriptorHandle<WTexture2D<uint>> edge;
    uint width, height;
    float red, green, blue;  // the background, display-linear
    uint look;           // palladion.schema.Look
};
[[vk::push_constant]] ConstantBuffer<Show> g;
float3 background() { return float3(g.red, g.green, g.blue); }

[shader("compute")]
[numthreads(64, 1, 1)]
void csTell(uint3 id : SV_DispatchThreadID) {
    const uint words = 8u + 2u * ((State*)g.state)->parts, at = id.y * 65536u + id.x;
    if (at < words) g.told[at] = g.state[at];
    else if (at - words < g.width * g.height * 108u) g.told[at] = ((uint*)g.light)[at - words];
}

static const float kCarried = 4.0;
uint samplesAt(uint2 p) { return g.places[p.y / 8u * ((g.width + 7u) / 8u) + p.x / 8u].samples; }
// How bright a pixel is, summed over its samples, and by how many of them, about.
float2 broughtBy(uint2 p) {
    const uint at = p.y * g.width + p.x;
    float4 light = 0.0;
    float3 shown = 0.0;
    [ForceUnroll] for (uint q = 0u; q < 4u; ++q) {
        light += g.light[at].of[q];
        if (uint64_t(g.shown) != 0u) shown += g.shown[at].of[q].rgb;
    }
    if (uint64_t(g.shown) == 0u) shown = background() * max(float(samplesAt(p)) - light.a, 0.0);
    const float all = brightness(light.rgb, shown);
    return float2(all, g.squares[at].x > 0.0 ? all * all / g.squares[at].x : kCarried);
}
// What of a pixel's light is shown.
float kept(uint2 p) {
    const float2 mine = broughtBy(p);
    if (mine.y >= kCarried || !(mine.x > 0.0)) return 1.0;
    float most = -1.0;
    for (int y = max(int(p.y) - 1, 0); y <= min(int(p.y) + 1, int(g.height) - 1); ++y)
        for (int x = max(int(p.x) - 1, 0); x <= min(int(p.x) + 1, int(g.width) - 1); ++x) {
            const float2 beside = broughtBy(uint2(x, y));
            if (beside.y >= kCarried) most = max(most, beside.x / float(max(samplesAt(uint2(x, y)), 1u)));
        }
    return most >= 0.0 ? min(most * float(samplesAt(p)) / mine.x, 1.0) : 1.0;
}
float seen(float3 light) {
    return dot(g.look == 1u ? vividLook(light, 1.0) : g.look == 2u ? softLook(light, 1.0) : filmLook(light, 1.0, false), float3(0.2126, 0.7152, 0.0722));
}
// How much of a quarter's light is shown, `light` its sum. The look is a curve, and a view's reader takes it of the quarter's mean: where a part
// of the places is a glint and the rest is dark (Lights), so much of the light that the look of it is the mean of the two parts' looks.
float heldFor(float4 light, float2 glints) {
    if (!(glints.y > 0.0) || !(light.a > glints.y)) return 1.0;
    const float all = lightLuminance(light.rgb) / light.a, share = glints.y / light.a, high = glints.x / glints.y, low = max(all - share * high, 0.0) / (1.0 - share);
    if (!(high > low)) return 1.0;
    const float3 hue = light.rgb / (light.a * all);  // of luminance 1
    const float wanted = lerp(seen(hue * low), seen(hue * high), share);
    float2 between = float2(0.0, 1.0);
    for (uint k = 0u; k < 12u; ++k) {
        const float middle = .5 * (between.x + between.y);
        if (seen(hue * (all * middle)) < wanted) between.x = middle;
        else between.y = middle;
    }
    return between.y;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csShow(uint3 id : SV_DispatchThreadID) {
    if (id.x >= g.width || id.y >= g.height) return;
    const uint here = id.y * g.width + id.x, record = lightRecords(uint2(g.width, g.height)) + here, samples = samplesAt(id.xy);
    const float some = kept(id.xy);
    float4 ow = 0.0, first = 0.0;
    float3 s = 0.0, firstS = 0.0;
    float bright = 0.0;
    bool differ = false;
    for (uint q = 0u; q < 4u; ++q) {
        const float by = 1.0 / float(max((samples + 3u - q) / 4u, 1u));
        const float4 light = g.light[here].of[q] * by;
        const float3 beside = uint64_t(g.shown) != 0u ? g.shown[here].of[q].rgb * by : background() * (1.0 - light.a);
        const float4 o = roundHalf4(float4(beside, light.a));
        const float3 l = roundHalf3(light.rgb * (some * heldFor(g.light[here].of[q], g.light[here].glints[q])));
        ((uint4*)g.store)[4u * record + q] = uint4(packHalf2(o.r, o.g), packHalf2(o.b, o.a), packHalf2(l.r, l.g), packHalf2(l.b, 0.0));
        if (q == 0u) first = o, firstS = l;
        differ = differ || any(o != first) || any(l != firstS);
        ow += o, s += l;
        bright = max(bright, brightOf(o.rgb, l));
    }
    raiseLight(g.store, id.xy, g.width, bright);
    g.ow.Store(int2(id.xy), differ ? roundHalf4(ow * .25) : first);
    g.s.Store(int2(id.xy), float4(differ ? roundHalf3(s * .25) : firstS, differ ? roundHalf(ow.a * .25) : first.a));
    g.edge.Store(int2(id.xy), differ ? record + 1u : 0u);
}
