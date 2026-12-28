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

// How much one place's light says of another's, by this frame's rays alone: what comes near a place makes it say less at once. Three things
// part them, whose sum may be kArrivedApart: how differently they face; how far apart they are against how near things stand (Ward); and
// how differently near things stand to the two. All along a frame, a skirting board or a table's edge the light is alike and so is `close`,
// and across it neither: so a step in their plane tells but kAlong of what it would by itself, and a doubling of `close` kUnlike. A step
// out of the plane tells six times more: a board before a wall, a seat over a floor.
//
// Each of kJoins passes asks kArrivedAsks cells to each side, further and further apart (kJoinStrides), of what the pass before has made:
// an open wall has its rays from all over it, and a corner behind a chair its own.
static const float kArrivedApart = .4;
static const float kAlong = .1, kUnlike = .7, kStepsOut = 6.0 / kAlong;
static const int kArrivedAsks = 2;
static const uint kJoins = 3u;  // gather.cpp's
static const int kJoinStrides[kJoins] = { 1, 3, 9 };
static const float kMeans = 2.0;   // so many doublings from its own, and another's `close` is no other view of the same: a shore, before and under the water
static const float kFarOff = .02;  // one over so many cells' widths: whether a thing is farther off than that says nothing here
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
            const float its = unpackHalf2(w[2]).x, alike = saturate(1.0 - abs(log2((its + little) / (mine.close + little))) / kMeans);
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
            const float far = max(standsFor(a, apart + f.normal * (dot(apart, f.normal) * kStepsOut), f.normal, other.normal, kArrivedApart) - unlike / kArrivedApart, 0.0);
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
