# CPUX — a CPU executor of G2's function (branch spike/tier0-native-cpux)

Question (the lead's, after G2): can CPU cores compute G2's function exactly, fast enough that one render mixes the
CPU and the GPU executor frame by frame (or tile by tile) with no pixel moving, so their rates add?

State: `spikes/tier0n/cpux/` computes G2's function (g2/src/model.h, the oracle) on CPU cores, byte for byte equal
to G2's model (RGBA8 and `b_s`, `jd::frame_hash`), in C0+'s manner: no allocation per frame, a spin pool, everything
parallel, work proportional to what is touched. Its output stops at the join (`TileCoverage`, per 16 x 16 tile), from
which a composite with G2's arithmetic makes the final frame; the CPU composite is there for the check. The join the
coordinator settled is G2's kept-coverage form (g2.md, "Kept coverage"): the executor emits it (`Executor::emit`),
equal word for word to G2's model's, so a GPU composite of the kept form can consume the CPU's coverage.

## How it computes G2's function

| phase | work |
|---|---|
| geometry (per draw, parallel) | production's flatten (C0+'s copy: caller-owned buffers), FXP's cut and snap, G2's in-list bins (16 x 16 path tiles) and backdrop deltas, incidences by path tile (counting sort) |
| lists (parallel) | per tile row its draws in paint order (chunks counted and scattered); per tile its entries in paint order, so no sort is needed; heaviest tiles first (a counting sort on the cost's bit width) |
| coverage (per busy tile, parallel) | the opaque cut; per edged entry its edges, K and corr vertices, its edges per pixel row (pixel range by an exact reciprocal division, sample rows, centre-line crossing); touch bitmaps; complex pixels (two touching entries); per entry and pixel row the uniform pixels it covers (one winding swept along the centre line), and a record per touched pixel |
| records | a short row (12 edges or fewer): every edge once per pixel; a long row: edges wholly left of the pixel swept as events, the edges meeting it kept in an active list. Analytic pixels (G2's chain test): the integer area of the wholly-left edges plus the float part of each meeting edge, rounded alone, and the four 3D lanes. Mask pixels: 64 int32 lanes (AVX2 or NEON); a sample's side is the comparison G_k > -F, with F per edge and pixel in int64 (at or beyond ±2^31 it decides alone) and G_k = sx_k dy - sy_k dx in int32 (exact while dx, dy < 2^(30 - F) grid units, about 1,024 px at 2^-10; otherwise the int64 test lane by lane); F + G_k is never formed |

The join, `TileCoverage` (cpux.h): per tile the complex pixels (16 rows of 16 bits); per entry, in paint order from
the cut up, its draw, solid or not, per pixel row the pixels a uniform winding covers and the pixels its edges touch,
and one record per touched pixel: a simple pixel's coverage at 2^-16 with its four `b_s` bits, or a complex pixel's
64-sample mask (two words).

## The kept form

`Executor::emit(Kept&)` writes the frame's coverage as G2 stores it: per tile the offset of its record (0: none),
the records joined in tile order after a pad word, per edged entry 8 chunk offsets (absolute), a chunk being two row
words and that row pair's payloads. Two parallel passes (sizes per tile, then words) into one buffer that keeps its
capacity across frames, as a shared GPU buffer would. Its cost (palladion-cpu, shared, untimed): 5.8 / 12 ms at 1
thread and 0.7 / 1.7 ms at 10 on W-illus-flat (1080p / 4K), 9.8 / 26 and 2.6 / 6.0 on S-60k; 3-6% of the arm.
`canonical(tile)` gives one tile's record in the canonical serialisation (the G1 worker's), for comparisons.

## The coverage key

`coverage_key(tile)` computes the key as G2's fine kernel does (g2_fine.slang): four murmur3 lanes, each a wrapping
sum of a header term (hash_lane(l, 0xFFFFFFFE) stepped through W, H, the tolerance's bits, the 64 sample x, the 64
sample y and the 4 `b_s` positions), a term per entry from the cut (seeded by its rank: rule, backdrop at the tile's
corner before the in-list segments are subtracted, edged) and a term per in-list segment of an edged entry (seeded by
rank | 1 << 31: the snapped ends). The segment ends are absolute frame-grid units, as the kernel reads them.

**What it must hold, by reading the function.** A record is a function of: per entry from the cut, edged or not, the
fill rule, the backdrop and the in-list segments (every coverage, touch bit, complexity bit and payload derives from
these and the pattern); which entries lie above the cut (the ranks); the pattern; and, for tiles at the frame's
edge, which pixels lie outside it (zero). The key holds each. Two things in a record are not in it and need not be:
draw indices (paints are taken from the current frame by rank) and the opaque-solid flag of a solid entry at rank 0
with nothing below (it changes no coverage; the record's flag is refreshed from the current paints, as the fade test
shows). The tolerance is redundant beside the snapped segments, and harmless.

**Absolute ends are sound only per tile.** Equal key inputs at two tiles can cover differently (a segment shared by
neighbouring tiles has the same absolute ends in both). G2's cache compares a tile with its own past, where this
cannot arise. A cache that matches across tiles (content that scrolls by whole tiles) needs the ends relative to the
tile's corner and the tile's in-frame width and height in the key (`coverage_key(tile, true)`).

**Clips and groups (not built).** A clip entry would add a term like an edged entry's (its rule, backdrop and in-list
segments of the clip path) under a tag of its own, and each clipped entry's term would include its clip's rank, since
the same coverage under another clip is another record; a clip that covers the tile wholly or not at all reduces to a
flag in its clipped entries' terms. A group entry (g2.md, "Groups") would add one term seeded by its rank and holding
the group's own coverage key, computed from the group's entries from its own cut; the group's opacity stays out (it
is paint) as long as groups never form the parent's cut. A filter whose footprint crosses tiles (blur, offset shadow)
makes a tile depend on its neighbours: the key would need the footprint's inputs, or such groups' tiles are not kept.

