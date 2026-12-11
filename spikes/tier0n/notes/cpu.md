# C0+ — the CPU control (spike/tier0-native, branch spike/tier0-native-cpu)

The honest baseline in both directions: production Tier 0 as built, and the best CPU-strip variant reachable
cheaply, so a GPU candidate's gain splits into "moved to the GPU" and "the CPU path was not finished".
Everything here computes production's function: every check compares against production's StripBuilder.

## What is built (`spikes/tier0n/cpu/`)

| piece | what |
|---|---|
| `src/prof_strips.cpp` (`ProfBuilder`) | production's strips.cpp with stage timers (prepare, flatten, bucket and its serial part, rows split into pieces / sort / tiles / emit, assembly) |
| `src/fast_strips.cpp` (`FastBuilder`) | the same function restructured (list in `include/tier0n/cpu/fast.h`): spin-then-sleep pool (`pool.h`), validation in parallel chunks, flatten + bucket fused per item with no allocation per path (`src/flat.cpp` is production's flatten with a caller-owned buffer), per-row item lists built in parallel, rows heaviest first, touched tiles by stamps (no sort + unique), deltas and (tile, piece) pairs ordered by insertion or counting sort (stable, so production's order to the element), per-thread and per-row state on separate cache lines, output written once in parallel into its final layout: production's arrays, or a caller's region laid out as GpuResolve packs a step (`UploadSink`: mapped GPU memory) |
| `src/reuse.cpp` (`ReusingBuilder`) | coverage reuse across frames: a 128-bit geometry key (frame size, mode, width, tolerance, pattern, per draw a "shows" bit and for a draw that shows its path hash, device transform and rule); equal key: the cached strips are kept and only the paints table is recomputed (48 B a draw that shows); equal paints too: nothing changes. Over production's builder (`--production`, the control) or the fast one |
| `tools/bench.cpp` (`tier0n-cpu-bench`) | production, ProfBuilder and FastBuilder per stage on a PDL, with `--check` (tier0n::compare against production on every frame) |
| `tools/frames.cpp` (`tier0n-cpu-frames`) | `rows`: the share of rows a per-row cache would keep on geometry frames; `classes`: the three frame classes (nothing changed, paint only, geometry changed) through the reusing builder, every frame compared with a fresh production build; a sequence mode with `--trace` (class per frame, strips and the CPU mirror's overlay against a fresh build); `identity`: hashes of strips and overlay over thread counts, shuffled order and a repeat, against production |
| `tools/upload_vk.cpp` (`tier0n-cpu-upload`, Linux) | raw Vulkan around production's resolve SPIR-V: strips delivered four ways (staging = production's packing + copy; host = written by the builder into mapped system memory the resolve reads over PCIe; rebar = into device-local host-visible memory; transfer = mapped staging + a copy on the transfer queue); CPU build ms, upload bytes, GPU ms at a sustained clock, pipelined rate, and the first frame against the CPU mirror (FD15) |
| `CMakeLists.txt` | targets above; `tier0n-cpu-bench-prof` is the fast builder with cycle counters in the rows phase |

Run (from a worktree, inside tools/env): `build/release/bin/tier0n-cpu-bench <pdl> --scales 1,2 --threads 1,8,0 --check`;
`tier0n-cpu-frames classes <pdl> <pdl-paint> [--production] [--content]` (with the same file twice and `--trace`:
the sequence, frame by frame); `tier0n-cpu-frames identity <pdl> [--scale S] [--threads LIST]`;
`tier0n-cpu-upload <pdl> [--scale S] [--variants ...] [--builder fast|prod]` (Linux). The timed batch is
`spikes/tier0n/cpu/timed.sh <data dir> <out.jsonl>` (one tools/measure call; see its header).

## Checks (all untimed; command and result)

