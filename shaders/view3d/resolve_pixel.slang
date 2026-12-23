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
#ifdef VIEW_CARDS
// The partly covered tiles of cards at a pixel, from the nearest card on: read here, so that a pixel without anything else
// that is see-through has no list. A card is one layer of the pixel, at the samples that lie in front of what is opaque.
struct CardWalk {
    uint id[4];
    float depth[4];
    CardPicture* cards;
    uint* bins;
    uint words, word, bits;
    __init(int2 p) {
        cards = cardPictures(gRes.shaded);
        CardDraws* d = cardDraws(gRes.shaded, cards[0]);
        words = d->words;
        bins = d->bins + words * (uint(p.y) / 8u * ((gScene.step[0].size.x + 7u) / 8u) + uint(p.x) / 8u);
        word = 0u, bits = bins[0];
        [ForceUnroll] for (uint s = 0; s < 4; ++s) id[s] = 0u, depth[s] = 0.0;
    }
    [mutating] bool more() {
        while (bits == 0u) {
            if (++word >= words) return false;
            bits = bins[word];
        }
        return true;
    }
    [mutating] uint next() {
        const uint k = firstbitlow(bits);
        bits &= bits - 1u;
        return 32u * word + k;
    }
    [mutating] void loadOpaque(int2 p) {
        [ForceUnroll] for (uint s = 0; s < 4; ++s) id[s] = loadMS(gRes.opaqueDraw, p, int(s)), depth[s] = loadMS(gRes.opaqueDepth, p, int(s));
    }
    // The samples where it lies before the opaque surface; its own opaque tiles hold their samples themselves.
    uint shown(CardPicture c, float3 z) {
        uint m = 0u;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            const float at = sampleDepthAt(z.x, z.yz, s);
            if (id[s] == 0u || (id[s] != c.id && (at > depth[s] || (at == depth[s] && c.draw > drawOf(gRes.shaded, id[s]))))) m |= 1u << s;
        }
        return m;
    }
};
float3 cardPlaneAt(uint draw, int2 p) {
    const DrawRec q = gScene.draws[gScene.draws[draw].meta.w];
    return cardPlaneDepth(q.mvp[0], q.mvp[1], q.mvp[2], q.mvp[3], p);
}
void cardsOver(int2 p, inout uint4 words[4]) {
    CardWalk walk = CardWalk(p);
    const uint trial = walk.cards[0].pad;
    if ((trial & 1u) != 0u) return;
    if (!walk.more()) return;
    walk.loadOpaque(p);
    float3 light[4];
    float left[4];
    [ForceUnroll] for (uint s = 0; s < 4; ++s) light[s] = float3(0), left[s] = 1.0;
    uint open = 15u, changed = 0u;
    while (open != 0u && walk.more()) {
        const CardPicture c = walk.cards[walk.next()];
        const LayerSpot spot = cardSpot(gRes.shaded, walk.cards, c, uint2(p));
        if ((spot.word & 7u) == LAYER_EMPTY) continue;
        const uint m = walk.shown(c, cardPlaneAt(c.draw, p)) & open;
        if (m == 0u) continue;
        const float4 v = cardLight(spot);
        changed |= m;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            if ((m >> s & 1u) == 0u) continue;
            light[s] += left[s] * v.rgb;
            left[s] *= 1.0 - v.a;
            if (left[s] <= 0.0) open &= ~(1u << s);
        }
    }
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        if ((changed >> s & 1u) == 0u) continue;
        const uint4 w = words[s];
        const float4 ow = float4(unpackHalf2(w.x), unpackHalf2(w.y));
        const float3 l = float3(unpackHalf2(w.z), unpackHalf2(w.w).x);
        const float3 o = light[s] + left[s] * ow.rgb, r = left[s] * l;
        words[s] = uint4(packHalf2(o.r, o.g), packHalf2(o.b, left[s] * ow.w), packHalf2(r.r, r.g), packHalf2(r.b, 0.0));
    }
}
// Where the pixel has a list: the cards join it. How many links they add. The nodes are taken at once: with an atomic for
// each inside the loop, ahead of the group's barrier, an L4 stops for good in about one frame of a hundred.
void debugAdd(uint i, uint v) { InterlockedAdd(((uint*)gRes.report)[26u + i], v); }
void debugMax(uint i, uint v) { InterlockedMax(((uint*)gRes.report)[26u + i], v); }
uint cardsJoin(int2 p, uint pixel) {
    CardWalk walk = CardWalk(p);
    debugAdd(0u, 1u);
    if (walk.bits != 0u) debugAdd(1u, 1u);
    debugMax(2u, walk.words);
    if ((walk.cards[0].pad & 2u) != 0u) return 0u;
    uint links = 0u, base = 0u;
    [ForceUnroll] for (uint pass = 0u; pass < 2u; ++pass) {
        uint k = 0u;
        for (uint w = 0u; w < walk.words; ++w)
            for (uint bits = walk.bins[w]; bits != 0u; bits &= bits - 1u) {
                const CardPicture c = walk.cards[32u * w + firstbitlow(bits)];
                const LayerSpot spot = cardSpot(gRes.shaded, walk.cards, c, uint2(p));
                if ((spot.word & 7u) == LAYER_EMPTY) continue;
                if (pass == 0u) {
                    ++k;
                    continue;
                }
                const float3 z = cardPlaneAt(c.draw, p);
                const float4 v = cardLight(spot);
                uint* n = gRes.nodes + base + 8u * k;
                n[0] = k == 0u ? gRes.heads[pixel] : base / 8u + k;
                n[1] = asuint(z.x), n[2] = asuint(z.y), n[3] = asuint(z.z);
                n[4] = c.draw << 16, n[5] = packHalf2(v.r, v.g), n[6] = packHalf2(v.b, v.a), n[7] = walk.shown(c, z);
                ++k;
            }
        if (pass == 0u) {
            if (k == 0u) return 0u;
            debugAdd(3u, 1u), debugMax(4u, k);
            base = bumpTakeGuarded((BumpCounter*)(uint64_t(gRes.report) - 16ull), 8u * k);
            if (bumpRefused(base)) return 0u;
            walk.loadOpaque(p);
        } else {
            links = k;
        }
    }
    debugAdd(5u, 1u);
    gRes.heads[pixel] = base / 8u + links;
    return links;
}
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
    gRes.outS.Store(p, float4(sm, 0.0));
    gRes.outEdge.Store(p, edge);
    if (gRes.entities != nullptr && !(again && front == kNoDraw))
        gRes.outEntity.Store(p, front != kNoDraw ? gRes.entities[entitySlot(front)] : 0u);
#ifdef VIEW_LIT
    if (!again) gRes.outDepth.Store(p, litDepth);
#else
    if (!again) gRes.outDepth.Store(p, loadMS(gRes.opaqueDepth, p, 0));
#endif
}
#endif
