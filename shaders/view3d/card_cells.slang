// What the tiles of a card's picture (coverage2d_layer.slang) show at a place among their cells.
#pragma once
float inverse(float v) { return 1.0 / v; }
#define LAYER_READ_ALONE
#define LAYER_CELLS_PLAIN  // which a card's own picture has
#include "coverage2d_layer.slang"

float cardDecode1(float x) { return x <= 0.04045 ? x / 12.92 : pow((x + 0.055) / 1.055, 2.4); }
// The weights of the cells at -1, 0, 1 and 2 at a place `t` of the way from 0 to 1: Catmull and Rom's, through each value.
float4 cardWeights(float t) {
    const float a = t * t, b = a * t;
    return float4(a - 0.5 * (b + t), 1.5 * b - 2.5 * a + 1.0, 2.0 * a - 1.5 * b + 0.5 * t, 0.5 * (b - a));
}
// Premultiplied, encoded. A card drawn for its frame alone has that frame's pixels for cells (drawn_cards.h): one is read,
// or with BETWEEN, for a card that has moved since it was drawn, those round the place.
float4 cardCells<let BETWEEN : bool>(LayerSpot spot) {
    if (spot.word == 0u) return float4(0);
    if (!layerFine(spot.word) || asfloat(spot.place[LAYER_WIDE / 4][LAYER_WIDE % 4]) > 1.2) return layerIn<true>(spot.place, spot.word, spot.words, spot.q);
    const uint4 ends = ((uint4*)spot.words)[0];
    const uint2 own = uint2(spot.q) + uint(LAYER_BORDER);
    float4 bytes = layerBytes(layerCell(spot.word, spot.words + 4, own.x, own.y));
    const float2 at = spot.q - 0.5, base = floor(at), t = at - base;
    if (BETWEEN && any(t != 0.0)) {
        const uint2 from = uint2(int2(base) + LAYER_BORDER);
        const float4 x = cardWeights(t.x), y = cardWeights(t.y);
        bytes = float4(0);
        [ForceUnroll] for (uint b = 0; b < 4; ++b) {
            float4 row[4];
            [ForceUnroll] for (uint a = 0; a < 4; ++a) row[a] = layerBytes(layerCell(spot.word, spot.words + 4, from.x + a - 1u, from.y + b - 1u));
            bytes += y[b] * (x.x * row[0] + x.y * row[1] + x.z * row[2] + x.w * row[3]);
        }
    }
    const float4 v = (layerWide(ends.xy) + bytes * layerWide(ends.zw) * (1.0f / 255.0f)) * (1.0f / 65535.0f);
    return clamp(v, float4(0.0), float4(1.0));
}
// The same from linear reads of the cells instead of their exact mean over the pixel: a few 255ths off where lines are
// thin, which a mean of several moments hides.
float4 cardBetween4(uint word, uint* cells, float2 q) {
    const float2 at = q - 0.5, base = floor(at), t = at - base;
    const uint2 from = uint2(int2(base) + LAYER_BORDER);
    return lerp(lerp(layerBytes(layerCell(word, cells, from.x, from.y)), layerBytes(layerCell(word, cells, from.x + 1u, from.y)), t.x),
                lerp(layerBytes(layerCell(word, cells, from.x, from.y + 1u)), layerBytes(layerCell(word, cells, from.x + 1u, from.y + 1u)), t.x), t.y);
}
// `exact`: that mean all the same.
float4 cardCellsNear(LayerSpot spot, bool exact) {
    const float wide = asfloat(spot.place[LAYER_WIDE / 4][LAYER_WIDE % 4]), h = 0.25 * wide;
    if (exact || !layerFine(spot.word) || wide < 1.2) return cardCells<true>(spot);
    const uint4 ends = ((uint4*)spot.words)[0];
    uint* cells = spot.words + 4;
    const float4 b = 0.25 * (cardBetween4(spot.word, cells, spot.q + float2(-h, -h)) + cardBetween4(spot.word, cells, spot.q + float2(h, -h)) +
                             cardBetween4(spot.word, cells, spot.q + float2(-h, h)) + cardBetween4(spot.word, cells, spot.q + float2(h, h)));
    return clamp((layerWide(ends.xy) + b * layerWide(ends.zw) * (1.0f / 255.0f)) * (1.0f / 65535.0f), float4(0.0), float4(1.0));
}
// What the card shows at a pixel: display-linear light times alpha. What a colour has beyond its alpha is light that was
// added to it, and adds here too, as it would over black.
float cardLight1(float v, float a) { return (a > 0.0 ? cardDecode1(min(v / a, 1.0)) * a : 0.0) + cardDecode1(max(v - a, 0.0)); }
float4 cardLightOf(float4 e) { return float4(cardLight1(e.r, e.a), cardLight1(e.g, e.a), cardLight1(e.b, e.a), e.a); }
float4 cardLight(LayerSpot spot) { return cardLightOf(cardCells<false>(spot)); }
