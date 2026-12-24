// N4's display-linear picture: the arithmetic of one step's contribution and of closing a run, the one copy. Y10 stores
// exactly rounded samples at edges; the summary averages are not an equivalent source when overlay coverage varies.
//
// For a kernel in a module with NO_CONTRACT, compiled after the generated views.slang (ocioViewTransform). It declares
// its push block `g` with `float* tables` (the linear background, the exposure where there is one, then the view transforms'
// tables) and `uint flags` (HAS_VIEW, HAS_OVERLAY; bits 8 to 14 the view transform; EXPOSED). composite.h's composite_step::Inputs has the values.
#include "../tier1/half16.slang"
#include "overlay_record.slang"

// One shutter step's resolved backdrop.
struct View {
    uint4* samples;
    uint records;  // in its store: a larger edge names none
    uint present;  // zero: the step has no view, and nothing here is read
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
};

static const uint HAS_VIEW = 1u, HAS_OVERLAY = 2u, EXPOSED = 0x8000u;
float ocioTableAt(uint i) { return g.tables[4u + i]; }
float srgbEncode1(float x) {
    float a = abs(x);
    float e = a <= 0.0031308 ? 12.92 * a : 1.055 * pow(a, 1.0 / 2.4) - 0.055;
    return x < 0.0 ? -e : e;
}
float srgbDecode1(float x) {
    float a = abs(x);
    float d = a <= 0.04045 ? a / 12.92 : pow((a + 0.055) / 1.055, 2.4);
    return x < 0.0 ? -d : d;
}
float3 srgbEncode(float3 v) { return float3(srgbEncode1(v.x), srgbEncode1(v.y), srgbEncode1(v.z)); }
float3 srgbDecode(float3 v) { return float3(srgbDecode1(v.x), srgbDecode1(v.y), srgbDecode1(v.z)); }

float reinhardW4(float x) { return clamp(x * (1.0 + x / 16.0) / (1.0 + x), 0.0, 1.0); }
float3 viewTransform(float3 x) {
    if ((g.flags >> 8 & 0x7fu) == 1u) return float3(reinhardW4(x.x), reinhardW4(x.y), reinhardW4(x.z));
    return srgbDecode(ocioViewTransform(g.flags >> 8 & 0x7fu, x));
}
// Under a finish's exposure the look sees its light so, and gives it back as light that has none: whoever finishes the picture
// (finish_picture.slang) multiplies all of it by that, what is drawn too.
float3 toneMap(float3 x) {
    if ((g.flags & EXPOSED) == 0u) return viewTransform(x);
    return viewTransform(x * g.tables[3]) / g.tables[3];
}

struct OverlayRec {
    uint4 raw;
    float3 o;  // premultiplied, sRGB-encoded
    float a;
    float4 b;  // alpha at the four 3D sample positions
};
OverlayRec unpackOverlay(uint4 words) {
    OverlayRec r;
    r.raw = words;
    float2 rg = unpackHalf2(r.raw.x), ba = unpackHalf2(r.raw.y), b01 = unpackHalf2(r.raw.z), b23 = unpackHalf2(r.raw.w);
    r.o = float3(rg, ba.x);
    r.a = ba.y;
    r.b = float4(b01, b23);
    return r;
}

// One run's contribution before its share: B, then the encoded overlay composite with its two identities.
// An opaque overlay returns before the backdrop is computed, and the view runs only where the run
// has scene weight (W' > 0; elsewhere its term is 0 times the view, which is 0): the same values.
// An overlay may add light and cover nothing (coverage2d's `plus`): alpha 0 with a colour, or more colour than alpha. The
// sum then stops at the brighter of white and what is below it. Without such light no sum is above that, so the bound is
// only taken there.
float3 closeRun(float4 ow, float4 s, OverlayRec ov) {
    if (ov.a == 1.0) return srgbDecode(ov.o);
    float m = s.w;
    float3 B = ow.xyz / m;
    if (ow.w > 0.0) B += (ow.w / m) * toneMap(s.xyz / ow.w);
    if (ov.a == 0.0 && all(ov.o == 0.0)) return B;
    const float3 below = srgbEncode(B);
    const float3 sum = ov.o + (1.0 - ov.a) * below;
    return srgbDecode(any(ov.o > ov.a) ? min(sum, select(B > 1.0, max(below, 1.0), float3(1.0))) : sum);
}

// The shares of a pixel's four samples in its backdrop: what the overlay lets through at each.
float4 sampleShares(OverlayRec ov) {
    const float4 q = float4(1) - ov.b;
    const float total = q.x + q.y + q.z + q.w;
    return total > 0.0 ? q / total : float4(0.25);
}

// A float4 prefix before the LUT supplies the linear background when there is no view.
void contribution(View view, uint2 xy, OverlayRec ov, out float4 ow, out float3 s) {
    if (view.present == 0u) {
        ow = float4(g.tables[0], g.tables[1], g.tables[2], 0);
        s = float3(0);
        return;
    }
    uint edge = view.edge.Load(int3(xy, 0));
    // Zero is an even pixel. So is an index past the store, which only a pixel its view left unwritten can
    // hold (outside what this fold said it reads): it must not become an address. One compare for both.
    if (edge - 1u >= view.records) {
        ow = view.ow.Load(int3(xy, 0));
        s = view.s.Load(int3(xy, 0)).xyz;
        return;
    }
    const float4 q = sampleShares(ov);
    ow = float4(0); s = float3(0);
    for (uint j = 0; j < 4; ++j) {
        uint4 v = view.samples[(edge - 1u) * 4u + j];
        ow += q[j] * float4(unpackHalf2(v.x), unpackHalf2(v.y));
        s += q[j] * float3(unpackHalf2(v.z), unpackHalf2(v.w).x);
    }
}

// The picture of a one-step exposure at a pixel, from its view and its overlay record (zeros where it has none).
float3 oneStep(View view, uint2 xy, uint4 overlay) {
    const OverlayRec ov = unpackOverlay(overlay);
    float4 ow;
    float3 s;
    contribution(view, xy, ov, ow, s);
    return closeRun(ow, float4(s, 1), ov);
}
