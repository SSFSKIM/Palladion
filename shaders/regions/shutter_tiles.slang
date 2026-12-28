// The tiles of a blurred frame, sorted before anything of it is looked up (cpp/render/view3d/src/tile_sort.h): which motions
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
//
// POSED: one view in the middle of the shutter (view3d/poses.slang). A list is then of the things that a tile shows or that come to
// it (things.slang), the nearest first, each with a depth from which it is searched, and there is one for each tile and layer.
import palladion.gpu.push;
#include "shutter_push.slang"
#ifdef POSED
#include "things.slang"
typealias TileList = Things;
#else
typealias TileList = List;
#endif
#include "tile_class.slang"
#include "overlay_record.slang"
#include "../common/palladion/tile_list.slang"

static const uint kGiven = 64u;
static const float kStill = 0.02;  // px
// Each kernel has a block of its own that names what it reads and nothing else: the node fills it from what the pass names
// among its uses, and a buffer that was forgotten can't come here as a null address, which hangs the device.
struct SweepPush {
    Params* p;
    TileList* own;    // [layer][view][tile]
    uint* counts; // [layer][view][near, far][tile]
    uint* given;  // the same with kGiven each
    uint* over;   // csClear's and csAgain's arguments, of one view: no groups while every tile's motions fit
    uint* kinds;  // [tile]
    uint which;   // layer * 2 + view
#ifdef POSED
    uint pad;
    Posed* posed;
#endif
};
struct ClearPush { Params* p; uint* counts; uint* given; uint which; };
struct AgainPush {
    Params* p;
    TileList* own;
    uint* counts;
    uint* given;
    uint which;
#ifdef POSED
    uint pad;
    Posed* posed;
#endif
};
struct ListsPush {
    Params* p;
    TileList* own;
    TileList* lists;  // as counts
    uint* counts;
    uint* given;
    uint* kinds;
    uint which;
#ifdef POSED
    uint pad;
    Posed* posed;
#endif
};
struct NeedPush {
    Params* p;
    TileList* own;
    TileList* lists;
    uint* kinds;
    [MayBeNull] uint* second;    // the tiles of the second view that are wanted: a draw's four words, a dispatch's, the tiles (x | y << 16); null: there is none
    [MayBeNull] uint* finished;  // the tiles that ALONG_GLASS ones read, tile_list.slang's with one class; null: nobody asks
};
struct KindsPush {
    Params* p;
    TileList* own;
    TileList* lists;
    uint* kinds;
    [MayBeNull] uint* queue;  // tile_list.slang's; null: another node lists them
    [MayBeNull] OverlayRef* overlays;  // `moments` of them; null: not known yet, and a tile is listed as one that has something
    [MayBeNull] uint* cards;  // each tile's word of the cards that are read as pictures (view3d/moment_cards.slang's CardWord); null: there are none
    uint moments;
};
// `cards`: as KindsPush's, of tiles whose kinds were decided without them; `to` has the words with them, where they are kept.
// `air`: the picture's tiles' words (view3d/air_knots.slang), in a frame with something in its air.
struct FilePush { Params* p; uint* kinds; uint* queue; [MayBeNull] OverlayRef* overlays; [MayBeNull] uint* cards; [MayBeNull] uint* to; [MayBeNull] uint* air; uint moments; };
[[vk::push_constant]] ConstantBuffer<SweepPush> forSweep;
[[vk::push_constant]] ConstantBuffer<ClearPush> forClear;
[[vk::push_constant]] ConstantBuffer<AgainPush> forAgain;
[[vk::push_constant]] ConstantBuffer<ListsPush> forLists;
[[vk::push_constant]] ConstantBuffer<NeedPush> forNeed;
[[vk::push_constant]] ConstantBuffer<KindsPush> forKinds;
[[vk::push_constant]] ConstantBuffer<FilePush> forFile;

uint countOf(Params* p) { return p->tiles.x * p->tiles.y; }
#ifdef POSED
uint slotOf(Params* p, uint view, uint layer, uint whole, uint tile) { return layer * countOf(p) + tile; }
#else
uint slotOf(Params* p, uint view, uint layer, uint whole, uint tile) { return ((layer * 2u + view) * 2u + whole) * countOf(p) + tile; }
#endif

