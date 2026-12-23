# N5 P — CPU coverage and edit wait

Contract: [N5 P, X1 and X2](../../specs/2026-12-22-c12-n5-2d-function-design.md).
Sources: spike A §16, `spike/tier0-native-cpux` (grid 10, 64 lanes); N3's frame-data rule at
`e7558ebbc`; N1's `scene/compose.h`. P does not register a node or select a preset. G does.

## The worker boundary

- Hold one `CpuFrame` per overlay node with its pinned N1 description and synchronous package
  byte lookup. Call `sizes(i, worker)` on a miss for **description step** i, not the expanded
  shutter index. No step waits for an earlier step. Attempts share the result through a per-step
  once cell. No attempt, position, loop callback or worker storage goes into that result.
- A `CpuExecutor` belongs to one executing worker, never to the frame. The default joins no
  extra threads. Size a private team explicitly when assigning several cores to one frame;
  avoid one full team per pool worker. `bytes()` is the exact index/records/paint stream size;
  `retained_bytes()` charges retained allocations and frame metadata, not the separately pinned
  N1 package or worker scratch. `prepared(i).copy_to` needs no worker lease and writes those ranges once in CPU preparation; a zero
  count leaves even a nonempty sentinel alone. `finish()` uses F's CPU replay from the very same
  bytes and finishes to Y5 plus point-zero entity ids; the deep fallback needs no GPU.
- The paint table follows the snapshot's composed draws. Drop strokes which disappear under
  `composed_shows` before indexing. A zero-opacity draw that is present still has its slot.
  Keep view-group stroke width and the scene-unit seam test separate from the device transform.
  Borrow generated fills, decode PathData resources per distinct hash, and expand strokes with
  `stroke_draw`. Validate the values before fixed conversion; a valid hash is not a range check.

## What changed for small shapes

Geometry and bin temporaries belong to workers rather than every draw. A draw keeps only its
contiguous in-list segments and the entries the band scatter reads. Chunked paint-order scatter,
cost buckets over busy tiles, a short-row column mask, a long-row active list and 64 int32
AVX2/NEON lanes retain the prototype's arithmetic. Wide edges use exact int64. Construct X2 records
as each tile is swept, without a second format and payload walk. The table stores relative offsets;
pack worker runs into one exact-size region in deterministic tile order, parallel by band for large
regions. The clip, opaque cut, pre-correction winding term and rank keys precede publication.

## Checks and cost protocol

`n5-cpu-corpus` is untimed. Compare every PDL frame at scales 1 and 2 on one and four workers:
canonical records of all tiles, all keys, every Y5 word and entity. The sample includes the four
FD15 files, F-lanes, W-math, W-illus-flat, S-60k and their motion and paint variants. PDL has a
top-left origin; N1 has a centred, Y-up frame. The test converts translation through N1's float
storage and gives that representable transform to *all* arms. Colour and opacity come directly
from the PDL tables. These are not hashes of unconverted PDL translations.

`n5-cpu-cost` runs only in a quiet booking. Regenerate its input manifest with
`cpp/render/coverage2d/tests/cpu_inputs.sh DATA` on a checkout with the spike objects; the gate
checkout has neither the spike nor Git. Only an explicit target stages or builds prototype code.
With the input files staged, `pld-n5-cpu-bench check DATA` exercises both scales and both frames
without timing. The timed form runs under `tools/measure`:

1. Three workloads, frames zero and middle, both scales, one worker then hardware width.
   Warm each arm, compare all Y5 and id words for P, then run four AB/BA pairs. A = b083dec1b
   render-to-kept plus emit with just the [closed-bin correction](../../../../cpp/render/coverage2d/tests/cpu_closed.patch).
   B = whole fresh P `sizes`, including N1 preparation and X2 keys. No clock includes the oracle,
   correctness checks, upload or final composite. Keep all four per-frame deltas and their range.
2. At every invocation hash the emitted records, not scratch. Convert the prototype's combined
   count/flag word and absolute chunk pointers to X2 outside timing. BLAKE3 input is raster-order
   (u64 expanded word count, canonical u32 words), little endian, including empty tiles. P keys
   are checked separately. An unpaired frame-zero control runs untouched b083dec1b after warm-up
   against the six pre-correction oracle hashes at a329722fb. A single control time cannot resolve
   changes within the paired spread.
