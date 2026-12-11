# FXP — a fixed-point canonical-edge rule (spike/tier0-native, workstream FXP)

Question (design.md 4.7): production decides a sample's side of an edge from the canonical (top, bottom) edge
in binary64, which Metal lacks. Is a snapped fixed-point edge function a correct and cheaper form of the rule?
CPU-only; every figure below is from this session, untimed (shared machines), at commits on
`spike/tier0-native-fxp` (c9dfb814 for the judge, c988e31b7 for the rest; the rule is the same in both).

## What is built (`spikes/tier0n/fxp/`)

- `src/strips_fxp.cpp`, `src/coverage_fxp.{h,cpp}`: production's builder (strips.cpp, coverage.*) copied with
  one decision re-derived; `include/tier0n/fxp.h` (`FxpBuilder`, same display list, config and StripBuffer).
  - After flattening (production's), every segment is snapped to a grid of 2^-F px, F = 8: x' = nearbyint(x 256)/256.
    Every snapped coordinate below 65536 px is then an exact float, so production's float code reads it unchanged.
  - The 64-sample pattern is snapped with floor to the same grid. The standard pattern already lies on a 2^-7
    grid, so nothing moves: 64 rows, 64 columns, 64 cells, single-edge error 0.04379 before and after, the
    four 3D positions unchanged (`tier0n-fxp-diff pattern`). A regenerated pattern (other 3D positions) would
    keep rows, columns and cells under floor too.
  - Side test: sample (X, Y) on the grid counts for the canonical edge T -> B exactly when T.y <= Y < B.y (the
    half-open span, production's) and (X - T.x)(B.y - T.y) - (Y - T.y)(B.x - T.x) > 0 in int64 (strict: a sample
    exactly on the edge counts for neither orientation, the same tie rule production's `t < j` has). It reads
    only the canonical edge and the sample, so two draws sharing an edge partition its samples on any host.
    Per piece the 64 products are 32 x 32 -> 64 bit (|sample offset| < 2^8, |DX|, |DY| < 2^25); per column one
    more product and a 64-bit compare per sample (AVX2 / NEON / scalar, the same bits).
  - Far coordinates: a segment with an endpoint outside the band (frame +- 1024 px, shrunk so the band stays
    below 65536 px) is cut at float midpoints, 0.5a + 0.5b (exact halving, one rounding; no division, no
    binary64; the same on every IEEE device given no contraction): pieces above, below or right of the frame are
    dropped (they cross no in-frame sample's leftward ray), pieces left of it become a vertical line at x = -2
    over their rows (they cross every such ray), the rest recurse until both ends are in the band.
  - Two piece setups: production's binary64 crossings for column range and analytic area (isolates the rule),
    and `float_setup` (env `TIER0N_FXP_FLOAT`, `--float-setup`): crossings in float32 from the canonical
    endpoint nearer the row, the column range padded by 1e-2 + (|x_t| + |dx|) 2^-20 px. The side test does not
    read them, so the padding only has to cover their error; nothing in this form needs binary64.
  - Analytic area (ALPHA coverage bytes), spans, mask layout and the strip format are production's.
- `tools/pld_tier0_fxp.cpp`: production's `pld-tier0`, its builder chosen by `TIER0N_FXP_BITS` (unset: production),
  so `perf/tools/pdl/judge_fixtures.py` drives either through a bin directory whose `pld-tier0` links to it.
- `tools/fxp_diff.cpp` (`tier0n-fxp-diff diff|pattern`): production against FXP on workload frames, both resolved by
  production's CPU mirror; sample, tile and pixel differences, the worst pixel's commands on each side, interleaved
  builder times; `TIER0N_FXP_DIAG=1` also counts tie samples and pieces.
- `tools/fxp_abut.cpp` (`tier0n-fxp-abut [F...]`): the lead's two-class mesh fixture under both rules, plus far-edge
  fans (48 translucent triangles whose shared edges run from the frame centre to points 1e5, 1e9, 1e30 px away).

## 1. The property

`tier0n-fxp-abut 0 8` (this Mac; `TIER0N_FXP_FLOAT=1 ... 8` gives identical counts; palladion-cpu agrees):
interior pixels whose alpha is not exactly 0.5 (one sample covered by neither or both draws shows as ~2 codes).

| case | production | FXP, F = 8 |
|---|---|---|
| two-class 1: class b as local Line paths through the renderer's transform (1,469,297 px) | 0 | 0 |
| two-class 2: class b transformed by its generator in binary64 | 165 (worst 1.99) | 211 (worst 3.98) |
| two-class 3: same map, coefficients rounded once from binary64 | 268 (7.86) | 478 (5.98) |
| two-class 4: class a's edges as straight cubics, class b lines | 476 (1.99) | 13,070 (6.15) |
| far fan, edges 1e5 px (2,073,571 px) | 0 | 0 |
| far fan, edges 1e9 px | 0 | 0 |
| far fan, edges 1e30 px | 0 | 0 |

Where the far edges land: the fans with a colour per triangle, production against FXP: 195-250 channel values
differ, at most 4 codes, all on the shared edges (the grid moves an edge by at most 1/512 px).

Abutting fixtures against the exact-area reference (`judge_fixtures.py`, its generator, `pld-exact`, `pld-compare`;
frames 0-3, 1080p and 4K, palladion-cpu): F-abut-white bleed 0 in every frame at both scales, production's rule,
FXP and FXP with float setup alike (table below).

## 2. FD15 on the four fixtures (hybrid64, worst over frames 0-3)

`TIER0N_FXP_BITS=8 [TIER0N_FXP_FLOAT=1] python3 perf/tools/pdl/judge_fixtures.py --bin build/release/judge-fxp --threads 8 --json ...`
on palladion-cpu; every judged check passes in all three runs. Production's column reproduces the K5 report.

| fixture | bar | production | FXP (binary64 setup) | FXP (float32 setup) |
|---|---|---|---|---|
| F-abut-white 1080p / 4K | bleed 0, >= 48 dB | 0 / 0; 62.93 / 66.34 dB | 0 / 0; 62.73 / 66.23 | 0 / 0; 62.73 / 66.23 |
| F-abut-color 1080p / 4K | >= 48 dB | 56.91 / 59.92 | 56.91 / 59.91 | 56.91 / 59.91 |
| F-axis 1080p / 4K | >= 48 dB | 66.80 / 73.17 | 66.98 / 70.97 | 66.98 / 70.97 |
| F-coverage 1080p / 4K | max <= 0.12, RMS <= 0.025 | 0.0787 / 0.0717; 0.0112 / 0.0109 | 0.0734 / 0.0723; 0.0112 / 0.0110 | same |

## 3. How far the output moves from production's

`tier0n-fxp-diff diff <file> --every 10 --scales 1,2 [--float-setup]` (S-60k: every frame), both builders resolved by
production's CPU mirror; samples compared where a MASK command matches on both sides (`diff-mac.jsonl` kept under
`~/.local/share/tier0n-fxp/`, not committed).

| workload | mask samples differing | wide tiles whose commands differ | pixels differing (colour or b_s) | largest difference |
|---|---|---|---|---|
| W-math 1080p (12 frames) | 3.4e-4 | 73 of 97,200 | 1.8e-3 | 10 codes |
| W-math 4K | 2.2e-4 | 162 of 388,800 | 2.0e-4 | 11 codes |
| W-illus-flat 1080p (6 frames) | 2.8e-4 | 613 of 48,600 | 8.4e-3 | 18 codes |
| W-illus-flat 4K | 2.7e-4 | 1,463 of 194,400 | 4.6e-3 | 9 codes |
| S-60k 1080p (8 frames) | 1.7e-4 | 3,145 of 64,800 | 2.5e-2 | 12 codes |

The float32 setup moves these by at most a few tiles (W-illus-flat 4K: 2,118 tiles, 4.7e-3 of pixels, same
largest differences). Each largest difference, with the commands at that pixel on both sides:
- W-math 1080p (10 codes): a 4 x 4 tile production masks under the self-overlap rule and FXP keeps analytic (26/64
  samples against area 114/255): the snapped vertices pass `single_arc` where the float ones did not. The masked
  value carries the pattern's sampling error; the analytic one is the closer.
- W-math 4K, W-illus-flat 4K, S-60k (9-12 codes): one edge's samples move by 3 of 64 in two coincident draws
  (a fill and its outline) or one draw: the snapped edge crossed samples, or ran exactly through them.
- W-illus-flat 1080p (18 codes): one sample of draw 2745 in a pixel stacking eight draws: past production's six
  fragments, the nearest-colour merge takes other decisions, so one sample moves the result further than 1/64
  (production's own overflow behaviour, not the rule's).
Samples exactly on a snapped edge, which the tie rule decides (`TIER0N_FXP_DIAG=1`): W-math 1080p 3,987 of 3.6 M
tested in mask tiles (0.11%; 3,819 mask samples differ from production), W-illus-flat 1080p 0.08%, S-60k 0.003%.
Snapped geometry is commensurate with the pattern's 2^-7 lattice, so axis-aligned and simple-slope edges (common in
mathematics frames) run through samples more often than float edges do; the strict rule assigns them consistently
(partition holds) but biases such an edge by at most the samples on it, in mask tiles, where sampling already
sets the error.

## 4. Cost

CPU, interleaved arms, order alternating, median of 5 (`--repeat 5`), shared machines: rough.
- palladion-cpu (load 16-30), FXP / production builder time: W-illus-flat 1080p 1.14x (1 thread), 1.04x (8);
  4K 1.25x, 1.06x; float32 setup 1.24-1.28x; S-60k 1.29-1.30x. Absolute times moved by 3x between runs under
  the load (8 threads: 28 to 153 ms for the same frames), so only the ratios mean anything.
- This Mac (load 210): W-math 1080p 1.13-1.15x, 4K 1.29-1.54x.
- The extra is the snap and clip pass (a vector per draw) and the 4-wide int64 compares against production's 8-wide
  float ones; this copy is not tuned.

GPU, per piece (a segment within one pixel row) and per sample test, counted from the code (estimates, not run):
- Production: per piece about 12 binary64 operations with one division (crossing, slope, the row's two
  crossings, narrowing); per sample 4 float32 operations (no contraction) once per piece, then one compare per
  column; far or near-horizontal pieces evaluate every sample in binary64.
  - L4: binary64 runs at 1/64 of float32. W-illus-flat 4K has 1.85 M pieces a frame, W-math 4K 20 k (counted in FXP; production's were not counted
    but differ only by snapping): about 37 M binary64 operations, about 0.15-0.2 ms a 4K W-illus frame
    if one thread sets up one piece (much more if a subgroup repeats it per piece).
  - Apple: no binary64; a softfloat binary64 costs roughly 60-300 integer instructions an operation, about
    1,000-2,000 a piece: about 2-4 G instructions a 4K W-illus frame, very roughly 1-2 ms on an M2 Pro.
- FXP: per segment, four multiplications by 256 and roundings; per piece no binary64 and no division in the side
  test (the float32 setup's one division feeds only the column range and area); per sample two 32 x 32 -> 64
  products and a 64-bit subtraction once per piece, then a 64-bit compare (two integer instructions) per column.
  W-illus-flat 4K: 98 M sample-column tests and about 30 M sample setups a frame.
  - L4 (integer at half the float32 rate): about 0.3 G integer operations, about 0.04 ms a 4K W-illus frame.
  - Apple (a 32 x 32 -> 64 product is a multiply and a multiply-high): about 0.5 G instructions, about 0.2-0.3 ms.

## 5. Recommendation for spike A

Take the fixed-point rule: F = 8 (1/256 px), the strict tie rule, the midpoint cut for far segments, and the
float32 piece setup, for the CPU oracle and every GPU backend alike.
- It keeps the property by construction (the side test is a function of the canonical edge and the sample in
  integers), and the evidence shows it: zero bleed on F-abut-white at both scales, the two-class mesh clean when
  the classes share one transform, far edges to 1e30 px clean, and every FD15 bar met with production's margins
  (F-coverage 0.0734 against production's 0.0787; F-axis 4K 70.97 dB against 73.17).
- No binary64 anywhere, so the same bits on the CPU, Vulkan and Metal from one rule; the CPU path stays an exact
  oracle for every backend instead of only those with binary64. What cross-backend identity still needs is what
  G1 needs anyway: correctly rounded float32 division in the analytic area and no contraction.
- It is cheaper where it matters: about 1-2 ms less than a softfloat binary64 per 4K W-illus frame on Apple, and
  no 1/64-rate binary64 on the L4 (both estimates). On the CPU it costs 4-30% more strip-build time in this
  untuned copy.

What it gives up:
- Bit identity with today's frames: 0.02-2.5% of pixels move, by at most 9-18 codes, every case explained above.
  No fixture needs today's bits.
- Frames are limited to about 64 k px minus the band (snapped coordinates must stay exact floats at F = 8); a
  GPU form that keeps coordinates as integers lifts that.
- Edges commensurate with the sample lattice meet more exact ties, decided consistently but biased by the samples
  they pass through, in mask tiles only.

Keys and the two-class rule (the lead's additions):
- The coverage cache keys on nothing new. The snapped coordinates are a pure function of the device-space
  segments (paths, transforms, the flattening tolerance) and the frame size (the band), which the geometry part
  of the key already holds; F and the tie rule are renderer constants (an epoch or preset change if they ever vary).
- Snapping does not make the two-class rule more forgiving. Two values an ulp apart snap to different grid points
  only when they straddle a rounding boundary (rarer), but then the shared edge moves a whole grid step (larger),
  so the counts stay of the same order or grow (two-class 2: 211 against 165 pixels; 3: 478 against 268); and a
  straight edge authored as a curve on one side gets 27 times worse (13,070 against 476), because the curve's
  evaluated points, each within ulps of the line, snap to a zig-zag of up to 1/512 px. The rule stands as the lead
  wrote it: one transform implementation, bit-identical transform values and local points, straight segments on
  both sides.
