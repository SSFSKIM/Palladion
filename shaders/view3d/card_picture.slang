// A card read as a picture: the tiles of a kept layer (coverage2d_layer.slang) on the card's plane. After shade.slang,
// whose Shaded leads to the cards' records, one after the last chunk, and to the products that hold their words.
#pragma once
#include "card_cells.slang"
static const uint kCardChunk = 0xFFFFFFFFu;  // a Chunk's mesh where it is a card's picture; its record is `vertices`
struct CardPicture {
    float4 plane;   // a place in cells on the plane: times xy, plus zw; of one that leans, its depth: times xy of a place in the picture, plus z
    uint draw;
    uint id;        // that its opaque tiles are drawn with
    uint place;     // words from the first record
    uint products;  // of the addresses after Shaded, the first picture's
    float4 across;  // a cell along x, then along y, in pixels
    float2 from;    // the pixel of the first part's corner
    uint rest;      // of the addresses after Shaded, CardDraws
    float depth;    // everywhere on it, or below 0 of one that leans
    bool leans() { return depth < 0.0; }
    float3 depthThere(float2 p) { return leans() ? float3(dot(plane.xy, p) + plane.z, plane.xy) : float3(depth, 0.0, 0.0); }  // and its slopes
};
// What sort_cards.slang writes beside the runs.
struct CardDraws {
    uint draw[4];   // the indirect draw of the opaque runs
    uint* bins;     // a bit for each card in the order of its record, for each 8 x 8 pixels: whether a tile there is partly covered
    uint words;     // of them there; of more than one, a word goes before them that says which are not zero. None: no card shows
    uint ordered;   // how many of the records, from the first on, are in the order of depth at every pixel, the nearest first
};
CardDraws* cardDraws(Shaded* v, CardPicture first) { return (CardDraws*)((uint64_t*)(v + 1) + first.rest); }
CardPicture* cardPictures(Shaded* v) { return (CardPicture*)(v->more + v->pictures); }
uint64_t* cardProducts(Shaded* v, CardPicture c) { return (uint64_t*)(v + 1) + c.products; }

LayerSpot cardSpot(Shaded* v, CardPicture* all, CardPicture c, uint2 p) { return layerSpot((uint*)all, cardProducts(v, c), c.place, p); }
float4 cardPicture(Shaded* v, uint card, uint2 p) {
    CardPicture* all = cardPictures(v);
    return cardLight(cardSpot(v, all, all[card], p));
}
