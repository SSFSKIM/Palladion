// Radiance in a word: nine bits a colour and five for their exponent, as the shared-exponent texture format has them.
#pragma once
uint packRadiance(float3 c) {
    c = clamp(c, 0.0, 65408.0);
    const float top = max(max(c.r, c.g), c.b);
    int e = top > 0.0 ? max(int(asuint(top) >> 23) - 127, -16) + 1 : -15;
    if (uint(top * asfloat(uint(9 - e + 127) << 23) + .5) == 512u) ++e;
    const uint3 m = uint3(c * asfloat(uint(9 - e + 127) << 23) + .5);
    return m.x | m.y << 9 | m.z << 18 | uint(e + 15) << 27;
}
float3 radianceOf(uint w) { return float3(uint3(w, w >> 9, w >> 18) & 511u) * asfloat(uint(int(w >> 27) - 24 + 127) << 23); }
