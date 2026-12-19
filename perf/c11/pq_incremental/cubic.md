# A pre-strip support test for the archived cubic overlays

**Keep the equal-ends comparison; bound the changed Direct fills in
both axes.** In the captured math play **all 2,337 paths contain
cubics**. The line-only specialization at d4507e353 declines all
15 groups. Allowing curves but keeping full rows costs 84.75 MB of
history and tile maps per group. Keeping the horizontal bounds
too, aligned to whole 64-wide strips, brings that to **20.20 MB**.
A different matching strategy matters less on this capture.
This is a source-derived comparison using the archived inputs,
not a new execution of CompositeFrame, a speedup or a GPU result.

## One small fixture to take forward

[Two isolated blinks](cubic_blink.tsv), no package, parser or asset
download needed. Each row gives one actual expanded fill from
5197ba019 `spikes/s1/data/W-math.pdl` (node and path indices coincide).
The coordinates are the original binary32 values written in decimal.
Use each row separately, in a three-step input with just that draw
at the middle position and **empty opening and closing lists**.
This is an extraction from consecutive captured frames, not the
entire picture and not authored shutter timing.

* Frame and frame_size 1920×1080; empty 3D scene, one sentinel camera,
  restrict true, source Tier0, standard four sample positions,
  Hybrid64, width 64. No overlay header. Generated Path32, verbs
  Move, Cubic, Line, Cubic, Close. NonZero, Direct affine
  (1,0,0,−1,−960,540); the unit-scale pixels transform cancels it
  exactly. Solid straight RGBA (187,187,187,255)/255, opacity 1,
  entity node+1. Both paths were derived from strokes **already**
  expanded by the capture; do not stroke them again.
* Expected control: line-only nonlocal, 132,710,400 B run slot.
  Removing only the verb restriction: both cover [880,896), 480
  active groups, 1,966,080 B run slot. Candidate: 2296 spans
  [576,640), 16 groups; 1090 reaches x=1215.7445, so the one-pixel
  guard crosses into the next wide tile: [1152,1280), 32 groups.
  The TSV gives half-open **8×8 group** ranges and total B including
  maps. Check the actual inverse-map entries, not just the count.
  (635,886) and (1214,886) respectively are inside the middle ink.
  Opening IDs are still zero. A proof using only endpoints fails.
* For a full comparison use the same frame with the general fold.
  Compare every packed half outside the candidate union to opening,
  then the final picture and opening IDs to general. No such run
  was made here. Preserve the existing ragged-height and unknown
  source controls in `cpp/render/regions/tests/context_test.cpp`.

## Replay all 15 groups

[Private test adapter](cubic_lift.h) for the above lift; source-only,
not compiled here. Read `5197ba019:spikes/s1/data/W-math.pdl` once
with `palladion::perf::pdl::read` (link `pld_perf_pdl` and `pld_scene`).
SHA256 c6bedefdd8654f3697d0107c9461a20a6fdc47306cd764f98747ad28cb61bbc7.
Call `palladion::pq::math_group(file, first)` at each first column
in [cubic.tsv](cubic.tsv); use `scene::validate_description(*d, 8)`
before comparison. Read `active8` only as the **XY candidate** target,
not an expectation on the locked baseline. For an independent fresh
control, `pdl::frame(file, first+k, 1.f)` sends all slots to Tier0;
its zero paints disappear at prepare. Compare the corresponding raw
opening IDs too. The older `c16551c37:cpp/render/overlay2d/tests/wmath.h`
uses one description per position and retains inactive slots; direct
grouping of those steps compares to `all_slot_ends8`, not `active8`.
The fixture constructs descriptions before any proof or raster count.

## What was counted

Read the PDL metadata and path arrays from Git, with the layout in
`5197ba019:spikes/s1/common/PDL-FORMAT.md`. Same 120 positions and
groups of eight as [mixed](mixed.md). No N1 shutter description was
recorded by that capture. The comparison therefore specifies a
**lift**, not a claim about which records a current authoring package
would emit. Use the fixture's transform, each path's original verbs
and points and its own solid paint. All local and group transforms
are identity, all node opacities 1, group opacity either 0 or 1.
Keep only live nodes, in file order, 8,814 occurrences; dropping the
others preserves the Tier0 program (`strips.cpp:580`). Use the raw
node index + 1 for ID, not the live rank.

At d4507e353 `cpp/render/regions/src/composite.cpp:27–96,304–344`,
with a varying overlay, at least three steps and the above gates:

