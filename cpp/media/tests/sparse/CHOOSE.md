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
no new cells. Readback is in 64×4 cells after immediate repeats,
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

## Online retention

Use `cuts.py "$out" "$video"` after the three automatic runs. After the shot name the
first two columns are zero-based opening frame and length. Proposed
and used distances count **parts**, not frames: zero proposed only on
the first part, zero used for every full fallback. Slots is 225 for
full, 0 for clean. Bit d−1 of dominated refers to the part d back,
including expired-at-end d=4. Holds bit k compares phase k's digest to
the immediately preceding frame, even across part boundaries. Same
compares the current exact ordered slot list to the preceding part's,
not merely its width. For a hold at phase zero, still charge the full
current cells unless same is set. Later phases always have the same
shape within the part.

The scoring loop already has the exact comparison count that matters:
if the number of matching ordinals equals the old signature length,
the entire old hint is a prefix of the new one. Every future comparison
must then score the newer candidate at least as highly, it wins ties,
and it expires later. This holds even when that newer candidate's
proof fails: there is no second attempt. Retire the older packet set
**after** this cut, not before: it can still supply the current cut.
The audit reconstructs these masks from raw hints, and re-scores at
each opening with only the retained sources. Digest equality is used
for hint selection and retention only, never to omit the damage proof.
The same-shape bit is for this route only: selecting a different sparse
donor needs new ordinals. These counts do not measure live packet bytes.

The [observed schedule](schedule.csv) is the CSV between `schedule begin`
and `schedule end` from `7d85f2e83`. The reduced set preserved every
proposal across 485 cuts, including the final five positions on recap.
History occupancy at opening (descriptors, not distinct buffers):

| Prior parts live | 0 | 1 | 2 | 3 | 4 |
|---|---:|---:|---:|---:|---:|
| Physics | 1 | 1 | 1 | 1 | 181 |
| Illustration | 1 | 17 | 2 | 2 | 38 |
| Recap | 1 | 232 | 2 | 2 | 3 |

Thus the rule reduces typical retention on recap but does not lower the
peak on **any** shot. Conversely, a hint-only ablation replacing all
opening hints with one identical static prefix would force every choice
to lag 6. That is exactly the physics colour-only negative in PERIOD:
8,934,300 staged cells. The observed success depends on draw order.

## From automatic choice to a closed file

The private `JoinedFile.Flight` fixture at `ba387b242` exercises two
**selected** opportunities. It is not a general export path. The
existing recap control uses ordinary entity-sensitive matching and
one earlier part. Physics uses the same colour-only chooser as the
census with four earlier parts and no information before the first
frame of this excerpt. No previous export or revision book. Each part
describes six frames; each admitted phase goes through the same
widened strip and cell remap as the proof. A refusal discards any
tentative successor and starts all six from full expansion. This test
rejects immediate holds rather than taking credit for staging them.
It uses the delivery transport at `6ef9d571a` without early retirement.

