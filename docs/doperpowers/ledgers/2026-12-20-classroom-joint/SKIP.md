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
