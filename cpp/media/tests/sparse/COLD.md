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

## Three original sequences

The CPU study sources at `404522cf7` (actual build `15d7b3a65`) passed
all 2,909 ordered keys and all support, clean-complement and selected
program checks. Counts are positions, not intervals. The first six of
each sequence are included. No external input data is committed.

| Input | Full | Sparse | Clean | Holds | Recoveries / cells | Dense staged cells | Lag staged cells | Lag codec input cells |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Physics | 1,110 | 0 | 0 | 7 | 0 / 0 | 8,934,300 | 8,934,300 | 8,991,000 |
| Illustration | 252 | 48 | 60 | 74 | 1 / 8,100 | 2,316,600 | 2,028,492 | 2,074,464 |
| Recap | 150 | 756 | 533 | 663 | 13 / 9,468 | 6,285,600 | 1,182,996 | 1,350,432 |
| All | 1,512 | 804 | 593 | 744 | 14 / 17,568 | 17,536,500 | 12,145,788 | 12,415,896 |

Codec input would fall from 23,562,900 cells: 5,738,724 held cells
and 5,408,280 nonhold cells removed. Only the latter count towards
incremental readback savings; subtract 17,568 cells for lost staging.
Modeled encoder submissions instead **rise** from 2,909 to 3,444.
Staged segment charge falls from 78,585,730 to 65,982,375. The witness
and support builds charged 1,317,476 group hashes, 2,564,441 points
on the changed side, 56,467,562 for dense seeding, and 5,929,960
gathered snapshot bytes. Matched boxes and measured changed boxes
are carried without a second path walk. Peak used per book: 34,812 /
479,520 / 68,544 bytes (not the two-book reservation or process peak).

**Advance on the recap; always keep a cheap way out for motion.**
At cap 46 the recap charges 22 full intervals solely for capacity.
Cap 79 would change nothing, cap 96 or 113 projects 11,771,784
total input cells. Physics is a real negative: 179 intervals exhausted
the old-support budget, five changed every current draw, and one was
the initial interval. More codec slots cannot address those refusals.
Illustration fell back for all-changed on 41 intervals. Motion may
still have repeatable pixels; this witness doesn't prove them. A
blind always-on trial spends work even on every failed proof.

This population is highly concentrated: the recap accounts for
5,102,604 of the 5,390,712 avoided readback cells (94.7%). Excluding
that one shot leaves just 288,108 out of 11,250,900 (2.56%), versus
30.7% pooled. None of these fractions estimates studio throughput.

## Direct cold-file control

In the private release configuration with `PLD_PRIVATE_BOUND=ON`,
set `PQ_MVT_DIR` to the verified inputs, `PQ_WORKER=1 PQ_BOUND=1
PQ_LAG=1 PQ_SCREEN=recap`. Use `flight.sh trace-vulkan` for the
producer and the validated `flight.sh lavapipe OUT` for the files.
Set `PQ_RGBA=1` only for the second layout. Leave `PQ_BANK`,
`PQ_ATLAS` and `PQ_WORKER_CUT` unset. Use a new root on each run.

This is a deliberately chosen opportunity, original recap 12–29.
No immediate holds. Start from nothing, then use 5 of 225 histories
for the second interval and 6 for the third, with the second interval
itself supplying the third. No revision book, previous export or raw
atlas. This fixture must refuse instead of falling back if it doesn't
exercise exactly those counts. The direct handoff uses the delivery
lead's `5db0bbf58` transport. The earlier red trace at `15d7b3a65`
ran the revision writer and failed the no-seed test.
