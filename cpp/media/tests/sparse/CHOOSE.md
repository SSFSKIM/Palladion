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
