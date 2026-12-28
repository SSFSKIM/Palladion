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
#define WORLD_PARTS 29    // whole: the word where the kept picture's parts begin, LAYER_PART_WORDS each, row after row; or of one that leans, which of the planes' records its picture has
#define WORLD_ALPHA 30    // the opacity
#define WORLD_GAIN 31     // the opacity times the brightness
#define WORLD_SHARE 32    // how much of the sharp picture shows beside the lens's copies
#define WORLD_GRAIN 33    // px: 1, or how coarse the finest that can be seen of it is
#define WORLD_NEAR 34     // in a frame with planes: the largest 1 / z of this layer and all behind it
#define WORLD_STANDS 35   // whole: there, PLANE_NAME of the plane it stands on; 0: none that is drawn
#define WORLD_NEARS 36    // and what WORLD_NEAR's layer gains of it while the shutter is open
#define WORLD_MOST 39     // the brightest colour in it, encoded, over its alpha: 1 but where a draw is brighter than white
#define WORLD_COPY 40     // the places of the lens's copies, two at most, COPY_WORDS each
#define COPY_WORDS 12
#define COPY_TURN 0       // what u, then v, gain by a pixel along x, then along y, in the copy's cells
#define COPY_FROM 4       // and at (0, 0), from the first part's corner
#define COPY_ACROSS 6     // whole: parts, across and down
#define COPY_PARTS 8      // whole: the word where its parts begin
#define COPY_SHARE 9
#define WORLD_LIGHT 50    // whole, in what the first copy leaves: the word where the record of the light on the layer is, LIGHT_WORDS; 0: it shows its own colours

#define WORLD_IS_OWN 1       // else a kept picture
#define WORLD_IS_SMEARED 2   // it moves while the shutter is open
#define WORLD_IS_ADDING 4    // in its picture, colour beyond the alpha is light that was added, and not a bright colour
#define WORLD_IS_PLUS 8      // how it is laid down; neither: normally
#define WORLD_IS_MULTIPLY 16
#define WORLD_IS_SHARP 32    // it shows the picture itself
#define WORLD_IS_COPY 64     // and the lens's first copy; twice that: the second
#define WORLD_IS_WITH 256    // the layer behind it moves over the shutter just as it does; at most WORLD_TOGETHER in a row
#define WORLD_IS_LIT 1024    // by WORLD_LIGHT
#define WORLD_IS_LEANING 512 // it is seen in perspective: its picture is a plane's, which is no other thing's, and nothing else of the record holds for it but how it is laid down
#define WORLD_TOGETHER 32

// All that lies in one plane, a picture by itself (engine.planes2d): a record each, behind the layers' parts.
#define PLANE_WORDS 40
#define PLANE_CORNER 0    // int, two: the frame's pixel that is its first cell, a multiple of sixteen
#define PLANE_ACROSS 2    // whole: tiles, across and down
#define PLANE_FAR 4       // 1 / z: what it gains by a pixel along x, along y, and at pixel (0, 0)
#define PLANE_FLAGS 7
#define PLANE_DISC 8      // px: the signed radius of the lens's disc, in the same way
#define PLANE_WIDEST 11   // no disc's radius is more
#define PLANE_SLOT 12     // whole: of one as far off everywhere, how many of the layers are behind it
#define PLANE_NAME 13     // whole: the same, above 0, for all pictures of one plane, of which a later one lies on those before it
#define PLANE_PRODUCT 14  // whole: which of the products it is
#define PLANE_PASSING 15  // the most that 1 / z of any layer gains while the shutter is open
// Of one that moves while the shutter is open: what takes a pixel, (x, y, 1), to where the middle's picture shows what it sees at
// the opening, times a third number, by three rows of four; then the same at the closing. The first three rows' last
// numbers are what 1 / z gains meanwhile, as PLANE_FAR has it.
#define PLANE_BACK 16
#define PLANE_ON 28
#define PLANE_IS_LEVEL 1    // as far off everywhere, and no layer goes through it while the shutter is open
#define PLANE_IS_COLOURED 2 // it lets through more of one colour than of another
#define PLANE_IS_GROUND 4   // a layer that is drawn stands on it
#define PLANE_IS_SMEARED 8
#define PLANE_IS_LAYER 16   // no plane, but the picture of a layer that leans
// Its product: a word for each tile, as a layer's below, up to a multiple of four; then a cell for each pixel, row after row,
// halves of its premultiplied light and its alpha, and as many times as the lens asks for the same of half as many each way,
// by the mean of four. Of a coloured one all of those again, of one less what it lets through of each colour.
#define PLANE_MOST_LEVELS 7
#define PLANE_REACH 10    // the most cells that a disc reaches from its middle
// Under a tile of the frame: of how many layers it may be behind the first, and how many are behind all of it, PLANE_COUNT
// bits each, and the tile's own.
#define PLANE_COUNT 14
// What it is made of, from the back: a record each of what lies in it.
#define SHEET_WORDS 12
#define SHEET_FIRST 0     // whole: the word of engine.cards2d's product where its tiles' begin
#define SHEET_CORNER 1    // int, two: its first tile, from the plane's
#define SHEET_ACROSS 3    // whole: tiles, across and down
#define SHEET_ALPHA 5     // the opacity
#define SHEET_GAIN 6      // the opacity times the brightness
#define SHEET_NEAREST 7   // nearer than this none of it shows, and all from twice that on
#define SHEET_FLAGS 8     // WORLD_IS_PLUS, WORLD_IS_MULTIPLY
#define SHEET_LIGHT 9     // whole: the word of this table where the light on it is, LIGHT_WORDS; 0: it shows its own colours