Equality with production (`tier0n::compare` + `same_content`, every frame the run builds):
- `tier0n-cpu-bench <pdl> --check --builders prod,fast`, hybrid64, wide 64: W-math 1080p/4K at 1, 8, 28 threads
  (L4) and 1, 10 (Mac); W-illus-flat and S-60k 1080p/4K at 1, 8, 28 (palladion-cpu); F-abut-white, F-abut-color,
  F-coverage, F-axis (Mac): all equal. F-mask is refused by both builders (a layer with a clip: not Tier 0's).
- Modes and widths, W-math 1080p and 4K, 1 and 28 threads (L4): analytic and mask64 at wide 8 and 64, hybrid64 at
  wide 8: all equal.
- Run-to-run identity, `tier0n-cpu-frames identity W-math.pdl --scale 1|2 --threads 1,8,28 --frames 16` (L4): 144
  runs each (in order, shuffled, in order again, at each thread count; the strip buffer reused across frames as a
  renderer does): 0 mismatches against production's strips and the CPU mirror's overlay.
- Run-to-run identity on W-illus-flat (1080p at 1, 8, 28 threads; 4K at 1 and 28) and S-60k (1080p at 1, 8, 28),
  8 frames each (palladion-cpu): 0 mismatches.
- Across hosts: the same command on the Mac (NEON) and the L4 (AVX2) gives the same whole-sequence hashes of
  production's strips and the mirror's overlay for W-math over 16 frames, at 1080p and at 4K; the mini (NEON) and
  palladion-cpu (AVX2) give the same hashes for W-illus-flat (1080p and 4K) and S-60k (1080p) over 8 frames.
- Upload variants (`tier0n-cpu-upload`, L4, W-math 1080p and 4K): the first frame resolved by production's
  resolve SPIR-V from each delivery (staging with either builder, host, rebar, transfer) equals the CPU mirror
  within FD15.

Coverage reuse (`ReusingBuilder`):
- Zero-opacity fixtures, `classes X-paint-zero.pdl X-paint-zero.pdl --trace [--production] --threads T`: W-math
  (L4; 1, 8, 28 threads; both builders) rebuilds at frames 0, 4 (889 commands) and 5 (1352), paints only at 1-3 and
  6-7; W-illus-flat (palladion-cpu, 28 threads) rebuilds at 0, 4 and 5, paints only elsewhere. Every frame's
  strips and mirror overlay equal a fresh production build's.
- Three classes, `classes X.pdl X-paint.pdl [--production] [--content] --threads 28`: W-math (L4), W-illus-flat
  and S-60k (palladion-cpu): every frame of every class equal to a fresh production build.

## The key: what it holds, and why that is all coverage depends on

Frame fields: output width and height, Tier 0 mode, wide-tile width, flattening tolerance bits, the sample pattern,
the draw count. Per draw, in order: a "shows" bit by production's own expression (path present and non-empty, and
the folded colour's alpha not zero: a dropped draw contributes only the bit, so paint indices, sequential over the
draws that show, are fixed by the bits); for a draw that shows, its path hash, device transform bits and fill rule.
The opaque flag (alpha reaching or leaving 1) is the paint's, so it is a paint-only change. The PDL replay has
strokes expanded into fill paths, so stroke width, join, cap, miter and the scene map sit inside the path hash
here; on the snapshot path the key holds the local path, the stroke style and the scene map instead. One step per
frame in this harness; a multi-step frame keys each step's structure. Path hashes are resident (hashed once per
scene's path list) or, with `--content`, rehashed from the bytes every frame; both are measured.

## Coverage kept across frames as a shared derived product (design 4.6)

- One named producer: the builder that wrote the entry (production's StripBuilder or C0+'s), under the key above.
- Immutable once written: a paint-only frame does not touch the coverage; it produces a new paints table (48 B a
  draw) beside it. A geometry frame produces a new entry. This harness keeps one entry and rebuilds it in place,
  which is safe only because production's GpuResolve copies the strips into its own staging when it records: the
  GPU never reads the CPU entry. A renderer that hands the GPU the entry itself (strips written into mapped
  memory: host, rebar) keeps the entry in a frame slot and frees the slot only after the submission serial of the
  last frame that read it has completed, as production's frame slots already do; a paint-only frame then writes
  its paints table into its own slot and points at the shared coverage.
