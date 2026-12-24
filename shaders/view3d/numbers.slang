// The see-through fragments of a pixel, four words each as their raster shaded them: the draw above the samples that it
// shows in, the depth at the pixel's middle, the depth's slopes and the straight colour. Where no sample is named, the
// second word is the place in the pool of a card's fragment instead. The first kNear of a pixel have places of their own,
// in blocks of 8 x 4 pixels; the others hang on a list in the pool, eight words each: the link, and from the fifth on the four.
#pragma once
#define NEAR_PLACES 8  // abi.h's kNear
static const uint kNear = NEAR_PLACES;
// The first word of place k.
uint numberPlace(uint2 p, uint width, uint k) { return 4u * (32u * (((p.y >> 2) * ((width + 7u) >> 3) + (p.x >> 3)) * kNear + k) + 8u * (p.y & 3u) + (p.x & 7u)); }
uint numberWords(uint2 size) { return 128u * kNear * ((size.x + 7u) >> 3) * ((size.y + 3u) >> 2); }  // before the pool
// Three mantissas of nine bits and one exponent.
uint packLight(float3 c) {
    c = clamp(c, 0.0, 65408.0);
    const float most = max(c.r, max(c.g, c.b));
    int e = max(-16, int(asuint(most) >> 23) - 127) + 16;
    float unit = exp2(float(e - 24));
    if (uint(most / unit + 0.5) == 512u) unit *= 2.0, ++e;
    const uint3 m = uint3(c / unit + 0.5);
    return m.r | m.g << 9 | m.b << 18 | uint(e) << 27;
}
float3 unpackLight(uint w) { return float3(w & 511u, w >> 9 & 511u, w >> 18 & 511u) * exp2(float(int(w >> 27) - 24)); }
// The slopes as shares of the depth, so that halves hold them wherever the surface is.
static const float kSlopeUnit = 256.0;
uint packSlopes(float z, float2 slope) { return packHalf2(slope.x / max(z, 1e-12) * kSlopeUnit, slope.y / max(z, 1e-12) * kSlopeUnit); }
float2 unpackSlopes(float z, uint w) { return unpackHalf2(w) * (max(z, 1e-12) / kSlopeUnit); }
