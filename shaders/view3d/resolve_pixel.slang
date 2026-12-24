// What a pixel of a stored view keeps, from its four samples' words. Every resolve ends here: pixels.slang's one thread a
// pixel, a list's four, and a long list's group.
#pragma once
#ifdef VIEW_GLASS
#include "glass_pixel.slang"
#else
#ifdef VIEW_IDS
#ifdef VIEW_LIT
#include "lit.slang"
static float litDepth;  // of the pixel in hand
#endif
// The words of a pixel's opaque samples, shaded: what every pixel stores before any list of it is folded.
void opaqueSamples(int2 p, out uint4 words[4], out uint front) {
    float4 c[4];
#ifdef VIEW_LIT
    uint draw;
    litSamples(gRes.shaded, p, gScene.step[0].background.rgb, c, draw, litDepth);
    front = draw != 0u ? (draw - 1u) << 16 : kNoDraw;
#else
    uint id[4];
    [ForceUnroll] for (uint s = 0; s < 4; ++s) id[s] = loadMS(gRes.opaqueDraw, p, int(s));
    sampleColours(id, p, gScene.step[0].background.rgb, c);
    front = id[0] != 0u ? drawOf(gRes.shaded, id[0]) << 16 : kNoDraw;
#endif
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        const bool lit = c[s].a > 0.5;
        const float3 o = lit ? float3(0) : c[s].rgb, l = lit ? c[s].rgb : float3(0);
        words[s] = uint4(packHalf2(o.r, o.g), packHalf2(o.b, c[s].a), packHalf2(l.r, l.g), packHalf2(l.b, 0.0));
    }
}
#ifdef VIEW_AIR
#include "air.slang"
AirHead* viewAir() { return (AirHead*)(gScene.step + 1); }
// A pixel's opaque samples, or the background's, seen through the air. Every kernel that shades has them in halves.
uint4 shownWords(float3 c) { return uint4(packHalf2(c.r, c.g), packHalf2(c.b, 0.0), 0u, 0u); }
struct WordsInAir : AirSamples {
    uint4 words[4];
    [mutating] void seen(uint those, AirSum sum) {
        AirHead* air = viewAir();
        const bool mixes = airMixes(sum);
        uint lit = 0u;
        [ForceUnroll] for (uint i = 0; i < 4; ++i) lit |= uint(unpackHalf2(words[i].y).y > 0.5) << i;
        AirOnShown shown;
        if ((those & ~lit) != 0u) shown = airOnShown(air, sum);
        const Air a = airOver(sum);
        uint4 before = uint4(0), after = uint4(0);
        [ForceUnroll] for (uint i = 0; i < 4; ++i) {
            if ((those >> i & 1u) == 0u) continue;
            const uint4 w = words[i];
            if ((lit >> i & 1u) == 0u) {
                words[i] = shownWords(shown.over(float3(unpackHalf2(w.x), unpackHalf2(w.y).x)));
                continue;
            }
            const float3 l = float3(unpackHalf2(w.z), unpackHalf2(w.w).x);
            if (!mixes) {
                const float3 r = a.left * l + a.light;
                const float W = a.leftWeight + a.weight;  // and the last half: at how much of the pixel its light was sent (root I4's C)
                words[i] = uint4(packHalf2(a.shown.r, a.shown.g), packHalf2(a.shown.b, W), packHalf2(r.r, r.g), packHalf2(r.b, W * airLuminance(r)));
                continue;
            }
            if (any(before != w)) before = w, after = shownWords(airOnLit(air, sum, l));  // most often all four are one
            words[i] = after;
        }
    }
};
void wordsInAir(int2 p, inout uint4 words[4]) {
    AirHead* air = viewAir();
    float s[4];
    [ForceUnroll] for (uint i = 0; i < 4; ++i)
#ifdef VIEW_LIT
        s[i] = litAlong[i] > 0.0 ? litAlong[i] : airDistance(air, 0.0);
#else
        s[i] = airDistance(air, loadMS(gRes.opaqueDepth, p, int(i)));
#endif
    WordsInAir those = {words};
    samplesInAir(air, float2(p) + 0.5, s, those);
    words = those.words;
}
#endif
#ifdef VIEW_CARDS
#include "flat_walk.slang"
#endif
// A sample's stack ended by what the pixel has stored: its opaque surface or the background, as endStack ends it. The
// front stays unnamed where no layer is: its entity is stored already.
uint4 endSample(inout Acc acc, int2 p, uint s) {
    const uint edge = gRes.outEdge.Load(p);
    float4 ow, l;
    if (edge != 0u) {
        uint* w = gRes.store + 16u * (edge - 1u) + 4u * s;
        ow = float4(unpackHalf2(w[0]), unpackHalf2(w[1]));
        l = float4(unpackHalf2(w[2]), unpackHalf2(w[3]));
    } else {
        ow = gRes.outOW.Load(p);
        l = gRes.outS.Load(p);
    }
    acc.O += acc.T * ow.rgb;
    acc.S += acc.T * l.rgb;
    acc.W += acc.T * ow.w;
    return uint4(packHalf2(acc.O.r, acc.O.g), packHalf2(acc.O.b, acc.W), packHalf2(acc.S.r, acc.S.g), packHalf2(acc.S.b, 0.0));
}
#else
// A sample's stack ended by its opaque surface or the background.
uint4 endSample(inout Acc acc, int2 p, uint s) {
    uint od = loadMS(gRes.opaqueDraw, p, int(s));
    float4 oc = od != 0u ? loadMS(gRes.opaqueColor, p, int(s)) : float4(0);
    return endStack(acc, od, oc.rgb, oc.a > 0.5, gScene.step[0].background.rgb);
}
#endif

// The products of a pixel whose four samples end as `words`; `again` where it has stored its opaque samples before.
void storePixel(uint4 words[4], int2 p, uint front, bool again = false) {
    float4 ow;
    float3 sm;
    bool differ;
    combineSamples(words[0], words[1], words[2], words[3], ow, sm, differ);
    uint edge = 0;
    if (differ) {
        uint base = 0;
#ifdef VIEW_IDS
        // Its own record again, if it has one.
        if (again) edge = gRes.outEdge.Load(p);
        if (edge != 0u) base = 16u * (edge - 1u);
        else
#endif
            base = bumpTakeGuarded((BumpCounter*)gRes.report, 16u);
        if (!bumpRefused(base)) {
            [ForceUnroll] for (uint s = 0; s < 4; ++s)
                [ForceUnroll] for (uint k = 0; k < 4; ++k) gRes.store[base + 4 * s + k] = words[s][k];
            edge = base / 16 + 1;
        }
    }
    gRes.outOW.Store(p, ow);
#ifdef VIEW_LIT
    gRes.outS.Store(p, float4(sm, ow.w));  // for a reader of light alone, the coverage beside it (regions/shutter.slang)
#else
    gRes.outS.Store(p, float4(sm, 0.0));
#endif
    gRes.outEdge.Store(p, edge);
    if (gRes.entities != nullptr && !(again && front == kNoDraw))
        ENTITY.Store(p, front != kNoDraw ? gRes.entities[entitySlot(front)] : 0u);
#ifdef VIEW_LIT
    if (!again) gRes.outDepth.Store(p, litDepth);
#else
    if (!again) gRes.outDepth.Store(p, loadMS(gRes.opaqueDepth, p, 0));
#endif
}
#endif
