# Which light paths can three seconds afford?

**Decision, 29 December: no combined raster-look and sharing design.** The [final comparison](#the-decision-with-64-real-looks) rules it out on the piano and rabbit. Only the mostly matte port clears the threefold time target with room to spare, using each frame's own traced base. Keep quiet lamps contingent on the gearbox pane reflecting its lamp correctly. After the owner's pause, consider single-frame sharing as a separately named option for mostly matte scenes, **never** in place of `--light all`. No extra raster looks, paired continuations, second-surface fit or history reuse. These are offline measurements and estimates, not an engine implementation.

Under C9's conditions, keep the unbiased picture available beside the option, judge its error with samples the fit did not see, and retain unshared light where the error does not fall. Test first on `sign_street` with shadows and the desk's coloured shadows. Keep sampling the worst places rather than smoothing through them. For the piano, integrate a thin bright element over its **full width inside the pixel**; for fur, keep light in the **coat's own cells**. Both should serve ordinary and traced lighting. These are restart directions, not work started during the pause.

**See the result:** [port comparison](https://github.com/SSFSKIM/Palladion/blob/scratch/light-fine/docs/doperpowers/ledgers/2026-12-28-3d-path-sample-budget/container_port_ne-700.png), [piano motion](https://github.com/SSFSKIM/Palladion/blob/scratch/light-fine/docs/doperpowers/ledgers/2026-12-28-3d-path-sample-budget/music_ne.mp4) and [port motion](https://github.com/SSFSKIM/Palladion/blob/scratch/light-fine/docs/doperpowers/ledgers/2026-12-28-3d-path-sample-budget/container_port_ne.mp4). The motion clips are diagnostics of the paired trial, not examples of a shipping mode.

### Starting hypothesis

**First separate the cost of seeing detail from the cost of lighting it.** A piano string can cross a pixel many times more cheaply than a full light path can follow it. The same is true for the grass and seed heads in the rabbit film, but the kind of light to share is different. Compute the lamp contribution at **every** hit, including hits seen in a mirror, and sample what the shadow changes. For the rabbit and port, spend that effort on light reaching matte surfaces instead. Keep the material and the visible detail sharp. Filter the difference, not the picture.

The first bound is a CPU study of existing frames. It does not demonstrate a three-second frame or temporal stability. The [reader](https://github.com/SSFSKIM/Palladion/blob/scratch/light-fine/perf/tools/fine/path_budget.py) uses the six diagnostic images of `c12/where-samples-go` at `d6f30c9b94` (job 8945) and the five sets of pictures behind the path tracer's plan (`75ffc56cfd`, `docs/doperpowers/plans/2026-12-25-p1-c12-path-tracer.md`). No engine change.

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

**Original order of work agreed with the tracer owner:** they have the all-hit lamp and visibility trials; this study owns the CPU price and variance checks. Next measure cheap-look price and paired residual on the same samples, including matte light for rabbit and port. Keep deterministic sample indices across pixel, lens, time and lamp. No separate saving is assigned to changing their order: these records contain no paired sample sequences. Use a guide only on whatever residual remains. Before release, check against the same full-resolution sample pattern at high count, then consecutive frames for grain and flicker. A frame must not use a previously rendered frame as its state.

## Trial: how much of the light can neighbours supply?

**Do not count the earlier 2–3.5× reduction in error as a denoiser result.** The earlier subtraction used the answer. The available guides do not explain nearly enough of what the reflected image, fine strands and partly covered shadows do inside a pixel. Three local fits help most in the port, where almost three quarters of the light comes indirectly.

This trial used 960 × 540, shutter angle 180°, the records of `c12/sum-told` at `1e25204b04`, two independent seeds with 16/32/64 paths everywhere (nested within a seed), and **two other 4,096-path records**. The target is the mean of their two pictures in display-linear light. Hold bright glints out of the fit and put them back by their share; apply film-2 per quarter, average in display-linear, take the sRGB code of display luminance. No grade, grain or bloom. The CPU reader agreed with the tracer owner's loader within .001 brightness code at the 99.9th percentile on piano 157 at 16 paths. There is no comparison here between a finished PNG and an unfinished estimate.

Each number below is the **99th percentile of 8 × 8 RMS brightness error**, in codes, over all complete tiles, averaged over the two seeds. These are uniform samples, not the earlier adaptive settings. The last column shows the **99.9th percentile at 64**, subtracting the tile mean square of half the reference difference before taking the percentile. That estimates reference noise in expectation, not the error of an individual tile. The 99th is less sensitive to a few noisy reference tiles and is the comparison used here.

| Frame | Raw → fit, 16 | Raw → fit, 32 | Raw → fit, 64 | 99.9th, 64, adjusted |
|---|---:|---:|---:|---:|
| Piano 157 | 23.6 → 19.5 | 18.2 → 14.5 | 14.2 → 11.1 | 17.5 → 15.0 |
| Piano 250 | 35.0 → 32.9 | 23.7 → 21.7 | 16.1 → 15.1 | 19.9 → 18.2 |
| Piano 400 | 19.6 → 18.4 | 14.9 → 14.1 | 11.0 → 10.4 | 13.0 → 12.3 |
| Rabbit 200 | 19.1 → 16.4 | 13.1 → 11.8 | 9.5 → 9.3 | 11.8 → 14.8 |
| Port 700 | 21.7 → 9.2 | 14.6 → 6.7 | 10.1 → 5.1 | 12.6 → 8.4 |

**No frame reaches three at 64.** The gain in the mean is separate from noise. At 64, signed mean errors are +.01 → −.01, −.37 → −.42, +.02 → −.01, −.77 → +.04 and −1.01 → +.04. The standard deviations of the errors are 5.94 → 3.87, 6.51 → 5.39, 3.40 → 2.62, 4.88 → 4.24 and 4.96 → 1.97. At 16 paths the port recovers from −3.55 to −.10, the rabbit from −2.62 to −.71. Removing the darkening of a noisy curve does not guarantee accurate detail: the rabbit's 99.9th gets worse.

**What the fit used.** The base is glow and unobstructed lamps. Fit three RGB fields independently: change due to shadow relative to lamp brightness, matte continuation relative to matte colour, and reflected continuation relative to mirror colour. The trial normalizes the latter two by their respective luminances and keeps a weak carrier's own sample. Use 3 × 3, 5 × 5 and 3 × 3 neighbourhoods respectively. Each local linear model uses the luminances of the base and both material colours, three normal components, log distance and roughness, with a ridge penalty. Average the coefficients of overlapping fits before evaluating them at the centre. Back off the shadow fit where the difference from the original is too large for the recorded variance. Add a positive correction by coverage, subtract a negative correction in proportion to the base of each quarter. This cannot reconstruct arbitrary differences **between** quarters from a pixel-wide record.

Changing the basis matters more than making the window larger. On seed one, 64 paths, 5 × 5 and a single indirect fit, leaving the original shadow, the 99th is 26.1 / 15.8 / 11.4 / 19.9 / 29.4 with only the unblocked light. Adding material gives 22.4 / 15.5 / 10.5 / 11.8 / 5.5. Adding shape gives 13.8 / 15.5 / 10.4 / 9.5 / 5.4. Broadening that fit to 9 × 9 gives 17.0 / 15.4 / 10.4 / 11.8 / 6.5. Doubling the three independent radii and protecting the indirect terms by variance as well gives 13.0 / 14.7 / 10.3 / 8.7 / 5.1. No one radius protects all films.

**Cost and extrapolation.** At 64, if every tile's measured squared error fell inversely with path count and we knew its price ahead of time, the mean of `64 × max(0, tile MSE − reference MSE) / 9` would buy three codes. This gives **249 → 105, 300 → 206, 80 → 47, 171 → 126, 181 → 26** paths per pixel. These are optimistic *adaptive* estimates, not observed sample counts or speedups. They give 2.4×, 1.5×, 1.7×, 1.4× and 6.9× before filter cost. At 16 the fitted estimates are 80, 243, 38, 98 and 24; the drift is a warning against extrapolating the square-root rule. Even the uniform 99th at 64 would extrapolate to roughly 875 / 1,620 / 770 / 620 / 190 paths at three codes. Structured error may not follow that rule at all.

A second seed shows how much error **repeats**. For each pixel take the product of the two signed errors, subtract the square of half the reference difference, and average. Compare this to the mean square of half the difference between the trials times two. At 64, the repeating component is about 24%, 10%, 11%, 36% and 18% of their sum for the fit. It includes bias in the reconstruction and in the look at that count, not just persistent image detail. It need not fall like variance. The rabbit is particularly poor evidence for a speedup.

The three regressions alone took 6.0–6.9 s per frame on one shared CPU core in the Python probe. This is not a GPU timing. There are three 8 × 8 solves with three right-hand sides per pixel. Materializing all the sufficient statistics (72 floats) and coefficients (27) for all three fits at 1080p would write 2.46 GB before reads or intermediate box passes. A GPU trial would need to share solves or reduce intermediate storage. There is no demonstrated saving in wall time here.

### Would a free raster base rescue the fit?

**No: zero of five frames approach three codes at 32 paths.** Give each pixel the unblocked light and emission, material colours and held-glint information of the 4,096-path reference, at zero cost. Use the cheap path record only for three ratios. For each colour channel divide **the sum of shadowed lamp light by the sum of unblocked lamp light**, with both from the same samples, and likewise divide summed matte and mirror contributions by their respective summed material colours. Reapply the three ratios to the high-count base. The [narrow-window test](https://github.com/SSFSKIM/Palladion/blob/scratch/light-fine/perf/tools/fine/fit_ratio.py) weights by material, depth and normal, most strictly for the mirror. This even gives away high-count glint information a real raster view may not have. It tests the proposed estimators, not a mathematical lower bound on all estimators.

| Frame | 3 × 3 at 16 / 32 / 64, 99th | 3 × 3 at 32, adjusted 99.9th | 5 × 5 at 32, 99th / adjusted 99.9th |
|---|---:|---:|---:|
| Piano 157 | 18.1 / 13.8 / 10.4 | 19.9 | 13.4 / 28.3 |
| Piano 250 | 17.3 / 13.1 / 10.5 | 19.8 | 12.1 / 30.3 |
| Piano 400 | 11.5 / 8.9 / 7.2 | 13.6 | 8.1 / 14.5 |
| Rabbit 200 | 12.9 / 10.6 / 9.3 | 14.4 | 11.2 / 14.5 |
| Port 700 | 10.9 / 8.3 / 6.3 | 12.3 | 7.6 / 11.6 |

Seed one. Simply transplanting the three **additive** corrections from 32 paths onto the high-count base, without the ratios, gives 12.3 / 29.7 / 12.3 / 23.6 / 9.8 averaged over both seeds. An amount of blocked light sampled against one lamp estimate does not generally cancel another. Taking ratios from the same samples matters, particularly for piano 250, but it does not eliminate the variation in the light itself.

Carrying the local linear fits as ratios to the free base instead gives **11.8 / 13.6 / 8.4 / 9.6 / 6.3** at 32 over both seeds. Even granting the true high-count shadow as well gives 11.5 / 7.6 / 6.9 / 8.5 / 6.2. The conclusion is about the **narrow** fits and buying more looks to help them, not that shadow and diffuse light can never be shared.

The tracer owner tried five successively dilated 5 × 5 filters (steps 1, 2, 4, 8 and 16, reaching a radius of 62 pixels), using normal, distance from the tangent plane, roughness and the reported variation to stop borrowing. On piano 157 at 32 paths their high-count-base comparison gave 18.4 raw and 12.9 sharing all three; the two references themselves differed by 2.7 at the 99th percentile. **With the other two terms known**, the individual errors were 6.4 for shadows, 6.8 for matte light and **12.1 for reflected light**. In that picture what holds up the error is the mirror. A surface can be smooth while the image it reflects has hard edges. What another ray *hit* matters, not just the lacquer that reflected it.

The tracer owner's wider trial used 32 paths. Here are the **99th percentile code errors**, not counts. Each isolated column uses the high-count base and the other two true terms. "Pairs" means fitted shadow and matte together with true mirror. The final two rows fit arriving light as a constant plus a linear function of the normal, using agreement between sample halves to choose the reach. These measurements use the tracer owner's mean of reference codes; the narrow trial above averages display-linear reference images before encoding.

| Frame / method | Shadow alone | Matte alone | Mirror alone | Pairs | All, known base | All, own base |
|---|---:|---:|---:|---:|---:|---:|
| Piano 157, wide | 6.4 | 6.8 | 12.1 | — | 12.9 | 15.2 |
| Piano 250, wide | 12.0 | 4.2 | 7.7 | 12.1 | 13.0 | 22.0 |
| Piano 400, wide | 7.0 | 5.1 | 7.1 | 7.7 | 9.4 | 14.6 |
| Rabbit 200, wide | 7.1 | 9.5 | 4.5 | 10.3 | 11.0 | 12.6 |
| Port 700, wide | 3.1 | 6.6 | 3.8 | 6.7 | 7.6 | 8.0 |
| Piano 157, normal fit | 7.1 | 6.2 | 14.9 | 8.2 | 16.0 | — |
| Rabbit 200, normal fit | 6.8 | 8.7 | 4.1 | 9.7 | 10.5 | — |

With an eight-sample minimum, the normal fit on the known base takes piano 157 from 220 to 111 projected paths for three codes. A perfect mirror brings it to 21. On rabbit the same sequence is 166 → 94 → 81. **A perfect mirror would not triple the rabbit's speed** even if it cost nothing. Matte light in fur remains expensive. The hard case on piano 250 is different again: at 32 paths the guarded wide form needs 198 projected paths on its own base versus 59 on the high-count base, 41 if the mirror is also known. Turn off the cross-edge test on light and even its high-count-base 99th goes from 13 to 53 codes.

### Five frames, no history buffer

I gathered the two frames on each side of piano 157 and rabbit 200, giving fewer neighbours at the ends. The calculation uses the original records, not the previously filtered frame. Reproject the first sample's 3D position through rigid instance poses and the two cameras at the same shutter moment; apply its **displacement** to the pixel centre, not the jittered sample location. Reject mismatched instance and draw, weight by material, normal and light agreement, and compare the shadow and mirror more strictly. This does not track a reflection's own motion, deforming geometry or individual layers of a mixed pixel. At 64, the nearest neighbours match a draw and instance for 72–90% of piano pixels and about 41% of rabbit pixels.

Seed one, 99th percentile in the centre at 64 paths. Borrowing whole pictures gives **33.3 / 19.3**. Borrowing just the three fitted terms with only the instance/draw test gives 26.6 / 16.8. The material and light tests give **23.8 / 9.6**, against **11.1 / 9.4** in one frame. Using only the immediately adjacent frames gives 17.7 / 9.5. At 16, five frames give 24.5 / 16.3 against 19.7 / 16.3 in one. Matching a glossy surface is not matching the image it shows. Adding a guard on the donor's actual residual versus the predicted variance brings 64-path errors back to 11.5 / 9.3. Retaining part of the quarter variation as well gives 11.0 / 8.7, still short of a reason to carry other frames.

All ten 64-path frames were viewed slowed down against their high-count references (2,048 for the outer frames). With the material/light tests, blue-white stripes on the glossy piano blocks at left are visible too early, then too dim when they should brighten. Narrow strings crawl and the gold fittings flicker. The rabbit's outline stays coherent; seeds sparkle over the ears and scarf, and flecks remain against the sky. Some streaking of the filaments is in the reference too. There is no obvious broad travelling stain in these short clips. Five frames do not establish long-term stability.

### The narrow fits on consecutive frames, each on its own

For five frames each at 64 paths I compared the unfiltered and independently fitted pictures, at native size and slowed down. No other frame contributes light to a picture. Subtract each frame's reference to remove true motion, average **signed** code error in aligned 8 × 8 blocks, then difference consecutive block means. The values below average the four transitions. Peripheral references have 2,048 paths on rabbit and 1,024 on port. Their error is included on both sides of this comparison.

| Shot | RMS change in block error, raw → fitted | 99th of absolute change, raw → fitted |
|---|---:|---:|
| Rabbit 198–202 | .95 → 1.04 | 2.96 → 3.43 |
| Port 698–702 | .90 → .86 | 2.72 → 2.69 |

**Port is the clearer win at equal samples.** Less moving grain on the crane and containers, cables still distinct. Some door ribs are softer, and faint cloudy patches change on the uprights and braces. These patches are much more conspicuous at sixfold error gain than in the picture. Individual pixel error changes come down from 7.09 to 3.09 codes RMS, but the block changes barely improve. Do not extrapolate the sevenfold estimate to a claim of equal motion quality at a seventh the paths.

**Rabbit is marginal.** The belly and ear surfaces look less grainy, but isolated coloured flecks in the sky, by the ears and on the belly sparkle. The larger block changes confirm the shift from fine grain to clusters. No strong broad pulsation is visible in either short shot. Neither the filter nor the comparison justifies changing the exact lighting setting.

## Where chance enters the path

The separate diagnostic at `c12/parts-of-chance` (`45b8ea0935`) used **1,024 samples per pixel**, not 1,024 independent primary looks. Each group of four shares the pixel position and shutter moment. Members 0–1 share one outgoing direction and 2–3 another; each member samples what the path finds beyond that hit independently, including the lamp there. The first surface's direct light is recorded separately.

Let R be indirect luminance and L the first surface's light. Half the mean squared difference between the two R values **within a pair** estimates variation after the hit. Half the mean squared difference **across the pairs** adds the choice of outgoing direction, including whether to pursue a matte or reflected path. The difference of the two estimates isolates that choice. Half the mean squared difference of L within pairs estimates first-surface lamp and shadow variation. The remainder of total variance includes the primary look. Not all of the lamp estimate is independent: the stratum shift of the finite-light lobe candidates follows the shared direction, so any variation from that shared shift falls outside the lamp estimate. Variation of L over all looks is a generous ceiling on the lamp component, not another estimate of it.

The [reader](https://github.com/SSFSKIM/Palladion/blob/scratch/light-fine/perf/tools/fine/fit_parts.py) checks the factors with enumerated independent signs. It pools differences **before** clipping small negative estimates at an 8 × 8 tile and normalizes the result to the tile total. A path in a nearly black region does not have the same screen cost as one in a bright glint. The first weighting follows the tracer's display response to ± one standard error at the mean hue, with its 0.9 factor. There is no separate second moment for held glints in this diagnostic. The cross-check keeps the same local proportions but weights tiles by the *observed* squared difference between two independent 64-path renders, multiplied by 32. That includes the actual film curve and glints, but not the common bias of both renders.

| Frame | Cost shares %, direction / lamp / later / remainder | Best removing direction | Lamp | Later | Remainder | Direction + later |
|---|---:|---:|---:|---:|---:|---:|
| Piano 157 | 44.4 / 5.3 / 37.1 / 13.3 | 1.80× | 1.06× | 1.59× | 1.15× | 5.39× |
| Piano 250 | 16.0 / 14.6 / 9.6 / 59.8 | 1.19× | 1.17× | 1.11× | 2.49× | 1.35× |
| Piano 400 | 25.7 / 13.1 / 21.3 / 39.9 | 1.35× | 1.15× | 1.27× | 1.66× | 1.89× |
| Rabbit 200 | 27.5 / 4.5 / 33.7 / 34.4 | 1.38× | 1.05× | 1.51× | 1.52× | 2.57× |
| Port 700 | 53.5 / 0.6 / 41.0 / 4.9 | 2.15× | 1.01× | 1.69× | 1.05× | 18.11× |

These use the observed 64-path weights. Using display response alone instead gives 4.95 / 1.29 / 1.81 / 2.67 / 16.48× in the last column; the remainder accounts for 15 / 65 / 44 / 34 / 5%. The tracer owner's calculation with the slope over ±2% of radiance, no 0.9 factor and pixel-level clipping puts the five unfiltered costs at 314 / 420 / 106 / 292 / 208 uniform-random equivalent paths, of which approximately 50 / 272 / 47 / 101 / 14 are the primary look. The exact percentages depend on the weighting. The distinction survives: **primary detail matters most on piano 250, indirect light on 157 and the port.** Treating light beyond the first bounce as free is insufficient on every shot. In the rabbit, even removing *both* kinds of indirect variation falls short of three times.

The variance of all first-hit lamp contributions, including variations in subpixel visibility and surface, accounts for at most about 15 / 76 / 49 / 17 / 1.4% under the display weighting. This loose ceiling cannot separate the shared lobe shift from true surface changes, especially on piano 250. It does not warrant attributing the whole remainder to a lamp or to visibility alone.

**From variance to a ceiling.** If a component accounts for fraction f of variance, removing it for free buys at most `1 / (1 − f)` times fewer independent paths, with no minimum and perfect allocation. For a threefold gain at unchanged per-path cost it must account for **two thirds**. With m redraws of that component and all else shared, the most is `1 / (1 − f + f/m)`. If each redraw costs q of a full path, divide again by `1 + (m − 1)q`. Perfectly known light at the next hit could *also* shorten a path: a new cost fraction c would make the ideal time gain `1 / ((1 − f)c)`. The records measure no c. A cheaper path and a reduction in the number of paths are different gains.

These are optimistic limits for removing **one recorded source**, not for replacing a whole renderer. Learning a better proposal need not eliminate all direction variance. A cache can remove continuation variance only if it gives the correct outgoing light for this hit, direction and moment without introducing its own error. Forcing separate matte and reflected continuations removes the coin toss, not all the variation with outgoing direction; the diagnostic does not split that toss out.

## Deciding table, first surface only

**Ordinary path records.** The newer wide fit compares patches of the illumination ratios after allowing for sample noise, loosens the normal and plane tests for matte light, and sets the angular tolerance for reflections by roughness. This version still looks for neighbours of a mirror on the *first* surface. It is not the narrow fit in the motion plates above. Rows are 960 × 540, seed one, at 16, 32 and 64 traced paths, judged against two different 4,096-path reference seeds.

| Frame | Raw paths | Fit, traced base | Fit, known base | 99.9th at 64: raw / traced / known | Known-base work in tiles projected past 64 |
|---|---:|---:|---:|---:|---:|
| Piano 157 | 249.7 | 98.4 | 75.6 | 17.5 / 16.3 / 13.6 | 87% |
| Piano 250 | 300.9 | 174.5 | 47.5 | 19.4 / 17.7 / 12.1 | 79% |
| Piano 400 | 83.2 | 49.3 | 22.7 | 13.0 / 12.8 / 11.8 | 59% |
| Rabbit 200 | 173.5 | 144.6 | 115.9 | 12.0 / 12.5 / 11.7 | 94% |
| Port 700 | 181.2 | 20.3 | 16.5 | 12.8 / 7.3 / 6.0 | 36% |

The [independent check](https://github.com/SSFSKIM/Palladion/blob/scratch/light-fine/perf/tools/fine/fit_maps.py) reads the tracer owner's unrounded tile mean-square maps. Average seeds before subtracting the per-tile reference noise, not a whole-image noise floor. For each tile find the first crossing of nine squared codes by interpolating log error against log paths. Outside the measured bracket take MSE inversely proportional to path count; floor at eight. These are **continuous** estimates, no rounding up or scheduling costs. The first crossing flatters a lucky estimate: .7–1.8% of known-base tiles cross back over three later. Recomputing all fifteen counts directly from the saved half-precision brightness pictures instead changes each by less than .02 paths. The map calculation agrees with the tracer owner's table within printing precision. The last column is a bigger uncertainty: tiles that still need more paths after the last measurement often dominate. A fit can leave structure that does not fall with more samples.

The port's gain in path count is already close to ninefold with its own base. The piano's gain reaches threefold only with the unavailable ideal base, before charging for it or for the filter. **The hardest blocks still matter.** In piano 157 the line one in a thousand exceeds is still 13.6 codes with even the known base. A scheme using the fit has to direct further paths to those places.

**Fur is not a mirror problem.** In the tracer owner's 7 × 7 and 15 × 15 fits to the reference matte light itself, a mean leaves 7.4 codes RMS, adding normal leaves 4.3, depth below the coat brings it to 3.4, and adding the lamp shadow and hair colour leaves 3.1. At that error even a noise-free fit spends the budget. The next test for fur, if resumed, belongs in the coat's own cells (where `c12/fine-things` keeps lamp shade), not a wider screen filter.

**Review pictures:** [port 700](https://github.com/SSFSKIM/Palladion/blob/scratch/light-fine/docs/doperpowers/ledgers/2026-12-28-3d-path-sample-budget/container_port_ne-700.png), [piano 157](https://github.com/SSFSKIM/Palladion/blob/scratch/light-fine/docs/doperpowers/ledgers/2026-12-28-3d-path-sample-budget/music_ne-157.png), [rabbit 200](https://github.com/SSFSKIM/Palladion/blob/scratch/light-fine/docs/doperpowers/ledgers/2026-12-28-3d-path-sample-budget/drawn_and_strange_ne-200.png). Each shows the actual brightness maps used for scoring, not reconstructed RGB. Left to right: ordinary 64-path render, same 64 paths shared with their own base, high-count reference. The port's crane loses conspicuous grain; the piano's lacquer still has broken reflected bands, and much of the fur detail remains difficult.

## Deciding table in seconds per 1080p frame

The path counts above are extrapolated from 960 × 540 tiles. Here they are charged at **1920 × 1080 on one L4**. Do not read this as a render of the new method at 1080p. The tile population and the number of silhouettes per tile change with resolution. The ordinary path method is the time control; a previous timing on a different card is not.

Two jobs run alone on the same card supplied the prices:

- **14844**, `c12/look-price`, `749599b135`: eight shutter steps, 180°, eight sums at nominally eight paths per pixel each. Subtract one frame from three and divide by two. This measures the **frame loop**, not an isolated ray. The fixed-sum test bypasses the adaptive sample readback, so the printed zero sample counter is not a measurement of how many paths ran. Full lighting costs 1.610 / 2.657 / 1.830 s for the piano / rabbit / port. Stopping after the first hit's lamp and shadow gives .782 / .815 / .774 s; omitting the lamp as well costs .700 / .679 / .751 s. Use piano 157's price for 250 and 400; those are not new timing rows. The card's clock varied; suppressing lamp shadows even made the piano 8% slower in one comparison. Do not resolve a close call by hundredths of a second.
- **14846**: ordinary-light pass traces with one shutter step. Isolate surfaces, their materials and the unblocked lamp work, not the costs of reflections, shadows or finishing a whole frame. The tracer owner's estimates per raster look are about 4.5 ms piano, 6–8 ms rabbit and 4.6 ms port; 64 cost .288 / .448 / .294 s using the midpoint for rabbit. These are projected sums of existing passes, not timed runs of 64 views. A traced look instead costs about .70 / .68 / .75 s per 64. More importantly, the owner of the tracer reports 1.9 / 6.5 / 3.6 codes RMS disagreement on the three piano frames between the raster closed form and the tracer's unblocked base. **Those are not interchangeable on polished surfaces** without changing the lamp calculation. The latter change has no measured cost.

For ordinary paths the full frame cost per path per pixel is 25.16 / 41.51 / 28.59 ms. For paths in pairs, each pair would share a primary intersection and material, but not its two lamp samples. Charge **full minus half the no-lamp look per member**, or 19.69 / 36.20 / 22.73 ms. This is an estimate for a shared implementation. The diagnostic actually retraces the primary ray. Deducting half the first hit *including* the lamp and shadow would no longer price the estimator whose noise was measured.

| Ordinary records | Current | Shared, own base | Shared, ideal base + cost of 64 raster looks | One third of current |
|---|---:|---:|---:|---:|
| Piano 157 | 6.28 | 2.47 | 2.19 | 2.09 |
| Piano 250 | 7.57 | 4.39 | 1.48 | 2.52 |
| Piano 400 | 2.09 | 1.24 | .86 | .70 |
| Rabbit 200 | 7.20 | 6.00 | 5.26 | 2.40 |
| Port 700 | 5.18 | .58 | .77 | 1.73 |

These are before the sharing passes themselves. **50 ms per frame is an allowance suggested by the tracer owner, not a measurement.** The ideal-base piano sum is 4.53 s against 15.94 s for one of each frame (4.68 vs 15.94 with that allowance). It clears a third in aggregate but only frame 250 does individually. This column buys an ideal base at the *price* of 64 looks, not the *quality* of 64 looks. A nested low-count trial compared against a reference containing those same samples had overstated the power law for primary detail. Do not use that rate. The decision rests on **64 genuinely distinct, independent looks** and on **four consecutive frames** with no history reuse.

### Does following both rays help?

**No.** The paired diagnostic (`c12/mirror-always`, `594661f262`) takes a matte and a reflected continuation from each primary look. They carry twice their own term, so one pair counts as **two** paths with one primary sample. This is the unit used below. Each pair's unfiltered cost is worse than the ordinary control after pricing its shared look. Do not use the paired raw counts as today's baseline.

The [same calculation](https://github.com/SSFSKIM/Palladion/blob/scratch/light-fine/perf/tools/fine/fit_maps.py) now uses two seeds at 16, 32 and 64 paths, then their two 64-path sums combined as a real 128-path measurement, against two separate high-count references. The first column of fit counts is the control that shares reflections along the first surface. The next one also uses the surface the reflected ray hit. Both have the primary base given for free. The fourth gives away the reflected hit's material and unblocked lamps as well. The two time columns refer to the **second-surface** fit, at its own traced base and its ideal primary base charged for 64 looks. As above they exclude the fit's unmeasured GPU cost.

| Frame | Paired raw | First only | Second as well | Also know reflected base | Traced base paths | Traced seconds | Ideal + looks, seconds |
|---|---:|---:|---:|---:|---:|---:|---:|
| Piano 157 | 408 | 129 | 163 | 89 | 206 | 4.06 | 3.50 |
| Piano 250 | 527 | 70 | 79 | 62 | 335 | 6.59 | 1.84 |
| Piano 400 | 137 | 33 | 37 | 29 | 94 | 1.85 | 1.02 |
| Rabbit 200 | 285 | 208 | 198 | 194 | 257 | 9.32 | 7.62 |
| Port 700 | 267 | 23 | 24 | 25 | 33 | .76 | .83 |

A reflection's own shading is not enough to explain what changes. On piano 157, knowing **what** the reflection sees cuts 163 paths to 89, while fitting the lighting there actually loses to borrowing along the first surface. None of the 25 paired counts differs by .03 paths or more when calculated again from half-precision brightness. That agreement does not validate the extrapolation. For example, on 157 the 64-path estimate was 133 before the 128-path point raised it to 163; 89% of the new work is still in tiles beyond 128. Across the five shots, the 128/64 MSE ratio for this ideal-base fit is .62 / .57 / .67 / .68 / .67, not the .50 that simple extrapolation assumes.

### Four consecutive frames

[Piano 155–158](https://github.com/SSFSKIM/Palladion/blob/scratch/light-fine/docs/doperpowers/ledgers/2026-12-28-3d-path-sample-budget/music_ne.mp4) and [port 698–701](https://github.com/SSFSKIM/Palladion/blob/scratch/light-fine/docs/doperpowers/ledgers/2026-12-28-3d-path-sample-budget/container_port_ne.mp4), slowed to two frames a second. These are the measured brightness planes at 64 paired paths. Reading order: raw, fit with its own base, fit with ideal primary base, reference. Use the **64-path** records here: at 32 the central frame had a 16-path prefix while its neighbours did not, so they skipped the final first-surface pass. The cleaner third instant at 32 is not evidence of normal flicker in a consistent implementation.

[Difference consecutive signed 8 × 8 mean errors](https://github.com/SSFSKIM/Palladion/blob/scratch/light-fine/perf/tools/fine/fit_change.py) and pool the three transitions. Values are RMS / 99th percentile of absolute change, in codes. One high-count reference is available on the outer frames, two in the centre. No neighbouring picture enters the estimator.

| Shot | Paired raw | Own base | Ideal base |
|---|---:|---:|---:|
| Piano | 1.25 / 4.11 | 1.14 / 4.06 | 1.07 / 3.80 |
| Port | 1.05 / 3.22 | .75 / 2.42 | .73 / 2.37 |

At native size, both reduce grain without broad travelling patches. In the piano, narrow strings still shimmer and reflected stripes on the smaller black dampers break up. The central three strings brighten and the nearer black faces gain stripes **in the reference too**. On the port the hoist, road and fine container edges retain some sparkle; the large pale uprights are quieter. The ideal base shows no obvious temporal advantage over the fit's own base in either clip. **These are paired runs**, not motion evidence for the ordinary wide fit with an independent 64-look base; the latter has only stills. Four frames cannot establish longer-term stability.

## The decision with 64 real looks

**The ideal base changed the answer.** Replace it by 64 actual primary looks from an independent run (`15647`, seed three, 128 members at two per look), keeping the ordinary light paths and first-surface patch fit. On piano 250 the 48-path promise becomes **170**. The 64 looks are traced measurements of base quality; charging them at raster prices is already optimistic. It gives a raster estimator the tracer's lamp and glint behaviour for free.

| Frame | Ordinary paths | Shared, own base | Shared, 64 real looks | Shared, ideal base | 99.9th with real looks at 64 paths |
|---|---:|---:|---:|---:|---:|
| Piano 157 | 249.7 | 98.4 | 93.9 | 75.6 | 15.5 |
| Piano 250 | 300.9 | 174.5 | 169.9 | 47.5 | 17.1 |
| Piano 400 | 83.2 | 49.3 | 47.0 | 22.7 | 12.6 |
| Port 700 | 181.2 | 20.3 | 18.5 | 16.5 | 6.8 |
| Rabbit 200 | 173.5 | 144.6 | 148.5 | 115.9 | 12.4 |

Continuous counts as above. All five map results agree with the tracer owner's within printing precision; recomputing from the saved brightness planes moves each by under .011 paths. For 82–96% of projected work on the piano the tiles need more than 64 paths. A **fixed** 64-look base need not improve at all as continuation count rises. Treat even the table's real-look count as a favourable projection, not convergence evidence.

**Time comparison used for the decision.** This time choose from whole work sizes per tile (4, 8, 12, 16, …, 4096), not continuous counts. Thus these times are higher than in the earlier table; compare only within this one. The last two columns allow more looks, counted *in addition* to the looks inherent in the paths. A raster view covers every pixel; traced looks can be chosen per tile. All are projected seconds per frame on an L4 at 1080p, before the estimated .05 s of sharing work.

| Frame | Current | Shared, own base | Best uniform raster mix (extra views) | Best per-tile traced mix |
|---|---:|---:|---:|---:|
| Piano 157 | 7.80 | 3.02 | 2.91 (0) | 2.70 |
| Piano 250 | 9.88 | 5.55 | 4.89 (256) | 3.51 |
| Piano 400 | 2.50 | 1.39 | 1.37 (0) | 1.07 |
| Port 700 | 6.22 | .60 | .61 (0) | .56 |
| Rabbit 200 | 8.60 | 7.14 | 7.41 (32) | 6.77–7.07 |

The **own** column uses measured own-base errors. The two **mix** columns model how error changes, so even zero extra views need not give the same answer. The starting 64-look error B in a tile is the positive part of the *mean* of `MSE(real looks) − MSE(known base)` at 16, 32 and 64 paths. It is not a difference of RMS errors or a sum of three separately clipped values. Price n paths and l extra looks with `MSE(known, n) + B × 64/(n+l)`. No accelerated power law for evenly distributed samples was assumed: the earlier comparison used a reference overlapping the low-count samples. The [independent check](https://github.com/SSFSKIM/Palladion/blob/scratch/light-fine/perf/tools/fine/fit_mix.py) interpolates the product of path count and MSE, solves for the minimum extra looks at each path count, then rounds up to the available look counts. It reproduces the original grid search.

**Check on attributing error to the base.** If K is the known-base estimate, L the real-look estimate and R the reference, the excess squared error is `(L−K)² + 2(L−K)(K−R)`. The cross term need not vanish when changing the guide changes the fit. The signed excess was negative in 12–36% of tiles. Taking the floor at zero after averaging gives 1.69 / 4.23 / 1.87 / .75 / 2.21 codes RMS. Using the actual squared picture difference `(L−K)²` instead gives 1.68 / 4.25 / 1.87 / .81 / 2.49. That changes the best traced mix by at most .04 s outside the rabbit; the rabbit range above spans both estimates. It changes no decision.

Even the per-tile traced mixes on the piano take **7.28 s against 20.17 s** for one of each frame, more than a third before filter time. The port needs no extra looks. Its estimated .60 s plus .05 s is comfortably below a third of 6.22 s. The motion evidence shows no obvious broad pumping over four frames, but does not certify the ordinary fit at a lower sample budget. That distinction is why sharing remains an option to test, not a replacement for the exact picture.

### Reproduction

The tracer owner's map generators are in `perf/tools/shared-light/` at `eba3e68fa8` on `c12/mirror-always`: `table1.py`, `decide.py` and `table3.py`. The paired runs used jobs 14935 and 14942 with adjacent frames 14861 and 14865, then map jobs 17307–17309 and 17517. The [CPU programs](https://github.com/SSFSKIM/Palladion/blob/scratch/light-fine/perf/tools/fine/fit_batch.py) require NumPy, SciPy and, for motion, Pillow. Use the `.told` files from the diagnostic branch above with their matching `.frame` files. Under `ROOT`, `t/` has piano 157, `tB/` the other four, `tC/` the adjacent piano/rabbit frames, `tE/` the adjacent port frames and `tD/` the second references. Names are `SCENE-FRAME-s1-16.told` and similarly for s2, `ref-4096`, `s10-4096` or `ref-2048` or `ref-1024`. For the component bounds, place the separate diagnostic's five `-s1-1024.told` files under `tP/`. The data themselves are not checked in. From `perf/tools/fine`, with `OPENBLAS_NUM_THREADS=1`:

```
python fit_smoke.py
python fit_parts.py ROOT
python fit_batch.py ROOT basis 64 s1 2
python fit_batch.py ROOT scores 16,32,64 s1,s2 2
python fit_extra.py ROOT 32,16,64
python fit_ratio.py ROOT 32,16,64
python fit_motion.py ROOT s1 64,16 1
python fit_play.py ROOT drawn_and_strange_ne 200 64
python fit_play.py ROOT container_port_ne 700 64
python fit_maps.py MAPS
python fit_mix.py MAPS1 MAPS3
python fit_review.py MAPS1 OUTPUT_DIRECTORY
python fit_change.py PAIRED_PICTURES music_ne 155 4 64 PIANO_PANELS
python fit_change.py PAIRED_PICTURES container_port_ne 698 4 64 PORT_PANELS
```

`MAPS` is the tracer owner's archive of ordinary or paired 8 × 8 error maps and picture planes; `MAPS1` is the ordinary archive and `MAPS3` the ordinary paths with 64 independent primary looks. In `PAIRED_PICTURES`, combine the centre frame's paired maps and the other three frames' corresponding picture planes. The review script uses Pillow 10.1 or newer. After frame, seed, count and method the score columns are raw 99th and 99.9th, adjusted 99th and 99.9th, signed mean, standard deviation and ideal adaptive count. On the outer motion frames there is only one reference, so no adjustment. The final motion argument writes comparison panels for inspection.
