# Below-the-package redesign, spike D — the encode ceiling: findings

Spike D of the below-`ScenePackage` design (`design.md` 4.9, "Output"). It answers: **what is the highest rate at
which each reference machine turns rendered frames into a finished file at master quality, by which means, and
what must the output stage be to reach it?** Measurements were taken on 2026-12-10 and 2026-12-11. Branch
`spike/encode-ceiling` (local only), code under `spikes/encodeceiling/`. Nothing here is production code, and
nothing lands.

Machines:
- **mini:** Apple M2 Pro, 10 cores (6 performance and 4 efficiency), 16 GB, macOS 27.0. One video encode engine and
  one ProRes engine.
- **L4:** NVIDIA L4, driver 615.71.10, NVENC API 13.0 (the driver offers up to 13.1), 2 NVENC engines, 28 vCPUs.
- Every timed row ran under `tools/measure`. On the mini that was inside `tools/gate hold mac --timed`; on the L4
  every row carries the same uptime token.

## 0. Verdict

The finished-file rate is the smaller of the renderer's rate and the output stage's. In the table below:
- "master" means 4K60, 8-bit 4:2:0, closed-GOP chunks joined by stream copy.
- Quality is stated per point in section 3.
- Every rate is frames of finished video per second, from frames already in GPU memory. The renderer is not
  counted; section 6 gives that.

The owner chooses the master preset from these four tables, one per machine and resolution. Each row gives:
- **rate:** the highest finished-file rate that configuration reaches (timed, frames resident in GPU memory, the
  renderer not counted; section 6 adds the renderer);
- **× production:** that rate against today's production setting on the same machine. Production is VideoToolbox
  HEVC at `Quality` 0.8 on the mini (`sink.h`), and NVENC HEVC P1, high-quality tuning, constant QP 20, I/P frames
  and one session on the L4. The L4's quality was encoded at QP 18 and 22; QP 22 is shown;
- **quality:** untimed, from the same encoder on two clips:
  - `illus` is W-illus, the hardest content measured (gradients, blur, 10,000 paths), so it shows the quality cost;
  - `math` is the owner's Manim scene S03, where every setting is transparent.

What each quality column measures:
- *VMAF* is the mean of `vmaf_4k_v0.6.1` at 4K or `vmaf_v0.6.1` at 1080p, from libvmaf 3.2.
- *PSNR-Y* is the mean luma PSNR. It comes from libvmaf (capped at 60 dB) for NVENC, VideoToolbox HEVC at 4K and the
  software encoders. It comes from the harness's own uncapped computation, marked †, for ProRes and VideoToolbox at
  1080p.
- *Mb/s* is the bitrate at 60 fps.

Every quality figure is against the encoder's own 4:2:0 input. Repeat insertion changes no quality figure: repeats
are exact.

**mini, 4K** (the 4K60 master)

