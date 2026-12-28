// What a pixel of a view of engine.shutter (view3d/shutter.h) keeps of the transparent surfaces in front of its opaque one:
// their light and what they take of the light behind them, which the lookup puts over what it finds behind them at an
// instant; the nearest one's depth and draw, from which its motion follows; and, in the view that a picture's still parts
// are taken from, the whole pixel as a frame of one step has it, in glass_samples.slang's list by its samples where they
// differ, and as their mean for when that has no room: over what the shutter's one overlay lets through at each, or over all.
#include "draw_code.slang"
#include "overlay_record.slang"
#include "glass_samples.slang"
static const uint GLASS_DISPLAY = 1u << 16, GLASS_SHARP = 1u << 17, GLASS_ONE = 1u << 18, GLASS_SHOWN = 1u << 19;
static const float GLASS_NONE = -2.0;  // regions/shutter.slang's kNone

// A sample's stack without what ends it: O.r O.g, O.b and what it takes, S.r S.g, S.b W.
uint4 endSample(inout Acc acc, int2 p, uint s) {
    return uint4(packHalf2(acc.O.r, acc.O.g), packHalf2(acc.O.b, 1.0 - acc.T), packHalf2(acc.S.r, acc.S.g), packHalf2(acc.S.b, acc.W));
}

#ifdef VIEW_GIVEN
#ifdef GLASS_AIR
#include "air.slang"
#include "air_knots.slang"
#include "its_own.slang"
AirHead* viewAir() { return (AirHead*)(gRes.step + 1); }
BodyAt* viewBodies(AirHead* air) { return gRes.layer->bodies; }
// The view has its solid things' light as it leaves them, and how near they are (AirHead::bare): here is the air before them at the view's instant, for which what is
// see-through is drawn as well.
struct SolidInAir : AirSamples {
    float4 ow[4], s[4];
    [mutating] void seen(uint those, AirSum a) {
        AirKnot k = AirKnot();
        k.sent = a.light + a.adds, k.left = a.left, k.weight = a.weight, k.open = a.open * lightLuminance(k.sent), k.plain = a.plain, k.hides = a.hides, k.look = viewAir()->look, k.mixed = airMixes(a) ? 1.0 : 0.0;
        [ForceUnroll] for (uint i = 0; i < 4; ++i) {
            if ((those >> i & 1u) == 0u) continue;
            s[i].w = ow[i].w * lightLuminance(s[i].xyz);
            airOverSum(k, any(a.hides != 1.0) || any(a.plain != 0.0), 1.0, ow[i], s[i]);
        }
    }
};
#endif
// Over a view that is lit already: beside the layer, the whole pixel, in the stored view's form.
void storePixel(uint4 words[4], int2 p, uint front) {
    const GlassLayer g = *gRes.layer;
    const uint edge = g.solidEdge.Load(int3(p, 0));
    const bool stored = edge - 1u < g.records;
    float4 light = float4(0), display = float4(0), solidOW[4], solidS[4];
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        if (stored) {
            const uint4 v = g.samples[(edge - 1u) * 4u + s];
            solidOW[s] = float4(unpackHalf2(v.x), unpackHalf2(v.y));
            solidS[s] = float4(unpackHalf2(v.z), unpackHalf2(v.w));
        } else if (s == 0u) {
            solidOW[0] = g.solidOW.Load(int3(p, 0));
            solidS[0] = g.solidS.Load(int3(p, 0));
        } else {
            solidOW[s] = solidOW[0];
            solidS[s] = solidS[0];
        }
    }
#ifdef GLASS_AIR
    AirHead* air = viewAir();
    if (air->layers != 0u) {
        SolidInAir those = {solidOW, solidS};
        float4 away;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) away[s] = solidS[s].w != 0.0 ? 1.0 / abs(solidS[s].w) : airDistance(air, 0.0);
        samplesInAir(air, float2(p) + 0.5, away, those);
        solidOW = those.ow, solidS = those.s;
    }
#endif
    float depth = 0.0;
    uint4 whole[4];
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        depth = max(depth, loadMS(g.depth, p, int(s)));
        const float4 o = float4(unpackHalf2(words[s].x), unpackHalf2(words[s].y)), l = float4(unpackHalf2(words[s].z), unpackHalf2(words[s].w));
        display += 0.25 * o;
        light += 0.25 * l;
        const float4 a = float4(o.xyz, l.w) + (1.0 - o.w) * solidOW[s];
        float3 behind = solidS[s].xyz;
        float sent = 0.0;
