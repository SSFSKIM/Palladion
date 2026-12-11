// G2's buffer layout, shared by the host (g2.cpp) and the kernels (g2_common.slang). Only #defines.
#pragma once

// binding slots (gpu.h's table)
#define G2_B_CONST 0   // frame constants (uint words, below)
#define G2_B_DRAWS 1   // per visible draw G2_DRAW_WORDS, in paint order
#define G2_B_PATHS 2   // per path G2_PATH_WORDS (resident)
#define G2_B_VERBS 3   // per verb G2_VERB_WORDS (resident)
#define G2_B_POINTS 4  // two float words per point, path-local (resident)
#define G2_B_WORK 5    // every intermediate, at the region offsets of CONST
#define G2_B_OUT 6     // RGBA8, one word a pixel (r | g << 8 | b << 16 | a << 24), rows top to bottom
#define G2_B_BS 7      // b_s, two words a pixel (four IEEE halves in the device's order), when C_FLAGS has F_BS
#define G2_B_CTR 8     // counters, errors, indirect arguments

#define G2_DRAW_WORDS 16  // path, a b c d e f, colour r g b a (float, one zero), rule | opaque << 1, fixed r g b a
#define G2_PATH_WORDS 8   // verb offset, verb count, point offset, point count, local bounds x0 y0 x1 y1 (float)
#define G2_VERB_WORDS 3   // kind | after a drawing verb << 3 | the path's last verb << 4; its first point (path-local);
                          // its contour's start point (path-local; the last move before it)
#define G2_DX_WORDS 12    // per draw (DRAWX): tx0, ty0, bw, bh, verb base, path tile base, row base, 0, 4 unused
                          // (4 lanes: the draw's index, path, transform, rule and paint)
#define G2_PT_WORDS 4     // per path tile: segments (P2 counts; P6 zeroes), delta (P2; P3 zeroes) then fill (P5;
                          // P6 zeroes), backdrop (P3), segment base (P3)
#define G2_SEG_WORDS 4    // per (segment, tile) slot: x0 y0 x1 y1 on the grid (int), contour order
#define G2_ENT_WORDS 2    // per tile entry: draw, path tile

// CONST words
#define C_W 0
#define C_H 1
#define C_WA 2
#define C_HA 3
#define C_TX 4
#define C_TY 5
#define C_ND 6        // visible draws
#define C_TOL 7       // flattening tolerance (float bits)
#define C_FLAGS 8
#define C_FZERO 9     // 0.0f (an operand the shader compiler cannot fold)
#define C_KNOB 11     // timing probes only (the output is not the function): bits name parts of P6 left out
#define C_BGPIX 10    // the background as an output pixel (RGBA8, the judge's q): a tile no draw reaches
#define F_BS 1u       // write b_s
#define F_KEYS 2u     // compute and record the tile keys (reuse on)
#define F_KEEP 4u     // write the kept-coverage form (R_KC records, R_KCI index; notes/g2.md "Kept coverage")
#define F_TLIST 16u   // probe: P6 over P4's list of tiles with entries (indirect); P6e writes the empty tiles
#define F_NODENORM 8u // the denormal rules off (src/denorm.h; only to show a test reaches them): the walk's direction
                      // compares raw coordinates
#define C_BANDO 12    // 4 floats: the band O (FXP: segments cut beyond it)
#define C_BANDI 16    // 4 floats: the frame grown by 1 px
#define C_BG 20       // 4 floats: the background in [0, 1]
#define C_POS 24      // 4 words: the 3D positions' sample indices, in the device's order
#define C_DEBUG 28    // debug: pixel index + 1 whose entries P6 writes to K_DBG (0: none)
#define C_REUSE 29    // 1: a tile whose key equals R_KEYS keeps its pixels (OUT holds the previous frame, same size)
#define C_KBANK 31    // kept coverage: bits 0: the bank this frame writes; bits 1-2: the reference's bank (3: none; a
                      // tile whose coverage key equals the reference's composites its record, by this frame's ranks);
                      // bit 3: the oracle (such tiles are computed anyway and their records compared)
#define C_NDL 30      // the display list's draws (DRAWS holds, after the C_ND records, each visible draw's display-list
                      // index, then each display-list draw's visible ordinal or ~0)
