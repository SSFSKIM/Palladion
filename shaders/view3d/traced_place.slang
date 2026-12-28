// The light that comes to one place other than from its lamps (arrived.slang says of it what it is), by whole paths: some ways by the
// cosine and, where the place has a gloss that is kept, as many by its own lobe, and along each all that comes, as traced_walk.slang
// follows it. A way that meets a lamp brings nothing of that lamp's: what a lamp gives the place is found by who shades it.
//
// Where the places come from is the includer's: a view's cells (traced_arrived.slang), or any list of them. It has traced_walk.slang.
#pragma once
#include "sky/parts.slang"
#include "along.slang"
#include "arrived.slang"

struct AskedPlace {
    float3 from;           // where its rays start: as far above the triangle as keeps them from meeting it
    float3 axis;           // its smooth normal, and
    float3 flat;           // the triangle's, both to the side that is lit
    float3 across, down;   // two sides about `from`, all over which they start; 0: from there alone
    uint moment;           // of the frame's (TracedFrame)
    uint seed;             // its own
    float least;           // nothing counts as nearer: arrived.slang's cellWidth
    bool lobed;            // `ways` is a lobe about `axis` that is kept
    Ways ways;             // its `mirrored` is 1
    float4 lobe;           // the same as Arrived::lobe has it
};
// The lobe of a surface that has one to keep, for its eye. `s` is about the smooth normal.
void withLobe(inout AskedPlace v, Scattering s, Lobe lobe) {
    v.lobed = s.width >= kArrivedGlossy && any(s.f0 > 0.0);
    v.ways = waysOf(s, lobe), v.ways.mirrored = 1.0;
    const Along along = alongLobe(s.normal, s.toEye, s.width);
    v.lobe = float4(mul(openFrame(v.axis), along.way), along.sharp);
}

// One path after another: as one ends the next begins, and the threads beside this one need not wait for the longest of each.
Arrived arrivedAt(AskedPlace v, uint ways) {
    const float3x3 axes = openFrame(v.axis);
    TracedMoment* now = &g.frame->moment[min(v.moment, g.frame->steps - 1u)];
    Arriving sum = {};
    const uint all = v.lobed ? 2u * ways : ways;
    uint n = 0u;
    bool begins = true;
    Walk w;
    Hit h;
    float3 way = 0.0;
    float mirrored = 0.0, far = 0.0;
    while (n < all) {
        const bool lobed = n >= ways;
        bool over = false;
        if (begins) {
            w = {};
            w.path.numbers = { lobed ? n - ways : n, seedOf(v.seed, lobed ? 5u : 4u) };
            w.path.moment = now, w.path.bit = now->bit;
            const float2 of = w.path.numbers.pair(kSpot), at = w.path.numbers.pair(kLens) - .5;
            w.from = v.from + v.across * at.x + v.down * at.y;
            w.end = 1e6, w.part = 1.0, w.step = 1u;
            float3 to;
            if (lobed) {
                over = !taken(v.ways, float3(of, 0.0), to);
                const Sends sends = sendsAlong(v.ways, to);
                over = over || !(sends.density > 0.0);
                mirrored = over ? 0.0 : dot(sends.mirrored, float3(1.0 / 3.0)) / sends.density;
                w.glint = 1.0, w.spread = v.ways.width;
            } else {
                const float r = sqrt(of.y), turn = 2.0 * kLampPi * of.x;
                to = mul(float3(r * cos(turn), r * sin(turn), sqrt(max(1.0 - of.y, 0.0))), axes);
                w.spread = 1.0;
            }
            // What comes from under the triangle's own plane comes along it, and is told of as from there.
            w.way = above(to, v.flat), w.towards = w.way, way = mul(axes, to);
        }
        if (!over) {
            const uint does = follow(w, h);
            if (begins) far = h.far < 1e9 ? max(h.far, v.least) : 0.0;
            begins = false;
            if (does == kGoesOn) continue;
        }
        const float3 light = over ? 0.0 : select(isfinite(w.found.light), w.found.light, 0.0);
        if (!lobed) sum.byCosine(way, light, far);
        else if (!over) sum.byLobe(way, light, mirrored);
        ++n, begins = true;
    }
    return sum.mean(v.lobe);
}
