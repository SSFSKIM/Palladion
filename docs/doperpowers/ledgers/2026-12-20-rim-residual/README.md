# Does keeping several ordered backgrounds repair the two rim failures?

Same W-3d 320 f31→32 population as [the transfer](../2026-12-20-rim-transfer/RESULT.md).
The prior arm chose a largest-area path on every paid complement
pose, yet sometimes discarded nearly half the background. Do not
change its sampling clock, wet/sphere split, eligibility, wave or
sphere light. Change **only the transmitted complement** and test
whether an independent pose classifier is needed. This does not
correct secondary edges outside the sampled sphere rim.

## Arms and controls

Use the frozen driver at `dfdb6b564` through its namespace close.
All 377 active pixel-frames are discovered from R15 alone; the
391-site reference rim and 360 pairs only define scoring. Each
slice carries both endpoints. All 14 missed pixel-frames and
329 outside-rim neighbours keep the four fixed rays.

1. **Fixed**: original four full stacks. **Centroid**: the prior
   split including its virtual background lookup. Reproduce
   `bb32f4938:docs/doperpowers/ledgers/2026-12-20-rim-transfer.counts`,
   including f31 (182,120) and f32 (198,126) where present.
2. **Quad**: [quadrant residual](residual.h) at `d45f073ed` on
   every active pose. One existing lane per quarter. With sphere S,
   wet mask M and wave opacity α, assign each quarter the positive
   mass ∫(1−S)(1−αM). This is its area minus its sphere area minus
   α times its wet but uncovered area. At every positive mass, use
   that lane's full ordered suffix to opacity **ignoring draws 5
   and 6**, even if a fixed shot would stop at the sphere. Weight
   and sum in scene light. Recompute and charge the original ball
   and wave terms, never subtract a full unweighted ray or shade a
   constant floor. A completely exposed uniform square reproduces
   the fixed *background*, not necessarily the fixed wave.
3. **Adaptive**: [classifier](flag.h) at `4442d8c6e` before either
   estimate. Use Quad on flagged poses, Centroid otherwise. It uses
   no rays or reference input. Cancel oriented internal edges
   within a signed draw, test unmatched segments against the pixel,
   and flag ambiguous depth ranges across draws. Real seams,
   occluded edges and loose depth bands can overselect. No threshold
   based on the severity or location of either failure.

The [audit](verify.h) independently bisects the ordered reference
fragments into quarters at the eight poses. Check each transmitted
mass against the corresponding clipped fan result. Half L1 between
signed-path histograms is measured **before** averaging over poses,
then shutter weighted and summed, not averaged over slices.
It is not colour error. Report virtual samples lacking even local
support. A real exposed-lane estimate must still handle varying
radiance within a path. Keep both spatial quadratures and the
original 192 temporal midpoints.

## How to read a slice

- [Scores](report.h): `fixed`, `centroid`, `quad`, `adaptive`
  are against ordered M192 after film. Suffix 8 means against
  clipped R15; suffix B means isolated scene-linear **background
  contribution** against clipped R15, already transmission weighted.
  Pair errors difference the two signed errors. For each field
  sum raw SSE over slices and take sqrt(sum/(3·sum n)); take maxima
  by value with location. `over1` counts pixel misses above one
  rounded code in the same arm order. `quadVsC`, `adaptiveVsC`
  and `adaptiveVsQ` give better,worse,maxLoss by peak to 1e−6.
- Keep the prior varying/stable groups. A pair may vary on an
  unchanged neighbour; varyCutPairs requires an active varying
  endpoint. ChangePairs compares dominant exposed signed paths
  across M192 where both exist. A third of a pixel in a secondary
  stack is not a switch of dominant path at every sample.
- Signal confusion tables count flags against reference diversity.
  Pose: >1 signed exposed order with area >1e−9 at that R15 node.
  Site: >1 order over either clock on an active site, flag at any
  R15 pose. Pair: either end varies, either active end flagged.
  ChangedDominant is on pairs with an exposed path at both ends.
  PermutedOrSide compares order/orientation changes of the same
  unsigned multiset on active sites. These are different targets.
  The `detail` fields e0/e2/e3/e4 remain the previous driver’s
  diagnostics. `revision` error2/error3 are Quad/Adaptive signed
  film errors; quadTransmitted lists transmitted path masses,
  unlike unattenuated suffix8 and suffix192.
- Sum activeFixed, activeWithSplit (Centroid), residualStandalone
  under allQuadrants, and adaptiveStandalone as **alternative**
  work totals, not cumulative. The last already includes the
  selected quadrant work and the unselected centroid work.
  Count the corresponding mask splits, gate, geometry and sorting.
  The flag makes an independent collection for instrumentation;
  it uses the same face list and could share collection, not the
  subsequent scan, sort and tests. The per-frame discovery and
  coverage census repeat for slicing. Fixed-only controls and
  projected references are not candidate work.

## Reproduction

One serial TU under the coordinator guard, fresh private scratch
as TMPDIR. As before, slices are START COUNT, zero-based in sorted
(x,y) order; only pool disjoint PASS slices. The one include rewrite
below disambiguates the two same-named pairs of gate/light headers
in the extracted source. Keep the include search order.

```sh
set -eu
s=docs/doperpowers/ledgers/2026-12-20-sphere-transfer
r=docs/doperpowers/ledgers/2026-12-20-rim-census
t=docs/doperpowers/ledgers/2026-12-20-rim-transfer
b=docs/doperpowers/ledgers/2026-12-20-rim-residual
w=perf/tools/w3d/src/w3d.cpp
sed -n '22,76p;92,180p;374s/\[&\]/[]/;374,386p' "$w" > "$TMPDIR/geometry.inc"
sed -n '239,294p' "$w" > "$TMPDIR/draws.inc"
sed -n '1,126p' "$s/study.cpp" > "$TMPDIR/sphere_base.inc"
sed -n '1,20p' "$r/study.cpp" > "$TMPDIR/rim_base.inc"
sed -n '17,18s|#include "|#include "../2026-12-20-rim-transfer/|;1,146p' "$t/study.cpp" > "$TMPDIR/transfer_base.inc"
c++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off \
  -I"$r" -I"$s" -I"$t" -I"$TMPDIR" "$b/study.cpp" -o "$TMPDIR/residual"
"$TMPDIR/residual" 0 30
```

The last line is the first slice only. Remaining prior slices were
30 110, 140 110 and 250 110.
