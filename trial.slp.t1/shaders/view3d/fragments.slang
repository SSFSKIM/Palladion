// The see-through fragments of a pixel, four words each as their raster shaded them:
//   the draw in the upper half; the opacity of a surface, or for a card kCard and the finer bits of its colour; and the
//   samples that it shows in in the lowest four bits;
//   the depth at the pixel's middle;
//   the depth's slopes; of a card, whose plane's record has them, its element of the drawing and its opacity, a half;
//   the straight colour.
// The first kNear of a pixel have places of their own, in blocks of 8 x 4 pixels, as the pixels' heads and counts are; the
// others hang on a list in the pool, eight words each: the link, and from the fifth on the four.
#pragma once
static const uint kNear = 4u;  // abi.h's; fewer than a list of csLists has
static const uint kCard = 16u;
// The root of a surface's opacity in eleven bits; none and all of it exactly. What many faint layers let through is off by
// less than half a step of 8 bits.
uint packOpacity(float alpha) { return uint(sqrt(saturate(alpha)) * 2047.0 + 0.5) << 5; }
float opacityOf(uint w) { const float root = float(w >> 5 & 2047u) * (1.0 / 2047.0); return root * root; }
uint cellOf(uint2 p, uint width) { return 32u * ((p.y >> 2) * ((width + 7u) >> 3) + (p.x >> 3)) + 8u * (p.y & 3u) + (p.x & 7u); }
uint cellCount(uint2 size) { return 32u * ((size.x + 7u) >> 3) * ((size.y + 3u) >> 2); }
// The first word of place k.
uint placeAt(uint cell, uint k) { return 4u * (32u * ((cell >> 5) * kNear + k) + (cell & 31u)); }
uint placeWords(uint2 size) { return 4u * kNear * cellCount(size); }  // before the pool
// The colour's square root as three mantissas of nine bits and one exponent: as even to the eye as the encoded picture is,
// where shares of the largest component would leave the others a step of it.
float powerOfTwo(int e) { return asfloat(uint(e + 127) << 23); }  // exactly, which exp2 is not everywhere
// The mantissas have `finer` bits more; e is the exponent that they share.
uint3 rootsOf(float3 light, int finer, out int e, int least = 0) {
    const float3 c = sqrt(clamp(light, 0.0, 65024.0));
    const float most = max(c.r, max(c.g, c.b));
    e = max(least - 16, int(asuint(most) >> 23) - 127) + 16;
    float unit = powerOfTwo(e - 24 - finer);
    if (uint(most / unit + 0.5) == 512u << finer) unit *= 2.0, ++e;
    return uint3(c / unit + 0.5);
}
uint packRoots(uint3 m, int e) { return m.r | m.g << 9 | m.b << 18 | uint(e) << 27; }
uint3 rootsIn(uint w) { return uint3(w & 511u, w >> 9 & 511u, w >> 18 & 511u); }
uint packLight(float3 light) {
    int e;
    const uint3 m = rootsOf(light, 0, e);
    return packRoots(m, e);
}
// A surface may show a colour as it is, display-linear, where its draw sends light: a painted one (palladion.shader's Answer).
// No light's exponent is over 24, so the last seven say it: they stand for 14, far finer than a step of 8 bits, to 20.
static const uint kLastOfLight = 24u;
static const int kShownFrom = 14, kShownMore = 11;
static const float kMostShown = 1000.0;  // times white, which blooms
uint packShown(float3 colour) {
    int e;
    const uint3 m = rootsOf(min(colour, kMostShown), 0, e, kShownFrom);
    return packRoots(m, e + kShownMore);
}
bool isShown(uint w) { return w >> 27 > kLastOfLight; }
float3 unpackLight(uint w) {
    const float3 c = float3(rootsIn(w)) * powerOfTwo(int(w >> 27) - (isShown(w) ? 24 + kShownMore : 24));
    return c * c;
}
// A card shows the colours that its author states, so its mantissas have three bits more, as fine as halves. They lie in its
// first word, above kCard.
void packCardLight(float3 light, out uint fine, out uint word) {
    int e;
    const uint3 m = rootsOf(light, 3, e), low = m & 7u;
    fine = (low.r | low.g << 3 | low.b << 6) << 5;
    word = packRoots(m >> 3, e);
}
float3 unpackCardLight(uint first, uint word) {
    const float3 c = float3(rootsIn(word) << 3 | uint3(first >> 5, first >> 8, first >> 11) & 7u) * powerOfTwo(int(word >> 27) - 27);
    return c * c;
}
// The slopes as shares of the depth, so that halves hold them wherever the surface is. Of one seen almost from its edge the
// depth at the pixel's middle may lie beyond every sample's, even below zero.
static const float kSlopeUnit = 16.0;
float slopeUnit(float z) { return max(abs(z), 1e-12) / kSlopeUnit; }
uint packSlopes(float z, float2 slope) { return packHalf2(slope.x / slopeUnit(z), slope.y / slopeUnit(z)); }
float2 unpackSlopes(float z, uint w) { return unpackHalf2(w) * slopeUnit(z); }
