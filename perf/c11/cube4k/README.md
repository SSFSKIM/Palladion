# Does 4K delivery cost transfer from illustration to native 3D?

**No single multiplier worked.** On one transparent 3D shot, four
times the pixels cost **1.61×** through both file closes with redraw
and **2.52×** with cache writes. A multiplier learned from illustration
underpredicted both. Use a native 4K trial before budgeting, including
the intended cache policy and endpoint.

## Result on the replacement L4, 2026-12-21

Same boot, driver and daemon binary for both sizes, 1080p first.
Separate gates at the two pins below, one exclusive hold on
`palladion-l4-spot2`. The driver reconnected during the initial build,
before validation; no timed job was repeated. Both validation gates and
strict collections passed. All 16 takes retained. File hashes matched
across arms and repeats within each size and version. No cross-machine
pairing with the old measurements: those are forecasting inputs only.

| Receipt | Route | Original s | Edit s | Both s | Positions/s |
|---|---|---:|---:|---:|---:|
| [1080p](1080/receipt.json) | Redraw | 1.383 | 0.951 | 2.334 | 154.24 |
| 1080p | Write cache | 1.747 | 1.294 | 3.041 | 118.39 |
| [2160p](2160/receipt.json) | Redraw | 2.120 | 1.642 | 3.762 | 95.69 |
| 2160p | Write cache | 4.183 | 3.465 | 7.648 | 47.07 |

Four takes per row. Rate = 1,440 positions / sum of both file times,
including holds and startup. Not GPU throughput. The cache cost an
extra 0.694–0.720 s at 1080p and 3.733–4.039 s at 4K across the
two mirrored comparisons per size. This includes the 8.060 s take.
Both sizes had 59 adjacent source holds per file and only **one**
prior key hit on the edit. None of these holds had identical successive
decoded pictures. Cache readbacks across the pair grew from
1,998,950,400 to 7,995,801,600 bytes. The counter describes traffic,
not how much of the difference it caused.

[Prospective scores](score.json), both files, equal policy weight:

| Prediction | Redraw error | Write-cache error | Mean absolute error | Same factors from new 1080p |
|---|---:|---:|---:|---:|
| Flat | −39.76% | −59.55% | 49.66% | 49.10% |
| Area | +140.95% | +61.80% | 101.38% | 103.60% |
| Illustration | −18.78% | −30.45% | 24.61% | 24.06% |

All chose redraw (zero regret); even the best elapsed-time forecast
missed by about a quarter. Replacing the old baseline did little to
fix the miss. The factors themselves did not transfer well.

**Verification changes the budget.** Separate original-only probes
took 1.373 → 5.361 s at 1080p and 2.120 → 18.082 s at 4K from
file close clock to full verification clock (both start before Python).
One probe per size, not a paired timing. Do not add it to the table.

Validation compared each decoded version with its own staged NV12.
[1080p](1080/frames.json.gz): 10/10 windows passed, minimum plane PSNR
51.58 dB, largest code error 33. [4K](2160/frames.json.gz): 40/40,
53.69 dB, 28. These are extrema over all planes and both versions,
not a whole-file verdict or evidence of geometric accuracy.

## Question and frozen predictions

The previous
[4K revision screen](../resolution.md) measured one illustrated shot.
The [transparent cube shell](../library/cube_shell/scene.py) adds a
different origin, family and edit at that resolution, not another
independent 1080p shot. Both are six seconds long. Illustration is
360 positions at 60 Hz, with 197 prior keys hit on revision. Cube shell
is 180 positions at 30 Hz, with a light edit and only one shared key in
the [earlier 1080p run](../screen30/cube_shell.json). The point is to
challenge transfer, not to isolate the effect of family or cadence.

## Before opening either new measurement

The [CPU inventory](inputs.json) identifies the two packages, built
and verified with Linux release tools at `21b80c8b3`, schema 33.
Use the same staged input and both package hashes for the two extents.
Do not use prior serialized packages. The [forecast](forecast.json)
uses only the earlier files. Recompute it with:

```sh
tools/env python3 -B -m perf.c11.cube_transfer
```

For each of four clocks (original and edit, first for redraw and then
for write-cache), start with the earlier cube measurement at 1080p.
Apply three factors: **flat** (1), **area** (4) and **illustration**
(the matching 2160p / 1080p mean time in the [illustration
archive](../illustration-delivery.json)). Do not pool policies or
files into one multiplier. With four takes per policy the median of the
two mirrored means equals the mean of all four. Include slow takes.

| 4K prediction, seconds | Redraw original | Redraw edit | Redraw both | Cache original | Cache edit | Cache both |
|---|---:|---:|---:|---:|---:|---:|
| Flat | 1.343 | 0.923 | 2.266 | 1.751 | 1.342 | 3.094 |
| Area | 5.373 | 3.692 | 9.065 | 7.006 | 5.369 | 12.375 |
| Illustration | 1.802 | 1.254 | 3.056 | 2.684 | 2.635 | 5.319 |

Primary test: signed relative errors (predicted − measured) / measured
for **original plus one edit through file close**, with mean absolute
relative error over the two policies. Original and edit scored separately
as well. All three historical predictions choose redraw; success alone
cannot establish a policy selector. Report regret in seconds, withholding
the winner and regret if the two mirrored differences span zero. A
forecast tie chooses redraw. No threshold for success.

**Matched diagnostic:** apply exactly the same three factors to the
*new* 1080p clocks instead of the old ones. This separates a stale
baseline from a bad size multiplier. The rule, not these diagnostic
numbers, is frozen before both runs. Do not refit on 4K.

## Measurement contract

On `palladion-l4-spot2` run 1920×1080 then 3840×2160 on one boot,
driver and daemon binary. Keep `master-1080p`, one shutter step, and
hardware HEVC at both actual output sizes. This tests native size,
not the separate `master-4k` preset. Validate then time each extent
under its own clean gate pin: `5d8204039` then `6310e9b0a`. Both
descend from the frozen forecast at `1799197bf` and change only the
check and time invocations in `ci/jobs.d/c11.toml`. The scorer checks
both pins and the order of the measured host's sitting timestamps.
A preemption invalidates the cross-size comparison. Sequential
measurements cannot exclude drift between sizes.

Rotate and reverse the two policies in eight takes at each size. A
take starts a fresh private daemon with an empty frame cache, retained
for the edit. Redraw disables disk caching, not adjacent holds. The
alternative reads and writes the disk cache on both calls. Preserve
the two files' within-take sum, stages, committed positions, route
counts and the extra verification probe outside the eight takes.
Compare decoded output with that extent's own staged NV12, including
holds, per-position peaks and temporal residuals. Never infer visual
fidelity from a comparison between different-sized pictures.

Score only strict, operator-attested collections, low resolution first:

```sh
tools/env python3 -B -m perf.c11.cube_transfer "$COLLECTED_1080" "$COLLECTED_2160"
```

Keep the [compact receipts](../README.md#archiving-a-measured-revision)
separate by extent. The score's observation digests identify them in
1080p then 2160p order.
