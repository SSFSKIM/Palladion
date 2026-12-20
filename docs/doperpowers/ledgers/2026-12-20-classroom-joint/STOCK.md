# From real screen records to a moving view

**Spend the geometry budget on visible area across the shutter.**
Repairing even every certified cut on top of four point samples
left a 6.27-code peak error in the frame change. Averaging light over
each visible face, conditioned on those same cuts, matched the
rounded changes of the hybrid reference at all 969 selected sites.
The reference assumes independent light at steps with no certificate.
This experiment does **not** validate that assumption. See the
[full transmission study](FIELD.md) for how to test it.

## What the test actually compares

The [2D producer](../../../../perf/pq_shot/stock_pair.inc) uses original
illustration positions 200/201 and linearity 535/536. Choose one
coordinate per consecutive 128 display pixels, then keep all 16
ordered observations if **any** carries an isolated cut. This admits
396 and 573 positions from two samples of 16,200; not a full-frame
quality estimate. Never choose by lighting, eraser label, motion
or point error. Align the eight authored slots by index with eight
midpoints in the Japanese Classroom at 59/60, not by absolute time.
These are deliberately combined inputs, not authored shots.

[Receipts](stock.counts), `7308c94fb`. 15,504 pixel-poses, 3,912
certified cuts. Of those cuts, 146 packed opaque and 133 clear.
All 3,766 nonopaque cuts were conditioned, including the clear ones.
667 had multiple backdrop owners, 158 despite equal four-lane IDs.
On 197 adjacent poses eligibility changed without a packed-state
change, and once the entity changed with equal packed state. Keep
the ordinary colour-run key, not its geometry or pick, across a
matching state. The max difference between the independent source
transmission and the candidate calculation is below 2e−14;
using packed alpha could move the denominator by .03472.

The [independent reference](STOCKREF.md) clips a projected depth
partition and integrates transmitted light. The candidate works on
the decoded record, not the original geometry. There were no eraser
hits in this sample. Measure the change in the **original picture**
between adjacent frames, not an edit-effect error (zero here for
all methods). Pool `stockScore jump` base SSE over 3×969 channels.
A differing jump is a pixel with any channel different after rounding
the endpoints. The two quadratures agreed within 1.1e−10 continuous
codes on this signal. Neither verifies shutter-time convergence.

| Backdrop estimator | RMS | Peak | Different jumps | Point rays | Area shades |
|---|---:|---:|---:|---:|---:|
| Four points | .36788 | 9.111 | 150 | 49,600 | 0 |
| Replace all certified steps, points otherwise | .30985 | 6.272 | 124 | 34,536 | 4,744 |
| Whole visible areas, independent ink | .11525 | 2.255 | 31 | 0 | 16,632 |
| Transmitted area on certified steps, whole otherwise | .00000183 | .0000345 | 0 | 0 | 16,359 |

Add discovery, the original opening pick check and run processing
to these counts. No time or GPU claim. [Ranked dispatch](RANK.md)
checks two layouts against the same sites, then tests full-density
geometry separately. Neither measures a dense 1080p resolve.

## How much edge traffic?

[Original census](../2026-12-20-stock-cut.counts) and
[wire](../2026-12-20-cut-wire.counts), **different frames from the
paired test**: 16 illustration and 40 linearity poses. The extra
28-byte records took 7,211,456 and 17,752,672 B. The independent
strip packets used **1,877,918 and 1,948,170 B**, including empty
strips. This adds about 2.31% and 16.55% to the respective
81,318,896 and 11,770,880 B command/header/data counts. These
packets don't replace that work. The short oscillating trace
counterexample costs 53,766 B **extra** for 16,080 B of stock
in one active strip. Use this representation selectively.

The framed literals at `315a09f6e` needed 53,708 B for the
1,918-edge run test. At `7308c94fb` all ten cut/wire tests
and both paired exports passed. After dropping the encoder the
audit decodes in reverse strip order. It compares exact endpoint,
opacity, ordinal and address bits of all 891,576 emissions. In the
actual stock handoff only decoded records fill the scratch file,
with the packed words and label from an independent ordinary build.
Text file size is **not** a delivery cost. The separate `028561039`
alias test rejected a swapped plane even with unchanged packed
words, field area and owner; the original passed.

## Reproduce

At the pinned source use Linux release `pq-illustration-test` with
the [two verified SDK packages](../../../../perf/pq_shot/illustration.md).
The two hashes and frame counts lead the receipt. Pass a new private
directory in `PLD_CUT_EXPORT`, and run
`--gtest_filter='Cut.*:CutWire.*:StockPair.*'`.
With the [same credited staging and strict flags](README.md), build
`replay.cpp` and `stock.cpp`. Run replay on each of `poses0`,
`poses200`, `poses535`; only the latter two feed
`stock PAIR_FILE < room.txt`. Keep the licensed conversion and AgX
notices. These are serial private CPU probes, not changes to the
default renderer or to I4.

A review found two counter definitions, not render differences.
The historical cut-wire receipt counted only conflicting rounded
ties, and skipped exact geometric ties when comparing two arithmetic
paths. At `fc6c900a4` a constructed exact midpoint and two one-ulp
perturbations gave 0 rather than 1 arithmetic difference and 1 rather
than 2 non-geometric threshold hits. At `c36fe47db` the regression
and both source censuses passed. All 56 census rows matched the
original point fields except for the new rounded-hit count:
72 hits, 25 disputes, zero exact ties, 12 direct-vs-stock changes.
The five geometric disputes on tap zero matter to picking. Keep
stock point semantics.
