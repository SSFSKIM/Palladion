# Lossless edit screen (private, not a delivery benchmark)

Given an earlier lossless film and the exact package that produced it, can we
revise a position without either a retained picture or expanding the complete
old and new display lists? This harness compares a dense revision, per-draw
support (`book`) and two full list expansions (`decode`). All arms reuse the
same unaffected parts. The last two decode the affected parts in full, not just
the bytes the patch will touch. No old product comes from HEVC or another
lossy source.

Generate Linux development packages per `a65955169:perf/c11/pq_incremental/README.md`
with original streams from C11, including both versions of each shot being
tested. `flight.sh` checks package digests. The executable hashes the ordered
lowercase frame keys for each entire timeline against the independent C11
streams before taking its excerpt. Uses the same one-step preset, opaque
background from the view and 1920×1080 Hybrid64 throughout. This is the
standalone N2 graph, not the production scheduler or hardware encoder.

Inside tools/env on an assigned Linux software Vulkan host, build
`pld-sparse-video` (release). Set `PQ_MVT_DIR` to the directory of original
and edited packages. Select one clip at a time and a new private output
directory per process. Set `PQ_RGBA=1` for the daemon readback layout
(RGBA8 texture copied to host, FFV1 BGRA), or leave it unset for the NV12
experiment (GPU conversion before readback, FFV1 yuv420p). Never reuse a
source across layouts. RGBA passes only primaries and transfer to ffmpeg,
as in the production readback sink. NV12 also specifies matrix, range and
chroma location. Both use the test-only finish shader, a capped thread
count and segmented output; neither is a production timing control.

```sh
t=cpp/media/tests/sparse/flight.sh
# unset PQ_SCREEN: illustration 174–191, 60 Hz
# PQ_SCREEN=physics: 168–185, 30 Hz
# PQ_SCREEN=physics-order: 612–629, 30 Hz; all 18 positions change
# PQ_SCREEN=recap: 666–683, 30 Hz
bash "$t" trace-vulkan
bash "$t" trace-apple
bash "$t" lavapipe "$fresh_out"
```

The trace runs neither publish files nor test pixels. For the complete 360
positions of illustration only, set PQ_FULL_FLIGHT=1 with PQ_SCREEN unset.
Do not compare times from this executable. It shares one original encode,
records support during that encode, and runs full references and file probes.
One segmented encoder writes each contiguous span with a new FFV1 keyframe
every six pictures. Six frames occupy an exact number of milliseconds at
these rates; this is not a general variable-frame-rate concat policy.
The muxer treats its output as a pattern and cannot rely on -n for each
part: only use new directories without percent signs.

The seed stages each original encoder input and retains its BLAKE3 digest.
`book` stores conservative bounds from the same list that was drawn, capped
at 4 MiB for the index and payload, plus ordinary job inputs. It re-evaluates
both snapshots on an edit and expands the changed and intersecting draws of
the new picture in their original order. A missing entry or failed proof
reverts to the dense path. Its source verification hashes, dictionary and
payloads are not free. Pinned producer: `f48b0849e` support.h and prefilter.h, using the default
ordered resynchronization path without the optional full-selection override.
The physics-order interval was selected for 17/18 refusals at `c33f1adb8`,
not as a representative sample. Check the exact tile counts from the
separate CPU replay alongside the decoded picture comparisons.
Every output is verified by per-frame SHA-256 of decoded RGBA or NV12 against a
post-delivery dense render, timestamps, tags, count and ordered packet hashes.
An unchanged frame key is a colour decision here, not proof of pick identity.

**Decoder process control only:** after one short run, use
`python3 -I cpp/media/tests/sparse/selected.py rgba "$fresh_out/lavapipe"`
(substitute nv12 for that layout) on the same assigned host inside tools/env.
The private manifest can omit closed parts, even when needed parts are
not contiguous. The test stages only the selected file links and compares
every output hash in requested order against the assembled original. One
raw buffer in the reader, no claim on decoder memory. This does not
change the legacy C++ delivery, which opens a decoder for each old part.

## Direct Worker crossing (correctness only)

