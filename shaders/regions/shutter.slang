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
//   csStill, csPlain, csGeneral, csGlass   the picture, tone-mapped
#include "compose_step.slang"
#include "../common/palladion/msaa.slang"
#include "distinct.slang"

static const uint kTile = 16u, kGiven = 64u, kLayers = 2u, kKinds = 4u, kQueueHead = 4u * kKinds;
static const float kStill = 0.02;  // px

struct ViewRef {
    float4 time;  // at, from, to
    uint2 pad;
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> s;
    DescriptorHandle<Texture2D<float2>> motion0;  // of the solid surfaces
    DescriptorHandle<Texture2D<float2>> motion1;  // of the transparent ones
    DescriptorHandle<Texture2D<float2>> near0;    // the depth as draw_code.slang keeps it, and the draw's code (view3d/draw_code.slang)
    DescriptorHandle<Texture2D<float2>> near1;    // the same, 0 where the layer has nothing
    DescriptorHandle<Texture2D<float4>> glass;    // the transparent layer's radiance, and the coverage of what has it
    DescriptorHandle<Texture2D<float4>> display;  // its display-linear light, and what it takes of the light behind it
    // The first view's: its samples as the draws left them, and its pixels with a transparent surface as a frame of one step
    // has them (view3d/glass_pixel.slang).
    DescriptorHandle<Texture2DMS<float4>> raster;
    DescriptorHandle<Texture2D<float4>> sharpOw;
    DescriptorHandle<Texture2D<float4>> sharpS;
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
    uint pad0, pad1;
};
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
    uint4* overlay; // the shutter's one overlay, or null
    uint* queue;    // four words of arguments for each kind, then its tiles
    uint flags;
    uint which;     // the lists' kernels: view * 2 + layer
    DescriptorHandle<RWTexture2D<float4>> picture;
};
[[vk::push_constant]] ConstantBuffer<LookupPush> g;

struct RefPush { uint4* to; uint2 first; uint4 a; uint4 b; uint4 c; uint4 d; uint4 e; float4 time; };
[[vk::push_constant]] ConstantBuffer<RefPush> ref;
[shader("compute")]
[numthreads(1, 1, 1)]
void csRefs() {
    ref.to[0] = asuint(ref.time);
    ref.to[1] = uint4(0u, 0u, ref.first);
    ref.to[2] = ref.a;
    ref.to[3] = ref.b;
    ref.to[4] = ref.c;
    ref.to[5] = ref.d;
    ref.to[6] = ref.e;
}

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
static const uint kSees = 1u << 20u;
static const uint STILL = 0u, PLAIN = 1u, GENERAL = 2u, GLASS = 3u;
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
        const float reach = longest[k] * 0.5 + 1.0;
        if (any(float2(lo) < reach) || any(float2(hi) + reach > float2(g.p->size))) plain = false;
        // The instants lie `apart` px from each other, and closer where they are few, down to a px of a 1080p picture.
        const uint few = min(uint(ceil(longest[k] / g.p->close)), g.p->least);
        code |= clamp(uint(ceil(longest[k] / g.p->apart)), max(few, 1u), 255u) << (8u * k);
    }
    g.kinds[tile] = code;
    const uint kind = still && !see ? STILL : plain ? PLAIN : see ? GLASS : GENERAL;
    uint at;
    InterlockedAdd(g.queue[4u * kind], 1u, at);
    g.queue[kQueueHead + kind * tileCount() + at] = tile;
}

// ---------------------------------------------------------------- the layer under the nearest surfaces
// Where neither view shows what a place holds, the first view drawn without each pixel's nearest object may (view 2 of
// g.views). The picture's kernels, with UNDER, leave the few pixels that want it to csHidden, and open the tiles that
// each will read: only there is the layer drawn, between the two.
static const uint UNDER = 8u, kOpened = 1u << 31u, kOpenHead = 8u, kHiddenHead = 4u;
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
    const int2 lo = int2(floor(at - g.p->tolerance)), hi = int2(floor(at + g.p->tolerance));
    open(lo);
    open(int2(hi.x, lo.y));
    open(int2(lo.x, hi.y));
    open(hi);
}
void hide(uint2 xy) {
    uint n;  // where the counts were: a dispatch's three words, how many, then the pixels
    InterlockedAdd(g.counts[3], 1u, n);
    if (n % 256u == 0u) InterlockedAdd(g.counts[0], 1u);
    g.counts[1] = 1u;
    g.counts[2] = 1u;
    g.counts[kHiddenHead + n] = xy.y << 16u | xy.x;
}

