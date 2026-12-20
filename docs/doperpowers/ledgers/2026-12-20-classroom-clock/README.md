# Eight times during a classroom reveal

Compare three eight-pose quadratures against the same projected
space-time reference. Fixed geometry and authored camera from
[the private classroom control](../2026-12-20-classroom/README.md)
at `c3b875fc5`, 30 Hz, 1920×1080. Use **both** preselected pairs:
58→59 (938 squares) and 59→60 (905). This is an analytic CPU
comparison, not an authored clock, renderer or picking change.

[Japanese Classroom by NovaZeeke](http://www.blendswap.com/blends/view/75940),
[Mitsuba version by Benedikt Bitterli](https://benedikt-bitterli.me/resources/),
[CC BY 3.0](https://creativecommons.org/licenses/by/3.0/). Keep
the full attribution, licence and conversion notice beside the
geometry from `01fd2283d:perf/c11/library/classroom`; no geometry
is redistributed in this directory. Keep the existing AgX notice
beside its assets too.

## Why these clocks?

One exposure is the full frame [f,f+1], 23,520,000 Flicks. Use
the same four offsets at each time, with pose weight divided by
four. No new positions chosen from the reveal. [Rules](clock.h):

| Rule | Time as fraction of frame | Pose weight | Worst single-step discrepancy |
|---|---:|---:|---:|
| U8 (authored) | j/8 | 1/8 | 1/8 |
| Mid8 | (2j+1)/16 | 1/8 | 1/16 |
| R15 | 2j/15 | 1/15 at opening, 2/15 later | 1/15 |

All nodes fall on integer ticks. For a unit step at arbitrary
time, discrepancy D bounds the error of the cumulative weights
on either side of each node. A node at zero can take at most D;
each of the others at most 2D. Thus 8 positive samples including
opening need D≥1/15. R15 attains that bound. Freeing the opening
gives D≥1/16 and Mid8 attains it. For a linear moving-wall ramp
the three means are .4375, .5 and 112/225. Neither result ranks
an arbitrary occlusion path, four spatial rays or nonlinear film.

[Measure](measure.h) requires the complete opening vector of four
face ordinals and depths to agree exactly. Mid8 pays another camera
and four unshaded ray queries per square; the first midpoint does
not stand in for opening. This preserves input visibility to a
pick, not a simulation of native ID buffers. Compare alternative
work bills, not their sum. The U8 replay, projected coverage,
relight checks and 192-midpoint reference are audit work.

## Reading results

Read the original [motion definitions](../2026-12-20-classroom/MOTION.md).
All estimates integrate premultiplied scene light before AgX;
the **effect** is the revised (coral) display minus the original
display. For each rule compare the original, the revision and
that edit independently. A jump is the later signed error minus
the earlier one at a fixed coordinate.

- [Comparisons](compare.h): right and left use the full footprint
  union. Jump uses that same union; targetJump retains the original
  U8 and reference support (28 / 276) even if another clock sees
  additional sites. Emergence requires M192 empty → positive.
  Late means first M192 detection on the right after 7/8, a fixed
  diagnostic, **not** a new cutoff for the other rules. Never add
  the shared frame 59 twice as an independent frame.
- Total = four rays minus M192; space = four rays minus clipped
  area light at this rule's own times; time = that area light
  minus M192. The signed vectors add, their RMS need not. Fields
  are raw component SSE / peak@x,y / count above one rounded level.
  Pool disjoint slices with sqrt(sum SSE/(3·sum n)); coverage
  uses sum n. Change lines give better,worse,maximum loss@x,y
  by absolute peak residual to 1e−6. Sensitivity compares two
  spatial rules and interleaved temporal halves. It is not a
  continuous error bound.
- Reach counts sample support, changed rounded RGB, geometric
  misses and rounded edit losses separately. The old motionSupport
  lines are U8 and references only. The response bill at
  [d5f0b331b](response.h) independently accumulates the material
  derivative with white-minus-black complete shades. Its packed
  errors are against **same-clock** full reshading, not M192.
  A 16-bit response packs the exact mass numerator over 32 or 60
  and 10 bits for normalized directional gain. The clock, original
  linear exposure and sparse address are still required.
- The previousControl section is the unchanged U8 + dense
  comparator, not extra work of a single strategy. Each strategy
  has its own candidate, idOnly and response rows per pair.
  Mid8 and R15 each pay an extra 16 pose screens for validation
  of same-clock spatial error. Test runs remain serial.

## Reproduction

Coordinator only, fresh private scratch. PIN is this joint
source, ROOT a fresh staging tree. In the source repository:

```sh
set -eu
p=docs/doperpowers/ledgers/2026-12-20-classroom
git archive "$PIN" "$p" "$p-clock" cpp/render/frame/colour | tar -x -C "$ROOT"
git archive 01fd2283dc6a3cd4e1f4551232de73a8c041cbac perf/c11/library/classroom | tar -x -C "$ROOT"
```

From the staged root, with private TMPDIR:

```sh
set -eu
p=docs/doperpowers/ledgers/2026-12-20-classroom
python3 -I "$p/fixture.py" perf/c11/library/classroom > "$TMPDIR/room.txt"
c++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off \
  "$p-clock/study.cpp" -o "$TMPDIR/clocks"
"$TMPDIR/clocks" pair 58 0 1536 < "$TMPDIR/room.txt"
"$TMPDIR/clocks" pair 59 0 1536 < "$TMPDIR/room.txt"
```

One guarded invocation per pair if necessary. START COUNT can
slice the same sorted union as before. Full runs additionally
assert U8 target counts and all three target jump SSEs from
`b2fe40603:docs/doperpowers/ledgers/2026-12-20-classroom/emergence.counts`.

## Holdout

Without changing the cameras, area integration, clocks or original
58 and 59 checks, compare three disjoint later pairs beginning at
65, 77 and 89 (12-frame spacing backwards from the end of the
sweep domain). Use the full footprint union on each. The question
is whether improvements at sampled emergence survive on other
parts of the same moving shot. Compare all three candidate clocks
against M192 on each pair's common targetJump sites. These are
neither different source scenes nor an estimate of perceptual
quality on the full frame.

### Results on later motion

[Three complete holdouts](holdouts.counts), `0398f12bb`. Compare
the change in the displayed edit over each pair. RMS and peak
component errors against the 192 midpoint projection reference,
on the same target sites for each rule:

| Start | Target / all | U8 | Mid8 | R15 |
|---:|---:|---:|---:|---:|
| 65 | 771 / 979 | 2.128 / 17.466 | 1.521 / 17.526 | 1.466 / 15.813 |
| 77 | 817 / 1,031 | 2.202 / 16.061 | 1.276 / 10.001 | 1.353 / 9.854 |
| 89 | 960 / 1,144 | 1.856 / 13.948 | 1.168 / 12.555 | 1.238 / 10.649 |

R15 reduced edit RMS and peak vs U8 in all three, without
additional opening queries. Mid8 had the best RMS twice but
its edit peak on the first pair rose slightly. Both improved
whole-footprint original and revised jump RMS in all three.
None is pointwise dominant. On R15 at 65 the edit's spatial
component peaks at 15.69 levels and its clock component at
1.07; test the spatial distribution next. At the same clock
the optional 16-bit relighting response changed 368, 540 and
550 rounded pixels respectively despite continuous errors
under .125 level; do not treat this as lossless.
