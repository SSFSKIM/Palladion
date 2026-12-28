// What a kept layer's words are (coverage2d_pack.slang writes them), for both languages.
#pragma once
#define LAYER_TILE 16
#define LAYER_PART 126  // tiles each way of a part; 253 is the most, which with one more on each side the front passes take at once
#define LAYER_BORDER 3
#define LAYER_PITCH 22  // LAYER_TILE and a border on each side
#define LAYER_NEAR 16   // of 65535, a quarter of a 10-bit step: how far apart the values of LAYER_ONE are
#define LAYER_CURVE 40  // and how far off those of LAYER_EIGHTH: the overlay's halves alone are off by 16
// The nine values of LAYER_EIGHTH are fitted to the tile's cells, borders and all: what the LAYER_PITCH cells of a row, from
// the first border's on, count for the value at cell 0, at 8 and at 16, by least squares, of 1 << LAYER_FIT_BITS. Read from
// three cells alone, the halves' own steps would grow past LAYER_CURVE at the borders of most tiles of a bright gradient.
#define LAYER_FIT_BITS 13
#define LAYER_FIT_0 1425, 1263, 1110, 967, 832, 708, 592, 486, 388, 301, 222, 153, 92, 42, 0, -32, -56, -69, -74, -70, -56, -32
#define LAYER_FIT_8 -486, -250, -37, 153, 319, 463, 583, 680, 754, 805, 833, 837, 819, 777, 712, 625, 513, 379, 222, 42, -162, -389
#define LAYER_FIT_16 194, 88, 0, -69, -120, -153, -167, -162, -139, -97, -37, 42, 139, 254, 389, 541, 712, 902, 1110, 1337, 1582, 1846
#define LAYER_STILL 1000.0f  // the square, over four channels, of how far apart cells are that show no edge
// A tile's word: what it is, LAYER_OPAQUE, and from bit 4 the first of its words.
#define LAYER_EMPTY 0
#define LAYER_ONE 1
#define LAYER_EIGHTH 2
#define LAYER_FULL 3
#define LAYER_PAIRS 4  // as LAYER_FULL, but its cells in blocks of 4 x 4
#define LAYER_OPAQUE 8
// What each takes, so that every one of them starts at a multiple of four.
#define LAYER_ONE_WORDS 4
#define LAYER_EIGHTH_WORDS 20
#define LAYER_FULL_WORDS 488
// LAYER_PAIRS after its least and span: LAYER_BLOCKS each way, whose last cells past the border repeat it. A block's four
// words are two of its cells, the greater word first, and where between them each cell lies, four bits a cell. Of those with
// a cell that lies elsewhere by more than LAYER_PAIR_OFF, the LAYER_MOST_CELLS that are off most keep their cells: the first
// word is less than the second, which says where after the least and span the 16 of them are.
#define LAYER_BLOCKS 6
#define LAYER_PAIRS_WORDS 148  // before those
#define LAYER_CELLS_WORDS 16
#define LAYER_PAIR_OFF 771     // of 65535: three 255ths in one channel of one cell. A pixel is the mean of 2 to 8
#define LAYER_MOST_CELLS 14
#define LAYER_MOST_WORDS 372   // so a tile takes no more, whatever is in it
#define LAYER_EDGE_WORDS 200   // what a tile with an edge is taken to need
// The pack pass's report: a bump counter's four, then the tiles of each kind.
#define LAYER_REPORT_WORDS 12

// A layer's place in the paint table (PAINT_LAYER), binary32 unless said, then LAYER_PART_WORDS for each of its parts that
// the frame can see, row after row.
#define LAYER_PLACE_WORDS 16
#define LAYER_TURN 0    // what u, then v, gain by a pixel along x, then along y
#define LAYER_FROM 4    // u and v, in cells, at pixel 0's middle, from the first part's corner
#define LAYER_WIDE 6    // cells a pixel along u, 1.41 to 2.83
#define LAYER_PER 7     // 1 / that
#define LAYER_ACROSS 8  // whole: parts, across and down
#define LAYER_REACH 10  // half of the cells along u, and along v, that a turned pixel takes some of; else WIDE and PER along v
#define LAYER_TURNED 12  // whole: 1 if the pixels don't lie along the cells
#define LAYER_AXES 14   // a turned one's: along u and v, what a pixel's x is
#define LAYER_PART_WORDS 8
#define PART_FIRST 0    // int: its first tile, from the first part's corner
#define PART_ACROSS 2   // whole: tiles, across and down; 0: it shows nothing
#define PART_PRODUCT 4  // whole: which of the step's layers has it

// The strips of a drawing on a plane (plane_draw.h), as the pack pass reads them: STRIPS_WORDS, then STRIP_WORDS for each,
// the farthest from the horizon first.
#define STRIPS_WORDS 8
#define STRIPS_COUNT 0
#define STRIPS_TURNED 1  // 1: the strips' rows go along y
#define STRIPS_SLOPE 2   // binary32: what the horizon gains along a row's axis, by a pixel along the other
#define STRIPS_AT 3      // binary32: where it is at 0 there, from STRIPS_FROM on
#define STRIPS_SIDE 4    // binary32: 1 where the plane lies past it, -1 before it
#define STRIPS_FROM 5    // int: a pixel
#define STRIPS_X 6       // int, two: the first pixel of the picture's first tile
#define STRIP_WORDS 12
#define STRIP_CELLS 0    // to a pixel
#define STRIP_NEAR 1     // binary32, two: px from the horizon, from the nearest on and up to the farthest
#define STRIP_U 3        // int, two: its first cell, along the horizon, and across it from STRIPS_FROM on
#define STRIP_ACROSS 5   // tiles in a row
#define STRIP_PIXELS 6   // where its overlay begins after the node's first, by 16 bytes: the pixels, then the tiles
#define STRIP_DOWN 8     // tiles in a column; 0: nothing shows in it, and none of the rest is there
#define STRIP_REPORT 9   // its front passes' report, in words from the drawing's own
