// Where the colours of a look that is lit become light (ir/light_colour.h, palladion/light_colour.slang), for both languages:
// before the look is written, but for what an image or a corner's value is multiplied into, which is stated until that is
// done and turned at the pixel (images.slang, wearImages). `flags` are a look's or a chunk's (prepare.h). Whatever reads a
// look's colours elsewhere asks this too. What is shown as it is never turns, and a
// sky's picture always does, where it is read (ImageHead.list, kSky).
#pragma once
#define LOOK_SHOWN 2u                  // kFlagDisplay
#define LOOK_COLOUR_IMAGE (1u << 2)    // of kImageKindsFrom
#define LOOK_EMISSION_IMAGE (1u << 6)
#define LOOK_SAYS_MORE (1u << 11)      // kFlagMore: colours or a value at the corners, lines
#define LOOK_TURNS_AT_PIXEL(flags) (((flags) & LOOK_SHOWN) == 0u && ((flags) & (LOOK_COLOUR_IMAGE | LOOK_SAYS_MORE)) != 0u)
#define EMISSION_TURNS_AT_PIXEL(flags) (((flags) & LOOK_SHOWN) == 0u && ((flags) & LOOK_EMISSION_IMAGE) != 0u)
