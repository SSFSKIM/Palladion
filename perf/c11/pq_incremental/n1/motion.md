# Separate motion by source ordinal, not by cached pictures

The question is whether a small moving layer can change geometry, activity
and coverage in the middle of an eight-step shutter **without** either
regenerating the surrounding artwork or holding a packed opening image.
The [stationary and moving tracks](motion.cpp) must jointly reproduce
one **unsplit** stock Hybrid64 build at each instant. They are not two
independent images: there may be foreground scenery above the mover,
and an invisible edge below it can change its coverage.

This private control uses generated 256×144 DisplayLists, standard positions,
64×4 strips and black background. It exercises the actual CPU strip and
resolve arithmetic, not a package, device, timing or codec workload.
Use the private integrated `dbc8d4cfa` tree or its descendant containing
both the producer and [consumer](../../../pq_shot/motion_fold.h).
The regions CMake file on that tree includes the independent targets
after generating the pixel fragments. Build target `pq-motion-test`
and run `bin/pq-motion-test`; no package path is needed.

## What crosses a track boundary

1. The proposed moving slots need not be contiguous. Check every static
   slot in every list against an owned path value, affine, rule and
   premultiplied colour. A change of label alone does not miss. Source
   ordinal + 1 (before filtering) is the paint's point-owner tag. The
   receiver rebinds owners using **all** current opening labels, including
   zero. It holds output colour and tags, not reconstructed Y5.
2. At pass one, before deciding whether to emit a command, let `a,b`
   be the static and moving counts of distinct touching draws, saturated
   at two. The mobile sweep uses `min(2,a+b)` directly. The resolver
   uses complex arithmetic iff `a+b>=2`. A static coverage lookup needs
   the mask alternative iff `a==1 && b>0`: a locally complex edge was
   already masked, a self-mask is unchanged, and a gap has no edge to
   promote. Two moving draws over a static interior can make the cell
   complex without changing the static stream.
3. On first use, regenerate the promoted static **row** in Mask64 using
   saved flattened segments and row buckets; the winding depends on
   edges to the left. Keep that row for future seeks. Select only the
   promoted **cells** from it. This pays for masks outside the contact
   and can grow to nearly a second static encoding on broad travel.
4. Mark mobile span interiors **and** touches that emitted nothing.
   Keep one bit per pose for a new complex classification rather than
   retaining all eight moving count planes. Revisit old-only cells to
   restore static output. No adjacent-time assumption is made. An
   uncontacted pose of a cell can supply every hole in that cell.
   The K=1 and K=8 consumers merge sorted source cursors without
   copying a combined command, paint or coverage list.
5. Reject incompatible slots, an all-mobile proposal, or more than
   half the viewport in the old/new motion union. The last decision
   comes **after** discovery, so price it in addition to ordinary work.
   A refusal invalidates both histories. The next success sends a full
   result, not a patch against the last accepted exposure.

## Discriminators and accounting

* The coordinated negative `d03b33e44` deliberately keeps static Hybrid
  coverage after a class promotion. It disagreed at x=100, y=40, pose 1.
  `de1aef513` fixed that selection, not the contact scan. The [hidden
  edge](motion_test.cpp) covers both actual geometry behind an opaque
  layer and a sub-sample sliver: absence of moving commands is not a
  proof. `class_delta` is a count of packed pixel-steps different from
  an uncontacted pose, not a count of displayed errors.
* `97d61da03` passed all four controls, including two moving
  edges over an interior and idle discovery. It consumes pre-cull
  counts from each nonempty mobile row
  before scratch reuse. It still scans the old/new cell union. The
  sparse seek, exit, label-only edit, pan and broad-fill controls
  distinguish recovery work, retained state and abandoned work.
* Compare `source_u32` with `fresh_words` (headers + commands + coverage).
  `row_copy_u32` separately charges wide-command scratch → row → track
  and coverage row → track. `growth_u32` charges old output words when
  a track append exceeds capacity. These are logical copy counts, not
  bus measurements. Include paint arrays, sublists, ordinal reads,
  label traffic and static value checks separately. A key comparison
  counts one pair by its width, not two memory transactions.
* `retained_B` includes path copies, the static program, its prepared
  geometry, recovered alternatives and history; `buckets_B` and
  `alt_B` are subsets. `exposure_B` is additional storage live through
  consumption. `workspace_B` is the maximum named construction scratch
  (row and sublist capacities, temporary mobile builder); it does not
  overlap the consumer bank. A conservative named-buffer bound for
  an accepted visit is retained + exposure + max(workspace, consumer
  scratch), plus the receiver separately. It excludes transient vector
  growth, sorting temporaries, allocator, caller, stack and verification
  state. The independent fresh estimate omits stock builder internals.
  A full-size truth image, tagged pick rerun and skipped-lane checks
  are evidence only, never inputs to scheduling.

## Recompute instead of keeping two static representations

`Repair::OnDemand` retains a 16-bit **local static rank** per 4×4
cell, consulted only if exactly one static draw touched it. On a
promotion take the union of that rank (which may have emitted nothing)
and **all** ordinary commands touching the promoted cells. An ordinary
interior or occluder must not disappear when substituting the masked
stream. Rebuild those ranks once from their owned keys, sweep only
requested rows, then discard that representation on the next call.
This removes the standing bucket and mask arenas in exchange for the
owner table, selection and repeated geometry. `reflat_segments`,
`repair_u32` and `exposure_mask_B` are subsets of segments, source words
and exposure storage. The default keeps resident rows; never choose
between them on retained bytes alone.

## Transfer boundary: before or after stroke expansion

The separate `pq-illustration-test` uses the original C11 illustration
package via `PLD_MOTION_ILLUSTRATION` and optionally checks the opened
package key against `PLD_MOTION_HASH`. The target fixes the full
1920×1080 viewport; no cropped coordinate system or synthetic trajectory
enters its producer. The sample positions are eight shutter instants
**within** a frame. The closing hold uses the ordinary collapsed path.

* `Authored.*` discovers changes in expanded lists. A changed stroke
  often has an **identity transform** and different device points.
  Compare the paths too. Shared path identity saves comparisons only
  within an immutable, currently pinned input.
* `IllustrationProjection.BeforeExpansion` compares the [projected
  lists](motion_project.h) to a full bridge slot by slot, including
  labels, rules and all path data. First drop strokes suppressed by
  composition, then compare canonical Draw2 bytes after composition
  (including the stroke's scene map) under one resolver, frame size
  and precision policy. Trust the validated Worker's content hashes.
  Use original headers for the subset bridge. Rebind labels separately.
  A broad exposure, collapsed step or incompatible stationary list
  revokes the donor. A frame index never selects moving slots.
* `IllustrationProjection.IntoStrips` passes the two subsets directly
  without constructing a second dense Frame or rediscovering membership.
  The oracle alone uses the full bridge; equality is checked at the
  consumer boundary: current and previous support, every class decision,
  labels, ordered rank maps and every selected StripBuffer. This
  comparison does not itself run the fold or encode a video.

In the direct handoff, subset paths and their Draw vectors are temporary
through strip construction. Only the signature bank survives on the
projection side. Include it in live storage in addition to the producer,
and charge the selected bridge, label/tag stores, wire and comparison
bytes on their own terms. Logical inputs do not measure cache traffic;
an ordinary fallback after discovery still pays for that discovery.
