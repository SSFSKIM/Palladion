// A card that stands in the scene's light is a sheet whose light is a picture of its own (docs/doperpowers/specs/
// 2026-12-26-c12-drawings-in-the-light.md, rule 3): how much of each lamp arrives is asked at the corners of the picture's tiles of
// 8 x 8 pixels, each for a tile's worth of the sheet about it, and read between four of them; and where those can't answer for a
// tile, each of its pixels that shows the sheet asks for itself. Who has the places is sheet_places.slang, who asks shadows/placed.slang.
#pragma once
#include "surfaces.slang"
#include "shadows/light_place.slang"
static const uint kSheetTile = 8u;

struct Sheet {            // CardPictures::Sheet
    float3 normal;        // unit
    float off;            // how far its plane lies from the camera along that
    uint places;          // the number of its first corner's
    uint tiles;           // its first tile's place in the table of those whose pixels ask
    uint corner, size;    // in tiles of the picture, x | y << 16; no size: it isn't lit, or is out of the picture
    bool lit() { return size != 0u; }
    uint2 from() { return uint2(corner & 0xffffu, corner >> 16); }
    uint2 across() { return uint2(size & 0xffffu, size >> 16); }
    bool within(uint2 tile) { return all(tile >= from()) && all(tile < from() + across()); }
    uint place(uint2 tile) { const uint2 t = tile - from(); return places + t.y * (across().x + 1u) + t.x; }  // of the corner where a tile begins
    uint tile(uint2 tile) { const uint2 t = tile - from(); return tiles + t.y * across().x + t.x; }
};
// Where a place of the picture lies on its plane, and the way there. False where it doesn't: behind the camera.
bool sheetPoint(SurfaceCamera c, Sheet s, float2 px, out float3 at, out float3 way, out float depth) {
    way = sight(c, px);
    float3 from = 0.0;
    if (c.perspective == 0.0) from = c.across * px.x + c.down * px.y;
    const float into = dot(way, s.normal);
    depth = (s.off - dot(from, s.normal)) / into;
    at = c.origin + from + way * depth;
    return abs(into) > 1e-7 * length(way) && isfinite(depth) && (c.perspective == 0.0 || depth > 0.0);
}
// Of a tile whose pixels ask: which do, by eights from the upper left, and the first one's place; the others' follow in that order.
struct SheetTile { uint2 bits; uint first, pad; };
uint sheetLane(uint2 p) { return (p.y & 7u) << 3 | p.x & 7u; }
bool sheetAsks(SheetTile t, uint lane) { return (t.bits[lane >> 5] >> (lane & 31u) & 1u) != 0u; }
uint sheetRank(SheetTile t, uint lane) {
    const uint below = (1u << (lane & 31u)) - 1u;
    return lane < 32u ? countbits(t.bits.x & below) : countbits(t.bits.x) + countbits(t.bits.y & below);
}
// The table lies after the pixels' places, for which there is so much room.
SheetTile* sheetTiles(LightPlaces* pixels, uint room) { return (SheetTile*)(placeList(pixels) + room); }
uint sheetRoom(LightPlaces* pixels) { return pixels->pad[0]; }

// How much of a node's lamp arrives at a place.
float placeShare(uint* shares, uint place, uint lamp) { return float(shares[2u * place + (lamp >> 1)] >> (16u * (lamp & 1u)) & 0xffffu) / 65535.0; }
// Which places answer for a pixel, and how far it lies between them.
struct SheetSpot {
    uint4 place;
    float2 t;
    bool own;  // the first of them, asked for this pixel
    float share(uint* cells, uint* pixels, uint lamp) {
        if (own) return placeShare(pixels, place.x, lamp);
        const float2 a = float2(placeShare(cells, place.x, lamp), placeShare(cells, place.z, lamp)), b = float2(placeShare(cells, place.y, lamp), placeShare(cells, place.w, lamp));
        const float2 c = a + (b - a) * t.x;  // all of a light four times over is all of it, to the bit
        return c.x + (c.y - c.x) * t.y;
    }
};
SheetSpot sheetSpot(Sheet s, LightPlaces* pixels, uint2 p) {
    SheetSpot o;
    const uint2 tile = p / kSheetTile;
    o.t = (float2(p % kSheetTile) + .5) / float(kSheetTile), o.own = false;
    o.place = uint4(s.place(tile), s.place(tile + uint2(1, 0)), s.place(tile + uint2(0, 1)), s.place(tile + 1u));
    const SheetTile asks = sheetTiles(pixels, sheetRoom(pixels))[s.tile(tile)];
    const uint lane = sheetLane(p);
    if (sheetAsks(asks, lane)) o.place = asks.first + sheetRank(asks, lane), o.own = true;
    return o;
}
