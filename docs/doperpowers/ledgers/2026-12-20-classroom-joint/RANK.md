# Dispatching spans over requested sites

**Use ranked dispatch for a sparse, widely scattered request list;
keep the dense sweep available.** The measured gain is in discovery
and queue work, not fewer local face tests or shades. At actual
cut density the empty-row shortcut almost disappears, and retaining
a whole pose grows the output buffer. No timings, GPU performance,
render setting or full-frame correctness claim.

[Ranked](rank.h) and [canonical 96-row dispatch](CANONICAL.md)
are alternatives. Private CPU studies on 1920×1080 Screen histories
over NovaZeeke's Japanese Classroom, Mitsuba version by Benedikt
Bitterli (CC BY 3.0; keep the full conversion and licence from
`01fd2283d:perf/c11/library/classroom/`). The overlay and backdrop
are separate inputs. The comparison does not infer geometry for
uncertified overlay steps.

## What passed, and at which layer?

Pins below refer to `docs/doperpowers/ledgers/2026-12-20-classroom-joint/`.

* **Sampled histories:** `8d3b405ea` → `2a0590e3e:…/rank.counts`.
  Both input digests and all 40 retained original workload headers,
  discovery/geometry rows and stock PASS lines match
  `510946e02:…/stock.counts`. The exporter
  (`510946e02:perf/pq_shot/stock_pair.inc`) takes one deterministic
  coordinate per 128 display pixels, then keeps the complete 16-step
  history only if any step has a certified edge. There are 396
  sites for 200→201 and 573 for 535→536. On the same 15,504
  site-steps per arm, **Patch** requested the 3,766 nonopaque
  certified cuts; **Move** requested all 12,400 nonopaque steps.
  The arms overlap. They do not represent 16,166 distinct pixels.
  Each scored step still uses the original Mid8 classroom pose at
  f59 or f60 and the original opening picks.
* At each request, the band and rank paths matched the uniform
  decision and ordered whole/in/out face, tag, mass and centroid
  bits. Replaying the shade at the returned moments also matched
  transmission and both pre-resolve Light values bitwise. The
  extra 4,744 / 16,359 replay shade calls were checks only.
  The coordinator reported 110 score rows unchanged. The retained
  rank extract does not contain those rows; the program scores
  the original stream, not two independent final images. The 816
  uncertified partial steps (747 + 69) still lack a clipped truth
  in the stock comparator.
* **Full cut population at one pose per input:**
  [density.cpp](density.cpp), `85bfa2664` → `997dfb288:…/density.counts`.
  The producer exported every qualified nonopaque cut at j=0.
  In frame 200: 16,909 eligible minus 684 saturated = **16,225**;
  in 535: 15,625 minus 287 = **15,338**. Both used the same
  classroom view at 59.0625. **All 31,563** matched the bands on
  flags and ordered IDs, tags, mass and centroid bits, including 42,539
  whole-face records. There were 25,769 uniform proofs and 5,794
  unresolved sites, 75 of them single-owner after refinement.
  This run checked **geometry only**: no shading, pixel comparisons,
  independent projected oracle, picks or temporal integration. Both
  arms share the same local arithmetic; agreement tests the new
  dispatch, not that arithmetic in isolation.

## Price at lower and higher density

Banded → ranked. Sums across both inputs, except maxima for byte
counts. The sampled columns each cover **32 poses**, the full
column **two**. One ranked pass per nonempty pose, no inter-pose
reuse. Do not compare column totals as if exposure counts were equal.

| Work | Sampled Patch | Sampled Move | Full cuts, j=0 |
|---|---:|---:|---:|
| Request sites per pose, mean | 117.7 | 387.5 | 15,781.5 |
| Nonempty traversals | 365 → 32 | 384 → 32 | 24 → 2 |
| BVH nodes | 1,280,255 → 272,242 | 1,685,614 → 334,670 | 128,948 → 31,390 |
| Leaf triangles | 1,640,804 → 291,582 | 2,480,837 → 416,775 | 206,570 → 50,767 |
| Projection divisions | 11,649,640 → 2,251,252 | 16,627,280 → 2,999,576 | 1,338,868 → 328,000 |
| Row gate tests | 89,673,854 → 555,384 | 119,506,946 → 2,642,945 | 8,929,974 → 3,722,415 |
| Slots walked | 33,457,865 → 3,766 | 44,385,249 → 12,400 | 3,080,928 → 31,563 |
| Start events | 17,268,565 → 19,182 | 22,683,938 → 55,434 | 1,561,201 → 58,641 |
| Expiry tests | 182,480,348 → 4,574 | 239,681,256 → 14,363 | 16,430,334 → 161,925 |
| Local triangle setups, either arm | 20,413 | 58,566 | 172,288 |
| Dominance tests | 14,309 → 14,787 | 38,431 → 40,349 | 119,286 → 121,777 |
| Polygon splits, either arm | 13,392 | 42,685 | 124,035 |
| Peak queue B | 4,569,464 → 75,180 | 4,569,464 → 127,436 | 4,620,544 → 905,212 |
| Peak returned B | 11,576 → 31,440 | 24,928 → 105,720 | 1,328,080 → 3,791,272 |

Ranked costs **in addition** to the right-hand work above:

