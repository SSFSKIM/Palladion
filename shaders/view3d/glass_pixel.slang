// What a pixel of a view of engine.shutter (view3d/shutter.h) keeps of the transparent surfaces in front of its opaque one:
// their light and what they take of the light behind them, which the lookup puts over what it finds behind them at an
// instant; the nearest one's depth and draw, from which its motion follows; and, in the view that a picture's still parts
// are taken from, the whole pixel as a frame of one step has it: over what the shutter's one overlay lets through at each
// sample, or with GLASS_EACH, where the steps have overlays of their own, every sample in a texture of twice the size.
#include "draw_code.slang"
#include "overlay_record.slang"
static const uint GLASS_DISPLAY = 1u << 16, GLASS_SHARP = 1u << 17, GLASS_ONE = 1u << 18, GLASS_EACH = 1u << 19;
static const float GLASS_NONE = -2.0;  // regions/shutter.slang's kNone
#ifdef VIEW_AIR
#include "air.slang"
struct SolidInAir : AirSamples {
    float4 ow[4];
    float3 s[4];
    [mutating] void seen(uint those, Air a) {
        [ForceUnroll] for (uint i = 0; i < 4; ++i)
            if ((those >> i & 1u) != 0u) {
                float3 shown = ow[i].xyz;
                through(a, 1.0, shown, s[i], ow[i].w);
                ow[i].xyz = shown;
            }
    }
};
#endif

// A sample's stack without what ends it: O.r O.g, O.b and what it takes, S.r S.g, S.b W.
uint4 endSample(inout Acc acc, int2 p, uint s) {
    return uint4(packHalf2(acc.O.r, acc.O.g), packHalf2(acc.O.b, 1.0 - acc.T), packHalf2(acc.S.r, acc.S.g), packHalf2(acc.S.b, acc.W));
}

void storePixel(uint4 words[4], int2 p, uint front) {
    const GlassLayer g = *gRes.layer;
    const int margin = int(g.flags & 0xffffu);
    const int2 out = p - margin, extent = int2(g.extent & 0xffffu, g.extent >> 16u);
    const bool sharp = (g.flags & GLASS_SHARP) != 0u, each = (g.flags & GLASS_EACH) != 0u, one = (g.flags & GLASS_ONE) != 0u;
    float4 shares = float4(0.25);
    if (sharp && g.overlay != nullptr && all(out >= 0) && all(out < extent)) {
        // What the overlay lets through at each sample (regions/compose_step.slang's sampleShares).
        const uint4 over = overlayRecord(g.overlay, g.overlayTiles, uint2(out), uint(extent.x));
        const float4 q = float4(1) - float4(unpackHalf2(over.z), unpackHalf2(over.w));
        const float total = q.x + q.y + q.z + q.w;
        if (total > 0.0) shares = q / total;
    }
#ifdef VIEW_AIR
    AirHead* air = (AirHead*)(gRes.step + 1);
    SolidInAir solid;
    float along[4];
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        const float4 c = loadMS(g.raster, p, int(s));
        solid.ow[s] = c.w > 0.0 ? float4(0, 0, 0, 1) : float4(c.xyz, 0), solid.s[s] = c.w > 0.0 ? c.xyz : float3(0);
        along[s] = airDistance(air, loadMS(g.depth, p, int(s)));
    }
    samplesInAir(air, float2(p) + 0.5, along, solid);
#endif
    float4 light = float4(0), display = float4(0), ow = float4(0), whole = float4(0);
    float3 sm = float3(0), wholeS = float3(0);
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        const float4 o = float4(unpackHalf2(words[s].x), unpackHalf2(words[s].y)), l = float4(unpackHalf2(words[s].z), unpackHalf2(words[s].w));
        display += 0.25 * o;
        light += 0.25 * l;
        const float through = 1.0 - o.w;
        float4 a = float4(o.xyz, l.w);
        float3 b = l.xyz;
#ifdef VIEW_AIR
        a += through * solid.ow[s], b += through * solid.s[s];
#else
        const float4 c = loadMS(g.raster, p, int(s));
        if (c.w > 0.0) {
            b += through * c.xyz;
            a.w += through;
        } else a.xyz += through * c.xyz;
#endif
        if (one) a.xyz = b;  // all of the rest is background
        if (each) {
            const int2 at = 2 * p + int2(int(s & 1u), int(s >> 1u));
            g.sharpOw.Store(at, roundHalf4(a));
            if (!one) g.sharpS.Store(at, float4(roundHalf3(b), 0.0));
        }
        ow += shares[s] * a;
        sm += shares[s] * b;
        whole += 0.25 * a;
        wholeS += 0.25 * b;
    }
    if (sharp && !each) {
        g.sharpOw.Store(p, roundHalf4(ow));
        if (!one) g.sharpS.Store(p, float4(roundHalf3(sm), 0.0));
    }
    const float near = h2f(front >> 16), code = h2f(front & 0xffffu);
    if (g.solid.Load(int3(p, 0)).x > near) {
        // The edge of something solid in front of the glass: as one light over the pixel, what the glass takes would be
        // taken from the solid's part too. The pixel goes with the solid thing, with what is seen beside it.
        g.ow.Store(p, roundHalf4(whole));
        if (!one) g.s.Store(p, float4(roundHalf3(wholeS), 0.0));
        g.near.Store(p, float2(GLASS_NONE, code));
        return;
    }
    g.light.Store(p, roundHalf4(light));
    if ((g.flags & GLASS_DISPLAY) != 0u) g.display.Store(p, roundHalf4(display));
    g.near.Store(p, float2(near, code));
}