3. Leave time for b083dec1b's 2 ms spin before P. Log load at both ends and reject other CPU
   work by busy-minus-process CPU seconds at preflight, per block and per workload (Linux 0.25
   core, macOS 1.5 including §16's measured service load; 50 ms slack for tick quantization).
   No results printed on a failed hash or guard.
4. A separate pass, with its own competition check, measures phases and p99/max busy-tile tasks with their row-major tile
   ids. After the phases it recomputes the busy tiles' keys
   on the same schedule and compares them (`key_replay_ns`): wall time over lists already in
   memory, with the opaque-cut scan and the compare, without empty tiles or the frame seed. It is
   not what the tile work would save without keys.
   **The whole synchronous sizes duration is the uninterrupted wait**, not the time of a
   tile. The loop's proposed edit reserve avoids repeated waits once an edit is live, but the
   first edit can arrive behind already-running masters. Decide from the whole-call maxima whether
   it needs a smaller unit of work. Do not call the loop from inside the once cell.

## Small frames

**Measured, L4 host CPU, `c92665a63`** (run `20261222-012130-advisor-635-gate-c92665a-40551`,
medians against the closed-bin prototype): W-illus-flat +0.3 to +0.8% on one thread and −7 to −9%
on 16; S-60k −1 to +2% and −2 to −5%; **W-math +24 to +30% and +25 to +80%**. Key replay is 2 to 9%
of the whole. The longest one-thread `sizes` is 756 ms (S-60k, 4K).

**Cause.** At frame 0, 2,254 of W-math's 2,337 draws are clear (objects not yet shown) and hold
99% of its path points. P validated every one of those paths. The rest was per-tile and per-phase
work that does not shrink with the picture. Now:

* a clear draw's path is not read, decoded or checked; its paint slot stays;
* an empty tile's key is the frame seed plus a term of its position alone (X2's terms add), so an
  executor keeps those terms for its last frame size;
* lists run on the calling thread below 4,096 entries, and packing visits busy tiles only;
* `tier0::ThreadPool` returns when the workers that joined are done. It used to wait for every
  sleeper to wake and check out of each call.

**Rough, a shared engineering host** (`pld-n5-cpu-bench loop`: alternating laps in one pinned
process, no guard; for direction, not a result): W-math on one thread is 1.00 to 1.01 of the
prototype at both frames and scales. On 16 threads it is 1.22 to 1.43, 0.06 to 0.13 ms a frame.
That remainder is mostly wake-up: the prototype's team spins for 2 ms after each call, which P does
not copy because it takes cores from other loop workers. Eight workers are within about 0.03 to
0.07 ms of 16 there, so a small frame gains little from a wide team.

## Keys, and the case for reuse

`CpuFrame(..., Keys::Skip)` writes no tile key. Only a later lookup needs one, and the first cost
run put them at 3 to 7% of coverage. A step built that way answers false to `keyed()`: all its keys
are zero, and `rebase()` treats an all-zero key as proving nothing, so two such steps never match.
The default still writes them. `n5-cpu-cost` pairs the two in rows of their own (`keyed_ns`,
`keyless_ns`).

`n5-cpu-pairs` answers whether tile reuse is worth building on the CPU. It opens the packages of
three animated videos and one illustration, describes frames i−1 and i as the loop would (strokes,
resources, one shutter step, 1080p), and builds i on one thread after i−1. The frames are the
median and 90th percentile by `segments × tiles` among those that differ from the one before.

* `check` runs first: keys, records, Y5 and ids of both frames equal F's, reached through the
  snapshot and the display list. All 14 frames passed on x86.
* The job builds the packages from their scenes first (`tests/packages.py`), since a package opens only
  in an engine of its own schema.
  Results: *Tile reuse*, below.
* `same_key_tile_ns / tile_sum_ns` is the share of tile time in tiles whose key the frame before
  already holds. It bounds the saving. A hit still pays for geometry, lists, its key and a copy.
