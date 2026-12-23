// The colours of a view's pixels from their surfaces (surfaces.slang) and from how much of each lamp arrives at them
// (shadows/arrives.slang): engine.lit3d's shading, in the place of shade.slang's, which shades triangles without shadow.
// Each surface is shaded once, at its own point and normal, with the lamps' own functions (light/lamps.slang).
#pragma once
#include "lamps_of.slang"

struct Arriving : IArriving {
    LampShares shares;
    Surface at;
    int2 p;
    float share(uint lamp) { return lampArrives(shares, p, at, lamp); }
#ifdef VIEW_AROUND
    float4 around(Lit* lit, float up) {
        if (uint64_t(lit->aroundRest) == 0u) return float4(openSky(up), 1.0);
        return at.index == kFirstSurface ? lit->aroundFirst.Load(int3(p, 0)) : aroundOf(lit->aroundRest[at.index]);
    }
#endif
};

// How far the normals inside a pixel lie apart round a place of a triangle: from what its corners' shares change by to the
// next pixel, as a share is n / s with both linear in the place.
float normalsApart(Corners t, DrawRec d, float2 place) {
    const float2 size = float2(SHADED->step[0].size.xy), pixel = float2(2.0, -2.0) / size;
    const float3 to = float3(place * pixel + float2(-1.0, 1.0), 1.0);
    const float3 n = float3(dot(t.bc, to), dot(t.ca, to), dot(t.ab, to));
    const float3 nx = float3(t.bc.x, t.ca.x, t.ab.x) * pixel.x, ny = float3(t.bc.y, t.ca.y, t.ab.y) * pixel.y;
    const float s = 1.0 / (n.x + n.y + n.z);
    float3 w = max(n * s, 0.0);  // the surface's point may lie past the triangle's edge
    w /= w.x + w.y + w.z;
    const float3 up = worldNormal(d, t.normal(w));
    const float one = rsqrt(dot(up, up));
    const float3 unit = up * one;
    Footprint f = {};
    f.normalX = worldNormal(d, t.normal((nx - w * (nx.x + nx.y + nx.z)) * s)) * one;
    f.normalY = worldNormal(d, t.normal((ny - w * (ny.x + ny.y + ny.z)) * s)) * one;
    f.normalX -= unit * dot(unit, f.normalX), f.normalY -= unit * dot(unit, f.normalY);
    return normalsApart(f);
}

// Radiance with alpha 1, or display-linear light with alpha 0, rounded to halves as a target would keep them.
float4 surfaceLight(Lit* lit, Surface f, int2 p) {
    const Chunk chunk = chunkOf(SHADED, f.triangle);
    DrawRec d = SHADED->draws[chunk.draw];
    const Corners t = cornersOf(f.triangle, chunk, d);
    if (d.meta.w != 0u) {  // coloured by value, which is linear over the triangle; the surface's point may lie past its edge
        float3 w = max(t.shares(float2(p) + f.place), 0.0);
        d.base.rgb = surfaceColour(d, dot(d.base.rgb, t.point(w / (w.x + w.y + w.z))) + d.params.y);
    }
    if (!f.lit) return float4(roundHalf3(d.base.rgb), 0.0);
    const float3 at = surfacePoint(lit->camera, p, f);
    const float3 toEye = SHADED->step[0].camPos.w > 0.5 ? normalize(SHADED->step[0].camPos.xyz - at) : SHADED->step[0].camBack.xyz;
    Scattering s = metalRough(d.base.rgb, d.params.x, d.emission.w, d.emission.rgb, at, f.normal, toEye);
    s.width = widthInPixel(s.width, normalsApart(t, d, float2(p) + f.place), 0.0);
    const Arriving arriving = { lit->shares, f, p };
    return float4(roundHalf3(litLight(lit, s, SHADED->step[0].env.rgb, arriving)), 1.0);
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
