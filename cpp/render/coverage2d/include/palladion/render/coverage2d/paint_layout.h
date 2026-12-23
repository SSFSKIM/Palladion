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
#define PAINT_PICTURE 3u  // its row is the word of its picture's place, then zeros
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

// A picture's place. Cells are 16 bits a channel, 65535 being one: an alpha alone two to a word, low half first, or
// premultiplied in the blur's own light, red and green in a word, blue and alpha in the next. They follow in the table.
#define PICTURE_WORDS 40
#define PICTURE_FLAGS 0
#define PICTURE_COLOUR 1u   // four channels
#define PICTURE_LINEAR 2u   // in linear light
#define PICTURE_INVERSE 4u  // one less the alpha
#define PICTURE_READS 1     // of the kept picture, along the pixel's longer side
#define PICTURE_SHARE 2     // of the kept picture, 2^-24; the rest is the narrow one's
#define PICTURE_ENCODE 3    // the word of the table from linear light, where one is needed
#define PICTURE_KEPT 4      // the cells' first word, width, height, words a row
#define PICTURE_NARROW 8    // the same of the picture on the output's own pixels
#define PICTURE_CORNER 12   // and the pixel of its first cell
#define PICTURE_U 16        // A, B, C as a gradient's place has them, int64: where a pixel's centre lies, 2^-32 of a cell
#define PICTURE_V 22
#define PICTURE_STEP 28     // int64, along u and v: from one read to the next
#define PICTURE_SPREAD 32   // int, 2^-14 square cells: what the spline's second derivatives count, along u, v, and across
#define PICTURE_TINT 36     // the draw's colour premultiplied, 2^-24; where it is not tinted, its opacity in all four

// From linear light, 2^-16, to sRGB-encoded, 2^-24: every fourth value below ENCODE_FINE, then every 64th.
#define ENCODE_FINE 4096u
#define ENCODE_WORDS 1988
