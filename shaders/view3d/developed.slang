// What a look makes of light, display-linear, for scene light in the air that shown light lies over: that has to be developed
// before the composite, which looks at a place's light before it lays anything shown over it. AgX's numbers are those of
// cpp/render/frame/colour/agx.ocio, multiplied out (whose they are: colour/NOTICE.md there); the other is
// shaders/frame/pbr_neutral.slang's.
#pragma once
#include "palladion/light_colour.slang"
static const uint DEVELOP_NEUTRAL = 1u, DEVELOP_AGX = 2u, DEVELOP_FILM = 3u;  // air.cpp's air_look
float3 developed(uint by, float3 c) {
    c = max(fromLight(c), 0.0);
    if (by == DEVELOP_NEUTRAL) {
        const float x = min(c.r, min(c.g, c.b));
        c -= x < 0.08 ? x - 6.25 * x * x : 0.04;
        const float peak = max(c.r, max(c.g, c.b)), start = 0.8 - 0.04, d = 1.0 - start;
        if (peak >= start) {
            const float shown = 1.0 - d * d / (peak + d - start);
            c = lerp(c * (shown / peak), float3(shown), 1.0 - 1.0 / (0.15 * (peak - shown) + 1.0));
        }
        return saturate(c);
    }
    const bool film = by == DEVELOP_FILM;
    // To Rec.2020 and AgX's own primaries, in stops; its curve; and back.
    static const float3x3 kIn = float3x3(0.544814746, 0.373787398, 0.0813978551, 0.140416948, 0.754137555, 0.105445497, 0.0888104196, 0.178871756, 0.732317824);
    static const float3x3 kOut = float3x3(1.12710058, -0.110606643, -0.0164939387, -0.141329763, 1.1578237, -0.0164939387, -0.141329763, -0.110606643, 1.25193641);
    static const float3x3 kFilmOut = float3x3(1.29171069, -0.259251839, -0.0324588477, -0.205037121, 1.23749597, -0.0324588477, -0.205037121, -0.259251839, 1.46428896);
    static const float3x3 kBack = float3x3(1.660491, -0.587641139, -0.0728498633, -0.124550475, 1.1328999, -0.0083494226, -0.0181507634, -0.100578898, 1.11872966);
    c = log2(max(mul(kIn, c), 1e-10));
    c = saturate((c - (film ? -12.969008 : -12.47393)) / 16.499999);
    float3 y = c * -17.86 + 78.01;
    y = y * c - 126.7, y = y * c + 92.06, y = y * c - 28.72, y = y * c + 4.361, y = y * c - 0.1718, y = y * c + 0.002857;
    y = film ? mul(kFilmOut, pow(max(y, 0.0), 1.2)) : mul(kOut, y);
    return saturate(mul(kBack, pow(max(y, 0.0), 2.2)));
}
