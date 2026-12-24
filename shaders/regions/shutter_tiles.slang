// The tiles of a blurred frame, sorted before anything of it is looked up (cpp/render/view3d/src/tile_step.h): which motions
// reach each, whether the first view is enough for it, which tiles of the second are wanted, and what each is drawn by.
//
//   csSweep   gives the distinct motions of a tile's own pixels, which view3d/motion.slang listed, to the tiles they reach
//   csClear, csAgain   for the tiles that more reach than fit: all of them once more, into a table where the longest wins a
//             place, then the later tile, so that what is kept does not depend on the order in which they arrive
//   csLists   the distinct ones of those a tile was given
//   csNeed    before the second view is drawn: which tiles the first one is enough for through the whole shutter, since nothing
//             there moves or all of it moves alike, and which tiles of the second view the others will read
//   csKinds   each tile's word (tile_class.slang), and the tiles by what draws them
//   csFile    the same lists from the words alone, for a node that lays another overlay over given views
//
// The first five are asked for each view by itself; without a second one csNeed opens nothing and csKinds asks one.
#include "shutter_push.slang"
#include "tile_class.slang"
#include "overlay_record.slang"
#include "../common/palladion/tile_list.slang"

static const uint kGiven = 64u;
static const float kStill = 0.02;  // px
struct TilePush {
    Params* p;
    List* own;      // [layer][view][tile]
    List* lists;    // [layer][view][near, far][tile]
    uint* counts;   // the same
    uint* given;    // the same with kGiven each
    uint* over;     // csClear's and csAgain's arguments, of one view: no groups while every tile's motions fit
    uint* kinds;    // [tile]
    uint* second;   // the tiles of the second view that are wanted: a draw's four words, a dispatch's, the tiles (x | y << 16); null: there is none
    uint* queue;    // tile_list.slang's
    OverlayRef* overlays;  // `moments` of them; null: not known yet, and a tile is listed as one that has something
    uint moments;
    uint which;     // layer * 2 + view
};
[[vk::push_constant]] ConstantBuffer<TilePush> g;

uint tileCount() { return g.p->tiles.x * g.p->tiles.y; }
uint slotOf(uint view, uint layer, uint whole, uint tile) { return ((layer * 2u + view) * 2u + whole) * tileCount() + tile; }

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
    const float4 time = g.p->time[view];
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

