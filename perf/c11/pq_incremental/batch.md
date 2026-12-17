# Exact cold picks, one geometry pass for a set of points

The [cold click](point.md) solved the no-strip case for a single
question, but independently answering a box of 256 questions made
189,520 segments where a fresh section made 10,052. This arm instead
solves membership as integer intervals in the x coordinate, not a new
image or a colour-donor lookup. [Implementation](batch.h) and
[measurements](batch.tsv). The already-available-section route hasn't
changed.

## Domain and ownership

Use only the opening **current**, already valid, fully expanded Tier 0
display list with its current alpha, entity, order, exact pattern and
tolerance. Hybrid64 or Mask64, at most 16,384 per side and 65,536
supplied points, all on the output. This does not implement job
validation, the 3D backdrop or the pure Analytic gap convention. It
doesn't save the display-list construction, including stroke expansion.
It never consults a colour key, pixels, old IDs or the strip oracle.

Sort requested positions by pixel row then column, retaining their
original ordinals. A successor index skips answered entries. Process
draws from front to back. The first hit retires its **request** even
when the draw's entity is zero. An unanswered point remains zero.
Coincident and shuffled requests don't interfere; each ordinal is
written at most once. The sorted bounds of each pixel row never
change; the next still-unanswered index may be in a different row,
hence the separate exclusive end test. Retire the whole job as soon
as all ordinals are answered.

## One crossing instead of per-pixel evaluation

As in the scalar cold control, use transformed controls for the same
four-pixel strip-row exclusion as stock. Flatten a draw only once
when it has candidate rows. Bucket its segments into pending rows,
cut each by stock make_pieces and discard this draw's work after use.
For each row of four pixels:

* For the opening sample in a piece's pixel row, the stock test inside
  [j0,j1] is strictly t < float(x), where t is calculated in the same
  near/far order as the builder. Integer x is exact throughout this
  domain. Before j0 the piece contributes nothing; after j1 it contributes
  its signed delta. Thus a single event at floor(t)+1 clamped to
  [j0,j1+1] suffices. Saturate before converting; unordered comparisons
  contribute only the later delta. Ignore pieces whose y range omits
  this sample for this part.
* Other events still include them. Mark the touched 4×4 tiles, including
  horizontals, by adding one at the start column and subtracting one
  past the end. Keep a separate winding for gaps from row zero, mask
  bit zero, with deltas at j1+1. Apply all events at a column before
  taking the following half-open run. Where the touch count is nonzero
  take the four point windings; otherwise take the gap winding for
  all four lanes. Unsigned arithmetic preserves winding modulo 2³²,
  using just parity for even-odd.
* Intersect covered intervals with the requested ordinals by lower
  bound and successor lookup. No dense header array, strip commands,
  paints table, tile lists, fragment state or full ID plane are built.

The plain and guarded variants share this sweep. The guard reads the
row pieces first. It may skip generating events if all pending queries
miss the **entire** band from the first to the last touched tile and
the final gap winding is zero. Include x=0 in the band if any piece
lies wholly to the left of the raster. Before that band there are no
left deltas; after the band the gap winding has its final value. If
the entire row consists of offscreen edges, still check the winding.
Rejecting a query just because no individual edge touches the tile
would incorrectly skip filled interiors.

## What changed

Generated cases only. The 1920×1080 test has 2,513 draws including
a deep stack near the selection. A full section builds 10,052 segments,
71,901 commands and 1,142,136 data words once.

* 16×16 box: the guarded batch visits all draws, transforms 10,052
  controls in the bounds pass and flattens 612 draws (2,448 segments).
  This replaces **189,520** independently produced segments for scalar
  cold queries. Still pay 7,498 pieces, 13,445 events, 81,900 comparisons
  and 3,072 successor hops. With existing strips, the [grouped lookup](point.tsv)
  needed only 557 command scans and 1,569 sort comparisons.
* 4,096 scattered questions: all 10,052 segments once, not 883,032.
  Here the guard skips event generation on 18,548 / 21,422 draw-rows.
  It takes 164,534 piece inspections to cut the event count from
  515,945 to 62,420 and comparisons from 2,993,433 to 522,898. This
  still isn't necessarily better than building the section, especially
  if colour is also wanted.
* The dense steep-edge case skips nothing. With one winning click the
  batch flattens only one draw but sorts 26 events and sets up row
  indexes. Keep the scalar cold path available for single questions.
  No elapsed or native claim.

Each batch strategy checked all 426,832 positions across 16 mixed
configurations against fresh strip resolution, as well as the steep
and workload probes and controls for duplicates, empty requests,
position on an edge, frontmost zero IDs and zero/near-zero alpha.
The initial scalar implementation failed the no-repeated-draw check;
unguarded event generation failed the sparse work check. The two
earlier result tables also matched bytewise. See [reproduction](point.md)
for the build and comparisons.

[Table](batch.tsv) columns in order:

1. plain or batch (guarded), case, mode, wide width, position-zero bit,
   full segments, full commands, supplied queries.
2. Draws visited, prepass controls, draws flattened, generated segments,
   nonempty draw-row buckets, segment references in those buckets,
   pieces made, event records.
3. Comparisons in sorts and lower bounds, covered intervals reaching
   the placement search, successor hops, retired ordinals (including
   zero IDs), final scratch vector capacity in bytes, guard piece
   inspections and skipped draw-rows.

The buckets cost two segment-span walks (including tests of pending
rows) and row-range scans, not just the references inserted. The
comparisons omit ordinary loop bounds, branch conditions and the
pending mask and row-index work. Vector capacity covers the sorted
requests, successor array, row indexes, events, bucket arrays, segments
and pieces. Not peak allocation, transient vector growth, flattener
scratch, allocator metadata, stack, output, caller display list or
oracle memory. Comparison counts are standard-library dependent.
