// The cards of a frame with a shutter, read as pictures at any moment of it (cpp/render/view3d/src/moment_step.h has what
// is made of them and in which order). No view of the frame has them: a card's place is known at every moment, so a pixel
// asks the card itself. After half16.slang.
//
// Cards are numbered from the nearest to the farthest, one order for the whole shutter. What a view shows at a pixel is
// placed among them by a *rank*: how many of them lie before it. Two are kept of a pixel, 11 bits each, the nearer thing's
// first, and then how many of its samples have that one; where that isn't all four, their part of its light is kept too.
//
// A card at an angle to the picture has another depth at each pixel. It has its place in the order of the others too, which
// holds wherever two of them lie over one another in both views, but a rank says nothing of it: beside the ranks a pixel
// keeps a bit for each plane with such cards that lies behind what it shows. With UPRIGHT defined none leans.
//
// One that stands on another, or goes through it, is there in several pieces (cpp/render/view3d/src/card_order.h), each with
// its own place in the order: of a piece only what lies on its side of the other's plane is there, at a pixel and a moment.
#pragma once
#include "card_cells.slang"
#include "draw_code.slang"
#include "sheet_table.slang"

static const uint kMoments = 8u;  // at (k + 0.5) / 8 of the shutter
#ifdef UPRIGHT
static const bool kMayLean = false;
#else
static const bool kMayLean = true;
#endif
struct MomentCard {
    float4 turn[kMoments];  // cells gained by a pixel of the picture along x, then along y
    float2 from[kMoments];  // cells at the middle of pixel 0
    uint place;             // words of `places`
    uint leans;             // 0, or its plane's bit, and one
    uint cuts;              // how many it is a piece by, and above those 8 bits the first of them
    uint pad;
    float4 bend[kMoments];  // of one that leans: the cells above are over this times the pixel and 1
};
// Of cards at an angle: their depth in the first view and in the second, times a pixel of the view and 1. Two planes with
// the same bit are apart: each is asked in its own box of a view's pixels.
struct LeaningPlane { float4 depth[2]; float4 box; uint bit, pad0, pad1, pad2; };
// By how much a card is nearer than the plane that it is cut along, times a pixel and 1, at the shutter's start and at its
// end. The piece is where it is not below 0, or, where first.w is 0, where it is. A cut that turns back
// (last.w set) has its lines at all eight moments straight after these.
struct CardCut { float4 first, last; };
// Its place at a moment of the shutter, 0 to 1: straight on between two of the eight, and outside them.
struct MomentPlace {
    float4 turn;
    float2 from;
    float3 bend;
    bool leans;
    float2 at(float2 pixel) {  // below 0 where there is none, behind the camera
        const float2 q = turn.xy * pixel.x + turn.zw * pixel.y + from;
        if (!(kMayLean && leans)) return q;
        const float w = dot(bend, float3(pixel, 1.0));
        return w > 1e-4 ? q / w : float2(-1.0);
    }
    __init(MomentCard* card, float t) {
        const float s = t * float(kMoments) - 0.5;
        const uint j = uint(clamp(s, 0.0, float(kMoments) - 1.5));
        const float f = s - float(j);
        turn = lerp(card->turn[j], card->turn[j + 1u], f), from = lerp(card->from[j], card->from[j + 1u], f);
        leans = false, bend = float3(0);
        if (kMayLean) leans = card->leans != 0u;
        if (kMayLean && leans) bend = lerp(card->bend[j].xyz, card->bend[j + 1u].xyz, f);
    }
};
MomentPlace cardMoment(MomentCard* card, uint j) { return MomentPlace(card, (float(j) + 0.5) / float(kMoments)); }
// The moments between which it goes straight, from the shutter's first to its last.
static const uint kBends = kMoments + 2u;
float cardBend(uint n) { return n == 0u ? 0.0 : n > kMoments ? 1.0 : (float(n) - 0.5) / float(kMoments); }
struct Cards {
    MomentCard* of;
    uint64_t* products;
    uint* places;
    float* depths;  // theirs in the first view, then in the second, never one nearer than those before it
    // For each 8 x 8 pixels of the picture a bit for each card whose picture passes there within the shutter: `words`, and
    // where that is more than one, another before them that says which are not zero.
    uint* bins;
    uint* tiles;    // of the views: a CardTile's word each; then a dispatch's three and one more, and the tiles that csCardLight does
    uint4* light;   // for each pixel of the picture, in those: the cards' mean light, the mean of what they let through, that at each moment;
                    // and with `sheets`, behind all of these, what CardsLit says of each pixel
    uint4* spans;   // for each view and tile: the least rank there, and above it the most, a half each; of the planes that
                    // lean those behind something there, and those behind all
    LeaningPlane* leaning;
    CardCut* cuts;
    uint2 size;     // of the picture
    uint count, words;
    float2 range;   // draw_code.slang's, of the two views
    uint leaningCount, lightRoom;  // the second: records of `pixelLight`
    // Of a frame some of whose cards stand in the scene's light, or null: a SweptSheet for each card; the light at the corners of their
    // tiles, paperRecord's; the places of the pixels that ask for themselves, with the table that says which; and the light at those.
    uint64_t sheets;
    uint4* cellLight;
    LightPlaces* pixelPlaces;
    uint4* pixelLight;
    // Whether what a card shows at a place of its picture may change within the shutter, as the light on it does.
    bool turns(uint k) { return sheets != 0u && ((SweptSheet*)sheets)[k].turns(); }
    uint stride() { return words > 1u ? words + 1u : words; }
};
static const uint kRankBits = 11u, kRankMask = (1u << kRankBits) - 1u;

