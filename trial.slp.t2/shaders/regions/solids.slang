// What solid stands at the picture's pixels at moments of the shutter, for what is laid over the picture and is in no view (cpp's view3d/solids.cpp): a part
// of shutter.slang (SOLIDS), and searched for as the picture's kernels search for what they show.
//
// First a tile answers, from what the views hold wherever its pixels may look (csSpans, csReach): what lies before or behind all of that needs no more.
// A pixel's own distances are looked up in the tiles that some reader asks for (csGather, csSolids).
//
//   solid   in the middle of each eighth of the shutter, at one of the pixel's four places: the thing that the place sees, by how near its plane is in the
//           pixel's middle, and how that leans. So a reader knows how near it is wherever he is himself, and a line that lies on a floor is not under it
//   veil    in the middle of each quarter how near the nearest thing is that is seen through, and what comes through all of it
//
// What a place sees is of the views' surfaces (view3d/surfaces.slang), which know it of each sample: what the shutter's nodes keep of a pixel is its nearest thing
// alone, which at an edge is a pixel wider than the thing.
//
// Known: how a thing's distance changes nobody has kept where it changes its shape, is a copy, or lines of sight are parallel; it stays as the view has it then. And
// what is transparent counts as one layer, as everywhere here, which has one distance a pixel: at its edge it is up to a pixel wider than it is.
//
// POSED: from one view in the middle of the shutter (shutter_pose.slang), whose things have their poses, so that how near one is then is known for lines of sight that
// are parallel too, and of what changes its shape. What the view hides is taken from beside it here, also where the layer behind is drawn: that layer's distances
// count for the tiles alone.
#include "../view3d/moves.slang"
#include "solids.h.slang"
namespace surfaces {
#include "../view3d/surfaces.slang"
}
static const uint PARALLEL = 256u, FIRST = 2048u;  // of the push' flags: lines of sight are; csGather's first reader