**Collisions** (`tier0n-cpux keys`, palladion-cpu, untimed): every tile of every frame of W-math, W-illus-flat, S-60k
and their -paint and -move files, at 1080p and 4K, 10.87M tiles. A key input is identified by a 128-bit hash of its
canonical words (segments sorted), and its coverage is the canonical record less draw indices and opaque flags.

| pool | distinct inputs | equal input, other coverage | 32 bits: pairs / birthday | 40 bits | 48 bits | 64, 128 bits |
|---|---|---|---|---|---|---|
| global, absolute ends | 1,609,976 | 50,639 (across tiles, as above) | 294 / 302 | 0 / 1.18 | 0 / 0.005 | 0 / ~0 |
| global, relative ends + extent | 1,687,628 | 0 | 317 / 332 | 3 / 1.3 | 0 / 0.005 | 0 / ~0 |
| per tile (either) | 1,777,209 | 0 | 0 / 0.012 | 0 / 4.6e-5 | 0 / 1.8e-7 | 0 / ~0 |

Every colliding pair had different coverage. The truncated key collides at the birthday rate: its lanes mix like a
random function on this content, so no further mixing is needed, and the width is arithmetic. Per tile, a changed
input falsely matches with probability 2^-b: over a ten-minute 4K60 video (1.2·10^9 tile comparisons) about 0.3 false
keeps at 32 bits, 10^-3 at 40, 7·10^-11 at 64; over 10^9 frames (3·10^13) about 7,000, 27 and 2·10^-6. A stored key
of 64 bits (two lanes) is the narrowest that stays negligible at that scale; 128 costs 8 B a tile more.

## The fade

`tools/fade.py SRC F OUT [DRAW]` keeps frame F and moves one draw into a group of its own, fading it 1, 0.95 .. 0.55
.. 0.95, 1 over 16 frames; `tier0n-cpux fade OUT` reports per frame the tiles re-keyed (coverage key changed), the
tiles where the draw moved the cut, and tiles whose key held while an opaque flag changed (Mac, untimed):

| fixture | tiles under the draw (1080p / 4K) | re-keyed at the crossings (frames 4, 12) | re-keyed inside the fade | flag only |
|---|---|---|---|---|
| F-fade-illus: W-illus-flat's largest opaque solid above other content | 413 / 1,055 | 298 / 866, exactly the tiles where it was the cut | 0 | 0 |
| F-fade-math: an edged draw of W-math | 77 / 185 | 0 | 0 | 0 |
| F-fade-bottom: W-illus-flat's first draw (rank 0, nothing below) | 3,696 / 13,351 | 0 | 0 | all, at the crossings |

An opacity crossing 1 re-keys only the tiles where the draw is the cut over entries below it, once per crossing;
where it is edged nothing changes; where it is the bottom solid only the paint-derived flag changes.

## Floating-point mode (condition 3 of G2's denormal closure)

The executor computes in IEEE binary32 and binary64 with gradual underflow, as the model does:
- **No FTZ or DAZ anywhere.** Nothing in the executor, its flatten or the pool sets MXCSR or FPCR, and
  `tier0n-cpux fpmode` reads them on the pool's threads (threads inherit the mode of the one that made them; the
  reading lists how many took part): FTZ 0 and DAZ 0 on arm64 (MacBook: 10 threads, 7 read; 4 of 4) and on x86
  (palladion-cpu, EPYC: 32 threads, 27 read; 28 threads, 26 read).
- **The SIMD lanes are integers.** The 64-sample lanes (lanes.cpp) add and compare int32 only; the one float-typed
  instruction, AVX2's movemask of a cast, reads sign bits, which neither mode changes. Their inputs are integers on
  the snap grid, so no denormal can reach them.
- **The float work is scalar and compiled strictly.** Flatten (C0+'s copy of production's), the cut and snap (float
  midpoints, double rounding to the grid), the box margin and the analytic area's float32 parts per edge are scalar
  code built with `-O3 -ffp-contract=off -fno-fast-math`, set for every C and C++ target on every host by
  cmake/Palladion.cmake (read from compile_commands.json: AppleClang on the Mac; `/usr/bin/clang++-20 -O3 -fPIC
  -ffp-contract=off -fno-fast-math` on palladion-cpu, whose binaries the L4 runs). No `-ffast-math`, `-Ofast`, `-funsafe-math-optimizations` or `-ffinite-math-only` reaches
  them, and none is passed at link, so no startup object (crtfastmath) sets FTZ/DAZ. The compilers are AppleClang
  on macOS and clang 20 on Linux (deps.lock); AVX2 is per function (`target("avx2")`) with runtime dispatch, no
  `-march`.
