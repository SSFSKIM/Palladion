// Places that are no pixel's and ask how much of the lamps arrives there: the one layout of shadows.h's light_places.v1.
#pragma once
struct LightPlace {
    float3 at;     // in the space of the frame's points
    uint normal;   // octahedral, 16 bits a side (surfaces.slang)
    float clear;   // metres along the normal, towards the lamp, from where rays start
    uint whose;    // what it moves with over the shutter: 0 nothing; 1 + a draw; or kCopied | a copy, by its place in engine.copies
    uint pad0, pad1;
};
// `groups`: of 64 places, and where they are more than kPlaceRow groups in rows of so many.
struct LightPlaces { uint3 groups; uint count; uint pad[4]; LightPlace first; };
static const uint kPlaceRow = 1024u;  // merge_places.slang writes by it
