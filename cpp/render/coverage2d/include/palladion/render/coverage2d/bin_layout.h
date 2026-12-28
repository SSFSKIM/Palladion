// P0..P5, in uint32 words. Included by the Slang kernels too.
// P6: one group per tile to draw (K_ARGS.xyz); its id is R_TLIST[group].
// [R_TOFF[tile], R_TOFF[tile+1]) indexes R_ENT. A tile not in the list has
// one value, and G2_FLAT in its R_TCNT: empty, or few entries, all solid.
// Every entry is {compact draw ordinal, path tile}. Rank by ordinal, NOT
// scatter order; cut below the last opaque solid. R_PT[path tile] holds
// {segment count, end cursor, signed corner winding, first incidence}.
// Count zero is solid. R_SEGT[first..first+count) is a multiset of directed
// int4s (x0,y0,x1,y1) in absolute 2^-10 px units. The draw's word 0 is the
// original composed index; flags bit 0 even/odd, bit 1 opaque, and from bit 8
// the paint table's word of what it is (paint_layout.h), whose rows follow the
// draws. No P6 clears.
// A step with groups or such paints has more passes between P5 and P6: see below, "Groups".
#pragma once

#define G2_DRAW_WORDS 16  // original, path, LastMap (8), flags, colour (4), entity
#define G2_GRADIENT 0xf00u        // in its flags: not a solid
#define G2_PAINTED 0xff30u        // not a solid of normal blending
// Bits 8 on of the flags are the paint table's word of what it is, whose bits 24 and 25 don't fit there: they are 4 and 5.
#define G2_OF_WHAT(what) (((what) << 8) | (((what) >> 20) & 0x30u))
#define G2_WHAT(flags) (((flags) >> 8) | (((flags) & 0x30u) << 20))
#define G2_GROUPED 4u             // it lies in a group
#define G2_WHITE 8u               // a solid of opaque white
// Tiles where it paints nothing, or hides all below, are told apart (paint_tiles.h): the words of its colour then are the
// word, from the draws' start, where two bits a tile begin, sixteen tiles a word and each row its own; the first tile's
// x | y << 16; and the tiles across and down, the same.
#define G2_TILED 64u
#define G2_NOTHING 1u
#define G2_WHOLE 2u
#define G2_DX_WORDS 8     // tx0, ty0, bw, bh, verb base, path-tile base, row base, reserved
#define G2_PT_WORDS 4
#define G2_SEG_WORDS 4
#define G2_ENT_WORDS 2
#define G2_HEADER 6       // verbs, first point word, bounds x0 y0 x1 y1
#define G2_CHORD_WORDS 3
#define G2_VERB_WORDS 3   // points in verb incl start, start point index, first following point
// Or a side of a stroke's cubic (stroke_sides.h): 2 | G2_SIDE | its chords << 8, the point it starts from, which the one it
// ends in follows, and the first of the cubic's four points, with G2_SIDE_BACK where it goes along them from the last on.
// A path with sides has two words before its points: how many points after one of a cubic's there is what rounding it left out
// (0: it has none), and half the stroke's width.
#define G2_SIDE 0x80u
#define G2_SIDE_BACK 0x80000000u
#define G2_GRID_BITS 10
#define G2_GRID (1 << G2_GRID_BITS)
#define G2_TILE_GRID_BITS (G2_GRID_BITS + 4)
#define G2_TILE_GRID (1 << G2_TILE_GRID_BITS)
#define G2_SCAN 256
#define G2_SCAN_LOADS 4   // records a lane takes at a step of a scan (16 took a third longer on the L4)
#define G2_ROW_LOADS 8     // and path tiles at a step along a row
#define G2_PLACE_TILES 8   // path tiles that a lane of P5 places
#define G2_BLOCK (G2_SCAN_LOADS * G2_SCAN)
#define G2_MAX_BLOCKS 64
#define G2_CLIP_DEPTH 24
#define G2_MAX_ENT 512
#define G2_MAX_FLAT 16            // entries of a tile the record pass composites itself
#define G2_FLAT 0x80000000u       // in R_TCNT from P4 on; the entries are its low half