| Directory and lookup work | Sampled Patch | Sampled Move | Full cuts, j=0 |
|---|---:|---:|---:|
| Selected-site build visits | 11,298 | 37,200 | 94,689 |
| Prefix words | 5,541 | 27,441 | 42,549 |
| Tile table cells | 253,936 | 265,595 | 16,698 |
| Tile count probes | 531,645 | 723,575 | 82,000 |
| Triangle-row visits before x rejection | 1,124,921 | 5,383,025 | 2,063,910 |
| Rank calls incl scatter | 197,508 | 996,216 | 1,472,807 |
| Popcounts incl prefix build | 96,065 | 714,907 | 1,451,622 |
| Spans dropped after rank lookup | 77,689 | 436,474 | 661,981 |

The compaction scan still reads 15,504 sampled records per arm.
Peak compact input grew 2,560 → 10,240 B in Patch and 4,608 →
36,864 B in Move. Full-cut input was already selected and row
ordered: 519,200 / 490,816 B, with 65,824 / 168,416 B peak extra
band inputs respectively. Linux process peak RSS including both
paths, retained outputs, scene and checks was **28,311,552 /
28,151,808 B** under a 960 MiB address-space limit. This is not a
per-path memory difference or a bound on other footage. Do not
subtract separately observed peaks or assume the smaller queue
saves its full size once the larger output is retained.

### Density changes which work remains

The full producer counted 518,736 eligible cuts before saturation
across the original 32 poses versus 3,912 sampled (132.6×). That
is **not** a multiplier for the work table. The two full j=0 sets
each cover less than 0.8% of the raster, yet hit 1,080 and 1,077
rows. Empty rows eliminated 89.3% of potential triangle-row visits
in sampled Patch, but only 0.45% at full cut density. Empty tiles
rejected 41.6% → 24.5% of queried rectangles. Rank still dropped
661,981 of 720,622 candidate spans after the gates in the full
case. It did not remove the cost of finding them. Even on the same
camera, the smaller 535 set needed **100,640** local setups vs
**71,648** for 200. The distribution relative to geometry matters.

The one-pose result is not a replay of every unsampled history or
a dense full-screen Move run. The pair reader itself caps retained
sites at 65,536; the density driver bypasses it for individual cut
sets. In dense regions tile and row rejection can vanish, leaving
directory construction and rank probes in addition to the same local
work. Measure that crossover before replacing the dense path.

## Preserving membership

One nonempty pose query builds an integer directory, traverses the
world tree once and scatters results back in caller order. The
directory is rebuilt on each request, not assumed resident. Reject
a projected node or triangle if its outward-rounded rectangle misses
the request box or if a summed-area table over 16×16 tiles proves
that the touched tiles have zero requested sites. Include every
partially touched tile. A nonempty tile only admits further work.

Jump to nonempty rows in the rectangle and reject disjoint occupied
x ranges. Apply all five original gates with the **unchanged**
triangle endpoints, never the request endpoints. Only now intersect
with the request box. For each surviving half-open interval [l,r)
map both endpoints to the number of requested positions preceding
them in raster order. This maps precisely to positions with l ≤ x < r
on that row. Coincident ranks imply zero requested sites. Otherwise
push one start event with an exclusive end rank. An event spanning
k requested sites needs k−1 internal expiry tests and at most one
more after it. No active-list walk or site slots for those gaps.
The row bitset covers whole 64-bit words from the first occupied
word to the last; exclusive prefix counts plus a masked popcount
recover ranks without binary search. Existing coverage, refinement,
face sorting, shading and transfer rules remain unchanged.

## Reproduction and accounting

Coordinator only, same staged scene and strict C++20 build as stock.
Use `8d3b405ea` for the sampled comparison, one invocation per pair:
`stock PAIR_FILE --rank < room.txt`. Without the flag the dense path
pays no rank build. Keep both PASS lines and the baseline rows.
For full cuts use `85bfa2664`, `density CUT_FILE < room.txt`, where the
file starts with frame and count, then unique x y a b c rows sorted
by y then x, local ink a·u+b·v+c ≥ 0. Require PASS density. Controls
check the 64-bit boundary, x=1920, empty rows and a span in a hole.

* Compare `stockRank patch` to `stockDiscovery patch`, and likewise
  for `move`. Do **not** replace a certified patch by an ownership
  shortcut: this stock comparison conditions all visible certified
  sites. Original shading, point and pick costs still apply once;
  do not add the verification-only re-shades to either alternative.
* In the rank block, `slots` is the compact site count and
  `spanLength` is the number of local setups, not spatial length.
  `rectSlots` is the unswept full-pose rectangle; `spatialLength`
  is the raster span length after skipping empty tiles and rows.
  Charge three build visits per selected site, row initialization,
  forward/backward scans, prefix words and popcounts, tile table
  and queries, endpoint lookups including empty spans, scatter and
  all downstream setup and clipping. The tile and row skips are
  part of this candidate; a gain cannot be attributed solely to
  rank lookup.
* Peak queue includes direction-independent row metadata, bit words,
  prefix table, tile counts, dense-rank slots, starts and active IDs.
  Component maxima need not coincide. Also inspect compaction and
  per-pose output capacity: a full sparse pass can retain **more**
  output than one band. Payload counts exclude allocator metadata,
  recursion, temporary masks and concurrent verification buffers.
  Structure sizes and operation counts are not interchangeable units
  of time. The full-raster dense case is not the intended workload.
