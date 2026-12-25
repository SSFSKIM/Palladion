// A transparent surface or a card of a view that engine.lit3d draws: tier1_geometry.slang's sceneRadiance with the lamps'
// own functions, as the opaque surfaces behind it have them. A surface that is its pixel's nearest of its class
// (engine.surfaces.front) takes what arrives there, as an opaque one does. So does what lies behind it in the same draw, a pane's
// far side, where that faces the same way; another part of it is as open as that is. At anything else all of the light arrives.
#pragma once
#include "lamps_of.slang"

// The fragment, where it is a surface's: its pixel, its draw and the samples it shows at. The build says so before it shades.
static int2 sPixel;
static uint sDraw = kNoDraw;
static uint sSamples = 0u;
static uint sThing = 0u;  // whose fragment it is, a card's too
void shadingAt(int2 p, uint draw, uint samples) { sPixel = p, sDraw = sThing = draw, sSamples = samples; }
void shadingCard(uint card) { sThing = card; }

struct TrianglesOf : IDrawOf {
    Shaded* shaded;
    uint draw(uint triangle) { return drawOf(shaded, triangle); }
}
struct FrontArrives : IArriving {
    FrontLit* front;  // of `side`, at `at`
    uint side;
    Surface at;
    bool found;
    bool behind;  // `at` is not it, but its draw's nearest there, which faces another way
    bool leans;  // an image leans the surface from its normal
    float share(uint lamp) {
        const uint place = found ? lampPlace(front->shares[side].where[lamp >> 2], lamp) : 0u;
        if (place == 0u || !at.lit) return 1.0;
        return lampArrives(front->shares[side].part[(place - 1u) / 3u], front->shares[side].room, place, sPixel, at);
    }
    Round around(Lit* lit, float up) {
        if (!found && !behind) return allArrives(up);
        const Round there = roundIn(front->around[side], sPixel, at, leans && found, up);
        if (found) return there;
        const float3 all = openSky(at.normal.z), part = there.part.xyz;
        const float open = saturate((part.x + part.y + part.z) / (all.x + all.y + all.z));
        Round o = allArrives(up);
        o.part = float4(o.part.xyz * open, there.part.w), o.opens.a.x *= open;
        return o;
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
        if (!arriving.found && frontOfSame(arriving.front->surfaces[arriving.side], whose, sPixel, sDraw, arriving.at))
            arriving.found = dot(arriving.at.normal, n) > .9, arriving.behind = !arriving.found;
    }
    return litLight(lit, s, n, gScene.step.env.rgb, 1.0 - d.params.z, sThing, arriving);
}
#define sceneRadiance litRadiance
