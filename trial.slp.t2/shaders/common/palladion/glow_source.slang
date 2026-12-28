// The small picture that the finish's bloom and halation start from (shaders/loop/finish_spread.slang), for whoever writes a
// frame's composed light: one record of three words for each 4x4 pixels, row by row, ceil(width / 4) of them a row.
//
//   glowOf    what of a light glows. Taken of each class of samples, or of each pixel where that is all there is, and before any
//             mean: of the mean a light smaller than a cell would not glow, and a larger one would flicker as it moves.
//   GlowCell  adds up a cell's 16 pixels, each by the mean of its classes, and gives the record. A pixel past the picture's edge
//             adds nothing, and the cell is still divided by 16: outside there is no light.
//
//   word 0, 1  the mean over the cell, as halves: red and green, blue and halation's
//   word 2     where in the cell the light sits (its centre) and how it is spread there, weighted by the largest channel and
//              halation's together. Without it a small light's glow stays where it is while the light crosses a cell, and then
//              jumps, by up to 25 of 255 codes. 0 says the cell's middle, no spread: the plain mean.
//
// A veil (finish.h, "The veil") starts from as many records again, which lie after the others: glareOf of the light itself, before any
// look, and nothing in the fourth number.
//
// Include as "palladion/glow_source.slang". It has no push block and no module state.
#pragma once
#include "../../tier1/half16.slang"

static const uint GLOW_CELL = 4u, GLOW_WORDS = 3u;

// How much of what lies `over` the level glows of a thing that is lit (`soft`: how much of the light is such a thing's). A sunlit wall
// or floor is 1 or 2 over it and a lamp 10 to 100: beginning as its square, the first hardly glows, however large it is, and leaves dark
// words before it dark, while a lamp keeps nearly all.
static const float GLOW_KNEE = 4.0;
float glowBegins(float over) { return over * over / (over + GLOW_KNEE); }

// `light`: display-linear, white at 1, exposure in it. `level`: above which it glows; 0, all of it does. Red, green and blue are
// bloom's, the fourth is halation's, which only what is above white gives.
// A channel that is no number gives none: one such pixel would light the whole frame.
float glowChannel(float x) { return (asuint(x) & 0x7fffffffu) > 0x7f800000u ? 0.0 : clamp(x, -65504.0, 65504.0); }
float3 glowNumbers(float3 v) {
    if (abs(v.x) + abs(v.y) + abs(v.z) <= 65504.0) return v;  // nearly always; false where one of them is no number
    return float3(glowChannel(v.x), glowChannel(v.y), glowChannel(v.z));
}
float4 glowOf(float3 light, float level, float soft = 0.0) {
    const float3 l = glowNumbers(light);
    const float m = max(max(l.x, l.y), l.z);
    if (!(m > level)) return float4(0.0);
    return float4(l * (lerp(m - level, glowBegins(m - level), soft) / m), max(m - max(level, 1.0), 0.0));
}

// What of a light veils the picture: what is shown brighter than white, by how much of it is, as the light that it is. `shown`: as
// it glows, after a look that ends far above white; `light`: before it.
float4 glareOf(float3 shown, float3 light) {
    const float m = max(max(shown.x, shown.y), shown.z);
    if (!(m > 1.0)) return float4(0.0);
    const float3 l = glowNumbers(light);
    return float4(max(l, 0.0) * (1.0 - 1.0 / m), 0.0);
}

// Of a record: the light, how far (px) its centre is from the cell's middle, and its spread about that centre (px squared):
// across, down, and the two together.
struct GlowLight {
    float4 mean;
    float2 centre;
    float3 spread;
}

static const float GLOW_CENTRE = 1.5 / 127.0, GLOW_SPREAD = 2.25 / 31.0;  // a step of each
int glowStep(float v, float step, float most) { return int(floor(clamp(v / step, -most, most) + 0.5)); }

struct GlowCell {
    float4 sum;
    float weight;
    float2 first;   // the pixels' places from the cell's middle, weighted, and their squares
    float3 second;

    __init() {
        sum = float4(0.0);
        weight = 0.0;
        first = float2(0.0);
        second = float3(0.0);
    }
    // `at`: the pixel's place in the cell, 0 to 3 each way.
    [mutating] void add(uint2 at, float4 glow) {
        const float2 p = float2(at) - 1.5;
        const float w = max(max(max(glow.x, glow.y), glow.z), 0.0) + glow.w;
        sum += glow;
        weight += w;
        first += w * p;
        second += w * float3(p * p, p.x * p.y);
    }
    uint3 record() {
        uint place = 0u;
        if (weight > 0.0) {
            const float2 c = first / weight;
            const float3 s = second / weight - float3(c * c, c.x * c.y);
            place = (uint(glowStep(c.x, GLOW_CENTRE, 127.0)) & 0xffu) | (uint(glowStep(c.y, GLOW_CENTRE, 127.0)) & 0xffu) << 8 |
                    uint(glowStep(max(s.x, 0.0), GLOW_SPREAD, 31.0)) << 16 | uint(glowStep(max(s.y, 0.0), GLOW_SPREAD, 31.0)) << 21 |
                    (uint(glowStep(s.z, GLOW_SPREAD, 31.0)) & 0x3fu) << 26;
        }
        const float4 mean = sum * (1.0 / 16.0);
        return uint3(packHalf2(mean.x, mean.y), packHalf2(mean.z, mean.w), place);
    }
}

GlowLight unpackGlow(uint3 record) {
    GlowLight g;
    g.mean = float4(unpackHalf2(record.x), unpackHalf2(record.y));
    const int w = int(record.z);
    g.centre = float2(float((w << 24) >> 24), float((w << 16) >> 24)) * GLOW_CENTRE;
    g.spread = float3(float(record.z >> 16 & 31u), float(record.z >> 21 & 31u), float(w >> 26)) * GLOW_SPREAD;
    return g;
}
