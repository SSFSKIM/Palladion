// G1's buffer layout, shared by the host (g1.cpp) and the kernels (g1_common.slang): binding slots, the words of
// the frame constants (CONST), the global counters (CTR) and the record strides. Only #defines, so both languages
// read it.
#pragma once

// binding slots (gpu.h's table)
#define G1_B_CONST 0    // frame constants, sample pattern, region offsets and capacities (uint words)
#define G1_B_DRAWS 1    // per draw G1_DRAW_WORDS: path, transform a..f, colour r g b a, rule, entity
#define G1_B_PATHS 2    // per path: verb offset, verb count, point offset, point count
#define G1_B_VERBS 3    // one word per verb (curve::Verb)
#define G1_B_POINTS 4   // two float words per point (path-local)
#define G1_B_WORK 5     // every intermediate array, at the region offsets of CONST
#define G1_B_PAINTS 6   // output: production's Paint, 12 words
#define G1_B_DATA 7     // output: strip data words (absolute offsets)
#define G1_B_TILES 8    // output: 4 words per wide tile (command start, count, 0, complex bits)
#define G1_B_CMDS 9     // output: 2 words per command
#define G1_B_LISTS 10   // output: simple wide tiles (ascending), then complex ones (ascending)
#define G1_B_CTR 11     // counters, overflow flags, indirect dispatch arguments

#define G1_DRAW_WORDS 16
#define G1_ITEM_WORDS 16
#define G1_PAIR_WORDS 16
#define G1_PIECE_WORDS 16
#define G1_PAINT_WORDS 12

// CONST words
#define C_W 0
#define C_H 1
#define C_WA 2
#define C_HA 3
#define C_WW 4
#define C_NROWS 5
#define C_NTW 6         // wide tiles per row
#define C_NT4 7         // 4x4 tiles per row
#define C_NDRAWS 8
#define C_MODE 9        // 0 hybrid64 (the only mode built)
#define C_TOL 10        // flattening tolerance, float bits
#define C_MAXPAINTS 11  // visible draws allowed (65536: the 16-bit paint index)
#define C_SX 16         // 64 floats: the pattern's x, sample k in row k
#define C_SY 80         // 64 floats
#define C_P4X 144       // 4 floats: the 3D positions sorted by mask bit (production's pat4)
#define C_P4Y 148
#define C_ORDER4 152    // 4 words: pat4 slot j holds 3D position order4[j]
// the FXP rule (G1_FXP builds): the pattern on the grid of 2^-8 px (ints), the guard bands (floats)
#define C_SXQ 160       // 64 ints: floor(sample x * 256)
#define C_SYQ 224       // 64 ints
#define C_SXQ4 288      // 4 ints: the 3D positions in pat4 order
#define C_SYQ4 292
#define C_BANDO 296     // 4 floats: x0 y0 x1 y1 of the band O (segments cut beyond it)
#define C_BANDI 300     // 4 floats: the frame grown by 1 px
// region offsets (words into WORK) and capacities (elements), 2 words each: offset then capacity
#define C_REG 320
#define R_FLAGS 0       // per draw: visible flag, then its item index (scanned in place)
#define R_ITEMS 1       // per item G1_ITEM_WORDS
#define R_ICNT 2        // per item 2 words: segment bound, contour bound (scanned in place to bases)
#define R_SEGS 3        // 4 float words per segment
#define R_CONT 4        // contour starts, item-relative
#define R_PCNT 5        // per item: pair count (scanned in place to pair bases)
#define R_PAIRS 6       // per pair G1_PAIR_WORDS
#define R_BCNT 7        // per pair 2 words: bucket count, piece count (scanned to offsets), then running fill
#define R_BUCKET 8      // 2 words per entry: segment, piece position
#define R_PIECES 9      // per piece G1_PIECE_WORDS
#define R_OWNER 10      // per (strip row, 4x4 tile): owning item + 1 (0 none), bit 31: complex
#define R_SCRATCH 11    // sweep sort scratch, per pair at its R_PSIZE offset
#define R_SPANS 12      // 4 words per span: x0, x1, op, off (pair-relative data offset), per pair at its R_PSIZE offset
#define R_ROWCNT 13     // per row: pairs in the row (scanned to offsets)
#define R_ROWPAIRS 14   // per row its pairs in item order
#define R_ROWCMD 15     // per row: commands (scanned to bases)
#define R_WTFLAG 16     // per wide tile: complex (scanned to the complex list rank)
#define R_SCANTMP 17    // scan block sums
#define R_ROWDATA 18    // per row-major pair: its data words (scanned to its final offset)
#define R_DATAUB 19     // the sweep's data, per pair at an upper bound (prefix-summed, so placement is fixed)
#define R_PSIZE 20      // per pair 3 words: sort scratch, data bound, span bound (scanned to offsets)
#define R_IVB 21        // per item: its verb count (scanned to its first verb's global index)
#define R_VP 22         // per verb 2 words: points, is-a-move (scanned: point index, moves before)
#define R_VTB 23        // per verb 2 words: targets (line() calls), begins (scanned: their offsets = segment and
                        // contour bounds' prefix sums, so an item's bases are its first verb's)
