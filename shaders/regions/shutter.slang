// Motion blur from two views of a frame: each pixel's light at several instants of the shutter is looked up in the view
// nearest in time, at the place the surface seen there comes from (perf/tools/motionblur/motion_blur.cpp has the method,
// and its names are used here). The views have a margin round the picture, for what comes in during the shutter: all
// places and tiles are a view's, and only the picture and the overlay are without it. Reads through the hardware's filter
// would save 8% of Classroom 90 at 4K on L4 (tried: at most 0.4 codes away); the layer has no samplers, and this is not
// worth them.
//
//   csRefs    stores one view's textures where the later kernels find them (a push cannot hold two views')
//   csSweep   gives the distinct motions of a tile's own pixels, which view3d/motion.slang listed, to the tiles they reach
//   csClear, csAgain   for the tiles that more reach than fit: all of them once more, into a table where the longest wins a
//             place, then the later tile, so that what is kept does not depend on the order in which they arrive
//   csLists   the distinct ones of those a tile was given
//   csNeed    before the second view is drawn: which tiles the first one is enough for through the whole shutter, since nothing
//             there moves or all of it moves alike, and which tiles of the second view the others will read
//   csKinds   sorts the tiles: nothing moves, all of it alike, several motions, those with a transparent layer, those with one
//             that moves as all else does
//   csCards   before that: says of each tile what it has of the cards that are read as pictures (view3d/moment_cards.slang)
//   csStill, csPlain, csGeneral, csGlass, csPlainGlass   the picture, tone-mapped; csCovered, csAmong where nothing but cards
//             is seen, and where something of the views may lie before one
//   csOver, csOverGlass   the pixels under an overlay that is another one at another step: each step's over its own light
//   csSearch, csCount, csOpen   (MOTION, engine.shutter.motion's and engine.shutter.need's) which tiles want what lies under the nearest surfaces, before
//             any light is asked for, and their list
//
// GIVEN: the views are products of other nodes (view3d/shutter.h's engine.shutter.lookup): their light in the stored view's
// form, and each pixel's surfaces, from which their motion and nearness come. MOTION: the part that needs no light.
#ifdef MOTION
#define GIVEN
#endif
#include "compose_step.slang"
#include "../common/palladion/msaa.slang"
#include "distinct.slang"
#include "../view3d/glass_samples.slang"
#include "../view3d/moment_cards.slang"

static const uint kTile = 16u, kGiven = 64u, kKinds = 7u, kQueueHead = 4u * kKinds;
static const float kStill = 0.02;  // px
static const uint kOverlays = 8u;  // the moments of a shutter that an overlay is laid over: one of each, or fewer that stand for as many each

