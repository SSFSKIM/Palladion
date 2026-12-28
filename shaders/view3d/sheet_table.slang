// What those who ask for the light on sheets (sheet.slang) and those who read it share: which pixels ask for themselves, and of a frame
// with a shutter where its places are and what has been made of them. It knows nothing of a view.
#pragma once
#include "../shadows/light_place.slang"
static const uint kSheetTile = 8u;

uint sheetLane(uint2 p) { return (p.y & 7u) << 3 | p.x & 7u; }
// Of a tile whose pixels ask: which do, by eights from the upper left, and the first one's place; the others' follow in that order. Of a frame
// in which more would ask than a list has places, squares of 1 << `level` pixels do, in all of its tiles, each by its upper left one.
struct SheetTile {
    uint2 bits;
    uint first, level;
    uint lane(uint2 p) { return sheetLane(p >> level << level); }
    uint asked() { return countbits(bits.x) + countbits(bits.y); }
};
bool sheetAsks(SheetTile t, uint lane) { return (t.bits[lane >> 5] >> (lane & 31u) & 1u) != 0u; }
uint sheetRank(SheetTile t, uint lane) {
    const uint below = (1u << (lane & 31u)) - 1u;
    return lane < 32u ? countbits(t.bits.x & below) : countbits(t.bits.x) + countbits(t.bits.y & below);
}
// The corners beyond a tile's own four, by its side (above, below, to its left, to its right) and along it. A thread's shadow that all
// of a tile's own have missed goes on through both sides that face each other, where others have met it.
int2 cornerBeyond(uint side, uint k) {
    const int along = int(k) - 1, off = (side & 1u) != 0u ? 2 : -1;
    return side < 2u ? int2(along, off) : int2(off, along);
}
bool goesThrough(uint sides) { return (sides & 3u) == 3u || (sides & 12u) == 12u; }
// The table lies after the pixels' places, and before it how many of them the frame's tiles would take at each level.
static const uint kSheetLevels = 4u, kMostAsked = (1u << 24) - 64u;  // lit.h's
uint4* sheetAsked(LightPlaces* pixels) { return (uint4*)(placeList(pixels) + pixels->room); }
SheetTile* sheetTiles(LightPlaces* pixels) { return (SheetTile*)(sheetAsked(pixels) + 1); }
uint2 bySquares(uint2 bits, uint level) {
    if (level > 0u) bits = (bits | bits >> 1) & 0x55555555u, bits = (bits | bits >> 8) & 0x00ff00ffu;
    if (level > 1u) bits = (bits | bits >> 2) & 0x11111111u, bits = (bits | bits >> 16) & 0xffffu;
    if (level > 2u) bits = uint2(any(bits != 0u) ? 1u : 0u, 0u);
    return bits;
}
// First each tile of all sheets says which of its pixels ask, and then, when all have, takes their places. So neither which ask nor how
// large they are hangs on which tile comes first; and at the last level a tile takes one place, so that a list always has enough.
void sheetAsk(LightPlaces* pixels, uint tile, uint2 bits) {
    const SheetTile o = { bits, 0u, 0u };
    sheetTiles(pixels)[tile] = o;
    uint* all = (uint*)sheetAsked(pixels);
    for (uint level = 0; level < kSheetLevels; ++level) {
        const SheetTile at = { bySquares(bits, level), 0u, level };
        InterlockedAdd(all[level], at.asked());
    }
}
SheetTile takePlaces(LightPlaces* pixels, SheetTile o) {
    uint* all = (uint*)sheetAsked(pixels);
    while (o.level < kSheetLevels - 1u && all[o.level] > kMostAsked) ++o.level;
    o.bits = bySquares(o.bits, o.level);
    const uint n = o.asked();
    InterlockedAdd(pixels->count, n, o.first);
    if (n == 0u || o.first >= pixels->room) return o;  // the frame is drawn again
    const uint last = min(o.first + n, pixels->room) - 1u;
    // placed.slang's rows: a whole one, once there is a second.
    InterlockedMax(pixels->groups.x, min(last / 64u, kPlaceRow - 1u) + 1u);
    InterlockedMax(pixels->groups.y, last / (64u * kPlaceRow) + 1u);
    InterlockedMax(pixels->groups.z, 1u);
    return o;
}
// The place of a lane that asks, or none: past the room, or another's.
uint sheetTaken(LightPlaces* pixels, SheetTile t, uint lane) {
    if (!sheetAsks(t, lane)) return ~0u;
    const uint n = t.first + sheetRank(t, lane);
    return n < pixels->room ? n : ~0u;
}

