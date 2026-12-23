// The paint table, in uint32 words; included by the Slang kernels too. A row for each draw, then what the gradients'
// rows name: places and lists of colours, by their first word from the table's start.
#pragma once

// A row. Solid: its premultiplied colour in 2^-24, and 1 - alpha as binary32. A gradient: its place, its list, the
// list's entries, and its opacity as binary32.
#define PAINT_WORDS 8
#define PAINT_KEEP 4
#define PAINT_ENTITY 5
#define PAINT_WHAT 6  // kind | blend << 4 | spread << 8 | the bits below
#define PAINT_SOLID 0u
#define PAINT_LINEAR 1u
#define PAINT_RADIAL 2u
#define PAINT_PICTURE 3u  // its row is the word of its picture's place, then zeros
#define PAINT_IMAGE 4u    // and an image's the same
#define PAINT_BLEND(what) (((what) >> 4) & 15u)
#define PAINT_SPREAD(what) (((what) >> 8) & 3u)
#define PAINT_OPAQUE 1024u
// Its colour takes what few draws need: a gradient a pixel's mean or no colour somewhere, a picture more than one read of
// one alpha. A kernel that knew how would hold registers for it at every pixel, and take 1.6 times as long (L4), so tiles
// with such a paint, or one of the blends that few draws use, are drawn by a kernel of their own.
#define PAINT_LONG 2048u
#define PAINT_RARE(what) (((what) & PAINT_LONG) != 0u || PAINT_BLEND(what) > BLEND_MULTIPLY)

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

// A gradient's place, binary32 but for the flags. A form is a x + b y + c for pixel (x, y), at its centre; then
//   t = T +- sqrt(U^2 +- V^2).
#define PLACE_WORDS 12
#define PLACE_T 0
#define PLACE_FLAGS 3
#define PLACE_BITS(flags) (((flags) >> 8) & 15u)  // the list has 1 << that many cells
#define PLACE_PLAIN 1u       // a pixel is its centre's colour, in every cell that has one; without PAINT_LONG all have
#define PLACE_MINUS 2u       // the root is taken from T
#define PLACE_OUTSIDE 4u     // U^2 - V^2; nothing is painted where it is negative
#define PLACE_BELOW 8u       // nor where t > limit
#define PLACE_ABOVE 16u      // nor where t < limit
#define PLACE_U 4
#define PLACE_REACH 7  // half of the most that t changes over a pixel
#define PLACE_V 8
#define PLACE_LIMIT 11

// A list: the header; 1 << PLACE_BITS cells over [0, 1], four words each: the colours at a cell's ends, between which it
// is straight; its entries; and for each cell the last entry at or before its start. Colours are as pictures' are,
// premultiplied and encoded.
#define LIST_HEADER 8
#define LIST_ENTRIES 0
#define LIST_MEAN 4          // f32: the colour over the whole period
#define CELL_NOT_PLAIN 0xffffu  // a cell of no single straight piece: red with no alpha, as no colour is
#define ENTRY_WORDS 8
#define ENTRY_PLACE 0  // f32, never falling; the first 0, the last 1
#define ENTRY_PER 1    // f32: 1 / the length of the piece that starts here, 0 without length
#define ENTRY_COLOR 2
#define ENTRY_SUM 4    // f32: the integral of the colour up to it

// A picture's place. Cells are 16 bits a channel, 65535 being one: an alpha alone two to a word, low half first, or
// premultiplied in the blur's own light, red and green in a word, blue and alpha in the next. They follow in the table.
// What a pixel of a kept alpha needs comes first, four words at a time. f32: a binary32.
#define PICTURE_WORDS 32
#define PICTURE_FLAGS 0
#define PICTURE_COLOUR 1u   // four channels
#define PICTURE_LINEAR 2u   // in linear light
#define PICTURE_INVERSE 4u  // one less the alpha
#define PICTURE_BITS(flags) ((flags) >> 8)  // below a cell in the kept picture's coordinates, 16 to 30
#define PICTURE_READS 1     // of the kept picture, along the pixel's longer side
#define PICTURE_SHARE 2     // f32: of the kept picture; the rest is the narrow one's
#define PICTURE_ENCODE 3    // the word of the table from linear light, where one is needed
#define PICTURE_KEPT 4      // the cells' first word, width less 3, height less 3, words a row; none: PICTURE_SHARE is not read
#define PICTURE_TURN 8      // int: what u, then v, gain by a pixel along x, then along y
#define PICTURE_FROM 12     // int64: u and v at pixel 0's first read, less a cell
#define PICTURE_SPREAD 16   // f32, square cells: what the spline's second derivatives count, along u, v, and across
#define PICTURE_PER 19      // f32: 1 / reads
#define PICTURE_TINT 20     // f32: the draw's colour premultiplied; where it is not tinted, its opacity in all four
#define PICTURE_STEP 24     // int, along u and v: from one read to the next
#define PICTURE_CORNER 26   // int: the pixel of the narrow picture's first cell
#define PICTURE_NARROW 28   // the cells' first word, width, height, words a row, of the picture on the output's own pixels

// From linear light, 2^-16, to sRGB-encoded, 2^-24: every fourth value below ENCODE_FINE, then every 64th.
#define ENCODE_FINE 4096u
#define ENCODE_WORDS 1988

// An image's place, as long as a picture's. Its copies follow in the table, each half as wide and high as the one before
// it, rounded up: a pixel a word, premultiplied, encoded, eight bits a channel from red up, with IMAGE_BEFORE pixels of
// its edge repeated before it and IMAGE_AFTER past it along both axes. It is read from two copies that follow each
// other, the finer and the coarser. f32: a binary32.
#define IMAGE_BEFORE 2
#define IMAGE_AFTER 3
#define IMAGE_FLAGS 0
#define IMAGE_TINTED 1u    // only its alpha counts
#define IMAGE_INVERSE 2u   // one less that
#define IMAGE_SQUARE 4u    // its pixels keep their edges
#define IMAGE_OPAQUE 8u    // it has no alpha below one
#define IMAGE_BITS(flags) ((flags) >> 8)  // below a pixel of the finer copy in its coordinates, 16 to 30
#define IMAGE_READS 1      // along the pixel's longer side, an odd number
#define IMAGE_SHARE 2      // f32: of the coarser copy; 0: it is not there
#define IMAGE_PER 3        // f32: what the reads' sum counts
#define IMAGE_COPIES 4     // the finer copy's first word, words a row, and the coarser one's
#define IMAGE_TURN 8       // int: what u, then v, gain by a pixel along x, then along y
#define IMAGE_FROM 12      // int64: u and v at pixel 0's first read
#define IMAGE_END 16       // int64: the image's width and height
#define IMAGE_TINT 20      // f32: the draw's colour premultiplied; where it is not tinted, its opacity in all four
#define IMAGE_STEP 24      // int, along u and v: from one read to the next
#define IMAGE_LAST 26      // f32: what the first and the last read count beside the others
#define IMAGE_SHARP 28     // f32, with IMAGE_SQUARE: what a pixel of the finer, then of the coarser copy measures in the frame's along u, v, 1 or more
