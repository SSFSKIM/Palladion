// An image on a surface, as every kernel reads it: view3d/abi.h's SurfaceImage, and images.slang says what is made of it.
// A guard and not #pragma once: a kernel may meet it under two paths.
#ifndef PALLADION_SURFACE_IMAGE
#define PALLADION_SURFACE_IMAGE
#include "../../cpp/render/view3d/include/palladion/render/view3d/turning.h"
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
// Whether a look's colour, or what it gives off, is light only once wearImages is done with it (turning.h); else it is light
// already, or a colour that is shown as it is. `flags`: its meta.x, or its chunk's.
PER_PIXEL bool lookTurnsAtPixel(uint flags) { return LOOK_TURNS_AT_PIXEL(flags); }
PER_PIXEL bool emissionTurnsAtPixel(uint flags) { return EMISSION_TURNS_AT_PIXEL(flags); }
#endif
