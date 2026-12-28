// The paint table, in uint32 words; included by the Slang kernels too. A row for each draw, then what the gradients'
// rows name: places and lists of colours, by their first word from the table's start. The places of blurred pictures and
// images lie in a buffer of their own, since they hold addresses, which only the pass that draws them knows.
#pragma once

// A row, by its paint. Solid: its premultiplied colour in 2^-24, and 1 - alpha as binary32. A gradient: the form T, its
// opacity, its list's word, and in PAINT_MORE its reach if it is linear, or the word of its place. A blurred picture or an
// image: its tint, and its place in fours of words; the picture that a shader of the package makes for the draw likewise. A field: its opacity, its list's word, and in PAINT_MORE its first set's
// place in fours of words. A form: its opacity, and its record's word. What is not a word or said otherwise is binary32.
#define PAINT_WORDS 8
#define PAINT_KEEP 4    // solid
#define PAINT_AT 4      // the others: the list, or a picture's place
#define PAINT_ENTITY 5
#define PAINT_WHAT 6  // kind | PAINT_BLENDS(blend) | spread << 8 | the bits below
#define PAINT_MORE 7
#define PAINT_SOLID 0u
#define PAINT_LINEAR 1u
#define PAINT_RADIAL 2u
#define PAINT_PICTURE 3u
#define PAINT_IMAGE 4u
#define PAINT_LAYER 5u  // a kept layer, whose place is layer_layout.h's
#define PAINT_FIELD 6u
#define PAINT_FORM 7u
#define PAINT_SHADER 9u  // what a shader of the package gives each pixel (SHADED_*)
#define PAINT_SOFT 8u  // one colour, but for its soft edge: a row as a solid's
#define PAINT_VIEW 10u  // a view, whose place is VIEW_WORDS
// The blend, its low four bits above the kind, the other two above all else.
#define PAINT_BLEND(what) ((((what) >> 4) & 15u) | (((what) >> 20) & 48u))
#define PAINT_BLENDS(mode) ((((mode) & 15u) << 4) | (((mode) & 48u) << 20))
#define PAINT_BLEND_BITS 0x30000f0u
#define PAINT_NOT_PLAIN 0x30000ffu  // a solid of normal blending has none of these
#define PAINT_SPREAD(what) (((what) >> 8) & 3u)
#define PAINT_OPAQUE 1024u
// Its colour takes what few draws need: a gradient a pixel's mean or no colour somewhere, a blurred picture several
// reads or four alphas, an image, a kept layer. A kernel that knew how would hold registers for it at every pixel and draw all others slowly, so tiles
// with such a paint are drawn by a kernel of their own.
#define PAINT_RARE 2048u
// It lies on the drawing at rest: a pixel's place is found in a net (NET_*). The net's word is in PAINT_MORE of a picture
// or an image, in a field's place, and past a gradient's, which a linear one then has too.
#define PAINT_BENT 0x200000u
// Its colour counts as much as the draw's soft edge has of the pixel (EDGE_*), whose record's word is then in PAINT_MORE; that
// record has the word that stood there. The draw covers all that the edge reaches.
#define PAINT_EDGE 0x400000u
// Of those with PAINT_RARE, the ones that the kernels for images and blurred pictures don't know either: a net, a field, a
// form, a soft edge, and a gradient with a light of its own or a grain. And of any draw a blend that few have (BLEND_FURTHER).
#define PAINT_DRAWN(what) (((what) & 15u) >= PAINT_FIELD || ((what) & (PAINT_BENT | PAINT_EDGE | PAINT_PLACED)) != 0u || BLEND_FURTHER(PAINT_BLEND(what)))
// Those that `coverage_few` knows, which draws the tiles that have no other: a solid, a gradient or a blurred picture that is
// not PAINT_RARE, and an image with IMAGE_ROWS. A picture whose blur grows (PICTURE_GROWN) is one of them, and PAINT_RARE where
// a step of it isn't one of one read; `coverage_many` doesn't know it, so a tile that has it beside other rare paints is a
// PAINT_DRAWN one's.
#define PAINT_GROWS(what) (((what) & (15u | PAINT_PLACED | PAINT_RARE | PAINT_BENT | PAINT_EDGE)) == (PAINT_PICTURE | PAINT_PLACED) && !BLEND_FURTHER(PAINT_BLEND(what)))
#define PAINT_LEAN(what) (((what) & PAINT_RARE) == 0u || (((what) & 15u) == PAINT_IMAGE && ((what) & (IMAGE_ROWS | PAINT_BENT | PAINT_EDGE)) == IMAGE_ROWS))
// A PAINT_RARE gradient may be as one that is not, all over a tile: with EVEN_NEEDS and none of EVEN_BUT, where the cells are
// plain that lie within EVEN_REACH times its reach of the tile's middle, as every pixel's centre does: EVEN_CELLS at most.
#define EVEN_NEEDS PLACE_PLAIN
#define EVEN_BUT (PLACE_OUTSIDE | PLACE_BELOW | PLACE_ABOVE | PAINT_BENT | PAINT_EDGE | PAINT_PLACED)
#define EVEN_REACH 22.0f
#define EVEN_CELLS 48u
// A single opaque form over a whole tile, with at most a solid under its lights. A soft edge or a group
// that took it over drops PAINT_OPAQUE. The two specializations are exclusive; zero takes the general path.
#define FORM_SIMPLE 0x10000u  // no strokes or net
#define FORM_BRUSH 0x20000u   // no shadow casters
#define FORM_EVEN 0x40000u    // an unshadowed plane under far lamps: a single colour over its entire extent
#define EVEN_PAINT(what) (((what) & 15u) == PAINT_SOLID || ((what) & (15u | FORM_EVEN | PAINT_EDGE)) == (PAINT_FORM | FORM_EVEN))
#define DIRECT_FORM(what) (((what) & (15u | PAINT_OPAQUE)) == (PAINT_FORM | PAINT_OPAQUE) ? (what) & (FORM_SIMPLE | FORM_BRUSH | FORM_EVEN) : 0u)
// What stands in a loop costs, whether or not it runs: so no kernel that lays a tile's levels holds the code of a dear paint where it need
// not. A pass before it makes the colours of these, one paint of one tile at a time, by a kernel for each class (MADE_BY), and the tile's
// record names them in place of their rows. A tile that has a draw that is PAINT_HERE is drawn by the kernels that know all paints.
#define PAINT_DEAR(what) (((what) & PAINT_RARE) != 0u || PAINT_DRAWN(what))
#define PAINT_HERE(what) (((what) & 15u) == PAINT_LAYER || ((what) & 15u) == PAINT_VIEW || ((what) & (15u | PICTURE_POINTS)) == (PAINT_PICTURE | PICTURE_POINTS) || BLEND_FURTHER(PAINT_BLEND(what)))
#define MADE_BY(what) (((what) & PAINT_EDGE) != 0u ? MADE_PAINT : (DIRECT_FORM(what) & FORM_SIMPLE) != 0u ? MADE_FORM : (DIRECT_FORM(what) & FORM_BRUSH) != 0u ? MADE_BRUSH : ((what) & 15u) == PAINT_IMAGE ? MADE_IMAGE : MADE_PAINT)
#define MADE_FORM 0u
#define MADE_BRUSH 1u
#define MADE_PAINT 2u  // whatever has no class of its own
#define MADE_IMAGE 3u
#define MADE_CLASSES 4
#define MADE_ENTRY 0x20000000u  // in a record's entry, the lower bits the number of what was made; its row lies there (bin_layout.h, V_JOBS)
#define MADE_WORDS 512          // 256 pixels of sixteen bits a channel
// What is even in lean tiles, laid before them (coverage2d_join.slang). First the indirect dispatches: of the tiles whose even
// layers are joined, of the others, of the first ones' complex pixels by 32, of the others' (whose tiles are the second list
// again), and of the first list's as it is and its complex pixels', where the programs had no room for all; then how much they
// take: rough sets, programs by four words, and groups of complex pixels; and how many tiles are done. At J_LISTS the first two lists,
// two words a tile; where in the programs each tile of the first has its own; and the third list, a tile's place in the first |
// which 32 << 24: J_LISTED words a tile in all. Then the programs: a head of the ops, the sets | those that the group holds << 16,
// by op which are images, and which sets are rough | the first of those << 16; the ops, eight words each; the sets, 25 values each.
// Last the rough sets, a value for each pixel of the tile.
#define J_LEAN 1u  // the lists of tiles that are joined (bin_layout.h, V_LISTS): lean ones, and V_MADE
#define J_LEAN_MADE 4u
#define J_LISTS 24
#define J_ROUGH 18
#define J_TAKEN 19
#define J_PARTS 20
#define J_DONE 21
#define J_LISTED 16  // 13, and what keeps the programs in fours
#define J_PROGRAMS(tiles) (640u * (tiles) + 4096u)
#define J_MOST_ROUGH(tiles) ((tiles) < 8192u ? (tiles) : 8192u)
#define PAINT_BITS(what) (((what) >> 12) & 15u)  // a gradient's list has 1 << that many cells
// A gradient whose light isn't what its colours say, or whose ways between them are broken up in grain: its place then has
// PLACE_LIGHT and PLACE_STOPS, a linear one's too. What else can have a light has room for it in its row, where the factor
// is on three of the four that it is multiplied by.
#define PAINT_PLACED 0x800000u
// A gradient's:
#define PLACE_PLAIN 0x10000u    // a pixel is its centre's colour, in every cell that has one; without PAINT_RARE all have
#define PLACE_MINUS 0x20000u    // the root is taken from T
#define PLACE_OUTSIDE 0x40000u  // U^2 - V^2; nothing is painted where it is negative
#define PLACE_BELOW 0x80000u    // nor where t > limit
#define PLACE_ABOVE 0x100000u   // nor where t < limit
// A blurred picture's:
#define PICTURE_COLOUR 0x10000u   // four channels, not an alpha alone
#define PICTURE_INVERSE 0x20000u  // one less the alpha
#define PICTURE_POINTS 0x40000u   // over 3D: what it lets through differs at the four positions of its samples
#define PICTURE_KEPT 0x80000u     // the kept picture counts, and
#define PICTURE_OWN 0x100000u     // the one on the frame's own pixels: by PICTURE_SHARE, if both do
#define PICTURE_GROWN PAINT_PLACED  // its blur grows: neither of these; its place is GROWN_*'s, and those of its steps follow

