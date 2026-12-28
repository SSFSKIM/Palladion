// A quarter of the shutter seen through air. The picture may have both colours at once: showing a line through haze
// makes its colour dimmer, but what the haze sends in its place is light, to be developed AFTER the shutter's mean.
// The cover stays the line's. Weight and open are fractions of a whole, before multiplying by cover and luminance.
#pragma once
#include "../tier1/half16.slang"
uint4 airQuarter(float4 picture, float3 other, float weight, float open) {
    const uint2 units = uint2(saturate(float2(weight, open)) * 255.0 + 0.5);
    return uint4(packHalf2(picture.x, picture.y), packHalf2(picture.z, picture.w), packHalf2(other.x, other.y), f2h(other.z) | units.x << 16 | units.y << 24);
}
float4 quarterPicture(uint4 v) { return float4(unpackHalf2(v.x), unpackHalf2(v.y)); }
float3 quarterOther(uint4 v) { return float3(unpackHalf2(v.z), unpackHalf2(v.w & 0xffffu).x); }
float2 quarterShares(uint4 v) { return float2(v.w >> 16 & 255u, v.w >> 24) / 255.0; }
