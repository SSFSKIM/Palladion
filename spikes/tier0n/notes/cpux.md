# CPUX — a CPU executor of G2's function (branch spike/tier0-native-cpux)

Question (the lead's, after G2): can CPU cores compute G2's function exactly, fast enough that one render mixes the
CPU and the GPU executor frame by frame (or tile by tile) with no pixel moving, so their rates add?

State: `spikes/tier0n/cpux/` computes G2's function (g2/src/model.h, the oracle) on CPU cores, byte for byte equal
to G2's model (RGBA8 and `b_s`, `jd::frame_hash`), in C0+'s manner: no allocation per frame, a spin pool, everything
parallel, work proportional to what is touched. Its output stops at the join (`TileCoverage`, per 16 x 16 tile), from
which a composite with G2's arithmetic makes the final frame; the CPU composite is there for the check.

## How it computes G2's function

| phase | work |
|---|---|
| geometry (per draw, parallel) | production's flatten (C0+'s copy: caller-owned buffers), FXP's cut and snap, G2's in-list bins (16 x 16 path tiles) and backdrop deltas, incidences by path tile (counting sort) |
| lists (parallel) | per tile row its draws in paint order (chunks counted and scattered); per tile its entries in paint order, so no sort is needed; heaviest tiles first (a counting sort on the cost's bit width) |
| coverage (per busy tile, parallel) | the opaque cut; per edged entry its edges, K and corr vertices, its edges per pixel row (pixel range by an exact reciprocal division, sample rows, centre-line crossing); touch bitmaps; complex pixels (two touching entries); per entry and pixel row the uniform pixels it covers (one winding swept along the centre line), and a record per touched pixel |
| records | a short row (12 edges or fewer): every edge once per pixel; a long row: edges wholly left of the pixel swept as events, the edges meeting it kept in an active list. Analytic pixels (G2's chain test): the integer area of the wholly-left edges plus the float part of each meeting edge, rounded alone, and the four 3D lanes. Mask pixels: 64 int32 lanes (AVX2 or NEON); a sample's side test f = F + G_k, with F per edge and pixel in int64 and G_k = sx_k dy - sy_k dx in int32 (exact while dx, dy < 2^21 grid units; otherwise the int64 test lane by lane) |

The join, `TileCoverage` (cpux.h): per tile the complex pixels (16 rows of 16 bits); per entry, in paint order from
the cut up, its draw, solid or not, per pixel row the pixels a uniform winding covers and the pixels its edges touch,
and one record per touched pixel: a simple pixel's coverage at 2^-16 with its four `b_s` bits, or a complex pixel's
64-sample mask (two words).

## Checks (all untimed)

`tier0n-cpux check FILE --scales 1,2 --threads LIST` (G2's model and the executor, frame hashes compared): 0
mismatches on F-abut-white, F-abut-color, F-axis, F-coverage, W-math (every 10th frame, 1080p and 4K), W-math-move,
W-math-paint-zero (Mac); W-illus-flat (every 6th), S-60k (all frames), W-illus-flat-move, S-60k-move,
W-illus-flat-paint-zero, 1080p and 4K, at 1 and 28 threads (palladion-cpu).

## Run

`tier0n-cpux check|time FILE.pdl [--frames LIST | --every N] [--scales 1,2] [--threads LIST] [--repeat R]
[--arms model,c0,cov,full]` (`time`: arms interleaved frame by frame; `c0` C0+'s builder, `cov` the executor to the
join, `full` with the CPU composite, `model` G2's model). `tier0n-cpux-prof` adds cycle counters (x86).