// schema::BlendMode and schema::Spread.
#define BLEND_NORMAL 0u
#define BLEND_PLUS 1u
#define BLEND_SCREEN 2u
#define BLEND_MULTIPLY 3u
#define BLEND_DARKEN 4u
#define BLEND_LIGHTEN 5u
#define BLEND_OVERLAY 6u
#define BLEND_SOFT_LIGHT 7u
#define BLEND_ATOP 8u
#define BLEND_COLOR_DODGE 9u
#define BLEND_COLOR_BURN 10u
#define BLEND_HARD_LIGHT 11u
#define BLEND_DIFFERENCE 12u
#define BLEND_EXCLUSION 13u
#define BLEND_HUE 14u  // from here to Luminosity of the three channels together
#define BLEND_SATURATION 15u
#define BLEND_COLOR 16u
#define BLEND_LUMINOSITY 17u
#define BLEND_PLUS_LIGHTER 18u
#define BLEND_MODES 19u
// From dodge on: the kernels that draw nearly every tile don't know them, since every pixel would pay for the code.
#define BLEND_FURTHER(mode) (((mode) & 31u) > BLEND_ATOP)
#define BLEND_KEEPS(mode) ((mode) == BLEND_PLUS || (mode) == BLEND_ATOP)  // the alpha below: it covers nothing
#define BLEND_SUMS(mode) (((mode) & 31u) == BLEND_PLUS_LIGHTER)  // the two alphas added, up to one: no factor of what is below

