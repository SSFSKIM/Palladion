// A transparent surface or a card of a view that engine.lit3d draws: tier1_geometry.slang's sceneRadiance with the lamps'
// own functions, as the opaque surfaces behind it have them. A surface that is its pixel's nearest of its class
// (engine.surfaces.front) takes what arrives there, as an opaque one does; at anything else all of the light arrives.
#pragma once
#include "lamps_of.slang"

// The fragment, where it is a surface's: its pixel, its draw and the samples it shows at. The build says so before it shades.
static int2 sPixel;
static uint sDraw = kNoDraw;
static uint sSamples = 0u;
void shadingAt(int2 p, uint draw, uint samples) { sPixel = p, sDraw = draw, sSamples = samples; }

struct TrianglesOf : IDrawOf {
    Shaded* shaded;
    uint draw(uint triangle) { return drawOf(shaded, triangle); }
}
struct FrontArrives : IArriving {
    FrontLit* front;  // of `side`, at `at`
    uint side;
    Surface at;
    bool found;
    bool leans;  // an image leans the surface from its normal
    float share(uint lamp) { return found ? lampArrives(front->shares[side], sPixel, at, lamp) : 1.0; }
    float4 around(Lit* lit, float up) {
        if (!found || uint64_t(front->around[side].rest) == 0u) return float4(openSky(up), 1.0);
        const float4 part = at.index == kFirstSurface ? front->around[side].first.Load(int3(sPixel, 0)) : aroundIn(front->around[side].rest, front->around[side].room, at.index);
        return leans ? leantSky(part, at.normal.z, up) : part;
    }
}
float3 litRadiance<let NL : int>(Look d, float3 world, float3 nIn, bool front) {
    float3 n = normalize(nIn);
    if (front == (d.meta.y != 0u)) n = -n;
    const float3 toEye = gScene.step.camPos.w > 0.5 ? normalize(gScene.step.camPos.xyz - world) : gScene.step.camBack.xyz;
    const Scattering s = metalRough(d.base.rgb, d.params.x, d.emission.w, d.emission.rgb, world, n, toEye);
    Lit* lit = litOf(gScene.shaded);
    FrontArrives arriving = {};
    arriving.side = (d.meta.x & kFlagGlass) != 0u ? 1u : 0u;
    arriving.leans = leansBy(d.meta.x);
    if (sDraw != kNoDraw && (lit->kinds & kFrontLit << arriving.side) != 0u) {
        arriving.front = frontOf(lit);
        const TrianglesOf whose = { gScene.shaded };
        arriving.found = frontSurface(arriving.front->surfaces[arriving.side], lit->camera, whose, sPixel, sDraw, sSamples, world, arriving.at);
    }
    return litLight(lit, s, gScene.step.env.rgb, 1.0 - d.params.z, arriving);
}
#define sceneRadiance litRadiance
