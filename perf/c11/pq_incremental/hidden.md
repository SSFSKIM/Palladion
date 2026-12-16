# Hidden motion is not always invisible in Hybrid64

**Do not remove an opaque-covered prefix before classifying the 4×4
tiles.** An edge underneath can change the arithmetic of the draws
above. In the CPU mirror at this pin, a red rectangle completely behind
a full opaque viewport fill changed 72 pixels by one RGB8 code on a
later fractional edge. The hidden edge at x=102 and the visible one at
100+11/32 need not even cross the same pixel. This is a consequence of
the fresh rule, not a proposed change to it. The count uses direct
round-to-nearest 255 scaling on the opaque sRGB values, not a file.

Private synthetic experiment, no SDK, timing, codec or GPU. [Probe](hidden.cpp).
One step, 256×144, current CPU strip builder and mirror. The full cover
extends at least four pixels beyond the viewport. One foreground rectangle
follows it. Hidden draws are positive-alpha filled axis-aligned rectangles,
with four sides affine in an integer clock of 96 positions. Each position
is in 1/32 px ticks; endpoints positive and strictly inside the viewport,
positive dimensions and bounded velocities checked for the whole run by
linearity. At most 512 tracks. Treat all of these as **domain conditions**,
not assumptions an arbitrary shot satisfies. Other programs need their own
proof or stock work. Track validation scans the whole input, up to two
rectangles and four speeds per track. Refuse oversize or inverted probes.

## Why this channel survives a cover

The first pass of process_row counts **draws**, not edges, touching each
4×4 tile. A second draw can switch the first from analytic to sample
coverage and the resolver from float to fixed-point. A full opaque fill
then resets all occupied fragments, all four point transmittances and
the frontmost entity, but not the class determined before it ran. Keep
that bit and the rest of the covered draws' work can go. This is about
RGBA, point alpha and ID, **not** preserving the diagnostic overflow
counter. The fast control had 126,749 overflows in fresh execution, some
in discarded work. No draw in this experiment supplies diagnostics or
geometry to another program.

The full reference always uses the stock library. The strong late control
uses the same strip code through actual piece generation and complexity,
skipping only prefix sweeps. The early arm feeds hidden counts before the
suffix sweep in that private source extraction. Both compare all class
bits and every resolved colour, point-alpha and ID value to fresh. Private
builders use one thread. The weaker naive removal is measured separately;
no pixels, colour keys or IDs inform the proof.

## Moving foreground

[All counts](hidden.tsv). A horizontal edge belongs to the row of its
floor, including both endpoint columns. A vertical edge's upper end is
exclusive in y. Its x guard ±.01 px reaches one preceding tile exactly
on a 4-pixel seam, and no other adjacent tile on this fixed lattice.
Union the four edge ranges **per draw**. The direct analytic comparator
rebuilds these counts every position without ever making pieces. Check
each field against it and the total touch count against the late control.

An event calendar inverts seven monotone cell boundaries per rectangle
(x left and right, with and without a one-tick decrement; y top, bottom,
bottom minus one). At a boundary, remove the whole previous footprint
and add the new one. Keep unsaturated 16-bit counts for subtraction.
Random seeks restart; a 32-position translucent reveal uses full work
there and starts fresh on the next cover. Including calendar, counts and
scratch indices: 9,160 bytes, plus borrowed tracks, builder and output.
The control also pays a fresh field clear each position. Both early
arms pay a full 2,304-entry merge per covered position here.

| 192 tracks × 96 | Late prefix pieces | Rebuild touches | Event updates | Event divisions | Naive RGB8 differences |
|---|---:|---:|---:|---:|---:|
| Slow deformation | 487,362 | 252,142 | 33,574 | 7,840 | 11,228 |
| Same, stride 37 | 487,362 | 252,142 | 252,142 | 107,136 | 11,228 |
| Fast | 487,362 | 267,840 | 461,678 | 100,853 | 2,340 |

These operations have different costs. Fast motion loses to the direct
formula and random requests pay for unused scheduling. Even on slow
motion 221,184 field merges remain, beyond the event counts. Do not
generalize the calendar advantage.

## Fixed foreground: compile only the observable part

Stronger question: can a changed hidden program leave a whole picture
unchanged *even when the full class map changes*? In this arm the two
visible draws are fixed opaque rectangles with exactly representable
2^-24 paint components. Outside the top rectangle's 70 edge tiles the
result is a full cover colour or full top colour, identical in both
arithmetic paths. IDs and alphas there also agree. Inside these tiles
one top edge-draw is present; the class is complex exactly when **any**
hidden edge-draw is present. This reduction is unsafe with general
translucent or nonrepresentable suffix colours. It does not use changed
mask bits as proof of changed output, only equal ones as sufficient.

For each sensitive tile, intersect four integer half-spaces per hidden
side over time. Union the resulting inclusive intervals into a bitset;
stop on saturation. This uses no future frame evaluation. Compare the
70-bit state at two requested times; reuse the previous result on
equality. Otherwise build only the two front draws with the indicated
class contributions. No need for two versions of the previous picture.
The calendar and dense fresh frame remain independent oracles here.
Check every predicted contact and every output against them. The
initial empty-state predictor failed the temporal contact check.

[All counts](hidden_fixed.tsv). 95 transitions per row. Class holds
compare full fresh class bits; actual holds compare fresh RGBA bits;
the candidate also verifies point alpha and ID at every request.

| Case | Full-class holds | Proved | Actual | Suffix builds | Track/cell tests |
|---|---:|---:|---:|---:|---:|
| One crossing | 94 | 94 | 94 | 2 | 70 |
| Slow | 1 | 82 | 82 | 14 | 9,745 |
| Slow shuffled | 0 | 0 | 0 | 96 | 9,745 |
| Fast | 0 | 86 | 86 | 10 | 13,440 |
| First track saturates | 1 | 95 | 95 | 1 | 70 |

Charge a full front classification scan, 2,600-byte plan, 4,608-byte
field scratch, two 128-bit states, 70 bit reads per position and 70
installs plus a grid merge on each build, and the retained result
(1,327,104 payload bytes including picking). Slow construction takes
63,598 half-space checks and 24,839 integer divisions. An exact
different-but-invisible state could still miss. No claim that this
narrow pattern is frequent, or that making a new result free makes
display, delivery or copying free.

## Reproduce

Use the same private CMake injection as the [Worker tests](driver.md);
the target needs only pld_render_tier0. No package staging. On an
assigned Linux CPU lane within its limits after building pq-hidden:

```bash
set -e -o pipefail
p=perf/c11/pq_incremental
build/release/bin/pq-hidden | cmp - "$p/hidden.tsv"
build/release/bin/pq-hidden --fixed | cmp - "$p/hidden_fixed.tsv"
```
