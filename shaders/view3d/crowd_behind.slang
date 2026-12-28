// What solid stands at a pixel while the shutter is open, and what is seen through there (cpp's view3d/solids.h), as whatever has to do
// with a frame's copies of flat pictures reads it. How near a thing is, is one over its distance.
#pragma once
#include "crowd.h.slang"
#include "../regions/solids.h.slang"
struct CrowdBehind { SolidTile* tiles; SolidAsked* asked; SolidPixel* solid; VeilPixel* veil; };

uint crowdTile(CrowdHead* head, uint2 px) { return px.y / kSolidTile * head->tiles.x + px.x / kSolidTile; }
// Which of a pixel's places was asked in the m-th eighth of the shutter (solids.slang).
uint placeInEighth(uint m) { return (m >> 1u & 1u) == 0u ? 3u * (m & 1u) : 1u + (m & 1u); }

// The solid things at a pixel.
struct StandsThere {
    SolidAsked its;
    SolidPixel pixel;
    float most;
    // How near is what the pixel's place sees in the m-th eighth, on its own plane at another of its places; 0 where nothing is there.
    float near(uint m, uint place) {
        if ((its.word & ASKS_SOLID) == 0u) return most;  // none asked, for whom it is before all of it or behind all
        const uint code = pixel.near[m / 2u] >> 16u * (m & 1u) & 0xffffu, lean = pixel.lean[m / 2u] >> 16u * (m & 1u) & 0xffffu;
        return solidBeside(nearOfCode(uint4(code), its).x, leanOfCode(uint4(lean & 0xffu, lean >> 8u, 0u, 0u)).xy, kCrowdPlaces[place] - 0.5);
    }
    float near(uint m) { return near(m, placeInEighth(m)); }
};
StandsThere standsThere(CrowdBehind b, CrowdHead* head, uint2 px) {
    const uint tile = crowdTile(head, px);
    StandsThere o;
    o.its = b.asked[tile], o.most = b.tiles[tile].most;
    if (!hasSolids(o.its.word)) o.its.word = 0u;  // it had no room: the frame is drawn again
    o.pixel = { uint4(0u), uint4(0u) };
    if ((o.its.word & ASKS_SOLID) != 0u) o.pixel = b.solid[solidPlace(o.its.word, px)];
    return o;
}
// How near what is seen through at a pixel is in each quarter of the shutter, 0 where nothing is.
float4 veilsThere(CrowdBehind b, CrowdHead* head, uint2 px) {
    const uint word = b.asked[crowdTile(head, px)].word;
    if ((word & ASKS_VEIL) == 0u || !hasSolids(word)) return float4(0.0);
    const uint4 of = b.veil[solidPlace(word, px)].of;
    return float4(unpackHalf2(of.x).x, unpackHalf2(of.y).x, unpackHalf2(of.z).x, unpackHalf2(of.w).x);
}