- **G2's two denormal rules** (g2/src/denorm.h, included): the executor's own flatten copy (src/flat.cpp) and its
  bounds read every path point and transform entry flushed (rule 1), and a curve's direction compares coordinates
  below 2^-100 px as 0 (rule 2), as the model does. `tier0n-cpux check` on G2-denorm and G2-denorm-fuzz (the G1
  worker's `gen_denorm.py directed` and `fuzz 1 24`), 1080p and 4K: 0 mismatches at 1 and 4 threads (Mac) and at
  1 and 28 (palladion-cpu); against the model without the rules (`--no-denorm-rules 1`) 4 of 4 and 90 of 96 runs
  differ, so the fixtures reach both rules' paths.

## The snap grid at 2^-10 px (ruled 2026-12-11)

The executor computes on model.h's `kGridBits` (the namespace `cpux`); `cpux8` and `cpux10` are the same source
built at 2^-8 and 2^-10 for comparison (`time --arms kept8,kept10`, `lanecheck`). Every grid-dependent value derives
from F: the snap, the pattern floor(sample 2^F), a tile's 2^(F+4) units, the area unit 2^(16-F), the analytic part's
2^-F, the uniform pixel's point at half a pixel, the band below 2^(24-F) px, and the lanes' bound 2^(30-F). Rows
carry `grid_bits`; the executor's own coverage key hashes F into its header; `tier0n-mixed` passes F to G2's
`upload_mapped` and refuses to start when it is not G2's (the stored form names no grid).

Cost of the finer grid, kept10 / kept8 (the executor to the stored kept form, arms interleaved; palladion-cpu,
loaded, other processes 6-16 cores, untimed): at 1 thread 0.97-1.00 on every workload at 1080p and 4K; at 28
threads W-illus-flat 1.078 / 0.934 and S-60k 0.938 / 0.969 (1080p / 4K), W-math 0.91-1.33 at 0.3-0.6 ms a frame,
which is noise. No workload is systematically slower. The int64 fallback takes 0.21% of mask side tests on W-math
4K at 2^-10 and none elsewhere.

The lanes against the int64 path (`lanecheck`: every frame with the lanes on and with every side test in int64,
frames and stored kept forms compared, at both grids; palladion-cpu, 28 threads, 1080p and 4K): 0 mismatches on
F-lanes (`tools/gen_lanes.py`: straight edges spanning 1,000-1,050 px, shared by two draws so their pixels take
masks, and a translucent third; 65.6% of its 2^-10 tests take the int64 path), W-math (every 4th frame, 0.13%),
W-illus-flat (every 10th) and S-60k (frames 0 and 4).

## The mixed row (one render, G2 on the GPU and the executor on the cores)

`tools/mixed.cpp` (`tier0n-mixed`, run by `cpux/mixed.sh`): one device thread; G2 in full in its own instance (no
reuse, no kept coverage, 3 frames in flight); W CPU workers, each an Executor up to the stored kept form, whose
records go through G2's `upload_records` (or, with `--mapped 1`, are written in place into G2's staging:
`map_records`, then `upload_mapped`) into a second instance (keep on, 2 slots) and its composite-only entry.
The scheduler hands each next frame to a free GPU slot, else to an idle worker. Per mode (gpu, cpu, mixed) a check
pass reads every frame back against the model, then a rate pass reads nothing back. Before the passes, each kind of
submission runs alone on the GPU (G2's frame; a CPU frame's upload plus composite) for its cost, and each mixed row
carries the ceiling fps_cpu + (1 - fps_cpu t_cu) / t_g2. Rows also carry the device thread's busy share, its host
costs (set_frame, upload_records), the CPU other processes used, and the load.

Findings so far (L4, untimed, results/tier0n-cpux-mixed-l4-1918Z and -1921Z):
- Every frame checked equals the model, from either side (W-illus-flat and S-60k, 1080p and 4K).
- G2 alone ran at 200 / 86 fps on W-illus-flat 1080p / 4K in these rows, against 244 / 124 (4.10 / 8.06 ms) in a
  probe. This was first read as the slot count (2 here, 3 in the probe); it was capture: every row with capture on
  (these, and the void 3-slot file) gives 200.5 fps at 1080p at 2 and 3 slots alike, and the probe ran without it
  (--check 0 then turned capture off). Timestamp spans of overlapping submissions sum to the wall either way, so a
  busy share from spans is meaningless; costs come from submissions run alone.
- The device thread's host work per frame on S-60k is large: set_frame 3-6 ms (G2's packing), upload_records 3.3-7.5
  ms (copy and relocation). An entry that lets the executor emit into G2's staging (proposed to the G1 worker)
  removes the upload's host copy and relocation.
The retake at 2^-10 (results/tier0n-cpux-mixed-l4-g10-2020Z, binary a276a1cae, G2 at 3 slots, calibrated; L4,
untimed, other processes 0-0.5 cores except the last two rows):
- Every frame checked equals the model, 414 frames from both sides: the first Vulkan run of G2's 2^-10 kernels in
  this harness.
