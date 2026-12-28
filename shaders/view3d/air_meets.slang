// How light meets what is shown as it is within a sample, for whatever lays the air over something (air.slang, air_knots.slang).
#pragma once
#include "../common/palladion/light_colour.slang"
#include "developed.slang"
// Where scene light and what is shown as it is share a sample (root I4, the picture at a place of the pixel): `O` of the
// latter, `S` of the light, whose content covers `W` of the sample and was sent at a cover of `o`; the light is developed as
// before black and as before white, and what is there says how much of each.
struct AirMeets {
    float3 black, white;
    float open;  // 1 / (1 - W)
    float3 over(float3 O) { return O + lerp(black, white, saturate(O * open)); }
};
AirMeets airMeets(uint look, float3 S, float W, float o) {
    AirMeets m;
    m.black = m.white = float3(0), m.open = 1.0 / max(1.0 - W, 1e-6);
    if (!any(S > 0.0)) return m;
    const uint times = W > 1e-4 && abs(o - W) >= 1e-4 ? 2u : 1u;
    [loop] for (uint i = 0; i < times; ++i) {  // by one copy of the looks
        const float by = i == 0u ? max(o, 1e-6) : W;
        const float3 c = by * developed(look, S / by);
        if (i == 0u) m.black = c;
        if (W > 1e-4) m.white = c;
    }
    return m;
}
