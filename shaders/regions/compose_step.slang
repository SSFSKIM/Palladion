// N4's display-linear picture: the arithmetic of one step's contribution and of closing a run, the one copy. Y10 stores
// exactly rounded samples at edges; the summary averages are not an equivalent source, for the view runs on each sample.
//
// For a kernel in a module with NO_CONTRACT, compiled after the generated views.slang (ocioViewTransform). It declares
// its push block `g` with `float* tables` (four floats of linear background, then the view transforms' tables) and
// `uint flags` (HAS_VIEW, HAS_OVERLAY; bits 8 to 15 the view transform). composite.h's composite_step::Inputs has the values.
#include "../tier1/half16.slang"
#include "overlay_record.slang"
#include "overlay_over.slang"

// One shutter step's resolved backdrop.
struct View {
    uint4* samples;
    uint records;  // in its store: a larger edge names none. SENT_KEPT beside it
    uint present;  // zero: the step has no view, and nothing here is read
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
};

static const uint HAS_VIEW = 1u, HAS_OVERLAY = 2u;
// With this bit in View::records the fourth channel of the texture S is C (place_picture.slang), 0 where the view keeps none.
// Without it that channel is not C: a view of light alone has the cover there, for engine.shutter.
static const uint SENT_KEPT = 1u << 31;
float ocioTableAt(uint i) { return g.tables[4u + i]; }
float reinhardW4(float x) { return clamp(x * (1.0 + x / 16.0) / (1.0 + x), 0.0, 1.0); }
float3 toneMap(float3 x) {
    if ((g.flags >> 8 & 0xffu) == 1u) return float3(reinhardW4(x.x), reinhardW4(x.y), reinhardW4(x.z));
    return srgbDecode(ocioViewTransform(g.flags >> 8 & 0xffu, x));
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

#include "place_picture.slang"

// The shares of a pixel's four samples in its backdrop: what the overlay lets through at each.
float4 sampleShares(OverlayRec ov) {
    const float4 q = float4(1) - ov.b;
    const float total = q.x + q.y + q.z + q.w;
    return total > 0.0 ? q / total : float4(0.25);
}

// One run's contribution before its share: B, the places' picture, then the encoded overlay composite with its two
// identities. An opaque overlay returns before the backdrop is computed, and the view runs only where the run has scene
// weight (W' > 0; elsewhere its term is 0 times the view, which is 0): the same values.
// An overlay may add light and cover nothing (coverage2d's `plus`): alpha 0 with a colour, or more colour than alpha. The
// sum then stops at the brighter of white and what is below it. Without such light no sum is above that, so the bound is
// only taken there.
float3 closeRun(Places p, float m, OverlayRec ov) {
    if (ov.a == 1.0) return srgbDecode(ov.o);
    const float3 B = pixelPicture(p, sampleShares(ov), m);
    if (ov.a == 0.0 && all(ov.o == 0.0)) return B;
    return overlayOver(ov.o, ov.a, B);
}

// What a view has at a pixel. A float4 prefix before the LUT supplies the linear background when there is no view.
Places contribution(View view, uint2 xy) {
    if (view.present == 0u) return everywhere({ float4(g.tables[0], g.tables[1], g.tables[2], 0), float4(0) });
    uint edge = view.edge.Load(int3(xy, 0));
    // Zero is an even pixel. So is an index past the store, which only a pixel its view left unwritten can
    // hold (outside what this fold said it reads): it must not become an address. One compare for both.
    if (edge - 1u >= (view.records & ~SENT_KEPT)) {
        const float4 s = view.s.Load(int3(xy, 0));
        return everywhere(placeWith(view.ow.Load(int3(xy, 0)), s.xyz, (view.records & SENT_KEPT) != 0u ? s.w : 0.0));
    }
    Places p;
    p.apart = true;
    [ForceUnroll] for (uint j = 0; j < 4; ++j) {
        uint4 v = view.samples[(edge - 1u) * 4u + j];
        const float2 sbc = unpackHalf2(v.w);
        p.at[j] = placeWith(float4(unpackHalf2(v.x), unpackHalf2(v.y)), float3(unpackHalf2(v.z), sbc.x), sbc.y);
    }
    return p;
}

// The picture of a one-step exposure at a pixel, from its view and its overlay record (zeros where it has none).
float3 oneStep(View view, uint2 xy, uint4 overlay) {
    const OverlayRec ov = unpackOverlay(overlay);
    if (ov.a == 1.0) return srgbDecode(ov.o);
    return closeRun(contribution(view, xy), 1.0, ov);
}