// The lamps' light on what is lit, a run each: a layer that faces the camera, or a sheet of a plane (engine.world_light). A
// run's light is a picture of three numbers, which multiply its colour, on the frame's pixels as the middle of the shutter
// shows them, as far around the frame as somebody looks: at the corners of tiles of eight pixels each way, between which it
// is even; and in a tile where that wouldn't do, by cells of its own.
#define LIGHT_WORDS 8     // the first of a run's, which its readers have in tables of their own:
#define LIGHT_FIRST 0     // int, two: its first tile, from the frame's
#define LIGHT_ACROSS 2    // whole: tiles, across and down
#define LIGHT_TILES 4     // whole: the word of the product where its tiles' begin: 0, or 1 and the number of the tile's cells
#define LIGHT_CORNERS 5   // whole: the word where its corners begin, LIGHT_CELL_WORDS each, one more than its tiles both ways
#define LIGHT_PRODUCT 6   // whole, of its readers alone: which of their products it is, where they have a list of those
#define LIGHT_CELL_WORDS 2  // three halves
#define LIGHT_HEAD 4      // the product's first words: LIGHT_FINE, where the cells begin, how many tiles asked for some
#define LIGHT_FINE 0      // whole: a tile has 8 >> this cells each way, by how many tiles have some; 3: none
#define LIGHT_CELLS 1
#define LIGHT_ASKED 2
// What the node reads: four words of what no lamp reaches, a colour, and how many lamps; LAMP_WORDS each; then the runs, RUN_WORDS each.
#define LAMP_WORDS 12
#define LAMP_AT 0         // the place in the world from `about`, or of one far away the direction
#define LAMP_FAR 3        // whole
#define LAMP_COLOUR 4
#define LAMP_FALLS 7      // 1 over the square of its reach; 0: without one
#define LAMP_RADIUS 8     // of one far away the tangent of half the angle that it is wide
#define RUN_WORDS 28
#define RUN_TILE 6        // whole: how many tiles, and how many corners, the runs before it have
#define RUN_CORNER 7
#define RUN_PLACE 8       // what (x, y, 1) of a pixel, (0, 0) the first one's middle, comes to in the world: x's four numbers, y's, 1's; a place is the first three over the fourth
#define RUN_NORMAL 20     // of its plane, on the side that is lit
#define RUN_BODY 23       // whole
#define RUN_LAMPS 24      // whole: a bit each
// Behind the runs, a record for each of the drawings that throw shadows. Its rows are the plane that it stands in, nought there and a length off it; then what a place of
// that, and 1, comes to in cells of its cover across and down, both times the last row's.
#define CASTER_WORDS 24
#define CASTER_PLANE 0
#define CASTER_ACROSS 4
#define CASTER_DOWN 8
#define CASTER_OVER 12
#define CASTER_SIZE 16    // whole: the logarithms of its cells across, and down in the high half
#define CASTER_PRODUCT 17 // whole: which of the node's products its cover is
#define CASTER_LAMPS 18   // whole: a bit for each that it takes light of
#define CASTER_ALPHA 19
#define CASTER_LAST 20    // whole: the last cell across and down that may hold something, from the first one on
// A cover (engine.cover2d): cells as many as a power of two each way, two halves of a word each, 0 to 65535, row after row; then those of half as many each way and one at
// least, by the mean, down to one. Behind them the same of COVER_ENDS halvings and more, a word each: the least and the most that lies in one.
#define COVER_ENDS 2
#define COVER_MOST 10     // the logarithm of the most cells across or down

// How a lens copy that is lit has the light: a run's LIGHT_WORDS, then these, by which its cells lie among the frame's pixels.
#define COPY_LIT_WORDS 16
#define COPY_LIT_TURN 8   // what x, then y, gain by a cell across, then down
#define COPY_LIT_FROM 12  // and the first cell's middle

// What a layer is under a tile of the frame, four bits each, eight to a word: whether it shows, whether anything finer
// than a smooth change does, and whether it hides all behind it.
#define SEEN_SHOWS 1
#define SEEN_FINE 2
#define SEEN_HIDES 8

// A lens copy (engine.lens2d): a word for each of its tiles, as above, up to a multiple of four; then its cells, two words
// each, halves of premultiplied light, row after row, with one more on every side.
#define COPY_TILE 16
#define COPY_PART 64      // tiles each way of a part at most
#define COPY_REACH 10     // the most cells that a disc reaches from its middle
// The disc: one over its area in cells; then for each row of cells from -reach to reach along y, a box in its place: how many
// cells beside the middle it holds whole (-1: not even that one), the part (binary32) that it has of the next one on either
// side, and how much of the row's height it has in the middle (binary32), which the box has all along.
#define DISC_FIRST 1
#define DISC_ROW_WORDS 3