// Constants (read only).
#define C_WA 0
#define C_HA 1
#define C_TX 2
#define C_TY 3
#define C_ND 4
#define C_TOL 5
#define C_BANDO 6
#define C_BANDI 10
#define C_REG 14  // {offset in work, capacity in records} per region
#define R_DRAWX 0
#define R_PT 1
#define R_SEGT 2
#define R_ENT 3
#define R_TCNT 4
#define R_TOFF 5
#define R_TLIST 6
// What a kernel of P6 leaves to the next: that one's indirect dispatch (xyz,
// the count 0 from P0), then the tiles, the reason in each one's top byte.
// coverage2d_tile leaves to coverage2d_batch here, and that to coverage2d_fine
// in the report, at K_HARD: no pass may write the slot of its own dispatch.
#define R_DENSE 7
#define R_CHORD 8  // P2 -> P2 and P5: verb, draw, chord | chords << 13 | reversed << 26
#define R_STEPS 9   // the folded lists
#define R_HELD 10   // G2_HELD_WORDS a tile that the cover passes draw
#define R_COVERS 11 // G2_COVER_WORDS an edge list whose coverage they take
#define R_ARGS 12   // the indirect dispatches of coverDraws, layTiles and the deep coverDraws, xyz each
#define R_ROOM 13   // foldAny's arrays
#define R_PIECES 14 // of a sweep, G2_PIECE_WORDS each (below, "Sweeps")
#define R_COUNT 15
#define C_PROMISE (C_REG + 2 * R_COUNT)
#define C_BASE (C_PROMISE + B_COUNT)  // these where a step folds: the colour the draws lie on, 2^-24; alpha 0: nothing
#define C_ROWS (C_BASE + 4)            // a paint's row of eight words, less its number: in such rows from the draws' start
#define C_GROUP_OF (C_BASE + 5)        // word there: by draw, its innermost group and the first of its further paints
#define C_GROUPS (C_BASE + 6)          // word there: the groups' records
#define C_ENDS (C_BASE + 7)            // word there: their ends (streams.h)
#define C_COVER (C_BASE + 8)           // words in the cover slot, where begin: V_*
// The tiles that are drawn, where not all are: from x, y and up to x, y. The end's x is 0: all. The others hold nothing, and
// the pixels lie as if there were none but these.
#define C_WINDOW (C_COVER + V_COUNT)
#define C_ABOVE (C_WINDOW + 4)         // by how many bits a colour is held lower than its alpha: 0, or ABOVE_BITS (paint_layout.h)
// Of a step whose draws are bounded by what can be seen of them (seen.h), else 0: a draw has no path tile for all of its
// box then, but one for each tile of its runs. Words there:
#define C_SEEN (C_ABOVE + 1)      // by draw: its box x | y << 16, width | height << 16, its path tiles, its first of the rows
#define C_ROW_RUNS (C_ABOVE + 2)  // by row of a draw's box: the first of its runs, those of the next behind them
#define C_RUNS (C_ABOVE + 3)      // G2_RUN_WORDS a run, in the order of their path tiles
#define C_RUN_COUNT (C_ABOVE + 4)
#define C_DEEP (C_ABOVE + 5)      // G2_DEEP_WORDS a tile that `foldAny` folds
#define C_DEEPS (C_ABOVE + 6)     // how many
#define C_DEEP_BITS (C_ABOVE + 7) // a bit a tile: whether it is one of those
#define C_UNNAMED (C_ABOVE + 8)   // whether the step folds for this alone: then no tile's record says that all of it is opaque, as the CPU's don't
#define C_CELLS (C_ABOVE + 9)     // whether a pixel is a cell of a blurred picture: sixteen bits a channel in place of halves, and no alphas at its points
// Of a sweep, else 0. By how many words its draws at its begin, and those at its end, lie behind those in its middle (int); words
// there: by draw the tiles that it sweeps, and by tile a bit where nothing moves in the frame; which part it is, and the most looks that a pixel has in it.
#define C_POSES (C_ABOVE + 10)
#define C_SWEPT (C_ABOVE + 12)
#define C_STILL (C_ABOVE + 13)
#define C_PART (C_ABOVE + 14)
#define C_MOST_LOOKS (C_ABOVE + 15)
#define C_WORDS (C_ABOVE + 16)
#define G2_RUN_WORDS 4   // x | end << 16, first path tile, draw, row of tiles
#define G2_DEEP_WORDS 4  // tile, first word in R_ROOM, entries and steps at most