// Above white (Paints::above). The colours of such a step are held in units of 2^ABOVE_BITS times a flat one's, each up to
// one of them as ever, and alphas are as they are in a flat one. Most of the arithmetic is the same in any unit. Not so
// these modes, which then go by names of their own, and the luminance of a mask.
#define ABOVE_BITS 6
#define COMPOSE_ABOVE 0x40000000u  // of the compose kernels' `base`
#define COMPOSE_EXACT 0x20000000u  // the same
#define COMPOSE_CELLS 0x10000000u  // the same: C_CELLS (bin_layout.h)
#define COMPOSE_NAMES 0x08000000u  // the same: only whose the pixels are
#define BLEND_ABOVE(mode) ((mode) == BLEND_SCREEN || (mode) == BLEND_MULTIPLY || (mode) == BLEND_OVERLAY || (mode) == BLEND_SOFT_LIGHT || ((mode) > BLEND_ATOP && (mode) != BLEND_DIFFERENCE) ? (mode) + 32u : (mode))
#define BLEND_IS_ABOVE(mode) ((mode) >= 32u)
// Is the mean of blends the blend of the means, where one side varies? Under any other a tile's pixels are complex from one
// edge on. Above white a screen takes each colour up to white apart from the rest.
#define BLEND_LINEAR(mode) ((mode) == BLEND_NORMAL || (mode) == BLEND_SCREEN || (mode) == BLEND_MULTIPLY || (mode) == BLEND_ATOP || (mode) == BLEND_EXCLUSION || (mode) == BLEND_MULTIPLY + 32u)
#define SPREAD_PAD 0u
#define SPREAD_REFLECT 1u
#define SPREAD_REPEAT 2u

// A view's place, in the table: its picture is one of the node's inputs.
#define VIEW_WORDS 12
#define VIEW_TURN 0   // binary32: what a place in the picture, x then y, gains by a pixel along x, then along y
#define VIEW_FROM 4   // binary32: pixel 0's
#define VIEW_SIZE 6   // whole: the picture's width and height
#define VIEW_INDEX 8  // whole: which of the node's
#define VIEW_EXACT 9  // whole: 1 where a pixel is a pixel of it
#define VIEW_WRAP 10  // whole: what lies past its sides, a schema::Spread each, as IMAGE_WRAP_U and _V: where not PAD, the picture is all of it

// A radial gradient's place, binary32. A form is a x + b y + c for pixel (x, y), at its centre; then
//   t = T +- sqrt(U^2 +- V^2).
#define PLACE_WORDS 8
#define PLACE_U 0
#define PLACE_REACH 3  // half of the most that t changes over a pixel
#define PLACE_V 4
#define PLACE_LIMIT 7

