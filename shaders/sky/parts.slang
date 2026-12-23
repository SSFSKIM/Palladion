// How much of the light from all round arrives at a surface: engine.sky_light's product (view3d/lit.h), and what it says.
#pragma once

// The sky is three lights: from overhead by the sine of the height above the horizon, from the horizon by one less that,
// and from the ground, all of it, below. How much of each an open surface gets, over its half sphere by the cosine: with
// a fill's 1 it is what light/lamps.slang's skyLight and evenLight give. `up`: its normal's z.
float3 openSky(float up) {
    const float c2 = up * up;  // heightOverHorizon(up), there
    const float height = 2.0 / 3.0 * max(0.5 * up + 0.318422727 + c2 * (0.154850434 + c2 * (0.03902692 + c2 * (-0.046159983 + c2 * 0.033747063))), 0.0);
    return float3(height, max(0.5 + 0.5 * up - height, 0.0), 0.5 - 0.5 * up);
}

struct AroundShare {  // the product: x overhead, y the horizon, z the ground, w a fill
    uint2* rest;      // of pixels' other surfaces, by Surface::index, four halves
    DescriptorHandle<Texture2D<float4>> first;
};
// Two halves in a word, with no type of 16 bits, which the device is not asked for.
uint halves(float2 v) { return packHalf2x16(v); }
float2 floats(uint w) { return unpackHalf2x16ToFloat(w); }
float4 aroundOf(uint2 r) { return float4(floats(r.x), floats(r.y)); }
uint2 packAround(float4 v) { return uint2(halves(v.xy), halves(v.zw)); }
