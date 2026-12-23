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
// the paint table's word of what it is (paint_layout.h). A gradient's four
// colour words are its row's; what they name follows the draws. No P6 clears.
#pragma once

#define G2_DRAW_WORDS 16  // original, path, LastMap (8), flags, colour (4), entity
#define G2_GRADIENT 0xf00u        // in its flags: not a solid
#define G2_DX_WORDS 8     // tx0, ty0, bw, bh, verb base, path-tile base, row base, reserved
#define G2_PT_WORDS 4
#define G2_SEG_WORDS 4
#define G2_ENT_WORDS 2
#define G2_HEADER 6       // verbs, first point word, bounds x0 y0 x1 y1
#define G2_CHORD_WORDS 3
#define G2_VERB_WORDS 3   // points in verb incl start, start point index, first following point
#define G2_GRID_BITS 10
#define G2_GRID (1 << G2_GRID_BITS)
#define G2_TILE_GRID_BITS (G2_GRID_BITS + 4)
#define G2_TILE_GRID (1 << G2_TILE_GRID_BITS)
#define G2_SCAN 256
#define G2_SCAN_LOADS 4   // records a lane takes at a step of a scan (16 took a third longer on the L4)
#define G2_ROW_LOADS 8     // and path tiles at a step along a row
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
#define R_COUNT 9
#define C_PROMISE (C_REG + 2 * R_COUNT)
#define C_BASE (C_PROMISE + B_COUNT)  // the colour the draws lie on, 2^-24; alpha 0: nothing
#define C_WORDS (C_BASE + 4)

// Report. P0 writes the entire slot, then every pass keeps its own
// (promised, found) pairs. Passes read only completed predecessors' errors.
#define K_ARGS 0    // P4 -> P6 indirect dispatch, xyz
#define K_ERROR 3   // six words: defect or out of capacity per stage
#define K_PAIRS 9
#define K_WORDS (K_PAIRS + 2 * B_COUNT)  // what is read back
#define K_HARD K_WORDS                   // 3 words and one a tile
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
#define B_PAIRS 17
#define B_SCAN_DEPTH 18
#define B_LIVE 19
#define B_PLACE_STEPS 20
#define B_ENTRY_CURSOR 26
#define B_SEG_CURSOR 27
#define B_CHORDS 28      // total, then the most of a verb
#define B_COUNT 30