- Producer before consumers: an entry exists before any resolve records against it.
- A producer fault (a refused draw, a build exception) invalidates the entry: the key is dropped before a rebuild
  starts, so a build that throws leaves nothing a later frame could match.
- Consumers' bits are identical whether reused or rebuilt: checked above on every frame of the classes and fixture
  runs, strips and overlay.

## Where the CPU time goes (untimed)

Production's builder, palladion-cpu (Zen 5, 16 cores / 32 threads; shared): W-illus-flat 1080p takes 144 ms on one
thread, almost all of it in the row pass (pieces 42, sort 22, tiles 58, emit 3), 11.5 ms on 28 threads plus 2.9 ms
of GpuResolve's packing; S-60k 1080p 182 ms on one thread (serial prepare 4.3 ms), 18.4 ms on 28. W-math is small
(about 5,000 segments a frame): on the L4, 2.4 ms on one thread and 1.2 ms on 28 at 1080p.
C0+'s builder on 28 threads: W-illus-flat 1080p 7.9 ms including the write into the final layout (production 12.4
+ 2.9), 4K 12.7 (19.2 + 5.8); S-60k 1080p 13.7 (22.3 + 3.0); W-math 0.66 ms at 1080p and 0.7 at 4K (production 1.2
and 1.4). On one thread the gain is only about a quarter: the row pass (mask coverage and piece making) is the
floor of this algorithm on the CPU; what the restructuring removed is serial work, allocation, false sharing and
the second copy.

## Upload (L4, untimed)

Memory types: device-local (23 GB heap), host-visible coherent system memory (cached and uncached), and
device-local host-visible over the whole 23 GB heap (resizable BAR exposed). With production's resolve shader
unchanged, all four deliveries are correct (W-math, W-illus-flat 1080p and 4K, S-60k: first frame within FD15 of
the mirror). W-math is too small for the delivery to matter (0.36 MB a frame at 1080p, 1.07 MB at 4K); at 4K its
resolve is about half a millisecond, dominated by writing the 16-byte-a-pixel overlay. W-illus-flat moves 34 MB a
frame at 1080p and 68 MB at 4K: production's packing copy (2.4 ms at 1080p) and the GPU copy (1.3 ms) are what
writing in place removes; the resolve reading host memory over PCIe is slower than from device memory, while ReBAR
keeps the device-memory resolve time. The L4 was shared with other lanes' jobs (load 6 to 38) through these runs,
so which delivery wins end to end is for the timed batch; one untimed run showed in-place writes of 68 MB slower
than building into cached memory and copying, under the heaviest load, which the timed batch settles (the write
phase now copies whole rows out, so a write-combined target sees only sequential full-line writes).

