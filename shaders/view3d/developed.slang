// What a look makes of light, display-linear, for scene light in the air that shown light lies over: that has to be developed
// before the composite, which looks at a place's light before it lays anything shown over it. Under a finish's exposure as the composite
// does it (regions/compose_step.slang): the look sees the light by that, and gives it back without, for the finish multiplies the whole picture.
#pragma once
#include "../common/palladion/looks.slang"
static const uint DEVELOP_VIVID = 1u, DEVELOP_SOFT = 2u, DEVELOP_FILM = 3u, DEVELOP_ON_PQ = 3u;  // air.cpp's air_look; the last is added to the others
float3 developedAs(uint by, float3 light) {
    switch (by) {
    case DEVELOP_VIVID: return vividLook(light, 1.0);
    case DEVELOP_SOFT: return softLook(light, 1.0);
    case DEVELOP_FILM: return filmLook(light, 1.0, false);
    case DEVELOP_VIVID + DEVELOP_ON_PQ: return vividLook(light, PEAK_PQ);
    case DEVELOP_SOFT + DEVELOP_ON_PQ: return softLook(light, PEAK_PQ);
    default: return filmLook(light, PEAK_PQ, true);
    }
}
float3 developed(uint by, float3 light) {  // `by`: AirHead::look, with the exposure in its upper half where there is one
    // The half's bits as a float's. One under 2^-14, which is no such number, comes out larger: no light shows by either.
    const float exposed = by >> 16u != 0u ? asfloat((by >> 16u << 13u) + 0x38000000u) : 1.0;
    return developedAs(by & 0xffffu, light * exposed) / exposed;
}