Reproduce as for [the recap control](COLD.md#direct-cold-file-control),
then change only `PQ_SCREEN=physics`. Use separate fresh output roots
and set `PQ_RGBA=1` for the RGBA input case only.

- Recap 12–29: one full part, 5 and 6 active histories.
- Physics 144–203: four full parts (three refused hints), then a clean
  part, then 22, 24, 26, 28 and 28 active histories. All six successful
  proposals chose the oldest part. The 192 opening reads the 168 clean
  part. The 198 opening reads 174, itself sparse. Both read and replace
  the same physical slots. The one-part producer at `9928b4a75` failed
  this test at `old_budget`.
- After extracting the common chooser, the CPU replay regenerated
  [all 485 rows](schedule.csv) byte for byte. Both physics input
  layouts and the NV12 recap passed the recording-only test.
  The trace neither executes shaders nor encodes packets.

The software test closes the candidate **before** making a reference.
Every picture is checked against independent dense rendering by
continuous decode and by a decoder restarted at each key, then metadata
and clocks are checked, then the ordered packet hashes are compared
to a fresh dense encode. Container identity is not required. Only a
complete pass with no validation errors may expose the result as
`cold.mkv`.

## Closed files, `ba387b242`

All four passed on validated software Vulkan (Mesa 25.3.6). No
consecutive holds. Reductions refer to new raw readback before
verification, not end-to-end speed. The same fresh full-frame work is
still charged separately to the independent oracle. Figures in bytes:

| Clip | Input | Dense readback | Actual readback | Peak ring buffers | Final file | Fresh encode |
|---|---|---:|---:|---:|---:|---:|
| Recap | NV12 | 55,987,200 | 19,574,784 | 141,950 | 386,381 | 386,419 |
| Recap | RGBA | 149,299,200 | 52,199,424 | 161,695 | 428,413 | 428,459 |
| Physics | NV12 | 186,624,000 | 85,266,432 | 3,253,121 | 8,126,092 | 8,126,130 |
| Physics | RGBA | 497,664,000 | 227,377,152 | 3,567,302 | 8,915,883 | 8,915,929 |

Recap produced 6 dense packets and 30 small-group packets. Physics
produced 24 dense packets and 120 small-group packets. Final packet
payloads were identical to the controls, not smaller. The ring column
is the maximum sum of unique compressed backing buffer sizes after a
packet, **not** peak process memory, transient assembly workspace,
encoder contexts or staging. Both files in each comparison were
discarded after the checks. Retain both layout controls for timing
on a suitable lane, not a default change.

## Held pictures at changing cut boundaries

The additional `PQ_HOLDS=1` control under `PQ_LAG=1 PQ_SCREEN=recap`
starts cold at 48 and ends at 95, inclusively. It uses the automatic
colour-only selector and depth four. The raw hold has one slot.
It is usable on an immediate digest repeat **only** if the same layout
and exact ordered cells are needed. A clean cut retains no raw input.
Compressed reuse still needs the all-phase proof and advances the
encoder even when raw input is staged. The direct join and retirement
crossing is delivery `cac78ff72`. Only after the last phase consumes
its donor can its book and packets retire. Keep the small signatures
to preserve the original score comparisons.

Unlike the no-hold fixtures, this test must account for the 23 repeated
positions. Initial red at `2b4589603`: “hold needs a staged baseline”.
Expected active histories: 225 (full), 4, 1, 0, 0, 3, 4, 4. Nine repeats
can use the previous readback. Twelve are entirely clean. Two need
new strips despite a held image: 60 needs one history where the last
strip had four, 78 needs three coming out of a clean part. A model
ignoring shape recovery undercharges by 144 cells. The dense baseline
also stages repeats: only 25×8,100 cells, not 48 full frames.

At `735586ed8` both validated software layouts passed continuous and
per-key comparison, packet identity, tags and clocks. Exactly 51,372
cells were read back (19,726,848 / 52,604,928 bytes); the bank and
encoder took 52,056 cells, 6 dense and 42 grouped packets. After
each cut exactly one book and six logical packets remained, no
bank-to-ring payload copies. Peak unique ring plus transient join
was 388,738 / 473,736 bytes, not including codecs or readback.
Final NV12 / RGBA files were 1,513,927 / 1,834,401 bytes. A missing
`PQ_LAG` used to run a different comparison silently; verified it now
refuses. This is one chosen example of recovery, not a timed result
or a measurement of retirement in isolation.

## A 60 Hz short tail

Run the held test with `PQ_SCREEN=illustration` in place of `recap`.
This private crossing tests **60/1**, not the fractional rates in
delivery's `548452664`. For fractional-rate controls see delivery
`880d5ba3c`, not this checker's nominal frame rate. The six-frame-only
fixture at `5cc339c28` rejected the 22-position window at construction.
Do not pad the last four frames or extend the packet clock.

At `6b5bebf56` both validated software layouts passed the closed-file
and fresh packet checks, with continuous and per-key decodes. Source
306–327: 6 dense frames, 12 updating 19 histories, then 4 clean.
The two sparse masks match as ordered IDs. Eight repeats at 316–323
use staged readback, still advancing the encoder. The remaining four
repeats are clean. Only four phase packets remain after retirement.
Local time starts at zero. The last frame starts at 350 ms and the file
ends at 367 ms. Seven nominal packet durations differed from the
adjacent boundary difference in each file. Check every rounded absolute
start and the declared end, never sum nominal durations.

- 51,336 newly read cells vs 81,000 dense after staging, including
  48,600 for the first part alone. 56,808 encoder input cells.
  6 dense and 48 grouped packets. Not a steady-state rate.
- NV12 / RGBA readback 19,713,024 / 52,568,064 bytes. Unique ring plus
  transient join peaked at 2,727,598 / 4,751,679 bytes. All 5,011,821 /
  8,729,044 bytes of the final files read and checked.

## Decision

Advance the four-part chooser and a fixed one-part control to a
finished-file comparison, **not** to a default. Use the same inputs,
codec, grid, clock, frame holds and verification obligations for both
and for dense redraw. Charge cold setup, signature selection, rejected
work, bytes in flight, drain, closed-file checking and publication.
A sparse bank can issue more encoder calls even while moving fewer
bytes. The 2,909-position study verifies programs and models staging;
only the four selected excerpts have a closed-file comparison. Neither
establishes which route finishes first on native hardware.

The tested package hashes and ordered keys belong to the frozen
versions in BANDS. Keep the corresponding schema and executable;
a new font, SDK or schema needs new inputs and controls together.
