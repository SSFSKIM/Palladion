# One film, two clocks

This native cut is an alternative to the [historical recap](../scene.py),
not another chapter. Both stage the same text revision. The [movie and
edit](../source.json) remain the reference; the original script and all
timings previously obtained from it are unchanged. Never pool the cuts
as repeated measurements of the same pictures.

Removing only the historical clock increased the duration from 1,439
to 1,445 positions in [C3's migration check](../../../../../docs/doperpowers/ledgers/2026-12-20-p1-c3-native-cuts.md#timing-edits-and-clock-migration).
Instead, [the native score](scene.py) anchors the 18 observed play starts
in frames, preserves the release spans and ends at 1,439. The layout,
pulse and closing hold are checked against the same movie observations.
The output is silent. No SDK clock emulation, recorded pose table or
new speech is needed.

## What changed

[Linux release comparison](comparison.json) on the schema-34 SDK at
`729068e66`. At one step the new original differs from the old at
**108 positions**. So does the revision. All differences lie inside
the three actions whose historical durations were not integral frame
counts: [528,556), [628,668) and [678,718). The first position of each
action is excluded at one step but differs at eight (111 positions).
The old clock sampled the fractional span. The new animation interpolates
over the whole solved span. A matching start and end need not mean a
matching trajectory.

At every changed one-step key the CPU 1080p transparent overlay also
changed. Comparing the raw float RGBA bytes gives a maximum of **2,676
changed pixels** at one position. Counts summed over the 108 positions
are 150,328 for the original and 149,946 for the revision. The probe
skips positions with matching keys. This measures neither perceptual
impact nor the device's output.

Yet the **cost predictors for the text edit** agree across clocks:
762 positions change at index [677,1439). With one step the edit shares
450 distinct keys with its own original and adds 306; at eight steps
it shares 452 and adds 329. Matching these counts does not transfer
the historical file times. Keep the native input digest with future
measurements.

## Reproduce

```sh
tools/env cmake --build --preset release --target palladion palladiond pld-ir pld-picture-pairs
tools/env python3 -B -m perf.c11.cut_compare recap_native
tools/env python3 -B perf/c11/suite.py --edits recap_native
```

Use `recap_native` as an explicit replacement for `recap` in a revision
plan. The library census still defaults to the historical version and
refuses to count both in one selection. The comparison needs both clock
implementations and is reproducible at the recording commit even after
the old clock retires.
