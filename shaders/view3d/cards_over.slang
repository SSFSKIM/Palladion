// The light of a tile's cards where all of them lie over what the views show: Cards::light at a pixel, `own` in the tile of 16 x 16
// pixels of a view that has `across` of them and the picture a `margin` in. For csCardLight, and that of a frame whose cards stand in
// the scene's light (regions/shutter.slang), which knows the look.
#pragma once
#include "moment_cards.slang"
void cardsOverTile(Cards* cards, uint tile, uint across, uint margin, uint2 own) {
    const uint2 xy = uint2(tile % across, tile / across) * 16u + own - margin;
    if (any(xy >= cards->size)) return;
    const CardWord word = CardWord(cards->tiles[tile]);
    const uint n = word.moments(), until = word.until(), each = min(n, kMoments), runs = n / each;
    const bool still = word.still(), fixed = word.fixed();
    float3 light = float3(0);
    float through[kMoments];
#ifdef LIT_CARDS
    CardsLit lit = CardsLit();
#endif
    [ForceUnroll] for (uint i = 0; i < kMoments; ++i) through[i] = 0.0;
    // More moments than eight by several runs, each all along the shutter.
    for (uint run = 0; run < runs; ++run) {
        float left[kMoments];
        [ForceUnroll] for (uint i = 0; i < kMoments; ++i) left[i] = i < each ? 1.0 : 0.0;
#ifdef LIT_CARDS
        float4 sent[kMoments];
        [ForceUnroll] for (uint i = 0; i < kMoments; ++i) sent[i] = float4(0);
#endif
        CardBits bits = CardBits(cards, xy);
        while (bits.more()) {
            const uint k = bits.next();
            if (k >= until) break;
            CardReader card = CardReader(cards, k);
            bool open = false, had = false;
            float4 paper = float4(0);
            CardShown v = CardShown();
            for (uint i = 0; i < each; ++i) {
                if (left[i] <= 1.0 / 1024.0) continue;
                open = true;
                const float t = (float(i * runs + run) + 0.5) / float(n);
                if (!card.there(cards, xy, t)) continue;
                if (!still || !had) paper = card.whole(cards, xy, t, still);  // at rest it is the same at all
                if (!fixed || !had) v = card.shows(cards, xy, t, paper);
                had = true;
                light += left[i] * v.ink.rgb;
#ifdef LIT_CARDS
                sent[i] += left[i] * v.lit;
#endif
                left[i] *= 1.0 - v.hides();
            }
            if (!open) break;
        }
        [ForceUnroll] for (uint i = 0; i < kMoments; ++i) through[i] += left[i] / float(runs);
#ifdef LIT_CARDS
        [ForceUnroll] for (uint i = 0; i < kMoments; ++i) lit.s += sent[i].xyz, lit.w += sent[i].w, lit.c += sent[i].w * lightLuminance(sent[i].xyz);
#endif
    }
    float sum = 0.0;
    [ForceUnroll] for (uint i = 0; i < kMoments; ++i) sum += through[i];
    const float by = 1.0 / float(n);
    uint2 w = uint2(0u);  // fewer moments than eight each for a whole run of them
    [ForceUnroll] for (uint i = 0; i < kMoments; ++i) w[i / 4u] |= uint(through[i * each / kMoments] * 255.0 + 0.5) << (8u * (i % 4u));
    cards->light[xy.y * cards->size.x + xy.x] = uint4(packHalf2(light.r * by, light.g * by), packHalf2(light.b * by, sum / float(each)), w);
#ifdef LIT_CARDS
    lit.s *= by, lit.w *= by, lit.c *= by;
    cards->light[(xy.y + cards->size.y) * cards->size.x + xy.x] = lit.packed();
#endif
}
