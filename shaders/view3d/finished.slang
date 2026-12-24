// A pixel's finished light as a view stores it, and how it shows: the one file that knows the stored form (y10.v1) for the
// passes that look at a picture after its light (edges_pick.slang) and for the tiles' ranges that a resolve leaves them.
//
// Display-linear light is `o`, already weighted; `s` is radiance and `w` the weight of what has it, which the look turns
// into light together (regions/compose_step.slang, closeRun).
#pragma once
#include "views.slang"
struct Finished {
    float3 o;
    float w;
    float3 s;
};
Finished finishedOf(float4 ow, float3 s) {
    Finished f;
    f.o = ow.rgb, f.w = ow.w, f.s = s;
    return f;
}
Finished loadFinished(Texture2D<float4> ow, Texture2D<float4> s, int2 p) { return finishedOf(ow.Load(int3(p, 0)), s.Load(int3(p, 0)).rgb); }

float shownDecode(float x) { return x <= 0.04045 ? x / 12.92 : pow((x + 0.055) / 1.055, 2.4); }
float shownReinhard(float x) { return clamp(x * (1.0 + x / 16.0) / (1.0 + x), 0.0, 1.0); }
// What the look makes of radiance, in display-linear light. `look`: a view transform's number as the composite has it, 1 its
// own curve; its tables are ocioTableAt's.
float3 shownLight(float3 x, uint look) {
    if (look == 1u) return float3(shownReinhard(x.x), shownReinhard(x.y), shownReinhard(x.z));
    const float3 e = ocioViewTransform(look, x);
    return float3(shownDecode(e.x), shownDecode(e.y), shownDecode(e.z));
}
// The colour that a viewer sees, in OKLab times 100, where a distance of 2 can just be seen.
float3 shownLab(Finished f, uint look) {
    float3 c = f.o;
    if (f.w > 0.0) c += f.w * shownLight(f.s / f.w, look);
    c = saturate(c);
    const float3 m = pow(float3(dot(c, float3(0.4122214708, 0.5363325363, 0.0514459929)), dot(c, float3(0.2119034982, 0.6806995451, 0.1073969566)),
                                dot(c, float3(0.0883024619, 0.2817188376, 0.6299787005))), 1.0 / 3.0);
    return 100.0 * float3(dot(m, float3(0.2104542553, 0.7936177850, -0.0040720468)), dot(m, float3(1.9779984951, -2.4285922050, 0.4505937099)),
                          dot(m, float3(0.0259040371, 0.7827717662, -0.8086757660)));
}

// Such a colour in 32 bits, ten of them for how light it is.
static const uint3 kShownMost = uint3(1023u, 2047u, 2047u);
uint3 shownSteps(float3 lab) { return uint3(clamp(float3(lab.x * 10.0, (lab.y + 50.0) * 20.0, (lab.z + 50.0) * 20.0), 0.0, float3(kShownMost)) + 0.5); }
uint packShown(uint3 v) { return v.x | v.y << 10u | v.z << 21u; }
uint3 unpackShown(uint w) { return uint3(w & 1023u, w >> 10u & 2047u, w >> 21u); }
static const float3 kShownStep = float3(0.1, 0.05, 0.05);

// The least and the most of each of the three over some pixels: x the most, y how far the least lies below the greatest
// number there is. So both grow, and two zeros are of no pixel.
uint2 shownRange(uint3 v) { return uint2(packShown(v), packShown(kShownMost - v)); }
uint2 joinRanges(uint2 a, uint2 b) { return uint2(packShown(max(unpackShown(a.x), unpackShown(b.x))), packShown(max(unpackShown(a.y), unpackShown(b.y)))); }
// How far apart the ends of a range are; 0 of none.
float rangeApart(uint2 r) {
    if (all(r == 0u)) return 0.0;
    return length((float3(unpackShown(r.x)) - float3(kShownMost - unpackShown(r.y))) * kShownStep);
}
