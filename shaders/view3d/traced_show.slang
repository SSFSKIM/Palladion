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
#include "view3d/traced_state.slang"
struct Show {
    Quarters* light;
    [MayBeNull] Quarters* shown;     // 0: beside light there is only the background
    float* squares;
    Patch* places;
    uint* store;         // sixteen words a pixel, each pixel's own place, after the tiles' light
    uint* state;
    uint* told;
    DescriptorHandle<WTexture2D<float4>> ow, s;
    DescriptorHandle<WTexture2D<uint>> edge;
    uint width, height;
    float red, green, blue, pad;  // the background, display-linear
};
[[vk::push_constant]] ConstantBuffer<Show> g;
float3 background() { return float3(g.red, g.green, g.blue); }

[shader("compute")]
[numthreads(64, 1, 1)]
void csTell(uint3 id : SV_DispatchThreadID) {
    const uint words = 8u + 2u * ((State*)g.state)->parts;
    if (id.x < words) g.told[id.x] = g.state[id.x];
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
    return float2(all, g.squares[kSums * at] > 0.0 ? all * all / g.squares[kSums * at] : kCarried);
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
float asWritten(float code) { const float c = saturate(code); return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4); }
// Four pictures of half the size: how many samples, how far off, how much its first surface mirrors; of the spread, the share of each kind (two pictures);
// that surface's width, all kinds' spread beside the whole's, and how brightly it is seen.
float3 told(uint2 at) {
    const uint2 half = uint2(g.width, g.height) / 2u;
    const uint which = (at.x >= half.x ? 1u : 0u) + (at.y >= half.y ? 2u : 0u);
    const uint2 from = min(at % half * 2u, uint2(g.width, g.height) - 2u);
    const Patch place = g.places[from.y / 8u * ((g.width + 7u) / 8u) + from.x / 8u];
    const float n = float(max(place.samples, 1u));
    float kinds[6], other[3] = { 0.0, 0.0, 0.0 }, all = 0.0, whole = 0.0;
    for (uint k = 0u; k < 6u; ++k) kinds[k] = 0.0;
    for (uint i = 0u; i < 4u; ++i) {
        const uint2 p = from + uint2(i & 1u, i >> 1);
        float* sums = g.squares + kSums * (p.y * g.width + p.x);
        for (uint k = 0u; k < 6u; ++k) {
            const float one = max(sums[2u + 2u * k] / n - sums[1u + 2u * k] * sums[1u + 2u * k] / (n * n), 0.0);
            kinds[k] += one, all += one;
        }
        for (uint k = 0u; k < 3u; ++k) other[k] += sums[13u + k] / (4.0 * n);
        const float bright = broughtBy(p).x / n;
        whole += max(sums[0] / n - bright * bright, 0.0);
    }
    const float by = 1.0 / max(all, 1e-20);
    if (which == 0u) return float3(log2(n) / 12.0, place.off / 8.0, other[0]);
    if (which == 1u) return float3(kinds[0], kinds[1], kinds[2]) * by;
    if (which == 2u) return float3(kinds[3], kinds[4], kinds[5]) * by;
    return float3(other[1], all / max(all + whole, 1e-20), other[2]);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csShow(uint3 id : SV_DispatchThreadID) {
    if (id.x >= g.width || id.y >= g.height) return;
    const uint here = id.y * g.width + id.x, record = lightRecords(uint2(g.width, g.height)) + here, samples = samplesAt(id.xy);
    const float some = 1.0;
    const float3 code = told(id.xy);
    const float3 written = float3(asWritten(code.x), asWritten(code.y), asWritten(code.z));
    float4 ow = 0.0, first = 0.0;
    float3 s = 0.0, firstS = 0.0;
    float bright = 0.0;
    bool differ = false;
    for (uint q = 0u; q < 4u; ++q) {
        const float by = 1.0 / float(max((samples + 3u - q) / 4u, 1u));
        const float4 light = 0.0;
        const float3 beside = written;
        const float4 o = roundHalf4(float4(beside, light.a));
        const float3 l = roundHalf3(light.rgb * some);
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
