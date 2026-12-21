# Can 16 midpoint samples cost fewer pixel resolves than eight?

**Yes for pixel resolves, not established for total cost.** The
[full-frame comparison](HOLDOUT.md) favoured 16mid for motion
quality. Here both candidate pictures and opening label planes are
sealed before loading a fresh evaluator for the dense 16mid check.
[All ten](skip.counts) matched on every continuous channel bit,
rounded byte and opening label. Only the opening uses the separate
one-step snapshot; the display mask never consults the reference.

| Two-frame window | Dense 16mid resolves | Selected resolves | Command visits: dense 8mid / selected 16mid | Proof program bytes |
|---|---:|---:|---:|---:|
| Parallax | 66,355,200 | 8,326,189 | 188,198,400 / 91,163,046 | 415,963,224 |
| Zoom | 66,355,200 | 670,123 | 5,179,648 / 1,524,386 | 18,835,392 |
| Pulse | 66,355,200 | 239,191 | 3,999,232 / 963,642 | 31,025,504 |
| Frame table | 66,355,200 | 468,767 | 6,631,424 / 1,143,744 | 34,529,664 |
| Held | 4,147,200 | 2,658,816 | 23,781,376 / 23,781,376 | 0 |

Dense 8mid resolves 33,177,600 positions per moving pair, 4,147,200
on the hold. Its command visits are 256 times the built command
counts in [the independent run](holdout-full.counts), since the CPU
mirror walks each tile's list at every position in the 64×4 tile.
These are visits, not instructions, loads from DRAM or GPU time.
A label-only opening and proof reads are **additional** to the
selected columns. No arm skips the full stock strip builds here.

## Why the granularity matters

On parallax, replaying every touched 64×4 tile would still visit
375,599,104 commands including the first pose, against 376,484,096
dense. Even replaying every touched 4×4 cell costs 208,963,664,
**more** than dense eight. Neither estimate includes the price of
discovering which tiles to touch. Per-pixel selection changed that
conclusion. The fixed eight-entry comparison window spilled 509
times; those columns fell back to recomputation.

The [proof](../../../../perf/c11/pq_incremental/n1/skip_proof.h)
matches ordered operations on the same columns, comparing paints by
value, area and all point bits and respecting changes of complex
mode. Unmatched columns are dirty. A newly empty lane emits a real
zero, not a hold. Initially blank tiles need no accumulator. Lazy
64-pixel pages separate the last open sample from already accumulated
linear RGB. An identical packed sample extends a run regardless of
why it was submitted. Conversely point-alpha alone can split a run.

Proof bytes count the two programs' header, command, paint and data
operands. Masks, strip capacity, accumulation, opening and publication
are separate. On parallax the stream peaked at 40,821,864 B per
exposure versus 66,355,200 B of dense folds; the selected path also
kept two strips (up to 20,478,992 B) and a 259,200 B mask. Across
the pair it still had 5,212,889 nonclear runs versus 3,708,258 for
dense 8mid. Skipping stable programs does not remove extra light
evaluations on changing pixels.

## Reproduce

