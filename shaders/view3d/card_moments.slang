// What engine.shutter makes of the cards that are read as pictures (moment_cards.slang) before it makes the picture:
//   csCardBins    which cards pass each 8 x 8 pixels within the shutter; a dispatch is one part of one card's picture
//   csCardRanks   where among the cards that lies which a view shows, by pixel and by tile; csCardRanksUnder: in the tiles
//                 that the layer under its nearest surfaces is drawn in
//   csCardLight   the cards' own light, where all of them lie over what the views show (regions/shutter.slang says where)
#include "half16.slang"
#include "palladion/msaa.slang"
#include "draw_code.slang"
#include "moment_cards.slang"

struct BinPush {
    Cards* cards;
    uint card;
    uint product;  // among the pictures
    uint4 shown;   // tiles of the part, from and up to
    uint2 at;      // the part's first tile, from the picture's first part
    uint across;   // tiles in a row of the part
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<BinPush> bin;
static const uint kRun = 16u;

// A run of tiles, `from` to `to` in cells, at one end of the shutter: the pixels that it touches, and in `all` those of
// which no part is outside it.
struct Swept { float2 lo, hi; };
Swept swept(MomentCard* c, uint end, float2 from, float2 to) {
    const float4 a = c->across[end];
    const float2 half_ = 0.5 * (to - from), mid = 0.5 * (from + to), middle = a.xy * mid.x + a.zw * mid.y + c->at[end];
    const float2 reach = abs(a.xy) * half_.x + abs(a.zw) * half_.y + 0.5;  // a pixel's middle is where it is read
    Swept s;
    s.lo = middle - reach, s.hi = middle + reach;
    return s;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csCardBins(uint3 t : SV_DispatchThreadID) {
    Cards* cards = bin.cards;
    const uint first = bin.shown.x + kRun * t.x, y = bin.shown.y + t.y;
    if (y >= bin.shown.w || first >= bin.shown.z) return;
    MomentCard* card = cards->of + bin.card;
    uint* tiles = (uint*)cards->products[bin.product];
    const uint end = min(first + kRun, bin.shown.z), words = cards->words, stride = cards->stride(), wide = (cards->size.x + 7u) / 8u;
    const uint bit = 1u << (bin.card & 31u), word = bin.card / 32u;
    bool shows = false;
    uint from = first;
    for (uint x = first; x <= end; ++x) {
        const bool now = x < end && (tiles[y * bin.across + x] & 7u) != LAYER_EMPTY;
        if (now == shows) continue;
        if (shows) {
            const float2 corner = float2(bin.at + uint2(from, y)) * float(LAYER_TILE), size = float2(float(x - from), 1.0) * float(LAYER_TILE);
            const Swept a = swept(card, 0u, corner, corner + size), b = swept(card, 1u, corner, corner + size);
            const float2 lo = max(min(a.lo, b.lo), 0.0), hi = min(max(a.hi, b.hi), float2(cards->size) - 1.0);
            if (all(lo <= hi)) {
                const uint2 b0 = uint2(lo) / 8u, b1 = uint2(hi) / 8u;
                for (uint v = b0.y; v <= b1.y; ++v)
                    for (uint u = b0.x; u <= b1.x; ++u) {
                        uint* to = cards->bins + stride * (v * wide + u);
                        if (words > 1u) {
                            InterlockedOr(to[0], 1u << word);
                            InterlockedOr(to[1u + word], bit);
                        } else InterlockedOr(to[0], bit);
                    }
            }
        }
        shows = now, from = x;
    }
}

struct RankPush {
    Cards* cards;
    uint* tiles;     // csCardRanksUnder's: the tiles, a word each
    uint2 size;      // px of the view
    uint view;       // the third is the first one without its nearest surfaces
    float range;     // draw_code.slang's
    uint glass, pad;
    DescriptorHandle<Texture2DMS<float4>> color;
    DescriptorHandle<Texture2DMS<float>> depth;
    DescriptorHandle<Texture2D<float2>> layer;  // with `glass`: how near the view's transparent layer is, no more than 0 where there is none
    DescriptorHandle<WTexture2D<uint>> ranks;
    DescriptorHandle<WTexture2D<float4>> front;
};
[[vk::push_constant]] ConstantBuffer<RankPush> g;

groupshared uint least, most;
// Its lowest and its highest rank.
uint2 rankPixel(int2 xy, uint view, bool split) {
    const uint none = g.cards->count;
    float4 c[4];
    float z[4], nearest = -1.0, farthest = 2.0;
    [ForceUnroll] for (int j = 0; j < 4; ++j) {
        c[j] = loadMS(g.color, xy, j), z[j] = c[j].w != 0.0 ? loadMS(g.depth, xy, j) : -1.0;
        nearest = max(nearest, z[j]), farthest = min(farthest, z[j]);
    }
    const uint first = nearest < 0.0 ? none : cardRank(g.cards, view, nearest);
    const uint last = farthest == nearest ? first : farthest < 0.0 ? none : cardRank(g.cards, view, farthest);
    uint count = 4u, second = first;
    if (first != last) {
        // What lies behind the nearest is one thing: of two, the nearer.
        count = 0u, second = last;
        float4 light = float4(0);
        [ForceUnroll] for (int j = 0; j < 4; ++j) {
            const uint rank = z[j] == nearest ? first : z[j] < 0.0 ? none : cardRank(g.cards, view, z[j]);
            if (rank == first) ++count, light += float4(c[j].rgb, c[j].w > 0.0 ? 1.0 : -1.0);
            else second = min(second, rank);
        }
        if (split) g.front.Store(xy, roundHalf4(0.25 * light));
    }
    uint other = first;
    if (!split && count < 2u) other = second;
    g.ranks.Store(xy, split ? first | second << kRankBits | count << (2u * kRankBits) : other | other << kRankBits | 4u << (2u * kRankBits));
    return uint2(first, last);
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csCardRanks(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    if (lane == 0u) least = kRankMask, most = 0u;
    GroupMemoryBarrierWithGroupSync();
    const uint2 xy = gid.xy * 16u + lid.xy;
    if (all(xy < g.size)) {
        const uint2 r = rankPixel(int2(xy), g.view, true);
        uint first = r.x;
        if (g.glass != 0u) {
            const float near = g.layer.Load(int3(int2(xy), 0)).x;
            if (near > 0.0) first = min(first, cardRankOf(g.cards, g.view, near));
        }
        InterlockedMin(least, first);
        InterlockedMax(most, r.y);
    }
    GroupMemoryBarrierWithGroupSync();
    const uint2 tiles = (g.size + 15u) / 16u;
    if (lane == 0u) g.cards->spans[(g.view * tiles.y + gid.y) * tiles.x + gid.x] = least | most << 16u;
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csCardRanksUnder(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) {
    const uint across = (g.size.x + 15u) / 16u, tile = g.tiles[gid.x];
    const uint2 xy = uint2(tile % across, tile / across) * 16u + lid.xy;
    if (all(xy < g.size)) rankPixel(int2(xy), 0u, false);
}

struct LightPush {
    Cards* cards;
    uint* listed;  // `tiles` from the dispatch's words on
    uint2 tiles;   // of a view
    uint margin;   // px of it, on each side
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<LightPush> l;
[shader("compute")]
[numthreads(16, 16, 1)]
void csCardLight(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) {
    Cards* cards = l.cards;
    const uint tile = l.listed[4u + gid.x];
    const uint2 xy = uint2(tile % l.tiles.x, tile / l.tiles.x) * 16u + lid.xy - l.margin;
    if (any(xy >= cards->size)) return;
    const CardWord word = CardWord(cards->tiles[tile]);
    const uint n = word.moments(), until = word.until(), each = min(n, kMoments), runs = n / each;
    const bool still = word.still();
    float3 light = float3(0);
    float through[kMoments];
    [ForceUnroll] for (uint i = 0; i < kMoments; ++i) through[i] = 0.0;
    // More moments than eight by several runs, each all along the shutter.
    for (uint run = 0; run < runs; ++run) {
        float left[kMoments];
        [ForceUnroll] for (uint i = 0; i < kMoments; ++i) left[i] = i < each ? 1.0 : 0.0;
        CardBits bits = CardBits(cards, xy);
        while (bits.more()) {
            const uint k = bits.next();
            if (k >= until) break;
            CardReader card = CardReader(cards, k);
            bool open = false;
            for (uint i = 0; i < each; ++i) {
                if (left[i] <= 1.0 / 1024.0) continue;
                open = true;
                const float4 v = card.time(cards, xy, (float(i * runs + run) + 0.5) / float(n), still);
                light += left[i] * v.rgb;
                left[i] *= 1.0 - v.a;
            }
            if (!open) break;
        }
        [ForceUnroll] for (uint i = 0; i < kMoments; ++i) through[i] += left[i] / float(runs);
    }
    float sum = 0.0;
    [ForceUnroll] for (uint i = 0; i < kMoments; ++i) sum += through[i];
    const float by = 1.0 / float(n);
    uint2 w = uint2(0u);  // fewer moments than eight each for a whole run of them
    [ForceUnroll] for (uint i = 0; i < kMoments; ++i) w[i / 4u] |= uint(through[i * each / kMoments] * 255.0 + 0.5) << (8u * (i % 4u));
    cards->light[xy.y * cards->size.x + xy.x] = uint4(packHalf2(light.r * by, light.g * by), packHalf2(light.b * by, sum / float(each)), w);
}
