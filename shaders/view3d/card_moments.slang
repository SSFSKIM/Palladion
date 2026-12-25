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

// Cells to pixels, whose middles are whole numbers here.
struct Pixels {
    float4 across;  // gained by a cell along x, then along y
    float2 at;
    float3 over;    // of a card that leans: all of it is over this times the cell and 1
    __init(MomentPlace p) {
        if (p.leans) {
            const float3 x = float3(p.turn.xy, p.bend.x), y = float3(p.turn.zw, p.bend.y), o = float3(p.from, p.bend.z);
            const float3 a = cross(y, o), b = cross(o, x), c = cross(x, y);  // the inverse's rows
            const float det = dot(x, a);
            if (det == 0.0) {  // nowhere at that moment
                across = float4(0), at = float2(0), over = float3(0);
                return;
            }
            const float by = 1.0 / det;
            across = by * float4(a.x, b.x, a.y, b.y), at = by * float2(a.z, b.z), over = by * c;
            return;
        }
        const float by = 1.0 / (p.turn.x * p.turn.w - p.turn.y * p.turn.z);
        across = by * float4(p.turn.w, -p.turn.y, -p.turn.z, p.turn.x);
        at = -(across.xy * p.from.x + across.zw * p.from.y);
        over = float3(0, 0, 1);
    }
};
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
    Pixels places[kBends];
    for (uint n = 0; n < kBends; ++n) places[n] = Pixels(MomentPlace(card, cardBend(n)));
    bool shows = false;
    uint from = first;
    for (uint x = first; x <= end; ++x) {
        const bool now = x < end && (tiles[y * bin.across + x] & 7u) != LAYER_EMPTY;
        if (now == shows) continue;
        if (shows) {
            const float2 corner = float2(bin.at + uint2(from, y)) * float(LAYER_TILE), size = float2(float(x - from), 1.0) * float(LAYER_TILE);
            // Whose middles the run goes over.
            float2 lo = float2(1e30), hi = float2(-1e30);
            for (uint n = 0; n < kBends; ++n) {
                const float4 a = places[n].across;
                if (card->leans != 0u) {
                    uint seen = 0u;
                    [ForceUnroll] for (uint c = 0; c < 4u; ++c) {
                        const float2 cell = corner + float2(uint2(c, c >> 1u) & 1u) * size;
                        const float w = dot(places[n].over, float3(cell, 1.0));
                        if (w <= 1e-3) continue;  // behind the camera
                        ++seen;
                        const float2 p = (a.xy * cell.x + a.zw * cell.y + places[n].at) / w;
                        lo = min(lo, p - 0.01), hi = max(hi, p + 0.01);
                    }
                    if (seen != 0u && seen != 4u) lo = float2(0), hi = float2(cards->size);  // it goes on without an end
                    continue;
                }
                const float2 mid = corner + 0.5 * size, middle = a.xy * mid.x + a.zw * mid.y + places[n].at;
                const float2 reach = 0.5 * (abs(a.xy) * size.x + abs(a.zw) * size.y) + 0.01;
                lo = min(lo, middle - reach), hi = max(hi, middle + reach);
            }
            lo = max(lo, 0.0), hi = min(hi, float2(cards->size) - 1.0);
            if (all(lo <= hi)) {
                const uint2 b0 = uint2(ceil(lo)) / 8u, b1 = uint2(hi) / 8u;
                for (uint v = b0.y; v <= b1.y; ++v)
                    for (uint u = b0.x; u <= b1.x; ++u) {
                        if (card->cuts != 0u && cardWhole(cards, card->cuts, float2(u, v) * 8.0, float2(u + 1u, v + 1u) * 8.0) == 0u) continue;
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
    uint* tiles;     // those that the dispatch is for (x | y << 16); csCardRanks: or null for all
    uint2 size;      // px of the view
    uint view;       // the third is the first one without its nearest surfaces
    float range;     // draw_code.slang's
    uint glass, pad;
    DescriptorHandle<Texture2DMS<float4>> color;
    DescriptorHandle<Texture2DMS<float>> depth;
    DescriptorHandle<Texture2D<float2>> layer;  // with `glass`: how near the view's transparent layer is, no more than 0 where there is none
    DescriptorHandle<WTexture2D<uint>> ranks;
    DescriptorHandle<WTexture2D<float4>> front;
    DescriptorHandle<WTexture2D<uint2>> behind;  // the planes that lean behind each of the two things; only where some lean
};
[[vk::push_constant]] ConstantBuffer<RankPush> g;

groupshared uint least, most, behindSome, behindAll;
// Its lowest and its highest rank; the cards that lean that are behind its nearest thing, and those behind its farthest.
uint4 rankPixel(int2 xy, uint view, bool split) {
    const uint none = g.cards->count;
    float4 c[4];
    float z[4], nearest = -1.0, farthest = 2.0;
    [ForceUnroll] for (int j = 0; j < 4; ++j) {
        c[j] = loadMS(g.color, xy, j), z[j] = c[j].w != 0.0 ? loadMS(g.depth, xy, j) : -1.0;
        nearest = max(nearest, z[j]), farthest = min(farthest, z[j]);
    }
    const uint first = nearest < 0.0 ? none : cardRank(g.cards, view, nearest);
    const uint last = farthest == nearest ? first : farthest < 0.0 ? none : cardRank(g.cards, view, farthest);
    uint under = 0u, underLast = 0u;
    if (g.cards->leaningCount != 0u && nearest >= 0.0) {
        under = cardsBehind(g.cards, view, float2(xy), nearest);
        underLast = farthest == nearest ? under : farthest < 0.0 ? 0u : cardsBehind(g.cards, view, float2(xy), farthest);
    }
    uint count = 4u, second = first, underSecond = under;
    if (first != last || under != underLast) {
        // Of more than two things those are one that the fewest cards lie between, as nearly all of a slope at its edge has
        // the background behind it: with the nearer's place. The first of them is all lit or all display-referred.
        bool lit = false;
        [ForceUnroll] for (int j = 0; j < 4; ++j) lit = lit || (z[j] == nearest && c[j].w > 0.0);
        count = 0u, second = last, underSecond = underLast;
        const uint between = last - first + countbits(under & ~underLast);
        float4 light = float4(0);
        [ForceUnroll] for (int j = 0; j < 4; ++j) {
            const uint rank = z[j] == nearest ? first : z[j] < 0.0 ? none : cardRank(g.cards, view, z[j]);
            uint behind = under;
            if (under != underLast && z[j] != nearest) behind = z[j] < 0.0 ? 0u : cardsBehind(g.cards, view, float2(xy), z[j]);
            const uint before = rank - first + countbits(under & ~behind);  // cards between the nearest and it
            if (before < between - before && c[j].w > 0.0 == lit) ++count, light += float4(c[j].rgb, lit ? 1.0 : -1.0);
            else second = min(second, rank), underSecond |= behind;
        }
        if (split) g.front.Store(xy, roundHalf4(0.25 * light));
    }
    uint other = first, underOther = under;
    if (!split && count < 2u) other = second, underOther = underSecond;
    g.ranks.Store(xy, split ? first | second << kRankBits | count << (2u * kRankBits) : other | other << kRankBits | 4u << (2u * kRankBits));
    if (g.cards->leaningCount != 0u) g.behind.Store(xy, split ? uint2(under, underSecond) : uint2(underOther, underOther));
    return uint4(first, last, under, underLast);
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csCardRanks(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    if (lane == 0u) least = kRankMask, most = 0u, behindSome = 0u, behindAll = ~0u;
    GroupMemoryBarrierWithGroupSync();
    const uint2 tiles = (g.size + 15u) / 16u;
    uint2 at = gid.xy;
    if (g.tiles != nullptr) at = uint2(g.tiles[gid.x] & 0xffffu, g.tiles[gid.x] >> 16u);
    const uint tile = at.y * tiles.x + at.x;
    const uint2 xy = at * 16u + lid.xy;
    if (all(xy < g.size)) {
        const uint4 r = rankPixel(int2(xy), g.view, true);
        uint first = r.x, behind = r.z;
        if (g.glass != 0u) {
            const float near = g.layer.Load(int3(int2(xy), 0)).x;
            if (near > 0.0) {
                first = min(first, cardRankOf(g.cards, g.view, near));
                behind |= cardsBehind(g.cards, g.view, float2(xy), cardDepthOf(g.cards, g.view, near));
            }
        }
        if (g.cards->leaningCount != 0u) {
            InterlockedOr(behindSome, behind);
            InterlockedAnd(behindAll, r.w);
        }
        InterlockedMin(least, first);
        InterlockedMax(most, r.y);
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0u) g.cards->spans[g.view * tiles.x * tiles.y + tile] = uint4(least | most << 16u, behindSome, behindAll, 0u);
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csCardRanksUnder(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) {
    const uint tile = g.tiles[gid.x];
    const uint2 xy = uint2(tile & 0xffffu, tile >> 16u) * 16u + lid.xy;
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
            bool open = false, had = false;
            float4 v = float4(0);
            for (uint i = 0; i < each; ++i) {
                if (left[i] <= 1.0 / 1024.0) continue;
                open = true;
                const float t = (float(i * runs + run) + 0.5) / float(n);
                if (!card.there(cards, xy, t)) continue;
                if (!still || !had) v = card.whole(cards, xy, t, still);  // at rest it is the same at all
                had = true;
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
