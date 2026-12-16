# Long-form intake: which clock are we measuring?

One chapter through one production job, including its actual assembly
and narration. A list of independent encodes does not measure the
lifetime of retained resources or the cost of crossing cuts. The three
A1 projects are anchors; they do not train a forecast.

```sh
tools/env python3 -B -m perf.c11.chapter "$MANIFEST" --ledger "$LEDGER"
tools/env python3 -B -m perf.c11.chapter "$MANIFEST" --ledger "$LEDGER" \\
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
  timestamps do not. Audio overlap and gap sum the positive and negative
  differences between decoded block extents and the next start, at the
  reported clock precision. They are not audible error or evidence of
  dropped words. Check codec priming, padding and presentation edits.
  The expected video end is the first video timestamp plus the nominal
  duration, not a measured last sample duration.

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

The same authored duration (701.3 s) would require **42,078 positions**
at 60 Hz. At 3840×2160 that is 523,517,644,800 bytes of NV12 per stream.
Do not run the two-full-file shot diagnostic for a chapter at that size.
A chapter quality pass needs bounded source and decode windows that carry
the previous position across their boundary.