// Groups (groups.h), and paints. `foldTiles` folds each tile that has some, and
// `foldDeep` those with more than that has room for. What is left with no level,
// no clip's edge and only solid draws of normal blending stays P6's: its entries
// lie in paint order, cut, and G2_ORDERED says so; one that took over a group
// names the row of its further paint, which follow the draws' rows. Any other
// tile is HELD: its folded list goes to R_STEPS, and the next passes take over
// what the CPU does for the records member. Three take the coverage of one path
// in one tile, by itself, so that nothing about the tile bounds it:
// `coverDraws` finds the pixels that a path of few segments touches,
// `coverPixels` takes those, and the deep `coverDraws` the paths of more
// segments. `layTiles` lays the clips over it and writes the tile's record as
// record.h has it. The records member's own kernels composite those: they alone
// know paints.
#define G2_ORDERED 0x40000000u    // in R_TCNT
#define G2_HELD 0x20000000u
#define G2_OPAQUE 0x10000000u     // held, and all of it opaque
#define G2_VALUE 0x08000000u      // held, and one value: the levels' kernel writes its record
#define G2_DEEP 0x04000000u       // left to `foldDeep`; nothing else reads it
#define G2_MOST_STEPS 1024        // entries and borders of a tile before folding
#define G2_MOST_OPEN 32           // groups in one another that clip or isolate
#define G2_MOST_LEVELS 16         // streams.h's kMostLevels
#define G2_HELD_WORDS 4   // tile, place in R_STEPS, steps | H_*, layers | clips << 16
#define H_SAMPLED 0x80000000u
#define H_LIT 0x08000000u  // a single FORM_SIMPLE or FORM_BRUSH, with no edge
#define H_BRUSH 0x04000000u
#define H_VALUE 0x40000000u
#define H_KIND(word) (((word) >> 28) & 3u)  // edged, few, many or drawn (streams.h)
// In R_STEPS: the record's entries, then for each edged one its own cover and
// its innermost clip, then for each clip its cover and the next one out. The
// covers and clips are numbered in R_COVERS and here; G2_NONE is none.
#define G2_NONE 0xffffffffu
#define G2_COVER_WORDS 2  // tile | rule << 30 | clip << 31, path tile
#define G2_GROUP_WORDS 8  // first, last and mask's first draw, the one around it, GROUP_*, its end
#define GROUP_CLIPPED 1u
#define GROUP_ISOLATED 2u
#define GROUP_MASKED 4u
#define GROUP_LUMINANCE 8u
#define GROUP_NORMAL 16u
#define GROUP_PLUS 32u
#define GROUP_WHOLE 64u   // of opacity 1

// Sweeps (sweep.h): what of a step moves while the shutter is open, drawn at the times that each pixel finds for itself. The shutter is
// in 1, 2, 4 or 8 parts, each an upload whose draws have their place at three times: its middle, which the draws are of, its begin
// and its end, whose draws lie elsewhere (C_POSES). A path has the same verbs in all three. P0 to P5 bin what a chord
// sweeps, with a point at m + t w + t t b for t from -1/2 to 1/2 (coverage2d_sweep.slang); R_SEGT names pieces of R_PIECES.
// Folding holds every tile. Then `nearDraws` finds the pieces that come near each pixel, by path and tile; `lookTimes` when an edge
// comes into the pixel or leaves it, and with that at which times to look at it and what each look counts; the looks' kernels
// are the levels' with a cover that is worked out for a time (coverage2d_looks.slang), and `looksMean` leaves their mean as light.
#define G2_PIECE_WORDS 16   // m, w, b, each of a start and an end in 2^-10 px; the draw; three unused
#define G2_SWEPT_WORDS 2    // by draw: its first tile x | y << 16, and tiles across | down << 16
#define G2_COVER_OPAQUE 0x20000000u  // in R_COVERS, of a sweep: what it covers it hides
// After a tile's steps, edged entries and clips in R_STEPS: its first cover and how many it has.
#define G2_SWEEP_STEPS 2
#define SW_LISTS 4          // looks: kind | SW_MANY
#define SW_DRAWN 1u         // H_KIND above 0
#define SW_MANY 2u          // several edges in the pixel at once
#define SW_COUNTS 12        // in the cover slot, by kind how many looks the first list has, behind the lists' indirect dispatches
// Each pass of a sweep that takes from a pool goes on counting once the pool has no more, so that the frame asks for all it needs and
// only the passes behind it stop: they leave a bit each in the last word of K_ERROR.
#define SW_FOLDS 2u
#define SW_NEARS 4u
#define SW_TIMES 8u
#define SW_LOOKS 16u
#define SW_MANY_ARGS K_WORDS  // in the report, by kind the same of SW_MANY's, which grow while the first are gone over: the dispatch, the count
#define SW_LANES 256        // looks a group of a list takes
#define SW_LANES_MANY 128
#define SW_RAW_WORDS 26     // V_RAW: sixteen rows (covered | touched << 16), by two rows the first word of their pixels in the cover
                            // slot; words a pixel | rule << 31; the first segment
