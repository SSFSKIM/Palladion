// The colours of a view's pixels from their surfaces (surfaces.slang) and from how much of each lamp arrives at them
// (shadows/arrives.slang): engine.lit3d's shading, in the place of shade.slang's, which shades triangles without shadow.
// Each surface is shaded once, at its own point and normal, with the lamps' own functions (light/lamps.slang).
#pragma once
#include "trial.slang"
#include "lamps_of.slang"

struct Arriving : IArriving {
    LampShares shares;
    Surface at;
    int2 p;
    bool leans;  // an image leans the surface from its normal
    float share(uint lamp) { return lampArrives(shares, p, at, lamp); }
#ifdef VIEW_AROUND
    float4 around(Lit* lit, float up) {
        if (uint64_t(lit->aroundRest) == 0u) return float4(openSky(up), 1.0);
        const float4 part = at.index == kFirstSurface ? lit->aroundFirst.Load(int3(p, 0)) : aroundIn(lit->aroundRest, lit->aroundRoom, at.index);
        return leans ? leantSky(part, at.normal.z, up) : part;
    }
#endif
};

// Radiance with alpha 1, or display-linear light with alpha 0, rounded to halves as a target would keep them.
float4 surfaceLight(Lit* lit, Surface f, int2 p) {
    const Chunk chunk = chunkOf(SHADED, f.triangle);
    Look d = lookOf(chunk);
    float3 normal = f.normal;
#ifndef T_BARE
    if (d.meta.w != 0u || hasImages(chunk.looks)) {  // what is linear over the triangle; the surface's point may lie past its edge
        const Placed place = placeOf(chunk);
        const Corners t = cornersOf(f.triangle, chunk, place);
        if (d.meta.w != 0u) {
            float3 w = max(t.shares(float2(p) + f.place, pictureSize()), 0.0);
            d.base.rgb = surfaceColour(d, dot(d.base.rgb, t.point(w / (w.x + w.y + w.z))) + d.params.y);
        }
        float3 leant;
        if (hasImages(chunk.looks) && wearImages(d, place, SHADED->draws, t, float2(p) + f.place, pictureSize(), leant)) {
            normal = normalize(leant);
            if (t.front == place.mirrored) normal = -normal;
        }
    }
#endif
    holdMaterial(d);
    if (!f.lit) return float4(roundHalf3(d.base.rgb), 0.0);
    const float3 at = surfacePoint(lit->camera, p, f);
    const float3 toEye = SHADED->step[0].camPos.w > 0.5 ? normalize(SHADED->step[0].camPos.xyz - at) : SHADED->step[0].camBack.xyz;
    const Scattering s = metalRough(d.base.rgb, d.params.x, d.emission.w, d.emission.rgb, at, normal, toEye);
    const Arriving arriving = { lit->shares, f, p, leansBy(chunk.looks) };
    return float4(roundHalf3(litLight(lit, s, SHADED->step[0].env.rgb, 1.0 - d.params.z, arriving)), 1.0);
}

#ifdef T_ONE
// A pixel of one surface at all its samples, or of none.
void plainPixel(int2 p) {
    Lit* lit = litOf(SHADED);
    const Surfaces surfaces = lit->surfaces;
    const uint2 k = surfaces.k.Load(int3(p, 0));
    float4 ow = float4(gScene.step[0].background.rgb, 0.0);
    float3 light = 0.0;
    float depth = 0.0;
    uint entity = 0u;
    if (k.y >> 28 != 0u) {
        const Surface f = unpackSurface(k, surfaces.s.Load(int3(p, 0)), kFirstSurface);
        const float4 c = surfaceLight(lit, f, p);
        if (c.a > 0.5) ow = float4(0, 0, 0, 1), light = c.rgb;
        else ow = float4(c.rgb, 0.0);
        depth = lit->depth.x + (lit->camera->perspective != 0.0 ? lit->depth.y / f.depth : lit->depth.y * f.depth);
        if (gRes.entities != nullptr) entity = gRes.entities[entitySlot(drawOf(SHADED, f.triangle) << 16)];
    }
    gRes.outOW.Store(p, ow);
    gRes.outS.Store(p, float4(light, ow.w));
    gRes.outEdge.Store(p, 0u);
    if (gRes.entities != nullptr) gRes.outEntity.Store(p, entity);
    gRes.outDepth.Store(p, depth);
}
#endif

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