// Of a bent one (PAINT_BENT) and one with PAINT_PLACED alone, four words longer; then of one with stops the grain's strength,
// and the stops' places in the list in binary32, never falling.
#define PLACE_NET 8
#define PLACE_LIGHT 9      // binary32: the factor on its colours
#define PLACE_GRAIN 10     // whole: the place of the grain's image, in fours of words
#define PLACE_STOPS 11     // whole: how many; 0: it has no grain
#define PLACE_STRENGTH 12  // 0 to 1
#define PLACE_FIRST 13

// A net: what its pixels' places at rest are found from, in a frame at rest whose pixels are about as large as the
// output's. The header; for each square cell of pixels where its triangles begin in the list and how many they are, one at
// least, with NET_LAPS and NET_SQUEEZES; the list, whose later ones lie above; and the triangles. Words from the net's start.
#define NET_HEADER 8
#define NET_CORNER 0     // int: the first cell's first pixel
#define NET_COLUMNS 2
#define NET_ROWS 3
#define NET_LIST 4
#define NET_TRIANGLES 5  // a whole four of words
#define NET_SHIFT 6      // a cell is 1 << that many pixels wide
#define NET_FOLDED 7     // NET_FOLDS where some of its triangles have folded over: which way round these go; and NET_SMOOTH
#define NET_FOLDS_BACK 1u  // the determinant of their shares is below 0
#define NET_FOLDS_ON 2u
#define NET_FOLDS 3u
// Of a cell's count: parts of the drawing may lie over one another in it, and its pixels are shared between two of them; and it has a
// triangle that is squeezed to less than 1 / NET_SQUEEZED of the whole's size, whose pixels are read at more than one place.
#define NET_LAPS 0x80000000u
#define NET_SQUEEZES 0x40000000u
#define NET_COUNT 0x3fffffffu
#define NET_SQUEEZED 1.5f
#define NET_ALONG 8   // at so many places at most the way it is squeezed most,
#define NET_ACROSS 4  // and across that
// Behind a net's words, or a plane's, where one of its cells has either: a map of the tiles that such a cell's pixels lie in, or may; they
// are drawn by kernels of their own. The first tile's x | y << 16; the tiles across | down << 16; and a bit for each, a row beginning a
// word. A tile past the map's is as the nearest of it, as pixels past the net's cells are.
#define CREASES_FROM 0
#define CREASES_SIZE 1
#define CREASES_BITS 2
// How places at rest go by a pixel changes from corner to corner, and not at once from triangle to triangle: before the triangles, the last
// one's first, lies for each corner of one that change by a pixel along x, then along y, the mean of what the triangles about it have.
#define NET_SMOOTH 4u
// A triangle, binary32: the shares l1 and l2 of its second and third corner as forms of a pixel's number, its first
// corner's place at rest, and the way from there to the others'. A pixel's place is that, l1 and l2 of the ways on.
#define TRIANGLE_WORDS 12
#define NET_SLACK 0.000244140625f  // 2^-12: a share that is this far below 0 is still inside
#define NET_BESIDE 0.75f    // so many pixels beside a triangle a border may still be of what it shows
#define NET_ANOTHER 2.0f    // so far from one another at rest, in pixels, are places of two parts that lie over one another in a pixel,
#define NET_CREASE 0.25f    // and so far where a net has folded over: at a crease they come together, and a line painted there jumps
#define NET_FAR 1048576.0f         // 2^20: places at rest end here

// One that has no columns is no net but a plane seen at an angle (scene::OnPlane), whose drawing's frame at rest is laid out
// at the size that its nearest part is seen at: a pixel's place is (U, V) / Q, each a form of its number, and past that the
// place in the draw's own net, if it has one. A pixel then covers any stretch of the paint, longer one way than the other.
#define NET_WITHIN 3   // whole: the draw's own net, from the table's start; 0: none
#define PLANE_Q 4      // binary32 from here on
#define PLANE_LEAST 7  // of Q
#define PLANE_U 8
#define PLANE_FINE 11  // the most pixels at rest that the shorter side of a pixel spans, held to PLANE_MOST
#define PLANE_V 12
#define PLANE_WORDS 16
#define PLANE_MOST 8.0f

// A list: the header; 1 << PAINT_BITS cells over [0, 1], four words each: the colours at a cell's ends, between which it
// is straight; its entries; and for each cell the last entry at or before its start. Colours are as pictures' are,
// premultiplied and encoded.
#define LIST_HEADER 8
#define LIST_ENTRIES 0
#define LIST_NARROW 1        // f32: the least way between two of its places that are apart
#define LIST_BEND 2          // f32: the most that its slope changes at a place; infinite where a place has two colours
#define LIST_MEAN 4          // f32: the colour over the whole period
#define CELL_NOT_PLAIN 0xffffu  // a cell of no single straight piece: red with no alpha, as no colour is
#define ENTRY_WORDS 8
#define ENTRY_PLACE 0  // f32, never falling; the first 0, the last 1
#define ENTRY_PER 1    // f32: 1 / the length of the piece that starts here, 0 without length
#define ENTRY_COLOR 2
#define ENTRY_SUM 4    // f32: the integral of the colour up to it