1. Refuse any step header. Compare opening with every later list.
   Strip an equal prefix then suffix by non-ID colour encoding.
   For this lift equality is equal verbs, points, rule and colour,
   not equal node number (12 repeated values). Every one of the
   105 live-list comparisons has prefix 32, suffix 0. The first
   unequal middle fails the Direct/generated/non-stroke/line check
   on a Cubic. Dense follows; this arm does **not** scan all points.
2. For the Y-only price, retain the same middle and union the
   inclusive transformed control ranges from both sides into 8-row
   bands. The PDL boxes matched extrema of the supplied controls;
   the renderer doesn't get those boxes for free. Every group marks
   [96,176) and [304,912), 86 of 135 bands. No hull across the gap.
3. For XY use the same Y marks and set wide columns from
   floor((minX−1)/64) through floor((maxX+1)/64) inclusive,
   intersected with the raster. Compute bounds outward, e.g. in
   binary64 from placed floats. A u32 mask per band suffices here:
   540 B. OR each column range into every covered band. Emit the
   maximal horizontal runs per band to the existing Region union,
   so `lower` needn't revisit thousands of input boxes. No change
   to the general state, executable or consumer indexing.
4. With a fixed view and no backdrop exceptions there are N=32,400
   groups. For K active, the **varying** local slot is
   64 × max(1,64K) B, plus 4(N+K) B of Stream maps. Compare to
   dense 132,710,400 + 4 B and decline on no saving. This is not
   the old 32-byte baseline plus exceptions. Union any real view
   changes before pricing; a full view removes this opportunity.
   Common uniforms, graph allocation rounding and alignment excluded.

[Counts](cubic.tsv). Totals for 15 groups, 486,000 group positions:

| Source policy | Active 8×8 | Mean slot + maps B |
|---|---:|---:|
| d4507e353 general fallback | 486,000 | 132,710,404 |
| Admit cubic controls, Y only | 309,600 | 84,753,600 |
| Same comparisons, X and Y | 73,440 | 20,203,200 |
| Prior CPU Y5 changes, not a pre-strip proof | 6,025 | — |

Thus curve admission saves 47.96 MB and retaining X another **64.55
MB** on average. With all eight overlay inputs present, the shader's
held return before Y5 means one full last read plus seven reads of
the active area (`shaders/regions/compose.slang:147–156`): 68,272,128 B
mean at K=4,896 vs 265,420,800 B full. No credit for skipping strips,
producer writes, final composition, opening IDs or backdrop work.
The prior CPU oracle is an aggregate floor only: the archive does
not contain per-pixel masks with which to check spatial inclusion.

Price the proof too. 3,570 end comparisons including failed probes,
8,712 middle visits with 791,736 control points and 372,777 verbs.
**Avoid re-walking opening geometry.** Collect the seven opening
middle index intervals, merge only overlapping or adjacent intervals
and visit their union once. This costs no cross-pose identity test.
Here every pair trims exactly 32 leading draws and zero trailing
draws; one walk of each live list after draw 32 (zero-based index
32 included) gives 4,974 visits, 456,588 points and 32,082 band ORs.
If the same source slot's bound is additionally computed once per
group, 2,934 slots and 371,762 points, 17,160 band ORs and 1,784
horizontal runs before vertical merging. This latter saving requires
tracking repeated sources, not just matching paint IDs. Existing
lowering and the scan of all N map entries still apply. TSV columns
after first frame give live visits and points, distinct middle
slots and points per group, band ORs and spans under that reuse,
then K, total bytes, two representation controls and the old CPU
changed-block count from [mixed.tsv](mixed.tsv) field 5.

Representation matters. If the synthetic lift instead retains all
2,337 opacity slots, equal ends can enclose many inactive paths.
Unmodified ends + XY gives 104,536 groups and **44,542,396** control
visits without deduplication. Comparing corresponding slots and
marking only opacity switches (same path, either side active) gives
66,136 groups, 662,064 control visits counting one per switch, but
245,385 slot comparisons for a plain full zip. That's only 2.00 MB
less mean history than live ends + XY and requires fixed alignment.
Don't assume that representation for real changing-length lists.

## Why the horizontal omission is conditional