// How much of a node's lamp arrives at a place.
float placeShare(uint* shares, uint place, uint lamp) { return float(shares[2u * place + (lamp >> 1)] >> (16u * (lamp & 1u)) & 0xffffu) / 65535.0; }
// ---- a frame with a shutter
// The light on a sheet is asked at the corners of the same tiles at each of the shutter's eight moments, with the sheet, the lamps
// and what casts where they are then. On one whose light is the same all along, however the camera goes, it is asked once: at the
// tiles of its picture as it lies at one of the moments, beyond the frame's edges as far as the picture goes in the shutter. A pixel
// of another moment has the light of the place of the sheet that it shows then (`back`). Then it is made into what a paper sends
// (sheet_light.slang), which the cards' reader takes between four corners and two moments (moment_cards.slang).
static const uint kSheetMoments = 8u;  // at (k + .5) / 8 of it
struct SweptSheet {       // CardPictures::Swept
    uint places, tiles;   // the numbers of its first corner and of its first tile, those of the first moment before the next one's
    uint corner, size;    // as Sheet has them, over the whole shutter
    uint first;           // of its SheetThens, one a moment
    uint table;           // where its place's words are, from the first
    uint moments;         // kSheetMoments, or 1
    uint held;            // not 0: that one's light is another at others, and is asked of the shutter's middle
    float4 back[3];       // with 1: times a place in the picture's cells and 1, the place among those tiles' pixels, counted by their middles,
                          // times the third
    bool lit() { return size != 0u; }
    bool turns() { return lit() && moments > 1u; }
    uint2 once(float2 cell) {
        const float3 h = back[0].xyz * cell.x + back[1].xyz * cell.y + back[2].xyz;
        const float2 first = float2(kSheetTile * from()), p = h.z > 0.0 ? h.xy / h.z : first;
        return uint2(clamp(p + 0.5, first, first + float2(kSheetTile * across()) - 0.5));
    }
    uint2 from() { return uint2(corner & 0xffffu, corner >> 16); }
    uint2 across() { return uint2(size & 0xffffu, size >> 16); }
    bool within(uint2 tile) { return all(tile >= from()) && all(tile < from() + across()); }
    uint place(uint2 tile, uint moment) { const uint2 t = tile - from(), n = across() + 1u; return places + (moment * n.y + t.y) * n.x + t.x; }
    uint tile(uint2 tile, uint moment) { const uint2 t = tile - from(), n = across(); return tiles + (moment * n.y + t.y) * n.x + t.x; }
};
struct SheetThen {        // at a moment, CardPictures::Then
    float4 across, down, from;  // times a place of the picture and 1: the place on its plane in the space of the frame's points, times the
                                // fourth, which is above 0 before the camera
    float4 eye;           // where it is seen from; with 0 for the fourth the way that all of it is seen along
    float4 turn;          // to the cells of its picture, as moment_cards.slang's MomentCard: of a pixel counted by its middle
    float4 cells;         // the first two
    float4 bend;
    // Where its picture lies half as far beyond this moment as it is from `next`, as moment_cards.slang's MomentPlace goes on to the shutter's ends.
    SheetThen before(SheetThen next) {
        SheetThen o = this;
        o.turn += .5 * (turn - next.turn), o.cells += .5 * (cells - next.cells), o.bend += .5 * (bend - next.bend);
        return o;
    }
    // A place's light is asked on the side that is seen. `dx`, `dy`: what it gains there by a pixel.
    bool at(float2 px, out float3 place, out float3 normal, out float3 dx, out float3 dy) {
        const float4 h = across * px.x + down * px.y + from;
        const float by = 1.0 / h.w;
        place = h.xyz * by, dx = (across.xyz - place * across.w) * by, dy = (down.xyz - place * down.w) * by;
        const float3 n = cross(dx, dy);
        const float size = length(n);
        normal = n / size;
        if (dot(normal, eye.w != 0.0 ? place - eye.xyz : eye.xyz) > 0.0) normal = -normal;
        return h.w > 1e-6 && size > 0.0 && isfinite(size);
    }
    float2 cell(float2 pixel) {  // far beyond the last where there is none
        const float2 q = turn.xy * pixel.x + turn.zw * pixel.y + cells.xy;
        const float w = dot(bend.xyz, float3(pixel, 1.0));
        return w > 1e-4 ? q / w : float2(1e9);
    }
};
// What a place's light makes of matte paper: of black paper, and what each colour adds to that, so that a colour c sends
// black + c * colour; six halves. Of what is left of the record kEdgeBits say how narrow an edge its rays met (edgeCode's), and
// kAnswered that it was asked at all.
static const uint kEdgeBits = 31u, kAnswered = 32u;
uint4 paperRecord(float3 black, float3 colour, uint said) {
    const float3 a = min(black, 65024.0), b = min(colour, 65024.0);
    return uint4(f32tof16(a.r) | f32tof16(a.g) << 16, f32tof16(a.b) | f32tof16(b.r) << 16, f32tof16(b.g) | f32tof16(b.b) << 16, said);
}
struct PaperLight {
    float3 black, colour;
    float weight;
    __init() { black = colour = 0.0, weight = 0.0; }
    [mutating] void add(uint4 r, float w) {
        if ((r.w & kAnswered) == 0u) return;
        black += w * float3(f16tof32(r.x & 0xffffu), f16tof32(r.x >> 16), f16tof32(r.y & 0xffffu));
        colour += w * float3(f16tof32(r.y >> 16), f16tof32(r.z & 0xffffu), f16tof32(r.z >> 16));
        weight += w;
    }
};
