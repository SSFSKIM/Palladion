# Which light paths can three seconds afford?

**First separate the cost of seeing detail from the cost of lighting it.** A piano string can cross a pixel many times more cheaply than a full light path can follow it. The same is true for the grass and seed heads in the rabbit film, but the kind of light to share is different. Compute the lamp contribution at **every** hit, including hits seen in a mirror, and sample what the shadow changes. For the rabbit and port, spend that effort on light reaching matte surfaces instead. Keep the material and the visible detail sharp. Filter the difference, not the picture.

This is a CPU study of existing frames. It does not demonstrate a three-second frame or temporal stability. The [reader](../../../perf/tools/fine/path_budget.py) uses the six diagnostic images of `c12/where-samples-go` at `d6f30c9b94` (job 8945) and the five sets of pictures behind the path tracer's plan (`75ffc56cfd`, `docs/doperpowers/plans/2026-12-25-p1-c12-path-tracer.md`). No engine change.

## The first bound: what the records actually allow

One number is the mean **samples per pixel** over a 1920 × 1080 picture. The count is chosen separately for each 8 × 8 tile. The target is 3 **stated** codes at the line one tile in a thousand exceeds. The columns remove recorded sources of variance at no cost, not sources of light from the picture.

- **A**: lamps on the first surface, including any first-surface emission in this record.
- **B**: the entire continuation where the first bounce is mostly mirror. **Mirrored lamps alone cannot be separated.** Some direct lamp light reflected at the first hit counts in A, not B.
- **C**: after a mostly matte first bounce, the next lamps, glow and sky, and further matte transport. Paths that go by way of a later mirror remain.
- **Base** is the same calculation removing nothing. Today includes finding the sample count, steps in the scheduler and protection from outliers. Do not claim the difference between today and base as a gain from lighting.

| Frame | Today | Base | A | B | C | A+B | A+C | B+C | A+B+C |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Piano 157 | 534 | 391 | 325 | 139 | 335 | 74 | 269 | 83 | 19 |
| Piano 250 | 659 | 568 | 190 | 426 | 532 | 49 | 153 | 389 | 14 |
| Piano 400 | 222 | 114 | 71 | 69 | 96 | 26 | 54 | 52 | 10 |
| Rabbit 20 | 210 | 163 | 141 | 154 | 47 | 133 | 26 | 39 | 18 |
| Rabbit 200 | 291 | 214 | 169 | 203 | 69 | 158 | 25 | 59 | 16 |
| Port 700 | 226 | 165 | 162 | 138 | 37 | 135 | 34 | 11 | 9 |

**Do not price a renderer at the last column.** The record includes variance from different things seen inside one pixel. Knowing how much light reaches a string does not tell whether a sample sees the string. Even perfectly known illumination leaves variance of the conditional means across visible places. The record lacks this split. It also lacks covariances between kinds, and the absolute weights of the sixteen 2 × 2 cells in each tile.

To see how much that matters, leave some of the nominally removed variance in *every* kind. These are sensitivities, not inferred fractions. The last column instead removes all of A and C but only half of B.

| Frame | 10% remains | 25% | 50% | Half B remains |
|---|---:|---:|---:|---:|
| Piano 157 | 54 | 110 | 203 | 142 |
| Piano 250 | 66 | 150 | 289 | 82 |
| Piano 400 | 19 | 35 | 61 | 31 |
| Rabbit 20 | 32 | 54 | 90 | 22 |
| Rabbit 200 | 34 | 64 | 114 | 20 |
| Port 700 | 22 | 45 | 85 | 21 |

**The tracer owner's direct trial is stronger evidence.** At 960 × 540 (`c12/lamps-closed`, `403fbbd933`; their reported figures normalized to three stated codes), piano 157 / 250 / 400 went from 920 / 899 / 442 to 659 / 702 / 271 with first-hit lamps closed, then 401 / 427 / 150 at every hit. Even with unobstructed lamps and a grey substitute for arrived light it still asked for 329 / 341 / 114. Rabbit 200 and port 700 then asked for 312 and 406 against 405 and 301. Those substitutes **change the picture** and do not prove a numerical visibility floor. They do rule out expecting category deletion from a light-only shortcut. The two resolutions have different numbers of edges per tile; don't multiply the two tables together.

## The price test before another kernel

The six instrumented renders ran on an L4 beside other work. Times include administration, and samples include paths of different lengths. **No individual ray price is available.** The table divides wall time by full path starts, then asks how many would fit in 3 s at that rate, with no separate fixed cost. A useful check for a split is the maximum time per cheap look if we still buy 16 complete paths and 128 additional primary looks per pixel. It is an allowance, not a measured primary-ray cost.

| Frame | s | Wall ns / path | Full paths in 3 s per pixel | ns / cheap look left |
|---|---:|---:|---:|---:|
| Piano 157 | 39.02 | 35.2 | 41 | 6.9 |
| Piano 250 | 36.06 | 26.4 | 55 | 8.0 |
| Piano 400 | 11.71 | 25.4 | 57 | 8.1 |
| Rabbit 20 | 27.81 | 63.9 | 23 | 3.3 |
| Rabbit 200 | 23.77 | 39.4 | 37 | 6.4 |
| Port 700 | 13.22 | 28.2 | 51 | 7.8 |

