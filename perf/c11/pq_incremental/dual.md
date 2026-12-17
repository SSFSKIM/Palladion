# Exact colour composition across motion tracks in stock Hybrid64

**Track results can be reused before resolve, but not as independently
chosen coverages.** An otherwise static, lone analytic edge becomes
a mask edge when a second track touches its 4×4 cell. A current opaque
cover or equal final colour doesn't erase that change in the strip
program. Store two representations, recompute the joint class and select
by cell **before blending**. This private CPU experiment proves that
construction on the [contact sheet](sheet.md), not that it is cheap.

[Implementation](dual.h), [measurements](dual.tsv). Same generated
program, 2,513 ordered rectangles at 1920×1080, 16 poses with two
independent moving tracks and a local edit with disabled tracks and
changed entities, visited out of order. Standard sample pattern and
64×4 wide tiles. Keep the scenery once across both passes, regenerate
both animated tracks **every** position. No global pan reuse, fresh
package build, device run, contract change or approximate comparison.
Only the named fixture guarantees the scenery's geometry, activity,
order and colour are independent of pose. Entity is **not** invariant.

## Why a second representation

The [builder](../../../cpp/render/tier0/src/strips.cpp#L385) uses a
saturating distinct-draw participation count, before any opacity cuts.
Observe the pinned source's counts after pass one and record its
actual decisions where tmask is false. Per track save three u16 fields
per wide tile: touched, multiple and locally analytic. This includes
decisions even if no command was ultimately emitted. A tile's published
complexity bits alone don't give that information.

OR the multiple fields and add every pairwise intersection of touched
fields. This gives the global complex predicate for all sixteen cells
in the wide tile. One analytic decision is possible per locally lone
cell. The subset that becomes complex needs the corresponding track's
Mask64 results. Every other cell keeps local Hybrid64 results:

* A locally complex cell stays complex. A self-overlap already requiring
  a mask still uses one. An untouched gap uses the same winding shortcut
  in both modes, including if a different draw touches that cell.
* Draw geometry, winding and analytic eligibility of a lone draw don't
  depend on other tracks. Analytic vs mask selection is the part that
  can change. Replacing an **entire track's** output in the promoted
  cell is safe: only the one edge-bearing draw can switch.
* Use the global complexity bits for resolve even where switching
  coverages made no difference. A wide tile with no commands has a
  zero header and belongs on the simple list as in the stock builder.
  Refresh active paint ranks and current entities before use. Merge
  at most six command streams by original ordinal, clipping spans at
  4-pixel boundaries and adjusting offsets. The two versions of any
  draw never overlap within a pixel.

The unmodified stock build and resolve are the fresh oracle for every
position. Compare ordered paint/op/data for **every 4×4** including
covered commands, complexity bits, simple and complex lists, paints,
float RGBA bytes, all four point alpha bytesets, IDs and overflow
counts. Span coalescing and offsets can differ: this isn't a claim of
identical serialized buffers. Lookup and class selection don't read
the oracle. An initial single-track answer failed `recombined result`.

## How often a moving edge changes a static edge

For each of the 16 poses the static section has 38,567 locally analytic
cells. Counts below refer to the one affected static draw in each
such cell, not a count of final changed pixels.

* Original: 8,552 decisions promoted out of 617,072, across 1,245
  distinct cells. Between consecutive poses 820 enter, 738 leave
  (no assumed predecessor at the first pose). 7,718 actual Alpha→Mask
  changes; 6,023 cells with different intrinsic coverage somewhere,
  23,606 pixel instances.
* Edit: 7,869 promotions across 1,296 distinct cells. **Chronological**
  entries/exits 1,400/1,318; actual shuffled visit entries/exits
  4,490/4,327. 7,011 Alpha→Mask changes, 5,440 cells with different
  coverage, 21,351 pixel instances. The matched original/edit symmetric
  difference of the promotion bits is 2,869.
* Count branch decisions separately from stored forms (empty/full
  shortcuts) and intrinsic values. Compare A/255 with population/64
  at exact denominator 16,320. Peak difference 24/16,320 on both
  sheets. These are mostly axis-aligned edges. The frozen red over
  opaque red hides **all** these errors if only the static track is left
  unrepaired and all other decisions, including global complexity, are
  current. That control preserved IDs and point alphas too.
* Separate 64×8 witness: red edge at 9.2265625 on transparent base,
  second edge starting at 11.5, same cell. Holding only the static
  form changes eight RGB8 pixels, peak two codes. The repaired version
  passes the full comparison. No inference about frequency on other
  artwork.

## Price and limits

Across the original and edit, 321,512 fresh segments vs **30,712**
including the second build. But recombination still writes 36,725,048
data words, the same volume as stock, and 2,357,537 commands vs
2,307,021 fresh. It inspects 2,937,156 stream heads and 801,228 track
tile headers. Retained part capacity peaks at 15,350,648 B, including
the two complete representations. Don't recommend materializing both
and then copying out everything without evidence on the target. The
flip census motivates a selective alternative or a form that doesn't
depend on the other tracks; the latter would need a separate quality
and contract decision, not a reuse shortcut.

Capacity counts Part objects and vector capacities after each build.
Not RSS or peak: exclude source lists, temporary sublists, builder
scratch, growth, active-rank lookup, output commands/data, oracle
frames and diagnostic bitsets. Pay for scanning current draws once
per regenerated track, once for rank, one paint copy per active draw,
and the wide-tile loop. No time claim.

Columns: case; segments fresh, local Hybrid and second Mask; commands
fresh, both local combined and emitted; data words in the same order;
static eligible, static promotions, summed moving-track promotions,
visit-order entries and exits, paired promotion differences and union
of promoted static cells; headers opened, command heads inspected,
discarded commands, unrepaired RGBA mismatches, RGB8 mismatches,
peak channel error and retained capacity; changed static forms,
Alpha→Mask, changed coverage cells, changed coverage pixels, peak
numerator, chronological entries and exits. The audit of intrinsic
values is validation-only, not part of the measured merge.

Reproduce on the assigned Linux CPU from this pin:

```bash
set -e -o pipefail
d=perf/c11/pq_incremental
bash "$d/point.sh" dual
build/dual | cmp - "$d/dual.tsv"
```