// The place of a blurred picture or an image: 32 words, in up to three of which pairs is the address of what it is read
// from, low word first, by PLACE_ADDRESS. Four words are read at a time, and what most pixels need comes first.
#define PICTURE_WORDS 32
#define PLACE_ADDRESSES 3
#define PLACE_ADDRESS {0, 12, 18}

// A blurred picture's. Cells are 16 bits a channel, 65535 being one: an alpha alone two to a word, low half first, or
// premultiplied and encoded, red and green in a word, blue and alpha in the next; each row begins a word. Binary32 unless
// said.
#define PICTURE_FROM 2     // u and v, in the kept picture's cells, at pixel 0's first read, less a cell
#define PICTURE_TURN 4     // what u, then v, gain by a pixel along x, then along y
#define PICTURE_SPREAD 8   // square cells: what the spline's second derivatives count, along u, v, and across
#define PICTURE_SIZE 11    // whole: its width | its height << 16
#define PICTURE_CORNER 14  // int: the pixel of the first cell of the one on the output's own pixels
#define PICTURE_EXTENT 16  // whole: that one's width | height << 16; 0: there is none
#define PICTURE_SHARE 17   // of the kept picture, where both count; the rest is the other's
//      its third address, with PICTURE_POINTS: the alphas at the four positions, as many cells, of four channels
#define PICTURE_STEP 20    // along u and v: from one read of the kept picture to the next
#define PICTURE_READS 22   // whole: along the pixel's longer side
#define PICTURE_PER 23     // 1 / the sum of the reads' weights: of the one that lies s from the middle, clamp(HALF - |s|, 0, FLAT)
#define PICTURE_HALF 24
#define PICTURE_FLAT 25
#define PICTURE_WHAT 26    // whole: of a step of a blur that grows, its own PICTURE_KEPT and PICTURE_OWN

// Of a picture whose blur grows (PICTURE_GROWN): the same picture under several blurs, each sqrt(2) times as wide as the one
// before, whose places follow this one. At a pixel the blur is q = (a x + b y + c) / (a' x + b' y + c') times as wide as the
// first of them; the two that q lies between are read, and mixed by the logarithm of the width. Below the first, where
// GROWN_SHARP is 1, lies the picture without a blur, whose place then comes before it: that is mixed by the square. Binary32
// unless said.
#define GROWN_OVER 4       // a, b, c
#define GROWN_COUNT 7      // whole: the places after this one
#define GROWN_UNDER 8      // a', b', c'; no colour where it is not above 0
#define GROWN_SHARP 11     // whole
#define GROWN_MOST 48u     // of them
#define GROWN_BEND 0.34f   // of a stretch from 1 to 2, at 1 + x, the logarithm to the base 2 is near x (1 + GROWN_BEND (1 - x))

// A sharp picture on a net: one place per density in increasing order, with the usual first address, FROM (to cell
// corners, no offset), TURN and SIZE. At the first place the number of levels. Select and filter by the triangle.
// On a plane that leans, on a net there or not, it is a single picture instead, a blurred one's place, with a read for every two
// cells that a pixel spans and not for every four, by which a sharp edge is ragged.
#define PICTURE_SHEET 0x1000u
// A pixel reads such a sheet once in each part of the drawing that it shows, however squeezed, for that one read takes in all that it covers.
#define SHEET_READ(what) (((what) & (15u | PICTURE_SHEET)) == (PAINT_PICTURE | PICTURE_SHEET))
#define SHEET_LEVELS 8
#define SHEET_RATIO 8.0f

// The place of what a shader of the package makes for a draw, its first address that of the frame's pixels that it shows in, row
// after row: premultiplied and encoded, 16 bits a channel, 65535 being one, red and green in a word, blue and alpha in the next.
// Whole:
#define SHADED_CORNER 2  // its first pixel's x | y << 16
#define SHADED_SIZE 3    // its width | its height << 16

// A field's, one for each of its sets, that follow each other, and in the first what the whole has. A cell is a word: the
// distance in its low half, the softness in the high one. PICTURE_FROM, PICTURE_TURN and PICTURE_SIZE are as a blurred
// picture's; lengths are the paint's own. Binary32 unless said.
#define FIELD_SLOPE 8      // what the distance gains along the paint's x, then y, by one of its numbers a cell along u, v
#define FIELD_DISTANCE 10  // what 65536 of a distance's number count, its weight in it
#define FIELD_SOFT 14      // the same of a softness
#define FIELD_LEAST 16     // of the first alone from here on: the least that a mix keeps of its parts' slope, 1 where that is not asked
#define FIELD_PLAIN 17     // the stretch of the list up to which a pixel shows its middle's colour
#define FIELD_OFFSET 20
#define FIELD_SOFTNESS 21
#define FIELD_PER 22       // the list's place is t FIELD_PER + FIELD_START
#define FIELD_START 23
#define FIELD_SETS 24      // whole
#define FIELD_NET 25       // whole
#define FIELD_GRAIN 26     // whole: the place of the grain's image, in fours of words; 0: none
#define FIELD_STRENGTH 27
#define FIELD_TURN 28      // what the paint's x, then y, gain by a pixel along x, then along y

