// What a pixel's samples show, from what a view has stored of them: for the passes that look at a picture after its light
// (edges_pick.slang, edges_store.slang). The stored form and what it comes to on the screen are place_picture.slang's.
//
// The includer has `uint shownLook()`, a view transform's number as the composite has it, 1 its own curve, its tables as
// ocioTableAt, `float exposureOfLook()`, the finish's exposure, and `float peakOfLook()`, the brightest that the display shows,
// in multiples of white.
#pragma once
#include "palladion/light_colour.slang"
#include "views.slang"
float srgbDecode1(float x) { return x <= 0.04045 ? x / 12.92 : pow((x + 0.055) / 1.055, 2.4); }
float3 srgbDecode(float3 v) { return float3(srgbDecode1(v.x), srgbDecode1(v.y), srgbDecode1(v.z)); }  // viewLight's
float shownReinhard(float x) { return clamp(x * (1.0 + x / 16.0) / (1.0 + x), 0.0, 1.0); }
float3 toneMap(float3 x) {  // regions/compose_step.slang's
    x *= exposureOfLook();
    if (shownLook() != 1u) return viewLight(shownLook(), x) / exposureOfLook();
    x = fromLight(x);
    return float3(shownReinhard(x.x), shownReinhard(x.y), shownReinhard(x.z)) / exposureOfLook();
}
#include "place_picture.slang"

// A sample's four words: O.r O.g, O.b W, S.r S.g, S.b C.
Parts partsOfWords(uint4 w) {
    const float2 last = unpackHalf2(w.w);
    return placeWith(float4(unpackHalf2(w.x), unpackHalf2(w.y)), float3(unpackHalf2(w.z), last.x), last.y);
}

// A pixel's as one, from what the view's two textures have of it: the fourth of `s` is -C where a sample keeps one (resolve_pixel.slang).
Parts partsOfPixel(float4 ow, float4 s) { return placeWith(ow, s.xyz, -s.w); }

// The colour that a viewer sees of a picture, in OKLab times 100, where a distance of 2 can just be seen. What is brighter than white
// lies above 100.
float3 shownLab(float3 picture) {
    const float3 c = clamp(picture * exposureOfLook(), 0.0, peakOfLook());
    const float3 m = pow(float3(dot(c, float3(0.4122214708, 0.5363325363, 0.0514459929)), dot(c, float3(0.2119034982, 0.6806995451, 0.1073969566)),
                                dot(c, float3(0.0883024619, 0.2817188376, 0.6299787005))), 1.0 / 3.0);
    return 100.0 * float3(dot(m, float3(0.2104542553, 0.7936177850, -0.0040720468)), dot(m, float3(1.9779984951, -2.4285922050, 0.4505937099)),
                          dot(m, float3(0.0259040371, 0.7827717662, -0.8086757660)));
}
// Such a colour in 32 bits, ten of them for how light it is.
static const uint3 kShownMost = uint3(1023u, 2047u, 2047u);
uint packShown(float3 lab) {
    const uint3 v = uint3(clamp(float3(lab.x * 10.0, (lab.y + 50.0) * 20.0, (lab.z + 50.0) * 20.0), 0.0, float3(kShownMost)) + 0.5);
    return v.x | v.y << 10u | v.z << 21u;
}
uint3 unpackShown(uint w) { return uint3(w & 1023u, w >> 10u & 2047u, w >> 21u); }
static const float3 kShownStep = float3(0.1, 0.05, 0.05);
