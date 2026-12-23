// The colours of a view's pixels from their surfaces (surfaces.slang) and from how much of each lamp arrives at them
// (shadows/arrives.slang): engine.lit3d's shading, in the place of shade.slang's, which shades triangles without shadow.
// Each surface is shaded once, at its own point and normal, with the lamps' own functions (light/lamps.slang).
#pragma once
#include "surfaces.slang"
#include "light/lamps.slang"
#include "shadows/arrives.slang"
#ifdef VIEW_AROUND
#include "sky/parts.slang"
struct AroundLight { float4 overhead, horizon, ground, fill; };
#endif

// Lies before the view's Shaded, and is written with it (addresses.slang; lit_step::head).
struct Lit {
    SurfaceCamera* camera;  // the lamps follow it, with what light comes from all sides in the step's `env`
    uint lamps;
    uint occluded;          // `aroundRest` and `aroundFirst` hold how much of the light from all round arrives; 0: all
    float2 depth;           // the raster's depth of a surface: x + y / its depth, or x + y * its depth where nothing is in perspective
    Surfaces surfaces;
    LampShares shares;
    uint2* aroundRest;      // sky/parts.slang's AroundShare
    DescriptorHandle<Texture2D<float4>> aroundFirst;
};
Lit* litOf(Shaded* shaded) { return (Lit*)(uint64_t(shaded) - uint64_t(sizeof(Lit))); }

// The kinds of lamp that a scene can have so far (prepare.cpp refuses the others): those that need no Lobe.
static const uint kLitLamps = 1u << kLampDirectional | 1u << kLampSun;

#ifdef VIEW_AROUND
// The sky and the fill. They follow the lamps, and the table of lobes them. The mirrored part of the sky counts the light
// that bounces more than once between a rough surface's slopes, so that a metal in a white sky is as bright as one in an
// even light; it is darkened as the whole of the sky is.
float3 allRound(Lit* lit, Scattering s, Surface f, int2 p) {
    AroundLight* c = (AroundLight*)((Lamp*)(lit->camera + 1) + lit->lamps);
    float4 part = float4(openSky(f.normal.z), 1.0);
    if (lit->occluded != 0u) part = f.index == kFirstSurface ? lit->aroundFirst.Load(int3(p, 0)) : aroundOf(lit->aroundRest[f.index]);
    const LobeTableAt table = { (uint4*)(c + 1) };
    const Lobe lobe = lobeOf(s, table);
    const float3 even = c->overhead.rgb * part.x + c->horizon.rgb * part.y + c->ground.rgb * part.z;
    const float3 mirrored = skyLight(s, lobe, c->overhead.rgb, c->horizon.rgb, c->ground.rgb).mirrored * manyBounces(s, lobe);
    return s.diffuse * (1.0 - lobe.reflected) * even + mirrored * saturate(part.x + part.y + part.z) + evenLight(s, c->fill.rgb).total() * part.w;
}
#endif

// Radiance with alpha 1, or display-linear light with alpha 0, rounded to halves as a target would keep them.
float4 surfaceLight(Lit* lit, Surface f, int2 p) {
    const Chunk chunk = chunkOf(SHADED, f.triangle);
    DrawRec d = SHADED->draws[chunk.draw];
    if (d.meta.w != 0u) {  // coloured by value, which is linear over the triangle; the surface's point may lie past its edge
        const Corners t = cornersOf(f.triangle, chunk, d);
        float3 w = max(t.shares(float2(p) + f.place), 0.0);
        d.base.rgb = surfaceColour(d, dot(d.base.rgb, t.point(w / (w.x + w.y + w.z))) + d.params.y);
    }
    if (!f.lit) return float4(roundHalf3(d.base.rgb), 0.0);
    const float3 at = surfacePoint(lit->camera, p, f);
    const float3 toEye = SHADED->step[0].camPos.w > 0.5 ? normalize(SHADED->step[0].camPos.xyz - at) : SHADED->step[0].camBack.xyz;
    const Scattering s = metalRough(d.base.rgb, d.params.x, d.emission.w, d.emission.rgb, at, f.normal, toEye);
#ifdef VIEW_AROUND
    float3 light = s.emitted + allRound(lit, s, f, p);
#else
    float3 light = s.emitted + evenLight(s, SHADED->step[0].env.rgb).total();
#endif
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
void litSamples(Shaded* shaded, int2 p, float3 background, out float4 colour[4], out uint draw, out float depth) {
    Lit* lit = litOf(shaded);
    [ForceUnroll] for (uint s = 0; s < 4; ++s) colour[s] = float4(background, 0.0);
    draw = 0u;
    depth = 0.0;
    const Surfaces surfaces = lit->surfaces;
    const uint count = surfaceCount(surfaces, p);
    for (uint k = 0; k < count; ++k) {
        const Surface f = surfaceAt(surfaces, p, k);
        const float4 c = surfaceLight(lit, f, p);
        [ForceUnroll] for (uint s = 0; s < 4; ++s)
            if ((f.samples >> s & 1u) != 0u) colour[s] = c;
        if ((f.samples & 1u) != 0u) {
            draw = drawOf(shaded, f.triangle) + 1u;
            depth = lit->depth.x + (lit->camera->perspective != 0.0 ? lit->depth.y / f.depth : lit->depth.y * f.depth);
        }
    }
}
