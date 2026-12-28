// A see-through fragment of a pixel, from the place of its four words (fragments.slang) in gRes.nodes.
#pragma once
#include "fragments.slang"
struct Seen {
    float z;
    float2 slope;
    uint id, rg, ba;  // as Frag's, whose alpha has the sign where the colour is shown as it is though its draw sends light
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
    float3 c;
    if ((v.x & kCard) != 0u) {
        o.slope = gScene.draws[cardOf(v.x >> 16).look.meta.w].mvp[3].xy;  // tier1_card.slang's cardDepth
        o.id |= v.z & 0xffffu, alpha = h2f(v.z >> 16), c = unpackCardLight(v.x, v.w);
    } else {
        o.slope = unpackSlopes(o.z, v.z), alpha = opacityOf(v.x), c = unpackLight(v.w);
    }
    c *= alpha;
    o.rg = packHalf2(c.r, c.g), o.ba = packHalf2(c.b, alpha) | ((v.x & kCard) == 0u && isShown(v.w) ? 1u << 31 : 0u);
    return o;
}
