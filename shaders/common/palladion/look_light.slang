// The three looks of 3D light (cpp/ir/include/palladion/ir/look.h) as a screen 100 times as bright as white would show them: what
// bloom and halation start from, the same for every output. At a peak of 1 nothing of a lamp is above white, and the look that
// ends there takes its glow away.
//
// Display-linear light, white at 1, of scene light. Up to a middle grey, and on to white, it is the screen's own look but for its
// shoulder. spikes/c4-camera/film.py has the formula for any peak (`shown`); this leaves one factor of it out, which at this peak
// moves nothing by more than 0.4%.
//
// Include as "palladion/look_light.slang". It has no push block and no module state.
#pragma once

static const uint LOOK_FILM = 0u, LOOK_VIVID = 1u, LOOK_SOFT = 2u;  // palladion.schema.Look
static const float LOOK_PEAK = 100.0;
// No light x gives a channel above this times x's largest: what is dimmer than a level by it need not be asked.
static const float LOOK_MOST = 2.0;

// Light before the look in sRGB's primaries, which flat colours have, and back: the one place that knows which it has.
float3 sceneInSrgb(float3 light) { return light; }
float3 srgbInScene(float3 light) { return light; }

float3 vividLight(float3 light) {
    const float kStart = 0.76, kDesaturation = 0.15;
    float3 c = max(light, 0.0);
    const float low = min(c.x, min(c.y, c.z));
    c -= low < 0.08 ? low - 6.25 * low * low : 0.04;
    const float top = max(c.x, max(c.y, c.z));
    if (top >= kStart) {
        const float d = LOOK_PEAK - kStart;
        const float to = LOOK_PEAK - d * d / (top + d - kStart);
        c = lerp(c * (to / top), float3(to), 1.0 - 1.0 / (kDesaturation * (top - to) + 1.0));
    }
    return clamp(c, 0.0, LOOK_PEAK);
}

// One channel of AgX: its curve up to a middle grey, and from there on one that leaves it as steeply and ends at the peak.
float agxLight(float x, float power, float low, float high, float n, float shoulder) {
    if (x > 0.18) {
        const float z = pow(x, n);
        return pow(LOOK_PEAK * z / (z + shoulder), 1.0 / 2.2);
    }
    const float t = saturate((log2(x) - low) / (high - low));
    const float y = 0.002857 + t * (-0.1718 + t * (4.361 + t * (-28.72 + t * (92.06 + t * (-126.7 + t * (78.01 + t * -17.86))))));
    return pow(max(y, 0.0), power);
}

float3 lookLight(uint look, float3 light) {
    if (look == LOOK_VIVID) return vividLight(light);
    const float3 wide = max(float3(dot(light, float3(0.6274039, 0.32928303, 0.043313066)),    // to Rec.2020's primaries
                                   dot(light, float3(0.06909729, 0.9195404, 0.011362316)),
                                   dot(light, float3(0.016391439, 0.08801331, 0.89559525))), 0.0);
    const float3 x = max(float3(dot(wide, float3(0.85662715, 0.09512124, 0.048251606)),       // AgX's inset
                                dot(wide, float3(0.13731897, 0.761242, 0.10143904)),
                                dot(wide, float3(0.11189821, 0.07679942, 0.81130237))), 1e-10);
    float3 c;
    if (look == LOOK_SOFT) {
        c = float3(agxLight(x.x, 1.0, -12.47393, 4.026069, 0.79446572, 118.92516), agxLight(x.y, 1.0, -12.47393, 4.026069, 0.79446572, 118.92516),
                   agxLight(x.z, 1.0, -12.47393, 4.026069, 0.79446572, 118.92516));
    } else {
        const float3 v = float3(agxLight(x.x, 1.2, -12.969008, 3.530991, 0.84421399, 109.20055), agxLight(x.y, 1.2, -12.969008, 3.530991, 0.84421399, 109.20055),
                                agxLight(x.z, 1.2, -12.969008, 3.530991, 0.84421399, 109.20055));
        c = float3(dot(v, float3(1.141732, -0.128736, -0.012996)), dot(v, float3(-0.038268, 1.051264, -0.012996)),  // film's saturation
                   dot(v, float3(-0.038268, -0.128736, 1.167004)));
    }
    const float3 o = pow(max(float3(dot(c, float3(1.1271006, -0.11060664, -0.016493939)), dot(c, float3(-0.14132976, 1.1578237, -0.016493939)),
                                    dot(c, float3(-0.14132976, -0.11060664, 1.2519364))), 0.0), 2.2);
    return clamp(float3(dot(o, float3(1.660491, -0.58764114, -0.07284986)), dot(o, float3(-0.12455047, 1.1328999, -0.0083494226)),
                        dot(o, float3(-0.018150763, -0.1005789, 1.1187297))), 0.0, LOOK_PEAK);
}