| Configuration | Rate (timed) | × production | `illus` VMAF / PSNR-Y / Mb/s | `math` PSNR-Y / Mb/s | What bounds it |
|---|---|---|---|---|---|
| **Production:** VideoToolbox HEVC, `Quality` 0.8, 1 session | 52.3 fps | 1.00 | 100.0 / 50.0 / 63.5 | 60.0 / 3.7 | the one video engine (2 sessions: 51.4) |
| VideoToolbox HEVC + `PrioritizeEncodingSpeedOverQuality` | **102.1 fps** | **1.95** | 100.0 / 48.1 / 55.3 (−1.9 dB at 13% fewer bytes) ¹ | 58.9 / 3.2 | the same engine, fast mode |
| ProRes 422 HQ (Proxy, LT and 422 run at the same rate) | **430 fps** | **8.2** | — / 57.5† / 1,838 | 81.4† / 202 | the ProRes engine; it runs beside HEVC |
| SVT-AV1 preset 10, CRF 25, on the 10 cores | 70–145 fps | 1.3–2.8 | 98.4 / 46.0 / 14.9 | 59.3 / 0.7 | the CPU; it does not slow VideoToolbox |
| Production + repeats inserted (owner's content ×1.67) | ≈ 87 fps | 1.67 | as production | as production | the engine, on distinct pictures only |
| Speed priority + repeats inserted (owner ×1.67; `foundation_seams` ×4.94) | **≈ 170 fps (owner) / ≈ 504** | 3.3 / 9.6 | as speed priority | as speed priority | then the renderer (2D renders at about 545 fps at 4K on the mini) |

¹ Quality was encoded with speed priority and real time together. Real time adds nothing at 4K (100.8 fps against
102.1).

**mini, 1080p**

| Configuration | Rate (timed) | × production | `illus` PSNR-Y† / Mb/s | `math` PSNR-Y† / Mb/s |
|---|---|---|---|---|
| **Production:** VideoToolbox HEVC, `Quality` 0.8 | 197.7 fps | 1.00 | 48.0 / 30.4 | 60.9 / 1.8 |
| + speed priority | **368.6 fps** | 1.86 | 45.7 / 26.1 (with real time) | 55.9 / 1.4 |
| ProRes 422 HQ | 403.5 fps | 2.04 | 54.0 / 461 | 79.2 / 79 |
| SVT-AV1 preset 10, CRF 25 (10 cores) | 286–544 fps | 1.4–2.8 | 42.1 / 7.1 (libvmaf; VMAF 94.3) | 53.3 / 0.3 |
| x264 veryfast, CRF 20 (10 cores; quality shown at CRF 16) | 371–735 fps | 1.9–3.7 | 44.0 / 9.4 (libvmaf; VMAF 95.3) | 54.8 / 0.3 |

**L4, 4K** (the 4K60 master)

| Configuration | Rate (timed) | × production | `illus` VMAF / PSNR-Y / Mb/s | `math` PSNR-Y / Mb/s | What bounds it |
|---|---|---|---|---|---|
| **Production:** NVENC HEVC P1, high-quality tuning, QP 22, 1 session | 501.6 fps | 1.00 | 99.5 / 49.3 / 41.2 | 60.0 / 2.5 | both engines, through automatic split-frame encoding; a 2nd session adds nothing (497.1) |
| NVENC AV1 P1, QP 96 / QP 64 | 502.5 fps | 1.00 | 98.6 / 46.3 / 20.8 — 99.5 / 48.6 / 36.1 | 58.5 / 1.2 | both engines |
| NVENC HEVC P4, QP 22, 2 sessions (chunks) | 223.7 fps | 0.45 | 99.6 / 49.4 / 37.3 | 60.0 / 1.6 | both engines |
| NVENC HEVC P7, QP 22, 2 sessions | 75.9 fps | 0.15 | 99.6 / 49.6 / 33.5 | 60.0 / 1.6 | both engines |
| x265 medium, CRF 18 (28 vCPUs) | 31–50 fps | 0.06–0.10 | 98.7 / 47.2 / 15.2 | 60.0 / 1.0 | the CPU |
| SVT-AV1 preset 10, CRF 25 (28 vCPUs) | 72–153 fps | 0.14–0.31 | 98.4 / 46.0 / 14.9 | 59.3 / 0.7 | the CPU |
| Production + repeats inserted (owner ×1.67; `foundation_seams` ×4.94) | **≈ 840 fps (owner) / ≈ 2,480** | 1.67 / 4.94 | as production | as production | the renderer: 2D at 4K renders at 545–740 fps today, and today's end to end is 428 fps |

**L4, 1080p**

| Configuration | Rate (timed) | × production | `illus` VMAF / PSNR-Y / Mb/s | `math` PSNR-Y / Mb/s |
|---|---|---|---|---|
| **Production:** NVENC HEVC P1, QP 22, 1 session | 1,004.0 fps | 1.00 | 96.9 / 47.0 / 18.9 | 59.1 / 1.0 |
| Same, **2 sessions** (closed-GOP chunks, stream-copied) | **1,964.6 fps** | **1.96** | identical | identical |
| Same, 1 session, split-frame forced to 2 | 1,732.4 fps | 1.73 | identical | identical |
| NVENC AV1 P1, QP 96, 2 sessions | 1,950.6 fps | 1.94 | 95.4 / 44.1 / 9.8 | 55.6 / 0.6 |
| NVENC HEVC P4 / P7, QP 22, 2 sessions | 828.7 / 295.5 fps | 0.83 / 0.29 | 97.0 / 47.1 / 17.2 — 97.1 / 47.3 / 15.7 | 59.3 / 1.0 — 60.0 / 0.8 |
| + repeats inserted (owner ×1.67) | ≈ 3,280 fps (2 sessions) | 3.3 | as above | as above |

**Recommendation for the master preset** (the choice is the owner's):
- **mini:** turn on speed priority. It doubles the rate for about 2 dB of PSNR on the hardest content, and costs
  nothing visible on maths.
  - ProRes 422 HQ is 8× faster again, but its bytes (200 Mb/s on maths, 1.8 Gb/s on illustration) make it a
    mezzanine, not a master.
- **L4:** keep P1. The slower presets buy 10–20% of bytes at equal QP and no visible quality on this content, for
  2–7× the time.
  - Run two sessions at 1080p.
  - Insert repeats rather than encode them, on both machines.

What the verdict rests on:

1. **On the mini the media engine is the bound, and sessions do not raise it.**
   - A second VideoToolbox session gives nothing: 197.7 vs 191.6 fps at 1080p, 52.3 vs 51.4 at 4K.
   - HEVC and H.264 share the one engine: 94.5 + 94.7 fps when run together.
   - VideoToolbox's `PrioritizeEncodingSpeedOverQuality` doubles the rate: 368.6 fps at 1080p and 102.1 at 4K,
     against 197.7 and 52.3. That is the largest single lever on an Apple encoder, and it was never tried before.
   - The ProRes engine is a separate block. ProRes 422 (Proxy, LT, 422 and HQ alike) encodes 430 fps at 4K, at the
     same time as HEVC (52.3 + 431.4 fps measured together).
   - The CPU has room too. SVT-AV1 at preset 10 on the 10 cores encodes 70–145 fps at 4K, and x264 veryfast 91–176.
     Running beside VideoToolbox, SVT-AV1 leaves it unslowed (270.1 fps alone against 274.7 with it).
2. **On the L4, NVENC at preset P1 is not the bound for 3D.** It becomes the bound for 2D at 4K as soon as frames are
   produced in parallel.
   - P1 runs 1,004 fps per session at 1080p and 1,965 with two sessions. At 4K one session runs 502 fps and already
     occupies both engines (split-frame encoding switches on by itself); two sessions with splitting off give the
     same 507.
   - The slower presets cost: at 4K P4 is 113 fps with one session and 224 with two, P7 is 76, and the
     ultra-high-quality tuning is 105.
   - Split-frame encoding switches on by itself only at P1 (113 fps for P4 alone against 224 with two sessions). For
     presets above P1, chunks on two sessions are the way to use both engines.
3. **Not encoding repeated frames is the one lever that multiplies every encoder's rate.**
   - The hardware encoders cost the same per frame whatever the content. The same frame in every picture encodes at
     1,007 fps (NVENC, 1080p) and 197.7 fps (VideoToolbox) — exactly the moving-content rates.
   - So a repeat costs a full encode unless it bypasses the encoder.
   - Inserting skip pictures (HEVC), re-shown frames (AV1) or skipped pictures (H.264) after the encoder is exact,
     costs 0.04–0.37 ms a frame in Python, and survives chunk concatenation.
   - On the owner's Manim chapters it multiplies the finished-file rate by 1.67. On `foundation_seams` it is 4.9.
4. **The real hand-off costs 1–14% against the harness.** Today's `encode` job, re-sending one frame for every
   picture, reaches:
   - mini: 192.8 fps at 1080p and 51.7 at 4K, against the harness's 197.7 and 52.3;
   - L4: 863 fps at 1080p and 432 at 4K, against 1,004 and 502.
   The L4 gap is the job's own per-frame submission and its single serial sink (section 6).

## 1. What was measured, and how

| Part | Where | What it does |
|---|---|---|
| NVENC harness | `nvenc/nvceil.cpp` | Holds the source frames as NV12 in CUDA memory, uploaded before timing. Encodes N sessions in closed-GOP chunks with any preset, tuning, rate control or split mode. Writes Annex B, MPEG-TS or OBU per chunk. Verify decodes every chunk and the joined MP4 and compares each frame with its source, in order. |
| VideoToolbox harness | `vt/vtceil.mm` | Holds the source frames in IOSurface-backed `CVPixelBuffer`s in each codec's native format. Encodes N sessions in closed-GOP chunks with HEVC, H.264 or ProRes. Probes ring depth and release order. Same verify. |
| Repeated-frame tools | `bitstream/staticrun.py` | HEVC skip pictures, H.264 skipped pictures, AV1 re-show of the previous frame, and per-sample durations in MP4. `prove.py` and `prove_stream.py` hold the proofs. |
| Quality | `quality/measure.py`, `hw_measure.py`, `sw_sweep.sh` | Decodes to raw, then runs VMAF (`vmaf_v0.6.1`, or `vmaf_4k_v0.6.1` at 4K) and PSNR Y/U/V against the source by frame index, plus bitrate at 60 fps. |
| Timed batch per host | `window/host.sh` | Encoder matrix, software encoders, K pipelines (`tools/kproc.py`) and production end to end, all under one `tools/measure`. |
| Sources | `tools/rgb2i420.py`, `make_clip.sh` | RGB is converted to I420 with production's conversion (`shaders/media/convert.slang`): BT.709 on the sRGB-encoded values, limited range, 2×2 box chroma. |

Sources, each at 1080p60 and 4K60:
- **`math-manim`:** the owner's Manim CE 0.20.1 scene `S03_Strip` of calcab-u8c03 (area between curves), rendered
  with Manim. The 480 and 240 frame windows are taken from the PNG sequence. That sequence leaves out frozen
  waits, so these windows are all motion and are the worst case for an encoder.
- **`illus`:** S1's `W-illus` display list (10,057 paths, 52 filtered layers, a parallax pan), rendered with S1's
  Blend2D harness. Its 60 frames are played forward and back to make 118.
- **`math-engine` and `3d`:** production's `vertex_form` (2D pre-calculus) and `expr_surface` (3D ExprIR surface),
  rendered by today's daemon at `master-1080p` and `master-4k` through the lossless readback sink.
- **`fs-distinct`:** the 343 distinct pictures of production's `foundation_seams` (1,696 frames).

The encoders were fed from frames resident in GPU memory, as S3 and K7 did:
- NVENC from CUDA device memory;
- VideoToolbox from IOSurfaces, which on Apple are the GPU's memory;
- software encoders from raw frames in the page cache, which run far ahead of them (the source is never the bound).

Section 6 gives the production pipeline end to end.

## 2. Throughput

### 2.1 mini (M2 Pro), timed, 13:23–13:51Z on 2026-12-11

VideoToolbox runs at production's settings: Main profile, no frame reordering, a key frame every 120 frames,
`Quality` 0.8, `RealTime` false. Each row has at least 6 s of timed frames. The source is `math-manim` unless named.

| Configuration | 1080p fps | 4K fps | Mb/s at 4K (math / illus) |
|---|---|---|---|
| HEVC, production settings, 1 session | 197.7 | 52.3 | 3.7 / 63.5 |
| HEVC, 2 sessions | 191.6 | 51.4 | |
| HEVC, `PrioritizeEncodingSpeedOverQuality` | **368.6** | **102.1** | 3.2 / — |
| HEVC, `RealTime` | 145.9 | 100.4 | |
| HEVC, speed and real time together | 269.6 | 100.8 | 3.2 / 55.3 |
| HEVC, the same frame in every picture | 197.7 | 52.3 | |
| H.264, production settings / speed / 2 sessions | 209.4 / 209.5 / 190.5 | 56.7 / 56.7 / 52.3 | |
| HEVC and H.264 at the same time | 94.5 + 94.7 | | |
| ProRes 422 Proxy / LT / 422 / HQ, 1 or 2 sessions | | **430** (every profile) | 78 / 133 / 161 / 202 (math) |
| ProRes 4444, 1 / 2 sessions | 396.9 | 283 / 301 | 228 (math) |
| ProRes 422 HQ, writing the file | | 430.0 | |
| HEVC and ProRes 422 HQ at the same time | 198.0 + 470.1 | 52.3 + 431.4 | |
| HEVC speed+RT and ProRes 422 HQ at the same time | | 101.3 + 429.7 | |

- Content does not change VideoToolbox's rate. `illus`, `math-engine`, `3d` and `fs-distinct` all ran within 0.5% of
  `math-manim`'s rate.
- ProRes at 1080p ran slower than at 4K (403.5 fps, at 1.7 ms of process CPU a frame against 0.34 ms at 4K). It looks
  like a per-frame CPU cost in the harness's 1080p path rather than the engine. It is not resolved, and 1080p ProRes
  matters little for a 4K master.
- Process CPU is 0.32–0.47 ms a frame for VideoToolbox, plus 0.5–1.0 ms in its encoder service.

**Software encoders on the mini's 10 cores, timed, retimed 15:04–15:10Z with colour-tagged input.** One
`tools/measure` inside `tools/gate hold mac --timed`, start load below 3. The load each row records rises to 11–20
from the encoders themselves. Each row runs at least 2 s.

| Encoder | math 1080p | illus 1080p | 3d 1080p | math 4K | illus 4K | 3d 4K |
|---|---|---|---|---|---|---|
| x264 veryfast, CRF 20 | 734.6 | 371.4 | 472.7 | 176.4 | 90.9 | 126.0 |
| x265 veryfast, CRF 22 | 179.3 | 109.5 | 153.2 | 48.1 | 30.1 | 42.4 |
| x265 medium, CRF 22 | 132.0 | 70.3 | 104.0 | 27.8 | 14.2 | 20.4 |
| SVT-AV1 preset 10, CRF 32 | 544.5 | 285.8 | 448.5 | 144.7 | 69.6 | 104.6 |
| SVT-AV1 preset 8, CRF 32 | 326.7 | 147.1 | 253.7 | 94.7 | 43.6 | 72.8 |

The first timed pass (13:46Z) fed untagged input, so ffmpeg inserted a colour conversion before each encoder. Its
rates agree with these within ±10%, so that conversion did not bound the software encoders on either machine.

Beside VideoToolbox, SVT-AV1 preset 10 at 1080p ran at 534.6 fps (544.5 alone). VideoToolbox HEVC with speed and real
time ran at 274.3 fps with it and 269.0 without (retime; the first pass gave 527.7, 274.7 and 270.1).

### 2.2 L4, timed, 13:45–14:06Z on 2026-12-11

NVENC settings:
- constant QP 22 (AV1 96), I and P frames only, no look-ahead, chunks of 120, GOP = chunk;
- 12 loops of 480 frames at 1080p and 240 at 4K (3 or 4 loops for P7 and the ultra-high-quality tuning);
- source `math-manim`.

| Configuration | 1080p fps | 4K fps | NVENC use |
|---|---|---|---|
| HEVC P1, 1 session (split auto) | 1,004.0 | **501.6** | 50% / 99% |
| HEVC P1, 2 sessions | **1,964.6** | 497.1 | 99% |
| HEVC P1, 1 session, split forced to 2 / split off | 1,732.4 / — | — / 259.1 | |
| HEVC P1, 2 sessions, split off | | 506.9 | 100% |
| HEVC P1, 1 reference picture (what skip insertion needs) | 1,963.6 (2 sessions) | 501.6 | |
| HEVC P1, the same frame in every picture | 1,006.6 | 508.7 | |
| HEVC P4, 1 session (split auto) | | 112.7 | 50% |
| HEVC P4, 2 sessions | 828.7 | 223.7 (split off) | 100% |
| HEVC P7, 2 sessions | 295.5 | 75.9 | 100% |
| HEVC ultra-high quality, P4, 2 sessions (its own B-frames and look-ahead) | 385.7 | 104.9 | 86–88% |
| AV1 P1, 2 sessions / 1 session at 4K | 1,950.6 | 502.5 | |
| AV1 P4, 2 sessions | 1,160.5 | 298.3 ¹ | |
| AV1 P7, 2 sessions | 647.4 | 164.5 | |
| H.264 P1, 2 sessions | 1,817.5 | 466.9 | |

¹ This 4K AV1 P4 run printed its rate and then crashed in the driver at teardown, so it has no JSON line. The rate is
from the run's log.

- Content does not change NVENC's rate either: the same frame in every picture ran within 1.5% of moving content.
- The timed rows that named another clip failed to open their source (a literal `~` in a matrix row) and did not run.
  The untimed quality encodes of every clip ran at the same rates as `math-manim`, within run-to-run noise.

**Software encoders on the L4's 28 vCPUs, timed, retimed 14:57–15:00Z with colour-tagged input** (one `tools/measure`,
same uptime token, start load 0.15; the load each row records rises to about 9 from the encoders themselves).

| Encoder | math 1080p | illus 1080p | 3d 1080p | math 4K | illus 4K | 3d 4K |
|---|---|---|---|---|---|---|
| x264 veryfast, CRF 20 | 789.3 | 420.9 | 560.2 | 165.0 | 94.6 | 113.6 |
| x265 veryfast, CRF 22 | 293.2 | 171.2 | 247.5 | 87.3 | 53.9 | 68.9 |
| x265 medium, CRF 22 | 195.6 | 106.6 | 159.4 | 50.4 | 31.0 | 41.3 |
| SVT-AV1 preset 10, CRF 32 | 735.5 | 445.1 | 588.6 | 153.2 | 72.2 | 85.5 |
| SVT-AV1 preset 8, CRF 32 | 440.6 | 280.2 | 375.7 | 93.4 | 54.2 | 65.0 |

Provenance: the last row (SVT-AV1 preset 8, `3d` 4K) ended and `host.sh` logged `done` at 15:00:19Z, and the hold
was released at 15:00:23Z. Every row therefore ended before the next lane's work started on the L4 at 15:00:36Z.

Against the first timed pass, which had the extra colour conversion, the L4's rates moved by 0–15% (x264 veryfast
on maths at 4K: 143.6 → 165.0 fps; SVT-AV1 preset 10: 154.7 → 153.2). The untimed check on palladion-cpu overstated
the conversion's cost, because it ran beside the quality sweep.

