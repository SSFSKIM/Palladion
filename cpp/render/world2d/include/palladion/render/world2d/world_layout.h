// What engine.world2d reads of a frame's layers, for both languages (shaders/world2d). Words of one table: a record a
// layer, from back to front, then the parts that they name.
#pragma once
#include "../../../../../coverage2d/include/palladion/render/coverage2d/layer_layout.h"

// A layer. Binary32 unless said. A pixel is meant by its place in the frame, (0, 0) the first one's middle.
#define WORLD_LAYER_WORDS 64
#define WORLD_PLACE 0     // a kept picture's place in the middle of the shutter: layer_layout.h's LAYER_PLACE_WORDS, without its parts
// A picture drawn for this frame has there instead, whole: the first of its tiles in their product, then the place of its
// first cell among the frame's pixels, and its cells across and down. Its cells are pixels.
#define WORLD_OWN 0
#define WORLD_BACK 16     // what a pixel gains to where the middle of the shutter shows what it sees at the opening: by x, by y, and at (0, 0)
#define WORLD_ON 22       // the same at the closing; between the three it goes along a parabola
#define WORLD_FLAGS 28    // whole
#define WORLD_PARTS 29    // whole: the word where the kept picture's parts begin, LAYER_PART_WORDS each, row after row
#define WORLD_ALPHA 30    // the opacity
#define WORLD_GAIN 31     // the opacity times the brightness
#define WORLD_SHARE 32    // how much of the sharp picture shows beside the lens's copies
#define WORLD_GRAIN 33    // px: 1, or how coarse the finest that can be seen of it is
#define WORLD_MOST 39     // the brightest colour in it, encoded, over its alpha: 1 but where a draw is brighter than white
#define WORLD_COPY 40     // the places of the lens's copies, two at most, COPY_WORDS each
#define COPY_WORDS 12
#define COPY_TURN 0       // what u, then v, gain by a pixel along x, then along y, in the copy's cells
#define COPY_FROM 4       // and at (0, 0), from the first part's corner
#define COPY_ACROSS 6     // whole: parts, across and down
#define COPY_PARTS 8      // whole: the word where its parts begin
#define COPY_SHARE 9
#define COPY_BESIDE 10    // cells: how far to either side of its way the two reads lie that stand for a pixel's width; 0: one does
#define COPY_LONG 11      // and the square, in cells, of what a read is longer by than its part of the way

#define WORLD_IS_OWN 1       // else a kept picture
#define WORLD_IS_SMEARED 2   // it moves while the shutter is open
#define WORLD_IS_ADDING 4    // in its picture, colour beyond the alpha is light that was added, and not a bright colour
#define WORLD_IS_PLUS 8      // how it is laid down; neither: normally
#define WORLD_IS_MULTIPLY 16
#define WORLD_IS_SHARP 32    // it shows the picture itself
#define WORLD_IS_COPY 64     // and the lens's first copy; twice that: the second
#define WORLD_IS_WITH 256    // the layer behind it moves over the shutter just as it does; at most WORLD_TOGETHER in a row
#define WORLD_TOGETHER 32

// What a layer is under a tile of the frame, four bits each, eight to a word: whether it shows, whether anything finer
// than a smooth change does, and whether it hides all behind it.
#define SEEN_SHOWS 1
#define SEEN_FINE 2
#define SEEN_HIDES 8

// A lens copy (engine.lens2d): a word for each of its tiles, as above; and its cells, a texture of halves, premultiplied
// light, with one more on every side.
#define COPY_TILE 16
#define COPY_PART 64      // tiles each way of a part at most
#define COPY_REACH 10     // the most cells that a disc reaches from its middle
// The disc: one over its area in cells; then for each row of cells from -reach to reach along y, a box in its place: how many
// cells beside the middle it holds whole (-1: not even that one), the part (binary32) that it has of the next one on either
// side, and how much of the row's height it has in the middle (binary32), which the box has all along.
#define DISC_FIRST 1
#define DISC_ROW_WORDS 3