// A form's record: the header; for each square cell of pixels where its pieces begin in the list and how many they are; the
// list, in the form's order; the pieces; and the lights. Words from the record's start; binary32 unless said. The form's
// space is that of its marks, y up.
#define FORM_HEADER 60
#define FORM_TURN 0       // what the form's x, then y, gain by a pixel along x, then along y
#define FORM_FROM 4       // x and y at pixel 0
#define FORM_MELT 6
#define FORM_MELT_PER 7   // 1 / (2 FORM_MELT), or 0
#define FORM_BASE 8       // the base, premultiplied
#define FORM_BACK 12      // what a pixel's x, then y, gain by one along the form's x, then along its y
#define FORM_WAY 16       // what the way to a stroke's middle, in pixels of the frame that its picture lies in, gains by red, then by green
#define FORM_STROKES 20   // whole: 1 + the place of the strokes' image, in fours of words; 0: none
#define FORM_NET 21       // whole
#define FORM_SHARE 22     // of the normal at the stroke's middle
#define FORM_FAR 23       // the longest way along either axis, in the output's pixels
#define FORM_CORNER 24    // int: the first cell's first pixel
#define FORM_COLUMNS 26
#define FORM_ROWS 27
#define FORM_LIST 28
#define FORM_PIECES 29    // a whole four of words
#define FORM_LIGHTS 30    // the same
#define FORM_COUNT 31     // of lights
#define FORM_SHIFT 32     // a cell is 1 << that many pixels wide
#define FORM_UNDER 33     // whole: 1 where the lights lie on a paint of its own, whose row is FORM_ROW; else on FORM_BASE
#define FORM_CASTERS 34   // the capsules that shade it, a whole four of words
#define FORM_CAST_LIST 35 // the list of those that LIGHT_CAST's cells name
#define FORM_SHADE 36     // red, green and blue of what lies under all lights: that times (b + the fourth s), see LIGHT_FACTOR
#define FORM_ROW 40       // PAINT_WORDS
#define FORM_CAST 48      // of their shadow: 1 / its softness; what is left where the way is none, and what a unit of it takes; how high its places are lifted
#define FORM_TORN 52      // how torn its borders are
#define FORM_TORN_PER 53  // 1 / what a border then keeps of its width; 0: not torn
#define FORM_WAY_WIDE 54  // FORM_WAY's, as one number: a unit of red is that many pixels of the frame that its picture lies in
#define FORM_CAST_PIXEL 55  // how much of a shadow's edge lies in one of the output's pixels
#define FORM_FLATS 56     // the flat things that shade it, a whole four of words: first those that take every lamp,
#define FORM_FLAT_COUNT 57  // so many, then those that take one alone (LIGHT_OWN)
#define FORM_PLANE 58     // whole: FORM_PIECES for a Plane, zero otherwise; PIECE_FROM its plane, PIECE_BY its eye
#define FORM_WIDE 59      // 1 + word offset in places of the irradiance field, or 0
#define PLANE_HORIZON 0.000001f
// Two of torn strokes in a pixel are told apart: where the middles of what is there are so far from one another (three times what
// they scatter, squared, in pixels), a stroke's middle so many pixels away at most, so that strokes are larger than a pixel, and
// neither takes more than so much of it.
#define FORM_TWO_APART 6.0f
#define FORM_TWO_FAR 6.0f
#define FORM_TWO_MOST 0.97f
// A piece.
#define PIECE_WORDS 16
#define PIECE_FROM 0      // the first mark: x, y, z, r. A picture: whole, its place in fours of words, -, the height of 0, and what 1 adds
#define PIECE_BY 4        // the way to the second
#define PIECE_ALONG 8     // that, over the square of its length along x and y: a place's share of the way; 0 of a ball
#define PIECE_FLAT 10
#define PIECE_SHAPE 11    // whole
#define PIECE_IS_CAPSULE 0u
#define PIECE_IS_SWELL 1u
#define PIECE_IS_PICTURE 2u
#define PIECE_ROUND 12    // how far, in shares, a capsule's height and radius are rounded about its ends
#define PIECE_ROUND_PER 13  // 1 / twice that
#define PIECE_SWELL_PER 14  // 1 / r^2 of a swell
#define FORM_STEEP 2.25f    // a body's height falls no steeper than its flattening times this,
#define FORM_STEEP_IN 5.0625f   // its square,
#define FORM_STEEP_OUT 6.0625f  // that and one,
#define FORM_STEEP_AT 2.46221445f  // and that one's root
// A capsule that shades it, in its caster's space at the scale of the form's, its heights over its flattening, so that it is round.
#define CAST_WORDS 16
#define CAST_TURN 0       // what x, then y, there gain by the form's x, then by its y
#define CAST_FROM 4       // the first mark: x, y, z, r, the form's place 0 being 0 there
#define CAST_BY 8         // the way to the second
#define CAST_PER 12       // 1 / that way's length; 0 of a ball
#define CAST_HIGH 13      // what z gains by a height of the form's
#define CAST_ALPHA 14     // how much of it is there
#define CAST_SPREAD 15    // what the width of its shadow's edge gains by a unit of the way, in FORM_CAST's softnesses
// A flat thing that shades it: a blurred picture's cells (PICTURE_SIZE, its first address) in a plane.
#define FLAT_WORDS 12
#define FLAT_TURN 0       // what u, then v, in cells, gain by the form's x, then by its y
#define FLAT_FROM 4       // u and v where the form's x and y are 0, less a cell and a half as a blurred picture's
#define FLAT_HIGH 6       // how high it lies,
#define FLAT_STANDS 7     // 1: over the form's plane, 0: over the place that it shades
#define FLAT_ALPHA 8      // how much of it is there
#define FLAT_PICTURE 9    // whole: its place in fours of words, with
#define FLAT_COLOUR 0x80000000u   // its cells have colours, which what comes through it takes (of an inverse that takes one lamp alone)
#define FLAT_OVER_ALL 0x40000000u // what is higher than it is as if right under it
#define FLAT_SHEET 0x20000000u    // a sheet: FLAT_TURN and the next word are SHEET and the number of LEVELs
#define FLAT_SHADOW 0x10000000u   // takes one lamp, but with those that take every one
#define FLAT_LEVELS 0x08000000u   // on a plane that leans: FLAT_TURN and the next word are the place of its LEVELs, a sheet's, and their number
#define FLAT_AT 0x07FFFFFFu
// In place of a single flat picture: the sheet's five marks (plane, three rows, edge), then one LEVEL per
// picture in order from sharp to soft. Each has the map to cells as FLAT_TURN, the width of the blur in
// drawing units and the place of its first word as FLAT_PICTURE without flags.
#define FORM_SHEET_WORDS 20
#define LEVEL_WORDS 8
#define LEVEL_WIDTH 6
#define LEVEL_PICTURE 7
#define FLAT_FAR 10       // 1 / the farthest its shadow goes; 0: as far as the lamp has it go
#define FLAT_INVERSE 11   // 1: it takes what the picture leaves, however far off, else 0
// A light.
#define LIGHT_WORDS 24
#define LIGHT_LAMP 0      // x, y, z
#define LIGHT_AT 3
#define LIGHT_SOFTNESS 4
#define LIGHT_GRAIN 5
#define LIGHT_GAIN 6
#define LIGHT_CUT 7
#define LIGHT_REACH_PER 8  // 1 / reach^2, 0 without one
#define LIGHT_RIM 9
#define LIGHT_RIM_PER 10   // 0: everywhere
#define LIGHT_LIST 11      // whole, from the table's start
#define LIGHT_PER 12       // the list's place is t LIGHT_PER + LIGHT_START
#define LIGHT_START 13
#define LIGHT_PLAIN 14     // as FIELD_PLAIN
#define LIGHT_WHAT 15      // whole: the bits below | the list's bits << 8
#define LIGHT_FAR 1u
#define LIGHT_ADD 2u
#define LIGHT_ON_BASE 4u   // its colour is of the paint under it; its list gives its alpha
#define LIGHT_SHADED 8u    // LIGHT_SHADOWED, LIGHT_CAST and LIGHT_OWN say how much
#define LIGHT_PREPARED 16u  // LIGHT_FACTOR holds a far lamp's list colour over an entire plane (without LIGHT_ON_BASE)
#define LIGHT_FACTOR 16    // that colour: red, green and blue times (b + the fourth s), b the paint's own colour in linear light, s = min(1, 20 Y(b))^2
#define LIGHT_SHADOWED 20  // how much of it a shadow takes
#define LIGHT_CAST 21      // whole: where the cells begin that say, for each cell of the form's, where the capsules
                           // that can shade it from this lamp begin in the list, and how many they are
