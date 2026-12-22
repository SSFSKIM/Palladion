# Repeat pictures in real decoders and tools: findings

**Status, closed 2026-12-22 03:55Z.** The owner ended the player, phone and site checks here. HEVC repeats go on by default
once built, and AV1 stays off. What was not run is listed under "What stays untested".

The question: equal frames in a run are coded once, and pictures built after the encoder repeat them (HEVC skip pictures,
AV1 re-shown frames; design section 4.9, spike D). Do real players, decoders and tools handle such files as they handle a
normal encode? This is evidence, not product code.

## Recommendation: build it for HEVC; leave AV1 off for now

- **HEVC: build it, with the limits the design already has.** I and P pictures only, one active reference picture, a key
  frame at each chunk start. Every decoder, player, edit, transcode and the one real upload gave the right pictures at the
  right times, as for the control. The one open difference is that headless Firefox dropped more frames in some runs (Finding
  2). Runs of 660 repeats inside one group of pictures work, so no maximum run length and no periodic real picture is
  needed. With 120-frame chunks a run never passes 119 anyway.
- **AV1: do not switch it on yet.** Every decoder shows the right pictures in the right order, but NVIDIA's own stream parser
  gives re-shown frames wrong timestamps, from a hold of one repeat upwards (Finding 1). We cannot see which decoder a video
  site uses, and only the HEVC pair was uploaded. So encode every frame of an AV1 master. A route worth trying is a coded inter
  frame in which every block is skipped, the AV1 counterpart of the HEVC picture. It would be a new frame each time and not
  a second showing of an old one. It was not built.
- **Still unknown, above all:** hardware decoders in real phones.

## What was tested

A synthetic 1080p60 clip (moving text and shapes, a machine-readable frame number in each picture), encoded twice: once
with each distinct frame coded once and repeats inserted, and once with every frame encoded (the control).

| Pattern | Frames | What it holds |
|---|---|---|
| `mixed` | 480 | Holds of 1, 2 and 30 repeats; runs at the start and end; runs of 60 and 70 frames across the key frames at 120 and 240; four chunks joined by stream copy; an AAC track |
| `long1gop` | 721 | 30 moving frames, one frame with 660 repeats, 30 moving; one key frame in all |
| `longkey` | 721 | The same with a key frame every 120, so the run crosses five; seven chunks joined |