**Measure two ratios on the same samples.** Let a cheap look X include pixel position, lens, time, visibility and material. Make its light estimate D(X) from analytic lamps and light at named places. Take M looks. Choose K of them uniformly to continue to full paths Y, using that exact same X. Average D over M, and add the mean of Y − D over K, before the look and before any clamping. A biased cheap estimate cancels in expectation if the correction uses precisely the same estimate and a representative subset. Keep any learned estimate fixed for that batch, independent of its new samples.

For independent samples, let r be the cost of the cheap part as a fraction of a path, h = Var(Y − D) / Var(Y). With shared primary work the relative variance is (1 − h) / M + h / K, in units of one path's variance. The relative cost at equal variance, choosing the best ratio, is

`(sqrt(r (1 − h)) + sqrt((1 − r) h))²`

when h < 1 − r; otherwise use ordinary paths. This ignores fixed costs and assumes independent draws, not the exact behaviour of an evenly distributed sequence. At r = .02, tenfold speed requires h ≤ .032. At .05 it requires h ≤ .0093. **Measure h before building a scheduler.** Under an ordinary split, a proxy based only on X cannot reduce the noise still in the path given X. The shadow correction and matte estimator must reduce that too.

## Why filtering goes last

I used the 8,192-sample pictures as guides at 960 × 540. On the lower setting (requested 64 samples, actually 80–96) these are measured errors in 255-code brightness, RMS per 8 × 8 tile, 99.9th percentile. The filter test leaves one tile out at each border. **Match** averages a 5 × 5 neighbourhood but only where the reference itself differs by at most three in every channel and one in brightness. **Residual** subtracts the reference, averages the difference and adds it back. Both use unavailable information; neither is a proposed filter. There are no normal, depth or albedo images in these records. This tests what a very good colour guide can and can't do, not the ceiling on a surface-aware denoiser.

| Frame | Input | Box | Match | Residual |
|---|---:|---:|---:|---:|
| Piano 157 | 13.28 | 65.02 | 12.65 | 4.38 |
| Piano 250 | 12.04 | 48.01 | 11.60 | 5.15 |
| Piano 400 | 6.25 | 50.13 | 5.24 | 1.81 |
| Rabbit 200 | 8.65 | 37.65 | 8.38 | 3.51 |
| Port 700 | 7.57 | 37.37 | 6.30 | 3.69 |

I see fine horizontal strings, black gaps and bright diagonal bands on the felt in piano 157. Pale seeds cross the rabbit's face, with individual blades visible below. The crane ropes sit over faint coloured stripes in the port. A box averages across precisely those changes. Even knowing which colours match leaves almost all the tail error in the rabbit and the two hardest piano frames. A genuinely sharp base is worth more. No moving comparison is possible from these isolated references.

At the **three-code** setting I also recomputed the true line against 8,192 samples, using all full tiles. In that order it is 3.45, 3.79, 3.36, 3.76, 3.54. The six-sheet bound uses stated error, **not** an assertion that a true limit of three was met. Splitting the error estimate in halves on today's noisy paths is excluded: the tracer owner's test took 7–13% more samples without improving truth at equal samples.

## How to read the bound

The diagnostic sheet went through the automatic film finish. Direct reading of its red channel gives 744 instead of 659 samples on piano 250, and its green gives 2.67 instead of 3.08 codes. The script approximately inverts saturation, contrast and corner falloff from `python/palladion/core/finish.py` and `shaders/loop/finish_picture.slang` on the probe head. Grain, bloom and clipped channels are not invertible. The recovered line then agrees within .12 code on all six. Red saturates at 4,096. Before restoring the missing mass, the largest shortfall is 29 samples per pixel; it is distributed equally among near-saturated tiles where any exist. This cannot recover their order.

The probe stores the sample count n and estimated RMS error e of one 8 × 8 tile, and shares of linear variance in each 2 × 2 cell. Normalize the six shares, assume equal cell weights and apportion covariance in proportion to those shares. If the residual fraction is q, buy `n e² q / 3²` samples, rounding up by fours, at least eight. Check the 99.9th percentile of the re-priced error among active tiles. This is an ideal allocation with final variance known, no neighbour guard, no search and no batching. Forgiving the most expensive one tile in a thousand changes the base by at most eight samples and A+B+C by under two. Changing the missing cell weights can matter much more: the two extremes for A+B+C on rabbit 200 give 8–83. Replacing proportional covariance with the remaining diagonal alone gives 14 there, against 16. These are scenarios, not a reconstruction of unrecorded paths.

**Order of work agreed with the tracer owner:** they have the all-hit lamp and visibility trials; this study owns the CPU price and variance checks. Next measure cheap-look price and paired residual on the same samples, including matte light for rabbit and port. Keep deterministic sample indices across pixel, lens, time and lamp. No separate saving is assigned to changing their order: these records contain no paired sample sequences. Use a guide only on whatever residual remains. Before release, check against the same full-resolution sample pattern at high count, then consecutive frames for grain and flicker. A frame must not use a previously rendered frame as its state.