At `688f0ca36`, build `pq-skip palladiond pld-ir` and use the
[holdout conditions](HOLDOUT.md#reproduction-and-limits) with
`skip.py SHOT FIRST`. The SDK keys in the provenance line are 8left
keys, **not** the 16mid colour inputs. Post-seal controls include
real fragment overflow, point-only changes, stale-order and erased
samples. The comparison is limited to the same frame grid, stock
Hybrid64 and fixed no-view background.

Two accounting clarifications from review at `90daf1fe1`:
`skipLight skipped` in the original receipt includes SDK collapse.
The table uses physical `skipPixel` counts instead. And `header_B`
is a per-tile footprint; the original selected loop read the four
words per pixel. The corrected loop copies them once per tile and
reports separate collapsed and replay-saved counts. On rerunning
parallax and the hold, the four published hashes for RGB and four
for owners matched; only 1,488,384 held pixels were saved by replay,
not the 62,208,000 already collapsed by the SDK.

## Before expansion: compare ordered steps, not frame numbers

[Second comparison](events.counts), `4f1009076`: same conditions,
`pq-events` and `events.py`. Both frames' original opening and display
snapshots are still evaluated and checked. The [representative
bridge](../../../../perf/c11/pq_incremental/n1/events.inc) expands
only consecutive runs of equal overlay steps, including owner and
scene map, within one package and fixed view. New shutters restart
the accumulator even when the first strip was just used by the
previous shutter. The same ten RGB and opening hashes matched the
first selected run and every channel bit, byte and label matched a
new independent dense 16mid resolve.

| Window | Builds including openings, original → event | Segments, original → event | Proof operand B, original → event incl rank flags |
|---|---:|---:|---:|
| Parallax | 34 → 34 | 4,761,517 → 4,761,517 | 415,963,224 → 294,433,544 |
| Zoom | 34 → 34 | 45,842 → 45,842 | 18,835,392 → 15,415,022 |
| Pulse | 34 → 34 | 172,126 → 172,126 | 31,025,504 → 28,314,719 |
| Frame table | 34 → 3 | 367,446 → 32,417 | 34,529,664 → 1,285,415 |
| Held | 4 → 1 | 559,368 → 139,842 | 0 → 0 |

* The frame table has two display changes, not thirty. The middle
  strip also supplies the next true opening. The two shutters still
  seed separately: 468,767 pixel calls as before. Comparing the
  ordered steps cost 42,820 field and 2,851,710 vector bytes. On
  the hold, the SDK already collapsed 30 steps. All four remaining
  snapshots were identical too. One shared colour/owner allocation
  now serves both frames, 58,060,800 B instead of 116,121,600 B.
* For continuous motion, the proof savings above come from comparing
  equal-rank paints once per pair, not skipping source geometry.
  Off-diagonal comparisons still read both full paints. Direct and
  table masks agreed on every stored adjacent pair in the audit.
  On the frame table, removing repeated steps first leaves 1,477,568
  direct proof bytes; only the further reduction is rank sharing.
* Sharing the exact half-word decode and terminal encode tables
  costs 122,992 B per pair in this implementation. On parallax
  8,323,049 decode reads filled 3,998 slots and 4,936,728 terminal
  reads filled 584. Table reads alone cost 53,039,108 logical bytes.
  Nonblack partial blends still need 2,379,474 direct channel
  decodes; a terminal lookup cannot replace a split run.
* **Do not build an ordinal geometry cache for these moving cases.**
  After sealing, on changing display transitions, exact geometry
  matched 0/66,510 ordinal tests on parallax and 0/480 on zoom. The
  pulse matched 120/210 but only 1,740/152,641 expanded point
  occurrences. That census counts points per draw, not unique
  allocations or segments. A different approach would need to share
  shape preparation across distinct effective transforms and check
  device rounding, joins and sample coverage separately.

The event path retains four source buffers and the representatives
together. On parallax pre-audit peak RSS went **up** from 316,124 to
324,856 KiB. Prefer the streaming version when this residency matters
and the input has no consecutive holds. Neither the event counts nor
the scalar transfer tables settle a native preset choice.

## Sharing a shape when its placement changes

**Not an exact optimization.** The full-view parallax census found
no equal geometry at matching ordinals. Removing the translation
from the outline calculation instead was enough to eliminate most
stroke expansions, but moving the translation after the stroke
changes device-coordinate rounding. Even perfect checks of the
stroke closure rule cannot make the operations commute.

The [first trial](shape.counts) at `77d56bf0b` shared the new outlines
for both opening and display. It changed two picks in frame 116
despite identical final RGB bits at both sites. At (1620,51) the
candidate selected entity 565 instead of 573. **Reject this path for
selection.** There is no colour-difference mask that can catch both
wrong labels.

[Display only](shape-display.counts), `5baab425b`: key by path content,
linear part of the device transform, style, tolerance and actual
closure decisions. Check endpoint equality, the 24.8 seam and handle
snap decisions at the requested placement. Fall back to stock on
incompatible decisions or extreme coordinates. Use original geometry
for both opening queries and gather only label taps. No comparison
used a prior frame to choose the origin. No real stroke in this
pair needed a bypass; synthetic controls exercised the fallback.

| Parallax, frames 116–117 | Stock 16mid | Shared display, stock opening |
|---|---:|---:|
| Display stroke expansions | 37,888 | 1,370 |
| Opening stroke expansions | 2,368 | 2,368 |
| Outline point visits including hits | 2,901,570 | 2,902,445 |
| Built segments including opening | 4,761,517 | 4,761,057 |
| Commands including opening | 1,562,734 | 1,562,812 |

That is **10.77× fewer expansions including selection**, not a
10.77× render speedup. There are still 34 full strip builds and 32
full display resolves. The cache held 1,763,736 named bytes excluding
tree links and allocator costs. Key construction wrote 3,689,472 B;
comparisons examined 25,783,896 B of logical operands. The [selected
lane](#why-the-granularity-matters) and shape trials are separate;
their reductions cannot be multiplied.

All 4,147,200 opening labels now match. Both display images retained
the first trial's candidate RGB hashes, **not** stock RGB. Between
them 243 pixel endpoints changed rounded colour relative to stock,
two by more than one code, neither by more than two. 241 rounded
jumps changed, with one moving pixel suppressed and three introduced.
The strong extrema counts were unchanged. Continuous jump RMS versus
stock 16mid was .00343. By the triangle inequality with the measured
.19718 stock-to-64mid RMS on this same pair, the new error against
64mid is between .1937 and .2007. That bounds the difference, not
its direction, and says nothing about another shot.

To reproduce either source, build `pq-shape palladiond pld-ir` and run
`shape.py illustration 116` under the same guarded conditions. The
candidate seals before the fresh ordinary solve. The audit also pins
the latter's four prior RGB and opening hashes. `PASS shape` confirms
the experiment completed; it does not assert that the candidate
would be interchangeable with the original.

## Exact preparation reuse inside a moving stroke

Instead of moving a finished outline, reuse only the parameter
sequence and unit tangents of a cubic. Re-evaluate every sample
position with the original arithmetic at the new device placement.
Do the joins, caps, repeated-point merges and final narrowing there
too. Run this after the [off-screen and repeat gates](REFINE.md#what-exact-refinement-costs).
Never use approximate translation or object identity as the key.

The [restricted domain](../../../../perf/pq_shot/stroke_replay.h)
requires identical post-snap legs, width and tolerance. A bounded
lattice keeps absolute second differences exact even through six
levels of midpoint subdivision. Cusps, deeper trees, irregular
tangents and out-of-domain controls cannot populate a reusable entry.
Each eight-pose group starts fresh. On every call, compare emitted
verbs and point bits against an independent linked stock expansion;
abort on mismatch rather than substitute the stock path.

[Three moving pairs](stroke24.counts), direct 24mid, `5f2827e9a`.
All **26,335** admitted stroke expansions matched, all six output
images and opening planes matched the fresh controls, and selected
pixel and command visit counts were unchanged from [direct](direct24.counts).

| Pair | Cubics hit / seen | Subdivision nodes skipped / total | Derivative samples skipped / total |
|---|---:|---:|---:|
| Parallax | 27,550 / 33,566 | 206,680 / 255,056 | 516,884 / 633,355 |
| Zoom | 432 / 624 | 432 / 624 | 432 / 624 |
| Pulse | 69,935 / 86,784 | 69,935 / 86,784 | 69,935 / 86,784 |

**Hit count alone is misleading.** A hit avoided about 19 derivative
samples on parallax, only one on zoom and pulse. On parallax it cost
1,057,216 key bytes, ≤1,878,400 comparison bytes and 12,405,216 B of
knot reads. The extra allocation was 3,506,176 B per active group.
In addition to the recorded entry writes, every group initialized
8,192 × 44 = 360,448 B of table entries (2,162,688 B per pair).
All 18 groups allocated the table. At the measurement pin the
shared driver printed `PASS direct24`; distinguish the experiment
by `strokeReplay`. Later logs label it `stroke24` and report
`entry_init_B` separately.
All positions, 1,863,734 outline points and the downstream strip
work remain. This preserves the observed stock results unlike the
broader shape cache, but avoids less work. Investigate on complex
strokes first; no elapsed-time conclusion.

Build `pq-stroke24 palladiond pld-ir`, run `stroke24.py SHOT FIRST`
under the same Linux guard. Only this target generates a derivative
of the hash-pinned stroker. The extra stock expansion for every
audit is validation work, not counted as a candidate saving.

## Exact integer strip order under continuous motion

Use one sorted list of (tile, piece) links for both tile enumeration
and contact order. This **fusion needs no history**. Separately, try
to keep the same integer bucket assignment, link set and stable delta
order across the 24 poses of one exposure. Recheck clipped membership
and count, and check delta order including ties. Do not shift old
float intersections: even an integer shift can change a rounded
contact guard. Every current piece, winding, paint and mask is still
computed. See [proof](../../../../perf/pq_shot/strip_order.h) and
[controls](../../../../perf/pq_shot/strip_order_test.h).

[Three moving pairs](order24.counts), `02931a9ac`. Each of the 144
strip buffers matched stock content, statistics and bounds. All six
full-resolution dense comparisons and opening labels passed; the
six `progressExact` lines also match [direct](direct24.counts).
Build the explicit Linux target `pq-order24` plus `palladiond pld-ir`;
run `order24.py SHOT FIRST` as above. Generated sources are private
to this target; the stock builder is a separate audit.

| Pair | Stock sort inputs | Fused only | Fused + temporal | Bucket segments reused / considered |
|---|---:|---:|---:|---:|
| Parallax | 30,874,446 | 20,200,068 | 6,431,194 | 3,891,150 / 4,178,112 |
| Zoom | 1,058,966 | 672,718 | 338,751 | 4,136 / 64,928 |
| Pulse | 1,498,566 | 906,866 | 747,497 | 1,840 / 243,005 |

These are elements supplied to nontrivial sorts, not comparisons or
elapsed time. Stock counts links twice plus deltas; fusion counts
links once; temporal counts only the links and deltas actually sorted.
On parallax the last step reads 63,097,208 B of proof indices plus
15,615,740 B of bucket keys and grows buffers 82,666 times. Plan
capacity peaked at 3,867,056 B within a 14,649,464 B builder peak.
The result still required 4,188,096 actual segments.

Keep fusion as the baseline. Rechecking spans then falling back to
two stock passes cut span tests from 8,356,224 to 4,752,036 on
parallax but **raised** them from 129,856 to 186,512 on zoom and
486,010 to 725,335 on pulse. The next comparison should compress
the proof and consume the current spans on a miss rather than
computing them twice more. No native speed conclusion.

## Compact strip proofs

Keep current integer spans on misses. [Compact plans](../../../../perf/pq_shot/compact_order.h)
scatter from them instead of repeating the geometry tests. Links
use relative tile and piece indices, deltas retain their stable
ranks. Recheck membership under the new origin. Recycle typed
8/16/32-bit blocks; charge slab capacity even when unused.

[Same moving pairs](order24-compact.counts), `232142639`, explicit
`pq-order24-compact` and `order24.py SHOT FIRST --compact`. All 144
stock comparisons and six dense images and pick planes passed.
Span tests were exactly half of stock on all three pairs. Proof
reads below are indices only; key reads include replay on a miss.

| Pair | Proof reads B, prior → compact | Compact key reads B | Sort inputs left | Plan capacity B, prior → compact |
|---|---:|---:|---:|---:|
| Parallax | 63,097,208 → 18,924,533 | 6,551,774 | 6,431,111 | 3,867,056 → 1,873,232 |
| Zoom | 1,467,408 → 402,091 | 254,936 | 333,746 | 158,540 → 99,952 |
| Pulse | 723,940 → 212,894 | 835,392 | 747,497 | 188,540 → 126,816 |

Plan capacity is the maximum **after** a build, including headers;
the dynamic growth high-water mark in the receipt includes old/new
overlap separately. On parallax 63,975 block requests led to 2,306
storage growths instead of 82,666, and builder capacity fell from
14,649,464 to 12,681,316 B. On pulse 825,264 B were key replay
alone; proof plus key reads actually rose from 751,104 to 1,048,286 B.
The difference buys fewer geometric tests. Keep the compact variant
for the large moving illustration; the small cases still warrant
comparison with a fused-only sweep before choosing a default.
