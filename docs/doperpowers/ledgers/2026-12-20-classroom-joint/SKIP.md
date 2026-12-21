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
