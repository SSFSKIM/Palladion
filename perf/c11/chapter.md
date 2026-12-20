# Long-form intake: which clock are we measuring?

One chapter through one production job, including its actual assembly
and narration. A list of independent encodes does not measure the
lifetime of retained resources or the cost of crossing cuts. The three
A1 projects are anchors; they do not train a forecast. The plan's `split` is
`anchor` for those three, `holdout` for every AMC 10 chapter (the
classification of `panel/sample.py`, plus any `amc10` name outside its
chapter pattern), and `development` otherwise; AMC 10 results may not guide
tuning.

```sh
tools/env python3 -B -m perf.c11.chapter "$MANIFEST" --ledger "$LEDGER"
tools/env python3 -B -m perf.c11.chapter "$MANIFEST" --ledger "$LEDGER" \
  --height 2160 --fps 60 --movie "$CANDIDATE"
```

- The input is a C3 long-form manifest (v0 or v1) with scene counts,
  contiguous half-open frame ranges and the final movie identity.
  The optional v1 cue ledger binds the final and per-scene hashes,
  actual presentation timestamps (PTS) at cuts and the original audio
  sample counts. Source calls are not sentence cues. The ledger is
  evidence supplied by the author, not a check of the WAVs themselves.
  Without it speech placement is unknown. The command never follows
  media or source paths from these files.
- The default grid is the reference's nominal size and rate. An override
  computes required positions, not synthetic frames. A cut between
  target frames needs an explicit authored decision. A 60 Hz production
  must actually evaluate that timeline, not duplicate 30 Hz images.
  `nv12_bytes_one_stream` is tight 8-bit 4:2:0 payload, not measured RAM.
- `--movie` inspects the explicit local file, with no image or sample
  dump. It decodes every video and audio block and hashes the file.
  Check the hash against the intended delivery receipt. Matching counts
  and PTS don't establish that a cut shows the right picture, a track
  contains the intended speech, or a candidate came from Palladion.
  No timing is claimed here; the delivery clock must separately include
  launch, build, frame production, mux and drain. Verification is a
  second endpoint. Metadata memory scales with frames and audio blocks,
  not frame area.
- `max_video_grid_error_s` removes the first video offset; the cut
  timestamps do not. Audio blocks must start in non-decreasing order
  (a repeated start is accepted: coarse clocks round neighbours together;
  a start that goes back is rejected). `audio_end_s` is the furthest end
  of any block so far, so a short block nested in a longer one does not
  pull it back or open a gap. A gap is a block starting after that end;
  `audio_overlap_s` sums, per block, the part of the block's own extent
  already covered by earlier blocks, so it never exceeds the block lengths.
  Block lengths minus overlap plus gap equals `audio_end_s` minus
  `audio_start_s`. These are at the reported clock precision, not audible
  error or evidence of dropped words. Check codec priming, padding and
  presentation edits. The expected video end is the first video timestamp
  plus the nominal duration, not a measured last sample duration.

## Reference check, not engine throughput

On the repaired published elimination chapter (SHA-256
`381c8cc6c022a9d29d38026910b876671c4a4eb4b69cb0a111085269a76365bd`),
the native 1920×1080 H.264 release decoded to 21,039 positions at a
nominal 30 Hz. All 14 scene-start timestamps agreed with the separate
packet ledger. They were **22.982–24.674 ms later** than their nominal
positions; the largest shift after subtracting the initial offset was
13/7680 s at position 16,454. The authored ledger has 157 sentence cues
and 210 source calls, six of them computed rather than resolved by the
source analysis.

Stereo AAC began at zero. The 30,949,101 decoded samples per channel at
44,100 Hz included 20,687 samples of adjacent timestamp overlap and no
gaps. Adding the block lengths alone would overstate elapsed audio by
0.469 s; the last decoded block actually ends only 1.60 ms after the
expected video end. Treat frame counts, sample counts and presentation
time as different observations.