// How much farther than a card a solid may lie and still touch it, by the card's slopes: tier1_depth.slang's `touching`, 1/256 of a
// pixel across the surface or 2^-18 of the depth. What touches lies under the card, as one drawn before it does without a shutter.
float cardTouches(float z, float2 slope) { return (abs(slope.x) + abs(slope.y)) * 0x1p-8 + abs(z) * 0x1p-18; }
// How many cards lie before what is at depth `z` in a view; those that touch it do.
uint cardRank(Cards* cards, uint view, float z) {
    float* at = cards->depths + view * cards->count;
    const float from = z - cardTouches(z, 0.0);
    uint lo = 0u, hi = cards->count;
    while (lo < hi) {
        const uint mid = (lo + hi) / 2u;
        if (at[mid] >= from) lo = mid + 1u;
        else hi = mid;
    }
    return lo;
}

// Which planes of those that lean lie behind it, at a pixel of the view.
uint cardsBehind(Cards* cards, uint view, float2 pixel, float z) {
    uint behind = 0u;
    if (!kMayLean) return behind;
    for (uint j = 0; j < cards->leaningCount; ++j) {
        LeaningPlane* plane = cards->leaning + j;
        const float4 box = plane->box;
        if (any(pixel < box.xy) || any(pixel > box.zw)) continue;
        const float3 d = plane->depth[view].xyz;
        behind |= dot(d, float3(pixel, 1.0)) < z - cardTouches(z, d.xy) ? 1u << plane->bit : 0u;
    }
    return behind;
}