* `whole_frame_same=1` marks a frame where every key matches, so one lookup could serve it all.

## Stroke outlines

A second change on top of the executor, by the design's *Strokes*. `outline.h` is the one definition
for F's checks, P and G: `plan_stroke()` gives the outline's key and the map still to be applied,
and `build_outline()` is a pure function of the key and the path. `OutlineStore` keeps outlines for
all workers of a render. `CpuExecutor(threads, store)` uses one; without a store every stroke is
expanded afresh, to the same bytes. Today's renderer keeps `curve::stroke_draw`, bytes included.

Choices the design leaves open:

* The camera's linear part may differ from "k times a rotation" by 2⁻²⁰ relative. k itself is read
  as the stroke scale, which a turning camera does not touch, so the √2 step is chosen exactly.
* The closed bits enter the key as they are. The test reads end points only, once a frame.
* The store is two tables of 16 MiB. A table without room is replaced at the next step, and what
  the older one still serves moves along. Lookups take no lock; a step takes one, once, to pin both.

**Checks** (`palladion-eng1`, x86, release):

* `pld-n5-outlines STRIDE HEIGHT THREADS PACKAGE...` runs whole scenes. On every changed frame of the
  18 example scenes and the four videos (7,705 frames, 455,042 strokes), P with a store gives the
  records and keys P gives without one, byte for byte.
* Unit tests pass, and ThreadSanitizer reports nothing on the store's. Seven deliberate faults (closed
  bits left out of the key, √2 step off by its boundary, nothing carried between tables, a table out
  of slots never replaced, the camera's turn reversed, two in the closing rule) each fail a test.
* F's sources and frame hashes are unchanged: its files hold strokes already expanded.

**Pixels against today's outlines**, both drawn by the 2D function, as 8-bit sRGB at 1080p; every
fifth changed frame of the examples and every 15th of the videos. 66,425 pixels of 1.98 billion
differ (1 in 30,000); 7,123 by more than one code; the largest difference is 11 codes, in `recap`.

| Scene | pixels that differ | over one code | largest |
|---|---|---|---|
| `illustration` | 1,408 of 41 M | 169 | 9 |
| `linearity` | 13,940 of 176 M | 595 | 10 |
| `projectile` | 3,037 of 299 M | 646 | 5 |
| `recap` | 1,493 of 108 M | 674 | 11 |
| `tangent_zoom` | 31,985 of 60 M | 4,195 | 4 |
| the other 17 | 14,562 of 1.29 G | 844 | 9 |

In the outlines looked at, no closing decision had changed. Where the two have other vertices, the
stroker had to decide whether two nearly straight pieces meet with one tangent, and rounding decides
that: today's answer changes as a draw moves, the new one does not. As a yardstick, a third picture
from points composed in binary64 (a scratch program, not kept) is about as far from today's outlines
as from the new ones on `illustration`, `recap` and `birthday`, up to 8 codes for either. The new
ones are farther in two places: `linearity` at rest (about 40 pixels a frame against 13), and
`tangent_zoom` beyond a zoom of about 20, where up to 6,000 edge pixels move by one code. There a
straight line is drawn between ends far outside the view. At such a distance binary32 steps by
0.004 to 0.008 px, in either form, and the two forms round the ends differently.

**Reuse** over each whole video, in frame order with one store: `illustration` builds 2,894 outlines
for 338,624 strokes, `projectile` 5,908 for 53,449, `recap` 3,311 for 10,810, `linearity` 4,436 for
16,404. `tangent_zoom` reuses none: its curve is cut to the view anew in every frame.

**Rough time** (`pld-n5-cpu-pairs loop`, the same host, one pinned thread, 45 laps, no guard; for
direction, not a result), `illustration` frame 173: 25.3 ms without a store, 21.9 ms with one. The
geometry phase falls from 7.0 to 3.6 ms; 6 of 1,184 strokes are expanded. What is left there is
flattening, clipping and binning, of fills and outlines alike. `n5-cpu-pairs` now times both ways
(`no_store_ns`, `no_store_geometry_ns`).

## The last map