How to read those audio figures: that decode predates the start-order
check and the maximum-end rule. It summed `previous block end - start`
between neighbours and did not record regressing or nested blocks. The
numbers satisfy the union identity above (30,949,101 - 20,687 samples at
44,100 Hz is 701.3246 s, the expected video end of about 701.323 s plus
1.60 ms), which is consistent with ordinary adjacent overlap, but it does
not prove no block regressed or nested. The chapter was not decoded again;
treat the overlap and "no gaps" as measured under the old accounting.

The same authored duration (701.3 s) would require **42,078 positions**
at 60 Hz. At 3840×2160 that is 523,517,644,800 bytes of NV12 per stream.
Do not run the two-full-file shot diagnostic for a chapter at that size.

## Comparing a continuous chapter without two raw movies

Use [stream_quality](stream_quality.py) **after** delivery, with an
independent lossless FFV1 recording of the staged 8-bit 4:2:0 planes
before compression. The camera, samples, picture sequence and conversion
must match. The producer must establish that provenance separately;
matching timestamps cannot do it. Do not make an FFV1 copy *of the
candidate* and call it a reference. This is a video diagnostic, not an
audio comparison, speed measurement or proof of fidelity to the scene.

```sh
tools/env cmake --build --preset release --target pld-compare
tools/env python3 -B -m perf.c11.chapter "$MANIFEST" --ledger "$LEDGER" \
  --height 2160 --fps 60 --movie "$CANDIDATE" > "$CHAPTER_REPORT"
tools/env python3 -B -m perf.c11.stream_quality "$CHAPTER_REPORT" \
  "$REFERENCE_FFV1" "$CANDIDATE" "$NEW_DIRECTORY"
```

Use the chapter's actual target settings; omit the ledger if unavailable.
Each input must be a self-contained .nut, .mkv, .mp4 or .mov file with
one video stream decoding as `yuv420p`. No manifests or playlists:
their hashes would not cover the actual pictures. Both PTS
sequences must match the zero-based rational target grid **exactly**.
For example, use a time base that can represent 1/60 s when capturing
FFV1 (such as NUT at 60 Hz). A Matroska clock quantized to milliseconds
may pass a half-tick tolerance elsewhere, but not here. No frame drops,
duplication, timestamp rounding or rescaling to repair an input.

The command checks the chapter plan and candidate digest, probes both
files, then decodes them through independent CPU FFmpeg pipes. It keeps
the raw K4 [decode-scene](quality.md#original-and-edit-validation-only-delivery-diagnostic)
reports at `START.json` with zero-based half-open windows. Each successive
window starts on the last picture of its predecessor. The merged metrics
keep that picture's incoming temporal difference and count it once.
Only `summary.json` marks completion: it includes both container and raw
stream digests, window digests and verdicts. A failed quality check
remains evidence (exit 1); it does not stop later windows. Exit 0 means
all windows passed, **not** a new whole-file K4 verdict. Invalid input,
short or extra data, or a failed decoder cannot produce a new summary.

`--window-bytes` bounds each temporary raw file (default 128 MiB, at
least two pictures). K4 also loads the pair in memory; the bound is not
a peak RAM claim. Compressed inputs, metadata and JSON reports grow with
duration. For producers already exposing blocking NV12 readers, use
[compare_streams](paired_clip.py) directly with frame count and both
independent PTS iterables in exact seconds, available before pixel reads.
The producers must make progress independently even if the other pipe is
full: the reader consumes one source picture before its decoded counterpart.
Check both producer exit statuses too. The existing short-shot capture
still stages raw movies; this does not change the renderer or gate jobs.

**CPU plumbing check, not a production result.** Two continuous synthetic
FFV1/NUT streams at 320×180, 60 Hz for eight minutes (28,800 positions,
2,488,320,000 raw bytes each), one black and one with a single white
20×20 square at position 96. With 8,294,400 bytes per window per stream,
all 304 windows completed; only [95, 191) failed. The peak luma error
was 219 codes at 96 and the two drift positions on the held source
were 96 and 97. The [short tests](test_stream_quality.py) put the defect
on a cut and separately compare a fragmented stream with a whole-window
measurement.
