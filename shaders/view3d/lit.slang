// The colours of a view's pixels from their surfaces (surfaces.slang) and from how much of each lamp arrives at them
// (shadows/arrives.slang): engine.lit3d's shading, in the place of shade.slang's, which shades triangles without shadow.
// Each surface is shaded once, at its own point and normal, with the lamps' own functions (light/lamps.slang).
#pragma once
#include "surfaces.slang"
#include "light/lamps.slang"
#include "shadows/arrives.slang"

// Lies before the view's Shaded, and is written with it (addresses.slang; lit_step::head).
struct Lit {
    SurfaceCamera* camera;  // the lamps follow it, with what light comes from all sides in the step's `env`
    uint lamps;
    uint pad;
    float2 depth;           // the raster's depth of a surface: x + y / its depth, or x + y * its depth where nothing is in perspective
    Surfaces surfaces;
    LampShares shares;
};
Lit* litOf(Shaded* shaded) { return (Lit*)(uint64_t(shaded) - uint64_t(sizeof(Lit))); }

// The kinds of lamp that a scene can have so far (prepare.cpp refuses the others): those that need no Lobe.
static const uint kLitLamps = 1u << kLampDirectional | 1u << kLampSun;

// Radiance with alpha 1, or display-linear light with alpha 0, rounded to halves as a target would keep them.
float4 surfaceLight(Lit* lit, Surface f, int2 p) {
    const Chunk chunk = chunkOf(SHADED, f.triangle);
    DrawRec d = SHADED->draws[chunk.draw];
    float3 normal = f.normal;
    if (d.meta.w != 0u || hasImages(d)) {  // what is linear over the triangle; the surface's point may lie past its edge
        const Corners t = cornersOf(f.triangle, chunk, d);
        if (d.meta.w != 0u) {
            float3 w = max(t.shares(float2(p) + f.place, pictureSize()), 0.0);
            d.base.rgb = surfaceColour(d, dot(d.base.rgb, t.point(w / (w.x + w.y + w.z))) + d.params.y);
        }
        float3 leant;
        if (hasImages(d) && wearImages(d, SHADED->draws, t, float2(p) + f.place, pictureSize(), leant)) {
            normal = normalize(leant);
            if (t.front == (d.meta.y != 0u)) normal = -normal;
        }
    }
    if (!f.lit) return float4(roundHalf3(d.base.rgb), 0.0);
    const float3 at = surfacePoint(lit->camera, p, f);
    const float3 toEye = SHADED->step[0].camPos.w > 0.5 ? normalize(SHADED->step[0].camPos.xyz - at) : SHADED->step[0].camBack.xyz;
    const Scattering s = metalRough(d.base.rgb, d.params.x, d.emission.w, d.emission.rgb, at, normal, toEye);
    float3 light = s.emitted + evenLight(s, SHADED->step[0].env.rgb * (1.0 - d.params.z)).total();
    Lamp* lamps = (Lamp*)(lit->camera + 1);
    const Lobe none = {};
    for (uint k = 0; k < lit->lamps; ++k) {
        const LampLight one = lampLight<kLitLamps>(s, none, lamps[k]);
        if (one.cosine > 0.0) light += one.total() * lampArrives(lit->shares, p, f, k);
    }
    return float4(roundHalf3(light), 1.0);
}

// The colours of a pixel's four samples; `background`, which is display-linear, where nothing opaque is. And of the
// surface that the first of them sees, the draw, one more than its number, and the raster's depth: 0 where there is none.
#ifdef VIEW_AIR
static float litAlong[4];  // and how far along the view each sample's surface lies: 0 where there is none
#endif
void litSamples(Shaded* shaded, int2 p, float3 background, out float4 colour[4], out uint draw, out float depth) {
    Lit* lit = litOf(shaded);
    [ForceUnroll] for (uint s = 0; s < 4; ++s) colour[s] = float4(background, 0.0);
#ifdef VIEW_AIR
    [ForceUnroll] for (uint s = 0; s < 4; ++s) litAlong[s] = 0.0;
#endif
    draw = 0u;
    depth = 0.0;
    const Surfaces surfaces = lit->surfaces;
    const uint count = surfaceCount(surfaces, p);
    for (uint k = 0; k < count; ++k) {
        const Surface f = surfaceAt(surfaces, p, k);
        const float4 c = surfaceLight(lit, f, p);
        [ForceUnroll] for (uint s = 0; s < 4; ++s)
            if ((f.samples >> s & 1u) != 0u) {
                colour[s] = c;
#ifdef VIEW_AIR
                litAlong[s] = f.depth;
#endif
            }
        if ((f.samples & 1u) != 0u) {
            draw = drawOf(shaded, f.triangle) + 1u;
            depth = lit->depth.x + (lit->camera->perspective != 0.0 ? lit->depth.y / f.depth : lit->depth.y * f.depth);
        }
    }
}
