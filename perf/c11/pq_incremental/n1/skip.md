# Exact replay of changed Screen lanes

**Sparse sixteen used fewer pixel resolves than dense eight on all five
pairs**, with no differing continuous RGB bits, rounded bytes or opening
labels versus dense sixteen. This isolates replay, not elapsed time: the
changing pairs still paid for 32 display programs plus two openings,
and proof reads alone were about 416 MB on the illustration crossing.

| Pair | Sparse 16 pixel calls | Dense 8 pixel calls | Sparse 16 command visits | Dense 8 command visits |
|---|---:|---:|---:|---:|
| Illustration 116–117 | 8,326,189 | 33,177,600 | 91,163,046 | 188,198,400 |
| Linearity 522–523 | 670,123 | 33,177,600 | 1,524,386 | 5,179,648 |
| Wave 158–159 | 239,191 | 33,177,600 | 963,642 | 3,999,232 |
| Wave 640–641 | 468,767 | 33,177,600 | 1,143,744 | 6,631,424 |
| Illustration 11–12 | 2,658,816 | 4,147,200 | 23,781,376 | 23,781,376 |

For the held pair, the SDK already collapsed both shutters. Omitting
empty tiles saved pixel calls but no command visits. Receipts:
`c65a55524:docs/doperpowers/ledgers/2026-12-20-classroom-joint/skip.counts`
and `96cb00bed` in the same directory, `holdout-full.counts` (8mid).

The [driver](skip.cpp) asks whether sampling at sixteen true midpoints
can cost fewer **pixel resolves** than dense eight. It does not try to
reduce geometry work. For each of the same five SDK frame pairs, every
stored display pose still expands and builds the ordinary full strip
program. An SDK-collapsed exposure has one physical pose with sixteen
weights, not sixteen dense passes. Opening labels come from a separate
one-step stock build at the actual start of each frame.

On the first display pose, every lane of a nonempty 64 × 4 tile is
resolved. A never-submitted lane starts transparent. At subsequent
poses, [proof](skip_proof.h) compares the adjacent full programs.
Each dirty bit addresses the original wide tile, local row and column.
The [stock pixel body](skip_resolve.h) runs at that address, including
zero-command resets where ink disappeared. The [fold](skip_light.h)
sees a time-ordered subsequence per pixel; a gap means hold the last
value, not omit its weight. It must compare all eight half words even
if only point alpha differs.

Both final RGB and label vectors become immutable before any dense
resolve, including the synthetic controls. A fresh evaluator recreates
both snapshots, checked against their sealed byte hashes. A full
stock resolve and dense sixteen-step fold then feed the [comparison](skip_check.h).
The independently observed opening labels, all continuous output bits
and rounded bytes must agree. This does not claim a per-step comparison
of every intermediate field. The shuffled resolver control checks the
point-only and overflow cases directly; the pipeline control exercises
entry, hold, palette change, erasure and return.

## Reconciling the work

For each frame, first pixels plus proof dirty lanes must equal both
candidate `skipPixel pixels` and `skipLight submitted`. First command
walk plus `skipProof dirtyWalk` equals candidate command visits. Proof
comparisons do not include the first pose. Count first-mask reads and
writes and every later proof and mask pass; candidate pixel operands
alone omit the cost of deciding what to skip. Command and paint bytes
are logical full-record charges, not traffic measured at a cache.
Overflow counts refer to physically executed calls, not held values.

For the dense eight comparator take the **matching pair** from
`holdWork arm=8mid` in the independent holdout. Its pixel count is
`resolved_pixels`, and its command visits are `commands × 256` because
the stock resolver visits every tile command at every lane, before
testing each column span. Both dimensions are exact multiples of the
tile dimensions. Compare geometry, opening work, proof bytes, retained
buffers and fold events separately. Lower pixel or command counts do
not establish lower elapsed time. The before-dense process high-water
mark includes both published frames; later peaks include the audit.