On the L4, 2D rendering is bound by the CPU's strip builder (G4 A2). So these cores are free only for 3D scenes, which
are GPU-bound, or once spike A moves 2D's coverage to the GPU.

## 3. Quality at master settings (the curve the owner chooses from)

Objective quality against the encoder's own input (production's 4:2:0 conversion of the rendered frame):
- VMAF mean (`vmaf_4k_v0.6.1` at 4K, `vmaf_v0.6.1` at 1080p);
- PSNR-Y mean, with the worst frame in brackets (libvmaf caps PSNR at 60 dB for 8-bit);
- bitrate in Mb/s at 60 fps.

The encodes are untimed and were made on the hardware the rates come from. Cells read
`VMAF / PSNR-Y (worst frame) / Mb/s`.

Reading the tables:
- The maths clips barely separate the settings. Thin white lines and text on a flat background cost 0.2–4 Mb/s at 4K;
  the 4K VMAF model saturates at 99.8–100, and PSNR-Y sits at 55–60 dB for every setting. So any setting below is
  transparent for maths at 4K. The illustrated and 3D clips are what separate the presets.
- VMAF's 1080p model, applied to synthetic graphics, tops out near 96–97 rather than 100. Compare across rows, not
  against a fixed threshold.
- The 4:2:0 conversion is common to every row and is not counted. A 4:4:4 master (ProRes 4444) would avoid the chroma
  loss on thin coloured lines. YouTube re-encodes to 4:2:0 anyway (its upload guidance asks for 4:2:0), so a 4:4:4
  master serves only the archive.
- YouTube's own guidance for an upload of 4K at 48–60 fps is 53–68 Mb/s in H.264 (support.google.com/youtube/answer/1722171,
  read 2026-12-11).
- The last 4K maths clip of the L4 sweep (`math-engine-2160p`) was dropped when the host's time ran out. The
  dispatcher accepted dropping it; the other maths clip at 4K stands in for it.

### 3.1 NVENC on the L4 (4K)

