#pragma once
#include "palladion/light_colour.slang"
// A sample's light, `s` with its C in `sent`, over `ow` of its own, where things before it bring the whole to `now`. By root
// I4's rule what shows there says how much is seen of light beyond its cover, and that takes what stands before the light
// for what is behind it: the light is made what gives the picture that it has over its own. Without this a glow on paper
// is three times as strong where a pane of glass is before it.
void overItsOwn(inout float3 s, inout float sent, float4 ow, float4 now) {
    const float y = lightLuminance(s);
    if (!(sent > 0.0) || !(y > 0.0)) return;
    const float o = saturate(sent / y), W = ow.w;
    // x / (1 + x) for the look, which is not known here.
    const float3 alone = s / (1.0 + s / max(o, 1e-4)), covering = W > 1e-4 ? s / (1.0 + s / W) : float3(0);
    const float3 was = lerp(alone, covering, saturate(ow.rgb / max(1.0 - W, 1e-4))), is = lerp(alone, covering, saturate(now.rgb / max(1.0 - now.w, 1e-4)));
    s *= clamp((was + 1e-6) / (is + 1e-6), 0.0, 8.0);
    const float then = lightLuminance(s);
    sent = saturate(o * then / y) * then;
}
// The C of a pixel's four samples together, each as a stored view has it (a, b, its light's C, 0 where it keeps none). Beside one that keeps one, one that
// keeps none is sent at the cover that it has: a black wall behind a pane's light.
float sentOfAll(uint4 words[4]) {
    float sum = 0.0, others = 0.0;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        const float2 last = unpackHalf2(words[s].w);
        if (last.y > 0.0) sum += 0.25 * last.y;
        else others += 0.25 * unpackHalf2(words[s].y).y * lightLuminance(float3(unpackHalf2(words[s].z), last.x));
    }
    return sum > 0.0 ? sum + others : 0.0;
}