P takes F's `last_map` (#669) for every draw: a fill through `fill_map`, a stroke through
`plan_stroke`, whose `to_px` it now is. Both hand it the draw's map as today's renderer forms it,
in binary32, and the same map from the description's binary64 values. Where the translation is
within 4,096 px the bytes are the present ones. Outlines and their keys do not change.

A slow zoom on a small polygon, drawn as far from its origin as the writer allows before it re-bases
a draw (1,024 frame units), at 1080p. The farthest vertex from its place in binary64, for a fill and
for a kept outline alike:

| Zoom | plain map | last map |
|---|---|---|
| 20 | 0.022 px | 0.0001 px |
| 200 | 0.024 px | 0.0001 px |
| 2,000 | 0.023 px | 0.0001 px |

**Checks** (`palladion-eng1`, x86, release): the unit tests, among them a deep zoom that P and F draw
alike; all seven frame pairs in both key modes, with and without a store; the first frame of all 14
corpus files at both scales. Over the 18 example scenes and the four videos, kept outlines equal
fresh ones on every changed frame. The pixel counts against today's renderer stay as in the table
above, but for `linearity`: 14,000 pixels for 13,940, and 585 over one code for 595.

What it does not cure is a vertex itself far outside the view, as with the line above.
`W-illus-flat-move` at 4K has draws beyond 4,096 px, so the benchmark holds the historical prototype
to F without the last map, and P to F with it.

## Tile reuse

Child R's half for this executor. The workers of one stream share a `CpuReuse`, which holds one
finished step: of those that have finished, the one that started last. `sizes` lists a new step's
tiles as before and makes each tile's key. Where the held step has the same key at that position,
with as many entries and the same flags, the record is copied with the current draw indices;
otherwise the tile is drawn. A step owns all its words, so nothing refers to an older one, and the
held step pins no description. No step waits for another. A later shutter step finds an earlier one
of its frame when that has finished. `CpuReuse::Mode::Check` also draws every tile it would copy and
throws if a word differs.

**Cost and saving on the L4's host CPU** (`n5-cpu-pairs` at `65e2dc821`, run
`20261222-053849-advisor-635-gate-65e2dc8-64162`; one thread, medians of 15 laps, ms). This run
precedes reuse. It gives the time lying in tiles the frame before holds, which bounds the saving.

| Frame | tiles, same key | with keys | without | geometry | tiles | in same-key tiles |
|---|---|---|---|---|---|---|
| `linearity` 1203, median | 127, 121 | 1.28 | 1.24 | 0.25 | 0.99 | 0.89 |
| `linearity` 2163, p90 | 523, 523 | 3.62 | 3.50 | 0.50 | 3.05 | 3.05 |
| `recap` 604, median | 854, 810 | 8.05 | 7.81 | 1.22 | 6.73 | 6.36 |
| `recap` 899, p90 | 1248, 1222 | 12.95 | 12.58 | 2.11 | 10.72 | 9.87 |
| `projectile` 1474, median | 790, 735 | 6.51 | 6.32 | 0.95 | 5.49 | 5.29 |
| `projectile` 2628, p90 | 1368, 1326 | 11.11 | 10.80 | 1.65 | 9.34 | 9.16 |
| `illustration` 173, median | 4641, 611 | 47.9 | 46.4 | 8.25 | 38.9 | 0.09 |

**Which earlier step.** A simulation replayed the four videos' tile keys with 16 workers and a window
of 26 frames started in order. The newest finished frame saves 69, 92, 78 and 8% of the tile time
(`linearity`, `projectile`, `recap`, `illustration`); a table of every finished frame saves 71, 93,
83 and 8%. Looking in the newest eight adds under 0.4%. Giving each worker a run of frames, so that
its own last frame is the neighbour, loses more in waiting than it saves.

**Whole videos** (`pld-n5-reuse copy`, `palladion-eng1`, a shared host; a thread's CPU time per
changed frame, eight workers taking frames in order; for direction, not a result). "Without" writes
no keys. Both keep outlines.

| Video | tiles copied | 1080p without | with | 4K without | with |
|---|---|---|---|---|---|
| `linearity` | 75% | 0.96 ms | 0.43 | 1.67 | 0.76 |
| `projectile` | 93% | 3.37 | 0.87 | 5.55 | 1.42 |
| `recap` | 88% | 3.97 | 1.41 | 6.17 | 2.17 |
| `illustration` | 22% (38% at 4K) | 23.9 | 22.6 | 37.9 | 36.6 |