Configure release with `-DPLD_PRIVATE_WORKER=ON` and build
`pld-sparse-video`. Set `PQ_WORKER=1 PQ_SCREEN=physics-order` in the
environment and use the same three commands above, with a fresh root
per run. Leave `PQ_WORKER_CUT` unset for 6+6+6, or set it to `12`
for 12+6. This variant reads the seed manifest with one ffmpeg child,
directly into each encoder input, not a whole part. It checks the
digest before any patch, then EOF and decoder exit before remux.
The bound is one reader picture, not the codec or encoder queue.
The trial pins Tier 0 by source digest; do not update it
without auditing the extracted methods. The private Worker sources under
`worker/` are from `6bf4d6202` with only the namespace changed to
`direct_rows`: the old recipe and paint-only controls must keep their
own planner, even in a build with both probes enabled.

This window has 18 changing positions, no holds and no skipped parts.
Each run has its own seed. Match the ordered description digests and
local counts of the independent Worker replay (protocol at
`8b449a31c:perf/c11/pq_incremental/worker_rows.md`), not legacy IR
keys. Only the original job takes full Worker snapshots;
the original scene expires before the edited job. Check each decoded
picture against the actual seed input, then allow an edit against that
position only. An unproved position fails this fixture. This exercises
the actual selected-row assembler and an output graph, not just the
selection decision. After delivery, render independently from legacy
SceneEvaluator snapshots and compare the decoded files. A trace has
no pixels, no prior-file authorization and no file result.

For the proposed measured producer see [receipt](RECEIPT.md).

## Spatial reuse inside closed FFV1 parts

Private two-stage fixture, **both commands required**. Use the Worker
build above and a fresh output root without percent signs, on the same
Linux host. Leave PQ_WORKER_CUT unset. Set PQ_RGBA=1 for RGBA8, or
unset it for NV12. Do not mix roots. Only use these scripts with the
complete artifacts from their own trusted test, not arbitrary MKVs.

```sh
export PQ_WORKER=1 PQ_SCREEN=physics-order PQ_ATLAS=1
bash cpp/media/tests/sparse/flight.sh lavapipe "$fresh_out"
python3 -I cpp/media/tests/sparse/slices.py --direct "$fresh_out/lavapipe"
```

The first stage writes a 100-slice FFV1 v3 seed with checksums, one
vertical raw atlas of complete slices per edited frame, the screen-cell
proof and independent dense reference hashes. It does **not** deliver
the edit. The Worker must widen to whole slices *before* drawing:
unchanged geometry outside the dirty cells can now contribute. The
control pays for a second description pass and full current expansion.
At this fixed size each slice is 3 × 27 cells; one common atlas across
the whole clip allows a single replacement encode. No seed picture
is requested as raw input to the edit. The independent seed check
does decode it.

The second stage reads the raw atlas, pads the rest black and runs
stock ffmpeg (still encoding a full-sized picture). It combines encoded
slices from the seed and the replacement only at matching positions,
keeping the same source for each slice throughout a six-frame part
because entropy state can carry. It verifies the join after remux
and checks every decoded picture, including decoding each part alone,
before linking worker-edit.mkv. It reads the compressed seed several
times and holds whole compressed streams. The small intermediate muxer
only supports this pinned one-track fixture and clock. Not a persistence
or recovery protocol, production sink, general FFV1 implementation or
timing comparison.

For the independent packet-level control, **instead** unset PQ_ATLAS
and set PQ_SLICE_PROOF=1 for the ordinary Worker run. Use slices.py
without --direct on that root with --side 2, 6 or 10. It extracts the
atlas from a finished edit and compares joined payloads byte-for-byte
against full re-encodes at that grid. The four-quadrant grid is a losing
case: every part touches every quadrant.

### No full-picture encode on revision

Use the same fresh Worker atlas root as above **instead** of the second
stage, once per layout. Use the pinned Linux install, inside tools/env:

```sh
python3 -IB cpp/media/tests/sparse/rice.py --control
python3 -IB cpp/media/tests/sparse/rice.py --direct "$fresh_out/lavapipe" --compare-padded
```

The second command also runs the original padded encoder as an independent
packet oracle. Drop `--compare-padded` to omit that cost. The edit itself
sends the pinned encoder only 192×108 images: for each part, six successive
images for one marked slice, then six for the next. One FFmpeg process,
one slice per image, key interval six. No full-sized raw image is fed to
the codec for the revision. The full-sized seed and the verification
decode still exist.

