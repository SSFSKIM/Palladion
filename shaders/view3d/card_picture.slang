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
    uint pad;
};
// What sort_cards.slang writes beside the runs.
struct CardDraws {
    uint draw[4];   // the indirect draw of the opaque runs
    uint* bins;     // a bit for each card in the order of its record, for each 8 x 8 pixels: whether a tile there is partly covered
    uint words;     // of them there; of more than one, a word goes before them that says which are not zero. None: no card shows
    uint ordered;   // whether the records are in the order of depth at every pixel, the nearest first
};
CardDraws* cardDraws(Shaded* v, CardPicture first) { return (CardDraws*)((uint64_t*)(v + 1) + first.rest); }
CardPicture* cardPictures(Shaded* v) { return (CardPicture*)(v->more + v->pictures); }
uint64_t* cardProducts(Shaded* v, CardPicture c) { return (uint64_t*)(v + 1) + c.products; }

float cardDecode1(float x) { return x <= 0.04045 ? x / 12.92 : pow((x + 0.055) / 1.055, 2.4); }
LayerSpot cardSpot(Shaded* v, CardPicture* all, CardPicture c, uint2 p) { return layerSpot((uint*)all, cardProducts(v, c), c.place, p); }
// Premultiplied, encoded. A card drawn for its frame alone has the frame's pixels for cells (drawn_cards.h): one is read.
float4 cardCells(LayerSpot spot) {
    if (spot.word == 0u) return float4(0);
    if ((spot.word & 7u) != LAYER_FULL || asfloat(spot.place[LAYER_WIDE / 4][LAYER_WIDE % 4]) > 1.5) return layerIn<true>(spot.place, spot.word, spot.words, spot.q);
    const uint4 ends = ((uint4*)spot.words)[0];
    const uint2 own = uint2(spot.q) + uint(LAYER_BORDER);
    const float4 v = (layerWide(ends.xy) + layerBytes(spot.words[4u + own.y * uint(LAYER_PITCH) + own.x]) * layerWide(ends.zw) * (1.0f / 255.0f)) * (1.0f / 65535.0f);
    return min(v, float4(1.0));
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