// A piece's part of a pixel at a moment. The moments ask at places all over the pixel, so that the line that a card is cut
// along, which has no cover of its own, is as smooth as they are many; and what one piece has there the other has not.
bool cardThere(Cards* cards, uint cuts, float2 pixel, float t) {
    if (!kMayLean) return true;
    const float3 at = float3(pixel + frac(float2(3.0, 11.056) * t) - 0.5, 1.0);
    CardCut* cut = cards->cuts + (cuts >> 8u);
    for (uint i = 0; i < (cuts & 0xffu); ++i) {
        const bool nearer = cut->first.w != 0.0;
        float3 line = lerp(cut->first.xyz, cut->last.xyz, t);
        if (cut->last.w != 0.0) {
            const float s = t * float(kMoments) - 0.5;
            const uint j = uint(clamp(s, 0.0, float(kMoments) - 1.5));
            float4* lines = (float4*)(cut + 1u);
            line = lerp(lines[j].xyz, lines[j + 1u].xyz, s - float(j));
            cut = cut + kMoments / 2u;
        }
        if ((dot(line, at) >= 0.0) != nearer) return false;
        cut = cut + 1u;
    }
    return true;
}
// Of the pixels from `lo` up to `hi`, over the shutter: 0 where the piece has nothing, 1 where it is cut, 2 where it is whole.
uint cardWhole(Cards* cards, uint cuts, float2 lo, float2 hi) {
    uint whole = 2u;
    if (!kMayLean) return whole;
    const float2 mid = 0.5 * (lo + hi) - 0.5, half_ = 0.5 * (hi - lo) + 0.01;
    CardCut* cut = cards->cuts + (cuts >> 8u);
    for (uint i = 0; i < (cuts & 0xffu); ++i) {
        const float3 a = cut->first.xyz, b = cut->last.xyz;
        const float2 at = float2(dot(a, float3(mid, 1.0)), dot(b, float3(mid, 1.0))), reach = float2(dot(abs(a.xy), half_), dot(abs(b.xy), half_));
        float least = min(at.x - reach.x, at.y - reach.y), most = max(at.x + reach.x, at.y + reach.y);
        const bool nearer = cut->first.w != 0.0;
        if (cut->last.w != 0.0) {
            float4* lines = (float4*)(cut + 1u);
            for (uint j = 0u; j < kMoments; ++j) {
                const float3 line = lines[j].xyz;
                const float midAt = dot(line, float3(mid, 1.0)), around = dot(abs(line.xy), half_);
                least = min(least, midAt - around), most = max(most, midAt + around);
            }
            cut = cut + kMoments / 2u;
        }
        if (!nearer) {
            const float was = least;
            least = -most, most = -was;
        }
        if (most < 0.0) return 0u;
        if (least <= 0.0) whole = 1u;
        cut = cut + 1u;
    }
    return whole;
}

// A depth as the textures of halves keep it (draw_code.slang): of a card about as near, the card is before it.
float cardDepthOf(Cards* cards, uint view, float kept) { return depthOf(kept * (1.0 - 1.0 / 1024.0), cards->range[view]); }
uint cardRankOf(Cards* cards, uint view, float kept) { return cardRank(cards, view, cardDepthOf(cards, view, kept)); }

