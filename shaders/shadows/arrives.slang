// How much of a lamp's light arrives at a surface: what every shading of a surface multiplies the lamp by. The includer
// has view3d/surfaces.slang's Surface already.
#pragma once
struct LampShare {  // one engine.lamp_shares' product
    uint* rest;                               // of pixels' other surfaces, by Surface::index
    DescriptorHandle<Texture2D<uint>> first;  // of their first
};
// shadows.h's LampShares, whose `fill` writes it.
struct LampShares {
    uint where;  // four bits a lamp: 0 for one that does not cast, else 1 + 3 times its product's place + its own in that
    uint room;   // records of `rest`
    LampShare part[3];
};
// Where one lamp's lie. Compared and not indexed: an array indexed by what a kernel works out lies in its slowest memory, and
// everything read by it waits for that.
struct LampShareAt {
    LampShare from;
    uint shift, room;
    float first(int2 p) { return part(from.first.Load(int3(p, 0))); }  // a pixel's first surface's
    float at(int2 p, Surface s) {
        if (s.index == kFirstSurface) return first(p);
        return s.index < room ? part(from.rest[s.index]) : 1.0;
    }
    float part(uint w) { return float(w >> shift & 1023u) * (1.0 / 1023.0); }
};
// `at`: LampShares::where's, not 0.
LampShareAt shareOf(LampShares v, uint at) {
    const uint k = (at - 1u) / 3u;
    LampShareAt o;
    o.from = v.part[0];
    if (k == 1u) o.from = v.part[1];
    if (k == 2u) o.from = v.part[2];
    o.shift = 10u * (at - 1u - 3u * k), o.room = v.room;
    return o;
}
// 1: all of it, as of a lamp that does not cast. `lamp`: its place in the frame's list.
float lampArrives(LampShares v, int2 p, Surface s, uint lamp) {
    const uint at = v.where >> (4u * lamp) & 15u;
    return at == 0u || !s.lit ? 1.0 : shareOf(v, at).at(p, s);
}
