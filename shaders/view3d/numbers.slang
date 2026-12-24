// The see-through fragments of a pixel, four words each as their raster shaded them:
//   the draw in the upper half, kCard for a card's, and the samples that it shows in in the lowest four bits;
//   the depth at the pixel's middle;
//   the depth's slopes; of a card, whose plane's record has them, its element of the drawing and its opacity, a half;
//   the straight colour. A surface's opacity is its draw's.
// The first kNear of a pixel have places of their own, in blocks of 8 x 4 pixels, as the pixels' heads and counts are; the
// others hang on a list in the pool, eight words each: the link, and from the fifth on the four.
#pragma once
#define NEAR_PLACES 8  // abi.h's kNear
static const uint kNear = NEAR_PLACES;
static const uint kCard = 16u;
uint cellOf(uint2 p, uint width) { return 32u * ((p.y >> 2) * ((width + 7u) >> 3) + (p.x >> 3)) + 8u * (p.y & 3u) + (p.x & 7u); }
uint cellCount(uint2 size) { return 32u * ((size.x + 7u) >> 3) * ((size.y + 3u) >> 2); }
// The first word of place k.
uint numberPlace(uint cell, uint k) { return 4u * (32u * ((cell >> 5) * kNear + k) + (cell & 31u)); }
uint numberWords(uint2 size) { return 4u * kNear * cellCount(size); }  // before the pool
// The colour's square root as three mantissas of nine bits and one exponent: as even to the eye as the encoded picture is,
// where shares of the largest component would leave the others a step of it.
uint packLight(float3 light) {
    const float3 c = sqrt(clamp(light, 0.0, 65024.0));
    const float most = max(c.r, max(c.g, c.b));
    int e = max(-16, int(asuint(most) >> 23) - 127) + 16;
    float unit = exp2(float(e - 24));
    if (uint(most / unit + 0.5) == 512u) unit *= 2.0, ++e;
    const uint3 m = uint3(c / unit + 0.5);
    return m.r | m.g << 9 | m.b << 18 | uint(e) << 27;
}
float3 unpackLight(uint w) {
    const float3 c = float3(w & 511u, w >> 9 & 511u, w >> 18 & 511u) * exp2(float(int(w >> 27) - 24));
    return c * c;
}
// The slopes as shares of the depth, so that halves hold them wherever the surface is.
static const float kSlopeUnit = 16.0;
uint packSlopes(float z, float2 slope) { return packHalf2(slope.x / max(z, 1e-12) * kSlopeUnit, slope.y / max(z, 1e-12) * kSlopeUnit); }
float2 unpackSlopes(float z, uint w) { return unpackHalf2(w) * (max(z, 1e-12) / kSlopeUnit); }