- In this harness G2 alone costs 5.0 / 11.7 ms a frame on W-illus-flat (1080p / 4K) and runs at that rate, 190-200 /
  79-85 fps, at 3 slots as at 2: the GPU is busy, not idle.

| workload | layout, upload | G2 alone | CPU path | mixed | ceiling | mixed / G2 |
|---|---|---|---|---|---|---|
| W-illus-flat 1080p | 4 x 7, in place | 190 | 140 | 243 | 275 | +28% |
| W-illus-flat 1080p | 4 x 7, copy | 200 | 132 | 256 | 278 | +28% |
| W-illus-flat 1080p | 1 x 27, copy | 200 | 102 | 247 | 260 | +23% |
| W-illus-flat 4K | 4 x 7, in place | 81 | 75 | 104 | 117 | +29% |
| W-illus-flat 4K | 4 x 7, copy | 85 | 73 | 112 | 121 | +31% |
| W-illus-flat 4K | 1 x 27, copy | 79 | 61 | 105 | 115 | +33% |
| S-60k 1080p | 4 x 7, in place | 109 | 59 | 123 | 150 | +13% |
| S-60k 1080p | 1 x 27, copy | 109 | 45 | 132 | 140 | +21% |
| S-60k 4K | 4 x 7, in place | 48 | 39 | 62 | 76 | +29% |
| S-60k 4K | 1 x 27, copy | 47 | 28 | 65 | 69 | +38% |

S-60k 4 x 7 with the copy ran beside 19-27 cores of other processes (a build) and is left out. The device thread
is not the limit: its busy share in mixed is 0.16-0.27 on W-illus-flat and 0.43-0.64 on S-60k.

These rows most likely carry a handicap of the harness's own, not yet confirmed: their rate passes ran on instances
that capture every frame (its RGBA8 and b_s copied to host-visible memory, some 25 MB at 1080p and 100 MB at 4K
across the bus). G2 by itself ran these frames at 4.10 / 8.06 ms (243.9 / 124.1 fps, 2^-8, the findings ledger), and
the gap to 5.0 / 11.7 here, 0.9 / 3.6 ms, is about what those bytes take over PCIe 4. Against 244 / 124 the mixed rows
are +0-5% at 1080p and -10-16% at 4K. The CPU path's composite captured too (t_cu 2.1 / 6.0 ms). tier0n-mixed now
runs the check passes on capturing instances and the rate passes and calibration on instances without capture.

The rerun without capture (results/tier0n-cpux-mixed-l4-g10-2045Z, binary 9e6c6a800, beside the premerge's hold:
rates indicative, other processes 0-0.1 cores) confirms it: G2 alone in the harness takes 3.96 / 7.85 ms on
W-illus-flat (252 / 128 fps), its standalone rate. Every frame checked equals the model (552, split and tg).

| workload | G2 alone | CPU path (4 x 7, split, in place) | mixed | ceiling | mixed / G2: in place, copy, tg, 1 x 27 |
|---|---|---|---|---|---|
| W-illus-flat 1080p | 252 | 147 | 296 | 362 | +18%, +15%, +21%, +22% |
| W-illus-flat 4K | 128 | 88 | 165 | 193 | +29%, +30%, +31%, +35% |
| S-60k 1080p | 121 | 61 | 126 | 171 | +4%, +3%, +14%, +15% |
| S-60k 4K | 56 | 41 | 78 | 95 | +39%, +28%, +42%, +14% |

