// A card read as a picture: the tiles of a kept layer (coverage2d_layer.slang) on the card's plane. After shade.slang,
// whose Shaded leads to the cards' records, one after the last chunk, and to the products that hold their words.
#pragma once
float inverse(float v) { return 1.0 / v; }
#define LAYER_READ_ALONE
#include "coverage2d_layer.slang"
static const uint kCardChunk = 0xFFFFFFFFu;  // a Chunk's mesh where it is a card's picture; its record is `vertices`
struct CardPicture {
    float4 plane;   // a place in cells on the plane: times xy, plus zw
    uint draw;
    uint id;        // that its opaque tiles are drawn with
    uint place;     // words from the first record
    uint products;  // of the addresses after Shaded, the first picture's
    float4 across;  // a cell along x, then along y, in pixels
    float2 from;    // the pixel of the first part's corner
    uint rest;      // of the addresses after Shaded, CardDraws
    float depth;    // everywhere on it
};
// What sort_cards.slang writes beside the runs.
struct CardDraws {
    uint draw[4];   // the indirect draw of the opaque runs
    uint* bins;     // a bit for each card in the order of its record, for each 8 x 8 pixels: whether a tile there is partly covered
    uint words;     // of them there; of more than one, a word goes before them that says which are not zero. None: no card shows
    uint ordered;   // whether the records are in the order of depth at every pixel, the nearest first
};
CardDraws* cardDraws(Shaded* v, CardPicture first) { return (CardDraws*)((uint64_t*)(v + 1) + first.rest); }
CardPicture* cardPictures(Shaded* v) { return (CardPicture*)(v->chunks + v->count); }
uint64_t* cardProducts(Shaded* v, CardPicture c) { return (uint64_t*)(v + 1) + c.products; }

float cardDecode1(float x) { return x <= 0.04045 ? x / 12.92 : pow((x + 0.055) / 1.055, 2.4); }
LayerSpot cardSpot(Shaded* v, CardPicture* all, CardPicture c, uint2 p) { return layerSpot((uint*)all, cardProducts(v, c), c.place, p); }
// The weights of the cells at -1, 0, 1 and 2 at a place `t` of the way from 0 to 1: Catmull and Rom's, through each value.
float4 cardWeights(float t) {
    const float a = t * t, b = a * t;
    return float4(a - 0.5 * (b + t), 1.5 * b - 2.5 * a + 1.0, 2.0 * a - 1.5 * b + 0.5 * t, 0.5 * (b - a));
}
// Premultiplied, encoded. A card drawn for its frame alone has the pixels of one view for cells (drawn_cards.h): there one
// is read, and in the other view of a shutter, where it has moved, those round the place.
float4 cardCells(LayerSpot spot) {
    if (spot.word == 0u) return float4(0);
    if ((spot.word & 7u) != LAYER_FULL || asfloat(spot.place[LAYER_WIDE / 4][LAYER_WIDE % 4]) > 1.5) return layerIn<true>(spot.place, spot.word, spot.words, spot.q);
    const uint4 ends = ((uint4*)spot.words)[0];
    const float2 at = spot.q - 0.5, base = floor(at), t = at - base;
    const uint2 own = uint2(int2(base) + LAYER_BORDER);
    float4 bytes;
    if (all(t == 0.0)) bytes = layerBytes(spot.words[4u + own.y * uint(LAYER_PITCH) + own.x]);
    else {
        const float4 x = cardWeights(t.x), y = cardWeights(t.y);
        bytes = float4(0);
        [ForceUnroll] for (uint b = 0; b < 4; ++b) {
            uint* row = spot.words + (4u + (own.y + b - 1u) * uint(LAYER_PITCH) + own.x - 1u);
            bytes += y[b] * (x.x * layerBytes(row[0]) + x.y * layerBytes(row[1]) + x.z * layerBytes(row[2]) + x.w * layerBytes(row[3]));
        }
    }
    const float4 v = (layerWide(ends.xy) + bytes * layerWide(ends.zw) * (1.0f / 255.0f)) * (1.0f / 65535.0f);
    return clamp(v, float4(0.0), float4(1.0));
}
// What the card shows at a pixel: display-linear light times alpha. What a colour has beyond its alpha is light that was
// added to it, and adds here too, as it would over black.
float cardLight1(float v, float a) { return (a > 0.0 ? cardDecode1(min(v / a, 1.0)) * a : 0.0) + cardDecode1(max(v - a, 0.0)); }
float4 cardLight(LayerSpot spot) {
    const float4 e = cardCells(spot);
    return float4(cardLight1(e.r, e.a), cardLight1(e.g, e.a), cardLight1(e.b, e.a), e.a);
}
float4 cardPicture(Shaded* v, uint card, uint2 p) {
    CardPicture* all = cardPictures(v);
    return cardLight(cardSpot(v, all, all[card], p));
}
