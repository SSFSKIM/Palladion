// The three looks of 3D light (cpp/ir/include/palladion/ir/look.h) as a screen 100 times as bright as white would show them: what
// bloom and halation start from, the same for every output. At a peak of 1 nothing of a lamp is above white, and the look that
// ends there takes its glow away.
//
// Display-linear light, white at 1, of scene light. Up to a middle grey, and on to white, it is the screen's own look but for its
// shoulder.
//
// Include as "palladion/look_light.slang". It has no push block and no module state.
#pragma once
#include "palladion/looks.slang"

static const uint LOOK_FILM = 0u, LOOK_VIVID = 1u, LOOK_SOFT = 2u;  // palladion.schema.Look

// Light before the look in sRGB's primaries, which flat colours have, and back.
float3 sceneInSrgb(float3 light) { return fromLight(light); }
float3 srgbInScene(float3 light) { return toLight(light); }

// No light gives a channel above this times its own largest over sRGB's primaries: what is dimmer than a level by it need not be asked. Found by
// 18 million lights: 2.008, 1.000 and 1.553, and of those that come out above white 1.465, 1.000 and 0.979 (`white`: only they count).
float lookMost(uint look, bool white) {
    if (look == LOOK_VIVID) return 1.01;
    return look == LOOK_SOFT ? (white ? 1.0 : 1.57) : (white ? 1.48 : 2.03);
}

float3 lookLight(uint look, float3 light) {
    if (look == LOOK_VIVID) return vividLook(light, PEAK_GLOW);
    return look == LOOK_SOFT ? softLook(light, PEAK_GLOW) : filmLook(light, PEAK_GLOW, false);
}
