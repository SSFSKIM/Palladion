// The paint table, in uint32 words; included by the Slang kernels too. A row for each draw, then what the gradients'
// rows name: places and lists of colours, by their first word from the table's start.
#pragma once

// A row. Solid: its premultiplied colour in 2^-24, and 1 - alpha as binary32. A gradient: its place, its list, the
// list's entries, and its opacity in 2^-24.
#define PAINT_WORDS 8
#define PAINT_KEEP 4
#define PAINT_ENTITY 5
#define PAINT_WHAT 6  // kind | blend << 4 | spread << 8 | opaque << 10
#define PAINT_SOLID 0u
#define PAINT_LINEAR 1u
#define PAINT_RADIAL 2u
#define PAINT_BLEND(what) (((what) >> 4) & 15u)
#define PAINT_SPREAD(what) (((what) >> 8) & 3u)
#define PAINT_OPAQUE 1024u

// schema::BlendMode and schema::Spread.
#define BLEND_NORMAL 0u
#define BLEND_PLUS 1u
#define BLEND_SCREEN 2u
#define BLEND_MULTIPLY 3u
#define BLEND_DARKEN 4u
#define BLEND_LIGHTEN 5u
#define BLEND_OVERLAY 6u
#define BLEND_SOFT_LIGHT 7u
#define SPREAD_PAD 0u
#define SPREAD_REFLECT 1u
#define SPREAD_REPEAT 2u

// A place. Pixel (x, y)'s centre is (X, Y) = (2x + 1, 2y + 1). The three forms are A X + B Y + C, int64 low word first:
// L with `guard` bits below 2^-30, U and V with 16 below their own unit. Then
//   t = L +- isqrt(U^2 +- V^2) << shift, in 2^-30.
#define PLACE_WORDS 28
#define PLACE_FLAGS 0  // guard | shift << 8 | the bits below
#define PLACE_MINUS 0x10000u      // the root is taken from L
#define PLACE_OUTSIDE 0x20000u    // U^2 - V^2; nothing is painted where it is negative
#define PLACE_BELOW 0x40000u      // nor where t > limit
#define PLACE_ABOVE 0x80000u      // nor where t < limit
#define PLACE_LIMIT 2   // int64, 2^-30
#define PLACE_REACH 4   // int64: half of the most that t changes over a pixel
#define PLACE_EXTENT 6  // int64: how much it does at every pixel; 0: to be found from its neighbours
#define PLACE_L 8       // A, B, C
#define PLACE_U 14
#define PLACE_V 20

// A list: the header, `entries` of them, then for each 2^31 times the integral of the colour up to it (4 uint64).
#define LIST_HEADER 8
#define LIST_ENTRIES 0
#define LIST_FINE 1  // with a reach past this, a pixel is averaged at every entry, else at hard stops alone
#define LIST_MEAN 4  // the colour over the whole period
#define ENTRY_WORDS 8
#define ENTRY_PLACE 0  // 2^-30, never falling; the first 0, the last 2^30
#define ENTRY_PER 1    // of the piece that starts here: shift << 26 | (2^56 - 1) / (length << shift), 0 without length
#define ENTRY_LEFT 2   // to the nearest hard stop at or before it, and at or after it, over the ends as the spread has it
#define ENTRY_RIGHT 3
#define ENTRY_COLOR 4  // premultiplied, encoded, 2^-24
#define ENTRY_SUM_WORDS 8