#define C_HDR 160     // 4 words: the frame header's hash (size, background, output form, tolerance, pattern)
#define C_SXQ 32      // 64 ints: floor(sample x * G2_GRID)
#define C_SYQ 96      // 64 ints
#define C_REG 164     // per region: word offset into WORK, capacity (in records)
#define R_DRAWX 0
#define R_PT 1
#define R_SEGT 2
#define R_ENT 3
#define R_TCNT 4      // per tile: entries (P3 counts; P4 zeroes; P5 fills; P6 zeroes)
#define R_TOFF 5      // per tile + 1: its first entry (P4)
#define R_KEYS 6      // per tile 4 words: the key of the pixels OUT holds for it (lane 3 bit 0: valid); kept across
                      // frames
#define R_KC 7        // kept coverage, two banks (halves) of records and chunks (words), each in G2_KC_PARTS partitions, each with its first word
                      // unused (an offset of 0 means none) and its bump counter in CTR (K_KC); words 0-7 the region's
                      // header: the writing frame's geometry key (4), its display-list draw count, G2_KC_MAGIC
#define G2_KC_HDR 8u
#define G2_KC_MAGIC 0x4B433032u
#define R_KCI 8       // two banks of per tile 5 words: its record's offset in R_KC (0: no entries, the background; ~0: no
                      // record), its coverage key (4 lanes); a tile kept from the reference points at the reference's record
#define R_TLIST 9     // with F_TLIST (a probe): the tiles with entries, in order (P4), P6's indirect grid
#define R_COUNT 10
#define G2_KC_PARTS 16u
#define C_CHDR (C_REG + 2 * R_COUNT)  // 4 words: the coverage key's header (size, tolerance, pattern; no background)
#define C_GKEY (C_CHDR + 4)          // 4 words: the frame's geometry key (draw count, shows bits, order, paths, transforms)
#define C_WORDS (C_GKEY + 4)

// CTR words
#define K_ERROR 0     // bit flags, E_*
#define K_NVERBS 1    // verbs of the frame's drawn draws (P1)
#define K_NPT 2       // path tiles (P1)
#define K_NROWS 3     // draw tile rows (P1)
#define K_NSEG 4      // (segment, tile) slots allocated (P3)
#define K_NENT 5      // tile entries (P4)
#define K_NEED 8      // per region: the records it needed when it overflowed (max)
#define K_STAT 16     // statistics: 16 words
#define S_CULLED 0    // entries below an opaque solid (P6)
#define S_COMPLEX 1   // complex pixels (P6)
#define S_MAXENT 2    // most entries in one tile (P6)
#define S_OVERFLOWS 3 // fragment merges (P6)
#define S_KEPT 4      // tiles whose pixels were kept (P6)
#define S_KCFAIL 5    // kept-coverage allocations beyond the budget (P6; their tiles have no record)
#define S_KREF 6      // tiles composited from the reference's records (P6)
#define S_ORACLE 7    // with the oracle: such tiles whose own record differs from the reference's (must be 0)
#define K_ARGS 32     // indirect argument sets, 4 words each
#define A_P2 0
#define A_P3 1
#define A_P5 2
#define A_P6 3        // with F_TLIST: P6's groups, a tile each (not set_args' 64 a group)
#define K_DBG 64      // debug: 4 words per sorted entry (draw, kind | complex << 3 | bits << 4, cov, A low)
#define K_KC 112      // kept coverage: G2_KC_PARTS bump counters (words used in each partition of R_KC)
#define CTR_WORDS 128

// errors
#define E_OVERFLOW 1u
#define E_NONFINITE 4u
#define E_CURVE 8u
#define E_CLIP 16u
#define E_ENTRIES 32u // a tile with more entries than the fine stage holds (G2_MAX_ENT)
#define E_BOUNDS 128u // a count or index read from another pass's output beyond its region (a lost barrier)
#define E_STALE 256u  // the composite-only entry refused: the records are not of this frame's geometry (or a tile has none)
#define E_LANES 64u   // a subgroup's lanes are not 32 consecutive threads of the group (the fine pass's prefix and ballots need it)

#define G2_TILE 16
// the snap grid, 2^-G2_GRID_BITS px: model.h kGridBits (g2.cpp asserts they agree), each derived constant as there
#define G2_GRID_BITS 10
#define G2_GRID (1 << G2_GRID_BITS)                  // grid units a pixel
#define G2_TILE_GRID_BITS (G2_GRID_BITS + 4)         // log2 of G2_TILE * G2_GRID
#define G2_TILE_GRID (1 << G2_TILE_GRID_BITS)        // grid units a tile
#define G2_AREA_UNIT (65536 / G2_GRID)               // the winding integral (2^16 a pixel) per grid unit of a row
#define G2_MAX_ENT 512  // at least 512: the fine pass's phase B reuses sKey, sPt and sOrd (dead after the sort) as 256- and 512-word arrays