This works for the pinned FFV1 level 3 **Rice** profiles, not a general
FFV1 stream. Slice coordinates and the first-slice key flag are in the
byte-aligned prefix, not the entropy-coded residuals. Take the prefix
at the destination from the verified seed, replace the residual bytes,
write a new size/status and recompute the CRC. The 100 prefix lengths
per layout were measured as the common leading bytes of the corresponding
slices of two constant inputs (all 0 and all 128), excluding footers.
The script checks hashes of the concatenated key and non-key prefixes
and checks every subsequent prefix. Merely copying a mini packet failed
at slice 1 of picture 0. The synthetic moving-tile test compares every
byte against direct full-grid encodes, all 100 locations over six pictures
in both layouts. Use only trusted files from this fixture.

On physics 612–629 both layouts matched all replacement slices against
the padded control, the ordered remuxed packets, full fresh decoded
hashes and independent decodes of all three parts. The Worker still
produces 324 slice-positions. The codec takes 312, down from 1,800:
9,704,448 bytes NV12 or 25,878,528 bytes RGBA. It emits 467,096 or
598,061 bytes respectively before relocation. The other 1,488 slices
are retained. This trades away slice parallelism and increases packet
count; it does not establish a speedup. This Python control materializes
the reordered input and compressed streams, and still uses the previous
intermediate mux and verification. Not a production sink.

### Frame-order encoder → single-pass join

For the same Worker fixture keep one encoder per *active ordinal*, not
per screen location. Visit marked indices in ascending order on each
picture. Through a six-frame part a slot has one owner, so its FFV1
history remains intact. All active slots have reached a key boundary
at the next cut. Reassign them then, including after empty parts. A
short final group drains instead of continuing. Limit this trial to
18 concurrent histories and reject larger masks rather than silently
dropping changed slices.

Start from the previous section's completed control roots under
`$pair/{nv12,rgba}/lavapipe/`. On a private branch without a delivery
directory, bring in just the pinned test bridge before sync:

```sh
git archive c940cd9fb0d27e8ae9235107922ad4262a8c7f93 \
  cpp/media/tests/delivery/{bridge.c,delivery.py} | tar -xf -
```

Inside tools/env on the assigned Linux CPU lane with the pinned
FFmpeg dev libraries: `nice -n18 bash cpp/media/tests/sparse/live.sh "$pair" --join`.
Omit `--join` and the bridge for just the supply proof. One thread,
an RGBA→BGRA or NV12→planar conversion into the slot's frame, a
synchronous packet, header/size/CRC relocation, and a dictionary per
position. No raw or compressed history transpose. This does not remove
the Worker's file-backed atlas, extra description or full expansion.

Independent single-picture encodes failed on the non-key header.
Preserving the coding contexts matched every selected packet byte in
both layouts (312 slices each). A separate supply-only replay over
405 positions reorders whole parts, inserts blank parts and ends with
three positions; all 5,355 replacements matched per layout without
requesting the next input early. Rejected short inputs, mid-part
mask change, an empty payload for a nonempty layout and capacity overflow. Encoder test
process high water including a fixed 18-frame oracle, short → long:
45,804 → 45,796 KiB NV12 and 68,088 → 68,088 KiB RGBA. Not isolated
codec memory. The largest single input was 559,872 / 1,492,992 bytes,
and one position of replacement payload peaked at 28,662 / 38,102.

In the join test a separate seed pass simulates retaining the verified
seed digest, profile and two sets of slice prefixes (682 / 684 bytes)
at original publication. Include that read if they were not retained.
With these inputs, successful revision traffic, NV12 / RGBA:

* 10,077,696 / 26,873,856 bytes read from the raw atlas, in addition
  to the same number written by the Worker. These transfers dominate
  the container traffic below and are outside the bridge's counters;
* one seed pass 2,224,068 / 2,601,535 bytes, no decoded seed material;
* 1,744,101 / 1,972,334 copied and 467,558 / 598,523 new payload bytes;
* 2,213,001 / 2,572,183 bytes written including header updates;
* one final read 2,212,481 / 2,571,671 bytes, checking both continuous
  and independent decoders against fresh frame hashes before publication.

No intermediate mux or prior-edit input. A last-picture short supply
failed before publication. The independent audit *after* the successful
join reads the prior control to check ordered packet hash equality at
all 18 positions. This is an untimed private comparison. It still
requires a trusted profile, the exact fixed fixture, verified seed,
independent truth, per-position metadata and a footprint plan: it is
not a general admission policy or a constant-space claim for the job.

### Tile-major handoff without a raw atlas file