Apple (by reading production's Metal backend, not measured): every RHI buffer is MTLStorageModeShared; writeBuffer
memcpys straight into the buffer when nothing is in flight, and otherwise stages and adds a GPU blit. With frames
in flight (the pipelined case) production therefore pays the packing copy, a staging copy and a blit; a builder
writing its final layout into a per-slot shared buffer pays none of them.

## Resident regime: what per-frame CPU work remains

With the cache, a frame whose geometry is unchanged costs the key (per draw: the shows bit, and a resident hash
lookup) and the paints recompute; nothing is rebuilt and only the paints table (48 B a draw) is uploaded, or
nothing at all when the paints are equal. Measured untimed at 28 threads: about 0.01-1 ms a frame across the three
workloads, against 1-22 ms for a rebuild. What could still be reused exactly and is not: rows whose items are
unchanged on a geometry frame (a per-row key over the row's items and their paint indices would keep those rows'
commands and data); not built. How much it would keep, `tier0n-cpu-frames rows W-math.pdl --scale 1|2` (production's
strips of consecutive frames compared row by row, relative to the row; Mac, CPU only): on W-math's 119 frame pairs
about 80% of wide-tile rows are unchanged from the previous frame, holding about 55% of the command words and 62%
(1080p) to 65% (4K) of the data words; no pair leaves every row unchanged. So on W-math a row cache would skip
roughly half to two thirds of the row pass on geometry frames, provided its key costs little next to a row's
build (a paint index shift from a draw appearing earlier in order changes every later row's commands, which an
exact row cache counts as a change).

## Per-row reuse (few shapes moving)

`FastBuilder::build(..., draw_keys)` (through `ReusingBuilder::set_rows`, `classes --rows`, `identity --rows`) keeps
each strip row's output under a key: the frame header (size, mode, wide-tile width, tolerance, sample pattern) and,
for every listed item with segments bucketed in that row, its geometry key (path, device transform, rule) and paint
index. A row whose key is unchanged is not rebuilt. An item whose geometry key is unchanged at the same draw index
keeps its flattened, bucketed segments. A shows-bit change shifts later paint indices, so it changes the key of
every row those items reach. A build that throws leaves nothing to reuse.

Checks (untimed): every frame equal to a fresh production build (strips and the mirror's overlay) on
W-illus-flat-move (1080p, 4K), S-60k-move, W-math-move, both -paint-zero fixtures and W-math as captured;
`identity --rows` (in order, shuffled, repeated) 0 mismatches on W-illus-flat-move (1, 8, 28 threads), S-60k-move
and W-math-move.

What it keeps: on W-math-move about 122 of 270 rows are rebuilt and 6 items re-flattened. On W-illus-flat-move and
S-60k-move a moved draw has segments in every 4-px row, so every row is rebuilt; only the unmoved items' flatten is
skipped (untimed, palladion-cpu, 28 threads: W-illus-flat-move 1080p 8.1 to 6.8 ms, S-60k-move 11.0 to 9.9).
The bound (`tier0n-cpu-frames rows`: units whose output equals the previous frame's, and the command + data words
they hold): W-illus-flat-move 1080p rows 57% / 25% of work, wide tiles 89% / 73%, 4x4 tiles 96% / 87%; S-60k-move
rows 0%, wide tiles 13% / 11%, 4x4 tiles 72% / 62%; W-math-move rows 55% / 40%, wide tiles 98% / 72%, 4x4 99.5% /
76%. The rows whose output is unchanged while a moved item has segments there are presumably an edge sliding
along itself (not confirmed). Keying the raw bucketed segments does not catch them, because make_pieces reads the
whole segment's slope; a key on the pieces clipped to the row would close part of the gap (not built). The large
remaining gain is tile-granular, where a key must also cover the winding a tile receives from its left (not built).

## Design note: an exact wide-tile cache (not built)

**What a wide tile's output depends on.** In the row pass each item listed in a row is processed on its own, in
paint order: its segments bucketed in the row become pieces (`make_pieces`: per pixel row, the columns a segment
crosses, from the whole segment's endpoints and slope); a sweep accumulates the item's winding from left to right
(per sample row; the view clamps what lies left of the frame to x = -1, so the sweep starts at zero); and the
item's spans are emitted into the wide tiles they cover (FILL where the winding is uniform, MASK or ALPHA where
edges are). Across items, the only coupling is the 4x4 tiles' complexity: a 4x4 tile holding pieces of two or
more items is complex (hybrid64 and mask64), and that bit sits in the tile word. So a wide tile's commands and
data are a function of:
- the frame header (size, mode, wide-tile width, tolerance, sample pattern);
- for every item that reaches the tile (pieces in it, or a nonzero winding entering it from the left): its paint
  index, its fill rule, its pieces clipped to the tile's columns, and its winding at the tile's left edge per
  sample row;
- the per-4x4-tile count of items with pieces there (two or more makes it complex).

**A cheaper exact rule than hashing all of that.** A filled path's contours are closed, so along any sample row
an item's winding is zero left of its leftmost piece and right of its rightmost piece in that row. An item
therefore touches exactly the wide tiles between its leftmost and rightmost piece, row by row. Keep, per item and
row, that tile span (two numbers, from the pieces). Then on a geometry frame:
- an item whose geometry key and paint index are unchanged changes no tile;
- a changed item (moved, reshaped, a shows-bit change, or a paint index shifted by one) dirties the union of its
  old and new spans in every row it reaches in either frame;
- every other tile keeps its words exactly, because its listed items, their pieces, their entering winding and
  its 4x4 counts are all unchanged.
A paint-index shift from a visibility change marks every later item changed, which is what an exact key must do.

**Cost per frame.** The key is then proportional to the changed items, not to the frame: flatten and bucket the
changed items (already done per item), make their pieces, and take the span per row; the old spans are stored.
Rebuilding a dirty tile needs, for each item reaching it, its entering winding: a prefix over that item's deltas
left of the tile in the row (no coverage computed), then the sweep and emit only over the dirty tile's columns.
For scale, production's single-thread row pass on W-illus-flat 1080p split as pieces 42 ms, sort 22, tiles
(coverage) 58, emit 3, of 134 ms, and the coverage and emit parts are what a clean tile skips. The ceiling is what
`rows` counted: on W-illus-flat-move 73% of the row pass's output words sit in unchanged wide tiles (87% in
unchanged 4x4 tiles), on W-math-move 72% (76%), on S-60k-move 11% (62%). The pieces of the unchanged items that
cross a dirty tile, and the prefix to it, stay as cost, so the realized gain is below those shares.

**Byte layout.** Production's format already lets every wide tile point anywhere: tile word 0 is the absolute
index of its first command and word 2 the data base its commands' offsets are relative to. What production's
packing adds is contiguity, with all rows back to back, so one tile whose command count or data size changes
shifts every later index. A tile cache therefore keeps production's format but not its packing. Each wide tile's
commands and data live in a slab with headroom; a dirty tile rewrites its slab and its four tile words, and moves
to a new slab when it outgrows its own, with compaction when free space passes a threshold. That is the same
conclusion G1 reached for rows, at a finer grain. The simple and complex tile lists (one word per tile) are
rewritten whole, since a tile can change class. The resolve shader is unchanged: it follows the tile words.
Upload per frame becomes the dirty tiles' slabs, their tile words, the two lists and the paints. On the CPU side
the slab arena is the cache; with mapped GPU memory it is written in place, under the frame-slot rule above
(an entry is released only after the last submission that read it).

**Granularity.** Wide tiles keep 89-98% of the units unchanged on W-math-move and W-illus-flat-move (13% on
S-60k-move), against 0-57% of rows.
The 4x4 grain would keep more output, but the format's unit of indirection is the wide tile (a 4x4 tile has no
pointer of its own), so 4x4 reuse would need a format change; wide tiles are where the format allows reuse.

