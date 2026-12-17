# Shutter sampling across a sharp Screen label

Private numerical study, not a change to I4, Y5, the renderer, a gate,
opening-time picks or defaults. Screen text stays in front; the moving
3D slats occlude the wall, **not** the label. This is a different problem
from an in-world card that a mesh can occlude. No device timing or visual
viewer study. The numbers below are temporal error signals, not attention
or visibility thresholds.

**Static 2D coverage can be retained, but static shading need not follow.**
Make all shutter locations fit in one 2D pattern. Retain one full-coverage
result and exact point labels. On the fast HDR track, comparing only the
active labels in consecutive steps as today gives a persistent dark error.
The most promising low-work numerical option is to compare the complete
32-location field while still using only the four active weights for each
pose. This is a **possible different sampling contract**, not an equivalent
optimization. A fixed, full-run pattern remains a necessary control.

## Why the previous layout was insufficient

The [previous mesh study](../projection/README.md) has a strong reflected
pattern. Its 32 projected positions have distinct 64-strata rows and columns
but collide in the 8×8 cells. The repository's actual Tier 0 `make_pattern`
refused position 16. Instead assign one shift to **each sign quadrant for
each orientation**, permuting the odd sub-strata within each half-axis.
Among 2,048 deterministic candidates pick by the previous moving half-space
and strip criterion, without fitting to the label or scene. With offsets
in 1/64 pixel and x reflected before shifting at zero-based steps 1, 2, 4, 7:

    u:   3 -7  7  1  5 -1 -3 -5
    v:  -5 -3 -1  7  3 -7  5  1

One call to `make_pattern` accepts the union. Check every recovered point
against the requested position, not just the mask size. It does not follow
that today's four-bit producer, strips, shaders or raster keys accept a
32-position pattern. Spatial coverage changes too. The sampled worst single
edge error of the **64-point** pattern rises from .04379 for S1 to .05903.
On the previous translating strip control, adjacent error RMS was .1414
stock, .0524 previous reflected, .0598 shared reflected. All have four
active lanes at eight poses.

## Model and controls

- A 40×14 crop with disjoint white H, subscript 2 and O strokes at noninteger
  coordinates. A dark comb of period 4.375 pixels crosses a radiating wall
  (pre-exposed radiance 1 or 12 vs 1/64). An affine projection, all surfaces
  opaque, no depth precision or camera approximation. Only visibility
  changes. `fade` uses a constant .75 label opacity; the other labels are
  opaque. `linked` and `cross` translate the label by 5/32 px/frame, with
  or against the comb. See `motion.h` for exact velocities and slopes.
- 96 frames at 60 Hz, half-frame forward shutter. Primary comparisons use
  eight **left** times. Midpoint options are separate. Eligibility: partial
  geometric ink area at the shutter centre, not a test result or raster hit.
  123 static edge pixels, 11,808 observations per track. For moving labels
  adjacent pairs require both frames to be eligible at the same screen pixel;
  not a tracking-camera metric. `clear` means zero ink at the centre time.
- Specialize the equations in `shaders/frame/composite_common.slang` and
  `composite_3d.slang` to O=0, W=1, white ink and Reinhard W4. n is the
  count of 64 ink hits, not shutter length. Y5 alpha and encoded premultiplied
  RGB are all n × opacity / 64. Each point alpha is membership × opacity.
  These values are half-representable. Compute each pose's actual normalized
  (1−b) weights with the uniform zero-sum fallback. Average radiance within
  each run; apply the view, encoded overlay blend, decode, average in
  display-linear and encode once. Double, continuous 0–255 sRGB; no claim
  about device rounding, OCIO transforms, coloured stacks or packed bytes.
- Continuous target: integrate the slat/pixel intersection minus the
  opacity-weighted intersections with all clipped ink rectangles. For
  a static mask this is a space-time integral before the view transform,
  using the projected box CDF. Independent x lengths × 256² y/time controls
  differed by ≤.00000138 in area. For a moving label, split at boundary
  events. Integrate a locally stationary field before the view, otherwise
  integrate the instantaneous composite. Changing 48 to 96 temporal
  midpoints per changing interval moved the result by <.030 code in
  these tests. The moving target is a continuous-limit comparison,
  not the bit reference for any of the discrete keys.
- Error metrics use signed deviations from that target. `adj` and `p95`
  are RMS and 95th percentile absolute frame differences of error;
  `flip%` counts sign reversals with jump >8. `streak` is the longest
  consecutive >4-code absolute error at one pixel. `commonAdj` is the
  RMS frame change in mean signed edge error. For stationary edge cohorts,
  a 96-sample DFT of each error track separates RMS pixel bias (DC),
  nonzero <6 Hz, 6–<20 and 20–30 Hz power, with a Parseval check.
  Cutoffs describe the data, not a perceptual model.