Mixed pays on the L4: a CPU frame's upload and composite cost the GPU 1.0 / 2.0 ms (W-illus-flat) and 1.6 / 3.1 ms
(S-60k), and mixed reaches 80-88% of the ceiling on W-illus-flat. On S-60k 1080p the device thread is the limit
(busy 0.65-0.67, G2's set_frame 3.2 ms of it a frame). Split and tg differ by less than the noise here.

The mini (results/tier0n-cpux-mixed-mini-g10-2029Z, binary 9e6c6a800 built in the hold, Metal, the CPU frames
composited by the split form; M2 Pro, 6 + 4 cores; untimed, load 5-11, other processes 1-3 cores). Every frame
checked equals the model (552). fps, in-place uploads (copies within 0-15% below):

| workload | layout | G2 alone (t_g2) | CPU path | mixed | ceiling | round one: C0+ and `cs8b` |
|---|---|---|---|---|---|---|
| W-illus-flat 1080p | 1 x 9 / 3 x 3 | 17.1 (58 ms) | 58.0 / 62.0 | 31.0 / 32.0 | 72 / 75 | 63 (15.8 and 4.1 ms) |
| W-illus-flat 4K | 1 x 9 / 3 x 3 | 8.8 (113 ms) | 34.2 / 37.4 | 16.1 / 16.6 | 41 / 44 | 37 (26.7 and 10.5 ms) |
| S-60k 1080p | 1 x 9 / 3 x 3 | 6.3 (159 ms) | 33.1 / 33.6 | 11.6 / 12.1 | 38 / 39 | 46 (21.9 and 2.4 ms) |
| S-60k 4K | 1 x 9 / 3 x 3 | 3.2 (311 ms) | 21.5 / 22.1 | 6.0 / 6.2 | 24 / 25 | 28 (35.6 ms CPU) |

Round one's Mac path is C0+'s strips on 10 threads (the timed mini row of 2018Z) resolved by `cs8b` (the findings
ledger's timed mini figure, wide-tile width 64), overlapped: a frame every max(CPU, GPU) ms.
- **Mixed does not pay on the mini; it halves the CPU path.** G2 in full is 3.4-14x slower than the CPU path there,
  and on one queue a CPU frame's composite (3.6-10 ms) waits behind every G2 frame in flight: the device thread is
  busy 2-6% of the wall, waiting the rest. The ceiling assumes the composite could slip into the GPU's gaps; one
  queue in order gives it none.
- **The Mac's candidate is the CPU path alone** (the executor, then G2's split composite): equal to round one on
  W-illus-flat (-2% / +1%), 22-27% below it on S-60k, the executor's ARM cost on that workload.

## S-60k on ARM (the Mac's form: the executor, then G2's split composite)

At the timed mini row of 2018Z the executor to the kept form was 24 / 26% (1080p, 1 / 10 threads) and 10 / 21% (4K)
dearer than C0+ on S-60k. Method: C0+'s stages beside the executor's on the same frames (time rows carry `c0_*`), the
executor's phase counters on arm64 (`tier0n-cpux-prof`, the virtual counter in core-ms), Time Profiler line
histograms on the mini (`xprof.sh`), and each change A/B'd against a runtime switch in one gate hold (`ab.sh`), byte
checked against the model on palladion-cpu (check, kept, lanecheck) and on the mini. All untimed (load 5-12).

| change | S-60k effect (mini) |
|---|---|
| NEON mask: range masks on the end vectors, multiply-subtract, one narrowing movemask (86c915b09) | kept -3.2% / -2.7% (1080p / 4K, 1 thread), -1.3 to -2.2% at 10 |
| kept writer: chunk sizes once, short copies inlined (fbcf76045) | emit 8.6 -> 7.2 ms (1080p), 16.5 -> 13.8 (4K): about -1% |
| geometry: one-column and one-tile draws without divisions or sort (fbcf76045) | none measurable |
| lanes' starting windings by fill and range adds, a pixel's edges from column bitmasks (734123074) | kept/C0+ 1.189 -> 1.139 (1080p, 1 thread), 1.072 -> 1.053 (4K) |
| list phase from a dense per-draw header (767d1e0d1) | lists -23% (4.8 -> 3.7 ms), kept -1% |
| row edges: span kept from the count, touched columns gathered while placing (e4747c570) | kept -2.5 to -2.7% at 1 thread |
| wholly-left edges into the lanes once per row (477332fe5, reverted) | none (145.1 against 145.2 ms) |
| geometry's temporaries per thread (ea9b1ef2d, reverted) | -0.3% at 1 thread, +0.4% at 10 |

Two successive changes under 2% ended the work. Closing row (results/tier0n-cpux-mini-final-g10, 50ce7f558), kept /
C0+: S-60k 1.162 / 1.196 (1080p, 1 / 10 threads), 1.030 / 1.135 (4K); W-illus-flat 0.842 / 0.979, 0.801 / 0.980;
W-math 1.12 / 1.10, 0.99 / 0.97 (at 0.4-2 ms a frame).

Where S-60k's remaining cost sits (1080p, 1 thread, ms; executor against C0+): geometry 24.4 against items 13.9,
G2's per-draw rules (the flushed bounds pass about 4, the snap about 4, binning and the incidence sort about 8);
the kept form's emit 7.2 against C0+'s write 1.0 (17 MB a frame); lists 3.7 against 0.7; coverage 111.0 against
rows 110.4, now even (at 4K 183 against 202). At 10 threads geometry is most of what remains (5.4 against 2.4 ms):
its per-draw core time grows 1.85x at 10 threads against 1.23x at 6 (the four efficiency cores and memory traffic),
where C0+'s items scale 6x; per-thread temporaries did not change it.

## Q2: what the 64-sample masks cost, and what 32, 16 or no masks buy

The owner's rule (challenge any constraint that caps speed) reopened root I4's hybrid: G2's complex pixels and
simple non-chain pixels take 64-sample masks. Three builds of the executor behind `CPUX_SAMPLES` (lanes.h; 8fb300a26),
each its own library beside the 64-sample one:

- **s32, s16**: 32 or 16 samples, the complexity rule and the fragment resolve unchanged, int32 lanes kept. No
  every-2nd or every-4th subset of the standard pattern is stratified in x (25 of 32 and 10 of 16 columns), and no
  32-sample n-rooks subset holds the four 3D positions, so both patterns are new on the same 2^-10 grid
  (`tools/gen_small_pattern.py`): n-rooks, multi-jittered (8 x 4 and 4 x 4 cells), the four 3D positions exact (b_s
  stays a point test). Worst single-edge coverage error: 0.082 (32) and 0.125 (16), against 0.041 for the standard
  64 (its every-2nd subset: 0.132, every-4th: 0.196).
- **nm**: no masks. Every touched pixel of every draw takes the accumulated winding integral, clamped (`cov_of`),
  and no pixel is complex, so every one composites per draw (the conflation form).

Checks (palladion-cpu, 1080p and 4K, 1 and 32 threads): the 64-sample build is still G2's function (`check` 0
mismatches on S-60k, W-illus-flat, F-lanes, G2-denorm-fuzz, F-coverage, F-axis; `kept` 0 on S-60k and
W-illus-flat). The four builds' renders of F-lanes, S-60k, W-illus-flat and F-abut-white hash equal on x86 (AVX2)
and arm64 (this Mac; NEON kernels neon2, neon1 and scalar all equal), so FD15's figures hold on both.