// ---------------------------------------------------------------- the lookup
// With ONE_LIGHT defined (shutter_one.slang) no surface is display-referred: `ow` holds a pixel's radiance and the coverage of what has it, `s` is not
// bound, and the rest of the pixel is background.
#ifdef ONE_LIGHT
bool oneLight() { return true; }
#else
bool oneLight() { return false; }
#endif
void apart(inout float4 ow, inout float3 s) {
    if (!oneLight()) return;
    s = ow.xyz;
    ow.xyz = (1.0 - ow.w) * float3(g.tables[0], g.tables[1], g.tables[2]);
}
int3 clamped(float2 at) { return int3(clamp(int2(floor(at)), int2(0), int2(g.p->size) - 1), 0); }

// The transparent layer's where it has something, else the solid surface's.
float2 motionAt<let layer : uint>(ViewRef r, float2 at) {
    const int3 p = clamped(at);
    return layer == 1u && r.near1.Load(p).y != 0.0 ? r.motion1.Load(p) : r.motion0.Load(p);
}
float nearAt<let layer : uint>(ViewRef r, float2 at) {
    const int3 p = clamped(at);
    if (layer == 1u) {
        const float2 near = r.near1.Load(p);
        if (near.y != 0.0) return near.x;
    }
    return r.near0.Load(p).x;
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
            const Bilinear b = bilinear(p);
            if (!inside(p) || !isOpen(b.a) || !isOpen(b.b) || !isOpen(int2(b.a.x, b.b.y)) || !isOpen(int2(b.b.x, b.a.y))) return false;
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
// `compare`: the place's nearness is asked for too.
Hit place<let layer : uint, let again : bool, let compare : bool>(uint k, uint tile, float2 at, float t, uint n, inout Motions own, float2 here, out uint from) {
    from = k;
    const ViewRef r = g.views[k];
    const float f = past(r, t);
    Hit hit = {at - f * here, 0.0, here};
    if ((g.kinds[tile] >> (16u + 2u * k + layer) & 1u) != 0u) {
        if (inside(hit.at)) {
            if (compare) hit.near = nearAt<layer>(r, hit.at);
            return hit;
        }
    } else if (look<layer>(r, at, f, slotOf(k, layer, 0, tile), n, own, hit)) return hit;
    if (g.p->views > 1u) {
        const uint j = 1u - k, slot = slotOf(j, layer, 1, tile), count = g.lists[slot].n & 0xffu;
        const ViewRef o = g.views[j];
        Motions all = motionsOf(slot, count);
        if (look<layer>(o, at, past(o, t), slot, count, all, hit)) {
            from = j;
            // A transparent surface that this view would show, since nothing solid is before it there, is not there.
            if (layer == 1u && nearAt<0>(r, at - f * hit.motion) < hit.near) hit.near = -2.0;
            return hit;
        }
    }
    if (layer == 1u && r.near1.Load(clamped(at)).y == 0.0) {  // `here` is of what lies behind: no transparent surface is known of
        hit.near = -2.0;
        return hit;
    }
    hit.at = at - f * here;
    const float2 beside = motionAt<layer>(r, hit.at);
    hit.motion = beside;
    if (compare) hit.near = nearAt<layer>(r, hit.at);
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

// The first view's own pixel, as a frame of one step has it.
void sharp<let glass : bool>(uint2 xy, OverlayRec ov, out float4 ow, out float3 s) {
    const ViewRef r = g.views[0];
    ow = float4(0);
    s = float3(0);
    if (glass && r.near1.Load(int3(xy, 0)).y != 0.0) {
        ow = r.sharpOw.Load(int3(xy, 0));
        if ((g.flags & SHARP_ONE) != 0u) {
            s = ow.xyz;
            ow.xyz = (1.0 - ow.w) * float3(g.tables[0], g.tables[1], g.tables[2]);
        } else s = r.sharpS.Load(int3(xy, 0)).xyz;
        return;
    }
    if (oneLight() || ov.a > 0.0) {
        // What the overlay lets through at each sample, as compose_step.slang's contribution has it.
        const float4 q = sampleShares(ov);
        for (int j = 0; j < 4; ++j) {
            const float4 c = loadMS(r.raster, int2(xy), j);
            if (c.w > 0.0) {
                s += q[j] * c.xyz;
                ow.w += q[j];
            } else ow.xyz += q[j] * c.xyz;
        }
    } else {
        ow = r.ow.Load(int3(xy, 0));
        s = r.s.Load(int3(xy, 0)).xyz;
    }
}
void shade<let kind : uint, let again : bool>(uint tile, uint2 xy) {
    const uint2 out = xy - g.p->margin, extent = g.p->size - 2u * g.p->margin;
    if (any(xy < g.p->margin) || any(out >= extent)) return;
    uint4 raw = uint4(0u);
    if (g.overlay != nullptr) raw = overlayRecord(g.overlay, (uint4*)g.over, out, extent.x);
    const OverlayRec ov = unpackOverlay(raw);
    if (ov.a == 1.0) {  // nothing of the views is seen
        g.picture[out] = float4(srgbDecode(ov.o), 1);
        return;
    }
    const float2 at = float2(xy) + 0.5;
    float4 ow = float4(0);
    float3 s = float3(0);
    if (kind == STILL || (g.kinds[tile] & 0xffffu) == 0u) {
        sharp<kind == GLASS>(xy, ov, ow, s);
        g.picture[out] = float4(closeRun(ow, float4(s, 1), ov), 1);
        return;
    }
    bool hidden = false, moved = false;
    for (uint k = 0; k < g.p->views; ++k) {
        const ViewRef r = g.views[k];
        const float share = r.time.z - r.time.y;
        const uint n = g.kinds[tile] >> (8u * k) & 0xffu;
        const float2 here = kind == PLAIN ? r.motion0.Load(int3(xy, 0)) : motionAt<0>(r, at);
        const uint slot = slotOf(k, 0, 0, tile), slotGlass = slotOf(k, 1, 0, tile);
        const uint own = kind == PLAIN ? 1u : g.lists[slot].n & 0xffu, ownGlass = kind == GLASS ? g.lists[slotGlass].n & 0xffu : 0u;
        Motions solid, glassy;
        float2 hereGlass = here;
        if (kind != PLAIN) solid = motionsOf(slot, own);
        if (kind == GLASS) { glassy = motionsOf(slotGlass, ownGlass); hereGlass = motionAt<1>(r, at); }
        float4 a = float4(0);
        float3 b = float3(0);
        for (uint i = 0; i < n; ++i) {
            const float t = r.time.y + share * (float(i) + 0.5) / float(n);
            if (kind == PLAIN) {
                const Bilinear p = bilinear(at - past(r, t) * here);
                moved = true;
                a += read(r.ow, p);
                if (!oneLight()) b += read(r.s, p).xyz;
                continue;
            }
            uint from;
            const Hit hit = place<0, again, kind == GLASS>(k, tile, at, t, own, solid, here, from);
            const Bilinear p = bilinear(hit.at);
            moved = moved || from != k || any(abs(hit.motion) > kStill);
            float4 c;
            float3 d = float3(0);
            if (!again && from == 2u) {
                hidden = true;
                continue;
            }
            // A branch for each view: a texture's handle has to be the same for every thread that uses it.
            if (from == k) {
                c = read(r.ow, p);
                if (!oneLight()) d = read(r.s, p).xyz;
            } else if (!again || from != 2u) {
                const ViewRef other = g.views[1u - k];
                c = read(other.ow, p);
                if (!oneLight()) d = read(other.s, p).xyz;
            } else {
                const ViewRef under = g.views[2];
                c = read(under.ow, p);
                if (!oneLight()) d = read(under.s, p).xyz;
            }
            if (kind == GLASS) {
                const Hit on = place<1, again, true>(k, tile, at, t, ownGlass, glassy, hereGlass, from);
                moved = moved || from != k || any(abs(on.motion) > kStill);
                apart(c, d);
                if (on.near >= hit.near) {
                    const Bilinear q = bilinear(on.at);
                    float4 e, o = float4(0);
                    if (from == k) {
                        e = read(r.glass, q);
                        if ((g.flags & DISPLAY_GLASS) != 0u) o = read(r.display, q);
                    } else {
                        const ViewRef other = g.views[1u - k];
                        e = read(other.glass, q);
                        if ((g.flags & DISPLAY_GLASS) != 0u) o = read(other.display, q);
                    }
                    const float through = 1.0 - ((g.flags & DISPLAY_GLASS) != 0u ? o.w : e.w);
                    c = through * c + float4(o.xyz, e.w);
                    d = through * d + e.xyz;
                }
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
    // Over the shutter's mean, which has no samples: at an overlay's edge they are kept apart only where nothing moved.
    if (!moved) sharp<kind == GLASS>(xy, ov, ow, s);
    else if (kind != GLASS) apart(ow, s);
    g.picture[out] = float4(closeRun(ow, float4(s, 1), ov), 1);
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
void shadeHidden<let glass : bool>(uint i) {
    if (i >= g.counts[3]) return;
    const uint2 xy = uint2(g.counts[kHiddenHead + i] & 0xffffu, g.counts[kHiddenHead + i] >> 16u);
    const uint tile = xy.y / kTile * g.p->tiles.x + xy.x / kTile;
    if (glass && (g.kinds[tile] & kSees) != 0u) shade<GLASS, true>(tile, xy);
    else shade<GENERAL, true>(tile, xy);
}
[shader("compute")]
[numthreads(256, 1, 1)]
void csHidden(uint3 id : SV_DispatchThreadID) { shadeHidden<false>(id.x); }
[shader("compute")]
[numthreads(256, 1, 1)]
void csHiddenGlass(uint3 id : SV_DispatchThreadID) { shadeHidden<true>(id.x); }
