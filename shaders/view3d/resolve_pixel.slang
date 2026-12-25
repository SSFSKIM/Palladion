// What a pixel of a stored view keeps, from its four samples' words. Every resolve ends here: pixels.slang's one thread a
// pixel, a list's four, and a long list's group.
#pragma once
#ifdef VIEW_GLASS
#include "glass_pixel.slang"
#else
#ifdef VIEW_IDS
#ifdef VIEW_LIT
#include "lit.slang"
#endif
#ifdef VIEW_EDGES
float ocioTableAt(uint i) { return ((float*)(gRes.edges + 1))[gRes.edges->tables + i]; }
#include "finished.slang"
#else
uint4 sampleWords(float4 colour) {
    const bool lit = colour.a > 0.5;
    const float3 o = lit ? float3(0) : colour.rgb, l = lit ? colour.rgb : float3(0);
    return uint4(packHalf2(o.r, o.g), packHalf2(o.b, colour.a), packHalf2(l.r, l.g), packHalf2(l.b, 0.0));
}
// The words of a pixel's opaque samples, shaded: what every pixel stores before any list of it is folded.
void opaqueSamples(int2 p, out uint4 words[4], out uint front) {
    float4 c[4];
#ifdef VIEW_LIT
    uint draw;
    litSamples(gRes.shaded, p, gScene.step[0].background.rgb, c, draw);
    front = draw != 0u ? (draw - 1u) << 16 : kNoDraw;
#else
    uint id[4];
    [ForceUnroll] for (uint s = 0; s < 4; ++s) id[s] = loadMS(gRes.opaqueDraw, p, int(s));
    sampleColours(id, p, gScene.step[0].background.rgb, c);
    front = id[0] != 0u ? drawOf(gRes.shaded, id[0]) << 16 : kNoDraw;
#endif
    [ForceUnroll] for (uint s = 0; s < 4; ++s) words[s] = sampleWords(c[s]);
}
#endif
#ifdef VIEW_CARDS
#include "flat_walk.slang"
#endif
// The films' raster lies over all else that a pixel shows.
uint4 filmOver(uint4 words, float4 film) {
    if (film.a == 0.0) return words;
    const float through = 1.0 - film.a;
    const float4 o = float4(unpackHalf2(words.x), unpackHalf2(words.y)) * through;
    const float3 l = float3(unpackHalf2(words.z), unpackHalf2(words.w).x) * through + film.rgb;
    return uint4(packHalf2(o.r, o.g), packHalf2(o.b, o.a + film.a), packHalf2(l.r, l.g), packHalf2(l.b, 0.0));
}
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

void storeEnd(int2 p, float4 ow, float3 sm, uint edge, uint front, bool again) {
    gRes.outOW.Store(p, ow);
#ifdef VIEW_LIT
    gRes.outS.Store(p, float4(sm, ow.w));  // for a reader of light alone, the coverage beside it (regions/shutter.slang)
#else
    gRes.outS.Store(p, float4(sm, 0.0));
#endif
    gRes.outEdge.Store(p, edge);
#ifndef VIEW_EDGES  // a cleaned pixel keeps its entity
    if (gRes.entities != nullptr && !(again && front == kNoDraw))
        ENTITY.Store(p, front != kNoDraw ? gRes.entities[entitySlot(front)] : 0u);
#endif
}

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
    storeEnd(p, ow, sm, edge, front, again);
}
#endif
