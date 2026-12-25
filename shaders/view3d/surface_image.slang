// An image on a surface, as every kernel reads it: view3d/abi.h's SurfaceImage, and images.slang says what is made of it.
#pragma once
#ifndef PER_PIXEL  // [ForceInline] where a call is a cost (tile_draw.slang)
#define PER_PIXEL
#endif
struct SurfaceImage {
    float3 u;            // times (u, v, 1), the place on the image from its left edge to its right
    float strength;       // of a Cut the threshold
    float3 v;            // and from its first row to its last
    uint bits;           // 1: the second set; 2: its alpha counts; then its width - 1 and its height - 1 in 14 bits each
    DescriptorHandle<Texture2D<float4>> image;
    DescriptorHandle<SamplerState> sampler;
};
PER_PIXEL float2 imageAt(SurfaceImage m, float2 uv) { return float2(dot(m.u.xy, uv) + m.u.z, dot(m.v.xy, uv) + m.v.z); }
PER_PIXEL float2 texelsOf(SurfaceImage m) { return float2((m.bits >> 2 & 16383u) + 1u, (m.bits >> 16 & 16383u) + 1u); }

// Where the colours of a look that is lit become light (palladion/light_colour.slang): in C++ (prepare.h has the same two
// questions), but for what is multiplied by an image or a corner's value, which is stated until that is done and turned there
// (wearImages; a copy's own: copies.slang). `flags`: its meta.x. Of what is shown as it is neither ever turns.
static const uint kShownAsIs = 2u, kColourImage = 1u << 2, kEmissionImage = 1u << 6, kSaysMore = 2048u;
PER_PIXEL bool lookTurnsAtPixel(uint flags) { return (flags & kShownAsIs) == 0u && (flags & (kColourImage | kSaysMore)) != 0u; }
PER_PIXEL bool emissionTurnsAtPixel(uint flags) { return (flags & kShownAsIs) == 0u && (flags & kEmissionImage) != 0u; }
