// A see-through fragment of a pixel, from the place of its four words (fragments.slang) in gRes.nodes.
#pragma once
#include "fragments.slang"
struct Seen {
    float z;
    float2 slope;
    uint id, rg, ba;  // as Frag's
    uint mask;
};
uint* seenPool() { return gRes.nodes + placeWords(gScene.step[0].size.xy); }
uint seenNear(int2 p, uint k) { return placeAt(cellOf(uint2(p), gScene.step[0].size.x), k); }
uint seenNext(uint link) { return seenPool()[8u * (link - 1u)]; }
uint seenFar(uint link) { return placeWords(gScene.step[0].size.xy) + 8u * link - 4u; }
Seen seenAt(uint place) {
    Seen o;
    const uint4 v = *(uint4*)(gRes.nodes + place);
    o.mask = v.x & 15u;
    o.z = asfloat(v.y), o.id = v.x & 0xffff0000u;
    float alpha;
    if ((v.x & kCard) != 0u) {
        o.slope = gScene.draws[gScene.draws[v.x >> 16].meta.w].mvp[3].xy;  // tier1_card.slang's cardDepth
        o.id |= v.z & 0xffffu, alpha = h2f(v.z >> 16);
    } else {
        o.slope = unpackSlopes(o.z, v.z), alpha = gScene.draws[v.x >> 16].base.a * shareOf(v.x);
    }
    const float3 c = unpackLight(v.w) * alpha;
    o.rg = packHalf2(c.r, c.g), o.ba = packHalf2(c.b, alpha);
    return o;
}