With 16 workers the shares copied fall by at most three points. In the frame pairs (`loop`, one
thread) a median `projectile` frame falls from 2.94 ms without keys to 0.65, of which geometry is
0.42; `illustration` 173, where almost nothing repeats, rises from 21.3 to 22.0. `n5-cpu-pairs` now
times this arm too (`reuse_ns`).

**Keys are written always.** Stopping them for a while when too little was copied was built and
measured in six settings (decide after 4 to 16 lookups, pause for 8 to 96 frames). Of the time
without reuse, it gained at most 2% on `illustration` and cost up to 4% on `linearity`, because
stretches that repeat begin again during the pause. The most that writing them can lose is their own 3%, in a stream where
everything moves.

**Bytes a frame keeps** (directory, records and paints; mean, largest):

| Video | 1080p | 4K |
|---|---|---|
| `linearity` | 0.28, 0.35 MB | 0.95, 1.12 MB |
| `projectile` | 0.41, 0.56 | 1.23, 1.55 |
| `recap` | 0.40, 0.60 | 1.21, 1.64 |
| `illustration` | 1.92, 1.98 | 4.07, 4.17 |

**Checks** (`palladion-eng1`, x86, release):

* `pld-n5-reuse` over the four videos, 4,479 changed frames: every frame with reuse is the bytes of
  the frame drawn in full. This holds as shipped and in `Check`, at 1080p and 4K, and at 1080p with
  the held step dropped before every fifth frame, which then copies nothing (one worker). Tiles were
  copied in every run. The 18 example scenes pass in `Check` at 1080p (3,226 changed frames). The job
  is `n5-reuse`.
* Unit tests alter one frame in eleven ways (recoloured, inserted, removed, reordered, faded to zero
  and back, moved by 1/256 unit, another fill rule, mirrored, newly opaque and back) and compare with
  F. They also cover forgetting, other extents and tolerances, frames that finish out of order, and
  shutter steps. With the key comparison, the draw indices, the order of finishing or the
  recomputation taken out, one or more of them fail.
* ThreadSanitizer reports nothing on the unit tests (three runs) or on three of the videos with eight
  workers. An independent review found no way for a copied tile to differ. Not run: ARM, the L4.

## Kept draws

With tiles copied, geometry was most of the rest: 0.52 of 0.93 ms a frame on `projectile`, 0.72 of
1.57 on `recap`, 0.15 of 0.41 on `linearity` (1080p, one worker, `palladion-eng1`). Of that time
92, 79 and 62% went to draws with the geometry and place they had in the changed frame before; on
`illustration` 14%. Asking for the same paint too would lose 1, 13 and 9 points. Against the frame
16 back the shares fall by 2 to 5 points, against every earlier frame they rise by 3 at most, so one
step is enough to look in.

The held step therefore also has its draws' segments by tile. A `DrawName` is the bits of every
field of the draw but its paint and entity, plus the step's extent, scale and tolerance, and for a
draw in view its header. A draw with a known name is not read, planned, flattened or binned. A tile
whose entries are all the same kept draws, in the same order with the same flags, is copied with its
key and nothing is hashed; the key still decides for the others. Each draw's segments are a block of
their own, shared by the steps that use it, so no step holds an older one.

Segments are kept from a draw's second sighting on. Keeping them at once cost `illustration` 2%,
since nearly all its draws move in every frame; waiting for the second loses nothing on the others.

**Whole videos**, CPU time per changed frame as in the table above (runs of the same evening, not
interleaved; interleaved runs under more load gave the same ratios):

| Video | draws kept a frame | 1080p drawn in full | tiles copied | and draws kept | 4K: in full | tiles | and draws |
|---|---|---|---|---|---|---|---|
| `linearity` | 25 | 0.97 ms | 0.43 | 0.32 | 1.69 | 0.76 | 0.60 |
| `projectile` | 131 | 3.40 | 0.87 | 0.32 | 5.62 | 1.42 | 0.64 |
| `recap` | 146 | 3.98 | 1.41 | 0.82 | 6.23 | 2.17 | 1.37 |
| `illustration` | 299 | 24.2 | 22.6 | 22.4 | 38.4 | 36.6 | 36.6 |

