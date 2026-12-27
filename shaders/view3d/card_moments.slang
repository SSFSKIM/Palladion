// What engine.shutter makes of the cards that are read as pictures (moment_cards.slang) before it makes the picture:
//   csCardBins    which cards pass each 8 x 8 pixels within the shutter; a dispatch is one part of one card's picture
//   csCardRanks   where among the cards that lies which a view shows, by pixel and by tile; csCardRanksUnder: in the tiles
//                 that the layer under its nearest surfaces is drawn in
//   csCardLight   the cards' own light, where all of them lie over what the views show (regions/shutter.slang says where)
import palladion.gpu.push;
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
    const uint cuts = card->cuts;
    const bool leans = card->leans != 0u;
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
                if (leans) {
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
                        if (cuts != 0u && cardWhole(cards, cuts, float2(u, v) * 8.0, float2(u + 1u, v + 1u) * 8.0) == 0u) continue;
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
    [MayBeNullIn("csCardRanks")]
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
// A pixel's samples: their light, and in w more than 0 where that is radiance; and their depths, -1 where nothing is.
struct PixelSamples {
    float4 c[4];
    float z[4];
};
// Its lowest and its highest rank; the cards that lean that are behind its nearest thing, and those behind its farthest.
// `split`: of two things both are kept, with the nearer one's light, else the one that more of the samples have.
struct Ranked { uint4 span; uint ranks; uint2 behind; float4 front; bool two; };
Ranked rankPixel(Cards* cards, int2 xy, uint view, bool split, PixelSamples of) {
    const uint none = cards->count;
    Ranked to;
    to.front = float4(0), to.two = false;
    float nearest = -1.0, farthest = 2.0;
    [ForceUnroll] for (int j = 0; j < 4; ++j) nearest = max(nearest, of.z[j]), farthest = min(farthest, of.z[j]);
    const uint first = nearest < 0.0 ? none : cardRank(cards, view, nearest);
    const uint last = farthest == nearest ? first : farthest < 0.0 ? none : cardRank(cards, view, farthest);
    uint under = 0u, underLast = 0u;
    if (cards->leaningCount != 0u && nearest >= 0.0) {
        under = cardsBehind(cards, view, float2(xy), nearest);
        underLast = farthest == nearest ? under : farthest < 0.0 ? 0u : cardsBehind(cards, view, float2(xy), farthest);
    }
    uint count = 4u, second = first, underSecond = under;
    if (first != last || under != underLast) {
        // Of more than two things those are one that the fewest cards lie between, as nearly all of a slope at its edge has
        // the background behind it: with the nearer's place. The first of them is all lit or all display-referred.
        bool lit = false;
        [ForceUnroll] for (int j = 0; j < 4; ++j) lit = lit || (of.z[j] == nearest && of.c[j].w > 0.0);
        count = 0u, second = last, underSecond = underLast;
        const uint between = last - first + countbits(under & ~underLast);
        float4 light = float4(0);
        [ForceUnroll] for (int j = 0; j < 4; ++j) {
            const uint rank = of.z[j] == nearest ? first : of.z[j] < 0.0 ? none : cardRank(cards, view, of.z[j]);
            uint behind = under;
            if (under != underLast && of.z[j] != nearest) behind = of.z[j] < 0.0 ? 0u : cardsBehind(cards, view, float2(xy), of.z[j]);
            const uint before = rank - first + countbits(under & ~behind);  // cards between the nearest and it
            if (before < between - before && of.c[j].w > 0.0 == lit) ++count, light += float4(of.c[j].rgb, lit ? 1.0 : -1.0);
            else second = min(second, rank), underSecond |= behind;
        }
        to.front = 0.25 * light, to.two = true;
    }
    uint other = first, underOther = under;
    if (!split && count < 2u) other = second, underOther = underSecond;
    to.ranks = split ? first | second << kRankBits | count << (2u * kRankBits) : other | other << kRankBits | 4u << (2u * kRankBits);
    to.behind = split ? uint2(under, underSecond) : uint2(underOther, underOther);
    to.span = uint4(first, last, under, underLast);
    return to;
}
PixelSamples samplesOf(DescriptorHandle<Texture2DMS<float4>> color, DescriptorHandle<Texture2DMS<float>> depth, int2 xy) {
    PixelSamples to;
    [ForceUnroll] for (int j = 0; j < 4; ++j) to.c[j] = loadMS(color, xy, j), to.z[j] = to.c[j].w != 0.0 ? loadMS(depth, xy, j) : -1.0;
    return to;
}
uint2 tileAt(uint* tiles, uint3 gid) { return tiles == nullptr ? gid.xy : uint2(tiles[gid.x] & 0xffffu, tiles[gid.x] >> 16u); }
// One pixel's part of its tile's span, with the transparent layer where that has something, `layer` near.
void spread(Cards* cards, uint view, uint2 xy, Ranked r, float layer) {
    uint first = r.span.x, behind = r.span.z;
    if (layer > 0.0) {
        first = min(first, cardRankOf(cards, view, layer));
        behind |= cardsBehind(cards, view, float2(xy), cardDepthOf(cards, view, layer));
    }
    if (cards->leaningCount != 0u) {
        InterlockedOr(behindSome, behind);
        InterlockedAnd(behindAll, r.span.w);
    }
    InterlockedMin(least, first);
    InterlockedMax(most, r.span.y);
}
void beginSpan(uint lane) {
    if (lane == 0u) least = kRankMask, most = 0u, behindSome = 0u, behindAll = ~0u;
    GroupMemoryBarrierWithGroupSync();
}
void endSpan(Cards* cards, uint lane, uint at) {
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0u) cards->spans[at] = uint4(least | most << 16u, behindSome, behindAll, 0u);
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csCardRanks(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    beginSpan(lane);
    const uint2 tiles = (g.size + 15u) / 16u, at = tileAt(g.tiles, gid), xy = at * 16u + lid.xy;
    if (all(xy < g.size)) {
        const Ranked r = rankPixel(g.cards, int2(xy), g.view, true, samplesOf(g.color, g.depth, int2(xy)));
        g.ranks.Store(int2(xy), r.ranks);
        if (r.two) g.front.Store(int2(xy), roundHalf4(r.front));
        if (g.cards->leaningCount != 0u) g.behind.Store(int2(xy), r.behind);
        float near = 0.0;
        if (g.glass != 0u) near = g.layer.Load(int3(int2(xy), 0)).x;
        spread(g.cards, g.view, xy, r, near);
    }
    endSpan(g.cards, lane, g.view * tiles.x * tiles.y + at.y * tiles.x + at.x);
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csCardRanksUnder(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) {
    const uint2 xy = tileAt(g.tiles, gid) * 16u + lid.xy;
    if (any(xy >= g.size)) return;
    const Ranked r = rankPixel(g.cards, int2(xy), 0u, false, samplesOf(g.color, g.depth, int2(xy)));
    g.ranks.Store(int2(xy), r.ranks);
    if (g.cards->leaningCount != 0u) g.behind.Store(int2(xy), r.behind);
}

// The same of views that are products of other nodes (engine.shutter.lookup): their light in the stored view's form, and
// their raster's depth.
struct GivenRankPush {
    Cards* cards;
    [MayBeNull] uint* tiles;  // as RankPush's
    uint4* samples;   // the stored view's, four to a record
    uint2 size;
    uint view;
    uint records;
    uint glass;
    uint oneLight;    // `s` has the coverage beside the radiance, and `ow` is not read
    DescriptorHandle<Texture2DMS<float>> depth;
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
    DescriptorHandle<Texture2D<float2>> layer;
    DescriptorHandle<WTexture2D<uint>> ranks;
    DescriptorHandle<WTexture2D<float4>> front;
    DescriptorHandle<WTexture2D<uint2>> behind;
};
[[vk::push_constant]] ConstantBuffer<GivenRankPush> given;
PixelSamples samplesGiven(int2 xy) {
    PixelSamples to;
    const uint edge = given.edge.Load(int3(xy, 0));
    const bool stored = edge - 1u < given.records;
    float4 s = float4(0), ow = float4(0);
    if (!stored) {
        s = given.s.Load(int3(xy, 0));
        if (given.oneLight == 0u) ow = given.ow.Load(int3(xy, 0));
        else ow.w = s.w;
    }
    [ForceUnroll] for (uint j = 0; j < 4u; ++j) {
        if (stored) {
            const uint4 w = given.samples[(edge - 1u) * 4u + j];
            ow = float4(unpackHalf2(w.x), unpackHalf2(w.y)), s = float4(unpackHalf2(w.z), unpackHalf2(w.w));
        }
        const bool lit = ow.w > 0.5;
        to.c[j] = float4(lit ? s.xyz : ow.xyz, lit ? 1.0 : -1.0);
        const float z = loadMS(given.depth, xy, int(j));
        to.z[j] = z > 0.0 ? z : -1.0;
    }
    return to;
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csCardRanksGiven(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint lane : SV_GroupIndex) {
    beginSpan(lane);
    const uint2 tiles = (given.size + 15u) / 16u, at = tileAt(given.tiles, gid), xy = at * 16u + lid.xy;
    if (all(xy < given.size)) {
        const Ranked r = rankPixel(given.cards, int2(xy), given.view, true, samplesGiven(int2(xy)));
        given.ranks.Store(int2(xy), r.ranks);
        if (r.two) given.front.Store(int2(xy), roundHalf4(r.front));
        if (given.cards->leaningCount != 0u) given.behind.Store(int2(xy), r.behind);
        float near = 0.0;
        if (given.glass != 0u) near = given.layer.Load(int3(int2(xy), 0)).x;
        spread(given.cards, given.view, xy, r, near);
    }
    endSpan(given.cards, lane, given.view * tiles.x * tiles.y + at.y * tiles.x + at.x);
}
// Of the layer under the nearest surfaces a pixel has one thing, and of that the nearness (moved.slang's).
struct GivenUnderPush {
    Cards* cards;
    uint* tiles;
    uint2 size;
    float2 depth;  // Params', of the first view
    DescriptorHandle<Texture2D<uint2>> near;
    DescriptorHandle<WTexture2D<uint>> ranks;
    DescriptorHandle<WTexture2D<uint2>> behind;
};
[[vk::push_constant]] ConstantBuffer<GivenUnderPush> below;
[shader("compute")]
[numthreads(16, 16, 1)]
void csCardRanksUnderGiven(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) {
    const uint2 xy = tileAt(below.tiles, gid) * 16u + lid.xy;
    if (any(xy >= below.size)) return;
    const uint2 v = below.near.Load(int3(int2(xy), 0));
    const float near = asfloat(v.x), z = below.cards->range[0] > 0.0 ? below.depth.x + below.depth.y / near : below.depth.x + below.depth.y * near;
    const uint rank = v.y == 0u ? below.cards->count : cardRank(below.cards, 0u, z);
    below.ranks.Store(int2(xy), rank | rank << kRankBits | 4u << (2u * kRankBits));
    if (below.cards->leaningCount != 0u) below.behind.Store(int2(xy), v.y == 0u ? uint2(0u) : uint2(cardsBehind(below.cards, 0u, float2(xy), z)));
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