Encoders: NVENC HEVC and AV1 on an L4 (P1, constant QP), VideoToolbox HEVC on an M1 Max (which has no AV1 encoder), x265
(`ref=1`, temporal motion prediction on, so it takes the writer's other renumbering) and SVT-AV1 (low delay). That is 15
repeat files and 15 controls.

"Exact" means every frame's MD5 equals ffmpeg's software decode of the same file, and every timestamp is n/60. Inside a
chunk, each repeat also equals the frame it repeats.

## Results

| Tool | Version | Hardware or software | Codec | Repeat files | Controls |
|---|---|---|---|---|---|
| ffmpeg | 9.0.1, 9.1 | software | HEVC, AV1 (dav1d) | Correct count, times and repeats, 15 of 15 | Same |
| ffmpeg, VideoToolbox | 9.0.1, macOS 27.2.1, M1 Max | hardware | HEVC (VideoToolbox files) | Exact, 3 of 3 | Same |
| HM reference decoder | 20.0 | software | HEVC | Exact, 9 of 9 | Same, 4 of 4 run |
| **Chrome**, WebCodecs | 158.0.8127.108, headless | HEVC hardware only; AV1 software only on this Mac | HEVC, AV1 | Exact, 15 of 15 | Same |
| Chrome, `<video>` seeks | " | " | HEVC, AV1 | Every seek right, 15 of 15 files | Same |
| Chrome, `<video>` playback | " | " | HEVC, AV1 | Pictures in order, each within one frame of its callback's time, at most 6 dropped | Same, at most 3 dropped |
| **Firefox**, `<video>` seeks | 162.0.2, headless | HEVC hardware; AV1 not determined | HEVC, AV1 | Every seek right, 12 of 12 files (710 seeks) | Same |
| Firefox, `<video>` playback | " | " | HEVC, AV1 | Pictures in order. In the full pass each was within one frame of its callback's time; in 5 of 12 extra runs some were further off. **More dropped frames in some HEVC runs** (Finding 2) | Same pattern, 3 of 12 extra runs; fewer drops |
| Firefox, WebCodecs | " | software preferred | AV1 (HEVC unsupported there) | Right pictures and times, 5 of 5; it returns RGB, so not compared bit for bit | Same |
| **Safari's engine** (system WebKit, no visible window), WebCodecs | macOS 27.2.1 | HEVC; AV1 unsupported on this chip | HEVC | Exact after the engine's fixed limited-to-full range step, 7 of 7 | Exact, 3 of 4. NVENC `mixed` stalled in the page twice; the frames it returned had the right pictures and times |
| Safari's engine, `<video>` playback | " | " | HEVC | In order, every picture at its time, 7 of 7 (a hidden page gets few callbacks: 33 to 226 a run) | Same, 4 of 4 |
| Safari's engine, `<video>` seeks | " | " | HEVC | With the longer wait, 374 of 374 right (NVENC `mixed` twice, VideoToolbox `mixed`, part of x265 `mixed`) | 104 of 104 right (NVENC `mixed`; its last 10 were not run) |
| **NVDEC**, ffmpeg's parser | driver 615.71.10, L4 | hardware | HEVC, AV1 | Exact, 15 of 15 | Same |
| **NVDEC**, NVIDIA's parser | " | hardware | HEVC | Exact, 9 of 9 | Same |
| NVDEC, NVIDIA's parser | " | hardware | AV1 | Pictures exact, **timestamps wrong, 6 of 6** (Finding 1) | Exact |
| **Android 16** `MediaCodec`, `c2.android.hevc.decoder` | API 36 emulator | software (libhevc) | HEVC | Exact, 6 of 6 | Same, 1 of 1 run |
| Android 16, `c2.android.av1-dav1d.decoder`, `c2.android.av1.decoder` | " | software | AV1 | Exact, 4 of 4 each | Same, 1 of 1 run |
| Android 16, `c2.goldfish.hevc.decoder` | " | the emulator's stand-in for hardware | HEVC | Exact, 6 of 6 | Same, 1 of 1 run |
| Chrome on Android, WebCodecs | 133, emulator | the two above | HEVC, AV1 | AV1 exact. HEVC: right pictures and times, frame 0 missing | HEVC: frame 0 missing too |
| libhevc, 1 and 4 cores; libgav1, both threading modes | current sources, x86 | software | HEVC; AV1 | Exact, 9 of 9; 6 of 6 | Same, on those run |
| **Cuts, joins, speed, rate, reverse** with ffmpeg | a build of 2026-12-21 | software | HEVC, AV1 | 18 operations on 10 files: frames, pictures and times equal the control's (AV1 cannot go into MOV, for both; MPEG-TS was tried for HEVC only) | |
| **AVFoundation** (what macOS editors use): trims by copy, trims re-encoded, a join inside a run, speed x2 and x0.5, exact frame grabs | macOS 27.2.1 | hardware | HEVC | Equal to the control: all 7 operations on 3 NVENC and VideoToolbox files and x265 `mixed`, 6 on x265 `long1gop` | |
| **Transcode** to H.264, VP9 and AV1 at 720p and 360p | ffmpeg build of 2026-12-21 | software | HEVC, AV1 | 60 of 60: frame count, times and picture numbers right, audio length 8.000 s | Same; file sizes within a few per cent |

**Seeks** went to the middle, first and last frame of every run, the frame after it, and backwards out of it (114 places in
`mixed`, 20 in the long files). Cuts by stream copy started and ended inside runs, on the first and on the last frame.

**The wrong seek in Safari's engine was the test page's.** At first about one seek in 114 returned the previous picture, at a
different place each pass, in the control as well. The page read the picture too soon. With 350 ms more before reading there
was none in 478 seeks.

## Finding 1: NVIDIA's AV1 parser gives re-shown frames wrong timestamps

- **What happens.** With ffmpeg's `av1_cuvid` decoder, which uses NVIDIA's own parser, the pictures, their count and their
  order are exact, but frames in a hold carry later timestamps than their own, up to 4 frames late, and the last ones share
  one timestamp. `mixed`: 281 of 480 wrong (NVENC and SVT-AV1); SVT `long1gop`: 660 of 721.
- **Smallest case:** four frames, `a b b c`, the third a re-shown frame (`small.py`, `svt-min1`). Expected times 0 1 2 3; the
  decoder gives 0 2 2 3. The control gives 0 1 2 3. With `a b c c c c d e` it gives 0 1 5 5 5 5 6 7.
- **What it breaks.** Something that keeps those timestamps drops or shifts frames: ffmpeg's default transcode of `mixed`
  through this decoder kept 450 of 480 frames, where the control kept 480. The wrong times fall only inside a hold, where
  the picture does not change.
- **Cause (inferred, the parser is closed).** The time seems to be stored with the frame buffer. Showing the same buffer
  again overwrites it before the earlier showing has been handed out. It fits that an ordinary SVT-AV1 stream, which shows
  each hidden frame once (29 of 60 frames), is right, and that zero display delay (`-flags low_delay`) is right.
- **What avoids it.** On the decoder's side, zero display delay or ffmpeg's own parser (`-hwaccel cuda`). In the file, a
  maximum run length or a real picture every N frames does not help, since one repeat already fails; only coded frames do.
- HEVC skip pictures are new pictures and are not affected.

## Finding 2 (open): headless Firefox dropped more frames in some HEVC repeat runs

- **What was seen.** Over 19 playbacks of HEVC repeat files, 6 dropped 16 to 91 frames and 13 dropped 0 to 3. Over 19
  playbacks of their controls, the most was 7. The drops come in bursts, in moving stretches and in holds. AV1 does not show
  it: there two controls dropped 18 and 60, and the repeat files at most 11.
- **What it is not.** The pictures decoded are right, and so was every seek. Chrome, which uses the same hardware decoder
  through macOS, dropped at most 1 frame in any HEVC file, repeat or control.
- **What is not known.** The cause. The machine was heavily loaded by other work, and each repeat file was played just before
  its control, so load or order may explain it. In first trials, not counted above, a control dropped 192 frames and a repeat
  file 19. The checks were stopped before this was settled. A run on a quiet machine
  with the order alternated would settle it.

## Structure over the long run

`structure.py` and `av1struct.py`, on the NVENC, VideoToolbox and x265 files and on the AV1 `mixed` and `long1gop` files:

- **HEVC.** Picture order rises through all 721 pictures; no picture names a missing reference; the pictures held never pass
  what the SPS declares (2 of 2 with NVENC, 3 of 3 with x265); one slice a picture (75 allowed); no reordering; no HRD
  parameters are signalled, in the repeat files or the controls. The peak rate stays under a fifth of the level's limit. The largest picture-order step is 661, in the x265 file, and no decoder minded it.
- **The declared level is the same in the repeat file and the control.** NVENC and x265 declare 4.1, which fits 1080p60.
  VideoToolbox, fed by ffmpeg here, declares 4.0, whose limit is about half of 1080p60's sample rate. That is the encoder's
  choice and is in the control too; nothing refused it.
- **AV1.** No re-shown slot is empty and no key frame is shown twice. Level 4.1; one frame header a temporal unit, 60 a second
  against 300 allowed.
- HM 20.0 is a decoder, not a conformance checker, and no commercial analyser was available.

## A real upload (HEVC)

One pair was uploaded to YouTube, unlisted, with the owner's consent: `nvhevc-mixed` and its control. The upload and the
comparison were done by another session. In the 1080p60 AV1, 1080p60 H.264 and 720p60 H.264 versions that came back, both
clips have all 480 frames, each matching its source picture, and the two behave identically frame for frame.

Both came back at 59.84 frames a second with frames 31 to 299 one frame late. That is a fault of how the pair was remuxed,
not of repeats. `-use_editlist 0` alone leaves the AAC encoder's 1,024 samples of delay in the file, and ffmpeg makes room for
them by stretching the first video frame by 21.3 ms: the track became 8.0214 s long.

**A file without an edit list must also drop the AAC delay packet.** From a file muxed with ffmpeg's defaults:

    ffmpeg -i IN.mp4 -c copy -bsf:a "noise=drop='lt(pts,0)'" -use_editlist 0 -movflags +faststart OUT.mp4

| Measured on `nvhevc-mixed` | Default (edit list) | `-use_editlist 0` only | With the delay packet dropped |
|---|---|---|---|
| Video track, audio track | 8.0000 s, 8.0000 s | 8.0214 s, 8.0213 s | 8.0000 s, 8.0000 s |
| First video frame | at 0, 16.7 ms long | at 0, 38.0 ms long | at 0, 16.7 ms long |
| Sound against the source, decoded by ffmpeg and by Chrome | within 0.02 of a sample | 1,024 samples late | within 0.02 of a sample |

The lag was also measured with a click track put through the same command (0.01 of a sample). One cost: the first 10 ms of
sound fade in, because the dropped packet held half of that first block. A master that starts with silence loses nothing.
The corrected form was not uploaded.

## What stays untested

- **Hardware decoders in real phones and televisions.** The emulator has none. This is the largest gap. A clip for judging a
  phone by eye was made and checked in Chrome; no result from a phone is recorded here.
- An AV1 repeat file on a video site, and any site other than YouTube.
- Hardware AV1 decoding on Apple chips (M3 and later), and Intel's, AMD's and Windows' decoders.
- The Safari application itself: its engine ran here in a process without a visible window. iOS Safari.
- In Safari's engine: seeks in the rest of x265 `mixed`, and longer-wait seeks in the long files and the other controls. An
  earlier pass over VideoToolbox `long1gop` had 20 of 20 right.
- Firefox's dropped frames on a quiet machine (Finding 2).
- CapCut, the only video editor found installed: it needs the visible desktop and the owner's account, and it can sync to a
  service. AVFoundation stands in for editors on macOS. Premiere, Resolve and Final Cut are not installed.
- 4K, 10-bit and H.264 repeats (spike D covered 4K in ffmpeg, HM and VideoToolbox).

## The writer, and how to run it

The code is beside this file, in [`2026-12-22-c7-repeat-pictures-decoders/`](2026-12-22-c7-repeat-pictures-decoders/).

| File | What it is |
|---|---|
| `hevc.py` | **The HEVC writer**, unchanged from spike D. `SkipSliceBuilder` writes the all-skip slice (`_code_data` the CABAC data, `nal` the slice header), `insert_repeats` places the pictures and renumbers the encoder's own, `parse_sps`, `parse_pps` and `parse_slice_header` read what the writer needs. |
| `bits.py` | Bit reader and writer, Annex B splitting, emulation prevention |
| `av1.py`, `h264.py`, `staticrun.py` | The other two codecs and the command line, unchanged from spike D |
| `prove.py`, `prove_stream.py`, `avf_frames.swift` | Spike D's proofs |
| `synth.py`, `lossless.py`, `seqs.py`, `build.py` | The synthetic clip, its hold patterns, and each repeat file with its control |
| the rest | The decoder, browser, editing, structure and transcode checks |

Python 3.10 or later; the writer needs nothing beyond the standard library.

    staticrun.py inspect IN.hevc                    # the parameter sets, and which renumbering applies
    staticrun.py hevc IN.hevc 0,0,30,0 OUT.hevc     # one count per coded frame: extra copies that follow it
    ffmpeg -f hevc -r 60 -i OUT.hevc -c copy -bsf:v setts=pts=DTS -tag:v hvc1 OUT.mp4

The input is Annex B, I and P pictures only, one active reference picture.

## What this shows for slices that cover part of a picture

Nothing here built or tested a partial picture. The points down to the table are what the code does and what the streams
contain. The last group is reasoning from the HEVC standard about what would have to change; none of it is tested.

**Slice address.** The writer only makes a slice that is the whole picture. `nal()` always writes
`first_slice_segment_in_pic_flag` = 1 and never a `slice_segment_address`, nor the `dependent_slice_segment_flag` that
precedes the address when the PPS enables dependent slices. `_code_data()` always starts at the first coding tree block
(CTB) and sets `end_of_slice_segment_flag` only at the last one of the picture.

**Picture order.** A whole-picture repeat is a new picture, so the writer invents a picture order count (POC) and moves the
later ones. A slice inside an encoded picture adds no picture, so none of that renumbering (`plan()`, `_rewrite_slice()`)
applies to it.

**An encoded slice and a skip slice have never shared a picture.** Encoded pictures with several slices were accepted as
input (`prove.py`, three slices), but every repeat is one slice that fills its own picture.

**Parameter-set fields the writer depends on.** From the SPS: picture width and height, CTB size, minimum coding block
size, POC LSB width, the number of short-term reference picture sets, long-term presence, temporal motion vector prediction
(TMVP), sample-adaptive offset (SAO), chroma format, the decoded-picture buffer size. From the PPS: initial QP (it sets the
CABAC start states), WPP, merge level, extra slice header bits, output-flag presence, default reference counts,
`cabac_init_present`, weighted prediction, chroma QP offsets, transquant bypass, the deblocking controls,
`loop_filter_across_slices`, header extension. Tiles, B slices, long-term references and range extensions are refused.

**Deblocking and SAO.** SAO flags are written 0. Deblocking is switched off only if the PPS allows the override. None of the
three encoders' streams here allows it, so deblocking stays **on** in every skip slice tested here, and the result is exact
only because the boundary strength is 0 between blocks with no residual, the same reference and equal motion. When
the PPS sets `loop_filter_across_slices`, the writer sets the slice flag to 1.

**What the encoders' streams force** (1080p, read with `staticrun.py inspect`):

| | NVENC HEVC, P1, one reference | VideoToolbox HEVC (M1 Max) | x265, `ref=1` |
|---|---|---|---|
| Coded height, cropped to 1080 by the SPS | 1088 | 1088 | 1080 |
| CTB / smallest coding block | 32 / 16 | 32 / 8 | 64 / 8 |
| POC LSB bits | 8 | 11 | 8 |
| TMVP | off in the SPS | on in the SPS, off in the slices | on |
| WPP (one CABAC substream per CTB row, entry points in the header) | off | on | on |
| Deblocking override in the PPS | absent | absent | absent |
| Loop filter across slices (PPS) | 1 | 0 | 1 |
| Reference picture sets in the SPS | 1 | 4 | 0 |
| Picture buffer | 2 | 6 | 3 |
| Weighted prediction (PPS) | off | off | on |
| `cabac_init_present` | 1 | 0 | 0 |

With NVENC's buffer of 2, a picture may keep only the one it repeats.

**To change for a partial slice (reasoned from the standard, untested):**
- *Address.* Write `first_slice_segment_in_pic_flag` = 0 and a `slice_segment_address` of Ceil(Log2(CTBs in the picture))
  bits: 11 bits for 60 x 34 CTBs of 32. Slices run in raster order of CTBs, so a band is whole CTB rows (32 luma rows here).
- *Shared header fields.* All slices of a picture must carry the same PPS id, POC LSB, reference picture set and slice TMVP
  flag. With one reference, index 0 must be the previous picture.
- *Neighbours.* `_zorder_avail()` assumes one slice, and the split and skip contexts test only the picture edge
  (`_in_pic`). Blocks of another slice are unavailable for all of these, so each needs the slice start. This also keeps the
  zero-motion argument sound: a skip block never merges with an encoded band's motion. Under WPP, a row's CABAC state is
  taken from the row above only if that row is in the same slice.
- *Filters at the seam.* With an encoded block on the other side the boundary strength may no longer be 0, so deblocking can
  change up to three luma rows of the "same as before" side. The slice that starts at the seam decides for its upper edge,
  so the band and the first slice after it both need `slice_loop_filter_across_slices_enabled_flag` = 0 where the PPS
  sets the feature (NVENC's does). The writer now writes 1. What NVENC writes in its own slices was not read.
- *Motion across the seam.* An encoder given only the band as its picture pads beyond the band's edges, while a decoder of
  the full picture reads the real rows there. Any vector (or its 8-tap filter) that reaches past the band decodes wrong,
  and the error propagates.
- *Levels.* Levels 4 and 4.1 allow 75 slice segments a picture.

## A separate result: strips from several encoder sessions in one picture

A sample from another study, not a repeat file: 1920x1024, 30 fps, 90 frames, four slices a picture, joined from separate
NVENC sessions, with motion kept inside each strip and filtering across slices off. The expected pictures were composed from
the source streams, without the splice. The sample is not in the repository.

| Decoder | Result |
|---|---|
| ffmpeg software, HM 20.0, libhevc (1 and 4 cores) | 90 of 90 frames exact, from the MP4 and from the elementary stream |
| NVDEC on a third NVIDIA L4 host, ffmpeg's and NVIDIA's parser | 90 of 90 exact from both files, every timestamp right |
| Android 16 emulator, software decoder and the emulator's own | 90 of 90 exact, every timestamp right (MP4) |
| AVFoundation, trims by stream copy | 50 of 50 and 30 of 30 frames exact |
| AVFoundation, trim re-encoded | 20 frames, 36.8 dB against the source |
| ffmpeg, cut and re-encoded (x264, CRF 14) | 30 frames, 44.4 dB against the expected pictures |
| ffmpeg transcodes to H.264, VP9 and AV1, 720 and 360 lines | 90 frames each; quality against the expected pictures from 0.2 dB below to 1.0 dB above that of transcoding those pictures directly |
| Chrome (hardware), WebCodecs | 90 of 90 exact, every timestamp right; seeks match the expected pictures |
| Safari's engine, WebCodecs | 90 of 90 exact after its range step, every timestamp right |
| Firefox and Safari's engine, `<video>` | Frames 0, 15, 45 and 89 pixel-identical to a lossless copy of the expected pictures shown by the same browser |