## What shimmers, and what remains dark?

Compared with fixed stock, the shared reflected layout with **current**
active-four run equality reduces adjacent RMS on slow vertical motion
11.97→3.59, oblique motion 12.80→7.24, a moving label tracking the slats
22.68→10.05 and opposing motion 33.41→22.12. But it splits a still label
into 68,064 views over 11,808 edge observations, not one per pixel-frame.
A 2D cache hit is not permission to force one run.

The fast HDR shot moves 2.18 px/frame, close to half the comb period.
Even with **perfect geometry and illumination** in each numerical run,
applying those extra view boundaries alone gives 13.88 codes RMS,
14.08 adjacent, a persistent dark bias of −9.08. This is not fixed
by changing to midpoint times. The comparison below keeps the active
per-pose q calculation; only the run key changes between active and field.

- Fast HDR, active → full field: RMS 26.83→16.40, adjacent 27.71→23.23,
  mean signed error −17.90→−3.15, RMS per-pixel bias 21.13→6.54,
  20–30 Hz error RMS 13.81→11.51. Worst >4-code streak 96→11 frames.
  Fixed stock: RMS 22.42, adjacent 31.77; holding just the first quartet
  of the joint pattern fixed instead: 23.53 / 33.43. All three one-run
  alternatives require 11,808 views. Pinning is a comparator, not a
  demonstrated free mixed-raster implementation.
- The field does **not** win every temporal measure. Fast HDR 6–<20 Hz
  error rises 2.59→3.10. Oblique HDR adjacent RMS improves 23.77→20.22
  but common-mode adjacent error rises 1.09→1.49. On the tracking label
  RMS improves 13.46→11.79 but adjacent worsens 10.05→10.43. Bright
  thin features can still miss all exposed rays: even with the field
  key the oblique HDR peak remains 134.20 codes.
- Comparing n alone works on this static one-colour example. It is not
  a changing-field solution. In the translating label 648 adjacent step
  pairs have equal n but different fields. The moving opposing case
  shows a 39.57-code count-vs-field disagreement. A separate witness
  has repeating quarter-pixel strokes moving 1/32 pixel per step:
  n stays 16, but every one of 21,504 transitions changes the field;
  four active alphas miss 3,072 changes. Count-only vs field differs
  by 81.89 codes at worst. RMS vs continuous target: count 26.88,
  field 19.19, active 18.06, fixed stock **16.75**. Forcing the full
  field key does not solve undersampling of moving ink.

## Actual reuse, cost and alternate samples

A single mask gives n and all 32 memberships. For this static label a
pair of 32-bit words per crop pixel suffices (4,480 bytes for the crop);
the 32-bit membership word alone costs 492 bytes across 123 edge pixels,
before locating those pixels. `motion` compares the cached count and
extracted four-bit records against **fresh** evaluation on every static
pixel and pose and checks the resolved result. For arbitrary alphas
the naive full-field version instead needs 8 bytes of half PM+alpha and
32 × 2 bytes of point alpha: 72 bytes vs 16 for a fixed Y5 record or
128 for eight independent Y5 records. Multiple overlapping colours,
lookup tables, strip construction, cache invalidation and actual memory
traffic are not modeled. A changing label still needs the field at
each step or an equivalent equality certificate.

When either all four backdrop lanes agree or the weights are uniform,
including all-covered fallback, the ordinary mean suffices. Otherwise
use the active q weights. On the fast track 38,004 edge pixel-poses had
mixed backdrops; 28,447 needed nonuniform weights under **both** active
and field keys. Fixed stock 30,899. This counts potential lane reads,
not a proof of minimality or a claim that a GPU can omit writing a later
needed record. Direct weighted evaluation agrees with the mask-count
specialization to <2e−13 codes. The all-covered-but-not-full fallback
still occurs 5,760 times with joint opaque ink. Reusing stock b on shifted
rays or compositing marginal coverages is wrong even if a bias cancels:
vs the active joint estimate the two disagree by 28.87 and 14.85 RMS on
the fast track.

[Conditional sampling](conditional.h) is another numerical option:
keep one **active-four** label vector across the exposure by selecting
from the 64 locations separately per pixel. Put uncovered slots first,
retain native rays where possible, and greedily fill holes by energy
distance to the conditional point set. For opaque ink choose the upper
median number of native clear lanes, at least one, or fill up to four.
For .75 opacity quantize the exposed share to the nearest achievable
ratio. The 63 nontrivial prefix masks test assignment and uniqueness.
One of the 123 geometric edge pixels has uniform sampled coverage; keep
its native pattern, do not silently drop it. This changes the sampling
layout and needs new visibility queries; it is not an ordinary MSAA pass.

