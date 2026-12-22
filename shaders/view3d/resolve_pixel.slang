// What a pixel of a stored view keeps, from its four samples' words. Every resolve ends here: pixels.slang's one thread a
// pixel, a list's four, and a long list's group.
#pragma once
#ifdef VIEW_GLASS
#include "resolve_glass.slang"
#else
static const uint kPixelWords = 20u;  // of a pixel in groupWords: four samples' words and their layers
// A sample's stack ended by its opaque surface or the background.
uint4 endSample(inout Acc acc, int2 p, uint s) {
    uint od = loadMS(gRes.opaqueDraw, p, int(s));
    float4 oc = od != 0u ? loadMS(gRes.opaqueColor, p, int(s)) : float4(0);
    return endStack(acc, od, oc.rgb, oc.a > 0.5, gScene.step[0].background.rgb);
}

// The products of a pixel whose four samples end as `words`.
void storePixel(uint4 words[4], int2 p, uint front) {
    float4 ow;
    float3 sm;
    bool differ;
    combineSamples(words[0], words[1], words[2], words[3], ow, sm, differ);
    uint edge = 0;
    if (differ) {
        uint base = bumpTakeGuarded((BumpCounter*)gRes.report, 16u);
        if (!bumpRefused(base)) {
            [ForceUnroll] for (uint s = 0; s < 4; ++s)
                [ForceUnroll] for (uint k = 0; k < 4; ++k) gRes.store[base + 4 * s + k] = words[s][k];
            edge = base / 16 + 1;
        }
    }
    gRes.outOW.Store(p, ow);
    gRes.outS.Store(p, float4(sm, 0.0));
    gRes.outEdge.Store(p, edge);
    if (gRes.entities != nullptr)
        gRes.outEntity.Store(p, front != kNoDraw ? gRes.entities[entitySlot(front)] : 0u);
    gRes.outDepth.Store(p, loadMS(gRes.opaqueDepth, p, 0));
}

// Those of a pixel without a list.
void resolvePixel(int2 p) {
    uint4 words[4];
    uint front = kNoDraw;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        Acc acc = emptyAcc();
        words[s] = endSample(acc, p, s);
        if (s == 0) front = acc.front;
    }
    storePixel(words, p, front);
}
// Defined placeholders.
void storeNothing(int2 p) {
    gRes.outOW.Store(p, float4(0));
    gRes.outS.Store(p, float4(0));
    gRes.outEdge.Store(p, 0u);
    if (gRes.entities != nullptr) gRes.outEntity.Store(p, 0u);
    gRes.outDepth.Store(p, 0.0);
}
#endif
