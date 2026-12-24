// What the frame draws of the cards' pictures: opaque tiles by the opaque raster, joined along their rows into runs of at
// most kRun; and for each 8 x 8 pixels, which cards have a partly covered tile there, for the resolve to read. A dispatch is
// one part of one card's picture.
#include "scene_types.slang"
#include "shade.slang"
#include "card_picture.slang"
static const uint kRun = 16u;  // abi.h's kRunTiles
struct SortCards {
    Shaded* shaded;
    uint* bins;
    uint2* runs;
    uint card;
    uint product;     // among the pictures
    uint4 shown;      // tiles of the part, from and up to
    uint2 at;         // the part's first tile, from the picture's first part
    uint across;      // tiles in a row of the part
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<SortCards> g;

[shader("compute")]
[numthreads(8, 8, 1)]
void csSortCards(uint3 t : SV_DispatchThreadID) {
    CardPicture* cards = cardPictures(g.shaded);
    const CardPicture card = cards[g.card];
    CardDraws* draws = cardDraws(g.shaded, card);
    if (all(t == 0u)) draws->bins = g.bins;
    const uint first = g.shown.x + kRun * t.x, y = g.shown.y + t.y;
    if (y >= g.shown.w || first >= g.shown.z) return;
    uint* words = ((Words*)(g.shaded + 1))[card.products + g.product].words;
    const uint2 size = g.shaded->step[0].size.xy;
    const uint end = min(first + kRun, g.shown.z), perBin = draws->words, wide = (size.x + 7u) / 8u, bit = 1u << (g.card & 31u);
    uint kind = 0u, from = first;
    for (uint x = first; x <= end; ++x) {
        uint now = 0u;
        if (x < end) {
            const uint word = words[y * g.across + x];
            now = (word & 7u) == LAYER_EMPTY ? 0u : (word & LAYER_OPAQUE) != 0u ? 1u : 2u;
        }
        if (now == kind) continue;
        const uint2 at = g.at + uint2(from, y);
        if (kind == 1u) {
            uint k;
            InterlockedAdd(draws->draw[1], 1u, k);
            g.runs[k] = uint2(g.card << 16 | (x - from), at.y << 16 | at.x);
        } else if (kind == 2u) {
            const float2 half_ = float2(float(x - from), 1.0) * (0.5 * float(LAYER_TILE)), mid = float2(at) * float(LAYER_TILE) + half_;
            const float2 middle = card.across.xy * mid.x + card.across.zw * mid.y + card.from;
            // A pixel has samples in a tile where its middle is up to half a pixel away.
            const float2 reach = abs(card.across.xy) * half_.x + abs(card.across.zw) * half_.y + 0.5;
            const float2 lo = max(middle - reach, 0.0), hi = min(middle + reach, float2(size) - 1.0);
            if (all(lo <= hi)) {
                const uint2 b0 = uint2(lo) / 8u, b1 = uint2(hi) / 8u;
                for (uint v = b0.y; v <= b1.y; ++v)
                    for (uint u = b0.x; u <= b1.x; ++u) {
                        const uint at = v * wide + u;
                        if (perBin == 1u) {
                            InterlockedOr(g.bins[at], bit);
                        } else {
                            InterlockedOr(g.bins[at * (perBin + 1u)], 1u << (g.card / 32u));
                            InterlockedOr(g.bins[at * (perBin + 1u) + 1u + g.card / 32u], bit);
                        }
                    }
            }
        }
        kind = now, from = x;
    }
}

// The same bits for a card that leans, by the inverse: each 8 x 8 pixels ask whether a tile that one of theirs would read
// holds something. Of the push block `shown` has the 8 x 8s, from and up to.
[shader("compute")]
[numthreads(8, 8, 1)]
void csSortPlanes(uint3 t : SV_DispatchThreadID) {
    CardPicture* cards = cardPictures(g.shaded);
    const CardPicture card = cards[g.card];
    CardDraws* draws = cardDraws(g.shaded, card);
    if (all(t == 0u)) draws->bins = g.bins;
    const uint2 block = g.shown.xy + t.xy;
    if (any(block >= g.shown.zw)) return;
    PlaneCard* plane = cardPlane(cards, card);
    if (!planeMeets(plane, planeRows(plane, 0u), cardProducts(g.shaded, card), float2(8u * block), float2(8u * block + 8u))) return;
    const uint at = block.y * ((g.shaded->step[0].size.x + 7u) / 8u) + block.x, bit = 1u << (g.card & 31u);
    if (draws->words == 1u) {
        InterlockedOr(g.bins[at], bit);
        return;
    }
    InterlockedOr(g.bins[at * (draws->words + 1u)], 1u << (g.card / 32u));
    InterlockedOr(g.bins[at * (draws->words + 1u) + 1u + g.card / 32u], bit);
}
