# Recap: one film, two clocks

[`scene.py`](scene.py) anchors the 18 observed play starts in frames,
preserves the release spans and ends at 1,439. The [movie and
edit](source.json) are the reference. The layout, pulse and closing hold
are [checked](test_recap.py) against observations of the movie. The output
is silent. No SDK clock emulation, recorded pose table or new speech is
needed.

It is a [native cut](../native-cuts.md): it took the place of a script
timed by Manim's frame clock, called the *original* here, which is in
`60c9de8e6` under the same path. Records made up to then mean the original
by `recap` and this script by `recap_native`; the library takes both names
for this one. The two have the same text revision. Timings of the original
are not timings of this one: never pool them as repeated measurements of
the same pictures.

## What the clock changed

Only taking the clock out of the original increased its duration from 1,439
to 1,445 positions in [C3's migration check](../../../../docs/doperpowers/ledgers/2026-12-20-p1-c3-native-cuts.md#timing-edits-and-clock-migration).

[Linux release comparison](comparison.json) on the schema-34 SDK at
`729068e66`. At one step the native cut differs from the original at
**108 positions**. So do their revisions. All differences lie inside
the three actions whose durations in the original were not integral frame
counts: [528,556), [628,668) and [678,718). The first position of each
action is excluded at one step but differs at eight (111 positions).
The original sampled the fractional span. The native cut interpolates
over the whole solved span. A matching start and end need not mean a
matching trajectory.

At every changed one-step key the CPU 1080p transparent overlay also
changed. Comparing the raw float RGBA bytes gives a maximum of **2,676
changed pixels** at one position. Counts summed over the 108 positions
are 150,328 for the films and 149,946 for their revisions. The probe
skipped positions with matching keys. This measures neither perceptual
impact nor the device's output.

Yet the **cost predictors for the text edit** agree across clocks:
762 positions change at index [677,1439). With one step the edit shares
450 distinct keys with its own first film and adds 306; at eight steps
it shares 452 and adds 329. Matching these counts does not transfer
the original's file times. Keep the input digest with future
measurements.

Since `86cfc0a22` this script fills the five rings itself when the card
dims, as the movie does: the SDK stopped doing it. The comparison is of
the script before that.

## Reproduce

```sh
tools/env cmake --build --preset release --target palladion palladiond pld-ir pld-picture-pairs
tools/env python3 -B perf/c11/suite.py --edits recap
# Needs both scripts and both clocks, so in a checkout of 60c9de8e6 or before:
tools/env python3 -B -m perf.c11.cut_compare recap_native
```