| encoder | math-manim-2160p | illus-2160p | 3d-2160p |
|---|---|---|---|
| av1-p1-qp128 | 99.6 / 54.6 (52.5) / 0.7 | 95.9 / 43.0 (42.2) / 8.9 | 99.4 / 52.4 (50.2) / 1.5 |
| av1-p1-qp64 | 100.0 / 60.0 (60.0) / 1.8 | 99.5 / 48.6 (47.8) / 36.1 | 100.0 / 58.2 (56.4) / 2.6 |
| av1-p1-qp96 | 100.0 / 58.5 (56.8) / 1.2 | 98.6 / 46.3 (45.4) / 20.8 | 100.0 / 56.1 (54.0) / 2.0 |
| av1-p4-qp128 | 100.0 / 56.8 (53.8) / 0.5 | 97.0 / 44.2 (42.9) / 7.8 | 99.6 / 53.6 (51.4) / 1.3 |
| av1-p4-qp64 | 100.0 / 60.0 (60.0) / 1.4 | 99.8 / 49.3 (48.5) / 28.2 | 100.0 / 58.8 (57.3) / 2.3 |
| av1-p4-qp96 | 100.0 / 60.0 (58.7) / 0.9 | 99.0 / 47.3 (46.3) / 16.3 | 100.0 / 57.0 (54.9) / 1.7 |
| av1-p7-qp128 | 100.0 / 57.0 (54.1) / 0.4 | 97.1 / 44.4 (43.1) / 7.5 | 99.6 / 53.7 (51.5) / 1.3 |
| av1-p7-qp64 | 100.0 / 60.0 (60.0) / 1.3 | 99.8 / 49.5 (48.6) / 27.3 | 100.0 / 59.0 (57.6) / 2.3 |
| av1-p7-qp96 | 100.0 / 60.0 (58.9) / 0.8 | 99.0 / 47.4 (46.4) / 15.8 | 100.0 / 57.2 (55.2) / 1.7 |
| h264-p1-qp18 | 100.0 / 60.0 (60.0) / 4.4 | 100.0 / 50.8 (50.4) / 73.4 | 100.0 / 58.8 (56.5) / 5.4 |
| h264-p1-qp22 | 100.0 / 60.0 (59.3) / 2.7 | 99.7 / 48.3 (48.1) / 42.4 | 100.0 / 57.2 (54.5) / 3.7 |
| h264-p1-qp26 | 99.9 / 57.6 (56.0) / 1.6 | 98.2 / 45.8 (45.6) / 23.6 | 99.9 / 54.1 (51.5) / 2.6 |
| hevc-p1-qp18 | 100.0 / 60.0 (60.0) / 3.8 | 100.0 / 51.3 (50.9) / 70.9 | 100.0 / 60.0 (60.0) / 4.8 |
| hevc-p1-qp22 | 100.0 / 60.0 (59.7) / 2.5 | 99.5 / 49.3 (48.4) / 41.2 | 100.0 / 58.8 (57.5) / 3.4 |
| hevc-p1-qp26 | 99.8 / 59.3 (56.5) / 1.5 | 98.3 / 47.0 (45.8) / 22.8 | 99.9 / 56.4 (54.5) / 2.4 |
| hevc-p1-qp30 | 99.2 / 56.2 (53.2) / 0.9 | 96.3 / 44.4 (43.2) / 12.3 | 99.5 / 53.2 (51.2) / 1.7 |
| hevc-p1-ref1-qp22 | 100.0 / 60.0 (59.7) / 2.5 | 99.5 / 49.3 (48.4) / 41.2 | 100.0 / 58.8 (57.5) / 3.4 |
| hevc-p1-s1split2-qp22 | 100.0 / 60.0 (59.7) / 2.5 | 99.5 / 49.3 (48.4) / 41.2 | 100.0 / 58.8 (57.5) / 3.4 |
| hevc-p4-qp18 | 100.0 / 60.0 (60.0) / 2.7 | 100.0 / 51.5 (51.0) / 64.8 | 100.0 / 60.0 (60.0) / 4.5 |
| hevc-p4-qp22 | 100.0 / 60.0 (59.8) / 1.6 | 99.6 / 49.4 (48.5) / 37.3 | 100.0 / 58.8 (57.5) / 3.2 |
| hevc-p4-qp26 | 99.7 / 59.5 (56.6) / 1.0 | 98.4 / 47.2 (46.0) / 20.8 | 99.9 / 56.5 (54.6) / 2.3 |
| hevc-p4-qp30 | 99.2 / 56.3 (53.4) / 0.7 | 96.4 / 44.6 (43.4) / 11.3 | 99.5 / 53.3 (51.3) / 1.7 |
| hevc-p4-vbrcq20 | 100.0 / 60.0 (56.1) / 4.2 | 99.3 / 48.9 (44.0) / 34.0 | 100.0 / 60.0 (59.4) / 6.1 |
| hevc-p4-vbrcq26 | 100.0 / 60.0 (56.1) / 2.0 | 99.3 / 48.9 (44.0) / 33.9 | 100.0 / 59.5 (58.6) / 3.7 |
| hevc-p7-qp18 | 100.0 / 60.0 (60.0) / 2.7 | 100.0 / 51.6 (51.3) / 58.8 | 100.0 / 60.0 (60.0) / 4.4 |
| hevc-p7-qp22 | 100.0 / 60.0 (60.0) / 1.6 | 99.6 / 49.6 (49.2) / 33.5 | 100.0 / 58.9 (57.5) / 3.1 |
| hevc-p7-qp26 | 100.0 / 60.0 (60.0) / 0.9 | 98.6 / 47.4 (46.9) / 18.6 | 100.0 / 56.6 (54.7) / 2.2 |
| hevc-p7-qp30 | 99.5 / 57.3 (56.4) / 0.6 | 96.6 / 44.9 (44.3) / 10.3 | 99.7 / 53.6 (51.5) / 1.6 |
| hevc-uhq-p4-qp22 | 100.0 / 60.0 (59.9) / 1.3 | 99.9 / 50.3 (48.7) / 35.7 | 100.0 / 59.7 (58.7) / 3.2 |

### 3.2 NVENC on the L4 (1080p)

| encoder | math-manim-1080p | illus-1080p | 3d-1080p | math-engine-1080p |
|---|---|---|---|---|
| av1-p1-qp64 | 96.9 / 58.9 (57.2) / 0.8 | 96.8 / 46.5 (45.7) / 17.2 | 97.2 / 55.3 (53.2) / 1.1 | 96.8 / 58.4 (56.4) / 0.5 |
| av1-p1-qp96 | 96.5 / 55.6 (53.5) / 0.6 | 95.4 / 44.1 (43.2) / 9.8 | 96.6 / 52.6 (50.1) / 0.9 | 96.3 / 55.6 (53.3) / 0.3 |
| av1-p7-qp64 | 97.3 / 60.0 (58.9) / 0.6 | 97.2 / 47.2 (46.4) / 13.1 | 97.3 / 56.4 (54.8) / 1.0 | 97.1 / 59.2 (57.9) / 0.4 |
| av1-p7-qp96 | 97.1 / 57.1 (54.9) / 0.4 | 95.9 / 44.9 (44.0) / 7.5 | 96.8 / 53.9 (51.6) / 0.7 | 96.7 / 57.0 (55.0) / 0.3 |
| h264-p1-qp18 | 97.1 / 60.0 (60.0) / 1.9 | 98.3 / 48.8 (48.6) / 33.8 | 97.4 / 57.7 (54.4) / 2.2 | 97.3 / 59.2 (57.5) / 0.8 |
| h264-p1-qp22 | 96.6 / 57.6 (57.2) / 1.2 | 97.3 / 46.2 (46.1) / 19.6 | 97.2 / 54.6 (52.3) / 1.5 | 96.7 / 56.8 (54.8) / 0.5 |
| hevc-p1-qp18 | 96.9 / 60.0 (60.0) / 1.6 | 97.9 / 49.3 (49.1) / 32.7 | 97.3 / 58.5 (56.5) / 2.0 | 97.0 / 60.0 (60.0) / 0.8 |
| hevc-p1-qp22 | 96.4 / 59.1 (57.3) / 1.0 | 96.9 / 47.0 (46.3) / 18.9 | 97.0 / 56.0 (53.5) / 1.4 | 96.6 / 59.0 (57.4) / 0.5 |
| hevc-p1-qp26 | 95.7 / 56.0 (53.9) / 0.6 | 95.2 / 44.5 (43.5) / 10.4 | 96.4 / 53.1 (50.2) / 1.0 | 96.0 / 56.1 (54.2) / 0.4 |
| hevc-p4-qp22 | 96.4 / 59.3 (57.5) / 1.0 | 97.0 / 47.1 (46.4) / 17.2 | 97.0 / 56.0 (53.6) / 1.3 | 96.7 / 59.1 (57.6) / 0.5 |
| hevc-p7-qp18 | 97.1 / 60.0 (60.0) / 1.3 | 98.0 / 49.6 (49.3) / 27.6 | 97.3 / 59.0 (57.8) / 1.7 | 97.1 / 60.0 (60.0) / 0.6 |
| hevc-p7-qp22 | 96.7 / 60.0 (60.0) / 0.8 | 97.1 / 47.3 (47.0) / 15.7 | 97.1 / 56.5 (55.0) / 1.2 | 96.8 / 59.4 (58.1) / 0.4 |
| hevc-p7-qp26 | 96.2 / 57.4 (57.0) / 0.5 | 95.5 / 44.9 (44.5) / 8.7 | 96.7 / 53.8 (52.1) / 0.8 | 96.2 / 56.8 (54.9) / 0.3 |
| hevc-uhq-p4-qp22 | 96.6 / 59.7 (57.9) / 0.7 | 97.7 / 48.1 (46.5) / 16.4 | 97.0 / 57.4 (55.8) / 1.3 | 96.9 / 59.6 (57.9) / 0.4 |

Reading 3.1 and 3.2:
- **At equal QP, the slower NVENC presets change bitrate, not quality.** On `illus` 4K at QP 22, P1, P4 and P7 give
  VMAF 99.5–99.6 and PSNR-Y 49.3–49.6 dB, at 41.2, 37.3 and 33.5 Mb/s. So P7 saves 19% of the bytes for 6.6× the time.
  The ultra-high-quality tuning adds 1 dB at 35.7 Mb/s.
- **One reference picture** (what repeat insertion needs) and **forced split-frame** give streams identical in quality
  and size to P1's defaults on these clips. At P1, NVENC already used one reference picture.
- **AV1 at P1 halves HEVC's bitrate** for about 3 dB less PSNR (`illus` 4K: QP 96 is 46.3 dB at 20.8 Mb/s; HEVC QP 22
  is 49.3 dB at 41.2 Mb/s). At the same PSNR, AV1 QP 64 (48.6 dB) takes 36.1 Mb/s, close to HEVC's. On these clips
  NVENC's AV1 does not buy bytes at equal quality.
- **Maths at 4K is transparent at every point tested** (VMAF 99.2–100, PSNR-Y 54–60 dB), at 0.3–4.4 Mb/s.

### 3.3 VideoToolbox on the mini

