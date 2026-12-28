// What a view's places have found of the light that comes to them (arrived.slang), and what those about a place lend it, as far as they
// stand for it. Of a view that knows most of it from elsewhere (engine.arrived_kept) those places lend theirs like the others and stay
// as they are themselves. The includer has surfaces.slang.
#pragma once
#include "arrived.slang"
#include "kept/asked_arrived.slang"

struct ArrivedCells {
    SurfaceCamera* camera;
    DescriptorHandle<Texture2D<uint2>> k, s;  // of the view's surfaces
    uint* found;             // kArrivedWords a cell, by rows
    uint* kept;              // of those that `asked` doesn't list, where something is known from elsewhere; null: nothing is
    uint* asked;
    uint cell;               // pixels on a cell's side

    uint2 wide() { return (uint2(camera->width, camera->height) + cell - 1u) / cell; }
    bool known(uint2 at) {
        const ArrivedAsked of = { asked, (wide() + 7u) / 8u };
        return kept != nullptr && !of.here(at);
    }
    uint* wordsOf(uint2 at) { return (known(at) ? kept : found) + kArrivedWords * (at.y * wide().x + at.x); }
    // `pixel`: Arrived's own, 0 for none.
    Arrived one(uint2 at, out uint pixel) {
        uint w[kArrivedWords];
        uint* from = wordsOf(at);
        for (uint i = 0u; i < kArrivedWords; ++i) w[i] = from[i];
        pixel = arrivedPixel(w[3]);
        return unpackArrived(w);
    }
    int2 pixelIn(uint2 at, uint pixel) { return int2(at * cell + uint2((pixel - 1u) % cell, (pixel - 1u) / cell)); }
    Surface surface(int2 p) { return unpackSurface(k.Load(int3(p, 0)), s.Load(int3(p, 0)), kFirstSurface); }
};

// At what sum of how far apart they are, against what is near, and how differently they face one says nothing of another; and how many
// cells to each side are asked. The join goes on in passes that ask cells further and further apart (kJoinStrides), each what the pass before
// has made: so an open wall, whose light hardly changes, has its rays from all over it, and a corner behind a chair its own. How far a
// place reaches says `close` alone, and that is of this frame's rays: what comes near makes it less at once.
static const float kArrivedApart = .4;
static const int kArrivedAsks = 2;
static const uint kJoins = 3u;  // gather.cpp's
static const int kJoinStrides[kJoins] = { 1, 3, 9 };
static const float kFarApart = .4;  // kArrivedApart of the passes after the first: their places lie to one side at a wall's end
// Two places that things stand equally close to are lit alike though they are apart, as all along a frame; nearer to it or farther from it
// they are not. So a step tells the less by itself, kAlong of what it would, and what `close` differs by the more: kUnlike a doubling.
static const float kAlong = .25, kUnlike = .7;
static const float kMeans = 2.0;   // so many doublings from its own, and what another has for `close` is no other view of the same: a shore, before and under the water
static const float kFarOff = .02;  // one over so many cells' widths: whether a thing is farther off than that says nothing here
static const float kStepsOut = 6.0 / kAlong;  // so many times more than along it a step out of the plane tells: a board before a wall, a seat over a floor
Arrived joinedAt(ArrivedCells of, uint2 at, out uint pixel, uint pass = 0u) {
    const Arrived mine = of.one(at, pixel);
    if (pixel == 0u) return mine;
    const int2 wide = int2(of.wide()), p = of.pixelIn(at, pixel);
    const Surface f = of.surface(p);
    const float3 here = surfacePoint(of.camera, p, f);
    const float3x3 axes = openFrame(f.normal);
    const float4 lobe = float4(mul(mine.lobe.xyz, axes), mine.lobe.w);
    Arrived o = mine;
    float close = 0.0, some = 0.0, sum = 1.0, shines = mine.lobe.w >= 0.0 ? 1.0 : 0.0;
    const int stride = kJoinStrides[pass];
    const float little = kFarOff / cellWidth(of.camera, of.cell, f.depth);
    // How close things are is what a few rays know least: one that has met none near would take what it is told for its own.
    if (pass == 0u) for (int y = -kArrivedAsks; y <= kArrivedAsks; ++y)
        for (int x = -kArrivedAsks; x <= kArrivedAsks; ++x) {
            const int2 q = int2(at) + int2(x, y);
            if (any(q < 0) || any(q >= wide)) continue;
            uint* w = of.wordsOf(uint2(q));
            if (arrivedPixel(w[3]) == 0u) continue;
            const int2 there = of.pixelIn(uint2(q), arrivedPixel(w[3]));
            const Surface other = of.surface(there);
            const float3 apart = surfacePoint(of.camera, there, other) - here;
            if (dot(f.normal, other.normal) < .9 || abs(dot(apart, f.normal)) > .2 * length(apart)) continue;
            const float its = arrivedClose(w[2]), alike = saturate(1.0 - abs(log2((its + little) / (mine.close + little))) / kMeans);
            close += alike * its, some += alike;
        }
    if (pass == 0u) o.close = close / some;
    for (int y = -kArrivedAsks; y <= kArrivedAsks; ++y)
        for (int x = -kArrivedAsks; x <= kArrivedAsks; ++x) {
            const int2 q = int2(at) + int2(x, y) * stride;
            if (all(int2(x, y) == 0) || any(q < 0) || any(q >= wide)) continue;
            uint which;
            Arrived a = of.one(uint2(q), which);
            if (which == 0u) continue;
            const int2 there = of.pixelIn(uint2(q), which);
            const Surface other = of.surface(there);
            const float unlike = kUnlike * abs(log2((a.close + little) / (o.close + little)));
            a.close = kAlong * max(a.close, o.close);
            const float3 apart = surfacePoint(of.camera, there, other) - here;
            const float limit = pass == 0u ? kArrivedApart : kFarApart;
            const float far = max(standsFor(a, apart + f.normal * (dot(apart, f.normal) * kStepsOut), f.normal, other.normal, limit) - unlike / limit, 0.0);
            const float by = far * far;
            if (by <= 0.0) continue;
            sum += by, o.matte += by * matteAt(a, other.normal, f.normal);
            if (mine.lobe.w >= 0.0 && a.lobe.w >= 0.0) shines += by, o.gloss += by * glossAt(a, other.normal, lobe);
            const float3x3 back = mul(openFrame(other.normal), transpose(axes));
            for (uint c = 0u; c < kArrivedWays; ++c) {
                const float3 along = mul(back, cellWay(c));
                o.way[c] += by * a.way[arrivedCell(normalize(float3(along.xy, max(along.z, 1e-3))))];
            }
        }
    o.matte /= sum, o.gloss = mine.lobe.w >= 0.0 ? o.gloss / shines : o.matte;
    for (uint c = 0u; c < kArrivedWays; ++c) o.way[c] /= sum;
    return o;
}
