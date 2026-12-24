// The cards of a frame with a shutter, read as pictures at any moment of it (cpp/render/view3d/src/card_moments.h has what
// is made of them and in which order). No view of the frame has them: a card's place is known at every moment, so a pixel
// asks the card itself. After half16.slang.
//
// Cards are numbered from the nearest to the farthest, one order for the whole shutter. What a view shows at a pixel is
// placed among them by a *rank*: how many of them lie before it.
#pragma once
#include "card_cells.slang"
#include "draw_code.slang"

static const uint kMoments = 8u;  // at (k + 0.5) / 8 of the shutter
struct MomentCard {
    float4 turn[kMoments];  // cells gained by a pixel of the picture along x, then along y
    float2 from[kMoments];  // cells at the middle of pixel 0
    float4 across[2];       // at the first moment and the last: pixels gained by a cell along x, then along y
    float2 at[2];           // and the pixel of the picture's first cell's corner
    uint place;             // words of `places`
    uint pad0, pad1, pad2;
};
struct Cards {
    MomentCard* of;
    uint64_t* products;
    uint* places;
    float* depths;  // theirs in the first view, then in the second, never one nearer than those before it
    // For each 8 x 8 pixels of the picture a bit for each card whose picture passes there within the shutter: `words`, and
    // where that is more than one, another before them that says which are not zero.
    uint* bins;
    uint* tiles;    // of the views: a CardTile's word each; then a dispatch's three and one more, and the tiles that csCardLight does
    uint4* light;   // for each pixel of the picture, in those: the cards' mean light, the mean of what they let through, that at each moment
    uint* spans;    // for each view and tile: the least rank there, and above it the most, a half each
    uint2 size;     // of the picture
    uint count, words;
    float2 range;   // draw_code.slang's, of the two views
    uint pad0, pad1;
    // By view, the third the first one's without its nearest surfaces: the two ranks of what a pixel shows, 11 bits each, the
    // nearer first, and how many of its samples have that one; and, where that isn't all four, their part of its light.
    DescriptorHandle<Texture2D<uint>> ranks[3];
    DescriptorHandle<Texture2D<float4>> front[2];
    DescriptorHandle<Texture2DMS<float>> depth;  // the first view's samples, while the picture is made
    uint stride() { return words > 1u ? words + 1u : words; }
};
static const uint kRankBits = 11u, kRankMask = (1u << kRankBits) - 1u;

// How many cards lie before what is at depth `z` in a view; those in its plane do.
uint cardRank(Cards* cards, uint view, float z) {
    float* at = cards->depths + view * cards->count;
    uint lo = 0u, hi = cards->count;
    while (lo < hi) {
        const uint mid = (lo + hi) / 2u;
        if (at[mid] >= z) lo = mid + 1u;
        else hi = mid;
    }
    return lo;
}

// The same for a depth as the textures of halves keep it (draw_code.slang): of a card about as near, the card is before it.
uint cardRankOf(Cards* cards, uint view, float kept) { return cardRank(cards, view, depthOf(kept * (1.0 - 1.0 / 1024.0), cards->range[view])); }

// What a tile of 16 x 16 pixels of a view has of cards. OVER: over all that the views show there; COVER: and nothing of
// that is seen; AMONG: something of the views may lie before one of them.
enum CardTile : uint { NONE = 0u, OVER = 1u, COVER = 2u, AMONG = 3u };
struct CardWord {
    uint word;
    CardTile kind() { return CardTile(word & 3u); }
    uint moments() { return 1u << (word >> 2u & 3u); }
    bool still() { return (word & 16u) != 0u; }     // so that they are read as in a frame without a shutter
    uint until() { return word >> 5u & kRankMask; }  // none from this one on is seen
    __init(uint w) { word = w; }
    __init(CardTile kind, uint moments, bool still, uint until) { word = uint(kind) | firstbithigh(moments) << 2u | (still ? 16u : 0u) | until << 5u; }
};

// The cards of a pixel's bin in their order.
struct CardBits {
    uint* at;
    uint top, base, bits;
    __init(Cards* cards, uint2 pixel) {
        at = cards->bins + cards->stride() * (pixel.y / 8u * ((cards->size.x + 7u) / 8u) + pixel.x / 8u);
        base = 0u, top = cards->words > 1u ? at[0] : 0u, bits = cards->words == 1u ? at[0] : 0u;
    }
    [mutating] bool more() {
        if (bits != 0u) return true;
        if (top == 0u) return false;
        const uint word = firstbitlow(top);
        top &= top - 1u, base = 32u * word, bits = at[1u + word];
        return true;
    }
    [mutating] uint next() {
        const uint k = base + firstbitlow(bits);
        bits &= bits - 1u;
        return k;
    }
};

