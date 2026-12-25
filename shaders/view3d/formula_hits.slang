// Moves the hits of a view's pixels on surfaces given as a formula onto the formula itself (surface_place.slang), a dispatch for
// each kernel that answers, over the tiles of formula_tiles.slang. What it leaves in engine.surfaces: the shading normal is the
// formula's at the place that the pixel's line of sight meets; the triangle, its plane and the depth on it stay what the raster
// and the rays have. So a ray starts where it always did, on the triangles that it may meet, and Surface::lift says how much
// further off them, as they are further off the surface that is shaded.
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#include "surfaces.slang"
#include "surface_place.slang"
#include "formula_table.slang"
#include "moved_place.slang"
#include "formula_place.slang"

struct Hits {
    Shaded* shaded;      // a SurfaceCamera follows its step's record
    FormulaTable table;
    uint* lists;
    uint4* rest;
    uint* moved;
    uint lists_count, room;
    uint asks, list;     // the kernel's number, and whose tiles it takes
    DescriptorHandle<RWTexture2D<uint2>> k;
    DescriptorHandle<RWTexture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
};
[[vk::push_constant]] ConstantBuffer<Hits> g;

struct Formula : ISurfacePlace {
    FormulaRange* of;
    SurfacePlace place(float2 uv, uint moment) {
        uint* words = (uint*)g.table.all;
        return formulaPlace(uv, (float*)(words + of->leaves + moment * of->stride), words + of->aux);
    }
};

// Two steps bring all but some thousandths of a coarse sea's hits onto it, and the second is only taken where the first was
// not enough: on a grid as fine as the pixels one hit in four hundred asks for it.
static const uint kSteps = 2u;

// How far a triangle is off the surface that its corners' normals bend it to, at most and about: an eighth of the bend along
// an edge.
float bendOf(Corners t, Placed place) {
    const float3 na = words3(t.vertices + 6u * t.at.x + 3), nb = words3(t.vertices + 6u * t.at.y + 3), nc = words3(t.vertices + 6u * t.at.z + 3);
    const float3 most = float3(abs(dot(t.pb - t.pa, nb - na)), abs(dot(t.pc - t.pb, nc - nb)), abs(dot(t.pa - t.pc, na - nc)));
    return max(most.x, max(most.y, most.z)) / 8.0 * max(length(place.x), max(length(place.y), length(place.z)));
}

// Whether the normals that a pixel's samples see on the triangles are some two degrees apart, or more: their mean, which was
// drawn, is then off the one at the surface's point.
bool parted(Surface f, Corners t, Placed stand, float3 shares) {
    float3 w = max(shares, 0.0);
    w /= max(w.x + w.y + w.z, 1e-30);
    const float3 off = f.normal - normalize(stand.normal(t.normal(w))) * (t.front == stand.mirrored ? -1.0 : 1.0);
    return dot(off, off) > 1e-3;
}

float2 gridPlace(FormulaRange* of, uint corner) { return float2(corner % of->across, corner / of->across); }

