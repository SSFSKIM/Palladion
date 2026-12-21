# Revising an interactive mixed shot

**Keep the lighting work, not the viewer delta.** For this tight panel the
renderer can reuse 45,858 of 83,166 visible pose responses across two
trajectory edits. Sending differences to the thin viewer, however, cost
more than sending a new preview and its own refinement on **every** edit
and frame. The two decisions are independent.

[Private Linux CPU trial](parallax-revise.counts), `be87f7a06`.
Use the same moving eye, analytical room, signed transmission, All lighting,
two material versions, ordered film, viewport and [16×90 panel](PARALLAX-QUALITY.md#an-interactive-panel-from-a-cold-request)
as the single-shot test. Real illustration lift 35 → 105 → 70 (A → B → C).
These are edits of **Screen only** at the same two absolute frames
200 and 201. The eye changes within and between exposures, never between
versions of a given instant. No device or wall-clock comparison.

## Work that survived

| Two frames, centres included once | A cold | A → B | B → C |
|---|---:|---:|---:|
| Visible site-poses, 24mid | 45,954 | 42,031 | 41,135 |
| Reused / newly shaded | 0 / 45,954 | 20,558 / 21,473 | 25,300 / 15,835 |
| Fresh owner contributions vs full | 56,052 / 56,052 | 28,813 / 50,732 | 20,783 / 49,853 |
| GGX vs full | 6,145 / 6,145 | 4,684 / 5,230 | 3,220 / 5,277 |
| Pilot / final pixel resolves (of 2,880 each) | 2,880 / 2,880 | 2,310 / 2,341 | 1,960 / 1,996 |
| Opening rays vs fresh label-first | 1,617 / 1,617 | 826 / 1,457 | 492 / 1,374 |
| Triangle tests vs fresh label-first | 12,032 / 12,032 | 9,335 / 14,296 | 3,064 / 14,564 |
| Sealed light banks, B | 143,656 | 129,416 | 130,328 |
| Retained Screen packets, B | 189,061 | 222,825 | 248,156 |
| Total retained excluding World, B | 972,853 | 992,377 | 1,018,620 |

The [repair](parallax-revise.h) compares corresponding Screen records in
two sequential decoders. [Reuse](parallax-deps.h) requires a previously
visible site and unchanged light inputs, not unchanged paint. All hits
here were whole-pixel responses. Not a single moving boundary matched:
changed signed edges, fan lengths and transitions between constant and
boundary treatments require fresh work. Newly revealed sites alone
accounted for 16,523 and 10,761 fresh solves. These hits save fewer
specular evaluations than the site fraction suggests.

Only the misses enter geometric discovery. Any change of packed paint
(including point coverage) or fresh lighting marks the site for a full
ordered resolve. The final set includes the pilot set; an unchanged
pilot does not certify the final. The resolver reads the **new** packet
again, carries runs across the centres and reads the same centre
lighting from the [lossless banks](parallax-bank.h). At preview time
some banks still hold the old side poses. An interrupted publication
aborts the probe; the in-place renderer is not a rollback mechanism.
[Opening selections](parallax-retag.h) use the current opening labels
and only retain an underlying pick while it stays exposed.

The last row includes both rates' continuous and linear outputs, 48
banks, two compressed display packets, selected tags and both ends of
the viewer link, not allocator overhead, SDK, transient work or audit.
The two packet reads for resolving B cost 86,447 + 222,825 B on top of
the old/new comparison. The slab figures are maxima **after** each pose
decode, not transient peaks during vector replacement. A bank can stage
another 103,680 B during packing. The previous bank can remain live
until the new one is sealed. Screen preparation still starts cold for
each version, including the full SDK snapshots.

## At the viewer

| Both positions, bytes | Pilot and picks | Correction | Pair | Cold pair |
|---|---:|---:|---:|---:|
| A | 3,812 | 1,365 | 5,177 | 5,177 |
| A → B | 6,608 | 2,326 | 8,934 | 6,913 |
| B → C | 6,586 | 2,256 | 8,842 | 6,557 |

[The update](parallax-update.h) chains pilot and tag changes to the
previous final receipt. It then sends the change in the final-minus-pilot
correction. The measured cold alternative encodes each new version
independently. 2,303 then 1,951 pilot pixels and 2,057 then 1,459
tags changed. **Discard this differential wire choice here**: 17,776 B
versus 13,470 B across the edits. This says nothing against sparse
updates on a [larger frame](LIFT24.md). These are ordered in-memory
packets, not network protocol or synchronization measurements.

Both tagged 8mid previews were received before either new side group
was realized, three times. Fresh chronological solves matched all
207,360 nine-double bank entries including hidden zeros, all twelve
image publications (12 continuous/linear components per site) and
8,640 tagged picks. The viewer independently checked the rounded RGB8
and tags; ten invalid publications were refused including an old A → B
update after returning to A. Only after the chain completed, dense
48-left SDK draws matched all split records, signed fan bits and opening
labels. B also reproduced the four prior cold hashes.

## A preview can show the wrong change

The [diagnostic](parallax-edit-score.h) measures the displayed transition
from the previous 24mid final to the new 8mid preview (`switch`) against
the actual transition to the new 24mid final, rounding **before**
subtraction. On the second edit, of 1,975 changed pixels, the new preview
was closer than holding the old final at 1,958, tied at 16 and worse at one
(by maximum absolute RGB8 channel error).
But on unchanged pixels it introduced 121 apparent changes in frame 200
and 40 in 201. At (926,421) in 201 it predicted a red change of −91
rather than −32. Exact repair is not proof of temporal convergence.

## Reproduce

Same room fixture, Linux release guard, private TMPDIR, CPU affinity,
environment and checkout working directory as the cold panel test.
Build `pq-beam-stream pq-beam-clock48 palladiond pld-ir`. Run
[`python3 -Bu cpp/media/tests/delivery/beam_revise.py`](../../../../cpp/media/tests/delivery/beam_revise.py)
with room.txt on stdin. The launcher pins the ordered packages;
the binary verifies those identities, the clocks and view/Tier 1
sections. Each record in `revisionBound` is size:SHA-256 for centres,
sides, opening and dense control in that order. No public cache key,
production code, original schedule or preset changes.

## Why a small overlay can change a bright reflection

[Dense C clocks](parallax-witness.counts), `203166e2d`. The 48-left
source reproduces C's prior hash. Independently reconstructing the
8mid images from the shared instants in a separate 128-left source
gave the same continuous fields and exactly the earlier 8mid−24mid
panel RGB8 squared errors (4,654 and 10,676).

At (926,421), frame 201, red display codes from the same moving
[shot](parallax-witness.h):

| Midpoints | Runs | Grouped | Mapping each instant separately |
|---:|---:|---:|---:|
| 8 | 2 | 155.21 | 155.21 |
| 16 | 2 | 229.30 | 155.21 |
| 24 | 3 | 214.42 | 155.21 |
| 32 | 4 | 203.08 | 155.22 |
| 64 | 7 | 203.05 | 155.19 |

At eight samples the only bright response falls under a faint overlay
(alpha .015686), then seven dark samples share one clear run. At 24,
the first **packed clear** sample still has red radiance 25.33 and
three transmission edges. This sample pools with 21 dark responses
at .203 **before** tone mapping. The corresponding 64-step run begins
with 27.68 and 13.46. No point-only splits occurred; suppressing the
point fields did not move these results. The separate-view column
holds each schedule's exact samples fixed and removes only pooling.
It diagnoses the interaction, not a replacement for the correlated
resolve: applied everywhere it would also change bare motion blur.

Over all 1,440 frame transitions the 8/16/24/32mid errors relative to
64mid were 1.676 / .765 / .398 / .212 continuous RGB codes RMS,
with 253 / 35 / 15 / 7 transitions off by more than one rounded code.
64mid is a finite comparator. This isolates a sensitivity to **rate**;
a fixed-rate change of the authoring input is a different test.

Build both clock senders, daemon and IR tool as above. Run
`beam_revise.py --witness` with a new empty private PLD_CUT_EXPORT,
then [strict standalone build](PARALLAX-QUALITY.md#reproduce-the-nested-cut)
`parallax-refine CLOCK128 CLOCK48 --witness < room.txt`. At this pin
the launcher also checked for the unused stream binary; the subsequent
preflight checks the 128-clock sender instead.

## A fixed-rate discontinuity on a real trajectory

**Escalate the grouping rule for a quality comparison, not a renderer
fix.** The [root I4 discussion](../../specs/2026-12-05-palladion-design.md#i4-2d-in-3d-colour-resolve-and-transparency)
anticipated a sensitivity to the smallest overlay changes. This example
uses actual SDK animation and Classroom geometry in the private
analytical moving-eye, high-glint setup. It is not a synthetic array of
colours, nor proof of an artifact in a stock native frame.

Keep **24 midpoints** and scene motion fixed. In the [first sweep](parallax-nearby.counts)
at `fbfd4cb5f`, change only the butterfly's lift by ±.025 and ±.1 from
70. In frame 201 at −.025 just one of the 1,440 pixels changed by
more than one rounded code: (930,425), by 11. This is **not** the
same address as the 59-code rate comparison. At (926,421) the four
fixed-rate edits changed red by less than .19.

[Subdivide that interval](parallax-bracket.counts#L76) at `dd4d2614f`.
Use five equal decreases of .005, each relative to the immediately
preceding render. The [authored translation](../../../../perf/c11/library/illustration/scene.py#L147)
changes by at most .006 display pixels before numerical rounding:
`16 p² (1−p)² ≤ 1` during the approach and the board scales by 1080/900.
The red code changes at (930,425) were +.0164, **−10.8215**, +.0431,
+.0030 and −.0002. Only the second edit changed where the runs split.

* From 69.995 to 69.990, all four point fields stayed unchanged.
  Two packed tuples changed, by at most .003922 in alpha or any paint
  component. At zero-based step 18, alpha changed from zero to about
  1/255. Pre-film red was 9.6843 → 9.6783 there; the next step was
  clear, at .2026. The extra cut before step 19 separated them.
* Red went from 244.3071 to 233.4857 (244 → 233). Keeping old Screen
  states and swapping only light gave 244.3038; the opposite crossover
  gave 233.4859. Neither solve had a missing light at that site.
* [Isolate only grouping](parallax-nearby.h). After computing both
  light streams, replay each with its own paint, area alpha and light.
  For the equality test only, alternate a marker at the union of the
  two sets of boundaries. The 11-run result stays bit-identical.
  Splitting the former 10-run exposure at that one extra boundary
  gives 233.4838. Now the edit changes red by **+.0019**, with no
  RGB channel changing by more than .026. The four other pairs have
  exactly their original results under this control.

The union needs both versions and is **not** a candidate: depending
on edit history would violate frame purity. The result motivates
testing a separate, history-independent rule that changes the degree
of pooling gradually with overlay differences, while preserving
scene-linear accumulation for a static overlay or none. Check costs
of holding or rereading the poses, motion without overlays, moving
occluders and highlight stability. Do not silently substitute per-step
tone mapping. The [streaming contract](../../specs/2026-12-13-c12-streamed-composition-design.md)
and current presets are untouched.

Reproduce with the same private limits, credited fixture and strict
standalone build as above. Use separate empty PLD_CUT_EXPORT
directories. Run `beam_revise.py --nearby` and
`parallax-refine --nearby DIR < room.txt`, then the same commands
with `--bracket`. Each uses the dense 48-left sender; SDK packages
and clocks are recorded. Both ends of the shorter sweep reproduced
the original longer sweep's clock hashes and step records.

## Cost of softening one boundary

**Compare the narrow band visually before considering a policy change.**
The [private CPU estimate](parallax-soft.counts) at `c564776cb` uses
the two SDK packages immediately across the jump, 69.995 and 69.990.
Both dense clock digests and all four per-frame step commitments match
the bracket. The work unit below is two 16×90 frames at 24mid, per
version. This concerns **one** candidate, not the cost of every
continuous rule and not an implementation of current I4.

[Diagnostic rule](parallax-soft.h): retain the current spatially
conditioned light at each instant. Adjacent steps share light with
factor `max(0, 1 − d/band)`, where d is the maximum absolute change in
encoded premultiplied RGB and area alpha. At destination i the weight
of source j is its transmission `1 − a_j` times the product of the
intervening factors (empty product one). Sum weighted sky and covered
mass and premultiplied scene radiance, normalizing by total weight.
Apply the view to the mean radiance on covered mass, then the
**destination's own** paint and alpha by the original transfer.
An opaque destination needs no backdrop. The source transmission
weight keeps a disappearing sliver from donating full strength;
zero-weight sources, including fully hidden poses, donate nothing.
No history, previous image or preselected highlight enters the rule.

Point coverage still affects spatial shading. It does not itself set
a temporal barrier. The weight is continuous in the paint/area inputs
before quantization; this does **not** guarantee continuity of the
whole engine, including sampling, visibility or packed inputs.
A change within the band can pass light across a moving edge. This
can change the look even if the edit becomes more stable.

| Band | Red edit at witness | Largest rounded edit anywhere | Largest rounded departure from stock | Positive links before / after |
|---|---:|---:|---:|---:|
| Stock | −10.821 | 11 | 0 | — |
| 1/64 | −.930 | 1 | 13 | 589 / 582 |
| 1/16 | +.154 | 3 | 41 | 2,223 / 2,218 |
| 1/4 | +.006 | 1 | 75 | 7,948 / 7,945 |

The first numeric column uses continuous codes. Edit differences
compare new to old within one rule; departures compare rules for
the same input. At 1/64 the departure affected 12 then 13 of 2,880
rounded pixels. The 13-code peak was at (923,416), not the original
jump. A smaller edit residual is **not** evidence the colour is right.
All 1,664 single-run sites per pair of frames stayed bit-identical
for each band and version; explicit bare, static translucent and
opaque motion controls passed too.

### Work and temporary storage, not timing

Within a run all links are one. A forward and backward weighted sum
over runs therefore gives every run's neighbourhood without comparing
all pairs. Zero links end a chain. The check against an independent
pairwise sum over **steps** used the same local weight definition;
maximum difference across all three bands was below 1.5e−13 codes.
The cubic check (each pair recomputes its path product), both
versions' stored inputs and comparison images
are diagnostic work, not required for the scan.

* Same 69,120 step inputs, 10,875 / 10,871 runs and **6,113 / 6,105**
  base-colour view transforms as stock for all three bands. Mapping
  every visible pose independently would instead consider 41,134 /
  41,135 poses and change bare motion blur.
* At 1/64: 7,995 / 7,991 adjacent-run distance tests. 436 / 437
  multi-run chains containing 1,025 / 1,019 runs. For length L ≥ 2
  the scan uses (2L−3) forward and (3L−2) backward scaled additions
  of five doubles (RGB, covered weight, total weight): **2,945 /
  2,910** extra vector additions including scaling. These are source
  operations, not instructions. This excludes ordinary per-step sums,
  pointer/control work, normalizations and data movement.
* Stock needs one open run. This serial CPU implementation reserves
  a 24 × 120 B chain per active pixel, **2,880 B** before counters,
  result and scalar temporaries. The longest 1/64 chain used 16
  slots (1,920 B); both wider trials reached 24 on at least one
  input. This is not an allocation for a whole frame. GPU occupancy,
  spill traffic and the cost of preserving partial chains between
  submissions are unknown. The estimate assumes the same analytical
  room sky and one output colour, not arbitrary display layers.

Reproduce with `beam_revise.py --estimate` in a fresh private export,
then `parallax-refine --estimate DIR < room.txt` under the same strict
build and guard as the bracket. `gain` is the reciprocal band.
The production resolve, cache keys and native comparison are unchanged.
