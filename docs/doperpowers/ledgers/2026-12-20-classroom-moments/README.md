# Spending up to 32 shades on visible face moments

The [previous stencil comparison](../2026-12-20-classroom-space/README.md)
improved static edges but hurt most moving wall tests. This candidate
measures moving **coverage before shading**, rather than choosing more
positions. The trade is additional geometry work, storage and a different
quadrature for lighting. Fewer shades do not imply lower cost.

Private CPU study of [NovaZeeke's Japanese Classroom](http://www.blendswap.com/blends/view/75940)
via [Benedikt Bitterli](https://benedikt-bitterli.me/resources/),
[CC BY 3.0](https://creativecommons.org/licenses/by/3.0/). Keep the
credited conversion, modifications and entire original licence from
`01fd2283d:perf/c11/library/classroom` together, and the AgX notice
beside the colour assets. No native, clock or authored settings change.

## Alternative work bills

Both arms use the [same R15 clock](../2026-12-20-classroom-clock/README.md)
and fixed four opening rays with **unchanged** lane order, face,
depth, shade and 1/60 weights. Each later pose has total weight 2/15.

- R15: 28 more standard rays and 28 shades per exposure.
- R15mom: [independent cone queries and per-face subtraction](GEOMETRY.md)
  for all seven later poses. Spend one representative per visible
  triangle (including a slot for visible sky); the triangle may have
  many disconnected pieces. The flat face normal, material and view
  direction at its conditional centroid define the shade. **Do not**
  use the nearest face at that location. No centroid visibility query
  or oracle result enters the estimator. Charge all discovery, order,
  clipping and moment work, even when reverting to four standard rays.
- [Budget](budget.h): each pixel-exposure starts with four reserved
  slots per pose. Accept complete sets of 1…4 first, banking the
  difference. Spend that credit on larger sets, smallest count first
  then earliest pose. This maximizes the number of solved poses for
  these prices, not necessarily image accuracy. No set over 22 can fit
  (six other later poses each need ≥1). Empty or unaffordable sets fall
  back **in full** to four lanes. No borrowing from another pixel or
  frame. No target/material test or error estimate in selection.
- `plan` includes byte counts for seven-pose queues (vector objects
  and actual owner capacities, excluding allocator and transient clip
  storage), maximum per-site calls, budget declines and rescued >4
  poses. Compare these with `momentGeometry`, fixed and fallback ray
  bills, and `light` counts. Sky uses a slot, not a BRDF evaluation.
  Candidate albedo changes use the existing full-precision response
  with arbitrary positive weights; the old integer numerator format
  applies to fixed only. [Illumination changes](ILLUMINATION.md) have
  a separate cache and independent within-arm reshade checks.

## Distinguishing geometry from lighting

[Exposure](exposure.h) accumulates premultiplied scene light then
applies the film transform. [Matched scores](compare.h) use both
pictures and their displayed difference. See the [previous score
format](../2026-12-20-classroom-space/README.md) (SSE, peak, rounded
outliers; component RMS = sqrt(SSE/(3n))). Five previous full-pair
R15 controls remain binding. Freeze targetJump before replacing the
U8 fields. Report the entire footprint union as well as targetJump,
emergence, late and overlapping diagnostic slices: any hidden centroid,
any nonopening fallback and any banked >4 pose at either endpoint.
Witness bit j means the condition occurred at pose j. Frame 59
is repeated for transitions, not a second independent observation.

[Audit](residual.h) repeats the independent reference polygon z-buffer
at accepted poses. Compare per-face masses and first moments, reporting
the peak sum of absolute differences across owners for each. This can
catch exchanged owners even when total coverage and centre agree.
`momentCenterAudit` tests local projected depths before budgeting;
`centroidAudit` separately pays an actual nearest ray per **accepted**
representative. Neither decides admission. The latter counts how often
a naive new first hit would change target or scene light. Its peak is
the largest single part's absolute RGB error times its mass at that
pose (before shutter weight). Inspect nonzero drift or visibility
disagreement independently of the PASS line.

For R15mom, compare a chain of complete displayed estimates. Start
at R15 clipped area, then replace one contribution at a time:

1. `opening`: four opening rays instead of clipped opening area.
2. `fallback`: four rays at each declined later pose.
3. `litVisible`: replace high-order quadrature with one shade at
   each reference face centroid **not** hidden by another face.
4. `litHidden`: do the same on remaining reference faces. Their
   high-order control repeats the reference four-child fan rule.
5. `geometry`: substitute candidate faces, masses and centroids
   for reference moments. Includes any summation order differences.

Signed residuals telescope to spatial error; add common `time`
to get total. Never sum RMS. The separate negative `misassign`
compares the deliberately wrong nearest-substitution estimate with
the actual candidate, not with M192. The synthetic disconnected
strip tests show why a hidden centroid can work for affine shading
and fail for strongly curved lighting even with perfect masses.

## Coordinator reproduction

From source repository into fresh private staging:

```sh
set -eu
p=docs/doperpowers/ledgers/2026-12-20-classroom
git archive "$PIN" "$p" "$p-clock" "$p-space" "$p-moments" cpp/render/frame/colour | tar -x -C "$ROOT"
git archive 01fd2283dc6a3cd4e1f4551232de73a8c041cbac perf/c11/library/classroom | tar -x -C "$ROOT"
```

From staging, private TMPDIR, same guarded serial CPU execution:

```sh
set -eu
p=docs/doperpowers/ledgers/2026-12-20-classroom
python3 -I "$p/fixture.py" perf/c11/library/classroom > "$TMPDIR/room.txt"
c++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off \
  "$p-moments/study.cpp" -o "$TMPDIR/moments"
for f in 58 59 65 77 89; do
  "$TMPDIR/moments" pair "$f" 0 2048 < "$TMPDIR/room.txt"
done
```

Keep all pair outputs. `momentControls` and `momentWall` repeat identically.
