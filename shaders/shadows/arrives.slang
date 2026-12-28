// How much of a lamp's light arrives at a surface: what every shading of a surface multiplies the lamp by. The includer
// has view3d/surfaces.slang's Surface already.
#pragma once
// Of a lamp that a surface doesn't face none is asked, and none of its light is there to be shaded: its share is said to be nearly whole
// by this number of ten bits, which tells a view that takes its light from another's (from_first.slang) that nobody knows it. A
// neighbour just round the edge of a thin thing may face the lamp, and stand in full shadow.
static const uint kNotAskedBits = 1022u;
static const float kNotAsked = float(kNotAskedBits) * (1.0 / 1023.0);
bool3 notAsked(uint w) { return bool3((w & 1023u) == kNotAskedBits, (w >> 10 & 1023u) == kNotAskedBits, (w >> 20 & 1023u) == kNotAskedBits); }
// What was found of a lamp, which must not be taken for that number.
float3 shareSaid(float3 v) { return select(uint3(saturate(v) * 1023.0 + 0.5) == kNotAskedBits, float3(1.0), v); }
float shareSaid(float v) { return shareSaid(float3(v)).x; }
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
// A reader takes a lamp's place out of LampShares::where (`word`: its where[lamp >> 2]) and, where that is not 0 and the surface is
// lit, the product and the share it names; elsewhere all of the light arrives. It reads those words alone and copies no table.
uint lampPlace(uint word, uint lamp) { return word >> (8u * (lamp & 3u)) & 255u; }
// Where one lamp's shares lie, of one that casts: `share` is part[(place - 1) / 3].
struct LampShareAt {
    LampShare from;
    uint shift, room;  // records of `rest`
    float part(uint w) { return float(w >> shift & 1023u) * (1.0 / 1023.0); }
    float first(int2 p) { return part(from.first.Load(int3(p, 0))); }  // a pixel's first surface's
    float at(int2 p, Surface s) { return s.index == kFirstSurface ? first(p) : s.index < room ? part(from.rest[s.index]) : 1.0; }
};
LampShareAt shareOf(LampShare share, uint room, uint place) {
    const LampShareAt o = { share, 10u * ((place - 1u) % 3u), room };
    return o;
}
float lampArrives(LampShare share, uint room, uint place, int2 p, Surface s) { return shareOf(share, room, place).at(p, s); }
