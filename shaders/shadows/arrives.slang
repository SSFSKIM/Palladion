// How much of a lamp's light arrives at a surface: what every shading of a surface multiplies the lamp by. The includer
// has view3d/surfaces.slang's Surface already.
#pragma once
struct LampShare {  // one engine.lamp_shares' product
    uint* rest;                               // of pixels' other surfaces, by Surface::index
    DescriptorHandle<Texture2D<uint>> first;  // of their first
};
// shadows.h's LampShares, whose `fill` writes it.
struct LampShares {
    uint where[2];  // eight bits a lamp: 0 for one that does not cast, else 1 + 3 times its product's place + its own in that
    uint room;      // records of `rest`
    uint pad;
    LampShare part[8];
};
// Of a word asked at half the view's size: an edge crosses its place that is narrower than two such, so what it tells holds
// for no pixel in it. (All ones: nothing was asked, and all arrives.)
bool narrowIn(uint word) { return word >> 30 == 3u && word != ~0u; }
// A reader takes a lamp's place out of LampShares::where (`word`: its where[lamp >> 2]) and, where that is not 0 and the surface is
// lit, the product and the share it names; elsewhere all of the light arrives. It reads those words alone and copies no table.
uint lampPlace(uint word, uint lamp) { return word >> (8u * (lamp & 3u)) & 255u; }
// `share`: part[(place - 1) / 3].
float lampArrives(LampShare share, uint room, uint place, int2 p, Surface s) {
    uint w = ~0u;
    if (s.index == kFirstSurface) w = share.first.Load(int3(p, 0));
    else if (s.index < room) w = share.rest[s.index];
    return float(w >> (10u * ((place - 1u) % 3u)) & 1023u) * (1.0 / 1023.0);
}
