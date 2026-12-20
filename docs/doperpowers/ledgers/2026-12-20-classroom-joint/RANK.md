# Dispatching spans over requested sites

[Ranked](rank.h) is an opt-in alternative to [canonical 96-row
dispatch](CANONICAL.md), not an additional stage. Input: the same
sampled Screen histories on the 1920×1080 raster and two frames of
NovaZeeke's Japanese Classroom, Mitsuba version by Benedikt Bitterli
(CC BY 3.0; keep the full staged conversion notice). The study does
not time a renderer, establish a device implementation, choose a
preset or reconstruct uncertified overlay geometry.

## Why rank the sites?

In `510946e02:docs/doperpowers/ledgers/2026-12-20-classroom-joint/stock.counts`
the 396 and 573 requested sites span 1915×1076 and 1912×1073.
Keep all 16 history positions per pair. Summed separately over
the two pair workloads:

* The patch query selects 3,766 visible certified cuts. Its 365
  nonempty band traversals allocate a cumulative 33,457,865 raster
  slots. Of 182,610,850 face-position incidences in the spans only
  20,413 are actually requested. 182,480,348 active-list expiry
  tests remain.
* The fused move query selects 12,400 nonopaque site-steps. Its 384
  band traversals cover 44,385,249 slots. Only 58,566 of 239,838,319
  face-position incidences are requested. The area control selects
  the same sites but ignores the cut geometry.
* These are **sparse sampled histories**, not measurements of the
  full-frame density of live work. Do not add the two alternatives
  or interpret repeated active spans as distinct primitives.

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
more after it. No work or screen slots for the gaps between them.
The row bitset covers whole 64-bit words from the first occupied
word to the last; exclusive prefix counts plus a masked popcount
recover ranks without binary search. Existing coverage, refinement,
face sorting, shading and transfer rules remain unchanged.

## Reproduction and accounting

Coordinator-only overlay `3b9227d62` files `rank.h` and `stock.cpp`
from this directory on the complete `7308c94fb` staging tree.
Same compiler and pair inputs as the stock control, one invocation
per pair: `stock PAIR_FILE --rank < room.txt`. Without the flag the
dense path pays no rank build. Keep both PASS lines and the baseline
rows. Fixtures check a rank at a 64-bit boundary, at 1920, across
empty rows, and an interval falling strictly in a hole.

* Compare `stockRank patch` to `stockDiscovery patch`, and likewise
  for `move`. Do **not** replace a certified patch by an ownership
  shortcut: this stock comparison conditions all visible certified
  sites. Compare the actual band results in memory. Check request
  membership on every step, proof flags and ordered whole/in/out
  IDs, tags, mass and centroid bits at every selected site. The
  replay also compares the transmitted denominator and original and
  revised scene RGB, alpha, target and gain bitwise before resolve.
  Extra shades are **rankAuditOnly**, not production work. Original
  shading, point and pick costs still apply once; the original stream
  supplies the scores. No duplicate projected or illumination oracle.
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
