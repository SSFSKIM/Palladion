# Where a cold hardware file spends its time

**Do not start by replacing the MP4 muxer.** The existing end-to-end
data locate much of cold file time inside the combined encode request,
not within its drain or the MP4 rewrite specifically. There is a
separate expensive audit. It is not on the product file clock. None
of the following is a measurement of a new implementation's latency.

## Available direct evidence

At `cbb611cbc:perf/c11/screen30/`, each original has one dedicated
verification probe after paired takes on an L4. The table reads
`verification.{file_ns,verified_ns,stages.encode_job_s}` and the original
byte counts in each JSON. The extra original's hash matched the control
for each version. Do not mix these individual measurements with
the paired estimates or infer distributions. These are **1080p30
silent master** development files, one shutter step, not a 640×360
preview, not the user's full production path, not a model of the next
renderer. They are the nearest direct controls found. The examples
preview path in that revision instead renders to cache before encoding;
it is not a cold direct comparison.

| Original | Positions / fresh draws | Integrated encode job (s) | File ready (s) | Through separate audit (s) | File bytes |
|---|---:|---:|---:|---:|---:|
| Recap | 1,439 / 776 | 4.117 | 5.804 | 34.478 | 3,483,043 |
| Physics | 1,110 / 1,103 | 8.014 | 9.554 | 39.167 | 22,385,286 |
| Cube shell | 180 / 121 | 0.826 | 1.334 | 5.259 | 838,840 |
| Foundation seams | 1,696 / 343 | 2.656 | 3.312 | 36.181 | 1,348,291 |

The integrated encode job takes about 62–84% of these clocks through
close. It includes device and renderer work, not just a codec. For
the mixed scene the independent four-take stage means are 0.159 s
scene-to-wire, 0.023 s build call, 2.671 s encode call and 0.486 s
other. Client calls contain the daemon times. The mixed original
submitted 1,696 positions even though only 343 needed a fresh draw.
Skipping held positions is **not** a semantics-preserving change:
in the mixed clip 1,028 of 1,357 identical adjacent NV12 pairs changed
decoded luma. The separate repeat-insertion experiment in
`2026-12-10-archrev-encode-ceiling-findings.md` has explicit encoder
reference constraints and is not the same elementary stream.

The extra audit at this pin (`perf/c11/delivery.py`) invokes ffprobe
to check decoded count, extent and timestamps, then ffmpeg to hash the
native decoded stream, then hashes the file. For the mixed probe the
interval between successful client return and verification is 32.869 s.
One tight 8-bit 4:2:0 traversal at 1080 for 1,696 pictures represents
5,275,238,400 bytes, versus 1,348,291 compressed bytes on disk. That
is logical work: the two tools need not export two raw files. The
measurement cannot isolate SHA, decoder, process startup or file I/O.
A single decoded pass for both timestamp and digest evidence merits
separate consideration for an audit implementation. This is **not**
a change to C11's fixed external verifier.

## What is on the close path

At `9c77bf928`, `cpp/daemon/jobs/src/jobs.cpp` sends every position to
the sink, including holds. Hardware conversion does not read the image
on CPU. The Metal callback converts length-prefixed NALs back to Annex B
and emits parameter sets before each key. NVENC emits Annex B, collects
a completed bitstream with a blocking lock in order and checks submission
success. Both put compressed data on the bounded writer queue to the
pinned ffmpeg child. `cpp/media/src/mux.cpp` supplies the clock and
timescale, uses the HEVC metadata bitstream filter (including chroma
location) and requests hvc1 MP4 with a front index via +faststart.
The close waits for outstanding encoder work, the writer, the mux
child and diagnostics. The job checks errors and finishes publication
including the sidecar. A failed submission or child must not be
mistaken for a shorter film.

The earlier synthetic mini control in
`2026-12-05-p1-c1-k7-report.md`, K7.b configuration D, 240 distinct
4K frames and three in flight, reports 106.16 fps for frame work vs
98.34 through finish, excluding setup. These are separate medians:
the roughly 0.18 s difference inferred from their reciprocals is a
scale check, **not** an observed mux timer. The clock boundary in
`cpp/media/tools/pld_media_bench.cpp` includes the entire sink finish.
No direct component timing or cold short-preview trace was found.
