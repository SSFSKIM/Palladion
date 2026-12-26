// What a look makes of light: display-linear light over sRGB's primaries, white at 1, of scene light over Rec. 2020's
// (light_colour.slang), exposed. The one copy, for the composite (a view of shaders/frame/CMakeLists.txt's list), for the light
// that is developed before it (view3d/developed.slang) and for what bloom starts from (look_light.slang).
//
// `peak` is the brightest that the display shows, in multiples of white; each use gives a constant. `film` is the look film,
// version 2, whose definition is docs/doperpowers/specs/2026-12-25-c4-film-look.md: what a step here means, and why, stands there.
// The numbers of AgX are those of cpp/render/frame/colour/agx.ocio, multiplied out (whose they are: colour/NOTICE.md there).
//
// Include as "palladion/looks.slang". It has no push block and no module state. A guard and not #pragma once: pld-ocio-views
// copies it.
#ifndef PALLADION_LOOKS
#define PALLADION_LOOKS
#include "light_colour.slang"

static const float PEAK_PQ = 1000.0 / 203.0, PEAK_GLOW = 100.0;

// AgX's curve on four channels, to the power 1 / 2.2: up to a middle grey the one of an ordinary screen, and above it, on one
// that is brighter, a curve which leaves that grey as steeply and nears the peak.
struct AgxCurve {
    float power, low;           // of the ordinary one: what the polynomial is raised to, and where its 16.499999 stops begin
    float peak, slope, room;    // of the longer one: the exponent of x / 0.18, and the peak over what 0.18 comes to, less 1
};
float4 agx(AgxCurve c, float4 x) {
    const float4 l = log2(x), t = saturate((l - c.low) * (1.0 / 16.499999));
    float4 y = t * -17.86 + 78.01;
    y = y * t - 126.7, y = y * t + 92.06, y = y * t - 28.72, y = y * t + 4.361, y = y * t - 0.1718, y = max(y * t + 0.002857, 0.0);
    if (c.power != 1.0) y = pow(y, c.power);
    if (c.peak == 1.0) return y;
    const float4 z = exp2(c.slope * (l + 2.4739312));
    return select(x > 0.18, pow(c.peak * z / (z + c.room), 1.0 / 2.2), y);
}
AgxCurve filmCurve(float peak) {
    if (peak == PEAK_PQ) return { 1.2, -12.969008, PEAK_PQ, 0.880816295, 21.92832 };
    if (peak == PEAK_GLOW) return { 1.2, -12.969008, PEAK_GLOW, 0.844213988, 464.444896 };
    return { 1.2, -12.969008, 1.0, 0.0, 0.0 };
}
AgxCurve softCurve(float peak) {
    if (peak == PEAK_PQ) return { 1.0, -12.47393, PEAK_PQ, 0.828911104, 21.9283212 };
    if (peak == PEAK_GLOW) return { 1.0, -12.47393, PEAK_GLOW, 0.794465718, 464.444921 };
    return { 1.0, -12.47393, 1.0, 0.0, 0.0 };
}
float3 agxInset(float3 light) {
    const float3 l = max(light, 0.0);
    return float3(dot(l, float3(0.85662715, 0.09512124, 0.048251606)), dot(l, float3(0.13731897, 0.76124199, 0.10143904)), dot(l, float3(0.11189821, 0.076799419, 0.81130237)));
}

float3 softLook(float3 light, float peak) {
    const float3 v = agx(softCurve(peak), float4(max(agxInset(light), 1e-10), 1.0)).xyz;
    const float3 o = pow(max(float3(dot(v, float3(1.1271006, -0.11060664, -0.016493939)), dot(v, float3(-0.14132976, 1.1578237, -0.016493939)),
                                    dot(v, float3(-0.14132976, -0.11060664, 1.2519364))), 0.0), 2.2);
    return clamp(fromLight(o), 0.0, peak);
}

// Khronos PBR Neutral, by its specification (https://github.com/KhronosGroup/ToneMapping/tree/main/PBR_Neutral, Apache-2.0), with the
// display's peak in the place of its white. It is defined over sRGB's primaries.
float3 vividLook(float3 light, float peak) {
    float3 c = max(fromLight(light), 0.0);
    const float low = min(c.x, min(c.y, c.z)), start = 0.8 - 0.04;
    c -= low < 0.08 ? low - 6.25 * low * low : 0.04;
    const float top = max(c.x, max(c.y, c.z));
    if (top >= start) {
        const float d = peak - start, to = peak - d * d / (top + d - start);
        c = lerp(c * (to / top), float3(to), 1.0 - 1.0 / (0.15 * (top - to) + 1.0));
    }
    return clamp(c, 0.0, peak);
}

float easeLook(float x) { const float u = saturate(x); return u * u * (3.0 - 2.0 * u); }
// `wide`: the picture may use Display P3's primaries.
float3 filmLook(float3 light, float peak, bool wide) {
    const float3 own = fromLight(light), c = max(own, 0.0);
    const float m = max(max(c.x, c.y), max(c.z, 1e-10));
    const float4 v = agx(filmCurve(peak), max(float4(agxInset(light), m), 1e-10));
    // The saturation and the outset in one; `u.w` is what a grey of this light comes to.
    const float4 u = pow(max(float4(dot(v.xyz, float3(1.2917107, -0.25925184, -0.032458848)), dot(v.xyz, float3(-0.20503712, 1.237496, -0.032458848)),
                                    dot(v.xyz, float3(-0.20503712, -0.25925184, 1.464289)), v.w), 0.0), 2.2);
    const float3 film = clamp(fromLight(u.xyz), 0.0, peak);
    const float t = max(u.w, max(film.x, max(film.y, film.z)));
    const float far = max(m - 1.0, 0.0), held = 0.75 - 0.25 * easeLook(far);
    const float share = held * easeLook((t - 0.12) * (1.0 / 0.43));
    if (!wide && !(share > 0.0)) return film;
    const float3 q = c / m;
    const float pale = 1.0 / (1.0 + 0.06 * far);  // what is left of the colour
    const float3 s = sqrt(q);
    const float above = s.y - s.z, wideOf = s.x - s.z;
    const float hue = s.y > s.x && wideOf > 0.0 ? 2.0 - wideOf / above : above / max(wideOf, 1e-9);
    const float skin = easeLook((hue - 0.06) * (1.0 / 0.3)) * easeLook((1.3 - hue) * (1.0 / 0.8)) * easeLook(s.z * 5.0);
    float3 look = film + (share * (1.0 - skin)) * (t * (1.0 + (q - 1.0) * pale) - film);
    if (wide) {
        const float past = -min(own.x, min(own.y, own.z));
        if (past > 0.0) {
            const float3 p3 = max(float3(dot(own.xy, float2(0.82246197, 0.17753803)), dot(own.xy, float2(0.033194199, 0.9668058)), dot(own, float3(0.017082631, 0.072397441, 0.91051993))), 0.0);
            const float3 d = float3(dot(p3.xy, float2(1.2249402, -0.22494018)), dot(p3.xy, float2(-0.042056955, 1.042057)), dot(p3, float3(-0.019637555, -0.078636046, 1.0982736)));
            look += (held * past / (past + 0.05 * m) * t * pale / m) * (d - c);
        }
    }
    return look;
}
#endif
