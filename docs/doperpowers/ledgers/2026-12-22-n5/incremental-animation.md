# N5 reuse: keep coverage once, not a second image

**Reasoned recommendation** ([C12 §4.7 and §14 N5](../../specs/2026-12-11-below-package-design.md#L275)).
Both executors reuse the same G2 coverage records.
Start with the guarded composite-only path and same-position tile keys.
Try skipping work *before* flattening on the CPU executor only, against
those same records. No cache of finished tiles. A miss changes work, never
the logical frame key or its bytes. Keep a fresh fused path that needs
neither a reference nor key construction.

## Which work can go away?

**Measured.** [Spike A](../2026-12-10-archrev-tier0-native-findings.md)
§§13, 15.1, 16–18, 22; 1080p / 4K. L4 GPU ms, ruled grid, illustration
flattened to one target. The last two columns are **estimates**, not timings.

| Later frame | Fresh → reuse | Saved | Estimated extra cost to pin | Later hits to pay |
|---|---:|---:|---:|---:|
| Paint f1 | 5.266 → 0.778 / 11.502 → 1.706 | 4.49 / 9.80 | 0.55–0.77 / 1.21–1.71 | 1 / 1 |
| Move40 f1 | 3.908 → 2.181 / 7.562 → 4.712 | 1.73 / 2.85 | 0.38–0.54 / 0.74–1.05 | 1 / 1 |

**Reasoned estimate.** The producer is already wanted. Charge its record
write once. Proxy: §17's indicative 12–17% fine-pass surcharge times the
corresponding **fresh f1**, not measured f0, fine time (paint 4.557 / 10.058,
move 3.198 / 6.150). Divide by the saving and round up. At 4K even the high
proxy needs only 18% / 37% of one such saving respectively. An otherwise
unneeded producer costs a full draw too: at the high proxy, 2 paint or 4
move hits at 4K. Don't manufacture one. These are GPU-work estimates:
add any pin copy, proof, residency, transfer and scheduling costs before
deciding. No CPU break-even follows: the CPU already emits coverage to
join the GPU composite, but indexing, retention and reuse are not free.

**Measured phases; reasoned ceilings.** In the timed L4 move40 reference
row the first six passes still cost 0.834 / 1.592 ms, fine 1.348 / 3.120.
That first figure bounds the removable front work, including lists.
The proof cannot claim the fine-pass
saving again; any additional saving in fine's list/key work is unisolated.
On the mini, G2 CPU geometry + lists cost 21.566 / 28.059 core-ms at one
thread, 4.617 / 5.689 ms at ten, before coverage and emit. These are
phase sums on W-illus-flat, **not** a move40 delta. They bound what
skipping geometry and lists could save on those CPU rows; they exclude
the new mapping work. Sources: local
`spikes/tier0n/results/`, `5bbf22547:tier0n-g2-timed-l4-g10-2104Z.jsonl`
(g2, g2-compose-split, g2-ref) and
`b29b4bc16:tier0n-cpux-q2-mini-timed-g10-0114Z.jsonl` (time-1, kept).

**Measured, different renderer.** The [Hybrid64 edit trial](../2026-12-14-c12-edit-reuse.md)
rebuilt 112,707 / 707,806 segments at 4K on move40 f1 but 697,475 / 707,788
on actual parallax. It copied the whole layer. A 20-byte finished plane
with pick positions alone would pin 158.2 MiB at 4K. Neither that segment
fraction nor G2's 97.5% tile hit rate measures saved CPU time.

## What authorizes a hit?

**Read in code.** Under `spikes/tier0n`, see `5bbf22547`:
`notes/g2.md` (“Kept coverage”), `g2/src/model.{h,cpp}`
(`Model::render`, `composite_kept`); `b29b4bc16`:
`cpux/src/cpux.cpp` (`cut_entries`, `coverage_key`, `emit`).
The 16×16 record starts at the topmost opaque solid cut. It carries
ordered entries, edge/winding coverage, simple payloads with four tap
bits and complex 64-sample masks. Paint comes from the current frame. The spike's
model uses a local path pointer in its geometry guard; do not persist
that identity or use the model's short key for N5.

**Reasoned routes, in order.**

1. *Whole geometry equal:* same target, view/extent, grid, tolerance,
   sample/tap layout, function version and complete ordered draw geometry
   by value, including count, shows, composed placement, fill/stroke and
   clip/group context. Require complete records or proven empty tiles,
   valid current entries and unchanged opaque flags on solids. Only then
   can the stored indices address today's paints directly without bins.
2. *CPU sparse proof:* compare the two ordered descriptions. Align equal
   blocks and match remaining draws monotonically within each target;
   even an equal prefix/suffix plus an unmatched middle is safe. Build
   a partial one-to-one map **reference display slot → current slot**,
   counting invisible slots. Compare the composed coverage inputs above,
   not just N1's four-draw leaves or entity IDs. Equal geometry may change
   paint. Duplicate shapes need only an order-preserving pairing; reject
   ambiguous structure rather than guessing. An insertion dirties new
   support, removal old, reorder the unmatched old and new positions.
   Treat a fade to/from zero as disappearance/appearance. Mark a change
   of opaque class across the affected solid's support even if its shape
   didn't move: previously cut entries can return. Include hidden draws,
   not just entries present in the reference.

   Mark old ∪ new conservative **filled** support, including stroke reach,
   transform/snap rounding, clips, children and downstream halos. For a
   translated axis-aligned solid rectangle, extend the slot pairing on the
   strict common interior only if order, winding, absence of edges and cut
   eligibility are proved unchanged there. Before skipping draws,
   dirty every missing record or tile with any unproved
   mapping. On clean tiles the filtered order is unchanged by construction:
   load each stored entry through the map, not a nonexistent current list.
   Rebuild dirty tiles from **all** intersecting current draws in order,
   including newly exposed content, with complete backdrop winding, not
   just segments crossing the tile. Explicitly write clears. If conservative
   bounds select most work, abandon the proof before expanding paths.
3. *Ordinary move:* run the front passes. Compare the full 128-bit key
   at the **same position**: grid, extent, tolerance, pattern, post-cut rank,
   rule, backdrop, edged flag and ranked directed snapped ends in absolute
   grid coordinates.
   Include child keys and clip/blend dependencies where applicable; refuse
   unsupported forms. No paths, placements, paint values or draw indices
   in that local key. Validate entry count and solid flags; take current
   paints by **current sorted rank**. A failed early proof can still take
   this route. Broad pans, unbounded effects or low predicted benefit:
   draw fresh, no translated-key search.

**Reasoned invariant.** Every route writes every output pixel, including
background. Resolve requested opening IDs from current entities at the
actual opening. A newly pinned result owns copies, with indices rewritten
to its own slots; no links to the donor. Standing check: recompute served
tiles, compare canonical records after rebinding and compare final bytes,
taps and IDs with fresh, including drop/swap, fade, holes and poisoned targets.

## Range, shutter and ownership

**Read in code; reasoned extension.** At `72d4d784f`,
`cpp/eval/include/palladion/eval/trail.h:83` has a range, but
`cpp/scene/src/writer.cpp:397` materialises partial trails. Wait for
[the N1 range carry](../../plans/2026-12-11-p1-c12-n1-frame-values.md#d11-what-n1-carries-from-the-evaluator).
Until then treat changed generated paths as changed draws. Later match
resource, style, transform and common segment interval. Dirty added and
removed pieces, both explicit ends, old/new caps and adjacent joins
(including miter reach and a receding tail). Require proof the unchanged
outline is identical; otherwise damage the whole draw. No shortcut for
open-path fills, rebasing past the placement switch or nonlocal effects.
Rebuild complete dirty tiles; never add coverage to an old mask.

**Measured counts and model sizes.** Earlier CPU 16-midpoint pairs including openings
(`d1858625c`, `2026-12-20-classroom-joint/SKIP.md`, “Before expansion”)
went 34 → 3 builds on the frame table, 34 → 34 on parallax and zoom.
Spike A §17 reports one 4K pin about 17.8 MB for flat illustration,
31.9 MB for S-60k including the index; 28 pins about 498 / 893 MB.
The paint file alone has 27.6 MB of records before its index. These
are not reserved capacities: the spike budgeted two 64 MiB banks.

**Reasoned policy.** Deduplicate identical overlay products first. Step
zero can serve 1–7 **only if already complete**: independent readers,
no wait for zero, no chain. Otherwise use a ready older pin or compute
independently. Preserve all shutter contributions in order, even on
broadcast, and pair each with its actual backdrop. Follow the
[streaming rules](../../specs/2026-12-13-c12-streamed-composition-design.md).
Budget one shared immutable reference, not one per worker or step.
Charge actual capacity, any overlapping replacement, retained description
or owned descriptors/bounds and map (40,220 B for 10,055 32-bit slots).
Release after the last reader completes. Never retain borrowed step
addresses. Missing coverage under budget means a local rebuild, not
a blank; a failed producer invalidates dependent work.

**Unsettled; one deciding run.** On the mini, interleave the CPU executor
on W-illus-flat-move40 at 4K, f0 pinned, f1–39, ten threads: keyed tiles
alone vs the same route with the early proof. Same split composite and
sink. Charge f0, compare/map, bounds, dirty lists, allocations, emit and
upload. Require equal canonical records and outputs against fresh; report
phase times, peak bytes and delivered time. Enable the proof only if net
delivery improves beyond run variation. Reconsider finished tiles only
if real layered delivery beats this including pinning, copies and lost fusion.
