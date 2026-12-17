# Stored-pose eligibility: real groups, wrong motion for the x integral

**Keep the illustration's ordered affine groups as a distinct candidate;
do not use either sequence to justify a horizontal exposure path.**
The previous [rigid](rigid.md), [phase](phases.md) and [dwell](dwell.md)
probes imposed motion on a single frozen picture. The following audit
uses the sequences' own stored placements.

## Findings

* **Illustration.** The 50 used groups coincide at frame zero. All 50
  have different full tracks and different relative placements at
  **every** one of 59 transitions. Each is one contiguous draw interval;
  there is no A,B,A order fragmentation. Every one of the 593,245
  adjacent draw pairs changes scale. Even the minimum relative scale
  change is nonzero (about 1.77×10⁻⁵). The largest absolute viewport
  displacements per step in x and y are about 2.72 and 2.27 px.
  These are not the synthetic 8.5 and 127.5 px horizontal legs.
* The globe, group 4, draws [257,4668) zero-based, is a substantial
  coherent unit: **4,411 draws, 321,515 control points** versus
  10,055 and 430,635 in the file. In the flat model, of 26,064,886
  centres touched across 60 poses, 4,885,593 are cut by a later
  opaque draw. Of 21,179,293 surviving, 21,173,901 have no other
  surviving non-sky class. Yet this leaves 257,718 alone spans;
  the visible support reaches 24 pieces on a single row. Occlusion
  can remove entire rows as well as split spans: raw/visible row
  counts 45,212/38,947. Across the whole flat shot, 46,529,387
  centres overlap distinct non-sky groups before cuts, 532,004
  after. A further 4,011,218 have sky plus non-sky participation
  (not necessarily disjoint from those mixed centres).
* The **source** is quite different: 4,890 gradient draws, 4,722
  under clips and 10,053 under filters (overlapping counts); 692
  solid and unclipped, **none** solid and outside all layers.
  The globe has two gradients, 4,410 clipped draws and 4,411 under
  filters. Flat support and colour cannot price the original.
* **Math.** 47 always-on nodes and 2,290 switches, no group movement.
  196 visibility classes split into 404 ordered runs; 123 classes
  recur non-contiguously. Across 119 adjacent pairs, all 6,044
  continuing draws are static; persistence is broken into 273 runs
  by 2,687 entries and 2,689 exits. At centres the first opaque
  draw resolves all 14,168 multi-class overlaps to one class.
  This says nothing about partially covered boxes.
* Distinct-node geometry matches are a poor motion oracle. Of
  21,764 possible nonidentity affine links, 21,686 are ambiguous
  at one or both ends. A run of four already appears from f0,
  ordinals 4→5, **inside the always-on prefix**. Matching the
  same repeated design to its neighbour would manufacture motion.
  With persistent anchors fixed there are only 78 x translations,
  no other pure translations and 28 other nonsingular affine links.
  The longest moving run is three draws, not a whole scene.
* Test those 78 links for persistence by joining endpoint active-list
  indices across frames. Allow same-node holds, require each width
  w block contiguous and all w shifts equal at both ends. Check unique
  predecessor in this restricted graph. Even allowing holds, a single
  draw moves at most four times in one chain (two consecutive), a
  pair or triple **only once**. Three horizontal pairs on two frame
  transitions include the two subpairs of the sole triple (f81→82).
  Maximum absolute step for either wider block is 0.21875 px. The
  singleton maximum is 193.75 px: an inferred match is not a measured
  trajectory. Three widths each examine 6,122 links including holds;
  a synthetic chain checks restart, hold and unequal displacement.

## What can be identified

Inputs: both **complete** 1920×1080 PDL1 files from `5197ba019:spikes/s1/data`.
See `spikes/s1/common/PDL-FORMAT.md` at the same pin. All draw-local
matrices, paths and paints are stored once. Only the group matrix and
opacity vary by frame. These are analyses of those records, not of a
ScenePackage. In particular:

* W-math, `workloads/src/manim.rs:95–137` under that spike: an ordered
  merge of lists of Cairo draws. Groups encode binary presence of
  identical items. A different item may be the same moving object.
  Conversely a recurring glyph need not be the same object.
