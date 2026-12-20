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
Use the integrated descendant of `363611a9d` containing both the producer
and [consumer](../../../pq_shot/motion_fold.h). For a private
configure add `-DCMAKE_PROJECT_Palladion_INCLUDE="$PWD/perf/c11/pq_incremental/n1/motion_attach.cmake"`.
This defers the independent target until the existing group control
has generated the pixel fragments. Build target `pq-motion-test` and
run `bin/pq-motion-test`; no package path is needed.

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

* `fa0cfcecc` deliberately keeps static Hybrid coverage after a class
  promotion. `432cd4b81` changes only that selection. The [hidden
  edge](motion_test.cpp) covers both actual geometry behind an opaque
  layer and a sub-sample sliver: absence of moving commands is not a
  proof. `class_delta` is a count of packed pixel-steps different from
  an uncontacted pose, not a count of displayed errors.
* `122813532` adds the two-moving-edge and idle discovery controls.
  `da09a45e9` consumes pre-cull counts from each nonempty mobile row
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