**Share.** `tier0n-cpux-prof` times each mask pixel's whole branch (`mask_pixels`: the lanes' setup, kernel,
fragments and record). palladion-cpu, the retake at foreign load 4-7 cores, share of the frame (kept form), 1 / 32
threads:

| workload | mask pixels / frame | mask pixels' share | the mask kernel alone | what `nm` removes (measured) |
|---|---|---|---|---|
| S-60k 1080p | 1.07 M of 1.60 M touched | 18.2 / 19.4% | 7.0% | 17% at 1 thread |
| S-60k 4K | 1.57 M of 3.08 M | 15.3 / 17.5% | 5.8% | 18% |
| W-illus-flat 1080p | 0.64 M of 0.74 M | 24.9 / 25.3% | 10.1% | 10% |
| W-illus-flat 4K | 1.14 M of 1.35 M | 25.9 / 26.9% | 10.2% | 11% |

The prof build runs 27-34% slower than the plain one on x86 (its counter reads sit in per-pixel sections), so
its shares lean high. The last column is the measured saving: masks' cost net of the analytic area that replaces
them, plus the chain tests and fragments that go with them. On the mini (734123074 rows, kernel only, 1 thread) the
kernel's share is about twice x86's: S-60k 15.8 / 12.8% (1080p / 4K), W-illus-flat 18.7 / 20.0%.

**Speed** (palladion-cpu, premerge load 14-23, untimed; arms interleaved frame by frame to the kept form, medians
of 3; 64-sample build's ms over each variant's, round 1 / round 2):

| workload | threads | 64 (ms) | s32 | s16 | nm |
|---|---|---|---|---|---|
| S-60k 1080p | 1 | 200.5 / 196.5 | 1.03 / 1.04 | 1.08 / 1.08 | 1.20 / 1.21 |
| S-60k 4K | 1 | 327.1 / 387.5* | 1.04 / 1.24* | 1.06 / 1.25* | 1.21 / 1.25* |
| S-60k 1080p | 32 | 15.7 / 13.7 | 0.97 / 1.03 | 1.00 / 1.05 | 1.12 / 1.20 |
| S-60k 4K | 32 | 24.4 / 21.4 | 0.97 / 1.08 | 1.05 / 1.11 | 1.14 / 1.30 |
| W-illus-flat 1080p | 1 | 108.6 / 105.4 | 1.05 / 1.05 | 1.09 / 1.09 | 1.11 / 1.11 |
| W-illus-flat 4K | 1 | 172.0 / 172.8 | 1.05 / 1.06 | 1.10 / 1.10 | 1.13 / 1.13 |
| W-illus-flat 1080p | 32 | 10.0 / 8.7 | 1.06 / 1.08 | 1.12 / 1.11 | 1.31 / 1.21 |
| W-illus-flat 4K | 32 | 13.8 / 12.8 | 1.02 / 0.99 | 1.08 / 1.08 | 1.10 / 1.18 |

\* disturbed: the 64-sample arm 18% slower than in round 1 (foreign load 21.6 cores). The kept form shrinks only
under nm (S-60k 1080p 17.4 to 13.2 MB, W-illus-flat 9.1 to 6.5 MB).

Narrower masks save about half (s32) or three quarters (s16) of the kernel's share and nothing else: the setup,
the starting windings, fragments and the record are per pixel, not per lane. By that arithmetic the mini's larger
kernel share caps s32 near 1.09-1.11x and s16 near 1.13-1.18x there too.

**FD15** (`judge_fixtures.py` through the shim and `tier0n-cpux render`, frames 0-3, 1080p / 4K, worst over frames;
palladion-cpu):

| fixture | 64 | s32 | s16 | nm |
|---|---|---|---|---|
| F-abut-white: dB; bleed | 63.19 / 66.46; 0 | 62.97 / 66.35; 0 | 62.04 / 65.98; 0 | **29.36 / 32.35; 93 codes (fail)** |
| F-abut-color: dB; max code | 56.94 / 59.93; 19 | 52.65 / 55.67; 35 | 48.69 / 51.70; 54 | **33.70 / 36.68; 77 (fail)** |
| F-axis: dB; max code | 66.79 / 73.04; 8 | 62.30 / 66.45; 17 | 53.88 / 60.45; 31 | **40.53 / 44.33; 73 (fail)** |
| F-coverage: max error (cap 0.12); RMS edge | 0.071 / 0.069; 0.011 | 0.117 / 0.120; 0.012 | **0.189 / 0.196 (fail)**; 0.013 | 0.063 / 0.058; 0.010 |
| judged checks passed | 32 / 32 | 32 / 32 | 24 / 32 | 8 / 32 |

