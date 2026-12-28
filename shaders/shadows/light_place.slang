// A place that is told its light (light_places.v1; shadows.h's LightPlace), as those who have places write it and placed.slang reads it.
#pragma once
struct LightPlace {
    float3 at;     // in the space of the frame's points
    uint normal;   // octahedral, 16 bits a side (surfaces.slang)
    uint clear;    // a float: metres along the normal, towards the lamp, from where rays start; or, of a place with `sides`, which starts on its
                   // plane, any number that is its own whatever else a frame asks (placeTurn), by which its rays lie another way than its neighbours'
    uint whose;    // what it moves with over the shutter: 0 nothing; 1 + a draw; or kCopied | a copy, by its place in engine.copies; or
                   // kNotAsked; or a sheet's, ofSheet
    uint2 sides;   // 0, or the two sides of what it stands for: its rays then start all over that, about `at`; or, for a node that asks by
                   // groups of three lamps (placed.slang's Push), a point's, and in x a bit for each lamp whose share nobody reads
};
static const uint kNotAsked = 0xffffffffu;  // nobody reads it: its shares are 0
// A place on a sheet of a frame with a shutter (view3d/sheet.slang) is where the sheet is at one of the shutter's eight moments, and all of
// its rays are of that one. `thing`: the card's number behind the draws', for which lamps light it.
static const uint kSheetPlace = 0xff000000u;
static const uint kAllMoments = 8u;  // in the place of a moment, of one whose light is the same all along
uint ofSheet(uint thing, uint moment) { return kSheetPlace | thing << 4 | moment; }
uint sheetThing(uint whose) { return whose >> 4 & 0xfffffu; }
uint sheetMoment(uint whose) { return whose & 15u; }
// `groups`: of 64 places, and where they are more than kPlaceRow groups in rows of so many. `room`: how many the list holds; where `count` is
// more the frame is drawn again. `slots`: merge_places.slang's own, whose PlacesHead this is. `rays`: a place's and lamp's, the few and, in the
// upper half, the many, multiples of 64; or 0 for placed.slang's own.
struct LightPlaces { uint3 groups; uint count; uint room; uint slots; uint rays; uint pad; };  // and then the places
static const uint kPlaceRow = 1024u;  // merge_places.slang writes by it
LightPlace* placeList(LightPlaces* head) { return (LightPlace*)(head + 1); }
uint placeTurn(uint2 at, uint sheet, uint moment) { return at.x + at.y * 0x2545f491u + sheet * 0x5bd1e995u + moment * 0x1b873593u; }

// Ways along the plane that `normal` is of, which is as fromOctahedral has it.
float3 placeSide(float3 normal) { return normalize(abs(normal.z) < .9 ? cross(float3(0, 0, 1), normal) : cross(float3(1, 0, 0), normal)); }
uint2 packSides(float3 normal, float3 across, float3 down) {
    const float3 u = placeSide(normal), v = cross(normal, u);
    return uint2(f32tof16(dot(across, u)) | f32tof16(dot(across, v)) << 16, f32tof16(dot(down, u)) | f32tof16(dot(down, v)) << 16);
}
void unpackSides(float3 normal, uint2 sides, out float3 across, out float3 down) {
    const float3 u = placeSide(normal), v = cross(normal, u);
    across = u * f16tof32(sides.x & 0xffffu) + v * f16tof32(sides.x >> 16);
    down = u * f16tof32(sides.y & 0xffffu) + v * f16tof32(sides.y >> 16);
}
// Of a place with sides the second word of its answer has in its upper half five bits a lamp: how wide the narrowest edge is among
// those that its rays met, where some of them passed and some didn't, beside its longer side: half a power of two a step, and
// kEdgeAlike where they are as long. 0: all passed, or none.
static const uint kEdgeAlike = 16u;
uint edgeCode(float width, float side) { return uint(clamp(floor(2.0 * log2(max(width, 1e-20) / max(side, 1e-20))) + float(kEdgeAlike), 1.0, 31.0)); }
uint edgeOfPlace(uint second, uint lamp) { return second >> (16u + 5u * lamp) & 31u; }
