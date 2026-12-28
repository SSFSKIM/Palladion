// What a look makes of light, display-linear, for scene light in the air that shown light lies over: that has to be developed
// before the composite, which looks at a place's light before it lays anything shown over it. Under a finish's exposure as the composite
// does it (regions/compose_step.slang): the look sees the light by that, and gives it back without, for the finish multiplies the whole picture.
#pragma once
#include "../common/palladion/looks.slang"
static const uint DEVELOP_VIVID = 1u, DEVELOP_SOFT = 2u, DEVELOP_FILM = 3u, DEVELOP_ON_PQ = 3u;  // air.cpp's air_look; the last is added to the others
// Each look stands here once: a kernel that lays the air over something at many places holds as many copies of all this.
float3 developedAs(uint by, float3 light) {
    const bool pq = by > DEVELOP_ON_PQ;
    const float peak = pq ? PEAK_PQ : 1.0;
    switch (pq ? by - DEVELOP_ON_PQ : by) {
    case DEVELOP_VIVID: return vividLook(light, peak);
    case DEVELOP_SOFT: return softLook(light, peak);
    default: return filmLook(light, peak, pq);
    }
}
float3 developed(uint by, float3 light) {  // `by`: AirHead::look, with the exposure in its upper half where there is one
    // The half's bits as a float's. One under 2^-14, which is no such number, comes out larger: no light shows by either.
    const float exposed = by >> 16u != 0u ? asfloat((by >> 16u << 13u) + 0x38000000u) : 1.0;
    return developedAs(by & 0xffffu, light * exposed) / exposed;
}
