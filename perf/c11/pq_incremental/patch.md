# One static encoding, recover only promoted edges

**Keep a sparse option, not a universal replacement.** On the generated
32-pose [contact sheet](sheet.md) a single static build needs 5,005,016
bytes of immutable command and coverage data instead of 12,814,168.
Given one publication of that range, the full sequence publishes
6,096,808 u32 words vs 7,577,768 for the owner-filtered full-page control
(19.5% less), 7,668,692 for [the previous merger](stream.md) and
43,599,626 fresh. On broad contact the patch loses to fresh on pose
one and to **both** two-page routes cumulatively on pose two. These
are CPU work counts and logical sizes, **not** timings, transfers,
or evidence that a graph can bind these pages. The [residency
limitation](admit.md) stands. No change to renderer, graph or store.

## Recovering the second form

[Probe](patch.h), [table](patch.tsv). Same fixed track membership,
paint order, standard pattern, 64×4 groups and per-pose ID rebinding as
the [direct reader](stream.md). No use of previous pixels, labels or
pose number as a key. Two moving tracks still build both forms every
pose. The static track builds Hybrid64 once. During that sweep record
the draw index for each locally analytic 4×4 cell, **even if no
command emits**. There can be only one edge-bearing draw there.
Keep the static flattened segments and strip-row buckets, not the
source draw pointers or contours. One instance per immutable source;
nothing here detects an arbitrary change to that source.

On each pose intersect static analytic bits with the union of moving
touch bits. This selects all and only the static promotions: the
static draw was alone and another draw now touches the same cell.
For each set bit look up the exact cell index in a 512-set four-way
FIFO host cache. An entry holds the tag, op and space for 32 mask
words. Conflicts affect work, never correctness. Misses rerun the
pinned builder's piece generation on **that draw's entire strip row**.
Only the requested four columns accumulate winding. To the right of
a piece's last candidate column add its full signed sample interval;
within the candidate range use stock near/far thresholds, strict
comparison and sample range. A local edge list alone loses winding
from the left. Fewer than 16 bucket entries suffice for four bit
planes; otherwise conservatively use 32. Reclassify as empty, fill
or mask after applying the draw's fill rule. A hit skips this work,
**not** the per-pose patch copy or publication.

Replace just this owner in the merge. In the ordinary stream discard
a promoted cell only for its owner, including inside a fill span.
Other paints pass untouched. Insert the replacements in paint order,
coalescing adjacent same-op spans; mask data was appended in column
order. A cell with no old command can still gain one and vice versa.
A whole-cell patch initially copied unrelated fills; it needed 118,488
intermediate commands on the broad pose. The owner patch needs 30,013.

The same improvement must be available to the baseline. **Filtered**
still does both complete static builds, but uses the owner test on
both streams, retaining only the owner in the mask alternative.
**Dual** is the earlier whole-cell selector. **Fresh** is stock on
the entire current input. The filtered and patch arms stage identical
command counts and page probe counts on every tested pose. Compare
all arms with fresh ordered paints, ops and coverage words in every
cell (including hidden draws), lists, complexity, RGBA bytes, four
point alphas, IDs and overflow. The flattened validation control and
fresh oracle are not inputs to recovery.

## What the saving costs

* 16 original poses then 16 shuffled edited poses, retaining static
  state. Patch costs 3,710,232 then 2,386,576 publication words;
  filtered 5,415,544 then 2,162,224. The revision **alone** is more
  expensive to publish after the two-page bootstrap. Both charge
  the prefix once, current headers, lists, commands, all paint slots
  and both forms of moving data as in [stream](stream.md).
* Fresh processes 321,512 segments, dual and filtered 30,712, patch
  20,836. The 9,876-segment second static build is absent. Recovery
  is extra work: 259,200 wide tests, 16,421 promotions, 34,659 tag
  probes, 1,850 misses, 576 evictions. Misses revisit 4,459 bucket
  references and make 13,133 pieces, 4,888 sets of 64 thresholds,
  6,381 64-way comparisons and 26,959 winding additions. Each miss
  also classifies 16 pixels. There is no row cache across misses.
