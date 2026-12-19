# Where the 8×8 support overestimate comes from

**Refine long outlines, not every draw.** On the [same 15 groups
of eight](cubic.md) there is one large changing expanded outline per
position. At 8×8 resolution, simply guarding the whole draw still
marks 59,404 groups. Bounding its primitives per band and retaining
nonzero winding between them brings the total to **15,460** while
leaving the small draws on their ordinary box path. Clipping every
control hull is a poor trade on these inputs.

[Per-group counts](bands.tsv). Archived PDL geometry arithmetic,
not another strip build or an independent spatial inclusion test.
The advisor's **64-wide** test at
`1ba06193f:cpp/render/regions/tests/hull_test.cpp:Hull.ArchivedMathGroups`
uses the same live lift and the 73,440-group baseline. The advisor
reports all 120 fresh comparisons matching and 6,029 changed blocks
before half packing. The [stored-half](mixed.md) oracle has 6,025.
Neither number proves inclusion for the smaller masks here.

## Same inputs and decisions

The nonordered columns retain the producer's equal prefix and suffix
test, visiting each opening middle once. On this file it is exactly
the live list after the first 32 draws on each of the 120 positions.
Each control box is in device coordinates at scale 1. Group origins
are upper left. X and Y refer to **8-pixel** group columns and rows;
keep the earlier [Hybrid64 limitations](cubic.md) on the coordinates,
sample pattern, paint mode and tolerance. Use only with a proved
width-neutral Tier0 path. This argument can compare both poses as
equivalent width-8 programs: no assumption of equal results across
arbitrary compiler flags, or that switching a real 64-wide kernel
is generally harmless. Keep the 64-wide fallback where equivalence
isn't established. Whole-width fallback remains separate.

For A active groups, the 1080p **varying**, fixed-view union costs
129,600 + 4,100A B of run slot and tile maps for these nonzero sparse
counts. Mean below is decimal MB per group of eight. Keep the opening
IDs and all other terms from [the prior comparison](cubic.md).

| Pre-strip bound | Live ends | Mean MB | Ordered projection |
|---|---:|---:|---:|
| Whole draw box at 8×8 | 59,404 | 16.37 | 56,436 |
| Per-band contour envelope | 17,228 | 4.84 | 12,905 |
| Clip control pairs instead | 16,969 | 4.77 | 12,675 |
| Primitive intervals + winding gaps | 14,736 | 4.16 | 10,380 |
| Only large draws use intervals + gaps | 15,460 | 4.36 | — |

**Ordered** means full value projection onto the covered groups,
not an unordered intersection. Here the PDL fixes original slot
order, placement, paths and paints; visibility changes by binary
group opacity. The 11 duplicated static values are always present.
The only other duplicate pair is nodes 321/419 (visible at 78/99,
in different groups). Thus within any group a changed slot's
value has no replacement elsewhere. Exactly the union of supports
of switched slots disagrees under ordered projection: an occurrence
appears/disappears, or the filtered lists are identical. No such
shortcut for arbitrary animated sequences. The cost of proving
that correspondence isn't included in the ordered column.

## Reconstructing the counts

* **Box:** use inclusive floor(minY/8)..floor(maxY/8) for the draw
  under the actual whole-draw bucket clamp. X = floor((minX−1)/8)
  through floor((maxX+1)/8). Compared to 64×8 this alone saves
  only 14,036 active groups. Blink 2296 covers columns [79,80),
  1090 [151,153); both rows [110,112), i.e. 2 and 4 groups.
* For each line, quadratic, cubic and closing line, include the
  current point and **all** controls and end. A closing line back
  to Move is counted even if coincident. All archived contours here
  explicitly close. In general honor implicit closure, including
  at a new Move and at end. Project that primitive's control box
  with **±1 on both axes**, intersect Y with the draw's bucket
  range. Don't use per-contour or per-segment unguarded Y extrema:
  only the complete draw receives the stock bucket clamp.
* **Contour:** per contour and band, enclose all projected X intervals
  with one interval, preserving every interior gap. Union contours,
  don't bridge independent ones. At width 64 this still marks 35,256
  groups instead of 73,440. A single-contour bounding box alone
  doesn't help the 120 big paths, each of which has only one Move.
* **Pair:** same bands, but take X extrema of controls inside
  [8b−1,8b+9] and of every control pair intersected with the two
  slab boundaries in double, then pad X as before. Pair counts
  include even a degenerate close. Of 1,413,372 pair candidates
  across primitive-band visits, skip a primitive already in one
  group column or wholly inside the expanded slab. That still
  leaves 71,318 visits, 358,113 pairs and 245,295 strict boundary
  crossings. Saving 259 groups total versus contour envelopes
  isn't a reason to buy this calculation here.
* **Gap:** retain each primitive's projected edge interval. At the
  first column **after** it, add [endY > y] − [startY > y] at
  y = 8b + .5. Sum for that draw across x. A gap needs coverage
  if winding is nonzero (odd for EvenOdd); always keep edge tiles.
  Use signed counts without overflow. Include off-left events at
  column zero, even when the edge interval clips to empty. This
  is only an exterior proof: do not omit the left pieces when
  actually preparing any retained tile.
* Why endpoints suffice: outside the marked intervals every
  flattened chord crossing the band lies entirely left or right of
  that gap. Within each primitive the oriented half-open crossings
  at a fixed y telescope to the endpoint difference, including
  reversals. The left set's net winding cannot change vertically
  inside an unmarked tile of that band without a boundary there.
  Its contour is closed, including any implicit closing line. The
  [column guard](cubic.md) covers the rounded evaluated chords and
  piece extents. As a check on this archive, for every interior gap
  between marked columns the net at +.5 also agreed with both
  +1/128 and +4+1/128, the two bit-zero strip samples. No transfer
  to floating analytic accumulation.