These are two different proofs. Restrict the X refinement to the
above Hybrid64 configuration, finite valid generated fills, normal
IEEE arithmetic as built by Tier0, tolerance .05, and **all placed
control coordinates within ±2048**. The capture fits (x 178.64 to
1711.45, y 98.57 to 955.60). Fall back to full width for a Y-bounded
fill outside this subset. Retain the original refusal for missing
support, changed strokes/resources, unknown producers and headers.

* **Y is an actual bucket bound.** `cpp/curve/src/flatten.cpp:128–185`
  grows Bounds with transformed input controls, including Quad/Cubic.
  `cpp/render/tier0/src/strips.cpp:173–211` clips row membership to
  that bound. Use padded HA = 4 ceil(H/4); y=62 at H=61 can affect
  row 60. Include the bucket at an exact maximum even for horizontal
  edges. No appeal to an ideal Bézier hull is necessary for Y.
* **X must cover all touched columns.** At these magnitudes a
  second difference is ≤8192 per component. The step formula
  (`flatten.cpp:20–34,73–88`) needs fewer than 420 steps, no
  recursive split. The chosen float t lies in [0,1]; compare to
  the convex sum at **that t**. In the nonnegative Bernstein
  weights and each term's path to the final sum, even counting
  the rounded 1−t three times, fewer than 16 float roundings
  contribute. With u=2⁻²⁴ the absolute error is bounded by
  2048 × 16u/(1−16u) < .002 px plus negligible underflow.
  This is an absolute sum bound, not relative accuracy after
  cancellation. Chords use actual endpoints. For a clipped
  nonhorizontal piece the double interpolant at either end lies
  between segment endpoints up to roundoff: the y fraction is
  in [0,1], so even a large slope multiplies back to at most
  the endpoint span. Float narrowing and the ±.01 column test
  (`strips.cpp:214–280`) fit comfortably within the pixel guard.
  Horizontal edges use endpoint floors. Keep the entire affected
  64×4 tile, hence the dispatch class of every unmarked wide tile.
* **X must also rule out a final gap Fill.** At an untouched tile
  strictly left of the guarded range there is no prior crossing.
  At one strictly right, all piece deltas have been applied at
  the gap test, including pieces wholly off-window left (j1=−1,
  event at 0). A skipped piece with j0≥WA cannot exist when a
  raster tile remains to the right of the guard. In particular
  do **not** remove off-window edges before making this argument.
  Hybrid64 `gap_filled` reads bit 0 of Wm[0], not the accumulated
  analytic area (`strips.cpp:318–361,373–387,491–498`).
  For the first pixel row of this strip, each directed segment
  contributes the difference of its endpoints' indicators of
  being above/below the sample threshold, by the same half-open
  sample range in both directions. Clipping y to the pixel row
  preserves this predicate; a shared endpoint gives identical
  local y and sample comparison. Horizontal and zero-length
  edges contribute zero. The sum telescopes to zero on each
  contour because flatten closes at Move, Close and end, including
  implicit closes. Zero survives even modulo the bit-plane counter.
  Thus neither NonZero nor EvenOdd fills the exterior gap. This
  is **not** a proof for floating analytic winding. An off-left
  rectangle enclosing part of the raster still marks its full
  interior up to its right edge; a wholly off-left closed path
  has no residual winding. Never skip the interior between edges.

With no unmatched draw able to touch, classify or emit in a retained
wide tile, the [ordered projection argument](projection.md) applies.
Do not crop production strips or drop prior winding from a marked
tile. This proof only informs the consumer's union.

## Dense controls

The two other [archived series](halves.md) are flattened inputs, not
evidence about isolated layers. Neither is a reason to expand the
scope of the fixture. The source metadata already gives a full-height
negative: in the illustration, changing group 1 moves the first
sky rectangle spanning y=−120..1200; in synthetic fade it moves
a grid of verticals spanning −67.5..1147.5. Group 1 changes at
the first pair of every eight-frame group (also the four-frame
illustration tail); the ranges still cover the height. A changed
cubic also lies in each middle (original nodes 2 and 1037
respectively). A full-width Y proof remains dense even after lifting
the verb restriction. The sky bounds cover the width as well.
No XY percentage is inferred for the synthetic field. A changing
transform alone is not a claim that every pixel changed.

Keep the locked line-only baseline. The next comparison that could
justify integration is the extracted blinks and the entire 15-group
lift against the fresh general oracle, **including** an off-left
closed contour, a straddling contour and the padded bottom edge.
Then measure proof overhead plus fold on actual shutter inputs;
PDL metadata alone cannot decide native time or incidence.
