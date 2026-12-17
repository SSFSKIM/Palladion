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

## What a front index costs in bytes

The available measurements did not include a retained hardware
elementary stream. At `54e0c2444`, on one assigned serial CPU guest,
`nice -n18 bash cpp/media/tests/delivery/probe.sh --front` compares two
**mux-only** arms in the same pinned libavformat. No child process,
renderer, encoder, HEVC picture, decoder or timer. Feed one opaque
length-prefixed non-VCL placeholder per position, after the notional
bitstream filter. These files are **not playable** and are discarded.

The first run at `e26c77820` failed at front.c:183: the dummy 23-byte
HEVC configuration with zero arrays did not round-trip. Both modes
actually wrote the same eight-byte `hvcC` (box header only) and demuxed
zero bytes of extradata. The diagnostic compares those two outcomes,
not dummy input equality. It offers **no** evidence about parameter
sets, VUI preservation, reordering, real key eligibility or decode.
Production would need all of those checks. The smaller index is also
not a bound on real metadata.

In both arms require a front moov before the sole mdat. With parsing
and field inference disabled, compare every demuxed payload to its
generated bytes, exact key flags, PTS, DTS, duration, timescale, colour
tags, dimensions, hvc1 and EOF. All ten successful files passed. The
default is 30 Hz, every 60th key, no composition offsets. Packet lengths
vary synthetically; only the mixed total matches known elementary bytes.
Physics uses the **file** total as a scale. Each slash separates
`+faststart` and a head reservation of `2048 + 8 × positions` bytes.

| Fixture (positions) | Payload | Faststart shift read | Trailer writes | All writes | Closed demux read = file size |
|---|---:|---:|---:|---:|---:|
| Mixed (1,696) | 1,343,101 | 1,343,145 | 1,350,801 / 15,620 | 2,693,946 / 1,358,765 | 1,350,825 / 1,358,761 |
| Physics (1,110) | 22,385,286 | 22,385,330 | 22,390,874 / 10,932 | 44,776,204 / 22,396,262 | 22,390,898 / 22,396,258 |
| 30000/1001 Hz (179) | 500,000 | 500,044 | 501,512 / 3,484 | 1,001,556 / 503,528 | 501,536 / 503,524 |
| 60 Hz (3) | 60,000 | 60,044 | 60,800 / 2,076 | 120,844 / 62,120 | 60,824 / 62,116 |
| All keys (1,696) | 1,343,101 | 1,343,145 | 1,350,669 / 15,620 | 2,693,814 / 1,358,765 | 1,350,693 / 1,358,761 |

Trailer writes are included in all writes. Each faststart trailer
reopened the file once; none of the reservations reopened or read it.
Four output seeks in every success. Counts measure AVIO traffic, not
physical storage or page misses. The test also reads eight bytes per
top-level box and the first moov + free + 40 bytes to inspect hvcC,
separate from the full demux. No subtraction for cache hits. On the
physics scale the shift read plus write difference is 44,765,272 bytes
before charging 5,360 extra closed-read bytes. Mixed saves only
2,678,326 bytes before 7,936 extra. The payload still has to be written
and the last sample accepted before publication.

**Failure matters.** Reserving 512 bytes on mixed returned trailer
failure (needed 7,176 more) after 1,350,829 written bytes. No audit
or publication; a retry would have to recover the compressed stream
or encode it again. The tested reservation is not a sizing rule for
arbitrary tracks, large offsets, metadata or varying timestamps. Don't
trade reliable close for this heuristic. A future real trace should
split producer wait, device drain, queue drain, child exit and sidecar
publication, then compare a safe front reservation only if the rewrite
is material. Keep the external audit separate.
