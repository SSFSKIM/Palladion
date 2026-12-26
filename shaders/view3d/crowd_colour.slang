// What a copy of a flat picture shows at a place of it (crowd.h.slang).
#pragma once
#include "crowd.h.slang"
float2 pictureAt(float4 u, float4 v, float2 p) { return float2(dot(u.xy, p) + u.z, dot(v.xy, p) + v.z); }
float2 pictureBy(float4 u, float4 v, float2 p) { return float2(dot(u.xy, p), dot(v.xy, p)); }
// `c`: its picture there, times its opacity; `gives`: the other one, of what it gives off. The rest: kCrowdLook's words and the
// light of its slice.
float3 crowdSends(uint flags, float4 c, float3 gives, float3 tint, float3 by, float3 beside, float3 glow) {
    float3 light = c.rgb * tint;
    if (lookTurnsAtPixel(flags)) light = toLight(light);
    light = light * by + c.a * beside;
    if ((flags & kCrowdSame) != 0) light += toLight(c.rgb * glow);
    if ((flags & kCrowdGlow) != 0) light += toLight(c.a * glow * gives);
    return light;
}