// Motions that count as one mostly share a place.
uint placeOf(Params* p, uint v) {
    const int2 cell = int2(floor(unpacked(v) / max(p->tolerance, 0.25)));
    const uint h = uint(cell.x) * 0x9e3779b1u ^ uint(cell.y) * 0x85ebca77u;
    return (h ^ h >> 15u) % kGiven;
}
// Its length in px, then its place in its tile's list: 2^20 hold an 8K picture's tiles, kMost each. Never zero.
uint keyOf(uint v, uint tile, uint m) { return (min(uint(length(unpacked(v))), 4094u) << 20u | tile * kMost + m) + 1u; }
#ifdef POSED
// What a tile shows of a thing, as a square that goes with it: from place to place of its poses, straight between two. The
// tiles it touches there, each once as long as it stays about them.
interface IGive { void give(uint slot, uint to, Things own, uint m); }
void sweep<G : IGive>(Params* p, Things* owns, Posed* posed, uint which, uint tile, G to) {
    const int2 tiles = int2(p->tiles);
    const uint layer = which / 2u;
    const Things own = owns[which * countOf(p) + tile];
    const float2 at = float2(tile % p->tiles.x, tile / p->tiles.x), middle = (at + 0.5) * float(kTile);
    PoseRows* rows = rowsOf(posed);
    for (uint m = 0; m < min(own.n & 0xffu, kMost); ++m) {
        const uint set = own.set[m], poses = bends(set) ? 5u : max(posesIn(set), 1u);
        const float slack = goesStraight(set) ? 0.0 : 0.25;  // a square that turns, or bends
        const float2 from = unpacked(asuint(own.z[m]));      // of what bends its way from the opening is where its depth would be (motion.slang)
        float2 last = float2(0.0);
        int2 hadLow = int2(0), hadHigh = int2(-1);
        for (uint k = 0; k < poses; ++k) {
            float2 next = float2(0.0);
            if (bends(set)) next = onWay(from, from + unpacked(own.v[m]), 0.5 * float(k) - 1.0);
            else if (poses > 1u) next = goes(rows[(set & 0xffffffu) + k], middle, own.z[m]).xy - middle;
            next = clamp(next, -8192.0, 8192.0) / float(kTile);
            const float2 d = next - last;
            const int steps = k == 0u ? 0 : 1 + int(min(max(abs(d.x), abs(d.y)), 500.0));
            for (int i = k == 0u ? 0 : 1; i <= steps; ++i) {
                const float2 on = at + (k == 0u ? next : last + d * float(i) / float(steps));
                const int2 lo = int2(floor(on + 0.01 - slack)), hi = int2(floor(on + 0.99 + slack));
                for (int y = max(lo.y, 0); y <= min(hi.y, tiles.y - 1); ++y)
                    for (int x = max(lo.x, 0); x <= min(hi.x, tiles.x - 1); ++x) {
                        if (all(int2(x, y) >= hadLow) && all(int2(x, y) <= hadHigh)) continue;
                        const uint u = uint(y * tiles.x + x);
                        to.give(slotOf(p, 0u, layer, 0u, u), u, own, m);
                    }
                hadLow = lo;
                hadHigh = hi;
            }
            last = next;
        }
    }
}
uint keyOf(Things own, uint tile, uint m) { return (min(uint(own.way[m]), 4094u) << 20u | tile * kMost + m) + 1u; }
uint placeOf(Params* p, Things own, uint m) { return (placeOf(p, own.v[m]) ^ own.set[m] * 0x9e3779b1u >> 20u) % kGiven; }
struct Given : IGive {
    void give(uint slot, uint to, Things own, uint m) {
        uint place;
        InterlockedAdd(forSweep.counts[slot], 1u, place);
        if (place < forSweep.p->fits) forSweep.given[slot * kGiven + place] = keyOf(own, tile, m);
        else InterlockedMax(forSweep.over[0], (countOf(forSweep.p) + 63u) / 64u);
        if ((own.n >> 31u) != 0u) InterlockedOr(forSweep.kinds[to], kSees);
    }
    uint tile;
};
struct GivenAgain : IGive {
    uint tile;
    void give(uint slot, uint to, Things own, uint m) {
        if (forAgain.counts[slot] > forAgain.p->fits) InterlockedMax(forAgain.given[slot * kGiven + placeOf(forAgain.p, own, m)], keyOf(own, tile, m));
    }
};
void sweepAll(uint tile) { Given to; to.tile = tile; sweep(forSweep.p, forSweep.own, forSweep.posed, forSweep.which, tile, to); }
void sweepAgain(uint tile) { GivenAgain to; to.tile = tile; sweep(forAgain.p, forAgain.own, forAgain.posed, forAgain.which, tile, to); }
#else
// Each motion that a tile's own pixels have (`own`, of the view and layer `which`), where it goes: `slot` is of the lists.
interface IGive { void give(uint slot, uint to, bool whole, List own, uint m); }
void sweep<G : IGive>(Params* p, List* owns, uint which, uint tile, G to) {
    const uint2 tiles = p->tiles;
    const uint view = which % 2u, layer = which / 2u;
    const float4 time = p->time[view];
    const List own = owns[which * countOf(p) + tile];
    const float2 at = float2(tile % tiles.x, tile / tiles.x);
    for (uint whole = 0; whole < 2u; ++whole) {
        const float f0 = ((whole != 0u ? 0.0 : time.y) - time.x) / (time.z - time.y);
        const float f1 = ((whole != 0u ? 1.0 : time.z) - time.x) / (time.z - time.y);
        for (uint m = 0; m < min(own.n & 0xffu, kMost); ++m) {
            const float2 d = unpacked(own.v[m]) / float(kTile);
            const int steps = 1 + int(min((f1 - f0) * max(abs(d.x), abs(d.y)), 500.0));
            int last = -1;
            for (int i = 0; i <= steps; ++i) {
                const float2 on = at + d * (f0 + (f1 - f0) * float(i) / float(steps));
                const int2 lo = int2(floor(on + 0.01)), hi = int2(floor(on + 0.99));
                for (int y = lo.y; y <= hi.y; ++y)
                    for (int x = lo.x; x <= hi.x; ++x) {
                        const int u = y * int(tiles.x) + x;
                        if (any(int2(x, y) < 0) || any(int2(x, y) >= int2(tiles)) || u == last) continue;
                        last = u;
                        to.give(slotOf(p, view, layer, whole, uint(u)), uint(u), whole != 0u, own, m);
                    }
            }
        }
    }
}
struct Given : IGive {
    void give(uint slot, uint to, bool whole, List own, uint m) {
        uint place;
        InterlockedAdd(forSweep.counts[slot], 1u, place);
        if (place < forSweep.p->fits) forSweep.given[slot * kGiven + place] = own.v[m];
        else InterlockedMax(forSweep.over[0], (countOf(forSweep.p) + 63u) / 64u);
        // Whether the transparent layer reaches a tile at all is kept beside the shutter's list. Not by the second view where the
        // first is all that is read: what that one doesn't see there was not finished either (csNeed).
        if (whole && (own.n >> 31u) != 0u && (forSweep.kinds[to] & kOne) == 0u) InterlockedOr(forSweep.kinds[to], kSees);
    }
};
struct GivenAgain : IGive {
    uint tile;
    void give(uint slot, uint to, bool whole, List own, uint m) {
        if (forAgain.counts[slot] > forAgain.p->fits)
            InterlockedMax(forAgain.given[slot * kGiven + placeOf(forAgain.p, own.v[m])], keyOf(own.v[m], tile, m));
    }
};