#ifdef GLASS_AIR
        // As stackOver has it (resolve_pixel.slang), with the light's cover at which it was sent (root I4's C): light in the air behind the pane covers less than it sends.
        if (air->layers != 0u) {
            const float open = 1.0 - o.w + l.w;
            float its = solidS[s].w;
            if (open < 1.0) overItsOwn(behind, its, solidOW[s], a);
            sent = its > 0.0 ? a.w * lightLuminance(l.xyz) + open * (1.0 - o.w) * its : 0.0;
        }
#endif
        const float3 b = l.xyz + (1.0 - o.w) * behind;
        whole[s] = uint4(packHalf2(a.x, a.y), packHalf2(a.z, a.w), packHalf2(b.x, b.y), packHalf2(b.z, sent));
    }
    float4 ow;
    float3 sm;
    bool differ;
    combineSamples(whole[0], whole[1], whole[2], whole[3], ow, sm, differ);
    uint own = 0u;
    if (differ) {
        const uint base = bumpTakeGuarded((BumpCounter*)gRes.report, 16u);
        if (!bumpRefused(base)) {
            [ForceUnroll] for (uint s = 0; s < 4; ++s)
                [ForceUnroll] for (uint k = 0; k < 4; ++k) g.store[base + 4u * s + k] = whole[s][k];
            own = base / 16u + 1u;
        }
    }
    raiseLight(g.store, uint2(p), gScene.step[0].size.x, brightOf(whole, ow.rgb, sm));
    g.outOW.Store(p, ow);
    float all = 0.0;
#ifdef GLASS_AIR
    if (air->layers != 0u) all = sentOfAll(whole);
#endif
    g.outS.Store(p, float4(sm, all > 0.0 ? -all : ow.w));  // as every stored view has it
    g.outEdge.Store(p, own);
    const float near = h2f(front >> 16), code = h2f(front & 0xffffu);
    if (depth > 0.0 && roundHalf(keptDepth(depth, g.range)) > near) {
        // The edge of something solid in front of the glass, as below.
        g.near.Store(p, float2(GLASS_NONE, code));
        return;
    }
    g.light.Store(p, roundHalf4(light));
    if ((g.flags & GLASS_DISPLAY) != 0u) g.display.Store(p, roundHalf4(display));
    g.near.Store(p, float2(near, code));
}
#else
void storePixel(uint4 words[4], int2 p, uint front) {
    const GlassLayer g = *gRes.layer;
    const int margin = int(g.flags & 0xffffu);
    const int2 out = p - margin, extent = int2(g.extent & 0xffffu, g.extent >> 16u);
    const bool sharp = (g.flags & GLASS_SHARP) != 0u, lit = (g.flags & GLASS_ONE) != 0u, one = (g.flags & (GLASS_ONE | GLASS_SHOWN)) != 0u;
    float4 shares = float4(0.25);
    if (sharp && g.overlay != nullptr && all(out >= 0) && all(out < extent)) {
        // What the overlay lets through at each sample (regions/compose_step.slang's sampleShares).
        const uint4 over = overlayRecord(g.overlay, g.overlayTiles, uint2(out), uint(extent.x));
        const float4 q = float4(1) - float4(unpackHalf2(over.z), unpackHalf2(over.w));
        const float total = q.x + q.y + q.z + q.w;
        if (total > 0.0) shares = q / total;
    }
    float4 light = float4(0), display = float4(0), ow = float4(0), whole = float4(0);
    float3 sm = float3(0), wholeS = float3(0);
    uint4 samples[4];
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        const float4 o = float4(unpackHalf2(words[s].x), unpackHalf2(words[s].y)), l = float4(unpackHalf2(words[s].z), unpackHalf2(words[s].w));
        display += 0.25 * o;
        light += 0.25 * l;
        const float4 c = loadMS(g.raster, p, int(s));
        const float through = 1.0 - o.w;
        float4 a = float4(o.xyz, l.w);
        float3 b = l.xyz;
        if (c.w > 0.0) {
            b += through * c.xyz;
            a.w += through;
        } else a.xyz += through * c.xyz;
        if (lit) a.xyz = b;  // all of the rest is background
        samples[s] = uint4(packHalf2(a.x, a.y), packHalf2(a.z, a.w), packHalf2(b.x, b.y), packHalf2(b.z, 0.0));
        ow += shares[s] * a;
        sm += shares[s] * b;
        whole += 0.25 * a;
        wholeS += 0.25 * b;
    }
    if (sharp && g.samples != nullptr) putSamples(g.samples, uint2(extent + 2 * margin), uint2(p), samples, lit);
    if (sharp) {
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
#endif