## Resolves that write the final output

Production's resolve writes every pixel of every wide tile each frame (a tile without commands stores transparent
black), so every variant here, which runs that shader unchanged, writes every pixel every frame.

## Open

- The timed batch (`timed.sh <data> <out.jsonl> <commit>`, ready at 64995511e) waits for the lead's window. On the
  L4 (about 6 minutes; untimed dry runs 404 s at load 9-13, upload section re-timed alone after trimming): production
  as built (pld-tier0-gpu replay, all threads, five workload sizes); per-stage CPU of both builders (1, 8 and all
  threads at 1080p, all threads at 4K); the upload variants once with C0+'s builder (W-math and W-illus-flat, 1080p
  and 4K); the three frame classes (production's builder and C0+'s with resident hashes, C0+'s rehashing paths). On
  the mini (about 70 s) sections 1, 2 and 4 on W-math and W-illus-flat at 1080p and 4K (no Metal upload tool: the
  Apple delivery is the reading above). Binaries: built on palladion-cpu and copied to the L4; built on the mini.
- The upload tool spends about 20 s of setup per variant at 4K outside its timed regions (not yet traced; the
  buffers are sized from the largest frame, and the CPU mirror is computed once per run); it lengthens the batch,
  not its figures.
- Not built: (e) the resolve that keeps 64-px tiles on the wire and splits them on the GPU; per-row reuse.