void sweepAll(uint tile) { Given to; sweep(forSweep.p, forSweep.own, forSweep.which, tile, to); }
void sweepAgain(uint tile) { GivenAgain to = {tile}; sweep(forAgain.p, forAgain.own, forAgain.which, tile, to); }
#endif

[shader("compute")]
[numthreads(64, 1, 1)]
void csSweep(uint3 id : SV_DispatchThreadID) {
    if (id.x == 0u) {
        forSweep.over[1] = 1u;
        forSweep.over[2] = 1u;
    }
    if (id.x < countOf(forSweep.p)) sweepAll(id.x);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csAgain(uint3 id : SV_DispatchThreadID) {
    if (id.x < countOf(forAgain.p)) sweepAgain(id.x);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csClear(uint3 id : SV_DispatchThreadID) {
    if (id.x >= countOf(forClear.p)) return;
    for (uint whole = 0; whole < 2u; ++whole) {
        const uint slot = slotOf(forClear.p, forClear.which % 2u, forClear.which / 2u, whole, id.x);
        if (forClear.counts[slot] > forClear.p->fits)
            for (uint i = 0; i < kGiven; ++i) forClear.given[slot * kGiven + i] = 0u;
    }
}

#ifdef POSED
// One thread a list. Of what it was given: the one that goes the longest way, then each time the one most unlike those taken;
// of equal ones the one from the last tile, so the order in which they arrived does not matter. Then the nearest first.
struct One { uint v, set; float z, near, way; bool curved, more; };
bool takeOne(uint slot, uint i, out One one, out uint key) {
    key = forLists.given[slot * kGiven + i];
    one = { 0u, 0u, 0.0, 0.0, 0.0, false, false };
    if (key == 0u) return false;
    const uint from = (key - 1u) & 0xfffffu, m = from % kMost;
    Things* own = forLists.own + forLists.which * countOf(forLists.p) + from / kMost;
    one = { own->v[m], own->set[m], own->z[m], own->near[m], own->way[m], (own->n & kCurved << m) != 0u, (own->n & kMore) != 0u };
    return true;
}
Leads leadsOf(PoseRows* rows, One a, float2 at) { return leadsOf(rows, a.set, a.z, unpacked(asuint(a.z)), unpacked(a.v), at); }
// The nearest that it comes at a place, the raster's depth; a hundredth more, for its other pixels.
float nearestAt(PoseRows* rows, One a, float2 at) {
    float near = a.near;
    if (posesIn(a.set) > 1u && !bends(a.set))
        for (uint e = 0; e < (goesStraight(a.set) ? 3u : 5u); e += goesStraight(a.set) ? 2u : 1u) {
            const PoseRows r = poseAt(rows, a.set, goesStraight(a.set) ? 0.5 * float(e) : 0.25 * float(e));
            const float2 from = comes(r, at, a.near);
            if (from.x != kNoPlace) near = max(near, goes(r, from, a.near).z);
        }
    return a.set == kNothing ? -1.0 : near * 1.01;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csLists(uint3 id : SV_DispatchThreadID) {
    const uint tile = id.x;
    if (tile >= countOf(forLists.p)) return;
    const uint slot = slotOf(forLists.p, 0u, forLists.which / 2u, 0u, tile), n = forLists.counts[slot], count = n > forLists.p->fits ? kGiven : n;
    const float2 middle = (float2(tile % forLists.p->tiles.x, tile / forLists.p->tiles.x) + 0.5) * float(kTile);
    PoseRows* rows = rowsOf(forLists.posed);
    One taken[kMost];
    float near[kMost], apart[kGiven], longest = 0.0;
    uint of[kGiven];
    uint have = 0u, more = 0u;
    const float alike = forLists.p->tolerance;
    while (true) {
        float best = -1.0;
        uint bestKey = 0u;
        One chosen = { 0u, 0u, 0.0, 0.0, 0.0, false, false };
        Leads last;
        if (have != 0u) last = leadsOf(rows, taken[have - 1u], middle);
        for (uint i = 0; i < count; ++i) {
            One one;
            uint key;
            if (!takeOne(slot, i, one, key)) continue;
            if (have == 0u) { apart[i] = 1e30; of[i] = 0u; if (one.more) more = kMore; }
            else if (n != 1u) {
                const float d = unlike(one.set, leadsOf(rows, one, middle), taken[have - 1u].set, last, alike);
                if (d < apart[i]) { apart[i] = d; of[i] = have - 1u; }
            } else apart[i] = 0.0;
            const float value = have == 0u ? one.way : apart[i];
            if (value > best || (value == best && (key & 0xfffffu) > (bestKey & 0xfffffu))) { best = value; bestKey = key; chosen = one; }
        }
        if (best < 0.0 || (have != 0u && best <= alike)) break;
        if (have == forLists.p->most) { more = kMore; break; }
        if (have == 0u) longest = best;
        taken[have] = chosen;
        near[have] = -2.0;
        ++have;
    }
    // How near each comes, of all that count as it.
    for (uint i = 0; i < count && have != 0u; ++i) {
        One one;
        uint key;
        if (takeOne(slot, i, one, key)) near[of[i]] = max(near[of[i]], nearestAt(rows, one, middle));
    }
    uint curved = 0u, placed = 0u;
    for (uint k = 0; k < have; ++k) {
        uint next = 0u;
        float nearest = -1e30;
        for (uint j = 0; j < have; ++j) if ((placed >> j & 1u) == 0u && near[j] > nearest) { nearest = near[j]; next = j; }
        placed |= 1u << next;
        Things* to = forLists.lists + slot;
        to->v[k] = taken[next].v;
        to->set[k] = taken[next].set;
        to->z[k] = taken[next].z;
        to->near[k] = nearest;
        to->way[k] = taken[next].way;
        if (taken[next].curved) curved |= kCurved << k;
    }
    if (have == 0u) forLists.lists[slot].v[0] = 0u;
    forLists.lists[slot].longest = longest;
    forLists.lists[slot].n = have | curved | more;
}
#else
// One thread a list: most lists are given one motion or none, and few have many, so a group of threads for each would mostly
// wait. What it takes: the longest, then each time the one farthest from those taken; of equal ones the largest code, so the
// order in which they arrived does not matter (distinct.slang's rule).
uint givenTo(uint slot, uint i, uint n) {  // ~0u: none (no two halves are that)
    const uint at = forLists.given[slot * kGiven + i];
    if (n <= forLists.p->fits) return at;
    if (at == 0u) return ~0u;
    const uint from = (at - 1u) & 0xfffffu;
    return forLists.own[forLists.which * countOf(forLists.p) + from / kMost].v[from % kMost];
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csLists(uint3 id : SV_DispatchThreadID) {
    const uint tile = id.x % countOf(forLists.p), whole = id.x / countOf(forLists.p);
    if (whole > 1u) return;
    const uint slot = slotOf(forLists.p, forLists.which % 2u, forLists.which / 2u, whole, tile), n = forLists.counts[slot];
    // The second view's lists are asked only where that is read.
    const bool asked = forLists.which % 2u == 0u || (forLists.kinds[tile] & (kOne | kHeld)) == 0u;
    if (n < 2u || !asked) {
        const uint only = forLists.given[slot * kGiven];
        forLists.lists[slot].n = asked ? n : 0u;
        forLists.lists[slot].longest = asked && n != 0u ? length(unpacked(only)) : 0.0;
        forLists.lists[slot].v[0] = only;
        return;
    }
    const uint count = n > forLists.p->fits ? kGiven : n;
    uint taken[kMost], have = 0u;
    for (; have < forLists.p->most; ++have) {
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
        if (have == 0u) forLists.lists[slot].longest = best;
        else if (best <= forLists.p->tolerance) break;
        taken[have] = code;
        forLists.lists[slot].v[have] = code;
    }
    forLists.lists[slot].n = have;
}
#endif

// ---------------------------------------------------------------- where the first view is enough
// (As a tile that lists one motion mostly is in both: Params' tolerance is of half the shutter, and enoughIn's of all of it.)
struct Met { float2 low, high; float most; bool out, changing; };
// How far a surface with the motion `v` of a view, at `time` as Params has it, goes from there: the tiles that show it at some
// time are visited, those within `more` px as well. With more than none of them no read along the way meets another tile:
// between two of the places at which this looks the way may cross a corner of one.
interface IVisit { [mutating] void at(uint2 tile); [mutating] void beyond(); }
void along<V : IVisit>(Params* p, float3 time, uint tile, float2 v, float more, inout V visit) {
    const uint2 tiles = p->tiles;
    const float2 at = float2(tile % tiles.x, tile / tiles.x), d = -v / float(kTile);
    const float f0 = -time.x / (time.z - time.y), f1 = (1.0 - time.x) / (time.z - time.y);
    const int steps = 1 + int(min((f1 - f0) * max(abs(d.x), abs(d.y)), 500.0));
    const float2 wide = more > 0.0 ? more / float(kTile) + 0.5 * (f1 - f0) / float(steps) * abs(d) : float2(0);
    for (int i = 0; i <= steps; ++i) {
        const float2 on = at + d * (f0 + (f1 - f0) * float(i) / float(steps));
        const int2 lo = int2(floor(on + 0.01 - wide)), hi = int2(floor(on + 0.99 + wide));
        if (any(lo < 0) || any(hi >= int2(tiles))) visit.beyond();
        const int2 a = max(lo, int2(0)), b = min(hi, int2(tiles) - 1);
        for (int y = a.y; y <= b.y; ++y)
            for (int x = a.x; x <= b.x; ++x) visit.at(uint2(x, y));
    }
}
struct Meeting : IVisit {
    Met met;
    uint layer;
#ifdef POSED
    // What doesn't go straight can't be read along one way.
    [mutating] void with(Things of, uint m) {
        if (of.set[m] == kNothing && (forNeed.p->flags & FOLLOWS) != 0u) return;
        if ((of.n & kCurved << m) != 0u) { met.out = true; met.most = max(met.most, 1e6); }
        with(of.v[m]);
    }
#endif
    [mutating] void with(uint code) {
        if (code == 0u && (forNeed.p->flags & FOLLOWS) != 0u) return;
        const float2 v = unpacked(code);
        met.low = min(met.low, v);
        met.high = max(met.high, v);
        met.most = max(met.most, length(v));
    }
    [mutating] void at(uint2 tile) {
        const TileList own = forNeed.own[layer * 2u * countOf(forNeed.p) + tile.y * forNeed.p->tiles.x + tile.x];
#ifdef POSED
        for (uint m = 0; m < min(own.n & 0xffu, kMost); ++m) with(own, m);
#else
        met.changing = met.changing || (own.n & kChanging) != 0u;
        for (uint m = 0; m < min(own.n & 0xffu, kMost); ++m) with(own.v[m]);
#endif
    }
    [mutating] void beyond() { met.out = true; }
};
struct Sheet : IVisit {  // POSED: whether the view shows something transparent there
    bool some;
    [mutating] void at(uint2 tile) { some = some || (forNeed.own[2u * countOf(forNeed.p) + tile.y * forNeed.p->tiles.x + tile.x].n >> 31u) != 0u; }
    [mutating] void beyond() {}
};
struct Opening : IVisit {  // POSED: of the layer behind the view's nearest surfaces
    [mutating] void at(uint2 tile) {
        const uint t = tile.y * forNeed.p->tiles.x + tile.x;
        uint had = forNeed.kinds[t], n;
        if ((had & kSecond) != 0u) return;
        InterlockedOr(forNeed.kinds[t], kSecond, had);
        if ((had & kSecond) != 0u) return;
        InterlockedAdd(forNeed.second[1], 1u, n);
        InterlockedAdd(forNeed.second[4], 1u);
        forNeed.second[8u + n] = tile.x | tile.y << 16u;
    }
    [mutating] void beyond() {}
};
struct Finishing : IVisit {
    [mutating] void at(uint2 tile) {
        const uint t = tile.y * forNeed.p->tiles.x + tile.x;
        uint had = forNeed.kinds[t];
        if ((had & kFinished) != 0u) return;
        InterlockedOr(forNeed.kinds[t], kFinished, had);
        if ((had & kFinished) == 0u) fileTile(forNeed.finished, 0u, 1u, countOf(forNeed.p), tile);
    }
    [mutating] void beyond() {}
};
bool ofPicture(Params* p, uint tile) {
    const int2 lo = int2(tile % p->tiles.x, tile / p->tiles.x) * int(kTile), margin = int2(p->margin);
    return all(lo + int(kTile) > margin) && all(lo < int2(p->size) - margin);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csNeed(uint3 id : SV_DispatchThreadID) {
    const uint tile = id.x;
    if (tile == 0u && forNeed.second != nullptr) {  // the rest of the list's head is zero
        forNeed.second[0] = 6u;
        forNeed.second[5] = 1u;
        forNeed.second[6] = 1u;
    }
    if (tile == 0u && forNeed.finished != nullptr) openTileList(forNeed.finished, 0u, 1u, countOf(forNeed.p));
    if (tile >= countOf(forNeed.p)) return;
    // A clear or off-screen pane leaves no motion from which to find its second footprint.
    // Open the swept region even in the margin, and keep its destinations from using one view.
    bool swept = false;
    if ((forNeed.p->flags & SWEPT) != 0u) {
        swept = (((uint*)(forNeed.p + 1))[tile >> 5u] & (1u << (tile & 31u))) != 0u;
        if (swept && forNeed.second != nullptr) {
            Opening open;
            open.at(uint2(tile % forNeed.p->tiles.x, tile / forNeed.p->tiles.x));
        }
    }
    if (!ofPicture(forNeed.p, tile)) return;
    const uint layers = (forNeed.kinds[tile] & kSees) != 0u ? 2u : 1u;
    const float3 time = forNeed.p->time[0].xyz;
    Meeting meet;
    meet.met = {float2(1e30), float2(-1e30), 0.0, false, swept};
    for (uint layer = 0; layer < layers; ++layer) {
        meet.layer = layer;
        const TileList all = forNeed.lists[slotOf(forNeed.p, 0, layer, 1, tile)];
        for (uint m = 0; m < min(all.n & 0xffu, kMost); ++m) {
#ifdef POSED
            meet.with(all, m);
            if (meet.met.out) break;  // no way to look along
#else
            meet.with(all.v[m]);
#endif
            along(forNeed.p, time, tile, unpacked(all.v[m]), 0.0, meet);
        }
    }
    const float whole = 1.0 / (time.z - time.y);  // a view's motions are over its own part of the shutter
    if (meet.met.changing && (forNeed.p->flags & TIMED_PAINT) != 0u) InterlockedOr(forNeed.kinds[tile], kChanging);
    const uint enough = enoughIn(whole * meet.met.most, whole * distance(meet.met.low, meet.met.high), meet.met.out, meet.met.changing, forNeed.p->unit);
    if (enough != 0u) {
        InterlockedOr(forNeed.kinds[tile], enough);
        if (enough == kHeld || layers < 2u || forNeed.finished == nullptr) return;
        // Past the way: a read's filter, what kAlike allows between the motions, and how far one that the lists take for
        // another goes from it by the shutter's end.
        const float past = 2.0 + kAlike * forNeed.p->unit + forNeed.p->tolerance * whole * max(time.x, 1.0 - time.x);
        Finishing finish;
        for (uint layer = 0; layer < layers; ++layer) {
            const TileList all = forNeed.lists[slotOf(forNeed.p, 0, layer, 1, tile)];
            for (uint m = 0; m < min(all.n & 0xffu, kMost); ++m) along(forNeed.p, time, tile, unpacked(all.v[m]), past, finish);
        }
    }
#ifdef POSED
    // A solid thing may hide a pane in all of a tile, and leave it free at another moment: what then comes to be seen there is read
    // from places of the view that have the pane.
    if ((enough & (kOne | kHeld)) == 0u && layers == 1u && (forNeed.p->flags & LAYERED) != 0u) {
        Sheet sheet = { false };
        const Things all = forNeed.lists[slotOf(forNeed.p, 0, 0, 1, tile)];
        for (uint m = 0; m < min(all.n & 0xffu, kMost) && !sheet.some; ++m) along(forNeed.p, time, tile, unpacked(all.v[m]), (all.n & kCurved << m) != 0u ? 8.0 : 2.0, sheet);
        if (sheet.some) InterlockedOr(forNeed.kinds[tile], kSees);
    }
    // Past an edge in a tile where things pass each other shows what the view has behind its nearest surfaces, at any place of
    // the view that some moment may read.
    if ((enough & (kOne | kHeld)) == 0u && forNeed.second != nullptr) {
        Opening open;
        for (uint layer = 0; layer < layers; ++layer) {
            const Things all = forNeed.lists[slotOf(forNeed.p, 0, layer, 1, tile)];
            for (uint m = 0; m < min(all.n & 0xffu, kMost); ++m) along(forNeed.p, time, tile, unpacked(all.v[m]), (all.n & kCurved << m) != 0u ? 8.0 : 2.0, open);
        }
    }
#else
    else if (forNeed.second != nullptr) {  // which stands as far from the shutter's end as this one from its start
        Opening open;
        for (uint layer = 0; layer < layers; ++layer) {
            const List all = forNeed.lists[slotOf(forNeed.p, 0, layer, 1, tile)];
            for (uint m = 0; m < min(all.n & 0xffu, kMost); ++m) along(forNeed.p, 1.0 - time.xzy, tile, unpacked(all.v[m]), forNeed.p->tolerance + 2.0, open);
        }
    }
#endif
}

// ---------------------------------------------------------------- the kinds of tile
#ifndef POSED
// Whether every surface that a tile's reads can meet has the one motion it lists. A tile that a moving object fills lists
// that alone, since a neighbour that stands still never reaches it, and yet its reads run past the object.
bool alike(uint view, uint layer, uint tile) {  // csKinds'
    const List near = forKinds.lists[slotOf(forKinds.p, view, layer, 0, tile)];
    if (near.n != 1u) return false;
    const float4 time = forKinds.p->time[view];
    const float2 v = unpacked(near.v[0]);
    const uint2 tiles = forKinds.p->tiles;
    const float2 at = float2(tile % tiles.x, tile / tiles.x), d = -v / float(kTile);
    const float f0 = (time.y - time.x) / (time.z - time.y), f1 = (time.z - time.x) / (time.z - time.y);
    const int steps = 1 + int(min((f1 - f0) * max(abs(d.x), abs(d.y)), 500.0));
    for (int i = 0; i <= steps; ++i) {
        const float2 p = at + d * (f0 + (f1 - f0) * float(i) / float(steps));
        const int2 lo = max(int2(floor(p + 0.01)), int2(0)), hi = min(int2(floor(p + 0.99)), int2(tiles) - 1);
        for (int y = lo.y; y <= hi.y; ++y)
            for (int x = lo.x; x <= hi.x; ++x) {
                const uint from = (layer * 2u + view) * countOf(forKinds.p) + uint(y) * tiles.x + uint(x);
                const uint n = min(forKinds.own[from].n & 0xffu, kMost);
                for (uint m = 0; m < n; ++m)
                    if (between(unpacked(forKinds.own[from].v[m]), v) > forKinds.p->tolerance) return false;
            }
    }
    return true;
}

#endif
// ---------------------------------------------------------------- what draws each
// Whether no overlay has anything in a tile at any moment.
bool bareAt(Params* p, OverlayRef* overlays, uint moments, uint tile) {
    if (overlays == nullptr) return false;
    const uint2 out = uint2(tile % p->tiles.x, tile / p->tiles.x) * kTile - p->margin;
    for (uint k = 0; k < moments; ++k) {
        const OverlayRef r = overlays[k];
        if (r.pixels != nullptr && (r.tiles == nullptr || any(overlayTile(r.tiles, out, p->size.x - 2u * p->margin) != 0u))) return false;
    }
    return true;
}
// The `i`th tile of the picture in blocks of 8 by 8 tiles. The lists have the tiles in the order in which they are filed, and are drawn in it. In whole
// rows those drawn at one time spread over the width of the picture, each reading the views as far off as things move: at 2160p more than
// the card keeps at hand, and the picture's pass took a sixth longer. (Blocks of 6 gain half as much: a power of two lies as the images do in memory.)
uint inBlocks(Params* p, uint i) {
    static const uint kBlock = 8u;
    const uint2 of = p->tiles;
    if (i >= of.x * of.y) return i;
    const uint row = i / (kBlock * of.x), high = min(kBlock, of.y - row * kBlock);
    const uint inRow = i - row * kBlock * of.x, column = inRow / (kBlock * high), wide = min(kBlock, of.x - column * kBlock);
    const uint inBlock = inRow - column * kBlock * high;
    return (row * kBlock + inBlock / wide) * of.x + column * kBlock + inBlock % wide;
}
void file(Params* p, uint* queue, OverlayRef* overlays, uint moments, uint tile, uint word) {
    fileTile(queue, listOf(word, kindIn(word), bareAt(p, overlays, moments, tile)), kTileLists, countOf(p), uint2(tile % p->tiles.x, tile / p->tiles.x));
}
void open(Params* p, uint* queue, uint tile) {
    if (tile == 0u)
        for (uint k = 0; k < kTileLists; ++k) openTileList(queue, k, kTileLists, countOf(p));
}
// A tile's word with what it has of the cards that are read as pictures: moment_cards.slang's CardWord, whose sixth bit says
// that they are still, and the eighteenth that one is cut.
uint amongCards(uint word, uint own) {
    const uint cards = (own & (35u | 1u << 17u)) == 35u && (word & 0xffffu) == 0u ? 4u : own & 3u;
    return (word & ~(0xfu << kKindAt)) | withCards(kindIn(word), cards) << kKindAt | (cards == 1u ? kOverCards : 0u);
}
// The instants lie `apart` px from each other, and closer where they are few, down to a px of a 1080p picture.
uint instantsOver(float way, uint least) { return max(uint(ceil(way / forKinds.p->apart)), min(uint(ceil(way / forKinds.p->close)), least)); }
[shader("compute")]
[numthreads(64, 1, 1)]
void csKinds(uint3 id : SV_DispatchThreadID) {
    const uint tile = inBlocks(forKinds.p, id.x);
    if (forKinds.queue != nullptr) open(forKinds.p, forKinds.queue, tile);
    if (tile >= countOf(forKinds.p) || !ofPicture(forKinds.p, tile)) return;
    uint word = forKinds.kinds[tile] & (kSees | kOne | kHeld | kSecond | kChanging);
    const bool sees = (word & kSees) != 0u;
    bool still = false, alone = false;
    if ((word & kOne) != 0u) {
        float longest = forKinds.lists[slotOf(forKinds.p, 0, 0, 1, tile)].longest;
        if (sees) longest = max(longest, forKinds.lists[slotOf(forKinds.p, 0, 1, 1, tile)].longest);
        const float whole = 1.0 / (forKinds.p->time[0].z - forKinds.p->time[0].y);
        word |= clamp(instantsOver(whole * longest, uint(whole) * forKinds.p->least), 1u, 255u) | 3u << 16u;
    } else if ((word & kHeld) == 0u) {
        float longest[2] = {0.0, 0.0};
        for (uint k = 0; k < forKinds.p->views; ++k) {
            longest[k] = forKinds.lists[slotOf(forKinds.p, k, 0, 0, tile)].longest;
            if (sees) longest[k] = max(longest[k], forKinds.lists[slotOf(forKinds.p, k, 1, 0, tile)].longest);
        }
        // Where nothing moves the picture is the first view's, so that a held shot stays as it is when something elsewhere
        // begins to move. But lines and cards need an instant in each half even if only the paint changes.
        still = max(longest[0], longest[1]) < kStill && (word & kChanging) == 0u;
#ifdef POSED
        if (!still) word |= clamp(instantsOver(longest[0], forKinds.p->least), 1u, 255u);
    }
#else
        alone = !sees && forKinds.p->views > 1u;
        const int2 lo = int2(tile % forKinds.p->tiles.x, tile / forKinds.p->tiles.x) * int(kTile), hi = lo + int(kTile);
        for (uint k = 0; k < forKinds.p->views && !still; ++k) {
            if (alike(k, 0, tile)) word |= 1u << (16u + 2u * k);
            else alone = false;
            if (sees && alike(k, 1, tile)) word |= 2u << (16u + 2u * k);
            const float4 time = forKinds.p->time[k];
            const float reach = longest[k] * max(time.x - time.y, time.z - time.x) / (time.z - time.y) + 1.0;
            if (any(float2(lo) < reach) || any(float2(hi) + reach > float2(forKinds.p->size))) alone = false;
            word |= clamp(instantsOver(longest[k], forKinds.p->least), 1u, 255u) << (8u * k);
        }
    }
#endif
    word |= kindOf(word, still, alone) << kKindAt;
    if (forKinds.cards != nullptr) word = amongCards(word, forKinds.cards[tile]);
    forKinds.kinds[tile] = word;
    if (forKinds.queue != nullptr) file(forKinds.p, forKinds.queue, forKinds.overlays, forKinds.moments, tile, word);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csFile(uint3 id : SV_DispatchThreadID) {
    const uint tile = inBlocks(forFile.p, id.x);
    open(forFile.p, forFile.queue, tile);
    if (tile >= countOf(forFile.p)) return;
    uint word = forFile.kinds[tile];
    const bool shown = ofPicture(forFile.p, tile);
    if (shown && forFile.cards != nullptr) word = amongCards(word, forFile.cards[tile]);
    if (shown && forFile.air != nullptr) {
        const uint across = (forFile.p->size.x - 2u * forFile.p->margin + kTile - 1u) / kTile;
        const uint2 at = uint2(tile % forFile.p->tiles.x, tile / forFile.p->tiles.x) - forFile.p->margin / kTile;
        word = inAir(word, (forFile.air[at.y * across + at.x] & 2u) != 0u);
    }
    if (forFile.to != nullptr) forFile.to[tile] = word;
    if (shown) file(forFile.p, forFile.queue, forFile.overlays, forFile.moments, tile, word);
}
