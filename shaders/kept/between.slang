//! targets spirv
// engine.light_span's second question, of what a lamp sends: whether anything goes by wholly between the two instants. Where both say that all of a
// lamp arrives, or that none does, nothing of them tells of a tooth that has gone on by one pitch, or of a door that was open meanwhile. So a
// few places of a tile are asked again at an instant between them, each where its thing stands then, by one ray: one that finds
// what neither of the two has shows that something passed, and the tile is marked like one where the two differ.
#include "there.slang"
#include "../shadows/trace.slang"

struct Span {
    uint nodes, round;
    uint reach, seeds;
    float differs;
    uint places;           // of a tile, at each instant
    uint pad1, pad2;
    Finder find;           // its keys: 0 the other one, 1 this one, and from 2 on the instants between
};
struct Push {
    Span* f;
    Tables* t;             // key 0: the other one's light; key 1: this one's own
    ShadowFrame* frame;    // of up to three of the lamps, as they and all that is in their way stand at the instant
    uint* map;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    CastScene scene, glass;
    uint key, node;        // the instant's, among the Finder's keys; and which of its nodes `frame` is of
};
[[vk::push_constant]] ConstantBuffer<Push> g;
static const uint kFindAt = 32u;
Finder* finder() { return (Finder*)(uint64_t(g.f) + kFindAt); }
uint2 size() { return uint2(finder()->camera.width, finder()->camera.height); }
uint2 tiles() { return (size() + 7u) / 8u; }

static const float kAll = .995, kNone = .005;  // a share that is all of a lamp, and none of it

float ownShare(Finder* find, uint at, uint lamp) {
    const uint node = lamp / kLampsOfNode;
    const uint4 w = g.t->key[1].lamps[at * find->stride[1] + (node < 2u ? 0u : 1u + (node - 2u) / 4u)];
    return float((node < 2u ? w[2u + node] : w[(node - 2u) & 3u]) >> 10u * (lamp % kLampsOfNode) & 1023u) * (1.0 / 1023.0);
}
// The n-th point of a lamp, by its two coordinates evenly over it: over the disc that a sun or a ball is, or a panel's half sides.
CastPoint pointAt(uint kind, uint n) {
    CastPoint a = {};
    const float2 u = frac(float2(.5) + float(n & 1023u) * float2(.754877666, .569840291));
    if (kind == kCastSun || kind == kCastBall) {
        float2 turn;
        sincos(6.28318531 * u.x, turn.y, turn.x);
        a.lamp = turn * sqrt(u.y);
    } else {
        a.lamp = u * 2.0 - 1.0;
    }
    return a;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csBetween(uint3 tile : SV_DispatchThreadID) {
    const uint2 wide = tiles();
    if (any(tile.xy >= wide)) return;
    Span* f = g.f;
    Finder* find = finder();
    ShadowFrame* frame = g.frame;
    const uint word = tile.y * wide.x + tile.x, held = g.map[word];
    uint lamps = 0u;  // those of this node that nothing has marked yet, by their place there: which of the picture's each is
    uint which[kLampsOfNode] = { 0u, 0u, 0u };
    for (uint lamp = 0; lamp < kLampsOfNode * f->nodes; ++lamp) {
        const uint part = partOf(find, g.key, lamp);
        if (part == kNoPart || part / kLampsOfNode != g.node || (held >> lamp & 1u) != 0u || partOf(find, 0u, lamp) == kNoPart) continue;
        lamps |= 1u << part % kLampsOfNode, which[part % kLampsOfNode] = lamp;
    }
    if (lamps == 0u) return;
    const uint turn = tile.x * 13u + tile.y * 41u + (g.key - 2u) * f->places;
    uint found = 0u;
    for (uint n = 0; n < f->places; ++n) {
        const uint q = (turn + n) * 29u & 63u;
        const uint2 px = tile.xy * 8u + uint2(q & 7u, q >> 3);
        if (any(px >= size())) continue;
        const int2 p = int2(px);
        const uint2 k = g.k.Load(int3(p, 0));
        if (k.y >> 28 == 0u) continue;
        const Surface s = unpackSurface(k, g.s.Load(int3(p, 0)), kFirstSurface);
        if (!s.lit) continue;
        const Whose whose = whoseIs(find, g.t, s.triangle);
        const float3 here = surfacePoint(&find->camera, p, s);
        const Found other = foundIn(find, g.t, 0u, whose, here, s.flat);
        if (!other.some) continue;
        float3 at = here, flat = s.flat;
        if (!thereIn(find, g.t, g.key, whose, at, flat)) continue;
        Spot spot = {};
        spot.at = at, spot.flat = flat, spot.normal = flat;
        const float3 large = max(abs(at), abs(here));
        spot.off = max(kBits * max(large.x, max(large.y, max(large.z, s.depth))), s.lift * find->camera.pixel * (find->camera.perspective != 0.0 ? s.depth : 1.0));
        spot.lift = flat * spot.off;
        const uint pixel = pixelIn(size().x, px);
        for (uint m = lamps & ~found; m != 0u; m &= m - 1u) {
            const uint j = firstbitlow(m), lamp = which[j];
            const float own = ownShare(find, pixel, lamp), then = lampThere(find, g.t, 0u, other, partOf(find, 0u, lamp));
            const bool all = min(own, then) > kAll, none = max(own, then) < kNone;
            if (!all && !none) continue;
            Asked o = {};
            ask<Asks::Both, false>(g.scene, g.glass, frame, j, spot, pointAt(frame->lamp[j].kind, turn + n), o);
            if (o.sent > 0.0 && (all ? o.arrived < .5 * o.sent : o.arrived > .5 * o.sent)) found |= 1u << j;
        }
    }
    uint bits = 0u;
    for (uint m = found; m != 0u; m &= m - 1u) bits |= 1u << which[firstbitlow(m)];
    if (bits != 0u) InterlockedOr(g.map[word], bits);
}