Cells are `PSNR-Y mean (worst frame) / Mb/s`, from the harness's own verify. It computes PSNR without libvmaf's 60 dB cap, so
these values run above section 3.1's on maths. `speedrt` = `PrioritizeEncodingSpeedOverQuality` and `RealTime` both on.
`qN` is VideoToolbox's `Quality`; production uses 0.8. ProRes takes no quality setting (its profile is the setting).

| VideoToolbox, 2160p | math-manim-2160p | illus-2160p | 3d-2160p | math-engine-2160p |
|---|---|---|---|---|
| h264-default-q0.65 | 57.7 (56.4) / 1.5 | 46.3 (46.0) / 27.1 | 54.6 (52.1) / 2.8 | 54.4 (53.8) / 0.5 |
| h264-default-q0.8 | 63.9 (62.7) / 4.2 | 50.6 (50.6) / 76.8 | 60.0 (56.3) / 6.1 | 56.2 (55.5) / 0.8 |
| hevc-default-q0.5 | 52.5 (51.3) / 0.5 | 40.9 (40.8) / 4.7 | 48.4 (46.0) / 1.3 | 52.4 (50.2) / 0.4 |
| hevc-default-q0.65 | 58.4 (57.6) / 1.4 | 45.5 (45.4) / 16.2 | 54.4 (51.9) / 2.1 | 58.5 (56.2) / 0.6 |
| hevc-default-q0.8 | 64.2 (63.8) / 3.7 | 50.0 (50.0) / 63.5 | 60.5 (58.1) / 4.5 | 65.5 (62.9) / 0.9 |
| hevc-default-q0.9 | 71.4 (71.2) / 8.1 | 54.8 (54.6) / 199.6 | 66.8 (64.3) / 10.6 | 73.8 (71.0) / 1.5 |
| hevc-speedrt-q0.5 | 50.6 (48.8) / 0.5 | 40.4 (40.3) / 4.5 | 46.6 (44.1) / 1.3 | 50.5 (48.3) / 0.5 |
| hevc-speedrt-q0.65 | 55.1 (53.0) / 1.1 | 44.4 (44.3) / 14.1 | 51.8 (49.4) / 2.2 | 56.0 (53.6) / 0.6 |
| hevc-speedrt-q0.8 | 58.9 (57.9) / 3.2 | 48.1 (48.1) / 55.3 | 57.0 (54.7) / 4.7 | 61.4 (58.7) / 0.9 |
| hevc-speedrt-q0.9 | 64.8 (64.2) / 8.5 | 52.4 (52.4) / 174.6 | 62.9 (60.8) / 11.3 | 68.1 (65.5) / 1.6 |
| prores422 | 72.5 (72.1) / 161.0 | 54.4 (54.4) / 1198.5 | 68.3 (65.5) / 199.8 | 76.3 (75.5) / 76.3 |
| prores422hq | 81.4 (80.9) / 201.8 | 57.5 (57.5) / 1838.2 | 75.5 (72.3) / 343.9 | 85.7 (84.7) / 88.9 |
| prores422lt | 67.3 (67.0) / 132.8 | 51.1 (51.0) / 755.9 | 65.1 (62.6) / 140.6 | 71.7 (70.5) / 68.6 |
| prores422proxy | 46.7 (46.3) / 78.2 | 42.2 (42.1) / 350.8 | 47.4 (44.8) / 75.4 | 51.8 (48.1) / 52.7 |
| prores4444 | 78.7 (78.4) / 228.4 | 58.7 (58.7) / 2723.1 | 71.8 (69.0) / 400.0 | 82.6 (81.8) / 99.8 |

| VideoToolbox, 1080p | math-manim-1080p | illus-1080p | 3d-1080p | math-engine-1080p |
|---|---|---|---|---|
| h264-default-q0.65 | 54.7 (54.2) / 0.7 | 43.8 (43.7) / 11.9 | 52.0 (49.9) / 1.1 | 54.0 (52.3) / 0.4 |
| h264-default-q0.8 | 61.0 (60.7) / 1.8 | 48.6 (48.5) / 34.8 | 58.1 (55.0) / 2.5 | 58.9 (57.5) / 0.8 |
| hevc-default-q0.5 | 48.5 (48.2) / 0.3 | 38.2 (38.0) / 2.1 | 45.7 (43.0) / 0.5 | 48.3 (46.6) / 0.2 |
| hevc-default-q0.65 | 54.7 (53.9) / 0.6 | 42.9 (42.8) / 7.7 | 51.6 (49.1) / 0.9 | 54.6 (52.6) / 0.4 |
| hevc-default-q0.8 | 60.9 (60.2) / 1.8 | 48.0 (47.9) / 30.4 | 57.4 (55.4) / 2.0 | 60.9 (58.5) / 0.7 |
| hevc-default-q0.9 | 68.2 (67.9) / 3.8 | 53.2 (53.1) / 88.7 | 63.2 (61.7) / 5.0 | 68.7 (66.0) / 1.7 |
| hevc-speedrt-q0.5 | 46.8 (45.8) / 0.3 | 37.6 (37.5) / 2.1 | 43.1 (40.8) / 0.6 | 46.5 (44.5) / 0.3 |
| hevc-speedrt-q0.65 | 51.7 (50.4) / 0.6 | 41.7 (41.6) / 6.8 | 48.3 (46.2) / 1.0 | 51.7 (49.6) / 0.5 |
| hevc-speedrt-q0.8 | 55.9 (55.4) / 1.4 | 45.7 (45.7) / 26.1 | 53.0 (51.5) / 2.1 | 56.6 (54.3) / 0.8 |
| hevc-speedrt-q0.9 | 62.0 (61.7) / 3.4 | 50.4 (50.3) / 76.6 | 59.0 (57.5) / 5.4 | 63.3 (60.6) / 1.7 |
| prores422 | 70.4 (69.8) / 62.0 | 49.9 (49.9) / 287.0 | 63.3 (62.2) / 111.6 | 71.4 (68.6) / 47.3 |
| prores422hq | 79.2 (78.3) / 78.9 | 54.0 (54.0) / 460.8 | 70.5 (69.5) / 188.8 | 79.9 (77.0) / 60.9 |
| prores422lt | 64.9 (64.4) / 50.3 | 45.8 (45.7) / 198.3 | 60.0 (59.0) / 76.1 | 66.0 (63.3) / 38.7 |
| prores422proxy | 43.4 (43.2) / 26.5 | 38.2 (38.2) / 89.4 | 40.5 (38.9) / 34.4 | 44.7 (41.4) / 22.1 |
| prores4444 | 75.8 (75.2) / 90.0 | 55.5 (55.4) / 678.9 | 67.3 (66.4) / 217.1 | 75.9 (73.8) / 67.0 |

Reading 3.3:
- **Production's `Quality` 0.8 is a high point.**
  - On `illus` 4K it gives 50.0 dB at 63.5 Mb/s; NVENC P1 QP 18 gives 51.3 dB at 70.9 Mb/s.
  - On maths it gives 64 dB at 3.7 Mb/s.
  - 0.65 is the knee: `illus` 4K drops to 45.5 dB at 16.2 Mb/s, while maths stays at 58 dB.
- **Speed priority with real time costs about 1–2 dB** at equal `Quality` and about 10–15% fewer bytes; at equal
  bitrate the loss is about 1.2 dB on `illus` 4K. On maths, 0.8 with speed priority is still 59 dB.
- **ProRes:**
  - 422 HQ is near-lossless on maths (81 dB) and costs 202 Mb/s there.
  - On `illus` 4K it costs 1,838 Mb/s, an hour of which is about 830 GB, and gives 57.5 dB.
  - 422 Proxy is below HEVC's `Quality` 0.8 on every clip.
  - So ProRes 422 HQ is a mezzanine for maths-heavy masters, not a practical general master.

### 3.4 Software encoders

Encoded untimed on palladion-cpu with the spike's Linux tool set: x264 stable, x265 4.2, SVT-AV1 4.3.0. Each uses a
closed GOP of 120 frames with scene-cut key frames off. Cells are `VMAF / PSNR-Y mean (worst frame) / Mb/s`;
`qN` is the CRF.

