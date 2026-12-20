# What should survive a mixed preview edit?

**Keep spatial coverage and shutter ordering intact. Choose the
representation by what the producer can prove it replaced.** These
are private Linux CPU experiments, not GPU or throughput results.
They neither implement a new production cache nor change a preset.

## Three separate decisions

* **Incomplete source update.** The [distributed trial](COMPACT.md)
  replaced only one or both exposures at a subset of 16,200 sampled
  coordinates. Retain one addressable compressed body per site, not
  the decoded history, the hidden 3D hits or a log of successive
  patches. A later edit can erase a change or restore a previous
  pose. [Composition](COALESCE.md) is appropriate if a preview is
  superseded *before* publication.
* **Complete source update.** For the same edit, all 32,400 exposures
  of the contiguous 180×90 panel lay in the replacement sets.
  [Clip preparation](../2026-12-21-lift-rows.md) to intersecting
  tiles, keep whole contributing paths, and [stream](../../../../perf/pq_shot/source_edges.md)
  the histories. With both exposure bits supplied everywhere, the
  producer can [encode the ordinary full format](../../../../perf/c11/pq_incremental/n1/beam_substitute.md)
  without reading the old state. Whole-domain coverage, not a
  threshold on the number of changed pixels, is the proof. In the
  measured path substitution is a separate conversion **after**
  BPR1. Count that pass, not a hypothetical direct full writer.
  Keep [ordinary Zstd](../../../../perf/c11/pq_incremental/n1/beam_spatial.md)
  ahead of the experimental spatial transform for compressed delivery.
* **Visible work.** Replacing every source record does not require
  recomputing every output. Compare the exact local histories, then
  redraw only changed *exposures*, including picks independent of
  colour. An entirely opaque exposure can finish immediately, but
  still consumes all eight ordered stock states. A partial exposure
  can need every visible transmission boundary. The [geometry and
  opening](RIBBON.md) experiments measure further options for this
  work; the sheet's costs do not include those alternative solvers.

## Cold close-up, before the first edit

A fresh request for the [moving-glint panel](EIGHT-QUALITY.md) can
skip stroke expansion **before** there is any saved frame. Ask for
the complete 23 stock 64×4 tiles covering the 16×90 request
(x=918…933, y=344…433). Keep the original 1920×1080 transforms.
Reject a draw only when the transformed control hull padded for
the supported stroke or fill misses all of [896,960) × [344,436).
Touching counts; a zero-area contact can change another draw's
Hybrid64 classification. Keep whole paths for winding. Unknown
styles or coordinates outside the guarded range take the ordinary
route. Do not infer transmission from the resolved colour.

| MID, frames 200 and 201 together | [Full preparation](eight.counts) | [Cold panel](panel.counts) |
|---|---:|---:|
| Display draws admitted | 35,472 | 80 |
| Display strokes expanded | 18,944 | 16 |
| Display expanded payload, B | 14,304,531 | 45,711 |
| Stock segments | 2,241,237 | 13,026 |
| Additional draws flattened for transmission | 35,472 | 0 |
| Opening strokes expanded | 2,368 | 2 |
| Opening draws flattened | 5 | 5 |

Transmission reads the same live segments before the next assembly.
The display still decodes all descriptors, reads the same 4,210,808
snapshot bytes and performs 141,888 box corner tests. Of 2,962
bucketed draw rows, 1,256 are swept. Rows can emit work beyond the
requested columns: 5,437 commands emitted, 2,153 packed. Descriptor
capacity alone peaks at 1,835,456 bytes. These are work counts and
payloads, not a latency ratio. In `eightBatch`, strokes are input
counts; `coldGate expanded_strokes` measures actual expansions.