What is held grows from about 0.4 to 1.1 MB on `projectile` and `recap` at 1080p, and is 4.2 MB on
`illustration` (7.4 at 4K). There is one such step per stream; the frames of the window keep only
their records.

**What geometry is left** at 1080p is 0.056, 0.039 and 0.130 ms (`linearity`, `projectile`, `recap`).
Strokes that grew or were trimmed that frame take 0.018, 0.009 and 0.023 ms of it, all of their
geometry counted: 6.6, 3.2 and 3.3% of the frame. A range named by `N1` could save part of that, so
its row stays closed.

**Checks** (`palladion-eng1`, x86, release): `n5-reuse` as above, all three modes on the four videos,
`Check` also at 4K and on the 18 example scenes; `Check` now bins every draw again and compares its
segments, and compares the copied keys. Unit tests change each field of a draw and the camera in
turn, and compare with F. Eight deliberate faults (a field left out of the name, the header ignored,
two draws without segments taken for the same one, a comparison left out) each fail a test.
`n5-cpu-pairs` draws the frame before twice for `reuse_ns`, so that its draws are kept. The
thread and address sanitizers report nothing on the unit tests (three runs each) or on three videos
with eight workers. An independent review found one gap in `Check`, a kept draw whose path comes back
empty, now closed with its test. Not run: ARM, the L4.

## What the CPU can supply

`pld-n5-supply` runs whole videos through everything the CPU does for a frame before the GPU: each
output frame is described from the package (`N1`); each that differs from the one before is drawn by
P with kept outlines and reuse, and copied into plain memory standing for the upload ring. Frames
start in order, at most 26 past the last one finished in order. It has no GPU, no scheduler and no
writer. Threads work on one video together, or on one each (`apart`), which separates what they
share from what the machine limits. The timed job is `n5-supply`.

**Measured, the L4's host** at `431f578a6`, guarded (run
`20261222-075411-advisor-635-gate-431f578-89001`), middle of three laps, frames a second:

| Video | 1080p: 1 thread | 8 | 16 | 16 apart | 4K: 1 | 8 | 16 | 16 apart |
|---|---|---|---|---|---|---|---|---|
| `linearity` | 2,127 | 13,054 | 13,862 | 19,700 | 1,243 | 8,046 | 8,740 | 10,749 |
| `projectile` | 1,524 | 10,327 | 12,472 | 14,024 | 890 | 6,006 | 6,936 | 7,155 |
| `recap` | 941 | 6,374 | 7,100 | 8,652 | 603 | 3,946 | 4,500 | 5,300 |
| `illustration` | 28 | 209 | 250 | 268 | 18 | 129 | 155 | 167 |

The maths videos pass 3,000 a second at both sizes. `n5-cpu-pairs` at the same commit (run
`20261222-075053-advisor-635-gate-431f578-74818`, one thread, 1080p, medians of 15 laps, in full and with reuse): `linearity` 1.28
to 0.27 ms on the median frame and 3.62 to 0.10 on the 90th percentile, `projectile` 6.51 to 0.41
and 11.09 to 0.52, `recap` 8.01 to 0.68 and 12.94 to 1.40, `illustration` 47.8 to 48.5. `n5-reuse`
passed there too.

An earlier run, `palladion-eng1` (8 cores, 16 hardware threads), with other sessions' work beside it (load
10 to 14), medians of three laps. For direction only; thread counts above 8 suffer most from the load.

| Video | frames, changed | frames a second: 1 thread | 8 | 16 | 16 apart | 4K: 1 | 8 | 16 |
|---|---|---|---|---|---|---|---|---|
| `linearity` | 2394, 1266 | 5,460 | 22,900 | 22,200 | 37,100 | 3,270 | 16,400 | 15,100 |
| `projectile` | 3025, 2151 | 4,200 | 19,900 | 18,900 | 28,000 | 2,460 | 12,400 | 10,200 |
| `recap` | 1439, 776 | 2,220 | 11,100 | 11,200 | 15,200 | 1,450 | 7,600 | 8,100 |
| `illustration` | 360, 286 | 58 | 350 | 509 | 623 | 38 | 210 | 332 |

