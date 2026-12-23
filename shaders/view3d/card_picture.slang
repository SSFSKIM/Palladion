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
};
CardPicture* cardPictures(Shaded* v) { return (CardPicture*)(v->chunks + v->count); }
uint64_t* cardProducts(Shaded* v, CardPicture c) { return (uint64_t*)(v + 1) + c.products; }

float cardDecode1(float x) { return x <= 0.04045 ? x / 12.92 : pow((x + 0.055) / 1.055, 2.4); }
// What the card shows at a pixel: display-linear light times alpha.
float4 cardPicture(Shaded* v, uint card, uint2 p) {
    CardPicture* all = cardPictures(v);
    const CardPicture c = all[card];
    const float4 e = layerAt((uint*)all, cardProducts(v, c), c.place, p);
    if (e.a <= 0.0) return float4(0);
    const float3 s = e.rgb / e.a;
    return float4(float3(cardDecode1(s.r), cardDecode1(s.g), cardDecode1(s.b)) * e.a, e.a);
}
