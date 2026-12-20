# Does 4K delivery cost transfer from illustration to native 3D?

**Prospective development comparison, not yet a result.** The previous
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