void moveOnto(int2 p, inout uint2 k, inout uint2 s, uint index, uint moved) {
    const Surface f = unpackSurface(k, s, index);
    const Chunk chunk = chunkOf(g.shaded, f.triangle);
    FormulaRange* of = g.table.of(chunk);
    if (of == nullptr || of->asks != g.asks) return;
    const Placed stand = placeOf(chunk);
    const Corners t = cornersOf(f.triangle, chunk, stand);
    const float2 px = float2(p) + f.place;
    const float3 shares = t.shares(px, pictureSize());
    const float2 a = gridPlace(of, t.at.x), b = gridPlace(of, t.at.y) - a, c = gridPlace(of, t.at.z) - a;

    SurfaceCamera* camera = (SurfaceCamera*)(g.shaded->step + 1);
    const float3 aside = camera->across * px.x + camera->down * px.y;
    const bool deep = camera->perspective != 0.0;
    const Line sight = { camera->origin + (deep ? 0.0 : aside), camera->ahead + (deep ? aside : 0.0) };

    const float2 cell = (of->range.zw - of->range.xy) / float2(of->across - 1u, of->down - 1u);
    const float2 uv = clamp(of->range.xy + (a + b * shares.y + c * shares.z) * cell, min(of->range.xy, of->range.zw), max(of->range.xy, of->range.zw));
    const float pixel = surfacePixel(camera, f);
    // Its normals are cross(u, v) and are turned to the camera with the corners' (find_surfaces.slang, normalOf).
    const float side = (t.front == stand.mirrored ? -1.0 : 1.0) * stand.side;
    MayMove may;
    may.low = min(of->range.xy, of->range.zw), may.high = max(of->range.xy, of->range.zw);
    // As far as its triangle is long, or a hundredth of the way to it.
    const float3 ab = stand.way(t.pb - t.pa), ac = stand.way(t.pc - t.pa);
    may.aside = abs(cell) * 2.0, may.along = max(.01 * f.depth, sqrt(max(dot(ab, ab), dot(ac, ac)))), may.pixel = pixel, may.side = side;
    Stood<Formula> surface = { { of }, stand };
    const MovedHit hit = movedHit<Stood<Formula>>(surface, of->moment, sight, uv, f.depth, may, kSteps);
    if (hit.what == HitIs::Triangles) return;

    const float off = max(bendOf(t, stand), abs(dot(sight.way, f.flat) * (hit.t - f.depth)));
    float3 normal = normalize(hit.normal * (side / max(max(abs(hit.normal.x), abs(hit.normal.y)), max(abs(hit.normal.z), 1e-30))));
#ifndef FORMULA_TAPE  // which a preview draws by, for speed
    if (parted(f, t, stand, shares)) {
        float3 sum = normal;
        // The surface turns by some degrees inside the pixel: the mean of its normals at the middle and at the highest and the
        // lowest sample, as the drawn one is the mean of the samples' own, or what is smaller than a pixel would flicker.
        for (uint i = 0u; i < 4u; i += 3u) {
            if ((f.samples >> i & 1u) == 0u) continue;
            const float3 to = t.shares(float2(p) + kSurfaceSamples[i], pictureSize()) - shares;
            const SurfacePlace at = surface.place(clamp(hit.uv + (b * to.y + c * to.z) * cell, may.low, may.high), of->moment);
            const float3 n = cross(at.u, at.v) * side;
            if (dot(n, n) > 0.0 && dot(n, n) < 1e30) sum += normalize(n);
        }
        if (dot(sum, sum) > .01) normal = normalize(sum);
    }
#endif
    if (hit.what == HitIs::Moved && hit.t < f.depth) k.x = asuint(hit.t);
    s.x = withNormal(s.x, normal, liftFor(off / pixel));
    if (of->follows == 0u) return;
    const float2 to = (hit.uv - of->range.xy) / cell - a;
    const float turn = 1.0 / (b.x * c.y - b.y * c.x);
    g.moved[moved] = packMoved(float2(to.x * c.y - to.y * c.x, b.x * to.y - b.y * to.x) * turn);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csFormulaHits(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    const uint at = group.x + kHitAcross * group.y;
    if (at >= g.lists[kHitHead * g.list + 3u]) return;
    const uint tile = g.lists[kHitHead * g.lists_count + g.list * g.room + at];
    const uint2 xy = uint2(tile & 0xffffu, tile >> 16) * 8u + lane.xy, size = uint2(pictureSize());
    if (any(xy >= size)) return;
    const int2 p = int2(xy);
    uint2 k = g.k.Load(p), s = g.s.Load(p);
    const uint count = k.y >> 28;
    if (count == 0u) return;
    const uint2 had = s;
    const uint depth = k.x;
    const uint first = count > 1u ? g.more.Load(int3(p, 0)) : 0u;
    for (uint i = 0u; i < count; ++i) {
        if (i == 0u) {
            moveOnto(p, k, s, kFirstSurface, xy.y * size.x + xy.x);
            if (any(s != had)) g.s.Store(p, s);
            if (k.x != depth) g.k.Store(p, k);
            continue;
        }
        const uint index = first + i - 1u;
        uint4 r = g.rest[index];
        uint2 rk = r.xy, rs = r.zw;
        moveOnto(p, rk, rs, index, size.x * size.y + index);
        if (rk.x != r.x) g.rest[index].x = rk.x;
        if (any(rs != r.zw)) g.rest[index].zw = rs;  // or it is another kernel's, which writes it now
    }
}
