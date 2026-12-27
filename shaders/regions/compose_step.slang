// N4's display-linear picture: the arithmetic of one step's contribution and of closing a run, the one copy. Y10 stores
// exactly rounded samples at edges; the summary averages are not an equivalent source, for the view runs on each sample.
//
// For a kernel in a module with NO_CONTRACT, compiled after the generated views.slang (viewLight). It declares
// its push block `g` with `float* tables` (the linear background, the exposure where there is one, then the view transforms'
// tables) and `uint flags` (HAS_VIEW, HAS_OVERLAY; bits 8 to 13 the view transform; OVERLAY_ABOVE, EXPOSED). composite.h's composite_step::Inputs has the values.
#include "../common/palladion/light_colour.slang"
#include "../tier1/half16.slang"
#include "overlay_record.slang"
#include "overlay_over.slang"

// One shutter step's resolved backdrop.
struct View {
    uint4* samples;
    uint records;  // in its store: a larger edge names none.
    uint present;  // zero: the step has no view, and nothing here is read
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
};

static const uint HAS_VIEW = 1u, HAS_OVERLAY = 2u, OVERLAY_ABOVE = 0x4000u, EXPOSED = 0x8000u;
// UNFINISHED: of a module that makes the bytes of a picture itself, between which and them there is no finish. It has neither of the
// two then, and doesn't ask: the question alone is 3% of a still 3D frame, on an L4.
#ifdef UNFINISHED
bool ofFinish(uint flag) { return false; }
#else
bool ofFinish(uint flag) { return (g.flags & flag) != 0u; }
#endif
float ocioTableAt(uint i) { return g.tables[4u + i]; }
float3 reinhard(float3 light) {  // of a channel over sRGB's primaries
    const float3 x = fromLight(light);
    return clamp(x * (1.0 + x / 16.0) / (1.0 + x), 0.0, 1.0);
}
float3 viewTransform(float3 x) {
    if ((g.flags >> 8 & 0x3fu) == 43u) return 1.0;  // trial: how much of it is lit
    if ((g.flags >> 8 & 0x3fu) >= 40u) return saturate(x * exp2(-4.0 * float((g.flags >> 8 & 0x3fu) - 40u)));  // trial: PLD_LINEAR
    if ((g.flags >> 8 & 0x3fu) == 1u) return reinhard(x);
    return viewLight(g.flags >> 8 & 0x3fu, x);
}
#ifndef OWN_LOOK  // of a kernel that has a toneMap of its own (finish_light.slang)
// Under a finish's exposure the look sees its light so, and gives it back as light that has none: whoever finishes the picture
// (finish_picture.slang) multiplies all of it by that, what is drawn too.
float3 toneMap(float3 x) {
    if (!ofFinish(EXPOSED)) return viewTransform(x);
    return viewTransform(x * g.tables[3]) / g.tables[3];
}
float exposureOfLook() { return ofFinish(EXPOSED) ? g.tables[3] : 1.0; }
#endif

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

// Whether the overlay lies alike over all of the pixel. Then the pixel can be shown as one. An edge of a drawing covers some part of it, and which
// surfaces lie there the four samples alone tell: a drawing that ends along a bright solid's edge hides all of it, however much of the pixel
// that has.
bool liesEven(OverlayRec ov) { return all(abs(ov.b - ov.a) <= 1.0 / 1024.0); }

// One run's contribution before its share: B, the places' picture, then the encoded overlay composite with its two
// identities. An opaque overlay returns before the backdrop is computed, and the view runs only where the run has scene
// weight (W' > 0; elsewhere its term is 0 times the view, which is 0): the same values.
// An overlay may add light and cover nothing (coverage2d's `plus`): alpha 0 with a colour, or more colour than alpha. The
// sum then stops at the brighter of white and what is below it. Without such light no sum is above that, so the bound is
// only taken there.
float3 closeRun(Places p, float m, OverlayRec ov) {
    const Held places = { p };
    return closeRun(places, m, ov, p.apart ? meanOf(places, sampleShares(ov), m) : onlyOf(p.at[0]));
}
float3 closeRun<P : IPlaces>(P p, float m, OverlayRec ov, Mean mean) {
    if (ov.a == 1.0) return srgbDecode(ov.o);
    return underOverlay(pixelPicture(p, sampleShares(ov), m, mean), ov);
}
// The overlay over the backdrop's picture, where it isn't opaque.
float3 underOverlay(float3 B, OverlayRec ov) {
    if (ov.a == 0.0 && all(ov.o == 0.0)) return B;
    return overlayOver(ov.o, ov.a, B, ofFinish(OVERLAY_ABOVE));
}

