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