At `f07b97a0c` build `pq-beam-eight pq-beam-revision palladiond pld-ir`
under the same CPU guard and private export as [the eight-pose
test](../../../../perf/c11/pq_incremental/n1/beam_eight.md). Run
`beam_eight.py --panel`, then `--panel --verify` on the same export.
Both complete packets match the earlier lengths and SHA-256s,
including opening labels for MID. Both arms retained all frame,
display, first-pose and opening keys. The audit also matched 5,760
synthetic records including a class flip and an empty list. No
3D playback was rerun: this test changes the producer only.

## Receiver lifetime

The [sheet](sheet.cpp) retains the incoming canonical bytes with
32-bit offsets rather than separately allocated bodies. It assumes
the exact x-major panel and verifies every gap and location. Its
address spans rely on the one- and two-byte gap lengths *after*
the first site. Equal encoded bodies imply identical source. An
unequal body requires decoding the previous site and comparing all
records, not just raw ink. Unchanged endpoints keep their old
picture and tagged pick. A published image never depends on a
subsequent reference.

For nonopaque work the mixed queue keeps one raw tuple per run
start, one bit mask per property, contiguous ranges of signed fans
and the opening label. It retains the exact source separately even
for opaque records. The [same reducer](compact.h) consumes expanded
run states in order. Runs do not define the geometry schedule:
a repeated raw tuple can carry a different fan on each step.

See [counts](sheet.counts) for capacities and [the comparison](COMPACT.md#dense-preview-replace-source-still-repair-colour).
Do not add old+new pages a second time to the retained source.
The mixed queue remains live during the batch solve; the geometry,
selection bookkeeping, allocator and audit consume additional memory.
The older `peakTwoSites` was an upper bound using separate maxima,
not an observed peak. [The bound run](glint.counts) uses
`siteCapacityBound` and charges only one incoming site on A.
A failed invocation is discarded, not rolled back in place.

## Reproduction and evidence boundaries

Keep the converted Japanese Classroom (NovaZeeke via Benedikt
Bitterli, CC BY 3.0), its licence and modification notice from
`01fd2283d`, plus the AgX notice. Use the same strictly compiled
CPU and scratch setup as [direct playback](DIRECT.md). In a fresh
private absolute TMPDIR, create a new empty PLD_CUT_EXPORT as its
direct child. Use exactly one pinned core, nice 18 and the guest
limits. Compile the consumers to TMPDIR under their listed names.
Use the pinned build dependency's include directory and libzstd.a
for the independent spatial and substitute binaries, not system
headers. They round-trip the Zstd outputs, not a lossy variant.

* `73b013cd6`: [unclipped crop](window.counts). The spatial
  comparison missed a system header; the light diagnostic stopped
  at B (924,396), slot 2. The independent compact, quality and
  visibility comparisons passed. Keep those failures in this record.
* `a65fd71c9`: [clipped and streamed](sheet.counts). The spatial
  test used the repository's locked Zstd 1.6.0. Both independent
  B support disagreements were resolved as **empty** by rational
  recomputation. The renderer's original moving-view ownership
  passed; the raw auxiliary tiling failed. See [CENTROID](CENTROID.md)
  for the separate fixed-view outcome.
* `7545a66ca`: [verified sheet and opening-plan rerun](glint.counts).
  Build `pq-beam-revision`, `palladiond` and `pld-ir` on the same pin.
  Run `beam_chain.py --crop --clip --stream`, then
  `beam_play.py sheet < room.txt` with the two binaries
  `substitute` and `sheet` in TMPDIR. The launcher verifies the
  original export, creates both independent replacements from the
  verified PATCH files and checks their byte identities. The command
  takes no source paths. Reusing FRESH as SUB and reusing occupied
  destinations are deliberate rejection tests. Both real SUB files
  also compared equal to FRESH after playback. Use `beam_play.py
  openplan` with `ribbon.cpp` built as `openplan` with PQ_RUN_PROOF
  and PQ_OPEN_PLAN. **Those blocks still use the ordinary moving
  camera**. Only the later quality and centroid executables in this
  receipt use PLD_CHAIR_GLINT. The two studies must not be pooled.
