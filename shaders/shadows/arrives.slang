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
// 1: all of it, as of a lamp that does not cast. `lamp`: its place in the frame's list.
float lampArrives(LampShares v, int2 p, Surface s, uint lamp) {
    const uint at = v.where >> (4u * lamp) & 15u;
    if (at == 0u || !s.lit) return 1.0;
    const LampShare share = v.part[(at - 1u) / 3u];
    uint w = ~0u;
    if (s.index == kFirstSurface) w = share.first.Load(int3(p, 0));
    else if (s.index < v.room) w = share.rest[s.index];
    return float(w >> (10u * ((at - 1u) % 3u)) & 1023u) * (1.0 / 1023.0);
}