* W-illus, `workloads/src/illus.rs:33–40`: generated parallax, not
  recorded animation of a production scene. At integer frame f, use
  t=f/59, scale 1+0.035dt around (960,700), x offset −90dt and
  optional sinusoidal y offset. Depth d is group-specific. Test the
  **stored** float placements, not an ideal shared camera inferred
  from that formula. Use [the flat reader](coverage.h) only for
  the diagnostic. It uses mean stop colours and folds layer opacity;
  it drops isolation, clips and filters. Separately reread the
  original 64-byte node records with a stack of ancestor flags.

Two detectors, neither of which sorts the draws into new paint order:

1. Refine group classes at every stored pose on the prior class and
   six matrix values plus opacity. All initial matrices are identity
   here. Hence a shared placement times per-group fixed base matrices
   would imply equal matrix sequences. Split a class at every foreign
   draw. A common visibility sequence is not frozen ink if it switches.
2. On each adjacent pair, split at appearance/disappearance or a
   different relative motion; ignore draws absent at both poses.
   Check positive uniform scale plus translation and binary opacity.
   For successive scales a,b and translation vectors u,v, key the
   relative placement by (a,b,av−bu) in common units, divided by
   the gcd. Checked dyadics (scale ×2²⁴, translation ×2⁵⁰), signed
   128-bit intermediates; no pixel epsilon. A change of scale is not
   a translation even for a tiny draw. Viewport component maxima
   evaluate the affine displacement at both ends of each axis for
   **every** active relative transform, not at tracked material points.

For math also try to disprove the negative by recovering correspondences
from geometry. Search all distinct-node pairs on each neighbouring pair of
active lists. Require the same solid RGBA, fill rule, verb sequence and
ordered control count. Local and group matrices are identity and draw
opacity one, checked. Fit a nonsingular affine transform from a
noncollinear triple and verify **all** controls exactly, including
Bezier handles. Input ×2²⁷ checked integral and smaller than 2³⁹ in
magnitude, so differences fit 40 magnitude bits and products of three
with sums fit signed 128 bits. Reduce the full transform by gcd. Count
longest equal-transform **diagonals** (consecutive draws in both lists).
Separate the permissive search from just exits to entries between
the same two persistent draw anchors. Also count diagonals unique
at both ends within the search. These tests concern frozen ordered
paths, not equivalent regions after changing segmentation, cyclic
start points, curve approximation or a new stroke expansion.

## Occlusion diagnostic

At each stored pose, use the earlier 0.05 px flattening and 1/1024
snap **after** placement. Generate one row event per edge crossing,
using top-inclusive bottom-exclusive and left-inclusive fills at
pixel centres. Sweep nonzero/even-odd winding for each draw, then
visit the active draws front-to-back. Stop attribution at the first
individually opaque Q24 paint. Keep the rest for raw support counts.
Count distinct classes, not number of overlapping paths. A,B,A
re-entry is counted separately. “Live” is structural: a paint can have
zero final colour impact even when not cut. Check one varying site per
frame by direct ray winding against all transformed edges, plus empty
final stacks and whole-frame accounting. Synthetic controls cover
exact affine recovery and perturbation, ambiguous matches, equivalent
relative motions with different bases, order re-entry and opaque cuts.

Skip flat draw 0 in the class overlap statistics as the most favourable
control: the unfiltered mean sky is a constant opaque backdrop over
the observed viewport (check opacity and presence on every centre
interval). Report separately where sky participates. This is not
a licence to remove the original gradient. Spans are contiguous
horizontal runs per class, accumulated over rows and frames. “Alone”
means no other non-backdrop class survives at that **point**.
No centre result certifies a pixel box, let alone a swept footprint.

## Discovery is not visibility

For full tracks the illustration takes 3,060 group records (85,680 B),
25,109 ordered-key comparisons and one 10,055-draw scan. A frame-local
class refinement needs a group label per slot and a dictionary no larger
than the group count. No pairwise geometry fitting is needed. For the
adjacent census, the simple implementation reads 6,018 group records,
21,402 relative-key comparisons and 593,245 draw references. With fixed
membership it could instead pre-index the ordered runs. A separate
ancestry pass reads all 10,159 node records including the layer markers.
The math full-track pass reads 23,520 groups and scans 2,337 draws.
Its extra correspondence search scans the draw list for each pair,
tests 643,727 active pairs, 655,815 verb comparisons and 789,523 point
checks including self-tests, with a 343,957 × 16 B integer point copy.