// A view's surfaces, behind the ViewRefs (cpp's solids.cpp).
struct SolidsRef {
    uint4* rest;
    uint2 pad;
    surfaces::SurfaceCamera camera;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    uint2 end;
};
#ifdef POSED
static const uint BEHIND = 512u;  // of the push' flags: the layer behind the nearest surfaces is there, after the view
uint solidViews() { return (g.flags & BEHIND) != 0u ? 2u : 1u; }
SolidsRef* solidsRef(uint v) { return (SolidsRef*)(g.views + kViewRefs) + v; }
// The raster's depth of what is so near, and back.
float rasterOf(float near) { return g.p->depth.x + ((g.flags & PARALLEL) != 0u ? g.p->depth.y / near : g.p->depth.y * near); }
float nearOf(float depth) { const float z = depth - g.p->depth.x; return (g.flags & PARALLEL) != 0u ? g.p->depth.y / z : z / g.p->depth.y; }
// How near a thing of the view is at the moment t, of how near it is in the view at a place.
float nearThen(uint set, float2 at, float near, float t) {
    if (posesIn(set) < 2u || bends(set) || near <= 0.0) return near;
    return clamp(nearOf(goes(poseAt(rowsOf(g.posed), set, t), at, rasterOf(near)).z), 0.05 * near, 20.0 * near);
}
uint setOf(uint draw) { return setsOf(g.posed)[draw]; }
#else
uint solidViews() { return g.p->views; }
SolidsRef* solidsRef(uint v) { return (SolidsRef*)(g.views + 2u) + v; }
// How near a view's thing is `f` intervals after the view's instant, of how near it is in the view at a place.
float nearThen(uint v, uint draw, float2 at, float near, float f) {
    if (f == 0.0 || (g.flags & PARALLEL) != 0u) return near;
    const DrawMotion d = g.draws[v][draw];
    if (changes(d)) return near;
    const float2 depth = v == 0u ? g.p->depth.xy : g.p->depth.zw;
    const float4 p = float4(at, depth.x + depth.y * near, 1.0);
    return near / max(1.0 + f * g.scale * (dot(d.to.dw, p) - dot(d.from.dw, p)), 0.05);
}
#endif
bool isCopy(uint draw) { return draw == g.chunks[1u + (g.chunks[0] >> 5)]; }  // which have no motion of their own here
// One surface of a pixel: how near it is at a place, on its own plane, and how much that changes for a pixel to the right and down. One that is seen from its edge keeps
// about what it has.
struct Plane {
    float near, least, most;
    float2 slope, from;
    float at(float2 place) { return clamp(near + dot(slope, place - from), least, most); }
};
Plane planeOf(SolidsRef* r, int2 p, uint2 k, uint2 s) {
    const surfaces::Surface it = surfaces::unpackSurface(k, s, surfaces::kFirstSurface);
    Plane o;
    o.from = float2(p) + it.place;
    o.near = 1.0 / max(it.depth, 1e-6), o.least = 0.5 * o.near, o.most = 2.0 * o.near, o.slope = float2(0.0);
    const surfaces::SurfaceCamera c = r->camera;
    const float3 way = surfaces::sight(c, o.from);
    const float into = dot(it.flat, way);
    if (into >= -1e-6 * length(way)) return o;
    // One over the distance goes evenly over a plane where lines of sight meet in the camera; where they are parallel the distance does, and over a pixel this too.
    o.slope = float2(dot(it.flat, c.across), dot(it.flat, c.down)) * (c.perspective != 0.0 ? o.near : o.near * o.near) / into;
    return o;
}
// The surface that a sample of the pixel sees; false where it sees nothing.
bool seenBy(SolidsRef* r, int2 p, uint sample, out uint2 k, out uint2 s) {
    k = r->k.Load(int3(p, 0)), s = uint2(0u);
    const uint n = k.y >> 28;
    if (n == 0u) return false;
    s = r->s.Load(int3(p, 0));
    if ((s.x >> 22u >> sample & 1u) != 0u) return true;
    if (n == 1u) return false;
    const uint first = r->more.Load(int3(p, 0));
    [loop] for (uint i = 0; i + 1u < n; ++i) {
        const uint4 e = r->rest[first + i];
        k = e.xy, s = e.zw;
        if ((s.x >> 22u >> sample & 1u) != 0u) return true;
    }
    return false;
}
// What a place of a view sees, and how near that is then, in the middle of the pixel that looks there; and how it leans (SolidPixel).
struct Stands { float near; float2 lean; };
#ifdef POSED
Stands standsAt(Found f, float2 middle, float t) {
    const int2 p = clamped(f.at).xy;
    SolidsRef* r = solidsRef(0u);
    uint2 k, s;
    if (!f.any || !seenBy(r, p, placeNear(f.at), k, s)) return { 0.0, float2(0.0) };
    const Plane its = planeOf(r, p, k, s);
    const float near = its.at(middle);
    const float2 lean = clamp(its.slope / near, -0.5, 0.5);
    const uint draw = surfaces::drawIn(g.chunks, s.y), set = !isCopy(draw) ? setOf(draw) : f.set == kThrough ? kAtRest : f.set;
    // What bends has its own depth then, of the pixel that was found.
    const float bent = bends(set) && f.set == set && f.z > 0.0 && f.depth > 0.0 ? clamp(nearOf(f.depth) / nearOf(f.z), 0.05, 20.0) : 1.0;
    return { bent * nearThen(set, middle, near, t), lean };
}
#else
Stands standsAt(uint v, float2 at, float2 middle, float t) {
    const int2 p = clamped(at).xy;
    SolidsRef* r = solidsRef(v);
    uint2 k, s;
    if (!seenBy(r, p, placeNear(at), k, s)) return { 0.0, float2(0.0) };
    const Plane its = planeOf(r, p, k, s);
    const float near = its.at(middle);
    const float2 lean = clamp(its.slope / near, -0.5, 0.5);
    const uint draw = surfaces::drawIn(g.chunks, s.y);
    return { isCopy(draw) ? near : nearThen(v, draw, middle, near, past(g.views[v], t)), lean };
}
#endif

