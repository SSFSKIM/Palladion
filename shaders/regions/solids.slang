// What solid stands at the picture's pixels at moments of the shutter, for what is laid over the picture and is in no view (cpp's view3d/solids.cpp): a part
// of shutter.slang (SOLIDS), and searched for as the picture's kernels search for what they show.
//
// First a tile answers, from what the views hold wherever its pixels may look (csSpans, csReach): what lies before or behind all of that needs no more.
// A pixel's own distances are looked up in the tiles that some reader asks for (csGather, csSolids).
//
//   solid   of two by two pictures, for each quarter of the shutter one: how near the solid thing is in the middle of its first half, and of its second, each at
//           another of the pixel's four places; 1 / distance along the view, 0 where nothing is
//   veil    of two pictures side by side, for two quarters each: how near the nearest thing is that is seen through, and what comes through all of it
//
// Known: how a thing's distance changes nobody has kept where it changes its shape or lines of sight are parallel; it stays as the view has it then. And what is
// transparent counts as one layer, as everywhere here.
#include "../view3d/moves.slang"
#include "solids.h.slang"
static const uint PARALLEL = 256u;  // of the push' flags: lines of sight are

// How near a view's thing is `f` intervals after the view's instant, of how near it is in the view.
float nearThen(uint v, uint draw, float2 at, float near, float f) {
    if (f == 0.0 || (g.flags & PARALLEL) != 0u) return near;
    const DrawMotion d = g.draws[v][draw];
    if (changes(d)) return near;
    const float2 depth = v == 0u ? g.p->depth.xy : g.p->depth.zw;
    const float4 p = float4(at, depth.x + depth.y * near, 1.0);
    return near / max(1.0 + f * g.scale * (dot(d.to.dw, p) - dot(d.from.dw, p)), 0.05);
}
float solidNearest(uint v, float2 at, float t) {
    const ViewRef r = g.views[v];
    const int3 p = clamped(at);
    const uint2 its = r.near0.Load(p);
    if (its.y == 0u) return 0.0;
    return its.y <= kCodedDraws ? nearThen(v, its.y - 1u, float2(p.xy) + 0.5, asfloat(its.x), past(r, t)) : asfloat(its.x);
}

groupshared uint sharedLeast, sharedMost;
// Of a tile of a view, the least and the most of what it holds, at both ends of the shutter.
[shader("compute")]
[numthreads(16, 16, 1)]
void csSpans(uint3 gid : SV_GroupID, uint3 id : SV_DispatchThreadID, uint i : SV_GroupIndex) {
    if (i == 0u) sharedLeast = asuint(1e30), sharedMost = 0u;
    GroupMemoryBarrierWithGroupSync();
    const uint v = gid.z, tile = gid.y * g.p->tiles.x + gid.x;
    const bool is = all(gid.xy < g.p->tiles) && v < g.p->views, drawn = is && (v == 0u || (g.kinds[tile] & kSecond) != 0u);
    if (drawn && all(id.xy < g.p->size)) {
        const float2 at = float2(id.xy) + 0.5;
        const float a = solidNearest(v, at, 0.0), b = solidNearest(v, at, 1.0);
        InterlockedMin(sharedLeast, asuint(min(a, b)));
        InterlockedMax(sharedMost, asuint(max(a, b)));
    }
    GroupMemoryBarrierWithGroupSync();
    if (is && i == 0u) g.spans[v * tileCount() + tile] = float2(asfloat(sharedLeast), asfloat(sharedMost));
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
    float2 all_ = float2(1e30, 0.0);
    [loop] for (uint v = 0; v < (one ? 1u : g.p->views); ++v) {
        const ViewRef r = g.views[v];
        const List reach = g.lists[slotOf(v, 0, 1, tile)];
        const uint n = min(reach.n & 0xffu, kMost);
        const float f0 = past(r, 0.0), f1 = past(r, 1.0), more = reach.longest < kStill ? 0.0 : 3.0 / float(kTile);
        [loop] for (uint m = 0; m <= n; ++m) {  // the last is its own place
            float2 d = float2(0.0);
            if (m < n) d = -unpacked(reach.v[m]) / float(kTile);
            const int steps = m < n ? 1 + int(min((f1 - f0) * max(abs(d.x), abs(d.y)), 500.0)) : 0;
            [loop] for (int i = 0; i <= steps; ++i) {
                const float2 p = float2(own) + d * (f0 + (f1 - f0) * float(i) / float(max(steps, 1)));
                const int2 lo = max(int2(floor(p + 0.01 - more)), int2(0)), hi = min(int2(floor(p + 0.99 + more)), int2(tiles) - 1);
                [loop] for (int y = lo.y; y <= hi.y; ++y)
                    [loop] for (int x = lo.x; x <= hi.x; ++x) {
                        const float2 span = g.spans[v * tileCount() + uint(y) * tiles.x + uint(x)];
                        all_ = float2(min(all_.x, span.x), max(all_.y, span.y));
                    }
            }
        }
    }
    const SolidTile to = { all_.x < 1e29 ? all_.x * 0.999 : 0.0, all_.y * 1.001, (g.p->flags & LAYERED) != 0u && (word & kSees) != 0u ? 1u : 0u, 0u };
    g.tiles[id.y * picture.x + id.x] = to;
}