#define LIGHT_OWN 22       // whole: the first of the flat things that take this lamp alone,
#define LIGHT_OWN_COUNT 23 // and how many

// A soft edge's record: the header; for each square cell of pixels where its pieces begin in the list, and how many they are
// << 8 | the winding at its middle + 128; the list, in the outline's order; the pieces, two ends each in pixels, y down; and
// the places that say how soft the edge is about them. Words from the record's start; binary32 unless said.
#define EDGE_HEADER 24
#define EDGE_CORNER 0      // int: the first cell's first pixel
#define EDGE_COLUMNS 2
#define EDGE_ROWS 3
#define EDGE_SHIFT 4       // a cell is 1 << that many pixels wide
#define EDGE_LIST 5
#define EDGE_PIECES 6      // a whole four of words
#define EDGE_PLACES 7      // the same
#define EDGE_COUNT 8       // of places
#define EDGE_MORE 9        // whole: what stood in the row's PAINT_MORE
#define EDGE_FLAGS 10
#define EDGE_EVEN_ODD 1u
#define EDGE_STOPS 2u      // the colour is multiplied by a list's at the depth in the edge, and not by the share inside
#define EDGE_HALF 11       // half of the softness where no places say it
#define EDGE_GRAIN 12      // whole: 1 + the place of the grain's image, in fours of words; 0: none
#define EDGE_STRENGTH 13   // of it, 0 to 1
#define EDGE_COLOURS 14    // whole: the list, from the table's start
#define EDGE_BITS 15       // whole: the list's
#define EDGE_PER 16        // the list's place is t EDGE_PER + EDGE_START
#define EDGE_START 17
#define EDGE_PLAIN 18      // as FIELD_PLAIN
#define EDGE_LEAST 0.8164966f  // half the softness of a hard edge: as wide as a pixel is
#define EDGE_AT_X 0.501953125f  // where in a pixel the edge is asked for: its middle, but for what keeps it off round coordinates
#define EDGE_AT_Y 0.503173828125f
#define EDGE_MIDDLE_X 0.376953125f  // the same of a cell's middle
#define EDGE_MIDDLE_Y 0.212890625f
// A place: x and y in pixels, and half the softness there.
#define EDGE_PLACE_WORDS 4