By contrast, **measuring** the illustration's visible centre support
takes 40,908,589 flattened edges, 34,907,692 row events, 398,860,544
sort comparisons and 143,685,831 active visits (including hidden
draws), plus class list comparisons. Peak line and bin vector capacity
12,102,016 B is not total memory. Work counts omit e.g. tree allocation,
active-set comparisons, control checks and output. No speed inference.
Do not do this pass just to decide whether a common transform exists.

## What would establish exposure eligibility?

A draw count is not an adoption rate. A 60 Hz PDL supplies placements
at integer indices; it does not supply the requested shutter, its
time weights or an interpolation contract. Even identical endpoint
transforms are consistent with a hold and with a large out-and-back
move. For instance, a 1-pixel white square on black returning to
its original position after a 2-pixel horizontal excursion has
identical endpoints to a hold, but leaves the opening pixel black
for half of a uniform out-and-back shutter. Likewise a foreground
occluder can enter and leave between endpoints. The illustration
generator explains the stored samples; continuing its formula to
real time would be a new experimental assumption and would still
include scale.

A decision about [rigid exposure](rigid.md) would need:

* A representative denominator of actual requested frames, shutter
  intervals and publication/revision counts. For the existing discrete
  renderer, exact sample Flicks, weights and evaluated states suffice
  to **audit those samples**, not to substitute a continuous integral.
* Stable ordered membership and layer ancestry, frozen local geometry
  and ink, actual clip/filter/opacity and backdrop values, and the
  common placement law over **the support of the shutter**. To use
  the continuous primitive, certify x-only constant-speed legs with
  their durations, reversals and holds, including the numerical domain
  where paths are frozen. A list of decomposed frame endpoints does
  not certify that. The [easing model](dwell.md) is an approximation.
* Either an isolated constant backdrop for that whole footprint, or
  proof that no varying foreign paint can contribute through it or
  over it, including newly exposed edges, box support and filter aprons.
  The flat centre counts below are not that proof. Independently
  averaging layers cannot generally preserve their shared visibility
  or the nonlinear decode of the finished pixel.
* Only then compare amortized costs with fresh evaluation and finished
  output reuse. Include identification, invalidation, build, residual
  interleaved work, storage and publication. No such timings here.

## Reproduction and output

Untimed guest probes, [probe.sh](probe.sh) with the same fixture archive as
[the initial study](README.md). [eligibility.cpp](eligibility.cpp)
at `b6ae8771c`, [chains.cpp](chains.cpp) at `1e5ac334d`. The first
control failed at `f9c6dc6bf`: scale 4 times 2²⁴ hit a strict <2²⁶
precondition. Widened to <2²⁷; all products still fit. A separate
chain entry point at `3a26887a2` collided with C++20 std::identity;
renamed and reran (unused shared run function warning). Only successful
runs below. For spans the order is raw / live / alone. Class numbers
are local to each input. The math correspondence counters reproduced
on the second invocation.