* **Large:** refine only if the ordinary padded box reaches 256
  groups (1 MiB of 64-byte history per pixel). This threshold is
  a cost heuristic, not a correctness gate. Exactly 120 outlines
  qualify; the largest other candidate is 144 groups. Apply
  ordinary boxes to everything else. A second walk of the selected
  controls, if needed after discovery, is 280,640 points beyond
  the original 456,588. The selected paths have 146,192 primitives,
  208,142 primitive-band visits and 25,108 nonzero crossing events
  before aggregation versus 209,606, 336,192 and 76,550 refining all.
  After union 3,404 contiguous horizontal runs across all groups
  versus 3,483 refining all. Account for scratch/clears and event
  reduction, not just smaller run storage.

## Two opposing witnesses from the file

* **Keep the gap.** Node 915, only at position 1 (group 192), an
  eight-cubic closed fill. In band 111 its AABB edge spans are
  [77,79) and [80,82); column 79 between them has nonzero winding.
  Isolate this draw in empty/live/empty. Dropping the gap would
  exclude x=[632,640), y=[888,896) of real ink. Over the full
  capture 186 interior group incidences require filling but are
  hidden in the union by other marks. An edge-only classifier
  would appear equally good by aggregate counts alone.
* **Drop the gap.** Node 963, only at position 119 (group 1).
  1,033 Lines and 894 Cubics in one closed outline. In band 83 the
  contour envelope [81,157) reduces to [81,86) and [154,157).
  The 68 intervening columns have zero winding. Its whole box
  alone marked 5,565 groups. The final eight positions, with
  other draws included, cost 6,072 box / 2,070 contour / 1,163
  gap groups. No new picture is needed to identify this witness.

**Decision:** test the large-only rule first against the ordinary
8-wide box and fresh exterior oracle, keeping the standalone filled
gap. If proof CPU cost dominates, even the simple contour envelope
on large draws alone gives 17,937 groups. None of these pre-strip
bounds by itself skips a path conversion or producer store; see
[the separate packet producer](packets.md) for that distinction.

## Direct gather: distinguish empty from held

**Use three states first.** For the no-view, eight-live-input
direct gather model in `a01804a2a:perf/pq_shot/overlay_fold.md`, a held record
still costs a read. On this capture most held blocks are empty.
Keep the dense products; change only which raw Y5 records to load.
At upload use proofs already available, never force a graph hit to
prepare strips. Unknown support is not empty: read normally.

[Counts per group](gather.tsv). Same coordinates, binary visibility,
Hybrid64 gates and width caveat as above. Mark the common 32 draws
once per group using ordinary boxes (1,214 points, 469 verbs;
403 blocks after union). Mark the eight middles by **large_gap**.
Varying takes precedence, then prefix-only, then empty. Here every
pair has exactly the same trim and no suffix. In general require
one common decomposition across *all* steps, include any shared
suffix and any other possible ink, or fall back. Pairwise equality
with opening only proves held outside the varying union, not zero.

With ready **whole-step** may-ink masks there is a simpler rule.
Substitute all ones for each unknown mask. Outside the independent
varying union use their **intersection**: just one known-empty step
proves all eight zero there, even with different pairwise trims.
Inside it use their **union** for the zero test: one unknown step
prevents that shortcut. An empty/live/empty blink would disappear
under intersection here. Otherwise read the individual possible
steps or all of them. This alternative needs no shared-list scan;
the table below prices the pre-strip common-list rule instead.

| Selection | 8×8 record blocks read, all 15 | Mean Y5 MB |
|---|---:|---:|
| Read once outside varying, eight inside | 594,220 | 40.565 |
| Read eight on wide header union, zero elsewhere | 372,480 | 25.428 |
| Read eight on command span union, zero elsewhere | 138,048 | 9.424 |
| Three states: zero, one or eight | 129,483 | 8.839 |
| Step byte with held escape | 116,421 | 7.948 |

One block read = 64 pixels × 16 B. The post-strip rows use eight
times the [union counts](mixed.tsv) in [mixed](mixed.md); they require access
to the producer's information. They aren't per-step occupancy, which
could do better. The three-state map (8,100 B packed per group)
reads 8 × 15,460 varying + 5,803 prefix-only; the other 464,737
blocks take literal uint4 zero. It beats both union rows in each
group on logical record reads. Without refining the big outlines,
the same three-state policy on ordinary 8×8 boxes takes **32.797 MB**:
the wide header union wins against that.

For the byte variant (32,400 B), OR step bit s into each block
touched by middle s. Off-prefix, read just the set bits, except
promote a natural 0x7f to 0xff. On-prefix, emit 0x7f for no middle
(read one actual record and repeat), otherwise 0xff (read all).
Finalize **after** union. In the first group, col 80 row 109 has
middle mask 0x7f without prefix; col 80 row 111 has the same mask
with prefix. Neither can use the held escape. Col 76 row 111 has
mask 1 with prefix: treating the other seven as zero would lose
the axis. Of 403 prefix blocks per group, 155 across the file
have partial middle coverage and 87 have full coverage. Reads =
109,936 middle step bits + 617 missing steps on partial overlaps +
5,803 prefix-only + 65 escapes. Keeping an extra representative of
the common value on partial overlaps instead of reading every step
there saves only (617 − 155) blocks across the file.

Preserve the eight raw contributions **in order**, including every
zero and repeat. Equality includes point alpha. Zero means no overlay,
not black output or zero weight. Keep opening picks independent
(`d4507e353:shaders/regions/compose.slang:147–191`). The control
arithmetic does not check spatial inclusion or native time. Mask
traffic, allocation and producer work are outside the read counts.