This variant is deliberately limited to the same 18-position physics
excerpt, the two pinned Rice profiles and three complete six-frame parts.
It uses the delivery lead's tile reader (`9d8ae0f49`) and direct mux
(`c940cd9fb`). The two codec sources are part of this branch.

**The producer needs a bounded look-ahead, the codec does not.**
Prove damage against the checked seed one frame at a time. Hold six
immutable descriptions and the changed geometry used to find support.
For matched draws keep their position and conservative old bounds,
not their paths. Close the union of dirty slices at the part boundary.
Only then gather the other current draws touching that union, merging
in the original paint order. The producer must include draws outside
the initial dirty cells because the replacement covers the *whole*
slice. A missing witness, missing identity or unsupported mask fails
the fixture, not a speculative reuse.

The GPU strip is still ordered by screen cell. Map each slot's 3×27
cells back to their strip indices and validate the permutation. Read
straight from the live strip into the corresponding AVFrame, including
the BGRA swap or UV split. This is one CPU copy, **not zero copy**.
Keep the readback alive until all those calls return. Each compressed
packet goes directly to a private Matroska writer. The seed was verified
on its own pass; require its full file digest at the end of revision
and continuous + independent fresh decoded equality before linking the
edit. The full oracle and extra checks are not a product cost estimate.

CPU-only transport check at `47a47bf38`: reverse all tile addresses
of the old file-backed controls to stand in for the GPU, then exercise
the actual C reader/slots/writer. Both layouts matched the prior 18
packets and independent decodes, refusing a bad seed identity, a changed
slot ordering and a duplicated source cell. This control necessarily
reads the raw atlas; it does not exercise the new C++ producer.

```sh
p=cpp/media/tests/sparse
cc -std=c11 -O2 -Wall -Wextra -Werror -shared -fPIC "$p/bound.c" "$p/packet_bank.c" \
  -o "$scratch/direct.so" $(pkg-config --cflags --libs libavformat libavcodec libavutil)
python3 -IB "$p/inline_control.py" "$scratch/direct.so" "$pair"
```

For the producer use a fresh `$bound` directory. Build release
`pld-sparse-video` with both `PLD_PRIVATE_WORKER` and `PLD_PRIVATE_BOUND`
ON, use the same inputs and validation as the previous experiment.
Set `PQ_WORKER=1 PQ_SCREEN=physics-order PQ_BOUND=1`; leave `PQ_ATLAS`
and `PQ_WORKER_CUT` unset. The trace also compares packed strip content
against independently expanded full lists. With both actual layouts
under `$bound/{nv12,rgba}/lavapipe`, compare against the earlier
verified pair using `python3 -IB "$p/check_bound.py" "$pair" "$bound"`.

**Advance the direct producer as the sparse control, not a default.**
At `6370a6b70` the release build, trace-vulkan full strip comparison
and validated software Vulkan (Mesa 25.3.6) passed. The missing-Worker
negative was refused. The pre-change trace had emitted only 10,016
individual cells, not enough to replace complete compressed slices.
The file-backed control failed the no-raw-intermediate check.

| Revision, 18 positions | File-backed | Direct |
|---|---:|---:|
| Worker descriptions | 36 | 18 |
| Segments for selected output | 413,341 | 310,273 |
| 64×4 cells | 26,244 | 25,272 |
| New readback, NV12 / RGBA bytes | 10,077,696 / 26,873,856 | 9,704,448 / 25,878,528 |
| Raw file, bytes written **and** same read, NV12 / RGBA | 10,077,696 / 26,873,856 | 0 / 0 |

Of 1,706 visible draws, 124 changed and 771 of the 1,582 remaining
draws overlapped the widened part masks. The direct arm gathered 203,036
snapshot bytes with 10,196 probes. Up to 4,966 changed path points
accumulated before closing a part. Charge the six **deep** description
pins and the geometry and codec contexts too; this is not a memory
saving claim. The smaller 10,016-cell renderer instead needs decoded
seed material. Those two controls address different bottlenecks.

Both layouts matched the same fresh SHA-256 streams, all 18 previous
compressed packets, tags, timestamps and the three independent decodes.
The old and replacement compressed byte counts and writer traffic were
unchanged from the frame-order join above. No speed, native GPU, general
scene or long-edit inference. Compare against optimized full redraw
through publication with the same seed and verification obligations
before choosing a policy.
