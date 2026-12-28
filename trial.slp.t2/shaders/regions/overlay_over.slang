// The overlay over what lies behind it, the one copy: of the composite's steps and of engine.over2d. It is laid on in
// sRGB-encoded values, as design tools and browsers do.
#pragma once
float srgbEncode1(float x) {
    float a = abs(x);
    float e = a <= 0.0031308 ? 12.92 * a : 1.055 * pow(a, 1.0 / 2.4) - 0.055;
    return x < 0.0 ? -e : e;
}
float srgbDecode1(float x) {
    float a = abs(x);
    float d = a <= 0.04045 ? a / 12.92 : pow((a + 0.055) / 1.055, 2.4);
    return x < 0.0 ? -d : d;
}
float3 srgbEncode(float3 v) { return float3(srgbEncode1(v.x), srgbEncode1(v.y), srgbEncode1(v.z)); }
float3 srgbDecode(float3 v) { return float3(srgbDecode1(v.x), srgbDecode1(v.y), srgbDecode1(v.z)); }

// Premultiplied encoded colour `o` with coverage `a`, over the light `B`: as light. The sum of an overlay that adds light goes
// to white at the highest, or stays at what was there if that is brighter; `above`, of an overlay whose own light may pass white,
// it goes on.
[ForceInline] float3 overlayOver(float3 o, float a, float3 B, bool above) {
    const float3 below = srgbEncode(B);
    const float3 sum = o + (1.0 - a) * below;
    return srgbDecode(!above && any(o > a) ? min(sum, select(B > 1.0, max(below, 1.0), float3(1.0))) : sum);
}
