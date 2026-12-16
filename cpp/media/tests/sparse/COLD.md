# First render from a preceding key interval

No previous export. The packet source for ordinal j, phase k is j at
the same phase k of the immediately preceding six-frame interval, **not**
the immediately preceding frame. Use one source for a complete entropy
history from the keyframe, even across holds. A short terminal interval
may copy just a prefix. The first interval and a refusal at any phase
require complete pictures for that entire interval. This is a private
CPU study: one step, Hybrid64, no IDs, fixed background policy, 1080p,
225 slices. No codec or device is run by the study.

A selected display list does **not** have enough information to seed the
next interval (recap position 18 at `ac6090544`). Carry every matched
draw's support from the previous book, even for fully inactive draws.
Compute new bounds for unmatched draws from the current expansion already
needed for the damage test. Keep all current ordered content hashes.
Never merge two partial books on a fallback: start the next one from
the complete interval. At most two 1 MiB books live, plus six full
descriptions and changed geometry. No old descriptions or old raw
pictures are inputs to the witness.

For each non-dense phase, check the omitted **complement** of the
interval mask against the same phase's previous freshly expanded
program; check the packed current selection against the corresponding
cells of the complete current program. Also compare the successor's
stored boxes with independent full expansion, including any which are
never read again. The verification-only six previous full buffers are
not a proposed rendering cost. Check ordered IR keys against the original
side of the frozen pairs from [BANDS.md](BANDS.md).

## Accounting

The model distinguishes encoder input cells at all positions from
newly rendered cells. The baseline can stage one immediately previous
raw picture on an exact description hold. The rolling arm may likewise
keep its previous raw input, but assumes **no** staging across a change
of slice list or a clean interval. An unchanged held frame with new
nonempty demand is charged again. No hold makes fresh codec input free.
The census constructs every program even on holds; the reported segment
charge models only the strip builds that would remain after staging.
It doesn't discount the proof itself (including failed preparations),
the active holds' memory, or the cost of discovering holds and preparing
and checking output. A full fallback models one dense submission per
position. Sparse calls are the 16/4/1 grouping, not the slice count.

Build private release `pq-cold` with `PLD_PRIVATE_WORKER=ON`.
In the same environment as BANDS, with the verified originals:

```sh
for s in physics illustration recap; do
  build/release/bin/pq-cold "$video/$s.pldn" > "$out/$s.csv" || exit 1
done
python3 -IB cpp/media/tests/sparse/cold.py "$out" "$video"
```

## Comparison boundaries

The charge is in 64×4 cells per input. A full picture is 8,100 cells;
one 15×15 slice is 36. Multiply the cell count by 384 bytes for NV12
or 1,024 for RGBA. A submission of 16 slices is one encoder packet
but 16 entropy states and 16 CRCs. The packet ring does not make the
closed output smaller. Charge a full encoder, sparse bank, six encoded
packets and the writer together. The 30 fps transport is a separate
experiment: the 60 fps illustration row belongs only to the producer.

The wider capacities are **projections** on cuts for which all masks
were known, not verified extra selections. At 113 the strip has at most
4,068 cells: the next history would exceed the 16,384 pixel height
limit. Keep the dense fallback on earlier proof refusals. Two books
with one digest per draw describe the entire last interval independently
of its own input source, so changing the capacity does not change the
following comparison. The aligned coarser-grid result for a revision
does not set a sufficient capacity for a first render.