// The four positions of a pixel's 3D samples, from its middle.
#define POINTS_X {-0.125f, 0.375f, -0.375f, 0.125f}
#define POINTS_Y {-0.375f, -0.125f, 0.125f, 0.375f}

// An image's. Its copies are each half as wide and high as the one before, rounded up: a pixel a word, premultiplied,
// encoded, eight bits a channel from red up, with IMAGE_BEFORE pixels of what lies before it and IMAGE_AFTER of what lies
// past it along both axes. It is read from two copies that follow each other, the finer and the coarser. f32: a binary32.
// In an image's `what`: it is upright, read once from its finer copy, no smaller than there, and at least 16 pixels high and wide
// if it repeats: so a tile sees at most 25 rows of it, on two sides of one border at most.
#define IMAGE_ROWS 0x10000u
#define IMAGE_BEFORE 2
#define IMAGE_AFTER 3
#define IMAGE_PITCH 2      // the finer copy's words a row, and
#define IMAGE_COARSER 14   // the coarser one's
#define IMAGE_FLAGS 3
#define IMAGE_TINTED 1u    // only its alpha counts
#define IMAGE_INVERSE 2u   // one less that
#define IMAGE_SQUARE 4u    // its pixels keep their edges
#define IMAGE_OPAQUE 8u    // it has no alpha below one
#define IMAGE_WRAP_U(flags) (((flags) >> 4) & 3u)  // what lies past its sides, a schema::Spread
#define IMAGE_WRAP_V(flags) (((flags) >> 6) & 3u)
#define IMAGE_REFLECT 1u
#define IMAGE_BITS(flags) (((flags) >> 8) & 63u)  // below a pixel of the finer copy in its coordinates, 16 to 30
#define IMAGE_LIGHT 16384u // on a plane: two words a pixel, premultiplied linear light, sixteen bits a channel from red up
#define IMAGE_CODES 32768u // with it: but the finer copy is the image itself, in codes. What lies between its pixels is mixed in them,
                           // as flat, and only what a pixel sees of it in light
#define IMAGE_TURN 4       // int: what u, then v, gain by a pixel along x, then along y
#define IMAGE_FROM 8       // int64: u and v at pixel 0's first read
#define IMAGE_READS 15     // along the pixel's longer side, an odd number
#define IMAGE_SHARE 16     // f32: of the coarser copy; 0: it is not there
#define IMAGE_PER 17       // f32: what the reads' sum counts
#define IMAGE_END 20       // int64: the image's width and height
#define IMAGE_STEP 24      // int, along u and v: from one read to the next
#define IMAGE_LAST 26      // f32: what the first and the last read count beside the others
#define IMAGE_SHARP 28     // f32, with IMAGE_SQUARE: what a pixel of the finer, then of the coarser copy measures in the frame's along u, v, 1 or more
// One on a plane (PLANE_*) has all copies from the finer on in one, as a word and a pitch (in pixels) for each and then their words: a
// pixel chooses two of them itself, and how often it reads. IMAGE_FROM is then its middle's, and of the words after it only
// IMAGE_END counts, and these.
#define IMAGE_COPIES 25    // whole: how many
#define IMAGE_GRAIN 26     // f32: twice what a pixel of the image measures at rest: of a grain, up to what a pixel may span
#define IMAGE_GAIN 28      // f32: what u, then v, gain by a pixel at rest along x, then along y, in pixels of the finer copy
#define IMAGE_LONGEST 0.0666666701f  // 1 / 15: the shorter side of a pixel counts as so much of the longer at least
// What a picture on a plane, whose cells are a pixel at rest wide or a third of its blur, is read with at most.
#define PICTURE_ALONG 16.0f
#define PICTURE_ACROSS 4.0f
#define EDGE_ALONG 8.0f    // the same of an edge