// What a reader asks for, with what those before it did: a dispatch's three words, how many tiles, then the tiles.
[shader("compute")]
[numthreads(64, 1, 1)]
void csGather(uint3 id : SV_DispatchThreadID) {
    const uint2 picture = (g.p->size - 2u * g.p->margin + kSolidTile - 1u) / kSolidTile;
    if (id.x == 0u) g.queue[1] = 1u, g.queue[2] = 1u;
    if (id.x >= picture.x * picture.y) return;
    const uint more = g.reader[id.x];
    if (more == 0u) return;
    uint had, n;
    InterlockedOr(g.asked[id.x], more, had);
    if (had != 0u) return;
    InterlockedAdd(g.queue[0], 1u, n);
    g.queue[4u + n] = id.x;
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csSolids(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) {
    const uint2 size = g.p->size - 2u * g.p->margin;
    const uint across = (size.x + kSolidTile - 1u) / kSolidTile, own = g.queue[4u + gid.x], asked = g.asked[own];
    const uint2 out = uint2(own % across, own / across) * kSolidTile + lid.xy;
    if (any(out >= size)) return;
    const uint2 xy = out + g.p->margin;
    const uint tile = xy.y / kTile * g.p->tiles.x + xy.x / kTile, word = g.kinds[tile];
    const bool still = (word & 0xffffu) == 0u, one = onlyFirst(tile);
    float solid[8];
    float4 veil[2];
    Starts starts;
    [loop] for (uint m = 0; m < 8u; ++m) {
        const uint v = still || one ? 0u : m / 4u, q = m >> 1u, half = m & 1u;
        const ViewRef r = g.views[v];
        const float t = (float(m) + 0.5) / 8.0;
        const float2 at = float2(xy) + kPlaces[(q & 1u) == 0u ? 3u * half : 1u + half];  // two that lie across from one another
        if (!still && !one && m % 4u == 0u) starts = startsOf<GLASS>(v, tile, xy);
        uint from = 0u;
        float2 on = at;
        if ((asked & ASKS_SOLID) != 0u) {
            if (one && !still) {
                const float f = past(r, t);
                on = at - f * motionAt<0>(r, at);
                on = at - f * motionAt<0>(r, on);
            } else if (!still) on = place<0, false>(v, tile, at, t, starts.own, starts.solid, starts.here, from).at;
            solid[m] = solidNearest(from, on, t);
        } else solid[m] = 0.0;
        if (half == 0u) continue;
        float2 its = float2(0.0, 1.0);
        if ((asked & ASKS_VEIL) != 0u && (word & kSees) != 0u) {
            const float2 middle = float2(xy) + 0.5;
            const float when = (float(q) + 0.5) / 4.0;
            bool is = true;
            from = 0u, on = middle;
            if (one && !still) on = middle - past(r, when) * motionAt<1>(r, middle - past(r, when) * motionAt<0>(r, middle));
            else if (!still) {
                const Hit hit = place<1, false>(v, tile, middle, when, starts.ownGlass, starts.glassy, starts.hereGlass, from);
                on = hit.at, is = hit.near != kNone;
            }
            const ViewRef o = g.views[from];
            const int3 p = clamped(on);
            const float2 near = o.near1.Load(p);
            if (is && near.x > 0.0) {
                const float2 depth = from == 0u ? g.p->depth.xy : g.p->depth.zw;
                const float raster = depthOf(near.x, g.p->range[from]);
                const float far = (raster - depth.x) / depth.y;  // one over the distance, or that
                its.x = (g.flags & PARALLEL) != 0u ? 1.0 / max(far, 1e-6) : max(far, 0.0);
                if (near.y != 0.0) its.x = nearThen(from, drawOf(near.y), float2(p.xy) + 0.5, its.x, past(o, when));
                float4 display = float4(0);
                if ((g.flags & DISPLAY_GLASS) != 0u) display = o.display.Load(p);
                its.y = layerOf(o.glass.Load(p), display).through;
            }
        }
        if ((q & 1u) == 0u) veil[q >> 1u].xy = its;
        else veil[q >> 1u].zw = its;
    }
    if ((asked & ASKS_SOLID) != 0u)
        [ForceUnroll] for (uint q = 0; q < 4u; ++q) g.solid[out + size * uint2(q & 1u, q >> 1u)] = float2(solid[2u * q], solid[2u * q + 1u]);
    if ((asked & ASKS_VEIL) != 0u) g.veil[out] = veil[0], g.veil[out + uint2(size.x, 0u)] = veil[1];
}