// A tile's word in a card's picture, `part` with what it names; LAYER_EMPTY where there is none.
struct CardWords { uint word; uint part; uint* words; };
CardWords cardTile(Cards* cards, uint4* place, uint2 tile) {
    CardWords to;
    to.word = LAYER_EMPTY, to.part = ~0u, to.words = nullptr;
    const uint4 grid = place[LAYER_ACROSS / 4];
    const uint2 at = tile / uint(LAYER_PART);
    if (at.x >= grid.x || at.y >= grid.y) return to;
    const uint part = at.y * grid.x + at.x;
    uint4* of = place + LAYER_PLACE_WORDS / 4 + LAYER_PART_WORDS / 4 * part;
    const uint4 where = of[0];
    const uint2 own = tile - where.xy;
    if (own.x >= where.z || own.y >= where.w) return to;
    to.words = (uint*)cards->products[of[1].x];
    to.word = to.words[own.y * where.z + own.x], to.part = part;
    return to;
}
// Whether a card hides all of the pixels from `lo` up to `hi` throughout the shutter.
bool cardHides(Cards* cards, uint k, uint2 lo, uint2 hi) {
    MomentCard* card = cards->of + k;
    const float2 mid = 0.5 * (float2(lo) + float2(hi) - 1.0), half_ = 0.5 * (float2(hi - lo) - 1.0);
    float2 from = float2(1e30), to = float2(-1e30);
    for (uint end = 0; end < 2u; ++end) {  // it goes straight between the two, but for a hair
        const float4 turn = card->turn[end * (kMoments - 1u)];
        const float2 at = turn.xy * mid.x + turn.zw * mid.y + card->from[end * (kMoments - 1u)], reach = abs(turn.xy) * half_.x + abs(turn.zw) * half_.y;
        from = min(from, at - reach), to = max(to, at + reach);
    }
    if (any(from < 0.0) || any(to >= 1e6)) return false;
    const uint2 first = uint2(from) / uint(LAYER_TILE), last = uint2(to) / uint(LAYER_TILE);
    if ((last.x - first.x + 1u) * (last.y - first.y + 1u) > 100u) return false;  // far too fast to ask for
    uint4* place = (uint4*)(cards->places + card->place);
    for (uint y = first.y; y <= last.y; ++y)
        for (uint x = first.x; x <= last.x; ++x)
            if ((cardTile(cards, place, uint2(x, y)).word & (LAYER_OPAQUE | 7u)) <= LAYER_OPAQUE) return false;
    return true;
}

// One card at a pixel, at one moment after another: light times alpha, and alpha. Where a tile has one colour the moments
// that stay in it cost no read.
struct CardReader {
    MomentCard* card;
    uint4* place;   // its LayerPlace
    uint had;       // the last such tile
    uint hadPart;
    float4 value;
    __init(Cards* cards, uint k) {
        card = cards->of + k;
        place = (uint4*)(cards->places + card->place);
        had = 0u, hadPart = ~0u, value = float4(0);
    }
    [mutating] float4 read(Cards* cards, uint2 pixel, float4 turn, float2 from, bool still) {
        const float2 q = turn.xy * float(pixel.x) + turn.zw * float(pixel.y) + from;
        if (!(q.x >= 0.0 && q.y >= 0.0)) return float4(0);
        const uint2 tile = uint2(q) / uint(LAYER_TILE);
        const CardWords at = cardTile(cards, place, tile);
        const uint kind = at.word & 7u;
        if (kind == LAYER_EMPTY) return float4(0);
        if (kind == LAYER_ONE && at.word == had && at.part == hadPart) return value;
        LayerSpot spot;
        spot.place = place, spot.word = at.word, spot.words = at.words + (at.word >> 4), spot.q = q - float2(tile * uint(LAYER_TILE));
        if (still) value = cardLightOf(cardCells<true>(spot));
        else value = cardLightOf(cardCellsNear(spot));
        had = at.word, hadPart = at.part;
        return value;
    }
    // At moment k of the eight.
    [mutating] float4 moment(Cards* cards, uint2 pixel, uint k, bool still) { return read(cards, pixel, card->turn[k], card->from[k], still); }
    // At any other, 0 to 1.
    [mutating] float4 time(Cards* cards, uint2 pixel, float t, bool still) {
        const float s = t * float(kMoments) - 0.5;
        const uint j = uint(clamp(s, 0.0, float(kMoments) - 1.5));
        const float f = s - float(j);
        return read(cards, pixel, lerp(card->turn[j], card->turn[j + 1u], f), lerp(card->from[j], card->from[j + 1u], f), still);
    }
};