groupshared uint sharedLeast, sharedMost, sharedLean, sharedFarthest, sharedJump;
groupshared float3 sharedPlane[256];  // of each pixel's first thing: how near it is in the pixel's middle, 0 for nothing, and its slope there
float3 firstPlane(SolidsRef* r, int2 p) {
    const uint2 k = r->k.Load(int3(p, 0));
    if (k.y >> 28 == 0u) return float3(0.0);
    const Plane its = planeOf(r, p, k, r->s.Load(int3(p, 0)));
    return float3(its.at(float2(p) + 0.5), its.slope);
}
// By what share of itself the distance jumps between two that are seen beside each other, `aside` px apart: how far their planes are from one another halfway.
float jumps(float3 a, float3 b, float2 aside) {
    const float2 at = {a.x + 0.5 * dot(a.yz, aside), b.x - 0.5 * dot(b.yz, aside)};
    return abs(at.x - at.y) / max(max(at.x, at.y), 1e-20);
}
// Of a tile of a view, the least and the most of what it holds, at both ends of the shutter, how much it leans, and how far its distances jump.
[shader("compute")]
[numthreads(16, 16, 1)]
void csSpans(uint3 gid : SV_GroupID, uint3 id : SV_DispatchThreadID, uint i : SV_GroupIndex) {
    if (i == 0u) sharedLeast = asuint(1e30), sharedMost = 0u, sharedLean = 0u, sharedJump = 0u, sharedFarthest = asuint(1e30);
    GroupMemoryBarrierWithGroupSync();
    const uint v = gid.z, tile = gid.y * g.p->tiles.x + gid.x;
    const bool is = all(gid.xy < g.p->tiles) && v < solidViews(), drawn = is && (v == 0u || (g.kinds[tile] & kSecond) != 0u);
    const bool here = drawn && all(id.xy < g.p->size);
    float jump = 0.0;
    sharedPlane[i] = here ? firstPlane(solidsRef(v), int2(id.xy)) : float3(-1.0);
    if (here) {
        const int2 p = int2(id.xy);
        const float2 at = float2(p) + 0.5;
        SolidsRef* r = solidsRef(v);
#ifndef POSED
        const float f0 = past(g.views[v], 0.0), f1 = past(g.views[v], 1.0);
#endif
        uint2 k = r->k.Load(int3(p, 0));
        const uint n = k.y >> 28, first = n > 1u ? r->more.Load(int3(p, 0)) : 0u;
        uint seen = 0u;
        float2 all_ = float2(1e30, 0.0);
        float lean = 0.0;
        [loop] for (uint j = 0; j < n; ++j) {
            uint2 s;
            if (j == 0u) s = r->s.Load(int3(p, 0));
            else {
                const uint4 e = r->rest[first + j - 1u];
                k = e.xy, s = e.zw;
            }
            seen |= s.x >> 22u & 15u;
            const Plane its = planeOf(r, p, k, s);
            const float slope = abs(its.slope.x) + abs(its.slope.y), near = its.at(at);  // whoever looks into the pixel has his own middle less than a pixel from this one's
            jump = max(jump, abs(near - sharedPlane[i].x) / max(max(near, sharedPlane[i].x), 1e-20));
            lean = max(lean, min(slope / near, 0.5));
            const float2 span = clamp(float2(near - slope, near + slope), its.least, its.most);
            const uint draw = surfaces::drawIn(g.chunks, s.y);
            if (isCopy(draw)) all_ = float2(min(all_.x, span.x), max(all_.y, span.y));
            else {
#ifdef POSED
                const uint set = setOf(draw), n = posesIn(set) < 2u || bends(set) ? 1u : goesStraight(set) ? 3u : 9u;
                [loop] for (uint e = 0; e < n; ++e) {
                    const float t = n == 1u ? 0.5 : float(e) / float(n - 1u);
                    all_ = float2(min(all_.x, nearThen(set, at, span.x, t)), max(all_.y, nearThen(set, at, span.y, t)));
                }
#else
                const float2 least = float2(nearThen(v, draw, at, span.x, f0), nearThen(v, draw, at, span.x, f1)), most = float2(nearThen(v, draw, at, span.y, f0), nearThen(v, draw, at, span.y, f1));
                all_ = float2(min(all_.x, min(least.x, least.y)), max(all_.y, max(most.x, most.y)));
#endif
            }
        }
        if (n != 0u && seen != 15u) jump = 1.0;
        InterlockedMin(sharedLeast, asuint(seen == 15u ? all_.x : 0.0));
        InterlockedMin(sharedFarthest, asuint(all_.x));
        InterlockedMax(sharedMost, asuint(all_.y));
        InterlockedMax(sharedLean, asuint(lean));
    }
    GroupMemoryBarrierWithGroupSync();
    if (here) {
        [unroll] for (uint side = 0u; side < 2u; ++side) {
            const int2 aside = side == 0u ? int2(1, 0) : int2(0, 1), to = int2(id.xy) + aside;
            if (any(to >= int2(g.p->size))) continue;
            const uint2 in = uint2(i & 15u, i >> 4u) + uint2(aside);
            const float3 its = all(in < 16u) ? sharedPlane[in.y * 16u + in.x] : firstPlane(solidsRef(v), to);
            jump = max(jump, jumps(sharedPlane[i], its, float2(aside)));
        }
        InterlockedMax(sharedJump, asuint(jump));
    }
    GroupMemoryBarrierWithGroupSync();
    if (is && i == 0u) g.spans[v * tileCount() + tile] = float4(asfloat(sharedLeast), asfloat(sharedMost), asfloat(packHalf2(asfloat(sharedLean), asfloat(sharedJump))), asfloat(sharedFarthest));
}
// Of a tile of the picture, over all the tiles of the views where its pixels may look.
[shader("compute")]
[numthreads(8, 8, 1)]
void csReach(uint3 id : SV_DispatchThreadID) {
    const uint2 picture = (g.p->size - 2u * g.p->margin + kSolidTile - 1u) / kSolidTile, tiles = g.p->tiles;
    if (any(id.xy >= picture)) return;
    const uint2 own = id.xy + g.p->margin / kTile;
    const uint tile = own.y * tiles.x + own.x, word = g.kinds[tile];
    const bool one = (word & (kOne | kHeld)) != 0u;
    float4 all_ = float4(1e30, 0.0, 0.0, 1e30);
    float jump = 0.0;
#ifdef POSED
    // Each thing of the list from where its pose has it in the view at a moment, in steps of no more than a tile. Those that bend by their own ways; the last is the tile's own place.
    Things* reach = g.lists + slotOf(0, 0, 1, tile);
    PoseRows* rows = rowsOf(g.posed);
    const uint n = min(reach->n & 0xffu, kMost);
    const float2 middle = (float2(own) + 0.5) * float(kTile);
    const float more = reach->longest < kStill ? 0.0 : 3.0 / float(kTile);
    [loop] for (uint m = 0; m <= n; ++m) {
        const uint set = m < n ? reach->set[m] : kNothing;
        const bool goes_ = m < n && posesIn(set) > 1u;
        const int steps = goes_ ? 2 + int(min(reach->way[m] / float(kTile) + (bends(set) ? length(unpacked(reach->v[m])) / float(kTile) : 0.0), 500.0)) : 0;
        [loop] for (int i = 0; i <= steps; ++i) {
            const float t = float(i) / float(max(steps, 1));
            float2 at = middle;
            if (goes_ && bends(set)) {
                const float2 from = unpacked(asuint(reach->z[m]));
                at = middle - onWay(from, from + unpacked(reach->v[m]), 2.0 * t - 1.0);
            } else if (goes_) at = comes(poseAt(rows, set, t), middle, reach->z[m]);
            const float2 p = clamp((at - middle) / float(kTile), -4096.0, 4096.0) + float2(own);
            const int2 lo = max(int2(floor(p + 0.01 - more)), int2(0)), hi = min(int2(floor(p + 0.99 + more)), int2(tiles) - 1);
            [loop] for (int y = lo.y; y <= hi.y; ++y)
                [loop] for (int x = lo.x; x <= hi.x; ++x)
                    [loop] for (uint v = 0; v < solidViews(); ++v) {
                        float4 span = g.spans[v * tileCount() + uint(y) * tiles.x + uint(x)];
                        const float2 leans = unpackHalf2(asuint(span.z));
                        span.z = leans.x, jump = max(jump, leans.y);
                        all_ = float4(min(all_.x, v == 0u ? span.x : 1e30), max(all_.yz, span.yz), min(all_.w, span.w));
                    }
        }
    }
#else
    [loop] for (uint v = 0; v < (one ? 1u : g.p->views); ++v) {
        const ViewRef r = g.views[v];
        const List reach = g.lists[slotOf(v, 0, 1, tile)];
        const uint n = min(reach.n & 0xffu, kMost);
        const float f0 = past(r, 0.0), f1 = past(r, 1.0), more = reach.longest < kStill ? 0.0 : 3.0 / float(kTile);
        [loop] for (uint m = 0; m <= n; ++m) {  // the last is its own place
            float2 d = float2(0.0);
            if (m < n) d = -unpacked(reach.v[m]) / float(kTile);
            const int steps = m < n ? 1 + int(min(2.0 * (f1 - f0) * max(abs(d.x), abs(d.y)), 500.0)) : 0;
            const float2 pad = more + 0.5 * (f1 - f0) * abs(d) / float(max(steps, 1));  // what it goes over from one of them to the next, a tile's corner too
            [loop] for (int i = 0; i <= steps; ++i) {
                const float2 p = float2(own) + d * (f0 + (f1 - f0) * float(i) / float(max(steps, 1)));
                const int2 lo = max(int2(floor(p + 0.01 - pad)), int2(0)), hi = min(int2(floor(p + 0.99 + pad)), int2(tiles) - 1);
                [loop] for (int y = lo.y; y <= hi.y; ++y)
                    [loop] for (int x = lo.x; x <= hi.x; ++x) {
                        float4 span = g.spans[v * tileCount() + uint(y) * tiles.x + uint(x)];
                        const float2 leans = unpackHalf2(asuint(span.z));
                        span.z = leans.x, jump = max(jump, leans.y);
                        all_ = float4(min(all_.x, span.x), max(all_.yz, span.yz), min(all_.w, span.w));
                    }
            }
        }
    }
#endif
    const SolidTile to = { all_.x < 1e29 ? all_.x * 0.999 : 0.0, all_.y * 1.001, min(all_.w * 0.999, all_.y * 1.001), (g.p->flags & LAYERED) != 0u && (word & kSees) != 0u ? 1u : 0u, all_.z, jump };
    g.tiles[id.y * picture.x + id.x] = to;
}

