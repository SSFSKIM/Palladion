# Does the port preserve the movie's motion?

The [unfiltered chapter draw](../population.jsonl) selected
`S02_Gears` and `S08_Worked` from the 14 movies of the chain-rule lesson.
No feature tag on Gears. **Development, not a holdout.** The movie
itself informed the clock, geometry and corrections. Count the two
together as one origin. Don't extrapolate their cost to a chapter or a
continuous production. Both now have executable silent ports. See
[delivery predictions](delivery.md) for why these two test different
assumptions about performance.

## A one-frame pause can matter for the rest of a shot

[The gear train](../../library/gears/source.json) takes 1,606 positions
at 30 Hz. The first cut aligned to every release play still had the
gears wrong. Simply turning since frame 633 added a step at the start of
each of 18 plays and waits where the original updater saw zero elapsed
time. By the last frame the big gear was 25.8° ahead, the small one
103.1°. [The port](../../library/gears/scene.py) subtracts those
intervals from scene time, without replaying from the beginning.

A diagnostic before and after just that change, via PDL and Hybrid64:
whole-frame ink intersection divided by union at frames 642, 1000, 1240
and 1605 rose from 0.51/0.45/0.69/0.56 to 0.95/0.91/0.91/0.92. No
masking or alignment shift. Here ink means **any RGB channel >50**,
with the movie decoded to RGB24 and CPU RGB rounded to bytes. These
four stills are not the full-shot measurement below.

The revision slows all three gears by a third. At one step all 972
positions from 634 through 1605 change keys. The edit nevertheless
shares 420 of its 1,340 distinct keys with the original. A match can
occur at another position; it doesn't imply a cache hit.

## A worked example from the same chapter

[Worked](../../library/worked/source.json) draws the derivative of
sin(x²), its graph and the envelope ±2x. The native cut preserves all
21 play starts, including the envelope label at 1443. An elastic
parallel group had pushed it 132 frames late, even with the same final
duration. The translation uses a fixed-duration animation group and
tests the actual solved starts and intermediate draws.

Only 194 positions separate the two durations. Nevertheless the movie
of Worked has **zero** broad changes against **954** in Gears. Both
ports preserve that difference. It does not imply that Worked is cheap:
an equation reveal or line moving against black may affect few pixels.

## All positions, not just the stills

[CPU movie comparison](../motion_pair.py), Linux x86-64 at engine
`729068e66`, FFmpeg 9.1. Each movie is identified by SHA-256.
Compare the native 1920×1080 luma planes to a fresh CPU Hybrid64
raster at every position, even held keys. One step over black. Convert
the premultiplied sRGB values to nominal studio-range Y′601, rounding
only the final code. The source includes compression; the gear movie
doesn't signal its matrix or range. These are diagnostics, not codec
parity or GPU results.

As in the [cadence audit](../cadence.py), count pixels changing by
≥16 luma codes. Rows in each matrix classify the reference, columns the
port: zero, below 1% but nonzero, at least 1% (**broad**). A position
names the second frame of a pair. Independently count ink at Y′ ≥60,
pooling intersection and union across *all* frames before dividing.
The worst nonempty frame and all disagreements on broad motion stay in
the record. Thin strokes make overlap sensitive to small displacements.

| Original | Broad in both | Movie only | Port only | Pooled ink overlap |
|---|---:|---:|---:|---:|
| [Gears](../../library/gears/motion.json) | 954 | 0 | 0 | 93.96% |
| [Worked](../../library/worked/motion.json) | 0 | 0 | 0 | 94.44% |
| [Recap](controls.json) | 27 | 0 | 1 | 34.44% |
| [Moving listener](controls.json) | 1,094 | 1 | 0 | 84.12% |

The last two are old 30 Hz development deliveries **rebuilt**
on this engine, not new timings or more sampled movies. Recap is
the script its [native cut](../../library/recap/README.md) has replaced
since. Motion agreement alone would hide
the poor overlap on recap. At 993 its finished card covers almost
the same number of pixels (65,075 vs 65,198) but only 31.4% of the
union is common. The peak circular cross-correlation of those binary
masks is already at zero shift; translating the whole card cannot
explain this. For gears the lowest overlap is 76.2% at
498 during the chain morph. Even the corrected cut disagrees on
64 quiet vs local transitions. No claim of visual approval, audio,
throughput or unchanged future packages. Worked disagrees on 95
quiet vs local transitions; its lowest overlap is 91.4% at 1125.

## Extending the check beyond these four

Attempted every development port in the earlier [hold audit](../holds.jsonl)
as checked in at `729068e66`. Two inputs have changed since that audit:
`physics` and `recap` use the [Noto Serif revisions](../../screen30/noto/README.md).
[Native cuts](../../library/native-cuts.md) have replaced nine of the
scripts since.
The reference movies are unchanged. [Eleven of twelve built](controls.json),
18,494 positions. The missing one, `flask` (1,520 positions), failed
at build: the pressure gauge's DecimalNumber follows an unanimated
tracker and the SDK generated an invalid constant glyph choice of −1.
This is an input gap on this build. No replacement scene, and no
silently substituting a literal for a following number.

Of 2,426 broad changes in the eleven reference movies, 2,419 were
broad at the same positions in the ports. There were four extras.
But the moving listener and standing wave supply 2,189 of those 2,426.
Seven of the eleven match movies in the unfiltered development
**population**, not the draw. On those seven alone, 226 of 231 broad
changes match, with two extras; four of the seven have none in either
version. In `linearity` the port drops below the broad threshold at
527–528 and 1018–1020 despite 98.91% pooled ink overlap. The high
pooled ratios in `standing_wave` and `projectile` did not exclude local
differences either: in the fades arrowheads came off their shafts, and the
ball reappeared at the other end of its path.

After the [library setup](../../library/README.md), replay with the
local reference set (`$REF` contains the chapter directories):

```sh
tools/env cmake --build --preset release --target pld-picture-pairs
M=source/media/videos/scenes/1080p30
tools/env python3 -B -m perf.c11.panel.motion_pair "$REF/calcab-u3c01-chain-rule/$M/S02_Gears.mp4" gears
tools/env python3 -B -m perf.c11.panel.motion_pair "$REF/calcab-u3c01-chain-rule/$M/S08_Worked.mp4" worked
tools/env python3 -B -m perf.c11.suite --edits gears worked
```