Milliseconds a frame by stage at 1080p, alone and with 16 threads together. The first and third
columns are per changed frame, the second per repeated frame:

| Video | describe | describe, repeated | draw | upload copy | processor time per output frame |
|---|---|---|---|---|---|
| `linearity` | 0.065, 0.36 | 0.013, 0.025 | 0.26, 0.50 | 0.007, 0.011 | 0.18, 0.34 |
| `projectile` | 0.075, 0.17 | 0.021, 0.044 | 0.23, 0.47 | 0.011, 0.021 | 0.23, 0.45 |
| `recap` | 0.12, 0.31 | 0.036, 0.076 | 0.68, 1.46 | 0.013, 0.021 | 0.45, 0.84 |
| `illustration` | 0.54, 1.04 | 0.071, 0.15 | 21.1, 35.0 | 0.11, 0.17 | 17.4, 24.6 |

* **The maths videos pass the target of 3,000 frames a second**, by 3.7 to 7 times at 1080p and 2.7 to
  5 times at 4K. Their 0.3 to 0.8 ms of processor time a frame compares with a budget of 5.3.
* **Drawing is still the largest stage**, not describing, in all four.
* **Sixteen threads give what eight do.** Two hardware threads share a core, and the load took part of
  the rest. At 4K the upload copy grows from 0.035 to 0.27 ms on `projectile`, so there memory
  limits too.
* **Working on one video costs something as well**: 26 to 40% fewer frames than 16 apart at 1080p.
  On `linearity` describing takes 2.6 times as long as apart, perhaps because a worker sees every 16th
  frame and so meets each change anew; on the others about as long. Waiting for the window adds 0.14 to 0.27 ms a frame.

## The overlay node's CPU half (G.1)

What the GPU passes of [G.1](g-dispatch.md) read of a frame that P has drawn. `streams.h` lays out the
three streams (tile lists, records, paints) and the work each list holds, in total and in its worst
tile. `frame_data.h` is the node's prepared state in the shared frame context: one entry per distinct
step, drawn once by the worker's own `CpuExecutor`, with the job's outline store and the stream's
`CpuReuse`. Stores now come with a frame, since a worker can serve many jobs.

Walking the records to classify tiles and count their work took as long as half of P: 0.21 ms a frame
on `projectile` at 1080p, where P takes 0.43. P has the figures at hand when it draws a tile, so it
notes them (`TileCounts`, 16 B a tile) and copies them with a reused one. The lists then read the
directory, those counts and the flat tiles' entries only. Processor time per changed frame with
eight workers, `palladion-eng1` under load, for direction:

| Video | 1080p: P | lists, walked | lists, noted | 4K: P | lists, noted |
|---|---|---|---|---|---|
| `linearity` | 0.44 ms | 0.093 | 0.018 | 0.84 | 0.063 |
| `projectile` | 0.43 | 0.207 | 0.028 | 0.85 | 0.094 |
| `recap` | 1.08 | 0.196 | 0.025 | 1.78 | 0.080 |
| `illustration` | 28.3 | 1.71 | 0.18 | 48.2 | 0.73 |

**Checks:** a plain walk of the expanded records, pixel by pixel, gives the same lists, flat values and
work (`tests/streams_check.h`); `n5-reuse` runs it on every changed frame of the four videos in its
`evict` and `check` modes. Unit tests add tiles of every kind, tiles the frame's edge cuts, 700 entries on
one pixel, two edged entries with no complex pixel, a step seen twice, a failed step and many
callers at once. Four deliberate faults each fail a test.

**In the loop** each thread that prepares keeps one `CpuExecutor` for its life, beside its strip
builder and shape cache. Its scratch after three frames of `illustration` is 6.4 MB at 1080p and
11.5 MB at 4K, and 0.5 and 1.6 MB for `recap`; 2 KB before the first. Thirteen threads would hold
150 MB after 4K illustration, and none of it is per frame in flight.