// One thread a list: most lists are given one motion or none, and few have many, so a group of threads for each would mostly
// wait. What it takes: the longest, then each time the one farthest from those taken; of equal ones the largest code, so the
// order in which they arrived does not matter (distinct.slang's rule).
uint givenTo(uint slot, uint i, uint n) {  // ~0u: none (no two halves are that)
    const uint at = g.given[slot * kGiven + i];
    if (n <= g.p->fits) return at;
    if (at == 0u) return ~0u;
    const uint from = (at - 1u) & 0xfffffu;
    return g.own[g.which * tileCount() + from / kMost].v[from % kMost];
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csLists(uint3 id : SV_DispatchThreadID) {
    const uint tile = id.x % tileCount(), whole = id.x / tileCount();
    if (whole > 1u) return;
    const uint slot = slotOf(g.which % 2u, g.which / 2u, whole, tile), n = g.counts[slot];
    // The second view's lists are asked only where that is read.
    const bool asked = g.which % 2u == 0u || (g.kinds[tile] & (kOne | kHeld)) == 0u;
    if (n < 2u || !asked) {
        const uint only = g.given[slot * kGiven];
        g.lists[slot].n = asked ? n : 0u;
        g.lists[slot].longest = asked && n != 0u ? length(unpacked(only)) : 0.0;
        g.lists[slot].v[0] = only;
        return;
    }
    const uint count = n > g.p->fits ? kGiven : n;
    uint taken[kMost], have = 0u;
    for (; have < g.p->most; ++have) {
        float best = -1.0;
        uint code = 0u;
        for (uint i = 0; i < count; ++i) {
            const uint one = givenTo(slot, i, n);
            if (one == ~0u) continue;
            const float2 v = unpacked(one);
            float value = have == 0u ? length(v) : 1e30;
            for (uint k = 0; k < have; ++k) value = min(value, between(v, unpacked(taken[k])));
            if (value > best || (value == best && one > code)) best = value, code = one;
        }
        if (have == 0u) g.lists[slot].longest = best;
        else if (best <= g.p->tolerance) break;
        taken[have] = code;
        g.lists[slot].v[have] = code;
    }
    g.lists[slot].n = have;
}

// ---------------------------------------------------------------- the kinds of tile
// Whether every surface that a tile's reads can meet has the one motion it lists. A tile that a moving object fills lists
// that alone, since a neighbour that stands still never reaches it, and yet its reads run past the object.
bool alike(uint view, uint layer, uint tile) {
    const List near = g.lists[slotOf(view, layer, 0, tile)];
    if (near.n != 1u) return false;
    const float4 time = g.p->time[view];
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

// ---------------------------------------------------------------- where the first view is enough
// (As a tile that lists one motion mostly is in both: g.p->tolerance is of half the shutter, and enoughIn's of all of it.)
struct Met { float2 low, high; float most; bool out; };
// How far a surface with the motion `v` of a view, at `time` as Params has it, goes from there: the tiles that show it at some
// time are visited, those within `more` px as well.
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
    [mutating] void at(uint2 tile) {
        const uint t = tile.y * g.p->tiles.x + tile.x;
        uint had = g.kinds[t], n;
        if ((had & kSecond) != 0u) return;
        InterlockedOr(g.kinds[t], kSecond, had);
        if ((had & kSecond) != 0u) return;
        InterlockedAdd(g.second[1], 1u, n);
        InterlockedAdd(g.second[4], 1u);
        g.second[8u + n] = tile.x | tile.y << 16u;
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
    if (tile == 0u && g.second != nullptr) {  // the rest of the list's head is zero
        g.second[0] = 6u;
        g.second[5] = 1u;
        g.second[6] = 1u;
    }
    if (tile >= tileCount() || !ofPicture(tile)) return;
    const uint layers = (g.kinds[tile] & kSees) != 0u ? 2u : 1u;
    const float3 time = g.p->time[0].xyz;  // the second view stands as far from the shutter's end as this one from its start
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
    const uint enough = enoughIn(2.0 * meet.met.most, 2.0 * distance(meet.met.low, meet.met.high), meet.met.out);
    if (enough != 0u) InterlockedOr(g.kinds[tile], enough);
    else if (g.second != nullptr) {
        Opening open;
        for (uint layer = 0; layer < layers; ++layer) {
            const List all = g.lists[slotOf(0, layer, 1, tile)];
            for (uint m = 0; m < min(all.n & 0xffu, kMost); ++m) along(1.0 - time.xzy, tile, unpacked(all.v[m]), g.p->tolerance + 2.0, open);
        }
    }
}

// ---------------------------------------------------------------- what draws each
// Whether no overlay has anything in a tile at any moment.
bool bareAt(uint tile) {
    if (g.overlays == nullptr) return false;
    const uint2 out = uint2(tile % g.p->tiles.x, tile / g.p->tiles.x) * kTile - g.p->margin;
    for (uint k = 0; k < g.moments; ++k) {
        const OverlayRef r = g.overlays[k];
        if (r.pixels != nullptr && (r.tiles == nullptr || any(overlayTile(r.tiles, out, g.p->size.x - 2u * g.p->margin) != 0u))) return false;
    }
    return true;
}
void file(uint tile, uint kind) {
    fileTile(g.queue, listOf(kind, bareAt(tile)), kTileLists, tileCount(), uint2(tile % g.p->tiles.x, tile / g.p->tiles.x));
}
void open(uint tile) {
    if (tile == 0u)
        for (uint k = 0; k < kTileLists; ++k) openTileList(g.queue, k, kTileLists, tileCount());
}
// The instants lie `apart` px from each other, and closer where they are few, down to a px of a 1080p picture.
uint instantsOver(float way, uint least) { return max(uint(ceil(way / g.p->apart)), min(uint(ceil(way / g.p->close)), least)); }
[shader("compute")]
[numthreads(64, 1, 1)]
void csKinds(uint3 id : SV_DispatchThreadID) {
    const uint tile = id.x;
    open(tile);
    if (tile >= tileCount() || !ofPicture(tile)) return;
    uint word = g.kinds[tile] & (kSees | kOne | kHeld | kSecond);
    const bool sees = (word & kSees) != 0u;
    bool still = false, alone = false;
    if ((word & kOne) != 0u) {
        float longest = g.lists[slotOf(0, 0, 1, tile)].longest;
        if (sees) longest = max(longest, g.lists[slotOf(0, 1, 1, tile)].longest);
        word |= clamp(instantsOver(2.0 * longest, 2u * g.p->least), 1u, 255u) | 3u << 16u;
    } else if ((word & kHeld) == 0u) {
        float longest[2] = {0.0, 0.0};
        for (uint k = 0; k < g.p->views; ++k) {
            longest[k] = g.lists[slotOf(k, 0, 0, tile)].longest;
            if (sees) longest[k] = max(longest[k], g.lists[slotOf(k, 1, 0, tile)].longest);
        }
        // Where nothing moves the picture is the first view's, so that a held shot stays as it is when something elsewhere
        // begins to move.
        still = max(longest[0], longest[1]) < kStill;
        alone = !sees;
        const int2 lo = int2(tile % g.p->tiles.x, tile / g.p->tiles.x) * int(kTile), hi = lo + int(kTile);
        for (uint k = 0; k < g.p->views && !still; ++k) {
            if (alike(k, 0, tile)) word |= 1u << (16u + 2u * k);
            else alone = false;
            if (sees && alike(k, 1, tile)) word |= 2u << (16u + 2u * k);
            const float4 time = g.p->time[k];
            const float reach = longest[k] * max(time.x - time.y, time.z - time.x) / (time.z - time.y) + 1.0;
            if (any(float2(lo) < reach) || any(float2(hi) + reach > float2(g.p->size))) alone = false;
            word |= clamp(instantsOver(longest[k], g.p->least), 1u, 255u) << (8u * k);
        }
    }
    const uint kind = kindOf(word, still, alone);
    g.kinds[tile] = word | kind << kKindAt;
    file(tile, kind);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csFile(uint3 id : SV_DispatchThreadID) {
    open(id.x);
    if (id.x < tileCount() && ofPicture(id.x)) file(id.x, kindIn(g.kinds[id.x]));
}
