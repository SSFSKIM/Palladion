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
//   csKinds   sorts the tiles: nothing moves, all of it alike, several motions, those with a transparent layer
//   csCards   says of each tile what it has of the cards that are read as pictures (view3d/moment_cards.slang)
//   csStill, csPlain, csGeneral, csGlass   the picture, tone-mapped; csCovered, csAmong where nothing but cards is seen, and
//             where something of the views may lie before one
//   csOver, csOverGlass   the pixels under an overlay that is another one at another step: each step's over its own light
#include "compose_step.slang"
#include "../common/palladion/msaa.slang"
#include "distinct.slang"
#include "../view3d/moment_cards.slang"

static const uint kTile = 16u, kGiven = 64u, kLayers = 2u, kKinds = 6u, kQueueHead = 4u * kKinds;
static const float kStill = 0.02;  // px
static const uint kOverlays = 8u;  // the most of a shutter

struct ViewRef {
    float4 time;  // at, from, to
    uint2 pad;
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<float2>> motion0;  // of the solid surfaces
    DescriptorHandle<Texture2D<float2>> motion1;  // of the transparent ones
    DescriptorHandle<Texture2D<float2>> near0;    // the depth as draw_code.slang keeps it, and the draw's code (view3d/draw_code.slang)
    DescriptorHandle<Texture2D<float2>> near1;    // the same, no more than 0 where the layer has nothing; no code where sharpOw has none
    DescriptorHandle<Texture2D<float4>> glass;    // the transparent layer's radiance, and the coverage of what has it
    DescriptorHandle<Texture2D<float4>> display;  // its display-linear light, and what it takes of the light behind it
    // The first view's: its samples as the draws left them, and its pixels with a transparent surface as a frame of one step
    // has them (view3d/glass_pixel.slang).
    DescriptorHandle<Texture2DMS<float4>> raster;
    DescriptorHandle<Texture2D<float4>> sharpOw;
    DescriptorHandle<Texture2D<float4>> sharpS;
    // Where the views' things lie among the frame's cards (view3d/moment_cards.slang): a pixel's ranks, and the light of its
    // nearer thing where it has two, which the layer under the nearest surfaces does without.
    DescriptorHandle<Texture2D<uint>> ranks;
    DescriptorHandle<Texture2D<float4>> front;
};
struct Params {
    uint2 size, tiles;  // of a view, its margin included
    float apart, tolerance;
    uint most, least;
    uint views, glass;
    uint fits;    // of the motions that reach a tile: at most kGiven, fewer in a test
    uint margin;  // px on each side, in whole tiles
    float close;  // px between a view's instants where they are few
    float far;    // what makes a kept depth (view3d/draw_code.slang) of the first view one over the distance, times something
    float step;   // px between a card's moments
    uint pad;
};
// An overlay of one step (overlay_record.slang), or nulls.
struct OverlayRef { uint4* pixels; uint4* tiles; };
struct LookupPush {
    float* tables;
    Params* p;
    ViewRef* views;
    List* own;      // [view][layer][tile]
    uint* counts;   // [view][layer][near, far][tile]
    uint* over;     // csClear's and csAgain's arguments: no groups while every tile's motions fit; where the picture is
                    // written, a tiled overlay's tiles (overlay_record.slang)
    uint* given;    // the same with kGiven each
    List* lists;    // the same
    uint* kinds;    // [tile]
    uint4* overlay; // the shutter's one overlay, or null; with several, `overlays`
    uint* queue;    // four words of arguments for each kind, then its tiles
    uint flags;
    uint which;     // the lists' kernels: view * 2 + layer
    OverlayRef* overlays;
    uint* varied;   // the pixels where the steps' overlays differ, as the hidden ones are listed
    DescriptorHandle<RWTexture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<LookupPush> g;

struct RefPush { uint4* to; uint2 first; uint4 a; uint4 b; uint4 c; uint4 d; uint4 e; uint4 f; uint4 time; };
[[vk::push_constant]] ConstantBuffer<RefPush> ref;
[shader("compute")]
[numthreads(1, 1, 1)]
void csRefs() {
    ref.to[0] = ref.time;
    ref.to[1] = uint4(0u, 0u, ref.first);
    ref.to[2] = ref.a;
    ref.to[3] = ref.b;
    ref.to[4] = ref.c;
    ref.to[5] = ref.d;
    ref.to[6] = ref.e;
    ref.to[7] = ref.f;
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
};
CardsRef* cardsRef() { return (CardsRef*)((OverlayRef*)(g.views + 3) + kOverlays); }
Cards* cardsOf() { return cardsRef()->cards; }

uint tileCount() { return g.p->tiles.x * g.p->tiles.y; }
uint slotOf(uint view, uint layer, uint whole, uint tile) { return ((view * kLayers + layer) * 2u + whole) * tileCount() + tile; }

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
    const uint view = g.which / kLayers, layer = g.which % kLayers;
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
                        if (whole != 0u && (own.n >> 31u) != 0u) InterlockedOr(g.kinds[u], 1u);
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
        const uint slot = slotOf(g.which / kLayers, g.which % kLayers, whole, id.x);
        if (g.counts[slot] > g.p->fits)
            for (uint i = 0; i < kGiven; ++i) g.given[slot * kGiven + i] = 0u;
    }
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csLists(uint3 gid : SV_GroupID, uint i : SV_GroupIndex) {
    const uint slot = slotOf(g.which / kLayers, g.which % kLayers, gid.y, gid.x);
    const uint n = g.counts[slot], at = g.given[slot * kGiven + i];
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

static const uint UNDER = 8u, CARDS = 64u;  // of the push block's flags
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
                const uint from = (view * kLayers + layer) * tileCount() + uint(y) * tiles.x + uint(x);
                const uint n = min(g.own[from].n & 0xffu, kMost);
                for (uint m = 0; m < n; ++m)
                    if (between(unpacked(g.own[from].v[m]), v) > g.p->tolerance) return false;
            }
    }
    return true;
}
static const uint kSees = 1u << 20u, kOverCards = 1u << 21u, kHasCards = 1u << 22u;
static const uint STILL = 0u, PLAIN = 1u, GENERAL = 2u, GLASS = 3u, COVERED = 4u, AMONG_CARDS = 5u;
// ---- the cards' part of a tile
// The ranks (moment_cards.slang) of all that a tile's reads can meet in the views, the least and the most of them.
uint2 ranksAbout(Cards* cards, uint tile, bool see) {
    const uint2 tiles = g.p->tiles;
    const float2 at = float2(tile % tiles.x, tile / tiles.x);
    uint2 all_ = uint2(kRankMask, 0u);
    for (uint view = 0; view < g.p->views; ++view) {
        const float4 time = g.views[view].time;
        const float f0 = (time.y - time.x) / (time.z - time.y), f1 = (time.z - time.x) / (time.z - time.y);
        for (uint layer = 0; layer < (see ? kLayers : 1u); ++layer) {
            const List near = g.lists[slotOf(view, layer, 0, tile)];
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
                            const uint span = cards->spans[view * tileCount() + uint(y) * tiles.x + uint(x)];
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
    const uint2 ranks = ranksAbout(cards, tile, g.kinds[tile] != 0u);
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
    const uint least = uint(clamp(ceil(min(farthest / g.p->step, max(float(kMoments), farthest / g.p->apart))), 1.0, 64.0));
    const uint n = least == 1u ? 1u : 2u << firstbithigh(least - 1u);
    const CardTile kind = last >= ranks.x ? CardTile::AMONG : hides ? CardTile::COVER : CardTile::OVER;
    cards->tiles[tile] = CardWord(kind, n, farthest < kStill, last + 1u).word;
    if (kind == CardTile::AMONG) return;
    uint place;
    InterlockedAdd(listed[0], 1u, place);
    listed[4u + place] = tile;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csKinds(uint3 id : SV_DispatchThreadID) {
    const uint tile = id.x;
    if (tile == 0u)
        for (uint k = 0; k < kKinds; ++k) { g.queue[4u * k + 1u] = 1u; g.queue[4u * k + 2u] = 1u; }
    if (tile >= tileCount()) return;
    const int2 lo = int2(tile % g.p->tiles.x, tile / g.p->tiles.x) * int(kTile), hi = lo + int(kTile), margin = int2(g.p->margin);
    if (any(hi <= margin) || any(lo >= int2(g.p->size) - margin)) return;  // nothing of the picture
    const bool see = g.kinds[tile] != 0u;
    CardWord cards = CardWord(0u);
    if ((g.flags & CARDS) != 0u) cards = CardWord(cardsOf()->tiles[tile]);
    float longest[2] = {0.0, 0.0};
    for (uint k = 0; k < g.p->views; ++k) {
        longest[k] = g.lists[slotOf(k, 0, 0, tile)].longest;
        if (see) longest[k] = max(longest[k], g.lists[slotOf(k, 1, 0, tile)].longest);
    }
    // Where nothing moves the picture is the first view's, so that a held shot stays as it is when something elsewhere
    // begins to move.
    const bool still = max(longest[0], longest[1]) < kStill;
    uint code = see ? kSees : 0u;
    bool plain = !see;
    for (uint k = 0; k < g.p->views && !still; ++k) {
        if (alike(k, 0, tile)) code |= 1u << (16u + 2u * k);
        else plain = false;
        if (see && alike(k, 1, tile)) code |= 2u << (16u + 2u * k);
        const float4 time = g.views[k].time;
        const float reach = longest[k] * max(time.x - time.y, time.z - time.x) / (time.z - time.y) + 1.0;
        if (any(float2(lo) < reach) || any(float2(hi) + reach > float2(g.p->size))) plain = false;
        // The instants lie `apart` px from each other, and closer where they are few, down to a px of a 1080p picture.
        const uint few = min(uint(ceil(longest[k] / g.p->close)), g.p->least);
        code |= clamp(uint(ceil(longest[k] / g.p->apart)), max(few, 1u), 255u) << (8u * k);
    }
    if (cards.kind() != CardTile::NONE) code |= cards.kind() == CardTile::OVER ? kHasCards | kOverCards : kHasCards;
    g.kinds[tile] = code;
    const uint kind = cards.kind() == CardTile::COVER ? COVERED : cards.kind() == CardTile::AMONG ? AMONG_CARDS : still && !see ? STILL : plain ? PLAIN : see ? GLASS : GENERAL;
    uint at;
    InterlockedAdd(g.queue[4u * kind], 1u, at);
    g.queue[kQueueHead + kind * tileCount() + at] = tile;
}

// ---------------------------------------------------------------- the layer under the nearest surfaces
// Where neither view shows what a place holds, the first view drawn without each pixel's nearest object may (view 2 of
// g.views). The picture's kernels, with UNDER, leave the few pixels that want it to csHidden, and open the tiles that
// each will read: only there is the layer drawn, between the two.
static const uint kOpened = 1u << 31u, kOpenHead = 8u, kHiddenHead = 4u;
void open(int2 at) {
    const uint2 p = uint2(clamp(at, int2(0), int2(g.p->size) - 1)) / kTile;
    const uint tile = p.y * g.p->tiles.x + p.x;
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
int3 clamped(float2 at) { return int3(clamp(int2(floor(at)), int2(0), int2(g.p->size) - 1), 0); }

// The transparent layer's where it has something, else the solid surface's.
float2 motionAt<let layer : uint>(ViewRef r, float2 at) {
    const int3 p = clamped(at);
    return layer == 1u && r.near1.Load(p).x > 0.0 ? r.motion1.Load(p) : r.motion0.Load(p);
}
static const float kNone = -2.0;  // farther than where nothing solid is; view3d/glass_pixel.slang's
float nearAt<let layer : uint>(ViewRef r, float2 at) {
    const int3 p = clamped(at);
    if (layer == 0u) return r.near0.Load(p).x;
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
void lightOf(ViewRef r, float2 at, out float4 c, out float3 d) {
    const Cubic q = cubicAt(at);
    Read sum = reading();
    for (uint j = 0; j < 16u; ++j) {
        const int3 on = texel(q, j);
        float3 s = float3(0);
        if (!oneLight()) s = r.s.Load(on).xyz;
        add<kTwoLights>(sum, q, j, r.ow.Load(on), s);
    }
    close<kTwoLights>(sum, c, d);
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
        if (r.near1.Load(to.at[j]).x <= 0.0 && r.near0.Load(to.at[j]).x > near) to.share[j] = 0.0;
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
struct Motions { float2 v[kMost]; };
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
            hit.near = r.near0.Load(on).x;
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
                if (r.near0.Load(clamped(q)).x < hit.near && (before.x <= 0.0 || behind(before.x, hit.near))) hit.near = kNone;
            }
            return hit;
        }
    }
    hit.at = at - f * here;
    if (layer == 1u && r.near1.Load(clamped(at)).x <= 0.0) {
        // `here` is of something solid. If that is before the transparent surface that lies beside it, it hides the surface
        // here in both views; if not, no transparent surface is known of.
        hit.near = r.near1.Load(clamped(hit.at)).x;
        if (hit.near <= 0.0 || hit.near >= r.near0.Load(clamped(at)).x) hit.near = kNone;
        return hit;
    }
    const float2 beside = motionAt<layer>(r, hit.at);
    hit.motion = beside;
    if (layer == 1u) hit.near = nearOf(r, at, hit.at);
    // More of the object that hides it, which is turning; or what lies behind it, which the layer under it has at the place
    // itself, and which is as far from there as the two have moved apart.
    Hit under;
    if (layer == 0u && (again || (g.flags & UNDER) != 0u) && abs(f) * distance(beside, here) > g.p->tolerance && behind(nearAt<layer>(r, hit.at), nearAt<layer>(r, at))) {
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

// Whether some transparent surface is display-referred, and whether nothing at all is, so that sharpOw holds radiance and
// the coverage of what has it.
static const uint DISPLAY_GLASS = 16u, SHARP_ONE = 32u;

// How many overlays the shutter has: with several, one for each step.
uint overlays() { return g.flags >> 16u; }
uint4 overlayOf(uint k, uint2 out, uint width) {
    const OverlayRef r = g.overlays[k];
    return r.pixels == nullptr ? uint4(0u) : overlayRecord(r.pixels, r.tiles, out, width);
}

// The first view's own pixel at each of its samples, as a frame of one step has it.
struct Samples { float4 ow[4]; float3 s[4]; };
Samples samplesOf(uint2 xy, bool glass) {
    const ViewRef r = g.views[0];
    const bool listed = glass && r.near1.Load(int3(xy, 0)).y != 0.0;
    Samples to;
    for (uint j = 0; j < 4u; ++j) {
        if (listed) {  // where the overlays are several, glass_pixel.slang stores each sample
            const int3 at = int3(2u * xy + uint2(j & 1u, j >> 1u), 0);
            to.ow[j] = r.sharpOw.Load(at);
            if ((g.flags & SHARP_ONE) != 0u) {
                to.s[j] = to.ow[j].xyz;
                to.ow[j].xyz = (1.0 - to.ow[j].w) * float3(g.tables[0], g.tables[1], g.tables[2]);
            } else to.s[j] = r.sharpS.Load(at).xyz;
        } else {
            const float4 c = loadMS(r.raster, int2(xy), int(j));
            to.ow[j] = c.w > 0.0 ? float4(0, 0, 0, 1) : float4(c.xyz, 0);
            to.s[j] = c.w > 0.0 ? c.xyz : float3(0);
        }
    }
    return to;
}
// What an overlay lets through of them, as compose_step.slang's contribution has it.
void under(Samples c, OverlayRec ov, out float4 ow, out float3 s) {
    const float4 q = sampleShares(ov);
    ow = float4(0);
    s = float3(0);
    for (uint j = 0; j < 4u; ++j) {
        ow += q[j] * c.ow[j];
        s += q[j] * c.s[j];
    }
}
// Where one overlay holds, a pixel's transparent surfaces are stored with what is behind them, as one.
void sharpListed(ViewRef r, uint2 xy, out float4 ow, out float3 s) {
    ow = r.sharpOw.Load(int3(xy, 0));
    if ((g.flags & SHARP_ONE) != 0u) {
        s = ow.xyz;
        ow.xyz = (1.0 - ow.w) * float3(g.tables[0], g.tables[1], g.tables[2]);
    } else s = r.sharpS.Load(int3(xy, 0)).xyz;
}
void sharp<let glass : bool>(uint2 xy, OverlayRec ov, out float4 ow, out float3 s) {
    const ViewRef r = g.views[0];
    const bool listed = glass && r.near1.Load(int3(xy, 0)).y != 0.0;
    if (listed && overlays() < 2u) sharpListed(r, xy, ow, s);
    else if (listed || oneLight() || ov.a > 0.0) under(samplesOf(xy, glass), ov, ow, s);
    else {
        ow = r.ow.Load(int3(xy, 0));
        s = r.s.Load(int3(xy, 0)).xyz;
    }
}

// The motions that a pixel's search in one view starts from.
struct Starts { Motions solid, glassy; float2 here, hereGlass; uint own, ownGlass; };
Starts startsOf<let kind : uint>(uint k, uint tile, uint2 xy) {
    const ViewRef r = g.views[k];
    const float2 at = float2(xy) + 0.5;
    const uint slot = slotOf(k, 0, 0, tile), slotGlass = slotOf(k, 1, 0, tile);
    Starts from;
    from.here = kind == PLAIN ? r.motion0.Load(int3(xy, 0)) : motionAt<0>(r, at);
    from.hereGlass = from.here;
    from.own = kind == PLAIN ? 1u : g.lists[slot].n & 0xffu;
    from.ownGlass = kind == GLASS || kind == AMONG_CARDS ? g.lists[slotGlass].n & 0xffu : 0u;
    if (kind != PLAIN) from.solid = motionsOf(slot, from.own);
    if ((kind == GLASS || kind == AMONG_CARDS) && (g.kinds[tile] & kSees) != 0u) { from.glassy = motionsOf(slotGlass, from.ownGlass); from.hereGlass = motionAt<1>(r, at); }
    return from;
}
// The transparent layer's light at a place, and what it takes of the light behind it.
struct Layer { float4 ow; float3 s; float through; };
Layer layerOf(float4 light, float4 display) {
    Layer to;
    to.ow = float4(display.xyz, light.w);
    to.s = light.xyz;
    to.through = 1.0 - ((g.flags & DISPLAY_GLASS) != 0u ? display.w : light.w);
    return to;
}
// What lies over a view's solid surfaces about a place.
//   Found: the transparent layer that was found there, over those no nearer than `near`.
//   Own: each pixel's own layer, where nothing was found there or nothing that can be read. It may be that something solid
//   hides the layer there, and beside that thing's edge it goes on. `near`: the nearness of what is seen at the pixel
//   itself, or more than any where the layer is known to be there.
//   Nothing: they are seen as they are.
enum Over { Nothing, Found, Own };
void lightUnder(ViewRef r, float2 at, Over over, Layer layer, float near, out float4 c, out float3 d) {
    const Cubic q = cubicAt(at);
    if (over == Over.Own)
        for (uint j = 0; j < 4u; ++j) near = max(near, r.near0.Load(texel(q, 5u + (j & 1u) + 4u * (j >> 1u))).x);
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
        if (covered) {
            a = layer.through * a + layer.ow;
            b = layer.through * b + layer.s;
        }
        add<true>(sum, q, j, a, b);
    }
    close<true>(sum, c, d);
}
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
// lightUnder's with the cards at `t`. A texel of the views is of up to two things, each among the cards at its own rank.
void lightAmong(uint v, uint2 xy, uint tile, float t, float2 at, Over over, Layer layer, float near, out float4 c, out float3 d) {
    const ViewRef r = g.views[v];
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
        glass = cardRankOf(all_, min(v, 1u), front);
        cards.ask(glass);  // first, for it has to have its place
    }
    for (uint j = 0; j < 16u; ++j) {
        const uint two = r.ranks.Load(texel(q, j));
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
        const uint two = r.ranks.Load(on), first = two & kRankMask, second = two >> kRankBits & kRankMask;
        float4 near4 = float4(0);
        float3 near3 = float3(0);
        float share = 0.0;
        if (first != second) {
            const float4 f = r.front.Load(on);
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
    const bool sees = (g.kinds[tile] & kSees) != 0u;  // else the view may have no such layer
    float2 sheet = float2(0);
    if (sees) sheet = r.near1.Load(int3(xy, 0));
    if (overlays() < 2u && sheet.y != 0.0) {
        float4 ow;
        float3 s;
        sharpListed(r, xy, ow, s);
        for (uint j = 0; j < 4u; ++j) to.ow[j] = ow, to.s[j] = s;
    } else to = samplesOf(xy, sees);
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

// A pixel's light at `t`, which is of view k's part of the shutter. False: both views hide it (never with `again`).
bool lightAt<let kind : uint, let again : bool>(uint k, uint tile, uint2 xy, float2 at, float t, inout Starts starts, inout bool moved, out float4 c, out float3 d) {
    const ViewRef r = g.views[k];
    c = float4(0);
    d = float3(0);
    if (kind == PLAIN) {
        moved = true;
        lightOf(r, at - past(r, t) * starts.here, c, d);
        return true;
    }
    uint from, fromGlass = k;
    const Hit hit = place<0, again>(k, tile, at, t, starts.own, starts.solid, starts.here, from);
    moved = moved || from != k || any(abs(hit.motion) > kStill);
    if (!again && from == 2u) return false;
    Hit on = {at, kNone, float2(0)};
    // csHiddenGlass and csOverGlass come to tiles that no transparent layer reaches too: those have the solid light alone.
    const bool sees = (kind == GLASS || kind == AMONG_CARDS) && (g.kinds[tile] & kSees) != 0u;
    if (sees) {
        on = place<1, again>(k, tile, at, t, starts.ownGlass, starts.glassy, starts.hereGlass, fromGlass);
        moved = moved || fromGlass != k || any(abs(on.motion) > kStill);
    }
    // A turn for each view, since a texture's handle has to be the same for every thread that uses it. In a loop, and not
    // a branch for each, the reads are compiled once: they are most of what these kernels take to compile.
    Over over = Over.Nothing;
    Layer layer = {float4(0), float3(0), 1.0};
    float near = on.near;
    if (sees && near != kNone) {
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
        if (kind == AMONG_CARDS) lightAmong(v, xy, tile, t, hit.at, over, layer, near, c, d);
        else if (kind == GLASS) lightUnder(g.views[v], hit.at, over, layer, near, c, d);
        else lightOf(g.views[v], hit.at, c, d);
    }
    return true;
}
uint instants(uint k, uint tile) { return g.kinds[tile] >> (8u * k) & 0xffu; }
// Among cards as many as those want too.
uint instants<let kind : uint>(uint k, uint tile) {
    const uint n = instants(k, tile);
    return kind == AMONG_CARDS ? max(n, (CardWord(cardsOf()->tiles[tile]).moments() + 1u) / 2u) : n;
}
bool cardsMove(uint tile) { const CardWord word = CardWord(cardsOf()->tiles[tile]); return word.word != 0u && !word.still(); }

void shade<let kind : uint, let again : bool>(uint tile, uint2 xy) {
    const uint2 out = xy - g.p->margin, extent = g.p->size - 2u * g.p->margin;
    if (any(xy < g.p->margin) || any(out >= extent)) return;
    uint4 raw = uint4(0u);
    if (overlays() > 1u) {
        raw = overlayOf(0u, out, extent.x);
        bool varies = false;
        for (uint k = 1; k < overlays(); ++k) varies = varies || any(overlayOf(k, out, extent.x) != raw);
        if (varies) {
            if (!again) list(g.varied, xy);
            else if (kind != AMONG_CARDS) shadeOver<kind, true>(tile, xy);  // for those csHiddenOverCards
            return;
        }
    } else if (g.overlay != nullptr) raw = overlayRecord(g.overlay, (uint4*)g.over, out, extent.x);
    const OverlayRec ov = unpackOverlay(raw);
    if (ov.a == 1.0) {  // nothing of the views is seen
        g.picture[out] = float4(srgbDecode(ov.o), 1);
        return;
    }
    const float2 at = float2(xy) + 0.5;
    float4 ow = float4(0);
    float3 s = float3(0);
    const bool over = kind != AMONG_CARDS && (g.kinds[tile] & kOverCards) != 0u;
    if (kind == COVERED) {
        g.picture[out] = float4(closeRun(float4(CardsOver(out).light(), 0), float4(s, 1), ov), 1);
        return;
    }
    bool moved = kind == AMONG_CARDS && cardsMove(tile);
    if (kind != STILL && (kind == AMONG_CARDS || (g.kinds[tile] & 0xffffu) != 0u)) {
        CardsOver cards;
        if (over) cards = CardsOver(out);
        bool hidden = false;
        for (uint k = 0; k < g.p->views; ++k) {
            const ViewRef r = g.views[k];
            const float share = r.time.z - r.time.y;
            const uint n = max(instants<kind>(k, tile), 1u);
            Starts starts = startsOf<kind>(k, tile, xy);
            float4 a = float4(0);
            float3 b = float3(0);
            for (uint i = 0; i < n; ++i) {
                float4 c;
                float3 d;
                if (!lightAt<kind, again>(k, tile, xy, at, r.time.y + share * (float(i) + 0.5) / float(n), starts, moved, c, d)) hidden = true;
                if (over) {
                    if (kind != GLASS) apart(c, d);
                    const float through = cards.through(r.time.y + share * float(i) / float(n), r.time.y + share * float(i + 1u) / float(n));
                    c *= through, d *= through;
                }
                a += c;
                b += d;
            }
            ow += share / float(n) * a;
            s += share / float(n) * b;
        }
        if (!again && hidden) {
            hide(xy);
            return;
        }
    }
    // Over the shutter's mean, which has no samples: at an overlay's edge they are kept apart only where nothing moved.
    if (!moved) {
        if (kind == AMONG_CARDS) under(samplesAmong(xy, tile), ov, ow, s);
        else sharp<kind == GLASS>(xy, ov, ow, s);
        if (over) {
            const float through = CardsOver(out).mean();
            ow *= through, s *= through;
        }
    } else if (kind != GLASS && kind != AMONG_CARDS && !over) apart(ow, s);
    if (over) ow.xyz += CardsOver(out).light();
    g.picture[out] = float4(closeRun(ow, float4(s, 1), ov), 1);
}
// The same where the overlay is another one at another step: the light of a step's part of the shutter under that step's
// own, and steps in a row that have the same one as one run, as a frame of plain steps has them (compose_common.slang).
void shadeOver<let kind : uint, let again : bool>(uint tile, uint2 xy) {
    const uint2 out = xy - g.p->margin;
    const uint width = g.p->size.x - 2u * g.p->margin, steps = overlays(), half = steps / 2u;
    const float2 at = float2(xy) + 0.5;
    float4 ow[kOverlays];
    float3 s[kOverlays];
    bool hidden = false, moved = kind == AMONG_CARDS && cardsMove(tile);
    if ((g.kinds[tile] & 0xffffu) != 0u || moved)
        for (uint k = 0; k < 2u; ++k) {
            const uint n = max((instants<kind>(k, tile) + half - 1u) / half, 1u);
            Starts starts = startsOf<kind>(k, tile, xy);
            for (uint j = k * half; j < (k + 1u) * half; ++j) {
                float4 a = float4(0);
                float3 b = float3(0);
                for (uint i = 0; i < n; ++i) {
                    float4 c;
                    float3 d;
                    if (!lightAt<kind, again>(k, tile, xy, at, (float(j) + (float(i) + 0.5) / float(n)) / float(steps), starts, moved, c, d)) hidden = true;
                    a += c;
                    b += d;
                }
                ow[j] = a / float(n);
                s[j] = b / float(n);
                if (kind != GLASS && kind != AMONG_CARDS) apart(ow[j], s[j]);
            }
        }
    if (!again && hidden) {
        hide(xy);
        return;
    }
    Samples still;
    if (!moved) {
        if (kind == AMONG_CARDS) still = samplesAmong(xy, tile);
        else still = samplesOf(xy, kind == GLASS);
    }
    float3 sum = float3(0), light = float3(0);
    float4 behind = float4(0);
    uint4 raw = overlayOf(0u, out, width);
    uint run = 0u;
    for (uint j = 0; j < steps; ++j) {
        const OverlayRec ov = unpackOverlay(raw);
        if (!moved) under(still, ov, ow[j], s[j]);
        behind += ow[j];
        light += s[j];
        ++run;
        const uint4 next = j + 1u < steps ? overlayOf(j + 1u, out, width) : uint4(0u);
        if (j + 1u < steps && all(next == raw)) continue;
        sum += float(run) * closeRun(behind, float4(light, float(run)), ov);
        behind = float4(0);
        light = float3(0);
        run = 0u;
        raw = next;
    }
    g.picture[out] = float4(sum / float(steps), 1);
}
void shadeTile<let kind : uint>(uint3 gid, uint3 lid) {
    const uint tile = g.queue[kQueueHead + kind * tileCount() + gid.x];
    shade<kind, false>(tile, uint2(tile % g.p->tiles.x, tile / g.p->tiles.x) * kTile + lid.xy);
}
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
void csCovered(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { shadeTile<COVERED>(gid, lid); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csAmong(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { shadeTile<AMONG_CARDS>(gid, lid); }
void shadeListed<let kind : uint, let again : bool>(uint* from, uint i) {
    if (i >= from[3]) return;
    const uint2 xy = uint2(from[kHiddenHead + i] & 0xffffu, from[kHiddenHead + i] >> 16u);
    const uint tile = xy.y / kTile * g.p->tiles.x + xy.x / kTile;
    if (again) shade<kind, true>(tile, xy);
    else shadeOver<kind, false>(tile, xy);
}
[shader("compute")]
[numthreads(256, 1, 1)]
void csHidden(uint3 id : SV_DispatchThreadID) { shadeListed<GENERAL, true>(g.counts, id.x); }
[shader("compute")]
[numthreads(256, 1, 1)]
void csHiddenGlass(uint3 id : SV_DispatchThreadID) { shadeListed<GLASS, true>(g.counts, id.x); }
[shader("compute")]
[numthreads(256, 1, 1)]
void csOver(uint3 id : SV_DispatchThreadID) { shadeListed<GENERAL, false>(g.varied, id.x); }
[shader("compute")]
[numthreads(256, 1, 1)]
void csOverGlass(uint3 id : SV_DispatchThreadID) { shadeListed<GLASS, false>(g.varied, id.x); }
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
