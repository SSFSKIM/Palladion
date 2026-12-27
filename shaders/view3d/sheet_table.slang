// What those who ask for the light on sheets (sheet.slang) and those who read it share: which pixels ask for themselves, and of a frame
// with a shutter where its places are and what has been made of them. It knows nothing of a view.
#pragma once
#include "../shadows/light_place.slang"
static const uint kSheetTile = 8u;

// Of a tile whose pixels ask: which do, by eights from the upper left, and the first one's place; the others' follow in that order.
struct SheetTile { uint2 bits; uint first, pad; };
uint sheetLane(uint2 p) { return (p.y & 7u) << 3 | p.x & 7u; }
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
// The table lies after the pixels' places, for which there is so much room.
SheetTile* sheetTiles(LightPlaces* pixels, uint room) { return (SheetTile*)(placeList(pixels) + room); }
uint sheetRoom(LightPlaces* pixels) { return pixels->pad[0]; }

// How much of a node's lamp arrives at a place.
float placeShare(uint* shares, uint place, uint lamp) { return float(shares[2u * place + (lamp >> 1)] >> (16u * (lamp & 1u)) & 0xffffu) / 65535.0; }
// ---- a frame with a shutter
// The light on a sheet is asked at the corners of the same tiles at each of the shutter's eight moments, with the sheet, the lamps
// and what casts where they are then; then it is made into what a paper sends
// (sheet_light.slang), which the cards' reader takes between four corners and two moments (moment_cards.slang).
static const uint kSheetMoments = 8u;  // at (k + .5) / 8 of it
struct SweptSheet {       // CardPictures::Swept
    uint places, tiles;   // the numbers of its first corner and of its first tile, those of the first moment before the next one's
    uint corner, size;    // as Sheet has them, over the whole shutter
    uint first;           // of its SheetThens, one a moment
    uint table;           // where its place's words are, from the first
    uint2 pad;
    bool lit() { return size != 0u; }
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