## Whole videos through the loop

`PackageSource` prepares N5's frames when the preset names its group, and `video.py --functions tier0
coverage2d` runs the four videos with both nodes in one run
([video.md](../../../../cpp/render/source/tests/video.md)). All frames of all videos; 1080p
and 4K on an NVIDIA L4, validated.

**Largest difference from today's node**, in 8-bit codes over 7,218 frames a size:

| Video | 960×540, software Vulkan | 1080p | 4K | 4K: pixels by 5 or more, of all |
|---|---|---|---|---|
| `linearity` | 12 | 12 | **22** | 311,792 of 19.9 G |
| `recap` | 14 | 12 | **15** | 279,090 of 11.9 G |
| `projectile` | 13 | 14 | 13 | 575,204 of 25.1 G |
| `illustration` | 12 | 13 | 12 | 204,759 of 3.0 G |

**N5 is the nearer one at every pixel over the registered 14 codes.** There are four, one of them
the same place in two frames. The finely sampled picture is N5's reference executor at four times the size:

| Video, frame | Pixel at 4K | Finely sampled | N5 is off by | Today's node by |
|---|---|---|---|---|
| `linearity` 619 | 2321, 788 | 255, 213.9, 117.4 | 1.4 | 23.4 |
| `linearity` 619 | 2328, 798 | 86.5, 83.5, 76.3 | 5.5 | 22.8 |
| `recap` 995 and 1035 | 3282, 1312 | 77.1, 142.9, 93.4 | 0.9 | 14.9 |

* **`linearity`:** a dashed line is being drawn, and the frame catches its last dash 0.25 px long and
  13.5 px wide. Its direction comes from points 0.08 px apart. Today's renderer rounds them to binary32
  in device pixels first, so the rectangle becomes a wedge, 0.38 px wide at one end and 0.12 at the
  other. N5 strokes below the camera and gets 0.28 and 0.22. Taking the direction from the other
  dashes instead, the first pixel is 122 in blue: N5 draws 116, today's node 94. The rest of N5's
  error is the path's own binary32 points.
* **`recap`:** both have the same outline of a glyph, to 0.0002 px. Today's node samples its coverage.

So a pixel over 14 codes no longer fails `video.py` by itself. It is drawn finely, and N5 must be
within 14 codes of that.

**Speed at 1080p into CPU memory** (the advisor's run at `a1a70a5a3`, `palladion-l4`, natural clocks,
six blocks, medians, equal frames joined; frames a second):

| Video | Today's renderer | Loop, today's node | Loop, N5 | pool CPU a frame, every frame drawn |
|---|---|---|---|---|
| `linearity` | 820 | 1,778 | 1,850 | 2.81 → 0.94 ms |
| `recap` | 454 | 1,277 | 1,922 | 9.83 → 1.97 |
| `projectile` | 424 | 1,131 | 1,611 | 11.0 → 1.19 |
| `illustration` | 44.6 | 131 | 232 | 112 → 62.5 |

* The GPU limits the maths videos now, and three quarters of its time is the copy to RGBA8 (0.63 ms a
  frame). N5's node takes 0.083 to 0.139 ms a new frame, today's 0.135 to 0.273.
* `illustration` stays limited by P: 78 ms of thread time a changed frame here, against 35 on
  `palladion-eng1`, whose processor is much newer.

**To a closed file** (the advisor's runs at `79aba68e0`: N5 with the tiled overlay `motion.overlay.v2`
and the encoder's one-pass output, neither of them this branch's), frames a second:

| Video | 1080p: today's renderer | loop, today's node | loop, N5 | 4K: today's renderer | loop, today's node | loop, N5 |
|---|---|---|---|---|---|---|
| `linearity` | 726 | 1,611 | 1,635 | 404 | 659 | 820 |
| `recap` | 433 | 1,323 | 1,751 | 297 | 661 | 892 |
| `projectile` | 404 | 1,157 | 1,385 | 278 | 542 | 695 |
| `illustration` | 44.1 | 133 | 233 | 31.7 | 76 | 142 |

One encoder session limits N5's maths videos at both sizes, P `illustration`.