* 14,729 masks, 894 fills and 798 empty results. Pay for 9,935 sort
  comparisons, 14,123 intermediate commands and 471,328 data words.
  The patch merge checks 166,406 static spans and 50,678 owner cells,
  inspecting 612,164 cursor heads overall. Filtered checks 241,451
  spans and 101,356 owner cells, inspecting 840,938 heads. Both
  stage 2,312,075 commands vs 2,307,021 fresh; no resolve skipped.
* Local host capacity: 6,919,720 B of track parts plus 1,797,336 B
  for the patch (cache, owner array, saved items, buckets, segments,
  piece and command scratch), vs 15,350,696 B of parts plus 518,400 B
  owner storage for filtered. The dense patch grows the parts to
  15,262,008 B **before** 1,797,400 B recovery state. These are
  maximum observed capacities in this build, not peak RSS. Parts
  include temporary patch headers, commands and data. Exclude the
  common 565,656-byte prefix, source, builder scratch, address table,
  final outputs, validation, vector growth and allocator overhead.
  The per-pose capacity census walks saved items for measurement.

## Where not to use it

The zero-command sliver enters then leaves two cells. Both need
repair despite no moving command; patch publishes 188 words vs 252
filtered and 192 fresh. The fixed cache alone makes this a poor
standalone workload. Additional exact checks cover 16 overlapping
contours with both fill rules, an analytic Q8 tail becoming empty,
and a slope-2048 edge passing exactly through sample 18.

For the negative control add 270 zero-area horizontal lines across
the sheet at pose zero, translating by 1/8 pixel per request and
disabling them on the third. They emit nothing but touch every row
when enabled. Of 38,567 promotions, 35,102 need mask data; 1,395
become fills and 2,070 empty. All 38,567 miss on **each** of the
first two poses: 154,268 probes, 90,513 references, 275,505 pieces
and 602,565 winding additions per pose. After leaving (456 promotions
from the original motion) and returning, 38,561 miss. Equal-looking
output or small phase change is not a locality guarantee.

When tails match as here, patch minus filtered publication in words
is exactly **32 × cumulative payload masks − 1,952,288** for one
static admission. They tie at 61,009 payload masks, including repeats.
This is not a time cutoff or an online policy. The dense cold pose
costs 2,656,116 patch vs 3,485,140 filtered and 2,195,378 fresh.
The next costs 1,404,862 vs 281,598 and 2,195,378. Two-pose totals:
4,060,978 patch vs 3,766,738 filtered, 4,051,774 dual and 4,390,756
fresh. Even with owner filtering, the dense arms stage 73,217
commands vs 65,587 fresh. Prefer fresh on a one-off broad change;
for repeated dense contact compare filtered dual, not the earlier
split-heavy merger. The residency budget and CPU recovery cost can
reverse a publication-only decision.

**How much is laziness worth?** The broad case also bounds a
stronger eager control. It demands every possible static alternative,
only 35,102 of which have payload. Packing just those 1,123,264 words
once after a second build (or generating them eagerly from the row
buckets) would remove 829,024 unused words from filtered. At matched
tail lengths that projects to 6,748,744 words on the local sequence,
so lazy recovery saves 9.7% against that projection. It would tie on
the first dense pose, then lose. This is arithmetic, not a measured
arm; charge the eager construction, compact indexing and any offset
rewrites before treating it as a performance comparison.

## Reading the table

The four consumer rows use [stream.tsv](stream.md)'s columns (last:
publication words). Two diagnostic rows per stage:

* recover: queries, probes, misses, evictions, bucket references,
  pieces, threshold arrays, 64-way comparisons, winding additions,
  mask/fill/empty cells, wide tests, static span checks, owner tests,
  sort comparisons, intermediate commands, mask words, extra bytes.
* prepare: fresh segments, common Hybrid segments, all second-build
  segments for dual then patch, built commands for dual then patch
  (before recovery), part capacities in bytes in the same order,
  filtered span and owner tests, filtered owner-array bytes.

Reproduce on the assigned Linux CPU, from this pin. Capacity and
sort counts depend on the host ABI and standard library.

```bash
set -e -o pipefail
d=perf/c11/pq_incremental
bash "$d/point.sh" patch
build/patch | cmp - "$d/patch.tsv"
```
