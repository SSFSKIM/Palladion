// A transparent surface or a card of a view that engine.lit3d draws: tier1_geometry.slang's sceneRadiance with the lamps'
// own functions, as the opaque surfaces behind it have them. No shadow falls on it.
#pragma once
#include "lamps_of.slang"
float3 litRadiance<let NL : int>(DrawRec d, float3 world, float3 nIn, bool front) {
    float3 n = normalize(nIn);
    if (front == (d.meta.y != 0u)) n = -n;
    const float3 toEye = gScene.step.camPos.w > 0.5 ? normalize(gScene.step.camPos.xyz - world) : gScene.step.camBack.xyz;
    const Scattering s = metalRough(d.base.rgb, d.params.x, d.emission.w, d.emission.rgb, world, n, toEye);
    return litLight(litOf(gScene.shaded), s, gScene.step.env.rgb, AllArrives());
}
#define sceneRadiance litRadiance
