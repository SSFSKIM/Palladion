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
