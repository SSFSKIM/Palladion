// What engine.solids.tiles and engine.solids give their readers (cpp's view3d/solids.h).
#pragma once
#include "../tier1/half16.slang"
static const uint kSolidTile = 16u;  // px of the picture
// What is solid in a tile over the whole shutter: one over the distance along the view, the least and the most, no closer together than the truth; the
// least is 0 where at some pixel and moment there may be nothing, and `farthest` is the least of what there is. Whether something is there that is seen
// through. And how much the planes there lean: by what share of itself such a nearness changes for a pixel to the side, at the most; and by
// what share of itself it jumps between two things that are seen beside each other, or 1 where one of them is nothing: next to 0 on a floor, however it leans.
struct SolidTile { float least, most, farthest; uint veiled; float lean, jump; };
// What a reader asks of a tile, for each of its pixels.
static const uint ASKS_SOLID = 1u;  // the solid thing at eight moments, in the middle of each quarter's halves
static const uint ASKS_VEIL = 2u;   // and in the middle of each quarter that of the nearest thing that is seen through, with what of the light comes through all there is
// Of each tile: what was asked for, and from bit 2 on one more than its place among the tiles that somebody asked for; the nearest that something solid is there, and
// how many times farther away the farthest is, as a power of two. The pixels lie one of those tiles after another, each row by row.
struct SolidAsked { uint word; float nearest, octaves; };
static const uint kSolidPixels = kSolidTile * kSolidTile;
bool hasSolids(uint word) { return word >> 2u != 0u; }
uint solidPlace(uint word, uint2 pixel) { return ((word >> 2u) - 1u) * kSolidPixels + pixel.y % kSolidTile * kSolidTile + pixel.x % kSolidTile; }

// Of a pixel, in the shutter's eighths: how near the thing is that one of its places sees then, one over the distance that the thing's own plane has in the middle of the
// pixel, 0 where nothing is; and by what share of itself that changes for a pixel to the right and for one down. A line that is drawn on a floor lies before it by half a
// pixel over the focal length and no more, some 1/5000 of the distance: so near is kept to 16 bits between what is nearest and what is farthest in the tile, evenly by its
// logarithm, and the lean to a sign and seven bits.
struct SolidPixel { uint4 near, lean; };
struct SolidMoments { float4 near[2], right[2], down[2]; };  // four eighths each
uint nearCode(float near, SolidAsked of) {
    return near <= 0.0 ? 0u : 1u + uint(65534.0 * saturate(1.0 + log2(near / of.nearest) / max(of.octaves, 1e-3)) + 0.5);
}
float4 nearOfCode(uint4 code, SolidAsked of) {
    return select(code == 0u, 0.0, of.nearest * exp2((float4(code) - 65535.0) * (max(of.octaves, 1e-3) / 65534.0)));
}
static const float kLeanStep = 16.0 / 126.0;  // octaves, down from a half
uint leanCode(float lean) {
    const float m = 127.0 + (log2(max(abs(lean), 1e-9)) + 1.0) / kLeanStep;
    return m < 0.5 ? 0u : min(uint(m + 0.5), 127u) | (lean < 0.0 ? 128u : 0u);
}
float4 leanOfCode(uint4 code) {
    const uint4 m = code & 127u;
    return select(m == 0u, 0.0, select((code & 128u) != 0u, -1.0, 1.0) * exp2((float4(m) - 127.0) * kLeanStep - 1.0));
}
SolidMoments momentsOf(SolidPixel p, SolidAsked of) {
    SolidMoments o;
    [ForceUnroll] for (uint k = 0; k < 2u; ++k) {
        const uint2 near = k == 0u ? p.near.xy : p.near.zw, lean = k == 0u ? p.lean.xy : p.lean.zw;
        o.near[k] = nearOfCode(uint4(near.x & 0xffffu, near.x >> 16u, near.y & 0xffffu, near.y >> 16u), of);
        o.right[k] = leanOfCode(uint4(lean.x & 0xffu, lean.x >> 16u & 0xffu, lean.y & 0xffu, lean.y >> 16u & 0xffu));
        o.down[k] = leanOfCode(uint4(lean.x >> 8u & 0xffu, lean.x >> 24u, lean.y >> 8u & 0xffu, lean.y >> 24u));
    }
    return o;
}
// How near the thing is beside the pixel's middle, by its plane: `aside` px to the right and down.
float solidBeside(float near, float2 lean, float2 aside) { return near * clamp(1.0 + dot(lean, aside), 0.5, 2.0); }
// In its quarters, two halves each: how near the nearest transparent thing is, and what comes through all there is.
struct VeilPixel { uint4 of; };