// The samples that a view keeps of a pixel.
struct StoredPlaces : IPlaces {
    uint4* samples;
    Parts place(uint j) {
        const uint4 v = samples[j];
        const float2 sbc = unpackHalf2(v.w);
        return placeWith(float4(unpackHalf2(v.x), unpackHalf2(v.y)), float3(unpackHalf2(v.z), sbc.x), sbc.y);
    }
};
Parts wholeOf(View view, uint2 xy) {
    const float4 s = view.s.Load(int3(xy, 0));
    // Below 0 its fourth channel is C (place_picture.slang), less. A view of light alone has the cover there otherwise.
    return placeWith(view.ow.Load(int3(xy, 0)), s.xyz, -s.w);
}
// The same as one light where the view keeps the pixel's gap and the overlay lies evenly over it: O has the gap then.
bool wholeWithGap(View view, uint2 xy, uint4* samples, bool even, out Parts p) {
    float3 gap;
    p = { float4(0), float4(0) };
    if ((g.flags >> 8 & 0x3fu) >= 40u && gapOf(samples, gap)) { p = wholeOf(view, xy); return true; }  // trial: PLD_LINEAR
    if (!even || !gapOf(samples, gap)) return false;
    p = wholeOf(view, xy);
    p.ow.xyz += gap;
    return true;
}
// What a view has at a pixel. A float4 prefix before the LUT supplies the linear background when there is no view. `even`: for whoever shows
// the pixel as it is, with an overlay that liesEven; without it it's the light, place by place.
Places contribution(View view, uint2 xy, bool even = false) {
    if (view.present == 0u) return everywhere({ float4(g.tables[0], g.tables[1], g.tables[2], 0), float4(0) });
    uint edge = view.edge.Load(int3(xy, 0));
    // Zero is an even pixel. So is an index past the store, which only a pixel its view left unwritten can
    // hold (outside what this fold said it reads): it must not become an address. One compare for both.
    if (edge - 1u >= view.records) return everywhere(wholeOf(view, xy));
    const StoredPlaces stored = { view.samples + 4u * (edge - 1u) };
    Places p;
    if (wholeWithGap(view, xy, stored.samples, even, p.at[0])) return everywhere(p.at[0]);
    p.apart = true;
    [ForceUnroll] for (uint j = 0; j < 4; ++j) p.at[j] = stored.place(j);
    return p;
}

// The same of a one-step exposure for a kernel that looks at the places one by one: its light as one, and where it keeps its samples.
Mean stepMean(View view, uint2 xy, OverlayRec ov, out StoredPlaces stored) {
    stored.samples = view.samples;
    if (view.present == 0u) return onlyOf({ float4(g.tables[0], g.tables[1], g.tables[2], 0), float4(0) });
    const uint edge = view.edge.Load(int3(xy, 0));
    if (edge - 1u < view.records) {
        stored.samples = view.samples + 4u * (edge - 1u);
        Parts p;
        return wholeWithGap(view, xy, stored.samples, liesEven(ov), p) ? onlyOf(p) : meanOf(stored, sampleShares(ov), 1.0);
    }
    return onlyOf(wholeOf(view, xy));
}
// The picture of a one-step exposure at a pixel, from its view and its overlay record (zeros where it has none).
float3 oneStep(View view, uint2 xy, uint4 overlay) {
    const OverlayRec ov = unpackOverlay(overlay);
    if (ov.a == 1.0) return srgbDecode(ov.o);
    StoredPlaces stored;
    const Mean mean = stepMean(view, xy, ov, stored);
    return closeRun(stored, 1.0, ov, mean);
}
