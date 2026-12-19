# When can an animated overlay skip most of a shutter fold?

**Use the union of two proofs, never the union of masks observed at the endpoints.**
At `60a36a37b` the motion planner already accepts overlay change rectangles,
but the [composite](../../../cpp/render/regions/src/composite.cpp) uses
locality only for a single overlay. A single animated progress indicator
therefore forces the general accumulator across a static shot.

For each pixel outside both conservative footprints:

1. The [primary view](../../../cpp/render/regions/src/regions.cpp)
   supplies the same contribution at each pose given the same point weights.
   Local mesh bounds must include *every* pose, including the opening and
   any transient disocclusion. An unsupported dependency, changing camera
   or moving card takes the full path. No secondary effects are assumed.
2. The overlay producer guarantees identical complete packed records at
   all those poses, including the four point opacities. This is a statement
   about the result of a successful resolve, not consent to skip validation,
   production, allocation, retries or opening IDs. Empty evidence is a proof
   of equality everywhere; absent evidence is no proof.

Thus these pixels have a single run even if pixel neighbours have many.
Use the final view there with the final record, still adding the contribution
once per pose in order. Use general run storage for every touched tile:
there is no claim that all its pixels actually change. The existing
[shader](../../../shaders/regions/compose.slang) already has this branch.
A returning overlay can be different at just step 3; a wrong bound would
silently discard its whole contribution even when opening and closing agree.

## Work model

N pixels, T groups of 8×8, A active groups, M active in-frame pixels, eight
steps, changing overlay. This is the general fold, **not** the 32-byte
single-run layout. For a single full-extent cut:

- State allocation 64N → 64 max(1,64A) B; Stream tile metadata 4 → 4(T+A) B.
  At ragged extents a sparse grid can cost more than dense even for A<T.
- State reads and writes 14×64N → 14×64M B plus first-step initialization
  of padded records or the empty sentinel. First and last still launch full
  grids, middle six use A instead of T each. A band seam may visit a group
  twice on disjoint pixels. Narrow rectangles use the inverse lookup.
- Contributions evaluated 8N → N+7M. Same number and order of shutter
  contributions *added*. With eight present Y5s this avoids 7(N−M)×16
  logical input bytes; do not add the overlapping earlier deferred-load
  estimate (`92bf9b86a`). No credit for avoiding Y5 writes or 3D production.

| 3840×2160 model | State B | Tile metadata B | State traffic B | Groups | Contributions evaluated |
|---|---:|---:|---:|---:|---:|
| Dense | 530,841,600 | 4 | 7,431,782,400 | 1,036,800 | 66,355,200 |
| 24 rows, held view | 5,898,240 | 524,160 | 82,575,360 | 267,840 | 8,939,520 |
| Same plus 3 outside tiles | 5,910,528 | 524,172 | 82,747,392 | 267,858 | 8,940,864 |

These are slot and invocation counts, **not** allocator charge, physical
bandwidth, elapsed time, or a result for the stock orbit. Rows [2080,2104)
are the conservative bound from `f3d194fb8` on the progress bar; *holding*
the view is a constructed control. With the real camera orbit every tile
remains active. There the 32/64 B mixed-row alternative at `c91604284`
is the contender (268,369,920 B), not an additional saving. Independently,
a Y10 slot can still require 64N B in the contiguous-slot guard.

## How to obtain the evidence

Prefer the producer's ordered projection by strip row (`fd0138874`,
`perf/c11/pq_incremental/projection.md`). First trim identical ends,
then mark conservative old and new supports for unmatched values. In a
broad reorder, pair equal effective values by occurrence rank and assign
one canonical interval per value. Sweep endpoints: a row is equal iff no
unmatched occurrence is live and the active source order maps to strictly
increasing destination ranks. Only newly adjacent ranks need checking.
Unknown supports take full height. A hidden edge can still choose the
visible suffix's arithmetic; never just erase covered differences.
Use the current description's labels for opening picks. Compare the
cost of obtaining this evidence against direct dense execution, including
a dense and a many-small-islands control. No cache of last frame's pixels.

## Decision: take the join to a prepared-input comparison

Release `pld_motion_composite_test` at `89a0102e3`: the new
`FrameContext.LocalInkOnlyKeepsGeneralHistoryWhereEitherInputCanChange`
case failed (530,841,600 instead of 5,898,240; no local execution for
the combination). At `9d7063ec1` the target passed, including overlapping
and disjoint mover bounds, unknown footprints, orbit, empty proof, and a
9×9 grid on which keeping two padded tiles would lose. This is the
[context sizing control](../../../cpp/render/regions/tests/context_test.cpp),
not a 4K render.

At the same pin, `pld-motion-check`, only
`RegionsGpu.LocalInkOverStaticAndMovingViews`, passed with validation
on llvmpipe Mesa 25.3.6, LLVM 20.1.8, Vulkan 1.4.328. Real graph and
fold; 65×33 compute fixture producers, static and moving backdrops,
step 3 flash on a sample edge and the bottom right pixel. Unbanded,
one- and seven-row bands, every linear word and opening ID equal to
dense. Dropping just the corner from the proof changed its output.
The GPU fixture expects local selection for the proofs in this case;
use an explicit mode expectation if adding dense proof controls there.
No defaults, native GPUs, shader arithmetic or integration changed.

A useful next control is four movers with the real bar restored, comparing
prepared overlay damage against dense production on both native devices.
Keep the unmodified orbit as the forced-full control. Measure CPU proof
and stream construction before crediting the GPU result. Compare finished
output, not just the run slot. Private references, not interchangeable:

- `0c3f3015c`, counts at `47817f0cb:perf/c11/pq_incremental/ordinal.tsv`:
  a separately demanded, relabelled opening step hit a retained strip
  program with four gathers and no strip rebuild. Ten cases matched fresh;
  stale labels and rank instead of source ordinal each broke 1,523 picks.
  This CPU fixture does not skip a GPU write or prove a cache hit rate.
- `e910ae4bf:docs/doperpowers/ledgers/2026-12-20-orbit-edit.cpp` concerns
  matching camera poses **across edits**, not within the exposure. W-3d
  f51, 1080p meshes only, sphere lowered .125 m. Outside the 728-tile
  patch the CPU model verified 16,216,064 pixel-poses; a half-width
  exterior mistake lost 391 opening draw changes. The patch included
  122,390 reopened lanes. Regenerate the entire affected stack, not just
  old visible survivors. No native colour or speed conclusion.
- `1d80bd866`, counts at `efa9c4c3a:cpp/render/view3d/tests/placement/owner_events/results.txt`:
  for the flat pair of moving strips and finite pupil, gated contact
  events matched the ordered **continuous** reference to 4.61e−16
  across 1,728 sites, with 38,016 rather than 90,720 discovery equations
  per track. Omitting third-interval membership failed 796/864 and
  864/864. This is a reference for a different exposure, not evidence
  that the eight-pose accumulator may change its sampling or arithmetic.
