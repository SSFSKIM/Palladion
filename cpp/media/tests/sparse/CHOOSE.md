# Choose the earlier part, don't predict the image

The [period test](PERIOD.md) was told which source part to try. Here
the producer gets only the ordinary in-order input. The diagnostic is
still private CPU-only; it selects programs, not encoded packets. It has
seen all three inputs in development and isn't a holdout prediction.

Keep the latest four complete six-position intervals. For the opening
frame of each interval, hash up to the first 16 visible draws using the
colour-only record format. Score each available interval by how many
of these ordinal hashes match at the same ordinal. Choose the most
matches; ties prefer the most recent source. Use no scene name,
authoring time, geometry heuristic or information from a future phase.
This is an extra visible-list pass and hashing, accounted separately
from the normal proof. A part with no matches still tries its nearest
donor: this study tests selection, not a cheap rejection classifier.

Run **one** normal damage proof per phase against the selected donor,
stopping at the first refusal. No backtracking on failure; charge the
whole cut dense. Keep the grid, cap and recovery rules of [COLD](COLD.md).
Only a completed proof for every phase can license copying a history.
Check the ring generation, donor key, every admitted omitted program
(colour only), selected program (including entities) and successor
bounds against freshly expanded controls. Keep four previous books and
one in preparation. Updating an earlier phase of the oldest source
cannot overwrite a later phase of that source. Comparison-only full
programs are not part of the proposed retained state.

Build private release `pq-cold` as in COLD. Use the same frozen original
inputs and fresh output directory. The analyzer checks the ordered IR
keys and verifies each source digest against the actual earlier timeline.

```sh
for s in physics illustration recap; do
  build/release/bin/pq-cold "$video/$s.pldn" auto > "$out/$s.csv" || exit 1
done
for s in illustration recap; do
  build/release/bin/pq-cold "$video/$s.pldn" colour6 > "$out/$s-colour6.csv" || exit 1
done
python3 -IB cpp/media/tests/sparse/detect.py "$out" "$video"
```

The matched six-position colour-only comparisons on illustration and
recap use the same executable. Physics has two prior controls at
`7bf0649e8`, lag 6 and lag 24, both colour only. A delta counts extra
readback cells against each historical or matched fixed-distance choice,
including lost staging, not prediction error or elapsed time. The
historical controls are not available to the selector. The 16-record
hint is a fixed, deliberately small sample; a long static prefix can
hide all the motion and a change in the first phase need not persist.

## Result at `4fe762b24`

**Try the four-part ring.** One chooser matched the useful fixed
readback count on each of the three inputs, without knowing the
period. That isn't a claim of equal cost. The hint inspected 194,802
draws, encoded 861,086 bytes for 7,728 extra hashes and made 30,432
comparisons. The book and packet retention is four parts even on a
shot that never uses the oldest. No timing or encoded files here.

| Source | Chose 6 / 24 back | Proved 6 / 24 back | Staged without proof | Staged with proof | Codec input |
|---|---:|---:|---:|---:|---:|
| Physics | 58 / 126 | 0 / 123 | 8,934,300 | 3,396,060 | 3,436,560 |
| Illustration | 59 / 0 | 18 / 0 | 2,316,600 | 2,028,492 | 2,074,464 |
| Recap | 239 / 0 | 215 / 0 | 6,285,600 | 1,182,996 | 1,350,432 |
| All | 356 / 126 | 233 / 123 | 17,536,500 | 6,607,548 | 6,861,456 |

Neither intermediate distance was selected. Exclude the first, unseeded
part per input from the choice columns only. All 2,909 ordered frame
keys matched. Of these positions 774 ran dense, 1,494 sparse, 641 with
no new cells. Readback is in 16×16 cells after immediate repeats,
including 33,768 cells of recovery on 16 holds with incompatible staging.
Codec input is before holds, against 23,562,900 dense cells. Staged
segment count fell much less, from 78,585,730 to 58,953,566; never
multiply a time estimate by the cell ratio. The proof and seeding
charged another 1,307,197 group hashes, 2,840,604 damage points,
41,030,214 seed points and 12,543,456 gathered snapshot bytes.

The physics hints chose 24 at 300/306/312, with 25/24/25 histories,
and 6 at 612/618/624, all refused. Even three choices of 24 failed
proof. No packet may be copied merely on the score. Next connect the
proved distance (zero on full fallback) to the bounded transport;
include the cost of four sets of compressed buffers. Retain the
one-part control for a direct test of that tradeoff.