| encoder | math-manim-2160p | illus-2160p | 3d-2160p | math-manim-1080p | illus-1080p | 3d-1080p |
|---|---|---|---|---|---|---|
| svtav1-p10 q25 | 100.0 / 59.3 (57.1) / 0.7 | 98.4 / 46.0 (43.6) / 14.9 | 99.0 / 52.9 (51.0) / 1.8 | 96.7 / 53.3 (50.5) / 0.3 | 94.3 / 42.1 (38.9) / 7.1 | 94.3 / 48.5 (46.2) / 0.8 |
| svtav1-p10 q32 | 100.0 / 58.7 (55.9) / 0.4 | 97.4 / 44.8 (42.2) / 8.4 | 98.7 / 52.2 (50.5) / 1.1 | 96.6 / 53.2 (49.4) / 0.2 | 93.0 / 41.2 (37.9) / 4.0 | 93.9 / 48.2 (46.0) / 0.5 |
| svtav1-p10 q40 | 100.0 / 57.6 (54.8) / 0.3 | 96.3 / 43.7 (41.4) / 4.6 | 98.3 / 51.4 (49.6) / 0.7 | 96.4 / 52.5 (48.8) / 0.2 | 91.2 / 40.1 (36.8) / 2.3 | 93.4 / 47.6 (45.5) / 0.3 |
| svtav1-p6 q25 | 100.0 / 59.9 (58.5) / 0.4 | 99.7 / 47.5 (45.8) / 12.2 | 99.5 / 54.9 (52.0) / 1.6 | 97.5 / 58.3 (54.5) / 0.2 | 97.3 / 45.1 (43.3) / 5.6 | 96.2 / 52.8 (48.9) / 0.8 |
| svtav1-p6 q32 | 100.0 / 59.7 (56.5) / 0.3 | 99.2 / 46.4 (44.7) / 7.0 | 99.4 / 54.3 (51.7) / 1.0 | 97.5 / 56.9 (53.5) / 0.1 | 96.6 / 43.8 (41.9) / 3.1 | 95.9 / 51.8 (48.3) / 0.5 |
| svtav1-p6 q40 | 100.0 / 58.8 (55.1) / 0.2 | 98.6 / 45.2 (43.4) / 4.1 | 99.2 / 53.5 (51.4) / 0.7 | 97.4 / 55.4 (52.1) / 0.1 | 95.5 / 42.5 (40.4) / 1.8 | 95.5 / 50.9 (47.9) / 0.3 |
| svtav1-p8 q25 | 100.0 / 59.8 (57.1) / 0.6 | 99.1 / 46.9 (44.5) / 14.9 | 99.4 / 54.1 (51.6) / 1.9 | 97.3 / 57.8 (54.9) / 0.3 | 96.5 / 44.6 (42.3) / 6.8 | 95.9 / 51.7 (48.6) / 0.9 |
| svtav1-p8 q32 | 100.0 / 59.6 (56.3) / 0.4 | 98.6 / 45.9 (43.5) / 9.1 | 99.2 / 53.4 (51.0) / 1.2 | 97.2 / 57.2 (53.9) / 0.2 | 95.8 / 43.5 (41.2) / 3.9 | 95.6 / 51.0 (48.0) / 0.6 |
| svtav1-p8 q40 | 100.0 / 58.9 (55.9) / 0.3 | 97.8 / 44.8 (42.2) / 5.5 | 99.0 / 52.6 (50.5) / 0.8 | 97.1 / 56.2 (53.0) / 0.1 | 94.7 / 42.3 (39.8) / 2.3 | 95.3 / 50.3 (47.6) / 0.4 |
| x264-medium q16 | 100.0 / 59.6 (57.4) / 1.1 | 99.4 / 48.2 (46.2) / 30.0 | 100.0 / 57.4 (54.5) / 4.9 | 96.8 / 57.3 (55.1) / 0.4 | 96.8 / 45.8 (43.4) / 11.8 | 97.0 / 55.2 (52.9) / 1.7 |
| x264-medium q20 | 100.0 / 57.8 (55.6) / 0.7 | 98.3 / 46.0 (44.0) / 17.4 | 99.9 / 54.6 (52.1) / 3.4 | 96.4 / 54.7 (51.9) / 0.3 | 95.3 / 43.5 (41.1) / 6.7 | 96.3 / 52.3 (49.9) / 1.1 |
| x264-medium q24 | 99.7 / 55.0 (52.9) / 0.5 | 96.4 / 43.7 (41.9) / 10.6 | 99.0 / 51.8 (49.3) / 2.3 | 96.0 / 52.0 (50.0) / 0.2 | 92.8 / 41.1 (39.0) / 3.9 | 95.3 / 49.4 (47.0) / 0.8 |
| x264-veryfast q16 | 99.9 / 57.3 (55.1) / 0.8 | 98.4 / 46.5 (45.1) / 25.0 | 99.8 / 55.2 (52.5) / 4.5 | 96.2 / 54.8 (52.9) / 0.3 | 95.3 / 44.0 (42.4) / 9.4 | 96.3 / 52.9 (50.2) / 1.5 |
| x264-veryfast q20 | 99.4 / 54.4 (52.4) / 0.5 | 96.1 / 43.8 (42.6) / 13.2 | 99.0 / 51.8 (49.0) / 2.7 | 95.5 / 51.6 (50.0) / 0.2 | 92.0 / 41.3 (39.9) / 4.9 | 95.2 / 49.5 (46.6) / 0.9 |
| x264-veryfast q24 | 98.5 / 51.1 (49.2) / 0.4 | 92.2 / 41.0 (40.0) / 7.7 | 97.1 / 48.6 (45.5) / 1.7 | 93.8 / 48.8 (46.7) / 0.1 | 86.0 / 38.5 (37.3) / 2.8 | 92.7 / 46.2 (43.0) / 0.6 |
| x265-fast q18 | 100.0 / 60.0 (60.0) / 0.9 | 98.8 / 47.4 (46.5) / 17.1 | 100.0 / 57.0 (55.1) / 2.5 | 97.0 / 59.4 (57.4) / 0.4 | 95.8 / 44.7 (43.6) / 7.4 | 96.6 / 54.0 (52.1) / 1.1 |
| x265-fast q22 | 100.0 / 59.9 (58.9) / 0.6 | 97.6 / 45.5 (44.6) / 9.1 | 99.8 / 54.9 (53.3) / 1.7 | 96.7 / 57.4 (55.5) / 0.3 | 94.1 / 42.7 (41.6) / 3.9 | 96.1 / 51.9 (49.9) / 0.7 |
| x265-fast q26 | 100.0 / 58.3 (56.4) / 0.4 | 95.9 / 43.6 (42.7) / 5.0 | 99.2 / 52.8 (50.6) / 1.2 | 96.2 / 54.9 (53.3) / 0.2 | 91.4 / 40.8 (39.6) / 2.1 | 95.3 / 49.8 (47.4) / 0.5 |
| x265-medium q18 | 100.0 / 60.0 (59.9) / 1.0 | 98.7 / 47.2 (46.0) / 15.2 | 99.7 / 55.3 (53.3) / 2.2 | 96.9 / 59.0 (55.9) / 0.4 | 96.1 / 45.1 (43.0) / 7.8 | 96.1 / 52.3 (49.9) / 0.9 |
| x265-medium q22 | 100.0 / 59.3 (57.5) / 0.6 | 97.3 / 45.1 (44.0) / 8.2 | 98.9 / 52.9 (50.9) / 1.4 | 96.6 / 56.9 (53.7) / 0.3 | 94.2 / 42.8 (40.8) / 4.1 | 95.1 / 50.1 (47.8) / 0.6 |
| x265-medium q26 | 100.0 / 57.2 (54.9) / 0.4 | 95.2 / 43.0 (41.8) / 4.4 | 98.0 / 50.7 (48.7) / 1.0 | 96.0 / 54.5 (51.9) / 0.2 | 91.1 / 40.6 (38.7) / 2.1 | 93.9 / 47.9 (45.7) / 0.4 |
| x265-veryfast q18 | 100.0 / 60.0 (59.6) / 0.9 | 98.4 / 46.6 (45.7) / 16.4 | 99.6 / 55.1 (53.0) / 2.3 | 96.9 / 58.6 (55.9) / 0.4 | 95.3 / 44.0 (42.8) / 7.4 | 96.0 / 52.1 (49.9) / 1.0 |
| x265-veryfast q22 | 100.0 / 58.9 (57.2) / 0.6 | 96.8 / 44.5 (43.6) / 8.5 | 98.9 / 52.6 (50.9) / 1.5 | 96.5 / 56.2 (53.8) / 0.3 | 93.0 / 41.8 (40.7) / 3.8 | 94.9 / 49.8 (47.8) / 0.6 |
| x265-veryfast q26 | 99.9 / 56.4 (54.6) / 0.4 | 94.5 / 42.4 (41.3) / 4.4 | 97.7 / 50.3 (48.4) / 1.0 | 95.9 / 53.5 (51.9) / 0.2 | 89.5 / 39.7 (38.5) / 2.0 | 93.5 / 47.6 (45.3) / 0.4 |

Reading 3.4:
- **At equal quality the software encoders save bytes, not time.**
  - On `illus` 4K, x265 medium at CRF 18 gives 47.2 dB at 15.2 Mb/s. NVENC HEVC P1 needs about 23 Mb/s for the same
    PSNR (QP 26: 47.0 dB at 22.8 Mb/s). VideoToolbox needs more still.
  - SVT-AV1 preset 6 at CRF 25 gives 47.5 dB at 12.2 Mb/s.
  - The cost is rate: x265 medium encodes 14–33 fps at 4K, against NVENC's 502.