s32 passes with F-coverage at its cap (0.1198 against 0.12) and F-abut-color 4 dB down. s16 fails F-coverage's
maximum and leaves F-abut-color 0.7 dB above its floor. nm fails every fixture with shared edges: background shows
through every abutting edge (F-abut-white's interior bleed 92 codes on each channel, about 30 dB), the conflation
artefact; on lone edges (F-coverage) exact area beats the 64 samples.

**Why a pixel takes a mask** (the code: `complex` and `chain` in cpux.cpp). A touched pixel of a draw takes the
64 lanes in one of four cases, and only the first makes it complex (a fragment record, resolved over the pixel's
draws):
1. complex: two or more edged entries (draws whose edges meet the tile) have an edge meeting the closed pixel,
   whatever the two draws' relation (abutting, overlapping or stacked);
2. one draw's edges only, but more than 64 of them (the events path);
3. one draw's edges only, more than kMaxShortcut (8) of them;
4. one draw's edges only, failing the chain test: not one open chain linked end to start with its joints inside
   the pixel, or folding back, or monotone in neither x nor y (two pieces of one outline in the pixel, a crossing,
   a tiny closed loop, a turning curve).
Otherwise the pixel takes exact area. Counted by reason (`tier0n-cpux-prof`'s n_mask_* counters, MacBook, every
S-60k frame, every 6th of W-illus-flat; results/tier0n-cpux-q2-reasons-g10):

| workload | mask records / frame | complex | chain test failed | over 8 or over 64 edges | complex pixels; draws each |
|---|---|---|---|---|---|
| S-60k 1080p | 1.07 M | 96.7% | 3.3% | 0 | 388 k; 2.7 |
| S-60k 4K | 1.57 M | 96.9% | 3.1% | 0 | 652 k; 2.3 |
| W-illus-flat 1080p | 0.64 M | 99.8% | 0.2% | 0 | 145 k; 4.4 |
| W-illus-flat 4K | 1.14 M | 99.8% | 0.2% | 0 | 277 k; 4.1 |

So the rule is already "masks only where two draws' edges meet", up to the 0.2-3.3% of mask records that hold one
draw's edges. Giving those exact area instead keeps zero bleed but recovers at most that share of nm's gain, under
1% of the frame. Every mask count tried keeps zero bleed (s32 and s16: F-abut-white bleed 0), because abutting
draws split each sample exactly; bleed belongs to compositing complex pixels per draw, which is where nm's whole gain
lies. What fewer samples cost is coverage accuracy (F-coverage, F-abut-color, F-axis dB), not bleed.

Per variant, x86, 1 thread, heavy frames, against FD15:

| variant | speed-up over 64 | FD15 (judged checks) | bleed |
|---|---|---|---|
| s32 | 1.03-1.06x | 32 / 32, F-coverage max 0.120 at its 0.12 cap | 0 |
| s16 | 1.06-1.10x | 24 / 32: F-coverage max 0.196 | 0 |
| nm | 1.11-1.21x | 8 / 32: F-abut-white, F-abut-color, F-axis | 92 codes |

**Answer under the stop rule.** No variant reaches 1.3x on the heavy frames at 1 thread on x86 (best: nm on S-60k,
1.20-1.21x), so each stops here with no tuning. The 64-sample masks cost 15-27% of the executor's frame on x86 by
the counters, of which removing them outright recovers 10-18%, and the quality that removal costs is the abutting
edge. The mini's row (`q2.sh ... check share time` under a gate hold, about 15 minutes with the build) can only
change nm's figure.

## Checks (all untimed)

At 2^-10 (a276a1cae, G2's model of 776cc5e76; palladion-cpu, load 28-37, 1080p and 4K): `check` 0 mismatches on
W-math (every 2nd frame), W-illus-flat (every 3rd), S-60k (every 2nd), G2-denorm, G2-denorm-fuzz, F-lanes, F-axis,
F-abut-color, F-abut-white and F-coverage at 1 and 28 threads (524 runs), and on W-math-move, W-illus-flat-move,
S-60k-move, W-math-paint-zero and W-illus-flat-paint-zero at 28; `kept` (canonical records and the whole stored
buffer) 0 mismatches on W-math, W-illus-flat, S-60k (every 6th) and F-lanes at 28; `lanecheck` F-lanes 0 at both
grids. F-axis and F-abut-color also equal at 1 thread on the MacBook.

At 2^-8 (before the ruling): `tier0n-cpux check FILE --scales 1,2 --threads LIST` (G2's model and the executor, frame
hashes compared): 0 mismatches on F-abut-white, F-abut-color, F-axis, F-coverage, W-math (every 10th frame, 1080p and 4K), W-math-move,
W-math-paint-zero (Mac); W-illus-flat (every 6th), S-60k (all frames), W-illus-flat-move, S-60k-move,
W-illus-flat-paint-zero, 1080p and 4K, at 1 and 28 threads (palladion-cpu; W-math, W-illus-flat and S-60k again
after the band-local lists, 6c4404c35).

`tier0n-cpux kept FILE` (the model with `keep(true)`): per tile the canonical records, and per frame the whole stored
buffer (offsets and words), equal: 0 mismatches on the F-* fixtures (Mac), W-math, W-illus-flat, S-60k (every 6th
frame, 1080p and 4K, 1 and 28 threads), W-math-move, W-illus-flat-move, S-60k-move, W-math-paint-zero and
W-illus-flat-paint-zero (every 3rd, 28 threads) (palladion-cpu).

## Figures

C0+'s units: core-ms per frame at 1 thread, wall ms at the host's full count. Arms interleaved frame by frame,
medians. All rows so far are on shared hosts, untimed.

palladion-cpu (EPYC 9B45, 16 cores / 32 threads, shared, untimed; t28): C0+ / cpux to the join (`TileCoverage`) /
cpux with the CPU composite / G2's model, ms; one-minute load.

| workload | threads | C0+ | cpux | + composite | model | load |
|---|---|---|---|---|---|---|
| W-illus-flat 1080p | 1 | 122.7 | 106.2 | 206.9 | 1317 | 18.0 |
| W-illus-flat 1080p | 28 | 10.7 | 9.2 | 16.4 | 108 | 17.7 |
| W-illus-flat 4K | 1 | 213.3 | 173.6 | 461.0 | 1962 | 17.7 |
| W-illus-flat 4K | 28 | 16.8 | 13.7 | 40.4 | 194 | 17.7 |
| S-60k 1080p (disturbed) | 1 | 189.8 | 206.3 | 327.8 | 1355 | 16.5 |
| S-60k 1080p (disturbed) | 28 | 13.8 | 16.1 | 21.9 | 134 | 17.2 |
| S-60k 4K (disturbed) | 1 | 361.6 | 330.8 | 622.1 | 2052 | 15.3 |
| S-60k 4K (disturbed) | 28 | 23.6 | 24.5 | 48.6 | 190 | 17.2 |

The S-60k rows overlapped another lane's build and are to be retaken. MacBook (M1 Max, load 38-44, loaded; 10
threads, a count no longer run there): W-math 1080p 1.48 / 1.65 / 15.7 / 34.8 at 1 thread and 0.53 / 0.70 / 5.4 /
11.7 at 10; 4K 2.70 / 2.85 / 65.3 / 198.7 and 1.38 / 1.64 / 20.2 / 30.1.

## Run

- `tier0n-cpux check|kept|time FILE.pdl [--frames LIST | --every N] [--scales 1,2] [--threads LIST] [--repeat R]
  [--arms model,c0,cov,kept,full]`. `time`: arms interleaved frame by frame; `c0` C0+'s builder, `cov` the executor
  to the join, `kept` the join then the stored kept form, `full` with the CPU composite, `model` G2's model; every
  row has the one-minute loads at its start and end.
- `tier0n-cpux keys FILE.pdl... [--scales] [--every] [--relative 1]`; `tier0n-cpux fade FILE.pdl [--scale]`.
- `tier0n-cpux-prof`: phase counters (x86 TSC, arm64 virtual counter; core-ms). `cpux/phases.sh`, `cpux/ab.sh`,
  `cpux/xprof.sh`, `cpux/final.sh`: the ARM work's mini rows (gate holds).
- `tier0n-cpux lanecheck FILE.pdl [--scales] [--threads]`: the int32 lanes against the int64 path, both grids;
  `cpux/tools/gen_lanes.py` writes F-lanes.
- `tier0n-cpux render PDL FRAME SCALE OUT [--variant 64|s32|s16|nm] [--threads T]`: a frame's RGBA8 (the FD15
  shim's candidate command). `time` takes the arms `kept_s32`, `kept_s16`, `kept_nm`. `cpux/q2.sh <data> <out dir>
  <commit> time|check|share|fd15...`: Q2's rows (Q2_HOST, Q2_THREADS; Q2_TIMED=1: the time section under
  tools/measure behind a load gate, mini.sh's discipline; Q2_DRY=1: a plumbing check).
- `cpux/wmath.sh`: the W-math row for the L4 (`tools/on l4 --no-sync ...`, CPU only).
- `tier0n-mixed FILE.pdl --backend vulkan|metal [--every N] [--scales] [--loops L] [--modes gpu,cpu,mixed]
  [--workers W --worker-threads T] [--slots S] [--check 1]`, and `cpux/mixed.sh` around it.
- `cpux/mini.sh`: the mini row sizing the Mac's mixed mode (C0+ beside the executor to the stored kept form, 1 and
  10 threads, W-math, W-illus-flat, S-60k at 1080p and 4K), one tools/measure call in one timed gate hold, refusing to
  start above a load of 3: `tools/gate hold mac --timed --timeout 20 -- 'spikes/tier0n/cpux/mini.sh
  ~/.local/share/tier0n/data <out.jsonl> <commit>'`. About 2-2.5 min of measuring (from the same commands on
  palladion-cpu: 148 s), 4-6 min with the hold's settle and the load wait. Binary built on the mini through the gate.
