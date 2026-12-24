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
//   csSplit   the tiles of each kind again, those that no overlay has anything in apart, and of the plain ones those that one
//             view is enough for
//   csAlong   the picture of those: no moments, but one read for each column of texels that the way crosses
//   csStill, csPlain, csGeneral, csGlass, csPlainGlass   the picture, tone-mapped. With BARE they have no code for an overlay:
//             only having it makes a kernel 1.4 to 1.9 times slower where there is none (measured on L4)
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

static const uint kTile = 16u, kGiven = 64u, kKinds = 5u, kQueueHead = 4u * kKinds;
static const float kStill = 0.02;  // px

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
    uint* samples;  // the first view's, with several overlays: view3d/glass_samples.slang's list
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

uint tileCount() { return g.p->tiles.x * g.p->tiles.y; }
uint slotOf(uint view, uint layer, uint whole, uint tile) { return ((layer * 2u + view) * 2u + whole) * tileCount() + tile; }

// A tile's word, beside csKinds' codes: that the transparent layer reaches it; and csNeed's: the first view is enough, and
// shows all of it moving alike, or nothing that moves; the second one is drawn there.
static const uint kSees = 1u << 20u, kOne = 1u << 21u, kHeld = 1u << 22u, kSecond = 1u << 23u;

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
static const uint STILL = 0u, PLAIN = 1u, GENERAL = 2u, GLASS = 3u, PLAIN_GLASS = 4u;
// The instants lie `apart` px from each other, and closer where they are few, down to a px of a 1080p picture.
uint instantsOver(float way, uint least) { return max(uint(ceil(way / g.p->apart)), min(uint(ceil(way / g.p->close)), least)); }
void enqueue(uint tile, uint kind, uint code) {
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
static const uint UNDER = 8u, kOpened = 1u << 31u, kOpenHead = 8u, kHiddenHead = 4u;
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
void lightOf<let glass : bool>(ViewRef r, float2 at, out float4 c, out float3 d) {
    const Cubic q = cubicAt(at);
    Read sum = reading();
    for (uint j = 0; j < 16u; ++j) {
        const int3 on = texel(q, j);
        float4 a;
        float3 b;
        pixelOf(r, on, glass && listed(r, uint2(on.xy)), a, b);
        add<kTwoLights>(sum, q, j, a, b);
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

// Whether some transparent surface is display-referred, and whether nothing at all is, so that sharpOw holds radiance and
// the coverage of what has it.
static const uint DISPLAY_GLASS = 16u, SHARP_ONE = 32u;

// How many overlays the shutter has: with several, one for each step.
static const uint kOverlays = 8u;  // the moments of a shutter that an overlay is laid over: one of each, or fewer that stand for as many each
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
struct Samples { float4 ow[4]; float3 s[4]; };
void addSamples(inout Samples to, View v, uint2 xy, float share) {
    const uint edge = v.edge.Load(int3(xy, 0));
    const bool stored = edge - 1u < v.records;
    float4 ow = float4(0);
    float3 s = float3(0);
    if (!stored) { ow = v.ow.Load(int3(xy, 0)); s = v.s.Load(int3(xy, 0)).xyz; }
    for (uint j = 0; j < 4u; ++j) {
        if (stored) {
            const uint4 w = v.samples[(edge - 1u) * 4u + j];
            ow = float4(unpackHalf2(w.x), unpackHalf2(w.y));
            s = float3(unpackHalf2(w.z), unpackHalf2(w.w).x);
        }
        to.ow[j] += share * ow;
        to.s[j] += share * s;
    }
}
Samples samplesOf<let glass : bool>(uint2 xy) {
    Samples to;
    for (uint j = 0; j < 4u; ++j) { to.ow[j] = float4(0); to.s[j] = float3(0); }
    const uint views = viewsAt(xy);
    [loop] for (uint k = 0; k < views; ++k) {
        const ViewRef r = g.views[k];
        if (glass && listed(r, xy)) addSamples(to, wholeOf(r), xy, 1.0 / float(views));
        else addSamples(to, storedOf(r), xy, 1.0 / float(views));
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
#endif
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
#ifdef GIVEN
void sharp<let glass : bool>(uint2 xy, OverlayRec ov, out float4 ow, out float3 s) {
    ow = float4(0);
    s = float3(0);
    const uint views = viewsAt(xy);
    [loop] for (uint k = 0; k < views; ++k) {
        float4 a;
        float3 b;
        const ViewRef r = g.views[k];
        if (glass && listed(r, xy)) contribution(wholeOf(r), xy, ov, a, b);
        else contribution(storedOf(r), xy, ov, a, b);
        ow += a / float(views);
        s += b / float(views);
    }
}
#else
void sharp<let glass : bool>(uint2 xy, OverlayRec ov, out float4 ow, out float3 s) {
    const ViewRef r = g.views[0];
    const bool whole = glass && listed(r, xy);
    if (whole && overlays() < 2u) storedPixel(r, xy, ow, s);
    else if (whole || oneLight() || ov.a > 0.0) under(samplesOf<glass>(xy), ov, ow, s);
    else {
        ow = r.ow.Load(int3(xy, 0));
        s = r.s.Load(int3(xy, 0)).xyz;
    }
}
#endif

// The motions that a pixel's search in one view starts from.
struct Starts { Motions solid, glassy; float2 here, hereGlass; uint own, ownGlass; };
Starts startsOf<let kind : uint>(uint k, uint tile, uint2 xy) {
    const ViewRef r = g.views[k];
    const float2 at = float2(xy) + 0.5;
    const uint slot = slotOf(k, 0, 0, tile), slotGlass = slotOf(k, 1, 0, tile);
    Starts from;
    from.here = kind == PLAIN ? r.motion0.Load(int3(xy, 0)) : motionAt<0>(r, at);
    from.hereGlass = from.here;
    if (kind == PLAIN_GLASS || (kind == GLASS && (g.kinds[tile] & kOne) != 0u)) from.here = motionAt<1>(r, at);
    from.own = kind == PLAIN ? 1u : g.lists[slot].n & 0xffu;
    from.ownGlass = kind == GLASS ? g.lists[slotGlass].n & 0xffu : 0u;
    if (kind != PLAIN) from.solid = motionsOf(slot, from.own);
    if (kind == GLASS && (g.kinds[tile] & kSees) != 0u) { from.glassy = motionsOf(slotGlass, from.ownGlass); from.hereGlass = motionAt<1>(r, at); }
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
//   Whole: each pixel's own layer, as all of it moves with what is under it.
//   Found: the transparent layer that was found there, over those no nearer than `near`.
//   Own: each pixel's own layer, where nothing was found there or nothing that can be read. It may be that something solid
//   hides the layer there, and beside that thing's edge it goes on. `near`: the nearness of what is seen at the pixel
//   itself, or more than any where the layer is known to be there.
//   Nothing: they are seen as they are.
enum Over { Nothing, Whole, Found, Own };
void lightUnder(ViewRef r, float2 at, Over over, Layer layer, float near, out float4 c, out float3 d) {
    const Cubic q = cubicAt(at);
    if (over == Over.Own)
        for (uint j = 0; j < 4u; ++j) near = max(near, solidNear(r, texel(q, 5u + (j & 1u) + 4u * (j >> 1u))));
    Read sum = reading();
    for (uint j = 0; j < 16u; ++j) {
        const int3 on = texel(q, j);
        float4 a;
        float3 b;
        bool whole = over == Over.Whole && listed(r, uint2(on.xy));
#ifdef GIVEN
        whole = whole || (r.layered != 0u && r.near1.Load(on).x == kNone);
#endif
        pixelOf(r, on, whole, a, b);
        apart(a, b);
        bool covered = over == Over.Found && solidNear(r, on) <= near;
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
// A pixel's light at `t`, which is of view k's part of the shutter. False: both views hide it (never with `again`).
bool lightAt<let kind : uint, let again : bool>(uint k, uint tile, float2 at, float t, inout Starts starts, inout bool moved, out float4 c, out float3 d) {
    const ViewRef r = g.views[k];
    c = float4(0);
    d = float3(0);
    if (kind == PLAIN || kind == PLAIN_GLASS || (g.kinds[tile] & kOne) != 0u) {
        moved = moved || any(abs(starts.here) > kStill);
        const float2 place = at - past(r, t) * starts.here;
        if (kind == GLASS) lightUnder(r, place, Over.Whole, {float4(0), float3(0), 1.0}, 0.0, c, d);
        else lightOf<kind == PLAIN_GLASS>(r, place, c, d);
        return true;
    }
    uint from, fromGlass = k;
    const Hit hit = place<0, again>(k, tile, at, t, starts.own, starts.solid, starts.here, from);
    moved = moved || from != k || any(abs(hit.motion) > kStill);
    if (!again && from == 2u) return false;
    Hit on = {at, kNone, float2(0)};
    // csHiddenGlass and csOverGlass come to tiles that no transparent layer reaches too: those have the solid light alone.
    const bool sees = kind == GLASS && (g.kinds[tile] & kSees) != 0u;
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
        if (kind == GLASS) lightUnder(g.views[v], hit.at, over, layer, near, c, d);
        else lightOf<false>(g.views[v], hit.at, c, d);
    }
    return true;
}
uint instants(uint k, uint tile) { return g.kinds[tile] >> (8u * k) & 0xffu; }
// The part of the shutter that a view is looked up for in a tile: its own half, or all of it.
float2 partOf(uint k, uint tile) { return (g.kinds[tile] & kOne) != 0u ? float2(0.0, 1.0) : g.views[k].time.yz; }

// The whole shutter at once, where one view is enough and all moves as one: an image that moves along a line leaves in a pixel
// the image's integral along that line, which is a fixed weight for each texel about it. Along the line's longer side a column
// of texels has exactly the weight that the cubic filter has when it goes along the line; across, the hardware's filter reads
// the column where the line passes it. A way that shrinks goes over into the pixel itself, so nothing changes over between a
// short one and none. A clamp as with close().
float integral(float x) {  // the cubic filter's, from 0 to x
    const float a = min(abs(x), 2.0);
    const float r = a < 1.0 ? a * (1.0 + a * a * (0.375 * a - 0.8333333)) : -0.16666667 + a * (2.0 + a * (-2.0 + a * (0.8333333 - 0.125 * a)));
    return x < 0.0 ? -r : r;
}
struct Filter { DescriptorHandle<SamplerState> between; };  // after the overlays' records
static const int kColumns = 128;
void lightAlong(ViewRef r, float2 at, float2 motion, out float4 ow, out float3 s) {
    // Where what is seen here at the shutter's two ends is in the view: `time` as along() has it.
    float2 a = at - 0.5 + r.time.x / (r.time.z - r.time.y) * motion, b = at - 0.5 - (1.0 - r.time.x) / (r.time.z - r.time.y) * motion;
    const bool steep = abs(b.y - a.y) > abs(b.x - a.x);
    if (steep) { a = a.yx; b = b.yx; }
    if (a.x > b.x) { const float2 c = a; a = b; b = c; }
    const float way = b.x - a.x, least = 1.0 / 64.0, more = max(least - way, 0.0) * 0.5, slope = way > least ? (b.y - a.y) / way : 0.0;
    const float low = a.x - more, high = b.x + more, row = way > least ? a.y : 0.5 * (a.y + b.y), over = 1.0 / (high - low);
    const int first = int(floor(low)) - 1, last = min(int(floor(high)) + 2, first + kColumns - 1);
    const DescriptorHandle<SamplerState> between = ((Filter*)(g.overlays + kOverlays))->between;
    uint2 room;
    r.s.GetDimensions(room.x, room.y);
#ifndef GIVEN
    r.ow.GetDimensions(room.x, room.y);
#endif
    const float2 texel = 1.0 / float2(room);
    Read sum = reading();
    for (int k = first; k <= last; ++k) {
        const float column = float(k), w = (integral(high - column) - integral(low - column)) * over;
        const float place = row + slope * (clamp(column, low, high) - low);
        const float2 on = ((steep ? float2(place, column) : float2(column, place)) + 0.5) * texel;
#ifdef GIVEN
        const float4 c = oneLight() ? r.s.SampleLevel(between, on, 0.0) : r.ow.SampleLevel(between, on, 0.0);
#else
        const float4 c = r.ow.SampleLevel(between, on, 0.0);
#endif
        sum.c += w * c;
        sum.low = min(sum.low, c);
        sum.high = max(sum.high, c);
        if (oneLight()) continue;
        const float3 d = r.s.SampleLevel(between, on, 0.0).xyz;
        sum.d += w * d;
        sum.lowS = min(sum.lowS, d);
        sum.highS = max(sum.highS, d);
    }
    close<kTwoLights>(sum, ow, s);
}

void shade<let kind : uint, let again : bool>(uint tile, uint2 xy) {
    const uint2 out = xy - g.p->margin, extent = g.p->size - 2u * g.p->margin;
    if (any(xy < g.p->margin) || any(out >= extent)) return;
    uint4 raw = uint4(0u);
#ifndef BARE
    if (overlays() > 1u) {
        raw = overlayOf(0u, out, extent.x);
        bool varies = false;
        for (uint k = 1; k < overlays(); ++k) varies = varies || any(overlayOf(k * kOverlays / overlays(), out, extent.x) != raw);
        if (varies) {
#ifndef GIVEN
            if (again) shadeOver<kind, true>(tile, xy);
            else
#endif
                list(g.varied, xy);
            return;
        }
    } else if (g.overlay != nullptr) raw = overlayRecord(g.overlay, (uint4*)g.over, out, extent.x);
#endif
    const OverlayRec ov = unpackOverlay(raw);
    if (ov.a == 1.0) {  // nothing of the views is seen
        g.picture[out] = roundHalf4(float4(srgbDecode(ov.o), 1));
        return;
    }
    const float2 at = float2(xy) + 0.5;
    float4 ow = float4(0);
    float3 s = float3(0);
    bool moved = false;
    if (kind == ALONG) {
        const float2 motion = g.views[0].motion0.Load(int3(xy, 0));
        moved = any(motion != 0.0);
        if (moved) lightAlong(g.views[0], at, motion, ow, s);
    } else if (kind != STILL && (g.kinds[tile] & 0xffffu) != 0u) {
        bool hidden = false;
        for (uint k = 0; k < ((g.kinds[tile] & kOne) != 0u ? 1u : g.p->views); ++k) {
            const float2 part = partOf(k, tile);
            const float share = part.y - part.x;
            const uint n = instants(k, tile);
            Starts starts = startsOf<kind>(k, tile, xy);
            float4 a = float4(0);
            float3 b = float3(0);
            for (uint i = 0; i < n; ++i) {
                float4 c;
                float3 d;
                if (!lightAt<kind, again>(k, tile, at, part.x + share * (float(i) + 0.5) / float(n), starts, moved, c, d)) hidden = true;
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
    if (!moved) sharp<kind != PLAIN && kind != ALONG && kind != GENERAL>(xy, ov, ow, s);
    else if (kind != GLASS) apart(ow, s);
    g.picture[out] = roundHalf4(float4(closeRun(ow, float4(s, 1), ov), 1));
}
// The same where the overlay is another one at another step: the light of a step's part of the shutter under that step's
// own, and steps in a row that have the same one as one run, as a frame of plain steps has them (compose_common.slang).
void shadeOver<let kind : uint, let again : bool>(uint tile, uint2 xy) {
    const uint2 out = xy - g.p->margin;
    const uint width = g.p->size.x - 2u * g.p->margin, steps = kOverlays, half = steps / 2u;
    const float2 at = float2(xy) + 0.5;
    float4 ow[kOverlays];
    float3 s[kOverlays];
    bool hidden = false, moved = false;
    if ((g.kinds[tile] & 0xffffu) != 0u)
        for (uint h = 0; h < 2u; ++h) {
            const bool one = (g.kinds[tile] & kOne) != 0u;  // the first view for both halves
            const uint k = one ? 0u : h, every = one ? steps : half;
            const uint n = (instants(k, tile) + every - 1u) / every;
            Starts starts = startsOf<kind>(k, tile, xy);
            for (uint j = h * half; j < (h + 1u) * half; ++j) {
                float4 a = float4(0);
                float3 b = float3(0);
                for (uint i = 0; i < n; ++i) {
                    float4 c;
                    float3 d;
                    if (!lightAt<kind, again>(k, tile, at, (float(j) + (float(i) + 0.5) / float(n)) / float(steps), starts, moved, c, d)) hidden = true;
                    a += c;
                    b += d;
                }
                ow[j] = a / float(n);
                s[j] = b / float(n);
                if (kind != GLASS) apart(ow[j], s[j]);
            }
        }
    if (!again && hidden) {
        hide(xy);
        return;
    }
    Samples still;
    if (!moved) still = samplesOf<kind == GLASS>(xy);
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
    g.picture[out] = roundHalf4(float4(sum / float(steps), 1));
}
#ifdef GIVEN
static const bool kAgain = true;  // the layer under the nearest surfaces is there already
#else
static const bool kAgain = false;
#endif
// The picture's kernels take their tiles from csSplit's lists, one for each kind and one for ALONG, and, kPictures on, one for
// the bare tiles of each; `which` is the list.
static const uint ALONG = 5u, kPictures = 6u, kSplitHead = 8u * kPictures;
void shadeTile<let kind : uint>(uint3 gid, uint3 lid) {
    const uint tile = g.queue[kSplitHead + g.which * tileCount() + gid.x];
    shade<kind, kAgain>(tile, uint2(tile % g.p->tiles.x, tile / g.p->tiles.x) * kTile + lid.xy);
}
#ifndef MOTION
#ifndef BARE
// Whether no overlay has anything in a tile at any step.
bool bareAt(uint tile) {
    const uint2 out = uint2(tile % g.p->tiles.x, tile / g.p->tiles.x) * kTile - g.p->margin;
    const uint width = g.p->size.x - 2u * g.p->margin;
    if (overlays() < 2u) return g.overlay == nullptr || (g.over != nullptr && all(overlayTile((uint4*)g.over, out, width) == 0u));
    for (uint k = 0; k < overlays(); ++k) {
        const OverlayRef r = g.overlays[k];
        if (r.pixels != nullptr && (r.tiles == nullptr || any(overlayTile(r.tiles, out, width) != 0u))) return false;
    }
    return true;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csSplit(uint3 id : SV_DispatchThreadID) {
    uint* to = g.given;
    if (id.x == 0u)
        for (uint k = 0; k < 2u * kPictures; ++k) { to[4u * k + 1u] = 1u; to[4u * k + 2u] = 1u; }
    const uint n = tileCount();
    if (id.x >= n) return;
    for (uint k = 0; k < kKinds; ++k) {
        if (id.x >= g.queue[4u * k]) continue;
        const uint tile = g.queue[kQueueHead + k * n + id.x];
        const uint list = (k == PLAIN && (g.kinds[tile] & kOne) != 0u ? ALONG : k) + (bareAt(tile) ? kPictures : 0u);
        uint at;
        InterlockedAdd(to[4u * list], 1u, at);
        to[kSplitHead + list * n + at] = tile;
    }
}
#endif
[shader("compute")]
[numthreads(16, 16, 1)]
void csStill(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { shadeTile<STILL>(gid, lid); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csPlain(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { shadeTile<PLAIN>(gid, lid); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csAlong(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { shadeTile<ALONG>(gid, lid); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csGeneral(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { shadeTile<GENERAL>(gid, lid); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csGlass(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { shadeTile<GLASS>(gid, lid); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csPlainGlass(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { shadeTile<PLAIN_GLASS>(gid, lid); }
#ifndef BARE
void shadeListed<let glass : bool, let again : bool>(uint* from, uint i) {
    if (i >= from[3]) return;
    const uint2 xy = uint2(from[kHiddenHead + i] & 0xffffu, from[kHiddenHead + i] >> 16u);
    const uint tile = xy.y / kTile * g.p->tiles.x + xy.x / kTile;
    if (again) shade<glass ? GLASS : GENERAL, true>(tile, xy);
    else shadeOver<glass ? GLASS : GENERAL, kAgain>(tile, xy);
}
#ifndef GIVEN
[shader("compute")]
[numthreads(256, 1, 1)]
void csHidden(uint3 id : SV_DispatchThreadID) { shadeListed<false, true>(g.counts, id.x); }
[shader("compute")]
[numthreads(256, 1, 1)]
void csHiddenGlass(uint3 id : SV_DispatchThreadID) { shadeListed<true, true>(g.counts, id.x); }
#endif
[shader("compute")]
[numthreads(256, 1, 1)]
void csOver(uint3 id : SV_DispatchThreadID) { shadeListed<false, false>(g.varied, id.x); }
[shader("compute")]
[numthreads(256, 1, 1)]
void csOverGlass(uint3 id : SV_DispatchThreadID) { shadeListed<true, false>(g.varied, id.x); }
#endif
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