- **SVT-AV1 preset 10**, the only software setting that approaches hardware rates (70–153 fps at 4K across both
  machines, timed), gives 46.0 dB at 14.9 Mb/s on `illus` 4K. That is about 3 dB below NVENC P1 at QP 22, at a third of the
  bytes.
- **On maths every encoder is transparent at 4K**, at 0.2–1.1 Mb/s.

## 4. Every route to more throughput on one machine

| Route | mini | L4 |
|---|---|---|
| **Several sessions at once**, chunks joined by stream copy | **No gain.** One video engine: 2 sessions 191.6 / 51.4 fps against 197.7 / 52.3; HEVC and H.264 together share it. `RecommendedParallelizationLimit` is 1. | **×1.96 at 1080p** (P1: 1,965 against 1,004). **×1.98 at 4K for P4** (224 against 113). **None at 4K P1**, where one session already uses both engines. Two sessions saturate the two engines; four add nothing (S3: 1,621 at N = 4). |
| **Split-frame encoding** | Not offered by VideoToolbox. | Automatic at 4K at P1, where it doubles one session (259 off, 502 auto). Not automatic at P4 (113). At 1080p forcing it gives 1,732, below two sessions' 1,965. Quality: see section 3 (`hevc-p1-s1split2`). Use chunks on two sessions instead; keep splitting for a single 4K session at P1. |
| **Intra-only or mezzanine codec** | **ProRes 422 on the ProRes engine: 430 fps at 4K, every profile**, at the same time as HEVC. It works as a master (YouTube lists ProRes as a supported upload format) or as an intermediate. Its cost is bytes: 78–202 Mb/s on maths and more on illustration (section 3). An hour of 4K60 in 422 HQ is about 90 GB on maths. | No hardware intra codec. NVENC's lossless mode works for HEVC and H.264 (AV1 refuses it). Its rate is in S3's range and was not retimed here. |
| **Software encoders on free cores** | **Real.** SVT-AV1 preset 10 runs 70–145 fps at 4K, above VideoToolbox HEVC's 52, and does not slow VideoToolbox. Against speed priority's 102 it is faster on maths (145) and 3D (105) and slower on illustration (70), at about 2 dB lower PSNR and a quarter of the bytes. Its stream is AV1 and cannot join HEVC chunks by stream copy, so it is a separate master codec, not a second engine for the same file. x265 veryfast runs 30–48 fps at 4K. HEVC chunks from x265 and from VideoToolbox would join only as separate coded video sequences, each with its own parameter sets; that join was not tested. | Free only where 2D's CPU strip building leaves cores. With the full 28 vCPUs: x264 veryfast 95–165 and SVT-AV1 preset 10 72–153 fps at 4K, below one NVENC P1 session. |
| **Not encoding frames that did not change** | **Yes, and it multiplies everything above.** The encoder's cost is content-blind, so every avoided frame is a full encode saved. | Same. |

## 5. Not encoding frames that did not change

### 5.1 How much there is to gain

| Sample | Frames | Distinct pictures | Gain |
|---|---|---|---|
| Owner's Manim chapters calcab-u8c03 (10 scenes), linalg-u2c03 (14) and apchem-u6c01 (12), rendered by Manim CE 0.20.1 at 60 fps; pixel-identical consecutive frames | 110,748 | 66,381 (59.9%) | ×1.67 |
| Per chapter, same sample | | 52.5% / 56.4% / 76.0% | ×1.90 / ×1.77 / ×1.32 |
| Per scene, same sample | | 39–100% | ×1.0–2.6 |
| Production `foundation_seams`, equal render keys (G4) | 1,696 | 343 (20.2%) | ×4.94 |
| `vertex_form` / `expr_surface` | 522 / 540 | 487 / 540 | ×1.07 / ×1.0 |

Spike C found that 34–40% of frames are wholly static (bit-identical draw lists), over a dry run of 99 of the owner's
scenes at 30 fps (about 160,000 frames). That is a different sample and a different measure:
- **Its unit is the draw list; mine is the pixels.** A frame can be pixel-identical to the one before it while its
  draw list differs: something invisible changes, or a value changes below a pixel's resolution. So pixel identity
  finds at least as many repeats.
- **The frame rate does not change the share.** A hold and a motion both double in frame count at 60 fps. The share
  of repeats stays the same except where an animation's sub-frame steps land on identical pixels.
- **The samples differ:** 99 scenes there, 36 here, from three chapters. Even so, the two measures agree closely:
  spike C's 60–66% of non-static frames and this 60% of distinct pictures both put the gain on the owner's content
  at about ×1.5 to ×1.7. It varies by chapter, from ×1.3 to ×1.9.
- **Manim's PNG sequence understates repeats.** Manim CE writes a frozen wait (no updaters) as one PNG but as every
  frame of a movie. Scene S03 is 3,041 PNGs but 4,698 movie frames. The count here therefore takes distinct pictures
  from the PNGs and frames from the movie (`tools/manim_static.py`).
- **The published videos cannot be used for this.** Comparing hashes of their decoded frames finds only 6% repeats,
  because lossy H.264 keeps refining static content, so a decoded still frame differs from the one before it.

Chunk boundaries barely matter: a hold that crosses a boundary must start the next chunk with a real picture. At
120-frame chunks `foundation_seams` codes 353 pictures instead of 343, and S03 codes 2,504 instead of 2,502.

### 5.2 What works, per codec (`bitstream/`)

Every repeat must decode bit-exactly to the frame it repeats, and every real frame bit-exactly as in the encoder's own
stream. Both hold for all the configurations below. Decoders used:
- ffmpeg;
- HM 20.0 and JM reference decoders;
- dav1d `--strict` and aomdec;
- Apple's hardware decoder, through VideoToolbox and through AVFoundation, which also checked timestamps.

Streams used:
- x265, x264 and SVT-AV1;
- VideoToolbox HEVC;
- NVENC HEVC and AV1, from this spike's quality encodes on the L4: 118 and 120 real frames became 648 and 656, with a
  300-frame hold among them (`prove_stream.py`).

Concatenation was checked with a hold ending on a chunk boundary and one starting a chunk.

| Codec | Mechanism | Encoder condition | Size of a repeat | Cost (Python, one core) |
|---|---|---|---|---|
| HEVC | Inserts a picture in which every CU is skipped with zero motion (reference picture, temporal ID 0). The skip picture's CABAC data is written from first principles and cached per parameter set. Later pictures' POCs are renumbered: by a shift when temporal MV prediction is off, uniformly when it is on. The SPS is rewritten to 16-bit POC LSBs, so every chunk keeps an identical SPS. | **One active reference picture.** With x265's default of 3 references, 34 of 39 frames decoded wrong: POC-scaled MV prediction cannot be renumbered exactly. No B-frames, no long-term references, no tiles. NVENC P1 and VideoToolbox already write one reference. Asking NVENC for exactly one (`numRefL0 = 1`) cost no rate. | 68–258 B | 19–26 µs a repeat; 85–177 µs a rewritten real frame |
| H.264 | Inserts non-reference pictures made entirely of skipped macroblocks; `frame_num` and slice data are untouched. The SPS moves to POC type 0. | Any reference count. VideoToolbox's 1080p H.264 alternates reference and non-reference frames, so a hold that starts on a non-reference frame is refused. | 9–234 B | 9–12 µs |
| AV1 | Inserts a 5-byte temporal unit that re-shows the previous frame (`show_existing_frame`). | A shown key frame may not be re-shown, so a hold that starts a chunk encodes its first repeat as a real frame. Refuses `enableFrameIdNumbers` and decoder model info. | 5 B (3 B in MP4) | 0.4 µs |
| MP4 per-sample duration | One sample with a longer duration. | None. | 0 | — |
| ProRes (intra-only) | Writes the previous frame's packet again (not built; follows from the codec being intra-only). | None. | one frame's bytes | a copy |

### 5.3 What delivery accepts (published documentation, read 2026-12-11; nothing was uploaded)

- **YouTube's "Recommended upload encoding settings"** (support.google.com/youtube/answer/1722171) asks for:
  - MP4 with no edit lists and the moov atom at the front;
  - H.264 High profile, closed GOP of half the frame rate, CABAC, 4:2:0;
  - "the same frame rate it was recorded". It says **nothing on variable frame rate**.
- **"Supported YouTube file formats"** (support.google.com/youtube/troubleshooter/2888402) lists MOV, MP4, WebM,
  DNxHR, **ProRes**, CineForm and **HEVC**. It **does not list AV1**. Separately, YouTube's HDR guidance recommends AV1
  or HEVC in MP4.
- **Vimeo** says "always choose a constant frame rate rather than a variable frame rate".
- **AV1-ISOBMFF v1.3.0:** any temporal unit is a valid sample, and a `show_existing_frame` sample is a non-sync
  sample.
- **ffmpeg's MP4 muxer** writes a one-entry edit list by default. A YouTube master needs `-use_editlist 0`.