- Over 96 frames on 123 edge pixels, the median policy reuses 192,384
  original rays, needs 15,744 additional fetches from the scene, and
  ignores 169,728 opaque slots. The original raster already ran; ignored
  slots are not a saving. Fast RMS 17.41 vs 16.40 field, 26.83 active.
  At .75 opacity it needs 27,744 extra rays and loses 14.91 vs 11.89
  field. No moving-label reuse claim.
- Filling all exposed slots takes 172,704 extra queries over 76,800
  pixel-poses. Fast RMS falls to 14.95, but not the 104.61 peak.
  On the new narrow bright-gap track RMS 8.76 vs 10.13 field. Cold
  setup for the 123 pixels: 40,986 candidate scores and 322,601
  distance lookups plus 4,096 distances. Schedules are 32 indices
  per pixel (6 bits each in principle, ints here) plus routing state.
  I would not pay that price as a general replacement.

## What survives the W3d orbit?

[Mesh control](mesh.h), [measurements](mesh.txt): frames 0–95 at 320×180
with the authored W3d materials, camera and motion, all mesh layers and the
AgX film from the [glint study](../cones/README.md). The first six sites
come from earlier contrast or silhouette probes; the last two are additional
controls. Apply three vertical sections of the static H stems separately
at each site, plus no overlay. These are local overlays at the pixel under
test, not a single label covering all eight sites simultaneously.

Stock and joint **agree on the sampled full alphas** here. Independent
direct intersections use 610 shifted spatial points × 32 temporal midpoints,
normalize each stem's exposed points per time, and use exact ink area.
Changing to 233 points or 16 times moves reference RGB RMS by at most
.059 or .013 respectively; corresponding peak changes reach .78 and .40.
Compare RMS and sustained changes, not fine differences in individual peaks.
The run counts are not necessarily view invocations (zero scene weight).

Each pair below gives RMS / adjacent signed error RMS over the 768
pixel-frames. `rank` sorts point labels by x **only for run comparison**;
the actual pose weights and radiance are untouched. Like `field`, this
is a diagnostic alternative, not an allowed implementation shortcut.

- No overlay: stock 6.24 / 3.88 → joint 1.53 / 1.48; all keys agree.
- 75.5% ink: stock 1.61 / 1.66, active 1.42 / 1.21, field and rank
  1.24 / 1.10. Exactly one lane is exposed at every step. Its native
  bit changes (4,2,2,4,2,4,4,2), so the current key gives **six runs**
  where the other two give one. Active vs field differs by up to 11.12.
  In the separate permutation witness with spatially uniform radiance
  changing over time, simply changing lane names costs 47.59 codes.
- 69.5% ink: stock 2.07 / 2.06, active 1.70 / 1.30, rank 1.58 / 1.25,
  field 1.35 / .95. The actual exposed count changes. Rank reduces seven
  runs to four, not one. The field does not always reduce flicker:
  at (217,61), adjacent RMS increases from 1.56 active to 1.70 field.
- 10.5% ink: stock 5.76 / 3.35, active 1.67 / 1.50, rank 1.67 / 1.46,
  field 1.61 / 1.46. The field gives a worse peak (22.34 vs active
  19.59). Comparing identical active rays directly between the two
  exposure rules gives a 14.41-code maximum difference.

## Replay and output names

Use the pinned sources in an admitted Linux CPU checkout. From the root
invoke `bash cpp/render/view3d/tests/placement/screen/run.sh build`
and the same script with each applicable stage. It compiles one CPU TU
including the unchanged Tier 0 pattern generator and has no engine target.

- `patterns.txt` (792a737db): `check patterns`. Standard, previous
  per-pose 64-point masks, then shared union. The 3D study locations
  and fitting score are in [projection](../projection/README.md).
- `motion.txt` (cd2ea1e6b): `check motion`. `joint` is the new pattern
  with active equality, `pool` compares n only, `mass` also changes
  normalization to the whole run. `detached` ignores correlation but
  keeps active run breaks. `stale` substitutes stock point labels.
  `viewOnly` uses exact integrals inside the imposed run boundaries.
- `classes.txt` (4c5c2d9f7): `check cache`. Field compares n plus
  all 32 memberships. `activeMiss` counts equal-n different-field pairs
  with equal active-four records. Midpoint time and count-only arms are
  separate alternatives. `sparseDelta` checks weighted arithmetic.
- `conditional.txt` (06a7d0262): `check conditional`, active versus
  field, sample reassignment and whole-run normalization. See
  [classes.h](classes.h) and [conditional.h](conditional.h).
- `mesh.txt` (1d8857c67): `check mesh`. Per-site pairs and run counts
  follow the summary mode order. `exposed` uses bit 1 for a clear point,
  opposite the ink membership bits in the comb study.