```text
math frames 120 fps 60 points 343957
source nodes 2337 pushes 0
group slots 196 initial classes 2 full classes 196
source draws 2337 linear 0 radial 0 clip 0 filter 0 anyLayer 0 solidUnclipped 2337 solidNoLayer 2337
used 196 wholeRuns 404 split 123 fixed 47 switching 2290 moving 0 largestClass 0 group 0 interval [0,32) members 47 points 1793
largestClassSource draws 47 linear 0 radial 0 clip 0 filter 0 anyLayer 0 solidUnclipped 47 solidNoLayer 47
adjacent viewport maxAbsDX 0 maxAbsDY 0 minAbsScaleChange 0
adjacent liveBoth 6044 static 6044 xOnly 0 otherTranslate 0 scale 0 enter 2687 exit 2689 classes 119 min/max 1/1 runs 273 splitClasses 119 longest 32
identification trackReads 23520 trackKeyCmp 161697 drawScan 2337 adjacentGroupReads 46648 relativeKeyCmp 146 adjacentDrawReads 278103
math latticePoints 343957 degenerate 0 selfControlVisits 343957
anyDifferentNode same 2618 x 3886 otherT 476 affine 17402 stepsMoving 119 ambiguousMovingEdges 21686 longestMoving 4 fromFrame 0 ordinals 4/5 maxX 4 maxMovingUniqueRun 3
exitEntrySameGap same 0 x 78 otherT 0 affine 28 stepsMoving 50 ambiguousMovingEdges 28 longestMoving 3 fromFrame 81 ordinals 454/268 maxX 3 maxMovingUniqueRun 3
search candidatePairs 643727 verbChecks 655815 basisTrials 167763 controlsInclSelf 789523 notSameGap 24276
centre blank 246695154 one 2136846 mixed 0 beforeCutMixed 14168 reentry 0 peak 1 skippedDrawCentres 209089 skyLive 0 skyWithOthers 0
centre summedClassArea 2151014 summedLive 2136846 mostLive 0
class 0 raw 1038840 live 1024829 alone 1024829 below 0 above 0 both 0 hidden 14011 spans 184320/183946/183946 rows 74880/74880 peakPieces 16 reentry 0
diagnostic poses 8814 lines 733895 events 844556 peakEvents 8042 peakBinLineCapacityBytes 203480 sortCmp 3510047 intervals 832204 activeVisits 436374 listCmp 53283 directSites 120
flat frames 60 fps 60 points 430635
source nodes 10159 pushes 52
group slots 51 initial classes 1 full classes 51
source draws 10055 linear 2741 radial 2149 clip 4722 filter 10053 anyLayer 10053 solidUnclipped 692 solidNoLayer 0
used 50 wholeRuns 50 split 0 fixed 0 switching 0 moving 10055 largestClass 4 group 4 interval [257,4668) members 4411 points 321515
largestClassSource draws 4411 linear 0 radial 2 clip 4410 filter 4411 anyLayer 4411 solidUnclipped 1 solidNoLayer 0
adjacent viewport maxAbsDX 2.72339 maxAbsDY 2.26535 minAbsScaleChange 1.77439e-05
adjacent liveBoth 593245 static 0 xOnly 0 otherTranslate 0 scale 593245 enter 0 exit 0 classes 2950 min/max 50/50 runs 2950 splitClasses 0 longest 4411
identification trackReads 3060 trackKeyCmp 25109 drawScan 10055 adjacentGroupReads 6018 relativeKeyCmp 21402 adjacentDrawReads 593245
centre blank 39170584 one 84713412 mixed 532004 beforeCutMixed 46529387 reentry 0 peak 2 skippedDrawCentres 493515013 skyLive 43181802 skyWithOthers 4011218
centre summedClassArea 243845015 summedLive 85777420 mostLive 4
class 4 raw 26064886 live 21179293 alone 21173901 below 2841 above 2551 both 0 hidden 4885593 spans 267167/256640/257718 rows 45212/38947 peakPieces 24 reentry 0
diagnostic poses 603300 lines 40908589 events 34907692 peakEvents 586026 peakBinLineCapacityBytes 12102016 sortCmp 398860544 intervals 10414429 activeVisits 143685831 listCmp 250442030 directSites 60

math latticePoints 343957 degenerate 0 selfControlVisits 343957
anyDifferentNode same 2618 x 3886 otherT 476 affine 17402 stepsMoving 119 ambiguousMovingEdges 21686 longestMoving 4 fromFrame 0 ordinals 4/5 maxX 4 maxMovingUniqueRun 3
exitEntrySameGap same 0 x 78 otherT 0 affine 28 stepsMoving 50 ambiguousMovingEdges 28 longestMoving 3 fromFrame 81 ordinals 454/268 maxX 3 maxMovingUniqueRun 3
width 1 inspected 6122 holds 6044 xEdges 78 affectedPairs 49 maxMoveStepsInclHolds 4 endFrame 92 firstDrawAtEnd 394 maxConsecutive 2 equalDx 2 peakOut 1 maxAbsStep 193.75 pointsOnMovingEdges 2027 maxPointsOnEdge 101
width 2 inspected 6122 holds 5771 xEdges 3 affectedPairs 2 maxMoveStepsInclHolds 1 endFrame 17 firstDrawAtEnd 741 maxConsecutive 1 equalDx 1 peakOut 1 maxAbsStep 0.21875 pointsOnMovingEdges 349 maxPointsOnEdge 133
width 3 inspected 6122 holds 5498 xEdges 1 affectedPairs 1 maxMoveStepsInclHolds 1 endFrame 82 firstDrawAtEnd 268 maxConsecutive 1 equalDx 1 peakOut 1 maxAbsStep 0.21875 pointsOnMovingEdges 146 maxPointsOnEdge 146
```