**Recommendation: constant frame rate with constructed repeat pictures, not variable-frame-rate MP4.**
- Every repeat is an ordinary conformant picture at the stream's frame rate, so no player or ingest sees anything
  unusual.
- It survives stream-copy concatenation.
- The variable-frame-rate route is technically correct (ffmpeg and AVFoundation handle it, and so does the concat
  demuxer), but YouTube's documentation is silent on it and Vimeo's advises against it.
- For HEVC masters this makes **one active reference picture an encoder setting** the output stage fixes. For AV1
  masters nothing extra is needed. For ProRes masters a repeat is a copied packet.
- Not tested: browsers, Android's hardware decoders, NVDEC, and YouTube's ingest itself.

## 6. The real pipeline: hand-off, K processes, end to end

Every row below is today's code at `origin/main`, built on each host from this branch's checkout, through the
`palladion` CLI and one daemon per process (`tools/kproc.py`). Each daemon has its own `PALLADION_RUNTIME_DIR` and
was warmed before timing. Timing runs from launching the jobs to the last job's end. The runs are short (1–30 s), so
read them to about ±10%.

| Run | mini 1080p | mini 4K | L4 1080p | L4 4K |
|---|---|---|---|---|
| **Harness ceiling** (frames resident, 1 session) | 197.7 | 52.3 | 1,004.0 | 501.6 |
| **Today's `encode`, one frame re-sent for every picture** (the encoder through the real hand-off), K = 1 | 192.8 | 51.7 | 863.2 | 432.5 |
| Same, K = 2 jobs at once | 192.5 | 51.6 | 1,457.0 | 412.9 |
| **K `encode` jobs on disjoint frames of `vertex_form`** (render + convert + encode), K = 1 / 2 / 4 / 8 | 191.2 / 189.4 / 188.4 / — | 51.4 / 51.1 / 51.1 / — | 835.5 / 1,117.6 / 967.9 / 686.1 | 315.2 / 286.7 / 237.1 / 179.7 |
| K `render` jobs (raw RGBA written out), K = 1 / 2 / 4 / 8 | 89.2 / 100.7 / 193.4 / — | 24.9 / 34.9 / 41.0 / — | 180.3 / 316.5 / 529.1 / 825.8 | 37.0 / 59.9 / 102.1 / 168.4 |
| **Production end to end, `foundation_seams`** (1,696 frames, 343 distinct, hardware sink) | 170.9 | 52.0 | 848.6 | 428.0 |

Reading the table:
- **The hand-off's cost:**
  - mini: 2.5% at 1080p and 1% at 4K;
  - L4: 14% at both sizes. Today's job submits one extra command buffer per frame for the sink's pass, and collects
    NVENC's output synchronously (G3 §5).
  - It is a small tax on Apple and a material one on the L4.
- **K processes as a lower bound for frame workers:**
  - On the mini, K `encode` jobs stay at the single engine's rate, so the encoder is the bound.
  - On the L4, two jobs reach 1,118 fps at 1080p (×1.34). That is short of NVENC's two-session 1,965, because each
    job renders and hands off serially. Beyond K = 2 the jobs contend and lose.
  - At 4K one job is best (315 fps), and more jobs lose, because one session already holds both engines.
  - The `render` rows scale almost linearly with K on the L4: ×4.6 at 1080p and ×4.6 at 4K for K = 8. That is the
    measured lower bound on what parallel frame workers buy. But each render job reads its frames back and writes
    them out (RGBA at 8 MB a frame at 1080p and 33 MB at 4K), so these rows are bounded by that output, not by frame
    production.
  - On the mini the render rows wrote to disk, and the K = 4 jump (100.7 to 193.4) is more likely the disk's write
    cache than the GPU. Treat them as indications only.
- **End to end today:**
  - The mini is encoder-bound: 52.0 fps at 4K, the engine's rate.
  - The L4 runs at 85% of its harness ceiling at 4K (428 against 502). That is because today's job reuses the
    rendered target for equal keys (1,353 of 1,696 frames) but still encodes every frame.
  - With repeats inserted instead of encoded, the same scene's 4K finished-file rate is bounded by encoding 343
    pictures. That is about 2,480 fps of video on the L4 (501.6 × 4.94) and 258 fps on the mini (52.3 × 4.94, or 504
    with speed priority). At that point the renderer is the bound.

## 7. What the output stage needs from the renderer and the GPU layer

These are binding facts from the probes; the reasoning follows each one.

1. **Surfaces and ring depth.**
   - **VideoToolbox (HEVC, H.264)** holds at most **9 surfaces** in flight on the mini, whatever depth is asked
     (16 to 128). `EncodeFrame` blocks (up to about 30–40 ms at 4K) instead of growing the pool. With frame reordering
     on it holds 11. That is 28 MB of `'420v'` at 1080p and about 112 MB at 4K.
   - **ProRes** holds 2 (17 MB at 1080p for 422 HQ).
   - **NVENC** has no practical limit: 600 registered and mapped inputs per session (7.5 GB at 4K, 12.4 MB a buffer
     with a 3,840 pitch). The ring must be at least B-frames + look-ahead + 2 deep.
   - So frames can be produced out of order within a window of at most 9 frames per VideoToolbox session. On the L4
     the window is whatever memory allows.
2. **Release order.**
   - VideoToolbox, without reordering, releases surfaces strictly in submission order, about 0.03 ms before each
     frame's output callback. Release must be tracked by the IOSurface use count: VideoToolbox drops the
     `CVPixelBuffer` object at once.
   - With reordering on, 118 of 240 surfaces came back out of submission order.
   - NVENC in synchronous mode returns bitstreams in submission order, but each output buffer holds pictures in
     coding order when B-frames are on.
   - An NVENC input may be reused only once its bitstream has been locked. Unmapping right after the encode call
     corrupted frames when B-frames and look-ahead were on (Y down to 26.6 dB, 100 order failures).
   - No encoder needs its surfaces in any particular *slot* order. Scrambled slots passed verify on both. What has to
     be in order is the *frames*: each chunk's frames reach its session in display order.
3. **Several chunks in flight.**
   - mini: one HEVC chunk at a time, plus one ProRes chunk at the same time if ProRes is a deliverable. Chunk
     parallelism there buys nothing on the HEVC engine.
   - L4: two chunks in flight for every preset above P1 at 4K, and for every preset at 1080p. One chunk at 4K P1.
4. **The decode-and-compare check stays, and moves to the chunk.**
   - Both harnesses verify each chunk alone and the joined file. They check every frame's presence, PSNR, and that
     each frame is closer to its own source than to its neighbours, which catches order errors.
   - Swapping two frames failed verify on every codec, as it must.
   - A chunk is the natural unit for the standing check: decode it once, compare it with the frames' keys and a
     sample of their pixels, then admit it to the chunk store. Repeat insertion adds one more property to check: that
     every repeat decodes equal to the frame it repeats.
5. **Encoder settings that become output-stage contracts.**
   - No frame reordering (as today), or chunks muxed through a timestamped container. Raw Annex B with B-frames
     loses presentation order when ffmpeg muxes it; both harnesses met this, and they write MPEG-TS or MOV instead.
   - **One active reference picture for HEVC** wherever repeats are inserted.
   - A key frame at every chunk start, and parameter sets that stay identical across chunks of one configuration
     (the repeat tool already forces that for HEVC and H.264).

## 8. Provisional, and why

- **Software encoder rates (settled).** The first timed pass fed ffmpeg untagged input, which inserted a colour
  conversion. The retimes on both machines, with tagged input, agree with it within ±10–15%, so the conversion was not
  the bound. The untimed palladion-cpu check that suggested ×1.35–1.5 was distorted by the quality sweep running
  beside it.
- **VMAF method.** The first VMAF pass fed the encoded file and the raw source into one ffmpeg graph. For some files
  ffmpeg's timestamp handling paired neighbouring frames, and for others it undid a colour conversion. Every figure
  here comes from the second method: decode to raw first, then compare raw with raw by frame index
  (`quality/measure.py`). The first pass's results are discarded.
- **Quality.**
  - VMAF on synthetic graphics saturates and is not validated for that content. PSNR worst frame and bitrate carry
    the comparison there.
  - The VideoToolbox quality encodes were made untimed on the mini.
  - No subjective viewing was done.
- **Short runs.** The K-process and end-to-end rows ran 1–30 s each, with one repetition per configuration.
- **ProRes at 1080p** ran slower than at 4K, and the cause was not found.
- **Timed rows lost on the L4.**
  - The 4K AV1 P4 rate comes from the run's log, because the run crashed in the driver at teardown.
  - The L4's content-variant rows and its `fs-distinct` row did not run (matrix path error). Their rates are
    inferred from content-blindness, which every other timed row on both machines confirms.
- **Untested.**
  - Mixed-encoder HEVC joins.
  - Player acceptance of constructed repeats beyond ffmpeg, the reference decoders and Apple's decoder.
  - YouTube ingest (nothing was uploaded).