#ifdef GIVEN
struct ViewRef {
    float4 time;  // at, from, to
    uint4* samples;  // View's, of the light
    uint records;
    uint index;      // which of Params' depths is its own
    // Of its transparent layer, if it has one (engine.shutter.glass): the pixels that have some of it, whole, as a stored
    // view has them.
    uint wholeRecords;
    uint layered;
    uint4* wholeSamples;
    uint4 pad;
    DescriptorHandle<Texture2D<float4>> ow;
    // `s` has the coverage beside the radiance, so that with one light only it is read
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<uint>> edge;
    DescriptorHandle<Texture2D<float2>> motion0;  // the rest as below
    DescriptorHandle<Texture2D<uint2>> near0;     // one over the distance, and one more than the draw; 0 where nothing is
    DescriptorHandle<Texture2D<float2>> motion1;
    DescriptorHandle<Texture2D<float2>> near1;    // kNone at the edge of something solid before the layer, whose light is the whole pixel's
    DescriptorHandle<Texture2D<float4>> glass;
    DescriptorHandle<Texture2D<float4>> display;
    DescriptorHandle<Texture2D<float4>> wholeOw;
    DescriptorHandle<Texture2D<float4>> wholeS;
    DescriptorHandle<Texture2D<uint>> wholeEdge;
};
#else
struct ViewRef {
    float4 time;  // at, from, to
    uint* samples;  // the first view's: view3d/glass_samples.slang's list
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<float2>> motion0;  // of the solid surfaces
    DescriptorHandle<Texture2D<float2>> motion1;  // of the transparent ones
    DescriptorHandle<Texture2D<float2>> near0;    // the depth as draw_code.slang keeps it, and the draw's code (view3d/draw_code.slang)
    DescriptorHandle<Texture2D<float2>> near1;    // the same, no more than 0 where the layer has nothing; no code where sharpOw has none
    DescriptorHandle<Texture2D<float4>> glass;    // the transparent layer's radiance, and the coverage of what has it
    DescriptorHandle<Texture2D<float4>> display;  // its display-linear light, and what it takes of the light behind it
    // Its samples as the draws left them. The layer under the first view's nearest surfaces is drawn over that one's, in the
    // tiles that it is drawn in.
    DescriptorHandle<Texture2DMS<float4>> raster;
    // The first view's pixels with a transparent surface as a frame of one step has them (view3d/glass_pixel.slang).
    DescriptorHandle<Texture2D<float4>> sharpOw;
    DescriptorHandle<Texture2D<float4>> sharpS;
};
#endif
struct Params {
    uint2 size, tiles;  // of a view, its margin included
    float apart, tolerance;
    uint most, least;
    uint views, glass;
    uint fits;    // of the motions that reach a tile: at most kGiven, fewer in a test
    uint margin;  // px on each side, in whole tiles
    float close;  // px between a view's instants where they are few
    float far;    // what makes a kept depth (view3d/draw_code.slang) of the first view one over the distance, times something
    float range[2];   // with given views: draw_code.slang's, of each
    float4 depth;     // and what makes its raster's depth of a distance (view3d::raster_depth)
};
// An overlay of one step (overlay_record.slang), or nulls.
struct OverlayRef { uint4* pixels; uint4* tiles; };
struct LookupPush {
    float* tables;
    Params* p;
    ViewRef* views;
    List* own;      // [layer][view][tile]
    uint* counts;   // [layer][view][near, far][tile]
    uint* over;     // csClear's and csAgain's arguments, of one view: no groups while every tile's motions fit; where the picture is
                    // written, a tiled overlay's tiles (overlay_record.slang)
    uint* given;    // the same with kGiven each
    List* lists;    // the same
    uint* kinds;    // [tile]
    uint4* overlay; // the shutter's one overlay, or null; with several, `overlays`
    uint* queue;    // four words of arguments for each kind, then its tiles
    uint flags;
    uint which;     // the lists' kernels: layer * 2 + view; csSearch's: the kind of tile
    OverlayRef* overlays;
    uint* varied;   // the pixels where the steps' overlays differ, as the hidden ones are listed
    DescriptorHandle<RWTexture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<LookupPush> g;

#ifdef GIVEN
struct RefPush { uint4* to; uint2 pad; uint4 words[7]; };  // some of a record
#else
struct RefPush { uint4* to; uint2 first; uint4 a; uint4 b; uint4 c; uint4 d; uint4 e; uint4 time; uint2 samples; uint2 none; };
#endif
[[vk::push_constant]] ConstantBuffer<RefPush> ref;
[shader("compute")]
[numthreads(1, 1, 1)]
void csRefs() {
#ifdef GIVEN
    for (uint k = 0; k < 7u; ++k) ref.to[k] = ref.words[k];
#else
    ref.to[0] = ref.time;
    ref.to[1] = uint4(ref.samples, ref.first);
    ref.to[2] = ref.a;
    ref.to[3] = ref.b;
    ref.to[4] = ref.c;
    ref.to[5] = ref.d;
    ref.to[6] = ref.e;
#endif
}

struct OverlayPush { OverlayRef* to; uint4* pixels; uint4* tiles; };
[[vk::push_constant]] ConstantBuffer<OverlayPush> put;
[shader("compute")]
[numthreads(1, 1, 1)]
void csOverlays() {
    put.to->pixels = put.pixels;
    put.to->tiles = put.tiles;
}

// The frame's cards that are read as pictures; only a frame that has some asks (kOverCards, and the kernels for them).
struct CardsRef {
    Cards* cards;
    DescriptorHandle<Texture2DMS<float>> depth;  // of the first view's samples, while the picture is made
    // Where the views' things lie among the cards, for each of `views`: a pixel's ranks, and the light of its nearer thing
    // where it has two, which the layer under the nearest surfaces does without.
    struct View {
        DescriptorHandle<Texture2D<uint>> ranks;
        DescriptorHandle<Texture2D<float4>> front;
    };
    View views[3];
};
CardsRef* cardsRef() { return (CardsRef*)((OverlayRef*)(g.views + 3) + kOverlays); }
Cards* cardsOf() { return cardsRef()->cards; }

uint tileCount() { return g.p->tiles.x * g.p->tiles.y; }
uint slotOf(uint view, uint layer, uint whole, uint tile) { return ((layer * 2u + view) * 2u + whole) * tileCount() + tile; }

// A tile's word, beside csKinds' codes: that the transparent layer reaches it; and csNeed's: the first view is enough, and
// shows all of it moving alike, or nothing that moves; the second one is drawn there.
static const uint kSees = 1u << 20u, kOne = 1u << 21u, kHeld = 1u << 22u, kSecond = 1u << 23u;
static const uint kOverCards = 1u << 24u;  // and csCards': some lie there, over all that the views show

void distinct(uint i, bool ours, List* to) { distinct(i, ours, g.p->most, g.p->tolerance, to); }

// Motions that count as one mostly share a place.
uint placeOf(uint v) {
    const int2 cell = int2(floor(unpacked(v) / max(g.p->tolerance, 0.25)));
    const uint h = uint(cell.x) * 0x9e3779b1u ^ uint(cell.y) * 0x85ebca77u;
    return (h ^ h >> 15u) % kGiven;
}
// Its length in px, then its place in its tile's list: 2^20 hold an 8K picture's tiles, kMost each. Never zero.
uint keyOf(uint v, uint tile, uint m) { return (min(uint(length(unpacked(v))), 4094u) << 20u | tile * kMost + m) + 1u; }
void sweep<let again : bool>(uint3 id) {
    if (!again && id.x == 0u) {
        g.over[1] = 1u;
        g.over[2] = 1u;
    }
    const uint2 tiles = g.p->tiles;
    const uint tile = id.x, count = tiles.x * tiles.y;
    if (tile >= count) return;
    const uint view = g.which % 2u, layer = g.which / 2u;
    const float4 time = g.views[view].time;
    const List own = g.own[g.which * count + tile];
    const float2 at = float2(tile % tiles.x, tile / tiles.x);
    for (uint whole = 0; whole < 2u; ++whole) {
        const float f0 = ((whole != 0u ? 0.0 : time.y) - time.x) / (time.z - time.y);
        const float f1 = ((whole != 0u ? 1.0 : time.z) - time.x) / (time.z - time.y);
        for (uint m = 0; m < min(own.n & 0xffu, kMost); ++m) {
            const float2 d = unpacked(own.v[m]) / float(kTile);
            const int steps = 1 + int(min((f1 - f0) * max(abs(d.x), abs(d.y)), 500.0));
            int last = -1;
            for (int i = 0; i <= steps; ++i) {
                const float2 p = at + d * (f0 + (f1 - f0) * float(i) / float(steps));
                const int2 lo = int2(floor(p + 0.01)), hi = int2(floor(p + 0.99));
                for (int y = lo.y; y <= hi.y; ++y)
                    for (int x = lo.x; x <= hi.x; ++x) {
                        const int u = y * int(tiles.x) + x;
                        if (any(int2(x, y) < 0) || any(int2(x, y) >= int2(tiles)) || u == last) continue;
                        last = u;
                        const uint slot = slotOf(view, layer, whole, uint(u));
                        if (again) {
                            if (g.counts[slot] > g.p->fits) InterlockedMax(g.given[slot * kGiven + placeOf(own.v[m])], keyOf(own.v[m], tile, m));
                            continue;
                        }
                        uint place;
                        InterlockedAdd(g.counts[slot], 1u, place);
                        if (place < g.p->fits) g.given[slot * kGiven + place] = own.v[m];
                        else InterlockedMax(g.over[0], (count + 63u) / 64u);
                        // Whether the transparent layer reaches a tile at all is kept beside the shutter's list.
                        if (whole != 0u && (own.n >> 31u) != 0u) InterlockedOr(g.kinds[u], kSees);
                    }
            }
        }
    }
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csSweep(uint3 id : SV_DispatchThreadID) { sweep<false>(id); }
[shader("compute")]
[numthreads(64, 1, 1)]
void csAgain(uint3 id : SV_DispatchThreadID) { sweep<true>(id); }
[shader("compute")]
[numthreads(64, 1, 1)]
void csClear(uint3 id : SV_DispatchThreadID) {
    if (id.x >= tileCount()) return;
    for (uint whole = 0; whole < 2u; ++whole) {
        const uint slot = slotOf(g.which % 2u, g.which / 2u, whole, id.x);
        if (g.counts[slot] > g.p->fits)
            for (uint i = 0; i < kGiven; ++i) g.given[slot * kGiven + i] = 0u;
    }
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csLists(uint3 gid : SV_GroupID, uint i : SV_GroupIndex) {
    const uint slot = slotOf(g.which % 2u, g.which / 2u, gid.y, gid.x);
    const uint n = g.counts[slot], at = g.given[slot * kGiven + i];
    // Most tiles are given one motion or none. The second view's lists are asked only where that is read.
    const bool asked = g.which % 2u == 0u || (g.kinds[gid.x] & (kOne | kHeld)) == 0u;
    if (n < 2u || !asked) {
        if (i != 0u) return;
        g.lists[slot].n = asked ? n : 0u;
        g.lists[slot].longest = asked && n != 0u ? length(unpacked(at)) : 0.0;
        g.lists[slot].v[0] = at;
        return;
    }
    bool ours = i < min(n, kGiven);
    uint motion = at;
    if (n > g.p->fits) {
        ours = at != 0u;
        const uint from = ours ? (at - 1u) & 0xfffffu : 0u;
        motion = g.own[g.which * tileCount() + from / kMost].v[from % kMost];
    }
    if (i == 0u) sharedGlass = 0u;
    sharedMotion[i] = motion;
    GroupMemoryBarrierWithGroupSync();
    distinct(i, ours, g.lists + slot);
}

static const uint UNDER = 8u, CARDS = 128u;  // of the push block's flags
// ---------------------------------------------------------------- the kinds of tile
// Whether every surface that a tile's reads can meet has the one motion it lists. A tile that a moving object fills lists
// that alone, since a neighbour that stands still never reaches it, and yet its reads run past the object.
bool alike(uint view, uint layer, uint tile) {
    const List near = g.lists[slotOf(view, layer, 0, tile)];
    if (near.n != 1u) return false;
    const float4 time = g.views[view].time;
    const float2 v = unpacked(near.v[0]);
    const uint2 tiles = g.p->tiles;
    const float2 at = float2(tile % tiles.x, tile / tiles.x), d = -v / float(kTile);
    const float f0 = (time.y - time.x) / (time.z - time.y), f1 = (time.z - time.x) / (time.z - time.y);
    const int steps = 1 + int(min((f1 - f0) * max(abs(d.x), abs(d.y)), 500.0));
    for (int i = 0; i <= steps; ++i) {
        const float2 p = at + d * (f0 + (f1 - f0) * float(i) / float(steps));
        const int2 lo = max(int2(floor(p + 0.01)), int2(0)), hi = min(int2(floor(p + 0.99)), int2(tiles) - 1);
        for (int y = lo.y; y <= hi.y; ++y)
            for (int x = lo.x; x <= hi.x; ++x) {
                const uint from = (layer * 2u + view) * tileCount() + uint(y) * tiles.x + uint(x);
                const uint n = min(g.own[from].n & 0xffu, kMost);
                for (uint m = 0; m < n; ++m)
                    if (between(unpacked(g.own[from].v[m]), v) > g.p->tolerance) return false;
            }
    }
    return true;
}
#ifndef GIVEN
// ---- the cards' part of a tile
// The ranks (moment_cards.slang) of all that a tile's reads can meet in the views, the least and the most of them.
uint2 ranksAbout(Cards* cards, uint tile, bool see) {
    const uint2 tiles = g.p->tiles;
    const float2 at = float2(tile % tiles.x, tile / tiles.x);
    uint2 all_ = uint2(kRankMask, 0u);
    const bool one = (g.kinds[tile] & (kOne | kHeld)) != 0u;  // the first view's, for all of the shutter
    for (uint view = 0; view < (one ? 1u : g.p->views); ++view) {
        const float4 time = g.views[view].time;
        const float2 part = one ? float2(0.0, 1.0) : time.yz;
        const float f0 = (part.x - time.x) / (time.z - time.y), f1 = (part.y - time.x) / (time.z - time.y);
        for (uint layer = 0; layer < (see ? 2u : 1u); ++layer) {
            const List near = g.lists[slotOf(view, layer, one ? 1u : 0u, tile)];
            // A read takes the pixels round its place, but where nothing moves.
            const float more = near.longest < kStill ? 0.0 : 3.0 / float(kTile);
            for (uint m = 0; m < min(near.n & 0xffu, kMost); ++m) {
                const float2 d = -unpacked(near.v[m]) / float(kTile);
                const int steps = 1 + int(min((f1 - f0) * max(abs(d.x), abs(d.y)), 500.0));
                for (int i = 0; i <= steps; ++i) {
                    const float2 p = at + d * (f0 + (f1 - f0) * float(i) / float(steps));
                    const int2 lo = max(int2(floor(p + 0.01 - more)), int2(0)), hi = min(int2(floor(p + 0.99 + more)), int2(tiles) - 1);
                    for (int y = lo.y; y <= hi.y; ++y)
                        for (int x = lo.x; x <= hi.x; ++x) {
                            const uint t = uint(y) * tiles.x + uint(x);
                            uint span = cards->count | cards->count << 16u;  // of what was not drawn
                            if (view == 0u || (g.kinds[t] & kSecond) != 0u) span = cards->spans[view * tileCount() + t];
                            all_ = uint2(min(all_.x, span & 0xffffu), max(all_.y, span >> 16u));
                        }
                }
            }
        }
    }
    return all_;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csCards(uint3 id : SV_DispatchThreadID) {
    Cards* cards = cardsOf();
    const uint tile = id.x, count = tileCount();
    uint* listed = cards->tiles + count;
    if (tile == 0u) listed[1] = 1u, listed[2] = 1u;
    if (tile >= count) return;
    cards->tiles[tile] = 0u;
    const int2 from = int2(tile % g.p->tiles.x, tile / g.p->tiles.x) * int(kTile) - int(g.p->margin);
    if (cards->words == 0u || any(from < 0) || any(from >= int2(cards->size))) return;
    const uint2 lo = uint2(from), hi = min(lo + kTile, cards->size);
    const uint2 ranks = ranksAbout(cards, tile, (g.kinds[tile] & kSees) != 0u);
    // The first card that hides the tile, and how far those before it go within the shutter.
    const float2 mid = 0.5 * float2(lo + hi) - 0.5;
    uint until = ranks.y, last = ~0u;
    float farthest = 0.0;
    bool hides = false;
    uint* bins[4];
    [ForceUnroll] for (uint b = 0; b < 4u; ++b) {
        const uint2 at = min(lo / 8u + uint2(b & 1u, b >> 1u), (cards->size - 1u) / 8u);
        bins[b] = cards->bins + cards->stride() * (at.y * ((cards->size.x + 7u) / 8u) + at.x) + (cards->words > 1u ? 1u : 0u);
    }
    for (uint w = 0; w < cards->words && 32u * w < until && !hides; ++w) {
        uint bits = bins[0][w] | bins[1][w] | bins[2][w] | bins[3][w];
        while (bits != 0u) {
            const uint k = 32u * w + firstbitlow(bits);
            bits &= bits - 1u;
            if (k >= until) break;
            last = k;
            MomentCard* card = cards->of + k;
            // As far as it would at the fastest that it goes: it may turn back.
            for (uint j = 0; j + 1u < kMoments; ++j) {
                const float4 a = card->turn[j], z = card->turn[j + 1u];
                const float2 d = (z.xy - a.xy) * mid.x + (z.zw - a.zw) * mid.y + card->from[j + 1u] - card->from[j];
                farthest = max(farthest, length(d) / length(a.xy) * float(kMoments));
            }
            if (cardHides(cards, k, lo, hi)) {
                hides = true;
                break;
            }
        }
    }
    if (last == ~0u) return;
    // Close together as far as eight go; what goes faster is a wider smear, which hides wider steps.
    const uint least = uint(clamp(ceil(min(farthest / g.p->close, max(float(kMoments), farthest / g.p->apart))), 1.0, 64.0));
    const uint n = least == 1u ? 1u : 2u << firstbithigh(least - 1u);
    const CardTile kind = last >= ranks.x ? CardTile::AMONG : hides ? CardTile::COVER : CardTile::OVER;
    cards->tiles[tile] = CardWord(kind, n, farthest < kStill, last + 1u).word;
    if (kind == CardTile::AMONG) return;
    uint place;
    InterlockedAdd(listed[0], 1u, place);
    listed[4u + place] = tile;
}
#endif

// ---------------------------------------------------------------- where the first view is enough
// A tile of the picture whose reads at every moment of the shutter meet nothing in the first view that moves by more than
// kHolds px is copied from there, and one where all they meet has one motion, to kAlike px, is looked up in it alone. (As a
// tile that lists one motion mostly is in both: g.p->tolerance is of half the shutter, and these are of all of it.) The
// others read the second view as well, and the tiles of it that they can reach are drawn.
static const float kHolds = 0.125, kAlike = 1.0;
struct Met { float2 low, high; float most; bool out; };
// How far a surface with the motion `v` of a view, at `time` as ViewRef has it, goes from there: the tiles that show it at some time are visited, those
// within `more` px as well.
interface IVisit { [mutating] void at(uint2 tile); [mutating] void beyond(); }
void along<V : IVisit>(float3 time, uint tile, float2 v, float more, inout V visit) {
    const uint2 tiles = g.p->tiles;
    const float2 at = float2(tile % tiles.x, tile / tiles.x), d = -v / float(kTile);
    const float f0 = -time.x / (time.z - time.y), f1 = (1.0 - time.x) / (time.z - time.y), wide = more / float(kTile);
    const int steps = 1 + int(min((f1 - f0) * max(abs(d.x), abs(d.y)), 500.0));
    for (int i = 0; i <= steps; ++i) {
        const float2 p = at + d * (f0 + (f1 - f0) * float(i) / float(steps));
        const int2 lo = int2(floor(p + 0.01 - wide)), hi = int2(floor(p + 0.99 + wide));
        if (any(lo < 0) || any(hi >= int2(tiles))) visit.beyond();
        const int2 a = max(lo, int2(0)), b = min(hi, int2(tiles) - 1);
        for (int y = a.y; y <= b.y; ++y)
            for (int x = a.x; x <= b.x; ++x) visit.at(uint2(x, y));
    }
}
struct Meeting : IVisit {
    Met met;
    uint layer;
    [mutating] void with(float2 v) {
        met.low = min(met.low, v);
        met.high = max(met.high, v);
        met.most = max(met.most, length(v));
    }
    [mutating] void at(uint2 tile) {
        const List own = g.own[layer * 2u * tileCount() + tile.y * g.p->tiles.x + tile.x];
        for (uint m = 0; m < min(own.n & 0xffu, kMost); ++m) with(unpacked(own.v[m]));
    }
    [mutating] void beyond() { met.out = true; }
};
struct Opening : IVisit {
    uint* to;  // a draw's four words, a dispatch's, the tiles
    [mutating] void at(uint2 tile) {
        const uint t = tile.y * g.p->tiles.x + tile.x;
        uint had = g.kinds[t], n;
        if ((had & kSecond) != 0u) return;
        InterlockedOr(g.kinds[t], kSecond, had);
        if ((had & kSecond) != 0u) return;
        InterlockedAdd(to[1], 1u, n);
        InterlockedAdd(to[4], 1u);
#ifdef GIVEN
        to[8u + n] = tile.x | tile.y << 16u;
#else
        to[8u + n] = t;
#endif
    }
    [mutating] void beyond() {}
};
bool ofPicture(uint tile) {
    const int2 lo = int2(tile % g.p->tiles.x, tile / g.p->tiles.x) * int(kTile), margin = int2(g.p->margin);
    return all(lo + int(kTile) > margin) && all(lo < int2(g.p->size) - margin);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csNeed(uint3 id : SV_DispatchThreadID) {
    const uint tile = id.x;
    if (tile == 0u) {  // the rest of the list's head is zero
        g.given[0] = 6u;
        g.given[5] = 1u;
        g.given[6] = 1u;
    }
    if (tile >= tileCount() || !ofPicture(tile)) return;
    const uint layers = (g.kinds[tile] & kSees) != 0u ? 2u : 1u;
    const float3 time = g.views[0].time.xyz;  // the second view stands as far from the shutter's end as this one from its start
    Meeting meet;
    meet.met = {float2(1e30), float2(-1e30), 0.0, false};
    for (uint layer = 0; layer < layers; ++layer) {
        meet.layer = layer;
        const List all = g.lists[slotOf(0, layer, 1, tile)];
        for (uint m = 0; m < min(all.n & 0xffu, kMost); ++m) {
            meet.with(unpacked(all.v[m]));
            along(time, tile, unpacked(all.v[m]), 0.0, meet);
        }
    }
    // A view's motions are over half the shutter.
    if (2.0 * meet.met.most < kHolds) InterlockedOr(g.kinds[tile], kHeld);
    else if (!meet.met.out && 2.0 * distance(meet.met.low, meet.met.high) < kAlike) InterlockedOr(g.kinds[tile], kOne);
    else {
        Opening open = {g.given};
        for (uint layer = 0; layer < layers; ++layer) {
            const List all = g.lists[slotOf(0, layer, 1, tile)];
            for (uint m = 0; m < min(all.n & 0xffu, kMost); ++m) along(1.0 - time.xzy, tile, unpacked(all.v[m]), g.p->tolerance + 2.0, open);
        }
    }
}
static const uint STILL = 0u, PLAIN = 1u, GENERAL = 2u, GLASS = 3u, PLAIN_GLASS = 4u, COVERED = 5u, AMONG_CARDS = 6u;
// The instants lie `apart` px from each other, and closer where they are few, down to a px of a 1080p picture.
uint instantsOver(float way, uint least) { return max(uint(ceil(way / g.p->apart)), min(uint(ceil(way / g.p->close)), least)); }
// `kind`: the tile's without its cards.
void enqueue(uint tile, uint kind, uint code) {
#ifndef GIVEN
    if ((g.flags & CARDS) != 0u) {
        const CardTile cards = CardWord(cardsOf()->tiles[tile]).kind();
        if (cards == CardTile::OVER) code |= kOverCards;
        else if (cards == CardTile::COVER) kind = COVERED;
        else if (cards == CardTile::AMONG) kind = AMONG_CARDS;
    }
#endif
    g.kinds[tile] = code;
    uint at;
    InterlockedAdd(g.queue[4u * kind], 1u, at);
    g.queue[kQueueHead + kind * tileCount() + at] = tile;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csKinds(uint3 id : SV_DispatchThreadID) {
    const uint tile = id.x;
    if (tile == 0u)
        for (uint k = 0; k < kKinds; ++k) { g.queue[4u * k + 1u] = 1u; g.queue[4u * k + 2u] = 1u; }
    if (tile >= tileCount()) return;
    if (!ofPicture(tile)) return;
    const int2 lo = int2(tile % g.p->tiles.x, tile / g.p->tiles.x) * int(kTile), hi = lo + int(kTile);
    const uint had = g.kinds[tile];
    const bool see = (had & kSees) != 0u;
    if ((had & (kOne | kHeld)) != 0u) {
        uint kind = STILL, code = had & (kSees | kOne | kHeld | kSecond);
        if ((had & kOne) != 0u) {
            kind = see ? PLAIN_GLASS : PLAIN;
            float longest = g.lists[slotOf(0, 0, 1, tile)].longest;
            if (see) longest = max(longest, g.lists[slotOf(0, 1, 1, tile)].longest);
            code |= clamp(instantsOver(2.0 * longest, 2u * g.p->least), 1u, 255u) | 3u << 16u;
        }
        enqueue(tile, kind, code);
        return;
    }
    float longest[2] = {0.0, 0.0};
    for (uint k = 0; k < g.p->views; ++k) {
        longest[k] = g.lists[slotOf(k, 0, 0, tile)].longest;
        if (see) longest[k] = max(longest[k], g.lists[slotOf(k, 1, 0, tile)].longest);
    }
    // Where nothing moves the picture is the first view's, so that a held shot stays as it is when something elsewhere
    // begins to move.
    const bool still = max(longest[0], longest[1]) < kStill;
    uint code = had & (kSees | kSecond);
    bool plain = !see;
    for (uint k = 0; k < g.p->views && !still; ++k) {
        if (alike(k, 0, tile)) code |= 1u << (16u + 2u * k);
        else plain = false;
        if (see && alike(k, 1, tile)) code |= 2u << (16u + 2u * k);
        const float4 time = g.views[k].time;
        const float reach = longest[k] * max(time.x - time.y, time.z - time.x) / (time.z - time.y) + 1.0;
        if (any(float2(lo) < reach) || any(float2(hi) + reach > float2(g.p->size))) plain = false;
        code |= clamp(instantsOver(longest[k], g.p->least), 1u, 255u) << (8u * k);
    }
    enqueue(tile, still && !see ? STILL : plain ? PLAIN : see ? GLASS : GENERAL, code);
}

// ---------------------------------------------------------------- the layer under the nearest surfaces
// Where neither view shows what a place holds, the first view drawn without each pixel's nearest object may (view 2 of
// g.views). The picture's kernels, with UNDER, leave the few pixels that want it to csHidden, and open the tiles that
// each will read: only there is the layer drawn, between the two.
static const uint kOpened = 1u << 31u, kOpenHead = 8u, kHiddenHead = 4u;
void open(int2 at) {
    const uint2 p = uint2(clamp(at, int2(0), int2(g.p->size) - 1)) / kTile;
    const uint tile = p.y * g.p->tiles.x + p.x;
#ifdef GIVEN
    if ((g.kinds[tile] & kOpened) == 0u) InterlockedOr(g.kinds[tile], kOpened);  // csCount and csOpen list them
#else
    uint had = g.kinds[tile], n;
    if ((had & kOpened) != 0u) return;
    InterlockedOr(g.kinds[tile], kOpened, had);
    if ((had & kOpened) != 0u) return;
    // Where the motions were given: a draw's four words, a dispatch's three, the tiles.
    InterlockedAdd(g.given[1], 1u, n);
    InterlockedAdd(g.given[4], 1u);
    g.given[0] = 6u;
    g.given[5] = 1u;
    g.given[6] = 1u;
    g.given[kOpenHead + n] = tile;
#endif
}
void openAround(float2 at) {
    const float reach = g.p->tolerance + 2.0;  // the read there takes four pixels across
    const int2 lo = int2(floor(at - reach)), hi = int2(floor(at + reach));
    open(lo);
    open(int2(hi.x, lo.y));
    open(int2(lo.x, hi.y));
    open(hi);
}
void list(uint* to, uint2 xy) {
    uint n;  // a dispatch's three words, how many, then the pixels
    InterlockedAdd(to[3], 1u, n);
    if (n % 256u == 0u) InterlockedAdd(to[0], 1u);
    to[1] = 1u;
    to[2] = 1u;
    to[kHiddenHead + n] = xy.y << 16u | xy.x;
}
void hide(uint2 xy) { list(g.counts, xy); }  // where the counts were

// ---------------------------------------------------------------- the lookup
// With ONE_LIGHT defined (shutter_one.slang) no surface is display-referred: `ow` holds a pixel's radiance and the coverage of what has it, `s` is not
// bound, and the rest of the pixel is background.
#ifdef ONE_LIGHT
static const bool kTwoLights = false;
#else
static const bool kTwoLights = true;
#endif
bool oneLight() { return !kTwoLights; }
void apart(inout float4 ow, inout float3 s) {
    if (!oneLight()) return;
    s = ow.xyz;
    ow.xyz = (1.0 - ow.w) * float3(g.tables[0], g.tables[1], g.tables[2]);
}
#ifdef GIVEN
// A given view's nearness, where a transparent layer is compared with it as that keeps its own (view3d/draw_code.slang).
static const uint KEPT = 64u;
float solidNear(ViewRef r, int3 p) {
    const uint2 v = r.near0.Load(p);
    if (v.y == 0u) return -1.0;
    const float near = asfloat(v.x);
    if ((g.flags & KEPT) == 0u) return near;
    const float2 depth = r.index == 0u ? g.p->depth.xy : g.p->depth.zw;
    const float range = g.p->range[r.index];
    return roundHalf(range > 0.0 ? 1.0 / (1.0 + (1.0 - depth.x - depth.y / near) * range) : depth.x + depth.y * near);
}
float4 storedLight(ViewRef r, int3 p) { return oneLight() ? r.s.Load(p) : r.ow.Load(p); }
#else
float solidNear(ViewRef r, int3 p) { return r.near0.Load(p).x; }
float4 storedLight(ViewRef r, int3 p) { return r.ow.Load(p); }
#endif
int3 clamped(float2 at) { return int3(clamp(int2(floor(at)), int2(0), int2(g.p->size) - 1), 0); }

// The transparent layer's where it has something, else the solid surface's.
float2 motionAt<let layer : uint>(ViewRef r, float2 at) {
    const int3 p = clamped(at);
    return layer == 1u && r.near1.Load(p).x > 0.0 ? r.motion1.Load(p) : r.motion0.Load(p);
}
static const float kNone = -2.0;  // farther than where nothing solid is; view3d/glass_pixel.slang's
float nearAt<let layer : uint>(ViewRef r, float2 at) {
    const int3 p = clamped(at);
    if (layer == 0u) return solidNear(r, p);
    const float near = r.near1.Load(p).x;
    return near > 0.0 ? near : kNone;
}
// The nearness of the transparent layer at `place` for the pixel `at`: its own where something solid hides the layer there.
float nearOf(ViewRef r, float2 at, float2 place) {
    const float near = nearAt<1>(r, place);
    if (near != kNone) return near;
    const float own = nearAt<1>(r, at);
    return nearAt<0>(r, place) > own ? own : kNone;
}
struct Bilinear { int2 a, b; float2 f; };
Bilinear bilinear(float2 at) {
    Bilinear r;
    const float2 p = clamp(at - 0.5, float2(0), float2(g.p->size - 1u));
    r.a = int2(p);
    r.b = min(r.a + 1, int2(g.p->size) - 1);
    r.f = p - float2(r.a);
    return r;
}
float4 read(DescriptorHandle<Texture2D<float4>> t, Bilinear b) {
    return lerp(lerp(t.Load(int3(b.a, 0)), t.Load(int3(b.b.x, b.a.y, 0)), b.f.x),
                lerp(t.Load(int3(b.a.x, b.b.y, 0)), t.Load(int3(b.b, 0)), b.f.x), b.f.y);
}
// A view's light at a place is read through Catmull and Rom's cubic: a linear read softens a thin line that moves by a few
// px, whose instants are few and hardly ever fall on the middle of a pixel.
struct Cubic { int2 at; float4 x, y; };
float4 cubic(float f) {
    const float b = 1.0 - f;
    return float4(-0.5 * f * b * b, 1.0 + f * f * (1.5 * f - 2.5), 1.0 + b * b * (1.5 * b - 2.5), -0.5 * b * f * f);
}
Cubic cubicAt(float2 at) {
    Cubic r;
    const float2 p = at - 0.5, low = floor(p);
    r.at = int2(low) - 1;
    r.x = cubic(p.x - low.x);
    r.y = cubic(p.y - low.y);
    return r;
}
int3 texel(Cubic q, uint j) { return int3(clamp(q.at + int2(j & 3u, j >> 2u), int2(0), int2(g.p->size) - 1), 0); }
float weight(Cubic q, uint j) { return q.x[j & 3u] * q.y[j >> 2u]; }
// The sum of such a read, kept between the least and the most of the four pixels about the place: beside something very
// bright the cubic would leave a dark line. `both`: there is an `s` to add.
struct Read { float4 c, low, high; float3 d, lowS, highS; };
Read reading() { return {float4(0), float4(1e30), float4(-1e30), float3(0), float3(1e30), float3(-1e30)}; }
void add<let both : bool>(inout Read r, Cubic q, uint j, float4 c, float3 d) {
    const float w = weight(q, j);
    const bool about = j == 5u || j == 6u || j == 9u || j == 10u;
    r.c += w * c;
    if (about) { r.low = min(r.low, c); r.high = max(r.high, c); }
    if (!both) return;
    r.d += w * d;
    if (about) { r.lowS = min(r.lowS, d); r.highS = max(r.highS, d); }
}
void close<let both : bool>(Read r, out float4 c, out float3 d) {
    c = clamp(r.c, r.low, r.high);
    d = float3(0);
    if (both) d = clamp(r.d, r.lowS, r.highS);
}
// A view's pixel: its solid surfaces, or with what is transparent in front of them where `whole`.
void pixelOf(ViewRef r, int3 on, bool whole, out float4 c, out float3 d) {
    d = float3(0);
    if (whole) {
#ifdef GIVEN
        c = oneLight() ? r.wholeS.Load(on) : r.wholeOw.Load(on);
        if (!oneLight()) d = r.wholeS.Load(on).xyz;
#else
        c = r.sharpOw.Load(on);
        if (!oneLight()) d = r.sharpS.Load(on).xyz;
#endif
        return;
    }
    c = storedLight(r, on);
    if (!oneLight()) d = r.s.Load(on).xyz;
}
// Whether the transparent layer has something at a pixel, the edge of something solid before it too.
#ifdef GIVEN
bool listed(ViewRef r, uint2 xy) { return r.layered != 0u && r.near1.Load(int3(xy, 0)).y != 0.0; }
#else
bool listed(ViewRef r, uint2 xy) { return g.p->glass != 0u && r.near1.Load(int3(xy, 0)).y != 0.0; }
#endif
// Whether some transparent surface is display-referred, and whether nothing at all is, so that sharpOw holds radiance and
// the coverage of what has it.
static const uint DISPLAY_GLASS = 16u, SHARP_ONE = 32u;

// One of a pixel's four samples, in pixelOf's form.
void sampleOf(ViewRef r, int3 on, uint j, bool whole, out float4 c, out float3 d) {
#ifdef GIVEN
    const uint edge = whole ? r.wholeEdge.Load(on) : r.edge.Load(on);
    if (edge - 1u >= (whole ? r.wholeRecords : r.records)) {
        pixelOf(r, on, whole, c, d);
        return;
    }
    const uint4 w = (whole ? r.wholeSamples : r.samples)[(edge - 1u) * 4u + j];
    c = float4(unpackHalf2(w.x), unpackHalf2(w.y));
    d = float3(unpackHalf2(w.z), unpackHalf2(w.w).x);
    if (!oneLight()) return;
    c.xyz = d;
    d = float3(0);
#else
    if (whole) {
        uint4 own[4];
        if (!getSamples(r.samples, g.p->size, uint2(on.xy), own)) {
            pixelOf(r, on, true, c, d);
            return;
        }
        const uint4 w = j == 0u ? own[0] : j == 1u ? own[1] : j == 2u ? own[2] : own[3];
        c = float4(unpackHalf2(w.x), unpackHalf2(w.y));
        d = oneLight() ? float3(0) : float3(unpackHalf2(w.z), unpackHalf2(w.w).x);
        return;
    }
    const float4 v = loadMS(r.raster, on.xy, int(j));
    const bool lit = v.w > 0.0;
    c = lit ? float4(oneLight() ? v.xyz : float3(0), 1) : float4(oneLight() ? float3(0) : v.xyz, 0);
    d = lit && !oneLight() ? v.xyz : float3(0);
#endif
}

// ---------------------------------------------------------------- a pixel's light over the shutter
// Each of its four places has its own (compose_step.slang's Parts), since a place's light goes through the view before the
// pixel is averaged. Most instants show all four the same and are added once.
struct Exposure {
    Parts every;
    Parts at[4];  // what a place has beside
    bool apart;
};
Exposure unexposed() {
    Exposure e;
    e.every = { float4(0), float4(0) };
    [ForceUnroll] for (uint j = 0; j < 4u; ++j) e.at[j] = e.every;
    e.apart = false;
    return e;
}
Places placesOf(Exposure e) {
    Places p = everywhere(e.every);
    p.apart = e.apart;
    if (!e.apart) return p;
    [ForceUnroll] for (uint j = 0; j < 4u; ++j) {
        p.at[j] = e.at[j];
        gather(p.at[j], e.every);
    }
    return p;
}
// One instant's part of the exposure, `share` of it. During it the cards in front of all that the views show let `through`
// so much, and what is seen goes `way` px on the screen. In intervals of the view that is looked up it lies `gone` from that
// view's own instant and is `span` long; `motions`, `n` of them, are what else goes past there.
struct Motions { float2 v[kMost]; };
struct Moment { float share; float through; float2 way; float2 motion; float gone; float span; uint n; Motions motions; };
// An instant's light in the picture's form. `parted`: c and d are O with W and S already.
Parts placeFrom(float4 c, float3 d, float through, bool parted) {
    if (!parted) apart(c, d);
    return placeWith(through * c, through * d);
}
static const float2 kPlaces[4] = {float2(0.375, 0.125), float2(0.875, 0.375), float2(0.125, 0.625), float2(0.625, 0.875)};
// The place whose sample stands for a point of the pixel: of the sixteen squares of a pixel each place has four, its own and
// those beside it.
uint placeNear(float2 at) {
    const uint2 square = uint2(frac(at) * 4.0);
    return 0xfe7a5240u >> 2u * (4u * square.y + square.x) & 3u;
}

// The transparent layer's light at a place, and what it takes of the light behind it.
struct Layer { float4 ow; float3 s; float through; };
Layer noLayer() { return {float4(0), float3(0), 1.0}; }
Layer layerOf(float4 light, float4 display) {
    Layer to;
    to.ow = float4(display.xyz, light.w);
    to.s = light.xyz;
    to.through = 1.0 - ((g.flags & DISPLAY_GLASS) != 0u ? display.w : light.w);
    return to;
}
// What lies over a view's solid surfaces about a place.
//   Whole: each pixel's own layer, as all of it moves with what is under it.
//   Found: the transparent layer that was found there, over those no nearer than `near`.
//   Own: each pixel's own layer, where nothing was found there or nothing that can be read. It may be that something solid
//   hides the layer there, and beside that thing's edge it goes on. `near`: the nearness of what is seen at the pixel
//   itself, or more than any where the layer is known to be there.
//   Nothing: they are seen as they are.
enum Over { Nothing, Whole, Found, Own };

// What is read of a view about a place, `layered` with what lies over its solid surfaces: O with W, and S. Without, as the
// view keeps them (pixelOf).
struct Source {
    ViewRef r;
    Over over;
    Layer layer;
    float near;
    bool samples;  // whether the view's samples are there to be read
    // Of a texel, or of its sample `j`.
    void read<let layered : bool, let one : bool>(int3 on, uint j, out float4 a, out float3 b) {
        bool whole = over == Over.Whole && listed(r, uint2(on.xy));
#ifdef GIVEN
        whole = whole || (layered && r.layered != 0u && r.near1.Load(on).x == kNone);
#endif
        if (one) sampleOf(r, on, j, whole, a, b);
        else pixelOf(r, on, whole, a, b);
        if (!layered) return;
        apart(a, b);
        bool covered = over == Over.Found && solidNear(r, on) <= near;
        Layer before = layer;
        if (over == Over.Own) {
            const float its = r.near1.Load(on).x;
            covered = its > 0.0 && its < near;
            if (covered) {
                float4 display = float4(0);
                if ((g.flags & DISPLAY_GLASS) != 0u) display = r.display.Load(on);
                before = layerOf(r.glass.Load(on), display);
            }
        }
        if (!covered) return;
        a = before.through * a + before.ow;
        b = before.through * b + before.s;
    }
};
// The nearest of what goes past the point `own` of the picture `gone` intervals from the view's instant: its place in the
// view, else `fallback`. A pixel's middle finds one thing, and beside something thin its places see others.
float2 passing(ViewRef r, float2 own, float gone, Moment moment, float2 fallback) {
    float2 at = fallback;
    float nearest = kNone;
    if (moment.n == 0u) return at;
    [loop] for (uint m = 0; m <= moment.n; ++m) {
        const float2 v = m == 0u ? moment.motion : moment.motions.v[m - 1u], p = m == 0u ? fallback : own - gone * v;
        const int3 on = clamped(p);
        if (any(abs(gone * (r.motion0.Load(on) - v)) >= 0.75)) continue;
        const float near = solidNear(r, on);
        if (near > nearest) nearest = near, at = p;
    }
    return at;
}
// Whether during the instant something else goes past the pixel's middle or close beside it, before what is seen there, that
// looks another one: `light` is what is seen. Its way is asked every half pixel, on both sides in turn.
bool passed<let both : bool>(ViewRef r, float2 middle, float2 at, Moment moment, float4 light, float3 lightS) {
    if (moment.n == 0u) return false;
    const float near = solidNear(r, clamped(at));
    [loop] for (uint m = 0; m < moment.n; ++m) {
        const float2 v = moment.motions.v[m], way = moment.span * v;
        if (all(abs(moment.gone * (v - moment.motion)) < 0.75) && all(abs(moment.span * (v - moment.motion)) < 0.75)) continue;
        const float far = length(way);
        const float2 beside = far > 0.01 ? 0.375 * float2(-way.y, way.x) / far : float2(0.375, 0);
        const uint n = clamp(uint(ceil(2.0 * far)), 2u, 16u);
        [loop] for (uint i = 0; i < n; ++i) {
            const float gone = moment.gone + ((float(i) + 0.5) / float(n) - 0.5) * moment.span;
            const int3 on = clamped(middle - gone * v + ((i & 1u) != 0u ? beside : -beside));
            if (any(abs(gone * (r.motion0.Load(on) - v)) >= 0.75) || solidNear(r, on) <= near) continue;
            float4 c;
            float3 d;
            pixelOf(r, on, false, c, d);
            if (both ? bends(min(d, lightS), max(d, lightS)) || any(abs(c - light) > 0.004) : bends(min(c.xyz, light.xyz), max(c.xyz, light.xyz))) return true;
        }
    }
    return false;
}
// An instant's light at a pixel, whose `middle` sees the view at `at`. Where the texels about that are nearly alike and
// nothing else goes past, one read is all four places'. At an edge that shows, each place has the samples along its own way during the instant: a sample is of
// one surface, where a texel's mean or a read between texels has light that no surface has.
void expose<let layered : bool>(Source from, float2 middle, float2 at, Moment moment, inout Exposure sum) {
    static const bool both = layered || kTwoLights;
    const Cubic q = cubicAt(at);
    Read all = reading();
    float3 low = float3(1e30), high = float3(-1e30);
    for (uint j = 0; j < 16u; ++j) {
        float4 a;
        float3 b;
        from.read<layered, false>(texel(q, j), 0u, a, b);
        add<both>(all, q, j, a, b);
        // The texel that the place lies in and those beside it: where it has light of two surfaces, one of those shows either.
        if (any(abs(float2(q.at + int2(j & 3u, j >> 2u)) + 0.5 - at) >= 1.5)) continue;
        const float3 light = both ? b : a.xyz;
        low = min(low, light), high = max(high, light);
    }
    bool places = from.samples && bends(low, high);
    if (from.samples && !places && moment.n != 0u) {
        float4 seen;
        float3 seenS;
        pixelOf(from.r, clamped(at), false, seen, seenS);
        places = passed<kTwoLights>(from.r, middle, at, moment, seen, seenS);
    }
    if (places) {
        // Close enough for what is thin, and where the way is short, for an edge that goes by a part of a pixel.
        const float way = length(moment.way);
        float most = way;
        for (uint m = 0; m < moment.n; ++m) most = max(most, moment.span * length(moment.motions.v[m]));
        const uint n = clamp(uint(ceil(max(1.5 * most, min(8.0 * most, 4.0)))), 1u, 8u);
        for (uint j = 0; j < 4u; ++j) {
            const float2 own = kPlaces[j] - 0.5;
            for (uint i = 0; i < n; ++i) {
                const float off = (float(i) + 0.5) / float(n) - 0.5;
                const float2 p = passing(from.r, middle + own, moment.gone + off * moment.span, moment, at + own - off * moment.way);
                float4 a;
                float3 b;
                from.read<layered, true>(clamped(p), placeNear(p), a, b);
                gather(sum.at[j], placeFrom(a, b, moment.through, layered), moment.share / float(n));
            }
        }
        sum.apart = true;
        return;
    }
    float4 c;
    float3 d;
    close<both>(all, c, d);
    gather(sum.every, placeFrom(c, d, moment.through, layered), moment.share);
}
// The transparent layer about a place that has the surface as near as `near`. Where something solid is before it the layer
// has nothing, though the surface goes on behind: such pixels are left out. `none`: all of them are.
struct Shares { int3 at[4]; float share[4]; bool none; };
Shares sharesOf(ViewRef r, Bilinear q, float near) {
    Shares to;
    float sum = 0.0;
    for (uint j = 0; j < 4u; ++j) {
        const bool2 far = bool2((j & 1u) != 0u, (j & 2u) != 0u);
        to.at[j] = int3(far.x ? q.b.x : q.a.x, far.y ? q.b.y : q.a.y, 0);
        to.share[j] = (far.x ? q.f.x : 1.0 - q.f.x) * (far.y ? q.f.y : 1.0 - q.f.y);
        if (r.near1.Load(to.at[j]).x <= 0.0 && solidNear(r, to.at[j]) > near) to.share[j] = 0.0;
        sum += to.share[j];
    }
    to.none = sum <= 1e-3;
    for (uint j = 0; j < 4u; ++j) to.share[j] /= max(sum, 1e-3);
    return to;
}
float4 read(DescriptorHandle<Texture2D<float4>> t, Shares q) {
    float4 sum = float4(0);
    for (uint j = 0; j < 4u; ++j) sum += q.share[j] * t.Load(q.at[j]);
    return sum;
}
float past(ViewRef r, float t) { return (t - r.time.x) / (r.time.z - r.time.y); }
bool inside(float2 p) { return all(p >= 0.0) && all(p < float2(g.p->size)); }

struct Hit { float2 at; float near; float2 motion; };  // the motion of what is seen there
Motions motionsOf(uint slot, uint n) {
    Motions m;
    for (uint i = 0; i < n; ++i) m.v[i] = unpacked(g.lists[slot].v[i]);
    return m;
}
// What is at `at` when `f` intervals have gone since the view's instant, the nearest surface first. `own` holds the
// motions to start from and is left with those found. False: the view hides it, or has it outside the picture.
bool look<let layer : uint>(ViewRef r, float2 at, float f, uint slot, uint n, inout Motions own, inout Hit hit) {
    bool found = false;
    float2 seen[kMost];
    uint have = 0;
    for (uint m = 0; m < n; ++m) {
        const float2 start = own.v[m];
        float2 q = at - f * start, lastPlace = float2(0), lastMotion = float2(0);
        for (uint i = 0; i < 4u; ++i) {
            bool known = false;
            for (uint j = 0; j < have; ++j) known = known || all(abs(seen[j] - q) < 0.75);
            if (known) break;
            float2 v = motionAt<layer>(r, q);
            const float2 off = at - f * v - q;
            // On a face that turns from edge-on the motion changes faster than the place, and the plain step leads away
            // from what is sought: the last two reads tell how fast (Broyden's step).
            float2 p = q + off;
            if (i != 0u) {
                const float2 d = q - lastPlace, u = f * (v - lastMotion);
                const float dd = dot(d, d), den = dd + dot(d, u);
                if (den > 0.1 * dd) p -= u * (dot(d, off) / den);
            }
            lastPlace = q;
            lastMotion = v;
            if (all(abs(off) < 0.75)) {
                float2 on = q;
                if (i == 0u && between(start, v) > g.p->tolerance) {
                    // What creeps past something still has moved by less than a pixel here, and both have a place for it.
                    // The nearer one is seen, where a read there touches it.
                    const Bilinear b = bilinear(q);
                    float nearest = nearAt<layer>(r, q);
                    for (uint j = 0; j < 4u; ++j) {
                        const float2 beside = float2((j & 1u) != 0u ? b.b.x : b.a.x, (j & 2u) != 0u ? b.b.y : b.a.y) + 0.5;
                        const float near = nearAt<layer>(r, beside);
                        if (near > nearest) { nearest = near; on = beside; }
                    }
                    v = motionAt<layer>(r, on);
                    p = at - f * v;
                }
                seen[have++] = p;
                uint nearest = m;  // of those listed, to the motion found: another one's surface is no start for this one
                float best = distance(v, unpacked(g.lists[slot].v[m]));
                for (uint j = 0; j < n; ++j) {
                    const float d = distance(v, unpacked(g.lists[slot].v[j]));
                    if (d < best) { best = d; nearest = j; }
                }
                own.v[nearest] = v;
                if (inside(p)) {
                    const float near = nearAt<layer>(r, on);
                    if (!found || near > hit.near) { found = true; hit.at = p; hit.near = near; hit.motion = v; }
                }
                break;
            }
            q = p;
        }
    }
    return found;
}
bool isOpen(int2 p) { return (g.kinds[uint(p.y) / kTile * g.p->tiles.x + uint(p.x) / kTile] & kOpened) != 0u; }
// What lies under the nearest surfaces at `at`, found from the motion `v` of what is seen beside them.
bool lookUnder(float2 at, float f, float2 v, inout Hit hit) {
    const ViewRef r = g.views[2];
    float2 q = at - f * v;
    for (uint i = 0; i < 4u; ++i) {
        const int3 on = clamped(q);
        if (!isOpen(on.xy)) return false;
        const float2 motion = r.motion0.Load(on), p = at - f * motion;
        if (all(abs(p - q) < 0.75)) {
            const Cubic c = cubicAt(p);
            if (!inside(p) || !isOpen(texel(c, 0u).xy) || !isOpen(texel(c, 3u).xy) || !isOpen(texel(c, 12u).xy) || !isOpen(texel(c, 15u).xy)) return false;
            hit.at = p;
            hit.near = solidNear(r, on);
            hit.motion = motion;
            return true;
        }
        q = p;
    }
    return false;
}
// Whether what has the depth `far` lies behind what has `near`, by more than one object's own depth would explain.
float nearnessOf(float kept) { return kept < 0.0 ? 0.0 : kept + g.p->far; }
bool behind(float far, float near) { return nearnessOf(near) - nearnessOf(far) > 0.02 * nearnessOf(near); }

#ifdef GIVEN
bool underThere(bool again) { return (g.flags & UNDER) != 0u; }
#else
bool underThere(bool again) { return again || (g.flags & UNDER) != 0u; }
#endif
// The layer's place at `t` of the shutter: where view `k` shows it, else where the other one does, else beside what hides it.
// Of a transparent one the place's nearness counts too, or kNone.
Hit place<let layer : uint, let again : bool>(uint k, uint tile, float2 at, float t, uint n, inout Motions own, float2 here, out uint from) {
    from = k;
    const ViewRef r = g.views[k];
    const float f = past(r, t);
    Hit hit = {at - f * here, 0.0, here};
    if ((g.kinds[tile] >> (16u + 2u * k + layer) & 1u) != 0u) {
        if (inside(hit.at)) {
            if (layer == 1u) hit.near = nearOf(r, at, hit.at);
            return hit;
        }
    } else if (look<layer>(r, at, f, slotOf(k, layer, 0, tile), n, own, hit)) return hit;
    if (g.p->views > 1u) {
        const uint j = 1u - k, slot = slotOf(j, layer, 1, tile), count = g.lists[slot].n & 0xffu;
        const ViewRef o = g.views[j];
        Motions all = motionsOf(slot, count);
        if (look<layer>(o, at, past(o, t), slot, count, all, hit)) {
            from = j;
            // A transparent surface that this view would show, since nothing is before it there, is not there. (A line on a
            // pane's edge is as near as the pane.)
            if (layer == 1u) {
                const float2 q = at - f * hit.motion, before = r.near1.Load(clamped(q));
                if (solidNear(r, clamped(q)) < hit.near && (before.x <= 0.0 || behind(before.x, hit.near))) hit.near = kNone;
            }
            return hit;
        }
    }
    hit.at = at - f * here;
    if (layer == 1u && r.near1.Load(clamped(at)).x <= 0.0) {
        // `here` is of something solid. If that is before the transparent surface that lies beside it, it hides the surface
        // here in both views; if not, no transparent surface is known of.
        hit.near = r.near1.Load(clamped(hit.at)).x;
        if (hit.near <= 0.0 || hit.near >= solidNear(r, clamped(at))) hit.near = kNone;
        return hit;
    }
    const float2 beside = motionAt<layer>(r, hit.at);
    hit.motion = beside;
    if (layer == 1u) hit.near = nearOf(r, at, hit.at);
    // More of the object that hides it, which is turning; or what lies behind it, which the layer under it has at the place
    // itself, and which is as far from there as the two have moved apart.
    Hit under;
    if (layer == 0u && underThere(again) && abs(f) * distance(beside, here) > g.p->tolerance && behind(nearAt<layer>(r, hit.at), nearAt<layer>(r, at))) {
        const float gone = past(g.views[0], t);
        if (!again) {
            openAround(at - gone * beside);
            from = 2u;
        } else if (lookUnder(at, gone, beside, under)) {
            from = 2u;
            return under;
        }
    }
    return hit;
}

// How many overlays the shutter has: with several, one for each step.
uint overlays() { return g.flags >> 16u; }
// The one at a moment.
uint4 overlayOf(uint moment, uint2 out, uint width) {
    const OverlayRef r = g.overlays[moment * overlays() / kOverlays];
    return r.pixels == nullptr ? uint4(0u) : overlayRecord(r.pixels, r.tiles, out, width);
}

#ifdef GIVEN
// What stands still, as a frame of one step has it: the mean of the two views, which show the same but where a shadow moves
// over it.
View storedOf(ViewRef r) { return {r.samples, r.records, 1u, r.ow, r.s, r.edge}; }
View wholeOf(ViewRef r) { return {r.wholeSamples, r.wholeRecords, 1u, r.wholeOw, r.wholeS, r.wholeEdge}; }
// Where the second view was not drawn (csNeed), the first one's.
uint viewsAt(uint2 xy) { return (g.kinds[xy.y / kTile * g.p->tiles.x + xy.x / kTile] & (kOne | kHeld)) != 0u ? 1u : 2u; }
Places stillPlaces<let glass : bool>(uint2 xy) {
    Places to = everywhere({ float4(0), float4(0) });
    const uint views = viewsAt(xy);
    [loop] for (uint k = 0; k < views; ++k) {
        const ViewRef r = g.views[k];
        if (glass && listed(r, xy)) gather(to, contribution(wholeOf(r), xy), 1.0 / float(views));
        else gather(to, contribution(storedOf(r), xy), 1.0 / float(views));
    }
    return to;
}
#else
// The first view's own pixel at each of its samples, as a frame of one step has it.
struct Samples { float4 ow[4]; float3 s[4]; };
// What glass_pixel.slang stores of a pixel or a sample.
void storedPixel(float4 a, float3 b, out float4 ow, out float3 s) {
    ow = a;
    s = b;
    if ((g.flags & SHARP_ONE) == 0u) return;
    s = ow.xyz;
    ow.xyz = (1.0 - ow.w) * float3(g.tables[0], g.tables[1], g.tables[2]);
}
void storedPixel(ViewRef r, uint2 xy, out float4 ow, out float3 s) {
    float3 b = float3(0);
    if ((g.flags & SHARP_ONE) == 0u) b = r.sharpS.Load(int3(xy, 0)).xyz;
    storedPixel(r.sharpOw.Load(int3(xy, 0)), b, ow, s);
}
Samples samplesOf<let glass : bool>(uint2 xy) {
    const ViewRef r = g.views[0];
    const bool whole = glass && listed(r, xy);
    float4 ow = float4(0);
    float3 s = float3(0);
    uint4 own[4];
    const bool apart = whole && getSamples(r.samples, g.p->size, xy, own);
    if (whole) storedPixel(r, xy, ow, s);
    Samples to;
    for (uint j = 0; j < 4u; ++j) {
        if (apart) storedPixel(float4(unpackHalf2(own[j].x), unpackHalf2(own[j].y)), float3(unpackHalf2(own[j].z), unpackHalf2(own[j].w).x), to.ow[j], to.s[j]);
        else if (whole) {
            to.ow[j] = ow;
            to.s[j] = s;
        } else {
            const float4 c = loadMS(r.raster, int2(xy), int(j));
            to.ow[j] = c.w > 0.0 ? float4(0, 0, 0, 1) : float4(c.xyz, 0);
            to.s[j] = c.w > 0.0 ? c.xyz : float3(0);
        }
    }
    return to;
}
Places placesOf(Samples c) {
    Places p;
    p.apart = any(c.ow[1] != c.ow[0]) || any(c.ow[2] != c.ow[0]) || any(c.ow[3] != c.ow[0]) || any(c.s[1] != c.s[0]) || any(c.s[2] != c.s[0]) || any(c.s[3] != c.s[0]);
    [ForceUnroll] for (uint j = 0; j < 4u; ++j) p.at[j] = placeWith(c.ow[j], c.s[j]);
    return p;
}
Places stillPlaces<let glass : bool>(uint2 xy) { return placesOf(samplesOf<glass>(xy)); }
#endif

// Whether the first view is enough for a tile: all of it moves alike there, or nothing.
bool onlyFirst(uint tile) { return (g.kinds[tile] & (kOne | kHeld)) != 0u; }
// The motions that a pixel's search in one view starts from.
struct Starts { Motions solid, glassy; float2 here, hereGlass; uint own, ownGlass; };
Starts startsOf<let kind : uint>(uint k, uint tile, uint2 xy) {
    const ViewRef r = g.views[k];
    const float2 at = float2(xy) + 0.5;
    const uint slot = slotOf(k, 0, 0, tile), slotGlass = slotOf(k, 1, 0, tile);
    Starts from;
    from.here = kind == PLAIN ? r.motion0.Load(int3(xy, 0)) : motionAt<0>(r, at);
    from.hereGlass = from.here;
    if (kind == PLAIN_GLASS || ((kind == GLASS || kind == AMONG_CARDS) && onlyFirst(tile) && (g.kinds[tile] & kSees) != 0u)) from.here = motionAt<1>(r, at);
    from.own = kind == PLAIN ? 1u : g.lists[slot].n & 0xffu;
    from.ownGlass = kind == GLASS || kind == AMONG_CARDS ? g.lists[slotGlass].n & 0xffu : 0u;
    if (kind != PLAIN) from.solid = motionsOf(slot, from.own);
    if ((kind == GLASS || kind == AMONG_CARDS) && (g.kinds[tile] & kSees) != 0u) { from.glassy = motionsOf(slotGlass, from.ownGlass); from.hereGlass = motionAt<1>(r, at); }
    return from;
}
#ifdef GIVEN  // such a frame's cards are all in its views
static const bool kCards = false;
void lightAmong(uint v, uint2 xy, uint tile, float t, float2 at, Over over, Layer layer, uint seen, float near, out float4 c, out float3 d) { c = float4(0), d = float3(0); }
Places stillAmong(uint2 xy, uint tile) { return stillPlaces<false>(xy); }
#else
static const bool kCards = true;
// ---- cards that something of the views may lie before
// One card at a pixel of the picture. A function that stays one: the kernels ask in two places, and it is most of them.
[noinline]
float4 cardAt(uint k, uint2 pixel, float t, bool still) {
    CardReader card = CardReader(cardsOf(), k);
    return card.time(cardsOf(), pixel, t, still);
}
// What the cards up to a rank show, and what they let through: at up to four ranks. Of a fifth, as at the next one before.
struct CardsTo {
    uint4 rank;  // ~0: none
    float4 of[4];
    __init() { rank = uint4(~0u); [ForceUnroll] for (uint i = 0; i < 4u; ++i) of[i] = float4(0, 0, 0, 1); }
    [mutating] void ask(uint r) {
        if (any(rank == r)) return;
        const bool4 free = rank == ~0u;
        rank = select(bool4(free.x, free.y && !free.x, free.z && !free.y, free.w && !free.z), uint4(r), rank);
    }
    float4 upTo(uint r) {
        const uint4 key = select(rank <= r, rank + 1u, uint4(0u));
        const uint nearest = max(max(key.x, key.y), max(key.z, key.w));
        const float4 found = nearest == key.x ? of[0] : nearest == key.y ? of[1] : nearest == key.z ? of[2] : of[3];
        return nearest == 0u ? float4(0, 0, 0, 1) : found;
    }
    [mutating] void walk(uint2 xy, uint tile, float t) {
        Cards* cards = cardsOf();
        const CardWord word = CardWord(cards->tiles[tile]);
        float4 sum = float4(0, 0, 0, 1);
        bool4 open = rank != ~0u;
        CardBits bits = CardBits(cards, xy - g.p->margin);
        while (any(open) && word.word != 0u && sum.w > 1.0 / 1024.0 && bits.more()) {
            const uint k = bits.next();
            if (k >= word.until()) break;
            const bool4 here = open & (rank <= k);
            [ForceUnroll] for (uint i = 0; i < 4u; ++i) of[i] = here[i] ? sum : of[i];
            open = open & !here;
            if (!any(open)) break;
            const float4 v = cardAt(k, xy - g.p->margin, t, word.still());
            sum = float4(sum.xyz + sum.w * v.xyz, sum.w * (1.0 - v.w));
        }
        [ForceUnroll] for (uint i = 0; i < 4u; ++i) of[i] = open[i] ? sum : of[i];
    }
};
// A part of a texel or a pixel, `share` of it, with the cards that lie before it, and `layer` where it is behind that too,
// which itself lies behind the cards up to `glass`.
void cardsBefore(CardsTo cards, uint rank, float share, bool covered, uint glass, Layer layer, inout float4 a, inout float3 b) {
    const float4 all_ = cards.upTo(rank);
    if (covered && glass <= rank) {
        const float4 before = cards.upTo(glass);
        a = layer.through * all_.w * a + share * (before.w * layer.ow + float4(before.xyz + layer.through * (all_.xyz - before.xyz), 0));
        b = layer.through * all_.w * b + share * before.w * layer.s;
        return;
    }
    if (covered) {
        a = layer.through * a + share * layer.ow;
        b = layer.through * b + share * layer.s;
    }
    a = all_.w * a + float4(share * all_.xyz, 0);
    b *= all_.w;
}
// expose()'s with the cards at `t`. A texel of the views is of up to two things, each among the cards at its own rank.
// `seen`: the view that a found layer's nearness is of.
void lightAmong(uint v, uint2 xy, uint tile, float t, float2 at, Over over, Layer layer, uint seen, float near, out float4 c, out float3 d) {
    const ViewRef r = g.views[v];
    const CardsRef::View among = cardsRef()->views[v];
    Cards* all_ = cardsOf();
    const Cubic q = cubicAt(at);
    if (over == Over.Own)
        for (uint j = 0; j < 4u; ++j) near = max(near, r.near0.Load(texel(q, 5u + (j & 1u) + 4u * (j >> 1u))).x);
    CardsTo cards = CardsTo();
    float front = over == Over.Found ? near : 0.0;
    if (over == Over.Own)
        for (uint j = 0; j < 16u; ++j) {
            const float its = r.near1.Load(texel(q, j)).x;
            if (its > 0.0 && its < near) front = max(front, its);
        }
    uint glass = kRankMask;
    if (front > 0.0) {
        glass = cardRankOf(all_, over == Over.Found ? seen : min(v, 1u), front);
        cards.ask(glass);  // first, for it has to have its place
    }
    // The nearest pixels first, since there may be more ranks than have a place: beside a slope each pixel has another one.
    const uint turned = (at.x - floor(at.x - 0.5) >= 1.0 ? 3u : 0u) | (at.y - floor(at.y - 0.5) >= 1.0 ? 12u : 0u);
    for (uint n = 0; n < 16u; ++n) {
        const uint j = (n < 8u ? 0xb874a965u >> 4u * n : 0xfc30ed21u >> 4u * (n - 8u)) & 15u ^ turned;
        if (abs(weight(q, j)) < 1.0 / 1024.0) continue;
        const uint two = among.ranks.Load(texel(q, j));
        cards.ask(two & kRankMask), cards.ask(two >> kRankBits & kRankMask);
    }
    cards.walk(xy, tile, t);
    Read sum = reading();
    for (uint j = 0; j < 16u; ++j) {
        const int3 on = texel(q, j);
        float4 a = r.ow.Load(on);
        float3 b = float3(0);
        if (!oneLight()) b = r.s.Load(on).xyz;
        apart(a, b);
        bool covered = over == Over.Found && r.near0.Load(on).x <= near;
        if (over == Over.Own) {
            const float its = r.near1.Load(on).x;
            covered = its > 0.0 && its < near;
            if (covered) {
                float4 display = float4(0);
                if ((g.flags & DISPLAY_GLASS) != 0u) display = r.display.Load(on);
                layer = layerOf(r.glass.Load(on), display);
            }
        }
        const uint two = among.ranks.Load(on), first = two & kRankMask, second = two >> kRankBits & kRankMask;
        float4 near4 = float4(0);
        float3 near3 = float3(0);
        float share = 0.0;
        if (first != second) {
            const float4 f = among.front.Load(on);
            share = 0.25 * float(two >> 2u * kRankBits);
            if (f.w > 0.0) near4.w = share, near3 = f.xyz;
            else near4.xyz = f.xyz;
            a = max(a - near4, float4(0)), b = max(b - near3, float3(0));
        }
        for (uint part = first == second ? 1u : 0u; part < 2u; ++part) {
            if (part == 0u) cardsBefore(cards, first, share, covered, glass, layer, near4, near3);
            else cardsBefore(cards, second, 1.0 - share, covered, glass, layer, a, b);
        }
        a += near4, b += near3;
        add<true>(sum, q, j, a, b);
    }
    close<true>(sum, c, d);
}
// A pixel over which nothing moves, by its samples, each among the cards; `samplesOf` with them.
Samples samplesAmong(uint2 xy, uint tile) {
    Cards* all_ = cardsOf();
    const ViewRef r = g.views[0];
    Samples to;
    float2 sheet = float2(0);
    if (g.p->glass != 0u) sheet = r.near1.Load(int3(xy, 0));
    to = samplesOf<true>(xy);
    const DescriptorHandle<Texture2DMS<float>> depth = cardsRef()->depth;
    CardsTo cards = CardsTo();
    const float near = sheet.x;
    const uint glass = near > 0.0 ? cardRankOf(all_, 0u, near) : kRankMask;
    if (near > 0.0) cards.ask(glass);
    uint rank[4];
    for (uint j = 0; j < 4u; ++j) {
        rank[j] = loadMS(r.raster, int2(xy), int(j)).w == 0.0 ? all_->count : cardRank(all_, 0u, loadMS(depth, int2(xy), int(j)));
        cards.ask(rank[j]);
    }
    cards.walk(xy, tile, 0.5);
    // Where a card shows between the glass and what is solid there, the pixel's glass is taken as one sheet over both.
    const float4 before = cards.upTo(glass);
    bool between = false;
    for (uint j = 0; j < 4u; ++j) between = between || (rank[j] > glass && any(cards.upTo(rank[j]) != before));
    Layer layer = {float4(0), float3(0), 1.0};
    if (between) {
        float4 display = float4(0);
        if ((g.flags & DISPLAY_GLASS) != 0u) display = r.display.Load(int3(xy, 0));
        layer = layerOf(r.glass.Load(int3(xy, 0)), display);
    }
    for (uint j = 0; j < 4u; ++j) {
        if (between) {
            const float4 c = loadMS(r.raster, int2(xy), int(j));
            to.ow[j] = c.w > 0.0 ? float4(0, 0, 0, 1) : float4(c.xyz, 0);
            to.s[j] = c.w > 0.0 ? c.xyz : float3(0);
        }
        cardsBefore(cards, between ? rank[j] : min(rank[j], glass), 1.0, between, glass, layer, to.ow[j], to.s[j]);
    }
    return to;
}
Places stillAmong(uint2 xy, uint tile) { return placesOf(samplesAmong(xy, tile)); }
#endif
// A tile's cards where they lie over all of the views: their mean light, and what they let through of the views' own from
// `from` to `to` of the shutter.
struct CardsOver {
    uint4 of;
    __init(uint2 pixel) {
        Cards* cards = cardsOf();
        of = cards->light[pixel.y * cards->size.x + pixel.x];
    }
    float3 light() { return float3(unpackHalf2(of.x), unpackHalf2(of.y).x); }
    float mean() { return unpackHalf2(of.y).y; }
    float before(float t) {  // the sum up to there
        const float at = t * float(kMoments);
        const uint whole = min(uint(at), kMoments - 1u);
        float sum = 0.0;
        [ForceUnroll] for (uint i = 0; i < kMoments; ++i)
            if (i <= whole) sum += (i < whole ? 1.0 : at - float(whole)) * float(of[2u + i / 4u] >> 8u * (i % 4u) & 0xffu);
        return sum / 255.0;
    }
    float through(float from, float to) { return (before(to) - before(from)) / ((to - from) * float(kMoments)); }
};

// Whether a view's samples about a place are there. The layer under the first view's nearest surfaces is drawn over that one's.
bool samplesThere<let again : bool>(uint view, float2 at) {
#ifdef GIVEN
    return true;
#else
    return !again || view == 1u || isOpen(clamped(at).xy) == (view == 2u);
#endif
}
// Adds a pixel's light at `t`, which is of view k's part of the shutter; `lasts`: how much of the shutter it stands for.
// False: both views hide it (never with `again`).
bool lightAt<let kind : uint, let again : bool>(uint k, uint tile, uint2 xy, float2 at, float t, float lasts, float share, float through, inout Starts starts, inout bool moved, inout Exposure sum) {
    const ViewRef r = g.views[k];
    const float interval = lasts / (r.time.z - r.time.y);
    Moment moment = {share, through, interval * starts.here, starts.here, past(r, t), interval, 0u, starts.solid};
    const bool one = kind == AMONG_CARDS && onlyFirst(tile);
    if (kind == PLAIN || kind == PLAIN_GLASS || (kind != AMONG_CARDS && (g.kinds[tile] & kOne) != 0u)) {
        moved = moved || any(abs(starts.here) > kStill);
        const float2 place = at - past(r, t) * starts.here;
        const Source from = {r, kind == GLASS || kind == PLAIN_GLASS ? Over.Whole : Over.Nothing, noLayer(), 0.0, samplesThere<again>(k, place)};
        expose<kind == GLASS>(from, at, place, moment, sum);
        return true;
    }
    uint from, fromGlass = k;
    Hit hit = {at - past(r, t) * starts.here, 0.0, starts.here};
    if (one) from = k;
    else hit = place<0, again>(k, tile, at, t, starts.own, starts.solid, starts.here, from);
    moved = moved || from != k || any(abs(hit.motion) > kStill);
    if (!again && from == 2u) return false;
    moment.way = interval * hit.motion;  // the views' intervals are as long as each other
    moment.motion = hit.motion;
    if (from == k && !one) moment.n = starts.own, moment.motions = starts.solid;
    Hit on = {at, kNone, float2(0)};
    // csHiddenGlass and csOverGlass come to tiles that no transparent layer reaches too: those have the solid light alone.
    const bool sees = (kind == GLASS || kind == AMONG_CARDS) && (g.kinds[tile] & kSees) != 0u;
    if (sees && !one) {
        on = place<1, again>(k, tile, at, t, starts.ownGlass, starts.glassy, starts.hereGlass, fromGlass);
        moved = moved || fromGlass != k || any(abs(on.motion) > kStill);
    }
    // A turn for each view, since a texture's handle has to be the same for every thread that uses it. In a loop, and not
    // a branch for each, the reads are compiled once: they are most of what these kernels take to compile.
    Over over = Over.Nothing;
    Layer layer = noLayer();
    float near = on.near;
    if (one) {
        over = sees ? Over.Own : Over.Nothing;  // which is each pixel's own, as it goes with what is under it
        near = 1e30;
    } else if (sees && near != kNone) {
        bool none = false;
        [loop] for (uint v = 0; v < g.p->views; ++v) {
            if (v != fromGlass) continue;
            const ViewRef of = g.views[v];
            const Shares q = sharesOf(of, bilinear(on.at), near);
            float4 display = float4(0);
            if ((g.flags & DISPLAY_GLASS) != 0u) display = read(of.display, q);
            layer = layerOf(read(of.glass, q), display);
            none = q.none;
        }
        over = none && from != 2u ? Over.Own : Over.Found;
        if (over == Over.Own) near = 1e30;
    } else if (sees && from != 2u) {
        over = Over.Own;
        near = nearAt<0>(r, at);
    }
    [loop] for (uint v = 0; v < (again ? 3u : 2u); ++v) {
        if (v != from) continue;
        if (kind == AMONG_CARDS) {
            float4 c;
            float3 d;
            lightAmong(v, xy, tile, t, hit.at, over, layer, fromGlass, near, c, d);
            gather(sum.every, placeFrom(c, d, through, true), share);
            continue;
        }
        const ViewRef of = g.views[v];
        if (kind == GLASS && over == Over.Own) {
            const Cubic q = cubicAt(hit.at);
            for (uint j = 0; j < 4u; ++j) near = max(near, solidNear(of, texel(q, 5u + (j & 1u) + 4u * (j >> 1u))));
        }
        const Source source = {of, over, layer, near, samplesThere<again>(v, hit.at)};
        expose<kind == GLASS>(source, at, hit.at, moment, sum);
    }
    return true;
}
uint instants(uint k, uint tile) { return g.kinds[tile] >> (8u * k) & 0xffu; }
// The part of the shutter that a view is looked up for in a tile: its own half, or all of it.
float2 partOf(uint k, uint tile) { return onlyFirst(tile) ? float2(0.0, 1.0) : g.views[k].time.yz; }
// Among cards as many as those want too.
uint instants<let kind : uint>(uint k, uint tile) {
    const uint n = instants(k, tile);
    if (kind != AMONG_CARDS) return n;
    const uint moments = CardWord(cardsOf()->tiles[tile]).moments();
    return max(n, onlyFirst(tile) ? moments : (moments + 1u) / 2u);
}
bool cardsMove(uint tile) { const CardWord word = CardWord(cardsOf()->tiles[tile]); return word.word != 0u && !word.still(); }

void shade<let kind : uint, let again : bool>(uint tile, uint2 xy) {
    const uint2 out = xy - g.p->margin, extent = g.p->size - 2u * g.p->margin;
    if (any(xy < g.p->margin) || any(out >= extent)) return;
    uint4 raw = uint4(0u);
    if (overlays() > 1u) {
        raw = overlayOf(0u, out, extent.x);
        bool varies = false;
        for (uint k = 1; k < overlays(); ++k) varies = varies || any(overlayOf(k * kOverlays / overlays(), out, extent.x) != raw);
        if (varies) {
#ifndef GIVEN
            if (again) {  // among cards those are csHiddenOverCards'
                if (kind != AMONG_CARDS) shadeOver<kind, true>(tile, xy);
            } else
#endif
                list(g.varied, xy);
            return;
        }
    } else if (g.overlay != nullptr) raw = overlayRecord(g.overlay, (uint4*)g.over, out, extent.x);
    const OverlayRec ov = unpackOverlay(raw);
    if (ov.a == 1.0) {  // nothing of the views is seen
        g.picture[out] = roundHalf4(float4(srgbDecode(ov.o), 1));
        return;
    }
    const float2 at = float2(xy) + 0.5;
    const bool over = kCards && kind != AMONG_CARDS && (g.kinds[tile] & kOverCards) != 0u;
    if (kind == COVERED) {
        g.picture[out] = roundHalf4(float4(closeRun(everywhere({ float4(CardsOver(out).light(), 0), float4(0) }), 1.0, ov), 1));
        return;
    }
    bool moved = kind == AMONG_CARDS && cardsMove(tile);
    Exposure sum = unexposed();
    if (kind != STILL && (moved || (g.kinds[tile] & 0xffffu) != 0u)) {
        CardsOver cards;
        if (over) cards = CardsOver(out);
        bool hidden = false;
        for (uint k = 0; k < (onlyFirst(tile) ? 1u : g.p->views); ++k) {
            const float2 part = partOf(k, tile);
            const float share = part.y - part.x;
            const uint n = max(instants<kind>(k, tile), 1u);
            const float lasts = share / float(n);
            Starts starts = startsOf<kind>(k, tile, xy);
            for (uint i = 0; i < n; ++i) {
                float through = 1.0;
                if (over) through = cards.through(part.x + share * float(i) / float(n), part.x + share * float(i + 1u) / float(n));
                if (!lightAt<kind, again>(k, tile, xy, at, part.x + share * (float(i) + 0.5) / float(n), lasts, lasts, through, starts, moved, sum)) hidden = true;
            }
        }
        if (!again && hidden) {
            hide(xy);
            return;
        }
    }
    Places all;
    if (moved) all = placesOf(sum);
    else {
        if (kind == AMONG_CARDS) all = stillAmong(xy, tile);
        else all = stillPlaces<kind != PLAIN && kind != GENERAL>(xy);
        if (over) {
            const float through = CardsOver(out).mean();
            [ForceUnroll] for (uint j = 0; j < 4u; ++j) {
                all.at[j].ow *= through;
                all.at[j].s *= float4(through, through, through, through * through);
            }
        }
    }
    if (over)
        [ForceUnroll] for (uint j = 0; j < 4u; ++j) all.at[j].ow.xyz += CardsOver(out).light();
    g.picture[out] = roundHalf4(float4(closeRun(all, 1.0, ov), 1));
}
// The same where the overlay is another one at another step: the light of a step's part of the shutter under that step's
// own, and steps in a row that have the same one as one run, as a frame of plain steps has them (compose_common.slang).
void shadeOver<let kind : uint, let again : bool>(uint tile, uint2 xy) {
    const uint2 out = xy - g.p->margin;
    const uint width = g.p->size.x - 2u * g.p->margin, steps = kOverlays, half = steps / 2u;
    const float2 at = float2(xy) + 0.5;
    float3 picture = float3(0);
    bool hidden = false, moved = kind == AMONG_CARDS && cardsMove(tile);
    if ((g.kinds[tile] & 0xffffu) != 0u || moved) {
        const bool one = onlyFirst(tile);  // the first view for both halves
        Starts starts;
        Exposure sum = unexposed();
        uint run = 0u;
        uint4 raw = overlayOf(0u, out, width);
        for (uint j = 0; j < steps; ++j) {
            const uint k = one ? 0u : j / half, every = one ? steps : half;
            const uint n = max((instants<kind>(k, tile) + every - 1u) / every, 1u);
            if (j % half == 0u) starts = startsOf<kind>(k, tile, xy);
            for (uint i = 0; i < n; ++i)
                if (!lightAt<kind, again>(k, tile, xy, at, (float(j) + (float(i) + 0.5) / float(n)) / float(steps), 1.0 / float(steps * n), 1.0 / float(n), 1.0, starts, moved, sum)) hidden = true;
            ++run;
            const uint4 next = j + 1u < steps ? overlayOf(j + 1u, out, width) : uint4(0u);
            if (j + 1u < steps && all(next == raw)) continue;
            picture += float(run) * closeRun(placesOf(sum), float(run), unpackOverlay(raw));
            sum = unexposed();
            run = 0u;
            raw = next;
        }
    }
    if (!again && hidden) {
        hide(xy);
        return;
    }
    if (!moved) {
        Places still;
        if (kind == AMONG_CARDS) still = stillAmong(xy, tile);
        else still = stillPlaces<kind == GLASS>(xy);
        picture = float3(0);
        Places sums = still;
        float run = 1.0;
        for (uint j = 0; j < steps; ++j) {
            const uint4 raw = overlayOf(j, out, width);
            if (j + 1u < steps && all(overlayOf(j + 1u, out, width) == raw)) {
                gather(sums, still);
                run += 1.0;
                continue;
            }
            picture += run * closeRun(sums, run, unpackOverlay(raw));
            sums = still;
            run = 1.0;
        }
    }
    g.picture[out] = roundHalf4(float4(picture / float(steps), 1));
}
#ifdef GIVEN
static const bool kAgain = true;  // the layer under the nearest surfaces is there already
#else
static const bool kAgain = false;
#endif
void shadeTile<let kind : uint>(uint3 gid, uint3 lid) {
    const uint tile = g.queue[kQueueHead + kind * tileCount() + gid.x];
    shade<kind, kAgain>(tile, uint2(tile % g.p->tiles.x, tile / g.p->tiles.x) * kTile + lid.xy);
}
#ifndef MOTION
[shader("compute")]
[numthreads(16, 16, 1)]
void csStill(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { shadeTile<STILL>(gid, lid); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csPlain(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { shadeTile<PLAIN>(gid, lid); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csGeneral(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { shadeTile<GENERAL>(gid, lid); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csGlass(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { shadeTile<GLASS>(gid, lid); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csPlainGlass(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { shadeTile<PLAIN_GLASS>(gid, lid); }
void shadeListed<let kind : uint, let again : bool>(uint* from, uint i) {
    if (i >= from[3]) return;
    const uint2 xy = uint2(from[kHiddenHead + i] & 0xffffu, from[kHiddenHead + i] >> 16u);
    const uint tile = xy.y / kTile * g.p->tiles.x + xy.x / kTile;
    if (again) shade<kind, true>(tile, xy);
    else shadeOver<kind, kAgain>(tile, xy);
}
#ifndef GIVEN
[shader("compute")]
[numthreads(256, 1, 1)]
void csHidden(uint3 id : SV_DispatchThreadID) { shadeListed<GENERAL, true>(g.counts, id.x); }
[shader("compute")]
[numthreads(256, 1, 1)]
void csHiddenGlass(uint3 id : SV_DispatchThreadID) { shadeListed<GLASS, true>(g.counts, id.x); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csCovered(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { shadeTile<COVERED>(gid, lid); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csAmong(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { shadeTile<AMONG_CARDS>(gid, lid); }
[shader("compute")]
[numthreads(256, 1, 1)]
void csHiddenCards(uint3 id : SV_DispatchThreadID) { shadeListed<AMONG_CARDS, true>(g.counts, id.x); }
// In a frame of several overlays every such pixel is made as one where they differ, which gives the same where they don't.
[shader("compute")]
[numthreads(256, 1, 1)]
void csHiddenOverCards(uint3 id : SV_DispatchThreadID) {
    if (id.x >= g.counts[3]) return;
    const uint at = g.counts[kHiddenHead + id.x];
    const uint2 xy = uint2(at & 0xffffu, at >> 16u);
    shadeOver<AMONG_CARDS, true>(xy.y / kTile * g.p->tiles.x + xy.x / kTile, xy);
}
[shader("compute")]
[numthreads(256, 1, 1)]
void csOverCards(uint3 id : SV_DispatchThreadID) { shadeListed<AMONG_CARDS, false>(g.varied, id.x); }
#endif
[shader("compute")]
[numthreads(256, 1, 1)]
void csOver(uint3 id : SV_DispatchThreadID) { shadeListed<GENERAL, false>(g.varied, id.x); }
[shader("compute")]
[numthreads(256, 1, 1)]
void csOverGlass(uint3 id : SV_DispatchThreadID) { shadeListed<GLASS, false>(g.varied, id.x); }
#else  // MOTION

// The pixels of a tile with several motions, as csGeneral will look them up, but without their light: place() marks the
// tiles that it wants the layer under the nearest surfaces in. Under an overlay for each step also at those instants.
void search(uint k, uint tile, float2 at, uint2 xy, uint n, float from, float share) {
    Starts starts = startsOf<GENERAL>(k, tile, xy);
    for (uint i = 0; i < n; ++i) {
        uint of;
        place<0, false>(k, tile, at, from + share * (float(i) + 0.5) / float(n), starts.own, starts.solid, starts.here, of);
    }
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csSearch(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) {
    const uint tile = g.queue[kQueueHead + g.which * tileCount() + gid.x];
    const uint2 xy = uint2(tile % g.p->tiles.x, tile / g.p->tiles.x) * kTile + lid.xy;
    if (any(xy < g.p->margin) || any(xy >= g.p->size - g.p->margin)) return;
    const float2 at = float2(xy) + 0.5;
    for (uint k = 0; k < 2u; ++k) {
        const uint n = instants(k, tile), half = overlays() > 1u ? kOverlays / 2u : 0u;
        search(k, tile, at, xy, n, 0.5 * float(k), 0.5);
        if (half != 0u && n % half != 0u) search(k, tile, at, xy, (n + half - 1u) / half * half, 0.5 * float(k), 0.5);
    }
}
// Those tiles, in ascending order: how many are in each 1024, then each one's place.
groupshared uint sharedCount, sharedBits[32];
static const uint kSum = 1024u;
[shader("compute")]
[numthreads(256, 1, 1)]
void csCount(uint3 gid : SV_GroupID, uint i : SV_GroupIndex) {
    if (i == 0u) sharedCount = 0u;
    GroupMemoryBarrierWithGroupSync();
    uint n = 0;
    for (uint j = 0; j < 4u; ++j) {
        const uint tile = gid.x * kSum + 4u * i + j;
        if (tile < tileCount()) n += g.kinds[tile] >> 31u;
    }
    if (n != 0u) InterlockedAdd(sharedCount, n);
    GroupMemoryBarrierWithGroupSync();
    if (i == 0u) g.counts[gid.x] = sharedCount;
}
[shader("compute")]
[numthreads(256, 1, 1)]
void csOpen(uint3 gid : SV_GroupID, uint i : SV_GroupIndex) {
    if (i < 32u) sharedBits[i] = 0u;
    if (i == 0u) {
        uint before = 0, all = 0;
        for (uint k = 0; k < (tileCount() + kSum - 1u) / kSum; ++k) {
            if (k == gid.x) before = all;
            all += g.counts[k];
        }
        sharedCount = before;
        if (gid.x == 0u) {
            const uint head[8] = {6u, all, 0u, 0u, all, 1u, 1u, 0u};
            for (uint k = 0; k < 8u; ++k) g.given[k] = head[k];
        }
    }
    GroupMemoryBarrierWithGroupSync();
    uint mine = 0;
    for (uint j = 0; j < 4u; ++j) {
        const uint tile = gid.x * kSum + 4u * i + j;
        if (tile < tileCount()) mine |= (g.kinds[tile] >> 31u) << j;
    }
    if (mine != 0u) InterlockedOr(sharedBits[i / 8u], mine << (4u * (i % 8u)));
    GroupMemoryBarrierWithGroupSync();
    if (mine == 0u) return;
    uint at = sharedCount + countbits(sharedBits[i / 8u] & ((1u << (4u * (i % 8u))) - 1u));
    for (uint k = 0; k < i / 8u; ++k) at += countbits(sharedBits[k]);
    for (uint j = 0; j < 4u; ++j) {
        if ((mine >> j & 1u) == 0u) continue;
        const uint tile = gid.x * kSum + 4u * i + j;
        g.given[kOpenHead + at++] = tile % g.p->tiles.x | tile / g.p->tiles.x << 16u;
    }
}
#endif
