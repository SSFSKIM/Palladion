// What a look makes of light, display-linear, for scene light in the air that shown light lies over: that has to be developed
// before the composite, which looks at a place's light before it lays anything shown over it.
#pragma once
#include "palladion/looks.slang"
static const uint DEVELOP_VIVID = 1u, DEVELOP_SOFT = 2u, DEVELOP_FILM = 3u, DEVELOP_ON_PQ = 3u;  // air.cpp's air_look; the last is added to the others
float3 developed(uint by, float3 light) {
    const float3 l = toLight(light);
    switch (by) {
    case DEVELOP_VIVID: return vividLook(l, 1.0);
    case DEVELOP_SOFT: return softLook(l, 1.0);
    case DEVELOP_FILM: return filmLook(l, 1.0, false);
    case DEVELOP_VIVID + DEVELOP_ON_PQ: return vividLook(l, PEAK_PQ);
    case DEVELOP_SOFT + DEVELOP_ON_PQ: return softLook(l, PEAK_PQ);
    default: return filmLook(l, PEAK_PQ, true);
    }
}
