// What a look makes of light, display-linear, for scene light in the air that shown light lies over: that has to be developed
// before the composite, which looks at a place's light before it lays anything shown over it.
#pragma once
#include "palladion/looks.slang"
static const uint DEVELOP_VIVID = 1u, DEVELOP_SOFT = 2u, DEVELOP_FILM = 3u;  // air.cpp's air_look
float3 developed(uint by, float3 light) {
    const float3 l = toLight(light);
    if (by == DEVELOP_VIVID) return vividLook(l, 1.0);
    return by == DEVELOP_FILM ? filmLook(l, 1.0, false) : softLook(l, 1.0);
}
