# Pay for distinct responses across a shutter

[First moments](../2026-12-20-classroom-moments/RESULT.md) won
on RMS but replaced 2,009 fully measured later poses with point
samples. The entire excess over the cap came from **local**
concentration. This study tries to keep that coverage by sharing
lighting evaluations across the exposure, not by discarding thin
fragments or borrowing samples from a neighbouring pixel.

Private CPU study of [NovaZeeke's Japanese Classroom](http://www.blendswap.com/blends/view/75940)
via [Benedikt Bitterli](https://benedikt-bitterli.me/resources/),
[CC BY 3.0](https://creativecommons.org/licenses/by/3.0/). Keep the
full credited conversion and licence from `01fd2283d` with the
geometry and the AgX notice with its assets. No change to defaults,
clock, native sampling, transport model, support or picking.

## One candidate, R15pool

Keep all four ordered opening hits, depths, individual shades
and 1/60 weights. At the remaining seven R15 poses, each weighing
2/15, use [batched row spans](BATCH.md) and the previous independent
cone/face solver. [Plan](schedule.h) **after** visibility:

1. Use the [response key](PIVOT.md) for every surviving part.
   It preserves independent mesh edits. Same key and identical
   normalized view, or a constant key, need one shade. No colour,
   target flag, projected reference or history enters selection.
2. If these exact groups fit the 28 later slots, stop. Otherwise
   count distinct keys. When these fit, keep all measured coverage.
   Merge different views of the **same lit key only until the budget
   fits**. Choose the least increase in mass-weighted squared chord
   distance: for clusters of mass a,b and mean unit-ray vectors u,v
   (means not renormalized), use ab/(a+b) times |u−v|². This is
   the exact within-cluster variance increment by expanding the
   squares, not a BRDF error bound. Evaluate at the normalized sum,
   retaining the first member's oriented normal. Break ties in
   pose/part order. This stage is approximate even for dielectrics.
3. If even one slot per distinct key cannot fit, pay for four ID
   rays per later pose. Test the 128 possible fallback masks,
   always including any empty solver return. Cost is four slots per
   reverted pose plus one per distinct key still represented.
   Among feasible masks minimize total **unrepresented area**:
   per reverted solved pose, 1 − Σ min(area of face, fraction of
   lanes hitting face). This is total variation for two unit-mass
   distributions; it bounds the missed mass of any union of faces,
   not changes of view or film response. Ties prefer fewer reverts
   then smaller mask. Reuse paid hits for these four-ray shades;
   regroup retained parts and apply the same view rule. No splitting
   a pose into arbitrary retained and discarded owners.
   [Controls](controls.h) exercise shared keys, compulsory decline,
   unequal masses and competing feasible masks even if this shot
   never needs the last resort.

## What is measured

- [Evaluation](evaluate.h) charges `poolRays` including opening,
  compulsory fallback and any ID probes. `poolDemand` includes
  opening in full per-owner, exact-only, and maximum paid slots.
  Overflows are site counts; compulsory and reverted count poses,
  separately. `maxMin` is the maximum one-per-key requirement on
  exact-overflow sites only (0 if none). `poolWork` counts key
  builds, key comparisons, exact joins before rescheduling, view
  joins, exhaustive pair tests, eligible distances, moved records,
  mask and face tests. Variance and unrepresented area are in
  later-pose units before multiplication by 2/15. Greedy search is
  cubic worst case. No hardware speed claim.
- `peakStore` covers the allocated seven-pose owner vectors and
  their slots for one endpoint. `peakScratch` prices the local
  schedule including hit arrays, loss table, raw, mask, exact and
  paid group capacities. These are partial live payloads, not
  process peaks. Exclude allocator metadata, reallocation transients,
  cameras, input BVH and audit-only data. See the batch bill for
  the separate row queue; its one-pose output becomes part of
  the endpoint store, not another permanent copy.
- Full old solver, centroid tag and pivot checks, previous R15 and
  R15mom comparators, projected area, M192, unlimited owner and
  exact-only reshades and illumination controls are audit, not
  available as inputs to scheduling. `illumination` compares a
  changed spectrum at the **paid representatives** only. A changed
  light direction invalidates grouping as well as the light cache.
- [Scores](compare.h) keep prior matched cohorts and raw conventions
  (component SSE/peak@x,y/number above one rounded level; RMS =
  sqrt(SSE/(3n))). TargetJump eligibility comes from old U8 and
  reference support, not any contender. Also include whole union,
  old and new fallback and approximate-site slices (either endpoint).
  Frame 59 belongs to two transitions, not two independent frames.
  Complete runs assert both previous controls including 912f03bd3
  paid counts, budget reversions and edit SSE/peak. Witness records
  store mass / original RGB / coral RGB / rounded edit RGB. Bit j
  denotes a reverted later pose.
- Split spatial error by telescoping **displayed** estimates starting
  with clipped R15: `opening` substitutes the four opening rays;
  `centroids` uses all measured owners (forced lanes on geometry
  refusal); `fallback` reverts the new optional masks; `same`
  coalesces identical responses; `views` joins unequal views.
  `oldFallback` is the previous fork from unlimited centroids,
  not an extra term. Add signed vectors to common timing error,
  not RMS. `rounding` additionally counts even one-level changes
  per endpoint against the preceding arm. No result here bounds
  error for shadowed, textured or animated materials.

## Coordinator reproduction

Fresh private staging; from source repository:

```sh
set -eu
p=docs/doperpowers/ledgers/2026-12-20-classroom
git archive "$PIN" "$p" "$p-clock" "$p-space" "$p-moments" "$p-pool" cpp/render/frame/colour | tar -x -C "$ROOT"
git archive 01fd2283dc6a3cd4e1f4551232de73a8c041cbac perf/c11/library/classroom | tar -x -C "$ROOT"
```

From staged root with private TMPDIR, previous guarded serial CPU setup:

```sh
set -eu
p=docs/doperpowers/ledgers/2026-12-20-classroom
python3 -I "$p/fixture.py" perf/c11/library/classroom > "$TMPDIR/room.txt"
c++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off \
  "$p-pool/study.cpp" -o "$TMPDIR/pool"
for f in 58 59 65 77 89; do
  "$TMPDIR/pool" pair "$f" 0 2048 < "$TMPDIR/room.txt"
done
```

Keep all pair output. Identical synthetic controls need keeping once.
