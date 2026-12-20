# Does opening colour have to come from the pick rays?

[The previous pool](../2026-12-20-classroom-pool/RESULT.md) left
a timing-dominated reveal (starts 58, 59) and an opening-dominated
later sweep (65, 77, 89). Test both, without moving any pose.

Private analytic CPU study, opaque 3D only. [Japanese Classroom by
NovaZeeke](http://www.blendswap.com/blends/view/75940), via [Benedikt
Bitterli](https://benedikt-bitterli.me/resources/), CC BY 3.0. Retain
the complete conversion, licence and attribution from `01fd2283d`
and the AgX notice beside its assets. No native, overlay, pick
policy, authored setting or clock changes.

## Separate the measurement from the budgeted strategy

1. **pool**: reproduce the previous f9450f8e8 estimates. Four
   opening nearest queries **and** four shades, then ≤28 later
   slots. Preserve the original full-pair [checks](controls.h)
   including fixed R15, prior moments and prior pool.
2. **hybrid**, diagnostic only: hold its later light fixed. Before
   film, subtract opening stencil light and add the independent
   clipped opening integral, both weighted 1/15. This direct
   counterfactual isolates placement from budget reallocation.
   The reference integration is not a candidate and is not free.
3. **area** (R15area): independently trace four **unshaded**
   opening rays. Verify all four face ordinals and depths against
   pool in order. No hit, material or target flag from these rays
   guides the colour schedule. Solve batched coverage at the opening
   too. Pool over all eight poses with **32** slots, counting
   sky. The first pose contributes 1/15, later poses 2/15; halve
   the opening part's mass **and** direction sum in later-pose units.
   No area split may be silently reverted at opening. Stop the
   comparison if opening geometry fails or no such schedule fits.

[Scheduling](../2026-12-20-classroom-pool/schedule.h) retains the
same exact classes, then the same greedy within-key view joins.
Only later poses are eligible for budget fallback. An opening
class shared by later poses still costs a slot after reverting
those later poses. Test this, and a 1:2 mixed direction, before
loading the fixture. Merging across changed views is approximate;
the illumination control compares only with the paid representatives.

## Reading [the report](compare.h)

- `openingScore`: component SSE/peak@x,y/count >1 rounded, RMS
  sqrt(SSE/(3n)), coverage uses n. As before, compare the original,
  coral and displayed difference on the same U8-or-reference
  targetJump cohorts; also retain footprint-union, emergence,
  late and diagnostic slices. Jump = later signed error minus
  earlier one. Pair 58 and 59 share an endpoint.
- pool, hybrid and area are measured against M192. Time is clipped
  R15 − M192. Space is area − clipped R15, consisting of centroids,
  any later mask fallback, exact grouping and unequal-view joins.
  `openingChange` = hybrid − pool. `vsHybrid` = area − hybrid:
  this includes opening centroid quadrature and all rescheduling
  differences. Norms of signed terms need not add. `change`
  compares peak pixel errors of area vs pool (better,worse,max loss).
  Witness entries give mass/base RGB/coral RGB/rounded edit RGB.
- `instant` compares just the opening stencil and clipped opening
  as pictures, **before** shutter weighting. A positive-area target
  with no lane hit is not a picking bug; preserving returned picks
  need not preserve the corresponding colour bias.
- `priorAndSharedLater`: previous arm and the seven common geometry
  batches per endpoint. `separateOpening`: incremental opening
  batch followed by **replacement**, not additional, full schedule,
  ID, extra fallback ray and shading bills. The seven later part
  buffers are moved into the comparison, not recomputed or copied.
  Use both discovery bills but only the second scheduler, ID rays,
  extra rays and paid shade totals for R15area. `peakStore` there
  already includes all eight poses. `openGroups` counts any paid
  groups containing opening (opening inserted first), `reducedWithOpening`
  only those with unequal views; `reducedMetal` counts all reduced
  metallic groups. Geometry replay, tag probes, owner and exact
  controls, reference quadrature and independent relighting are audit
  work. Fewer shades would not establish a speedup.

## Coordinator reproduction

Fresh private staging, source repository:

```sh
set -eu
p=docs/doperpowers/ledgers/2026-12-20-classroom
git archive "$PIN" "$p" "$p-clock" "$p-space" "$p-moments" "$p-pool" "$p-opening" cpp/render/frame/colour | tar -x -C "$ROOT"
git archive 01fd2283dc6a3cd4e1f4551232de73a8c041cbac perf/c11/library/classroom | tar -x -C "$ROOT"
```

From staging with private TMPDIR, same guarded serial CPU setup:

```sh
set -eu
p=docs/doperpowers/ledgers/2026-12-20-classroom
python3 -I "$p/fixture.py" perf/c11/library/classroom > "$TMPDIR/room.txt"
c++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off \
  "$p-opening/study.cpp" -o "$TMPDIR/opening"
for f in 58 59 65 77 89; do
  "$TMPDIR/opening" pair "$f" 0 2048 < "$TMPDIR/room.txt"
done
```

Keep complete outputs; repeated synthetic controls need keeping once.
