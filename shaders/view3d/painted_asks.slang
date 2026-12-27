// What find_materials.slang writes of a painted surface's point for who works out what arrives there (gather_painted.slang), in
// the place where that will lie.
#pragma once
static const uint kAskWords = 2u;
struct PaintedAsk {
    int2 pixel;
    uint surface;  // which of the pixel's
    uint place;    // where its light is asked: a slot below, or kPlaceNumber | the number of a place; or all ones: at itself
};
void writePaintedAsk(uint* to, PaintedAsk a) { to[0] = uint(a.pixel.x) | uint(a.pixel.y) << 15 | a.surface << 30, to[1] = a.place; }
PaintedAsk paintedAsk(uint pixel, uint place) {
    const PaintedAsk a = { int2(pixel & 32767u, pixel >> 15 & 32767u), pixel >> 30, place };
    return a;
}
PaintedAsk readPaintedAsk(uint* from) { return paintedAsk(from[0], from[1]); }
// find_materials.slang's Code::reads of a material, from its tables.
static const uint kTables = 8u;
uint codeReads(uint* tables, uint code) { return tables[kTables + 4u * code]; }

// The places that shaders state (merge_places.slang): a head and the entries (light_places.v1, shadows/placed.slang's), and before
// them a table of slots, each the number of an entry behind a word of merge_places.slang's own.
struct PlacesHead { Atomic<uint> x, y, z, count, room, slots; uint pad[2]; };  // a dispatch of 64 entries a group; how many; how many fit; how many slots
struct PlaceEntry { float3 at; uint normal; float clear; uint whose; uint pad0, pad1; };
static const uint kPlaceOfCopy = 1u << 30, kPlaceNumber = 1u << 31, kNoPlace = 0xffffffffu;
PlaceEntry* entriesOf(PlacesHead* h) { return (PlaceEntry*)(h + 1); }
uint2* slotsOf(PlacesHead* h, uint slots) { return (uint2*)(uint64_t(h) - uint64_t(slots) * sizeof(uint2)); }
// The number of the entry that a point's ask names, or kNoPlace.
uint placeNumber(PlacesHead* h, uint place) {
    if (place == kNoPlace) return kNoPlace;
    const uint n = (place & kPlaceNumber) != 0u ? place & ~kPlaceNumber : slotsOf(h, h->slots.load())[place].y;
    return n < h->room.load() ? n : kNoPlace;  // else the frame is drawn again
}