// A touched pixel's words (V_PIXELS): the winding at its corner in the middle, 24 bits, but for what the pieces near it add there if
// one of them moves (SW_MOVES); then by 64 of the path's segments in the tile two words, a bit each: those near it.
#define SW_MOVES 0x80000000u
// A look: the held tile's place | the pixel in it << 16 | the first entry that shows << 24; and the time in 2^-12 of its part | what it
// counts, 2^-12 of it << 12 | the first edged entry that shows << 25.
#define SW_LOOK_WORDS 2
#define SW_EVENTS 14
#define SW_MOST_LOOKS 512   // of a pixel in a frame, where all of them have room
// What the looks add up to. By tile eight words: three sums of light, its mark, and whether pixels have looks of their own; then by
// pixel of a tile four: the sums and the mark. A mark is 0, or that of the one value seen (it lies in the output then), with
// SW_VARIES where there were several.
#define SW_TILE_SUMS 8
#define SW_PIXEL_SUMS 4
#define SW_VARIES 0x80000000u
#define SW_LIGHT 134217728.0f  // 2^27

// The cover slot. First the composite's indirect dispatches: V_KINDS x 2
// lists of held tiles {tile, record's first word}, those of the second half the
// tiles with complex pixels; then the tiles of one value, 256 a group; and
// these one a group.
#define V_KINDS 4
#define V_VALUES (2 * V_KINDS)
#define V_DRAWN 3
#define V_LIT (V_VALUES + 2)  // H_LIT tiles, from the far end of V_DRAWN's list
#define V_BRUSH (V_LIT + 1)  // likewise from the far end of the drawn complex list
#define V_ARGS (V_BRUSH + 1)
#define V_FIRST 40      // where the lists begin; the values' count is the word before
#define V_LISTS 0       // two words a tile, V_VALUES + 1 lists of as many as the frame has
#define V_RAW 1         // by cover: G2_RAW_WORDS
#define V_PIXELS 2      // of the covers, three words each: the area and its four points as in a record, the mask
#define V_HEADS 3       // the records without their chunks
#define V_CHUNKS 4
#define V_COUNT 5
#define G2_RAW_WORDS 24  // sixteen rows (covered | touched << 16), then by two rows the first of V_PIXELS

// Report. P0 writes the entire slot, then every pass keeps its own
// (promised, found) pairs. Passes read only completed predecessors' errors.
#define K_ARGS 0    // P4 -> P6 indirect dispatch, xyz
// A blurred picture's two passes (coverage2d_soft.slang), their `how`: of colours; from bit SOFT_HALVINGS on, three wide, n where a
// cell is the mean of 2^n by 2^n of the drawing's; and from bit SOFT_TAPS on how many taps follow the middle's, each with the one across from it. Such a tap: x, y within 31, 2^-16.
#define SOFT_COLOUR 1u
#define SOFT_HALVINGS 1
#define SOFT_TAPS 8
#define SOFT_TAP(x, y, weight) ((weight) | (((x) + 32) << 17) | (((y) + 32) << 23))
#define K_ERROR 3   // six words: defect or out of capacity per stage
#define K_PAIRS 9
#define K_WORDS (K_PAIRS + 2 * B_COUNT)  // what is read back
#define K_PIXELS K_WORDS                 // the indirect dispatch of `coverPixels`: PIXEL_GROUPS a row, 64 lanes each
#define K_HARD (K_PIXELS + 3)            // 3 words and one a tile
#define PIXEL_GROUPS 256
#define B_POINTS 0
#define B_CLEARED 1
#define B_VERBS 2
#define B_TILES 3
#define B_ROWS 4
#define B_PREP_DEPTH 5
#define B_COUNT_STEPS 6  // total, then the most of a chord: steps, row visits, incidences
#define B_WIDTH 12
#define B_MAX_SEG 13
#define B_SLOTS 14
#define B_ENTRIES 15
#define B_MAX_ENT 16
#define B_PAIRS 17       // that P6 ranks, by tile in 256s
#define B_SCAN_DEPTH 18
#define B_LIVE 19
#define B_PLACE_STEPS 20
#define B_ENTRY_CURSOR 26
#define B_SEG_CURSOR 27
#define B_CHORDS 28      // total, then the most of a verb
#define B_STEP_WORDS 30  // of groups
#define B_HELD 31
#define B_COVERS 32
#define B_PIXELS 33
#define B_HEADS 34
#define B_CHUNK_WORDS 35
#define B_ROUGH 36       // promised 1: B_PIXELS and B_CHUNK_WORDS are what there is room for, and may be passed (Upload::rough)
#define B_PIECES 37      // of a sweep
#define B_NEAR 38        // the words of its touched pixels, and
#define B_LOOKS 39       // its looks, plain and drawn: what there is room for, and may be passed
#define B_LOOKS_DRAWN 40
#define B_COUNT 41
