// What stands before copies of flat pictures, and what parts them, at moments of the shutter (cpp's view3d/crowd_hides.cpp): a
// part of shutter.slang (HIDES), searched for as the picture's kernels search for what they show.
//
// Of each pixel of the frame and each slice of the shutter two depths of what is solid, one in the middle of either half, each at
// another of the pixel's four places: the raster's then, nearer is more, 0 where nothing is. Behind those the depths of what is
// seen through, of the slices' middles, two in one.
static const uint kSlices = 4u;

namespace solid {
#include "../view3d/surfaces.slang"
}
// The view's surfaces, behind the PosedRef: of a pixel what every one of its samples has, for things keep one depth a pixel. By
// that alone something that crosses a slanted surface, or lies behind a fence, would be hidden by whole pixels.
struct SolidsRef {
    uint4* rest;
    float2 depth;  // the raster's depth at a distance d: x + y / d
    solid::SurfaceCamera camera;
    uint2 pad;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
};
// The raster's depth at a place of the view of what the sample there shows, on that surface's own plane; 0 where it shows nothing.
float solidAt(float2 at) {
    SolidsRef* r = (SolidsRef*)((PosedRef*)(g.views + 2u) + 1u);
    const int2 on = clamp(int2(floor(at)), int2(0), int2(g.p->size) - 1);
    const uint sample = placeNear(at);
    const uint2 first = r->k.Load(int3(on, 0));
    const uint n = first.y >> 28;
    if (n == 0u) return 0.0;
    solid::Surface s = solid::unpackSurface(first, r->s.Load(int3(on, 0)), solid::kFirstSurface);
    if ((s.samples >> sample & 1u) == 0u) {
        const uint more = n > 1u ? r->more.Load(int3(on, 0)) : 0u;
        uint i = 1u;
        for (; i < n; ++i) {
            const uint4 e = r->rest[more + i - 1u];
            s = solid::unpackSurface(e.xy, e.zw, more + i - 1u);
            if ((s.samples >> sample & 1u) != 0u) break;
        }
        if (i >= n) return 0.0;
    }
    const float3 across = r->camera.across, down = r->camera.down, way = r->camera.ahead + at.x * across + at.y * down;
    const float2 off = float2(on) + s.place - at;
    const float mine = dot(s.flat, way), its = dot(s.flat, way + off.x * across + off.y * down);
    // One over the distance goes evenly on a plane. One that is seen from its edge keeps about what it has.
    return r->depth.x + r->depth.y / s.depth * (its < -1e-6 * length(way) ? clamp(mine / its, 0.5, 2.0) : 1.0);
}
// The depth at the moment t of what the view shows of a thing at a place, z deep.
float depthThen(PosedRef q, uint set, float2 at, float z, float t) {
    return posesIn(set) > 1u && !bends(set) ? goes(poseAt(rowsOf(q.posed), set, t), at, z).z : z;
}
float solidThen(uint tile, float2 x, float t, float2 here, inout Last last) {
    const ViewRef r = g.views[0];
    const PosedRef q = posedOf(0);
    if ((g.kinds[tile] & (kOne | kHeld)) != 0u) {  // the view at the place that comes here, where a surface has all that is about it
        const float2 at = x - past(r, t) * here;
        const Shown s = shownAt<0>(r, q, int2(floor(at)));
        const float z = s.set == kNothing ? 0.0 : solidAt(at);
        return z > 0.0 && s.has(at) ? depthThen(q, s.set, at, z, t) : z;
    }
    uint k = 0u;
    float hider;
    const Found f = seenAt(k, tile, x, t, true, last, hider);
    if (!f.any) return 0.0;
    if (k != 0u) return f.depth;  // of the layer behind the view's surfaces
    const Shown s = shownAt<0>(r, q, int2(floor(f.at)));
    const float z = solidAt(f.at);
    // Of what a nearer thing leaves free nobody knows whose it is, and it stays as deep as the view has it.
    return z <= 0.0 || !s.has(f.at) ? z : bends(s.set) ? f.depth + z - s.z : depthThen(q, s.set, f.at, z, t);
}
float glassThen(uint tile, float2 x, float t, float2 here, inout Last last) {
    const ViewRef r = g.views[0];
    const PosedRef q = posedOf(0);
    if ((g.kinds[tile] & (kOne | kHeld)) != 0u) {
        const float2 at = x - past(r, t) * here;
        const Shown s = shownAt<1>(r, q, int2(floor(at)));
        return s.set == kNoLayer ? 0.0 : depthThen(q, s.set, at, s.z, t);
    }
    float hider;
    const Found f = search<1>(0u, slotOf(0, 1, 0, tile), x, t, false, last, hider);
    return f.any ? f.depth : 0.0;
}

groupshared uint sharedLeast[kSlices], sharedMost[kSlices];
[shader("compute")]
[numthreads(8, 8, 1)]
void csHides(uint3 id : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint i : SV_GroupIndex) {
    if (i < kSlices) sharedLeast[i] = ~0u, sharedMost[i] = 0u;
    GroupMemoryBarrierWithGroupSync();
    const bool layered = (g.p->flags & LAYERED) != 0u;
    const uint2 size = g.p->size - 2u * g.p->margin;
    if (all(id.xy < size)) {
        const uint2 xy = id.xy + g.p->margin, of = xy / kTile;
        const uint tile = of.y * g.p->tiles.x + of.x;
        const bool one = (g.kinds[tile] & kOne) != 0u, sees = layered && (g.kinds[tile] & kSees) != 0u;
        const float2 at = float2(xy) + 0.5;
        float2 here = float2(0.0), glassHere = float2(0.0);
        if (one) here = oneMotion<0>(tile, at);
        if (one && sees) glassHere = oneMotion<1>(tile, at);
        Last last[2] = { none(), none() }, lastGlass = none();  // of either half's places
        float4 glass = float4(0.0);
        [loop] for (uint s = 0; s < kSlices; ++s) {
            float2 z;
            [loop] for (uint h = 0; h < 2u; ++h) {
                const uint place = (s & 1u) == 0u ? 3u * h : 1u + h;  // two that lie across from one another
                const float d = max(solidThen(tile, float2(xy) + kPlaces[place], (float(s) + 0.5 * float(h) + 0.25) / float(kSlices), here, last[h]), 0.0);
                if (h == 0u) z.x = d;
                else z.y = d;
            }
            g.then[id.xy + size * uint2(s & 1u, s >> 1u)] = z;
            InterlockedMin(sharedLeast[s], asuint(min(z.x, z.y)));
            InterlockedMax(sharedMost[s], asuint(max(z.x, z.y)));
            if (sees) glass[s] = glassThen(tile, at, (float(s) + 0.5) / float(kSlices), glassHere, lastGlass);
        }
        if (layered) {
            g.then[id.xy + size * uint2(0u, 2u)] = glass.xy;
            g.then[id.xy + size * uint2(1u, 2u)] = glass.zw;
        }
    }
    GroupMemoryBarrierWithGroupSync();
    const uint2 squares = (size + 7u) / 8u;
    if (i < kSlices && all(gid.xy < squares)) g.about[(i * squares.y + gid.y) * squares.x + gid.x] = float2(asfloat(sharedLeast[i]), asfloat(sharedMost[i]));
}
