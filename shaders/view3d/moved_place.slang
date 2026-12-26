// Where a hit was moved to on a surface given as a formula (formula_hits.slang), for what reads u and v there: a pixel's first
// surface under its number, and the others under Surface::index after all of those. In shares of the triangle that the surface
// names, whose corners lie a cell of the surface's grid apart: how much greater those of its second and third corner are there
// than at the surface's point, two halves (from the nearest place within a cell of the triangle, if that lies further off, as it
// may where one triangle stands for several). So the word is off by a thousandth of the way that the hit went, and not by a part
// of a triangle that may be as large as the picture. 0: the surface was not asked for such a place, and its triangle says all.
// The includer has surfaces.slang.
#pragma once
#include "half16.slang"
float2 startOf(float3 shares) { return clamp(shares.yz, -1.0, 2.0); }
uint packMoved(float3 shares, float2 by) {
    by += shares.yz - startOf(shares);
    const uint word = packHalf2(by.x, by.y);
    return word == 0u ? 0x80008000u : word;  // it went nowhere: minus nought
}
// The corners' shares there, of those at the surface's point; false where there is no such place.
bool unpackMoved(uint word, inout float3 shares) {
    if (word == 0u) return false;
    const float2 v = startOf(shares) + unpackHalf2(word);
    shares = float3(1.0 - v.x - v.y, v);
    return true;
}
// Where in the words of a view's moved hits (`moved`, or null) surface `s` of pixel `p` has its own, and that word, or 0.
uint movedWord(uint* moved, uint2 size, Surface s, int2 p) {
    if (moved == nullptr) return 0u;
    return moved[s.index == kFirstSurface ? uint(p.y) * size.x + uint(p.x) : size.x * size.y + s.index];
}
