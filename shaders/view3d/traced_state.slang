// What a sum of light holds beside the light, by places of eight by eight pixels (cpp/render/traced/src/traced.cpp has the same).
// The includer has palladion/light_colour.slang.
#pragma once
static const uint kDispatches = 4u;      // that a node's samples are made in
static const uint kGroupsAcross = 256u;  // of each of them
// What of a sample is looked at to say by how much a sum may be off: light, and what is shown beside it in display-linear light.
float brightness(float3 light, float3 shown) { return lightLuminance(light) + dot(shown, float3(0.2126, 0.7152, 0.0722)); }
// A sum over a pixel's samples, whose quarters take turns.
struct Quarters {
    float4 of[4];          // light, and how many samples have met some; or what is shown as written
};
struct Patch {
    float off;             // by how many codes of 255 a pixel here may be off, the root of the mean square; 0: by none
    float round;           // the most that it is here and in the eight places round it
    uint samples;          // that each of its pixels has
};
struct State {
    float level;           // to how many codes the next node's samples bring the places that are further off
    float worst;           // of the places that are off at all, one in a thousand is by more than this
    float whole;           // and the root of the mean square over these
    float samples;         // that a pixel has, in the mean
    uint places;           // how many are off at all
    uint parts;            // nodes so far
    uint pad[2];
};
struct After { float worst, samples; };  // as they were after a node: these come after a State, one for each
// Places by how far off they are: so many bins to a doubling, from a 32nd of a code on.
static const uint kBins = 256u, kBinsEach = 16u;
uint binOf(float off) { return uint(clamp((log2(off) + 5.0) * float(kBinsEach), 0.0, float(kBins - 1u))); }
float binTop(uint bin) { return exp2(float(bin + 1u) / float(kBinsEach) - 5.0); }
struct More {              // a place that gets samples
    uint place, first, count, pad;
};
struct Work {
    uint count;            // of the places that get some
    uint samples[2];       // of all pixels, summed as below
    uint pad;
    uint4 groups[kDispatches];  // three words of each indirect dispatch
    uint off[kBins];       // how many places are so far off
    uint round[kBins];     // with those round them: how many
    uint low[kBins], high[kBins];  // and their samples a pixel, summed in two halves: below 4096, and in 4096ths
};