// What a reader asks for, with what those before it did: a dispatch's three words, for how many tiles there is room, then the tiles. The first of them counts on where there
// is none, and the frame is drawn again.
uint roomFor() { return g.flags >> 12u; }
[shader("compute")]
[numthreads(64, 1, 1)]
void csGather(uint3 id : SV_DispatchThreadID) {
    const uint2 picture = (g.p->size - 2u * g.p->margin + kSolidTile - 1u) / kSolidTile;
    if (id.x == 0u && (g.flags & FIRST) != 0u) g.queue[1] = 1u, g.queue[2] = 1u, g.queue[3] = roomFor();
    if (id.x >= picture.x * picture.y) return;
    const uint more = g.reader[id.x];
    if (more == 0u) return;
    uint had, n;
    InterlockedOr(g.asked[id.x].word, more, had);
    if (had != 0u) return;
    InterlockedAdd(g.queue[0], 1u, n);
    if (n >= roomFor()) return;
    g.queue[4u + n] = id.x;
    InterlockedOr(g.asked[id.x].word, (n + 1u) << 2u);
    const SolidTile tile = g.tiles[id.x];
    g.asked[id.x].nearest = max(tile.most, 1e-20);
    g.asked[id.x].octaves = log2(max(tile.most, 1e-20) / clamp(tile.farthest, 1e-20, max(tile.most, 1e-20)));
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csSolids(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) {
    const uint2 size = g.p->size - 2u * g.p->margin;
    if (gid.x >= roomFor()) return;
    const uint across = (size.x + kSolidTile - 1u) / kSolidTile, own = g.queue[4u + gid.x];
    const SolidAsked its = g.asked[own];
    const uint asked = its.word;
    const uint2 out = uint2(own % across, own / across) * kSolidTile + lid.xy;
    if (any(out >= size)) return;
    const uint2 xy = out + g.p->margin;
    const uint tile = xy.y / kTile * g.p->tiles.x + xy.x / kTile, word = g.kinds[tile];
    const bool still = (word & 0xffffu) == 0u, one = onlyFirst(tile);
    SolidPixel solid = { uint4(0u), uint4(0u) };
    VeilPixel veil;
    Starts starts;
#ifdef POSED
    if (!still && !one) starts = startsOf<GENERAL>(0u, tile, xy);
#endif
    [loop] for (uint m = 0; m < 8u; ++m) {
#ifdef POSED
        const uint v = 0u;
#else
        const uint v = still || one ? 0u : m / 4u;
#endif
        const uint q = m >> 1u, half = m & 1u;
        const ViewRef r = g.views[v];
        const float t = (float(m) + 0.5) / 8.0;
        const float2 offset = kPlaces[(q & 1u) == 0u ? 3u * half : 1u + half], at = float2(xy) + offset;  // two that lie across from one another
#ifdef POSED
        const PosedRef q_ = posedOf(0u);
        if ((asked & ASKS_SOLID) != 0u) {
            Found f = { at, 0.0, 0.0, kThrough, true };
            uint in = 0u;
            float hides;
            if (one && !still) f.at = at - past(r, t) * oneMotion<0>(tile, at);
            else if (!still) f = seenAt(in, tile, at, t, true, starts.solid, hides);
            const Stands it = standsAt(f, f.at - offset + 0.5, t);
            solid.near[m / 2u] |= nearCode(it.near, its) << 16u * (m % 2u), solid.lean[m / 2u] |= (leanCode(it.lean.x) | leanCode(it.lean.y) << 8u) << 16u * (m % 2u);
        }
        if (half == 0u) continue;
        float2 layer = float2(0.0, 1.0);
        if ((asked & ASKS_VEIL) != 0u && (word & kSees) != 0u) {
            const float2 middle = float2(xy) + 0.5;
            const float when = (float(q) + 0.5) / 4.0;
            bool is = true, told = false;
            float2 on = middle;
            if (one && !still) on = middle - past(r, when) * oneMotion<1>(tile, middle);
            else if (!still) {
                float hider, z;
                const uint slot = slotOf(0u, 1u, 0u, tile);
                const Found sheet = search<1>(0u, slot, middle, when, false, starts.glassy, hider);
                on = sheet.at, is = sheet.any;
                if (!is) {
                    uint in = 0u;
                    float hides;
                    Last last = none();
                    const Found hit = seenAt(in, tile, middle, when, false, last, hides);
                    if (hider > 0.0 || isHidden(r, q_, hit, middle)) is = layerBeside(0u, slot, middle, when, hit, on, z, told);
                }
            }
            const int3 p = clamped(on);
            const float2 near = r.near1.Load(p);
            if (is && near.x > 0.0) {
                layer.x = max(nearOf(depthOf(near.x, g.p->range[0])), 0.0);
                if (near.y != 0.0) layer.x = nearThen(setOf(drawOf(near.y)), float2(p.xy) + 0.5, layer.x, when);
                float4 display = float4(0);
                if ((g.flags & DISPLAY_GLASS) != 0u) display = r.display.Load(p);
                layer.y = layerOf(r.glass.Load(p), display).through;
            }
        }
#else
        if (!still && !one && m % 4u == 0u) starts = startsOf<GLASS>(v, tile, xy);
        uint from = 0u;
        float2 on = at;
        if ((asked & ASKS_SOLID) != 0u) {
            if (one && !still) {
                const float f = past(r, t);
                on = at - f * motionAt<0>(r, at);
                on = at - f * motionAt<0>(r, on);
            } else if (!still) on = place<0, false>(v, tile, at, t, starts.own, starts.solid, starts.here, from).at;
            Stands it = { 0.0, float2(0.0) };
            [loop] for (uint w = 0; w < g.p->views; ++w)  // threads of one group that take one view and the other must not share a texture's handle
                if (w == from) it = standsAt(w, on, on - offset + 0.5, t);
            solid.near[m / 2u] |= nearCode(it.near, its) << 16u * (m % 2u), solid.lean[m / 2u] |= (leanCode(it.lean.x) | leanCode(it.lean.y) << 8u) << 16u * (m % 2u);
        }
        if (half == 0u) continue;
        float2 layer = float2(0.0, 1.0);
        if ((asked & ASKS_VEIL) != 0u && (word & kSees) != 0u) {
            const float2 middle = float2(xy) + 0.5;
            const float when = (float(q) + 0.5) / 4.0;
            bool is = true;
            from = 0u, on = middle;
            if (one && !still) on = middle - past(r, when) * motionAt<1>(r, middle - past(r, when) * motionAt<1>(r, middle));
            else if (!still) {
                const Hit hit = place<1, false>(v, tile, middle, when, starts.ownGlass, starts.glassy, starts.hereGlass, from);
                on = hit.at, is = hit.near != kNone;
            }
            const int3 p = clamped(on);
            [loop] for (uint w = 0; w < g.p->views; ++w) {
                if (w != from) continue;
                const ViewRef o = g.views[w];
                const float2 near = o.near1.Load(p);
                if (!is || !(near.x > 0.0)) continue;
                const float2 depth = w == 0u ? g.p->depth.xy : g.p->depth.zw;
                const float raster = depthOf(near.x, g.p->range[w]);
                const float far = (raster - depth.x) / depth.y;  // one over the distance, or that
                layer.x = (g.flags & PARALLEL) != 0u ? 1.0 / max(far, 1e-6) : max(far, 0.0);
                if (near.y != 0.0) layer.x = nearThen(w, drawOf(near.y), float2(p.xy) + 0.5, layer.x, past(o, when));
                float4 display = float4(0);
                if ((g.flags & DISPLAY_GLASS) != 0u) display = o.display.Load(p);
                layer.y = layerOf(o.glass.Load(p), display).through;
            }
        }
#endif
        veil.of[q] = packHalf2(layer.x, layer.y);
    }
    const uint to = solidPlace(asked, lid.xy);
    if ((asked & ASKS_SOLID) != 0u) g.solid[to] = solid;
    if ((asked & ASKS_VEIL) != 0u) g.veil[to] = veil;
}