#define R_VK 24         // per verb: segments kept (zero-length drop), scanned
#define R_VR 25         // per verb: records a contour start (0 or 1), scanned
#define R_CSTART 26     // per move (global ordinal): its item-local point index
#define R_BKEPT 27      // per begin (global ordinal): segments kept up to it (global, inclusive)
#define R_IB 28         // per item: its segment blocks of 32 (scanned to its first block)
#define R_BSPAN 29      // per block 2 words: first and last strip row its segments reach (last < first: none)
#define R_BSZ 30        // per block: rows in its span (scanned to its R_BROW base)
#define R_BROW 31       // per (block, row of its span) 2 words: entries and pieces, then their offsets in the pair
#define R_TCNT 32       // per pair 2 words: its chunks of the sweep (kSweepChunk tiles each) and its distinct 4 x 4
                        // tiles (scanned: its first chunk's and first tile's global index)
#define R_TRES 33       // per tile (global): op | gap filled before it << 4 | data words << 8
#define R_RBSPAN 34     // per block of 32 items 2 words: first and last strip row of its items
#define R_RBSZ 35       // per item block: rows in its span (scanned to its R_RBROW base)
#define R_RBROW 36      // per (item block, row of its span): pairs, then their offset in the row
#define R_ABSPAN 37     // per block of 32 row-major pairs 2 words: first and last wide tile (global index) they reach
#define R_ABSZ 38       // per pair block: wide tiles in its span (scanned to its R_ABROW base)
#define R_ABROW 39      // per (pair block, wide tile of its span): commands, then their offset in the wide tile
#define R_TCMD 40       // per wide tile: commands (scanned to its first command)
#define R_TPAIR 41      // per sweep chunk (global): its pair
#define R_BITEM 42      // per segment block: its item
#define R_BIGLIST 43    // the sweep's big pairs (more than 1024 keys of a kind), in no particular order: each entry's
                        // work writes only its own pair's scratch, so the order reaches no output
#define R_RAWSEG 44     // FXP: flatten's segments, 4 float words per segment-bound slot (snapped into R_SEGS)
#define R_RAWCONT 45    // FXP: flatten's contour starts (item-relative), per contour-bound slot
#define R_FXN 46        // FXP: per segment-bound slot, its snapped segments (scanned to their place in R_SEGS)
#define R_FXCF 47       // FXP: per contour-bound slot, its first segment that snaps to any (~0 none; atomic min)
#define R_FXCN 48       // FXP: per contour-bound slot, 1 if it keeps a start (scanned to its place in R_CONT)
#define R_COUNT 49      // regions
#define C_WORDS (C_REG + 2 * R_COUNT)

// CTR words
#define K_NITEMS 0
#define K_NSEGBOUND 1   // the segment bound's total (2 words with K_NCONTBOUND: one scan of R_ICNT)
#define K_NCONTBOUND 2
#define K_NPAIRS 3
#define K_NBUCKET 4     // 2 words with K_NPIECES (one scan of R_BCNT)
#define K_NPIECES 5
#define K_NROWPAIRS 9
#define K_NCMDS 10      // the frame's commands
#define K_NCOMPLEX 11
#define K_SCANTOTAL 12  // 4 words: the last scan's totals
#define K_NDATA_UB 20   // totals of the R_PSIZE scan (3 words)
#define K_NSPAN_UB 21
#define K_NSCRATCH 22
#define K_NDATA 23      // the frame's strip data words
#define K_NVERBS 24     // verbs of the frame's items
#define K_NPTS 25       // 2 words with K_NMOVES (one scan of R_VP)
#define K_NMOVES 26
#define K_NKEPT 27      // segments kept (the frame's segments)
#define K_NREC 28       // contour starts recorded
#define K_NBLOCKS 29    // segment blocks
#define K_NBSPAN 30     // (block, row) records
#define K_NCHUNKS 38    // the sweep's chunks (2 words with K_NTILES: one scan of R_TCNT)
#define K_NTILES 39     // the sweep's tiles (distinct tiles of every pair)
#define K_NIBLK 32      // blocks of 32 items
#define K_NABLK 33      // blocks of 32 row-major pairs
#define K_NRBROW 34     // (item block, row) records
#define K_NABROW 35     // (pair block, wide tile) records
#define K_NSNAP 36      // FXP: snapped segments
#define K_NFXCONT 37    // FXP: contour starts kept
#define K_ERROR 16      // bit flags: 1 overflow of a region (see K_OVER), 2 too many paints, 4 non-finite curve,
                        // 8 curve too long or too deep, 16 sweep with more than 8 segments in a pixel (impossible)
#define K_OVER 64       // per region and output buffer: the words it needed when it overflowed (max), R_COUNT + 3
#define K_ARGS 120      // indirect dispatch arguments, 4 words each (x, y, z, pad), 20 sets
#define A_BIG 13        // the argument set sw_prep counts big pairs into (y, z set to 1 when the frame begins)
#define CTR_WORDS (K_ARGS + 80)
// output buffers checked like regions: their overflow index in K_OVER
#define O_DATA (R_COUNT + 0)
#define O_CMDS (R_COUNT + 1)
#define O_PAINTS (R_COUNT + 2)
// capacities of the outputs, after the regions in CONST
#define C_OCAP (C_REG + 2 * R_COUNT)
#define C_WORDS2 (C_OCAP + 4)

// errors
#define E_OVERFLOW 1u
#define E_PAINTS 2u
#define E_NONFINITE 4u
#define E_CURVE 8u
