// What a pixel of a view of engine.shutter (view3d/shutter.h) keeps of the transparent surfaces in front of its opaque one:
// their light and what they take of the light behind them, which the lookup puts over what it finds behind them at an
// instant; the nearest one's depth and draw, from which its motion follows; and, in the view that a picture's still parts
// are taken from, the whole pixel as a frame of one step has it: over what the shutter's one overlay lets through at each
// sample, or with GLASS_EACH, where the steps have overlays of their own, every sample in a texture of twice the size.
#include "draw_code.slang"
#include "overlay_record.slang"
static const uint GLASS_DISPLAY = 1u << 16, GLASS_SHARP = 1u << 17, GLASS_ONE = 1u << 18, GLASS_EACH = 1u << 19;

// A sample's stack without what ends it: O.r O.g, O.b and what it takes, S.r S.g, S.b W.
uint4 endSample(inout Acc acc, int2 p, uint s) {
    return uint4(packHalf2(acc.O.r, acc.O.g), packHalf2(acc.O.b, 1.0 - acc.T), packHalf2(acc.S.r, acc.S.g), packHalf2(acc.S.b, acc.W));
}

void putSharp(int2 at, float4 ow, float3 s) {
    if ((gRes.flags & GLASS_ONE) != 0u) ow.xyz = s;  // all of the rest is background
    else gRes.sharpS.Store(at, float4(roundHalf3(s), 0.0));
    gRes.sharpOw.Store(at, roundHalf4(ow));
}

void storePixel(uint4 words[4], int2 p, uint front) {
    const int margin = int(gRes.flags & 0xffffu);
    const int2 out = p - margin, extent = int2(gRes.extent & 0xffffu, gRes.extent >> 16u);
    float4 shares = float4(0.25);
    if ((gRes.flags & GLASS_SHARP) != 0u && gRes.overlay != nullptr && all(out >= 0) && all(out < extent)) {
        // What the overlay lets through at each sample (regions/compose_step.slang's sampleShares).
        const uint4 over = overlayRecord(gRes.overlay, gRes.overlayTiles, uint2(out), uint(extent.x));
        const float4 q = float4(1) - float4(unpackHalf2(over.z), unpackHalf2(over.w));
        const float total = q.x + q.y + q.z + q.w;
        if (total > 0.0) shares = q / total;
    }
    float4 light = float4(0), display = float4(0), ow = float4(0);
    float3 sm = float3(0);
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        const float4 o = float4(unpackHalf2(words[s].x), unpackHalf2(words[s].y)), l = float4(unpackHalf2(words[s].z), unpackHalf2(words[s].w));
        display += 0.25 * o;
        light += 0.25 * l;
        if ((gRes.flags & GLASS_SHARP) == 0u) continue;
        const float4 c = loadMS(gRes.raster, p, int(s));
        const float through = 1.0 - o.w;
        float4 a = float4(o.xyz, l.w);
        float3 b = l.xyz;
        if (c.w > 0.0) {
            b += through * c.xyz;
            a.w += through;
        } else a.xyz += through * c.xyz;
        if ((gRes.flags & GLASS_EACH) != 0u) putSharp(2 * p + int2(int(s & 1u), int(s >> 1u)), a, b);
        ow += shares[s] * a;
        sm += shares[s] * b;
    }
    gRes.light.Store(p, roundHalf4(light));
    if ((gRes.flags & GLASS_DISPLAY) != 0u) gRes.display.Store(p, roundHalf4(display));
    gRes.near.Store(p, float2(h2f(front >> 16), h2f(front & 0xffffu)));
    if ((gRes.flags & (GLASS_SHARP | GLASS_EACH)) == GLASS_SHARP) putSharp(p, ow, sm);
}
