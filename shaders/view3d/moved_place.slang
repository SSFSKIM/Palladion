// Where a hit was moved to on a surface given as a formula (formula_hits.slang), for what reads u and v there: a pixel's first
// surface under its number, and the others under Surface::index after all of those. In shares of the triangle that the
// surface names, whose corners lie a cell of the surface's grid apart: those of its second and third corner, of -4 to 4 cells,
// 16 bits each. 0: the surface has no such place, and its triangle says all.
#pragma once
uint packMoved(float2 shares) {
    const uint2 v = uint2(clamp(shares / 8.0 + .5, 0.0, 1.0) * 65534.0 + 1.5);
    return min(v.x, 65535u) | min(v.y, 65535u) << 16;
}
// The corners' shares there; false where there is none.
bool unpackMoved(uint word, inout float3 shares) {
    if (word == 0u) return false;
    const float2 v = (float2(uint2(word & 0xffffu, word >> 16)) - 1.0) / 65534.0 * 8.0 - 4.0;
    shares = float3(1.0 - v.x - v.y, v);
    return true;
}