// What a tile of 16 x 16 pixels of a view has of cards. OVER: over all that the views show there; COVER: and nothing of
// that is seen; AMONG: something of the views may lie before one of them.
enum CardTile : uint { NONE = 0u, OVER = 1u, COVER = 2u, AMONG = 3u };
struct CardWord {
    uint word;
    CardTile kind() { return CardTile(word & 3u); }
    uint moments() { return 1u << (word >> 2u & 7u); }  // of the shutter, at which they are asked
    bool still() { return (word & 32u) != 0u; }      // so that they are read as in a frame without a shutter
    uint until() { return word >> 6u & kRankMask; }  // none from this one on is seen
    bool cut() { return (word >> 17u & 1u) != 0u; }  // one is cut there, which is asked at every moment even if all is still
    bool turns() { return (word >> 18u) != 0u; }     // the light on one changes, so that it is too
    bool fixed() { return still() && !turns(); }     // one read of a card does for all of them
    __init(uint w) { word = w; }
    __init(CardTile kind, uint moments, bool still, uint until, bool cut, bool turns) { word = uint(kind) | firstbithigh(moments) << 2u | (still ? 32u : 0u) | until << 6u | (cut ? 1u << 17u : 0u) | (turns ? 1u << 18u : 0u); }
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
CardWords cardTile(uint64_t* products, uint4* place, uint2 tile) {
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
    to.words = (uint*)products[of[1].x];
    to.word = to.words[own.y * where.z + own.x], to.part = part;
    return to;
}
CardWords cardTile(Cards* cards, uint4* place, uint2 tile) { return cardTile(cards->products, place, tile); }
// Whether a card hides all of the pixels from `lo` up to `hi` throughout the shutter.
bool cardHides(Cards* cards, uint k, uint2 lo, uint2 hi) {
    MomentCard* card = cards->of + k;
    if (card->cuts != 0u && cardWhole(cards, card->cuts, float2(lo), float2(hi)) != 2u) return false;
    const float2 mid = 0.5 * (float2(lo) + float2(hi) - 1.0), half_ = 0.5 * (float2(hi - lo) - 1.0);
    const bool leans = card->leans != 0u;
    float2 from = float2(1e30), to = float2(-1e30);
    for (uint n = 0; n < kBends; ++n) {
        const MomentPlace place = MomentPlace(card, cardBend(n));
        if (leans) {
            [ForceUnroll] for (uint c = 0; c < 4u; ++c) {
                const float2 at = place.at(mid + select(uint2(c, c >> 1u) & 1u == 0u, -half_, half_));
                from = min(from, at), to = max(to, at);
            }
            continue;
        }
        const float2 at = place.at(mid), reach = abs(place.turn.xy) * half_.x + abs(place.turn.zw) * half_.y;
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

// What a card shows at a pixel and a moment, times how much of it is there: `ink` as it was drawn, without a look, and in w what it hides
// of the things behind it; and of one that stands in the scene's light instead `lit`, that light, and in w how much of the pixel it
// is sent from (place_picture.slang's S and W). So such a card's light is averaged over the shutter and goes through the look with that
// of the solids about it, as theirs does.
struct CardShown {
    float4 ink;
#ifdef LIT_CARDS
    float4 lit;
#endif
    __init() { this = CardShown(float4(0.0)); }
    __init(float4 drawn) {
        ink = drawn;
#ifdef LIT_CARDS
        lit = 0.0;
#endif
    }
    float hides() { return ink.w; }
    bool none() {
#ifdef LIT_CARDS
        if (any(lit != 0.0)) return false;
#endif
        return all(ink == 0.0);
    }
    // Behind what leaves `left`.
    void under(float left, inout float4 ow, inout float3 s) {
        ow.xyz += left * ink.xyz;
#ifdef LIT_CARDS
        ow.w += left * lit.w, s += left * lit.xyz;
#endif
    }
};
// What some of them show, the nearest first, and what they let through.
struct CardsFront {
    float4 ow;  // what shows without the look, and how much of the pixel the scene's light is sent from
    float3 s;
    float left;
    __init() { ow = 0.0, s = 0.0, left = 1.0; }
    [mutating] void add(CardShown v) { v.under(left, ow, s), left *= 1.0 - v.hides(); }
    bool same(CardsFront o) { return all(ow == o.ow) && all(s == o.s) && left == o.left; }
};
// Of a pixel's cards that stand in the scene's light, where all cards lie over what the views show: the means of S, W and C.
struct CardsLit {
    float3 s;
    float w, c;
    uint4 packed() { return uint4(packHalf2(s.x, s.y), packHalf2(s.z, w), packHalf2(c, 0.0), 0u); }
    __init() { s = 0.0, w = 0.0, c = 0.0; }
    __init(uint4 p) {
        const float2 last = unpackHalf2(p.y);
        s = float3(unpackHalf2(p.x), last.x), w = last.y, c = unpackHalf2(p.z).x;
    }
};
#ifdef LIT_CARDS
// The light on a card's sheet at a pixel and a moment of the shutter: between two moments, or the one that it was asked at, each as the
// pixel asked for itself, or between the corners of its tile. A pixel that shows the sheet between two moments and at neither of them has the corners' too.
PaperLight sheetLight(Cards* cards, SweptSheet s, MomentCard* card, uint2 of, float t) {
    const uint2 pixel = s.turns() ? of : s.once(MomentPlace(card, t).at(float2(of)));
    const uint2 tile = pixel / kSheetTile;
    PaperLight sum = PaperLight();
    if (!s.within(tile)) return sum;
    const float at = clamp(t * float(kSheetMoments) - 0.5, 0.0, float(kSheetMoments - 1u));
    const uint before = s.turns() ? min(uint(at), kSheetMoments - 2u) : 0u;
    const float f = s.turns() ? at - float(before) : 0.0;
    const float2 u = (float2(pixel % kSheetTile) + 0.5) / float(kSheetTile);
    [loop] for (uint k = 0; k < 2u; ++k) {
        const float share = k == 0u ? 1.0 - f : f;
        if (share == 0.0) continue;
        const uint m = before + k;
        const SheetTile asks = sheetTiles(cards->pixelPlaces)[s.tile(tile, m)];
        const uint lane = asks.lane(pixel);
        if (sheetAsks(asks, lane)) {
            const uint n = asks.first + sheetRank(asks, lane);
            if (n < cards->lightRoom) sum.add(cards->pixelLight[n], share);  // else the frame is drawn again
            continue;
        }
        const float weight = any(asks.bits != 0u) ? 1e-3 * share : share;
        [ForceUnroll] for (uint c = 0; c < 4u; ++c) {
            const float2 w = select(uint2(c, c >> 1u) & 1u != 0u, u, 1.0 - u);
            sum.add(cards->cellLight[s.place(tile + uint2(c & 1u, c >> 1u), m)], weight * w.x * w.y);
        }
    }
    return sum;
}
// What paper of these colours shows under it, `shown` being display-linear light times alpha. As in sheet_lit.slang light that was
// added beyond the alpha is taken for colour of the paper.
CardShown sheetShown(PaperLight light, float4 shown) {
    CardShown to = CardShown(float4(0.0, 0.0, 0.0, shown.a));
    const float much = max(shown.a, max(shown.r, max(shown.g, shown.b)));
    if (much > 0.0) to.lit = float4(light.weight > 0.0 ? much * (light.black + toLight(shown.rgb / much) * light.colour) / light.weight : float3(0.0), much);
    return to;
}
#endif

// One card at a pixel, at one moment after another: light times alpha, and alpha. Where a tile has one colour the moments
// that stay in it cost no read.
struct CardReader {
    MomentCard* card;
    uint4* place;   // its LayerPlace
    uint cuts;
    uint had;       // the last such tile
    uint hadPart;
    float4 value;
#ifdef LIT_CARDS
    SweptSheet sheet;
#endif
    __init(Cards* cards, uint k) {
        card = cards->of + k;
        place = (uint4*)(cards->places + card->place);
        cuts = kMayLean ? card->cuts : 0u;
        had = 0u, hadPart = ~0u, value = float4(0);
#ifdef LIT_CARDS
        sheet = ((SweptSheet*)cards->sheets)[k];
#endif
    }
    // At a moment of the shutter, 0 to 1.
    [mutating] CardShown time(Cards* cards, uint2 pixel, float t, bool still) { return there(cards, pixel, t) ? shows(cards, pixel, t, whole(cards, pixel, t, still)) : CardShown(); }
    // Whether it is on its side of what it is cut along; and all of the card that it is a piece of.
    bool there(Cards* cards, uint2 pixel, float t) { return !kMayLean || cuts == 0u || cardThere(cards, cuts, float2(pixel), t); }
    // What that shows in the light of the moment: a card that isn't in the scene's shows itself.
    CardShown shows(Cards* cards, uint2 pixel, float t, float4 paper) {
#ifdef LIT_CARDS
        if (sheet.lit() && any(paper > 0.0)) return sheetShown(sheetLight(cards, sheet, card, pixel, t), paper);
#endif
        return CardShown(paper);
    }
    // Its picture there, in no light.
    [mutating] float4 whole(Cards* cards, uint2 pixel, float t, bool still) {
        const float2 q = MomentPlace(card, t).at(float2(pixel));
        if (!(q.x >= 0.0 && q.y >= 0.0)) return float4(0);
        const uint2 tile = uint2(q) / uint(LAYER_TILE);
        const CardWords at = cardTile(cards, place, tile);
        const uint kind = at.word & 7u;
        if (kind == LAYER_EMPTY) return float4(0);
        if (kind == LAYER_ONE && at.word == had && at.part == hadPart) return value;
        LayerSpot spot;
        spot.place = place, spot.word = at.word, spot.words = at.words + (at.word >> 4), spot.q = q - float2(tile * uint(LAYER_TILE));
        value = cardLightOf(cardCellsNear(spot, still));
        had = at.word, hadPart = at.part;
        return value;
    }
};
