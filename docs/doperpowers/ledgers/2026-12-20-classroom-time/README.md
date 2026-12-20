# Eight colour poses when picks have their own clock

Once [all eight poses use area](../2026-12-20-classroom-opening/RESULT.md),
timing dominates this edit. Compare three familiar quadratures
without choosing times from geometry or fitting a table to the
reveal. Measure linear luminance as well as displayed images.
Ask whether the midpoint rule's guarantee on a step survives
smooth specular motion, narrow pulses and successive frames.

Private analytic CPU study, opaque 3D only. [NovaZeeke's Japanese
Classroom](http://www.blendswap.com/blends/view/75940), via
[Benedikt Bitterli](https://benedikt-bitterli.me/resources/),
CC BY 3.0; retain the credited conversion with the original licence
and modification notice from `01fd2283d` and the AgX notice with
its assets. No change to authored clocks, overlays, renderer or
device settings. These probes are not hardware timing.

## [Rules](quadrature.h) and falsifiers

Full frame, 23,520,000 Flicks. All colour weights are positive,
normalized and independent of the frame number.

* R15: 2j/15 with weights (1,2,…,2)/15. Keeps a colour pose at
  opening. Mid8: (j+½)/8, equal weights. Eight positive atoms
  with step-CDF error ≤D each carry ≤2D; a constrained opening
  atom carries ≤D. These two rules attain the respective minimax
  step errors 1/15 and 1/16. This says nothing about several
  edges or nonuniform luminance within a face.
* GL8: Gauss–Legendre on [0,1], symmetric nearest-tick rounding.
  The unrounded rule integrates polynomials through degree 15.
  Check all 16 monomials after rounding. Concentration near the
  endpoints buys smooth accuracy but can leave longer central
  intervals completely unsampled.
* [Controls](controls.h): integrate squared CDF discrepancy across
  all step phases. Also test unit-range cosines (1+cos(2πft))/2
  at 7½ and 8 cycles/exposure. Both integrate to ½. R15 sees
  only crests at 7½, Mid8 only troughs at 8. Repeating either
  stencil is not an antialiasing guarantee.
* `timeWall`: continuous exposure of a translating half-plane
  with [the same 88 normals and four signed velocities](../2026-12-20-classroom-space/VALIDATION.md).
  Exact instantaneous area from the uniform-sum CDF; split at
  every sample-pose and continuous knot. Four-point Gauss on each
  interval integrates squared piecewise cubic error in real
  arithmetic. Entries are sum of phase integrals / better,worse
  orientation counts vs R15. Check R15 totals against the previous
  moments time-only integrals. The reported midpoint loss is an
  observed probe with both signed errors, not a supremum.
* [Glint stress](GLINT.md): independent synthetic visibility and
  metal highlight. Distinguish merging views from sampling time.
  Its roughness-weighted diagnostic does not select scene shades.

## [Scene comparison](exposure.h)

[Opening picks](PICKS.md) are four ordered unshaded rays per site,
not the first colour node or an inference from positive area. Run
once per endpoint, charge equally to each arm even for R15. Check
every face and binary64 depth bit against the previous traversal.

All arms use the same [batched geometry](../2026-12-20-classroom-pool/BATCH.md)
and [response classes](../2026-12-20-classroom-pool/PIVOT.md).
Accumulate part area times node weight (expressed in units of 2/15
for the shared reducer). Coalesce identical responses, then merge
unequal views of the same key only when the exposure exceeds 32
slots. **Require full coverage and ≤32 slots on every site.** No
point-sample rescue, dropped owner, or assumed slot sharing across
pixels. An infeasible input fails this experiment. No scheduler mask
search here, so `maxMin` and mask counters are unused. `peakScratch`
covers the per-site group vector and capacity; `peakStore` the eight
pose outputs together, not input geometry or audit-only data.
`colourArm` precedes each arm's work and verification bills. Prior
per-site cone replay, unlimited and exact-only shades, independent
illumination edits, clipping references and dense timing are controls.

## [Scores](compare.h)

Use the same full unions and targetJump eligibility as the earlier
studies. R15 must reproduce paid slots, target count, SSE, peak
and rounded outlier count from `e288125d0`. Mid8 must reproduce the
clipped time-only edit SSE and peak in `e89882c5e` and `8b610dcdb`.
Those earlier midpoint results using **four lanes** are not the
midpoint area strategy measured here. Frame 59 is intentionally
repeated between transitions. Compare reveal (58,59) separately
from later pairs (65,77,89).

- `timeScore`: raw RGB component SSE/peak@pixel/rounded errors
  above one level; RMS = sqrt(SSE/(3n)). Base and coral are
  displayed pictures. Effect is their displayed difference.
  Signed jump error = later error − earlier error. Total compares
  paid arm to M192, space to same-time clipped area, time compares
  that area to M192. The even and odd references use each half of
  the 192 interleaved poses; sensitivity, not uncertainty bounds.
- `linearY`: pre-exposed scene-linear Y = .2126R+.7152G+.0722B
  of integrated premultiplied light, **before** AgX and background.
  In order: original, coral, signed edit. Each field SSE/peak@pixel;
  scalar RMS = sqrt(SSE/n). This is a relative luminance measure,
  not a perceptual distance or display-code luma.
- `vsR15`: better,worse,max loss@pixel for absolute errors on
  the same site, RGB peak deadband 1e−6, base Y 1e−10. Keep the
  largest regressions even for a better pooled result.
  `timeWitness`: mass / base Y,coral Y / base RGB / coral RGB /
  rounded edit RGB. `anyMergedJump` is the union of sites with an
  unequal-view merge on any arm at either endpoint.

## Coordinator reproduction

From the source repository into fresh private staging:

```sh
set -eu
p=docs/doperpowers/ledgers/2026-12-20-classroom
git archive "$PIN" "$p" "$p-clock" "$p-space" "$p-moments" "$p-pool" "$p-time" cpp/render/frame/colour | tar -x -C "$ROOT"
git archive 01fd2283dc6a3cd4e1f4551232de73a8c041cbac perf/c11/library/classroom | tar -x -C "$ROOT"
```

From staging, private TMPDIR, same guarded serial CPU execution:

```sh
set -eu
p=docs/doperpowers/ledgers/2026-12-20-classroom
python3 -I "$p/fixture.py" perf/c11/library/classroom > "$TMPDIR/room.txt"
c++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off \
  "$p-time/study.cpp" -o "$TMPDIR/times"
for f in 58 59 65 77 89; do
  "$TMPDIR/times" pair "$f" 0 2048 < "$TMPDIR/room.txt"
done
```

Keep complete outputs. Repeating `timeControl`, `timeWall`,
`pickControls` and the twelve `glint` rows need saving only once.
