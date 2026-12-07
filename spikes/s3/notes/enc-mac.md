# S3 follow-up, workstream `enc-mac`: zero-copy encode on Apple GPUs

Contract (phase 1 spec, S3, Follow-up): "Zero-copy encode: the final target handed to the hardware encoder without a CPU
copy (an `IOSurface`-backed texture into VideoToolbox ...), with throughput against the readback path."

Machines: Apple M1 Max (32 GB, macOS 27.2, Xcode 27.2) and Apple M2 Pro (`mini`, 16 GB, macOS 27.0, Xcode 27.1). Every
number below names its machine. Encoder: VideoToolbox HEVC, `com.apple.videotoolbox.videoencoder.ave.hevc`, the hardware
encoder required at session creation (`kVTVideoEncoderSpecification_RequireHardwareAcceleratedVideoEncoder`) and
confirmed per session (`kVTCompressionPropertyKey_UsingHardwareAcceleratedVideoEncoder` = 1, the harness exits otherwise).

## 0. Verdicts

| Question | Verdict | Status |
|---|---|---|
| Zero-copy hand-off on Apple GPUs | **Works, through the RHI, with nothing Metal 4 does not already have**: the encoder's pool surface imported as a texture (`importTexture`), the final pass (or a conversion pass) renders into it, the surface goes to `VTCompressionSessionEncodeFrame` from a completion callback (`notifyCompleted`). Correct on both Macs at 1080p and 4K, 8- and 10-bit, both sources, one and three frames in flight: 44 of 44 battery runs per Mac under the Metal debug layer with zero backend messages; every frame decoded and compared with its source (no frame stale, torn or out of order); RGB surfaces read back bit-exact against the CPU reference, Y'CbCr surfaces within one code (at most 65 samples in 60 frames off by one, float rounding at a half code) | final on both Macs |
| Throughput against the readback path | **Equal wherever something else bounds the frame rate, which is everywhere we measured.** The media engine bounds a cheap source (M1 Max ≈ 300 fps at 1080p and ≈ 92 fps at 4K for every path; M2 Pro ≈ 188 and ≈ 51), the renderer bounds W-3d (M1 Max ≈ 60 / 18 fps, M2 Pro ≈ 59 / 18 fps for every path, within the run-to-run spread of about ±3%). The readback path's cost shows elsewhere: it spends **0.2–1.9 ms more process CPU per frame at 1080p and 1.2–3.4 ms more at 4K** than the zero-copy paths (the copy of 8 or 33 MB per frame), and its producer ceiling is **about 2× lower at 1080p and 2.3–3.6× lower at 4K** than the zero-copy BGRA path's (encoder off, three frames in flight: 3,144 against 6,059 fps at 1080p and 860 against 3,119 at 4K on the M1 Max; 3,602 against 6,898 and 860 against 1,982 on the M2 Pro) | final in direction; every number is from a Mac (provisional under P1-D5 by the nature of this workstream), the M2 Pro's being the cleaner set |
| Which zero-copy form | **The GPU converts into the encoder's native 4:2:0 surface ('420v', or its lossless-compressed form '&8v0' when nothing on the CPU reads it; 'x420' for 10-bit), not VideoToolbox from BGRA.** Its throughput ties with the BGRA surface (the margin is below the spread: the conversion costs 0.10–0.11 ms of GPU per 1080p frame and 0.29–0.40 ms per 4K frame, under 1% of a W-3d frame), and it wins everything else: 0.3–1.1 ms less process CPU per frame (VideoToolbox's BGRA conversion is charged to the client), 12–20 ms less latency from hand-off to encoded frame at 1080p and 37–71 ms less at 4K, the colour conversion under the renderer's control (VideoToolbox's chroma filter is undocumented and differs from a centred box: chroma 48 dB against 61 dB on the same reference), and the compact 10-bit route ('RGhA' half-float RGBA also works zero-copy, but takes 16.6 MB per 1080p frame against 6.2 MB for 'x420' and converts by VideoToolbox's undocumented rule). Where GPU time is all that matters (a GPU-bound preview), the BGRA surface is the cheapest form by those 0.1–0.4 ms | final as a recommendation; the throughput tie is measured, the tie-break is reasoned |
| Synchronisation | Three rules, each broken on purpose and shown to corrupt frames (section 4): hand off only after the last write completed (no GPU fence crosses into VideoToolbox), write a surface only between acquiring it from the pool and handing it off, reuse it only when the pool hands it out again. In flight: 6–8 'BGRA' or 16 4:2:0 surfaces with three frames queued | final |
| RHI | `importTexture(desc, {handle, plane})` + `notifyCompleted(serial, fn)` + four plane formats (section 5). No barrier, queue or residency API is needed for it on Metal 4 | final for Metal; the Vulkan form is `enc-l4`'s |

The renderer's own frame rate is the limit in production (W-3d: 51–54 ms of GPU per 4K frame), so zero-copy buys CPU and
latency, not frames per second, on Apple GPUs today. A 4K60 master on the M2 Pro is bounded by its encoder at about 51
fps even with an infinitely fast renderer (one encode engine; `RecommendedParallelizationLimit` 1), which no hand-off
changes.

## 1. What was built

| Part | Where |
|---|---|
| RHI additions: four video-surface formats, `ExternalImage`, `Device::importTexture`, `Device::notifyCompleted`, `DeviceOptions::timestamps` | `spikes/s3/rhi/rhi.h`, `rhi_common.cpp` |
| Metal 4 implementation (IOSurface plane → `MTLTexture`, layout check, `MTLSharedEventListener` completion) | `spikes/s3/rhi/metal/rhi_mtl4.mm` |
| Renderer: `renderFrameInto(frame, target, after)` renders the frame and records the final pass into any target (an encoder surface or a conversion input) plus caller passes, in one submission, no readback. First-round paths untouched (W-3d frame 60 hashes equal to the first round's, below) | `spikes/s3/renderer/renderer.{h,cpp}` |
| Shaders: the cheap source's stamp pass (frame number as a 16-bit barcode in three strips), R'G'B' → Y'CbCr 4:2:0 conversion (BT.709, video range, 2×2 box chroma) into 8-bit and 10-bit planes | `spikes/s3/shaders/encode.slang` |
| Harness `s3enc` (`probe`, `run`), VideoToolbox session wrapper | `spikes/s3/encode/mac/s3enc.mm`, `vt_encoder.{h,mm}` |
| Build (clang directly, same on both Macs), correctness battery, timed matrix, table generator | `spikes/s3/encode/mac/{build.sh,battery.sh,timing.sh,agg.py}` |

The CMake build gains only `-framework IOSurface` on the Metal backend (the layout check calls IOSurface).

### Paths compared

| Path | What happens per frame |
|---|---|
| `readback` (the first round's path, plus the copy a production encoder needs) | final pass into a private `BGRA8Unorm` texture → `copyTextureToBuffer` into a shared buffer → completion → CPU copy into a pool `CVPixelBuffer` ('BGRA') → `VTCompressionSessionEncodeFrame`. BGRA so that the CPU copy is a plain row copy (the prototype's `RGBA8Unorm` would add a swizzle) |
| `bgra` (zero-copy) | final pass straight into a texture over the pool surface ('BGRA') → completion → encode; VideoToolbox converts to Y'CbCr |
| `yuv8` / `yuv10` (zero-copy, GPU conversion) | final pass into a private intermediate (`RGBA8Unorm`; `--inter f16` for half float) → two full-screen passes write the Y' plane (`R8Unorm` / `R16Unorm`) and the CbCr plane (`RG8Unorm` / `RG16Unorm`) of a '420v' / 'x420' pool surface → completion → encode (HEVC Main / Main10) |
| `--compressed` | the same zero-copy paths into the lossless-compressed surface forms the encoder lists as native: '&BGA', '&8v0' |

Sources: `cheap` = 16 distinct W-3d frames rendered once, then each frame is one full-screen pass that copies one of them
into the target and stamps the frame number (the encode path is the bottleneck); `w3d` = the real renderer on W-3d every
frame (A-buffer per-sample nodes `abuf`, the fastest first-round technique on this GPU, one shutter step).

Hand-off modes: `sync` = one frame in flight, the render thread waits for the GPU and hands off (GPU timestamps on, which
give the per-stage GPU times); `async` = up to 3 frames in flight, the hand-off runs in `notifyCompleted`'s callback, the
render thread never waits on the GPU except where the renderer itself does (timestamps off). Encoder settings: HEVC Main or
Main10, `RealTime` false, average bit rate 40 Mbit/s at 1080p and 160 Mbit/s at 4K, key frame every 120 frames, frame
reordering on (the default), BT.709 tags.

### Correctness battery (`battery.sh`, `MTL_DEBUG_LAYER=1`, both Macs, final code)

44 runs that must pass and 4 controls: every path (readback, bgra, yuv8, yuv10) × both sources × 1080p and 4K × one
and three frames in flight; the lossless-compressed bgra and yuv8 on the cheap source in the same grid; the half-float
surface on both sources; a pool of our own for bgra and yuv8. A run passes when the backend reports no error, every
frame comes out of the encoder, the surfaces the CPU can read match the CPU reference before hand-off (cheap source:
stamp + conversion recomputed; W-3d: the same frame rendered through the first-round readback path), and the decoded
stream matches its sources frame by frame (no frame closer to a neighbour's source in any of 8 bands; on the cheap
source the frame number read from all three strips). Result on both Macs: `BATTERY: 48 as expected, 0 unexpected`, no
debug-layer or backend message in any run. Luma PSNR of the decoded stream against the reference: 55–63 dB at
40 Mbit/s (1080p) and 160 Mbit/s (4K).

## 2. The encode path as the bottleneck (cheap source)

Three frames in flight, hand-off in the completion callback, encoder on unless the column says otherwise. fps: mean
[min–max] over 3 timed repeats (first of 4 discarded) of 240 frames at 1080p and 120 at 4K. CPU: this process's CPU
time per frame (all threads). Latency: hand-off to encoded frame out, mean over frames 8 onwards. Surfaces: pool
high-water mark (readback: none from the GPU's side, plus 3 readback buffers of its own). Ceiling: the same run with the
encoder off, i.e. the producer side's own rate (stamp pass + hand-off). Validation off, under the lock (M1 Max) or with
no other S3 run active (M2 Pro). Every number with its spread and every other column is in section 9.

**M1 Max** (provisional)

| Path | 1080p fps | CPU ms | latency ms | surfaces | ceiling fps | 4K fps | CPU ms | latency ms | surfaces | ceiling fps |
|---|---|---|---|---|---|---|---|---|---|---|
| readback | 299.2 [294.0–302.0] | 0.94 | 45.1 | — | 3,144 [3,098–3,181] | 92.0 [91.6–92.4] | 2.43 | 142 | — | 860 [807–923] |
| bgra | 297.5 [290.1–301.8] | 0.77 | 46.5 | 8 | 6,059 [5,671–6,336] | 92.7 [92.6–92.9] | 1.27 | 147 | 6 | 3,119 [2,962–3,296] |
| bgra, lossless | 300.2 [300.0–300.5] | 0.79 | 46.4 | 6 | 7,058 [6,998–7,105] | 92.7 [92.5–93.1] | 1.31 | 147 | 7 | 3,251 [2,111–3,900] |
| yuv8 | 299.7 [299.4–300.3] | 0.48 | 34.9 | 16 | 3,925 [3,734–4,052] | 93.3 [92.7–93.7] | 0.93 | 110 | 16 | 1,553 [1,431–1,762] ᴿ |
| yuv8, lossless | 298.7 [297.4–299.9] | 0.56 | 34.8 | 16 | 4,532 [4,456–4,582] | 93.5 [93.4–93.6] ᴿ | 0.82 | 111 | 16 | 2,173 [2,156–2,195] |
| yuv10 (Main10) | 283.0 [279.8–286.6] | 0.64 | 35.8 | 16 | 4,100 [4,040–4,151] | 92.1 [91.8–92.4] | 0.78 | 111 | 16 | 2,013 [1,987–2,045] |
| rgbaf16 (Main10) | 282.9 [280.0–284.7] | 0.74 | 48.4 | 8 | — | 91.2 [91.1–91.3] | 1.35 | 150 | 8 | — |

**M2 Pro**

| Path | 1080p fps | CPU ms | latency ms | surfaces | ceiling fps | 4K fps | CPU ms | latency ms | surfaces | ceiling fps |
|---|---|---|---|---|---|---|---|---|---|---|
| readback | 186.8 [185.1–188.2] | 2.78 | 73.3 | — | 3,602 [3,577–3,636] | 51.3 [51.3–51.3] | 4.97 | 272 | — | 861 [819–901] |
| bgra | 185.0 [184.3–185.9] | 1.77 | 76.1 | 8 | 6,898 [5,962–7,371] | 50.9 [50.6–51.2] | 2.64 | 279 | 8 | 1,982 [1,903–2,135] |
| bgra, lossless | 188.6 [187.4–189.6] | 1.52 | 75.3 | 7 | 7,533 [7,385–7,623] | 50.9 [50.8–51.2] | 2.59 | 279 | 8 | 2,874 [2,521–3,151] |
| yuv8 | 189.9 [189.2–190.6] | 0.93 | 56.2 | 16 | 4,498 [4,443–4,556] | 51.4 [51.3–51.6] | 1.58 | 208 | 16 | 1,362 [1,323–1,434] |
| yuv8, lossless | 190.2 [189.1–190.7] | 1.16 | 56.0 | 16 | 4,560 [4,550–4,572] | 51.4 [51.4–51.5] | 1.44 | 208 | 16 | 1,535 [1,395–1,634] |
| yuv10 (Main10) | 190.8 [190.7–190.9] | 1.23 | 55.6 | 16 | 4,536 [4,407–4,648] | 52.2 [52.1–52.2] | 1.42 | 205 | 16 | 1,198 [900–1,374] |
| rgbaf16 (Main10) | 183.9 [183.7–184.0] ᴿ | 1.95 | 76.3 | 8 | — | 51.5 [51.3–51.7] | 3.74 | 277 | 7 | — |

ᴿ re-timed after the matrix run was disturbed (section 8). Readings:

- **The media engine sets the rate.** With the encoder on, every path runs within ±1% of the same rate on each machine
  and size (Main10 5% slower than Main at 1080p on the M1 Max). The hand-off is never what limits: its ceilings
  with three frames in flight are 9–40× the encoder's rate.
- **What the readback path costs** is the CPU copy (M1 Max 0.28 ms per 1080p frame and 1.38 ms per 4K frame, M2 Pro 0.87
  and 3.09 ms, one frame in flight), a GPU copy into the readback buffer (0.07 / 0.22 ms M1 Max, 0.13 / 0.46 ms M2 Pro),
  and the CPU time of a pool buffer it must fill; the process CPU per frame is 1.2–1.9× the zero-copy BGRA path's and
  2.0–3.1× the GPU-converted path's.
- **VideoToolbox's BGRA conversion is not free for the client**: the BGRA paths cost 0.3–1.1 ms more process CPU per
  frame than the 4:2:0 paths, and 12–20 ms (1080p) / 37–71 ms (4K) more latency, while the GPU utilisation does not move
  (0–1% for both at 1080p) and the encoder service's CPU is the same.
- **Lossless-compressed surfaces raise the producer ceiling** (BGRA +9–16% at 1080p and +4–45% at 4K; 4:2:0 +1–15%
  and +13–40%; the larger gains where bandwidth is scarcer) at no cost in throughput or correctness; the CPU cannot read them, so a debug path that
  inspects surfaces uses the plain form.
- **The synchronous hand-off** (one frame in flight, the render thread waits) gives the same encode-bound rate as the
  callback (table rows "sync" in section 9), but cuts the producer ceiling to a third to two thirds: M1 Max 1080p 1,024 / 2,130 / 1,294 fps
  (readback / bgra / yuv8) against 3,144 / 6,059 / 3,925 with three frames in flight; M2 Pro 1,376 / 3,588 / 2,858
  against 3,602 / 6,898 / 4,498. Pipelining is what `notifyCompleted` is for.

Two encode sessions at once (two processes) were tried to see whether the M1 Max's second engine adds throughput; the
two processes did not overlap reliably and the 16 GB M2 Pro swapped with two renderers loaded, so the runs (section 9's
raw log) are not a result. Apple's parallel-encoding setup (`MoreFramesBeforeStart/AfterEnd`, `SourceFrameCount`, 900
frames per part at least) was not tried.

## 3. End to end on W-3d

The real renderer every frame (A-buffer per-sample nodes, one shutter step), its final pass writing straight into the
hand-off target. Async: three frames in flight (the renderer still waits for its own A-buffer overflow check each
frame), encoder on. Sync: one frame in flight, GPU timestamps on, which gives the per-stage GPU times. 120 frames at 1080p,
48 at 4K, 3 timed repeats; per-stage times over frames 8 onwards (n = 336 at 1080p, 120 at 4K).

| Path | M1 Max 1080p fps (async) | CPU ms | M1 Max 4K fps | CPU ms | M2 Pro 1080p fps | CPU ms | M2 Pro 4K fps | CPU ms |
|---|---|---|---|---|---|---|---|---|
| readback | 59.3 [58.8–59.6] ᴿ | 2.17 | 18.2 [18.1–18.2] | 3.38 | 59.0 [58.8–59.1] | 4.36 | 18.0 [17.9–18.1] | 7.63 |
| bgra | 61.9 [61.8–62.0] ᴿ | 1.51 | 18.1 [18.0–18.2] | 2.54 | 59.6 [59.1–60.1] | 3.33 | 17.8 [17.8–17.8] | 3.18 |
| bgra, lossless | 59.5 [57.4–61.4] | 1.81 | 18.2 [18.1–18.2] | 2.43 | 60.5 [59.4–61.8] | 2.42 | 17.8 [17.7–17.9] | 3.60 |
| yuv8 | 60.4 [58.8–61.4] ᴿ | 1.35 | 18.0 [17.9–18.1] | 1.75 | 59.4 [59.0–59.8] | 2.82 | 18.3 [18.2–18.3] | 2.21 |
| yuv8, lossless | 60.2 [59.7–60.7] | 1.23 | 17.6 [17.4–17.8] | 2.23 | 60.3 [59.9–60.6] | 1.50 | 18.2 [17.9–18.4] | 2.40 |
| yuv10 | 58.8 [57.5–60.2] | 1.30 | 17.9 [17.6–18.1] | 2.23 | 58.2 [57.6–58.7] | 2.40 | 18.2 [18.2–18.3] | 2.27 |
| yuv10, f16 intermediate | 60.7 [60.4–60.9] | 1.20 | 17.8 [17.8–17.9] | 2.23 | 59.1 [58.2–59.8] | 1.71 | 17.9 [17.8–18.1] | 2.39 |
| rgbaf16 | 58.3 [54.9–60.6] ᴿ | 1.71 | 18.0 [17.8–18.1] ᴿ | 2.54 | 59.5 [59.4–59.6] | 3.54 | 18.1 [18.0–18.2] | 4.73 |
| encoder off: readback | 56.8 [56.2–57.8] | 1.51 | 17.8 [17.5–18.4] | 2.75 | 61.4 [60.8–61.9] | 1.02 | 18.4 [18.4–18.5] | 2.54 |
| encoder off: bgra | 60.8 [59.5–61.5] | 0.91 | 18.4 [18.3–18.5] | 1.29 | 60.7 [60.3–61.0] | 0.79 | 19.0 [19.0–19.1] | 0.76 |

GPU time per stage (sync runs, mean ms): the frame is 15.4–16.6 ms at 1080p and 51.2–53.7 ms at 4K on both Macs
whatever the path.

| Stage | M1 Max 1080p | M1 Max 4K | M2 Pro 1080p | M2 Pro 4K |
|---|---|---|---|---|
| final pass into a private texture (readback) | 0.271 ᴿ | 0.899 | 0.510 | 1.689 |
| final pass into the BGRA surface | 0.284 ᴿ | 0.942 | 0.541 | 1.832 |
| final pass into the BGRA surface, lossless | 0.280 | 0.858 | 0.487 | 1.682 |
| final pass into the intermediate (yuv8) | 0.267 ᴿ | 0.847 | 0.491 | 1.635 |
| copy into the readback buffer | 0.025 ᴿ | 0.109 | 0.045 | 0.191 |
| conversion into '420v' (Y' + CbCr passes) | 0.110 ᴿ | 0.285 | 0.097 | 0.366 |
| conversion into 'x420' | 0.125 | 0.303 | 0.105 | 0.402 |
| CPU copy (readback, one frame in flight) | 0.284 ᴿ | 0.864 | 0.575 | 0.815 |

Readings: the renderer sets the rate; every path lands within the spread of every other (about ±3%), and within a few
percent of the same renderer with no encoder at all. Rendering into an IOSurface costs the final pass nothing measurable
against a private texture. The CPU saving of zero-copy holds end to end (M1 Max 4K: readback 3.38 ms, bgra 2.54, yuv8
1.75 ms per frame). The M2 Pro's process CPU readings in the async rows are noisy (bgra, lossless reads 0.99–3.84 ms
between repeats); the sync rows (section 9) order the paths the same way.

## 4. Synchronisation of the hand-off (established, not assumed)

Three rules, each tested by breaking it (battery controls, both Macs, `--verify` decoding the stream and comparing every
frame with its source: PSNR per plane, the stamped frame number read back from three strips, and per horizontal band
whether the picture is closer to a neighbouring frame's source than to its own):

1. **The GPU write must be complete before `VTCompressionSessionEncodeFrame`.** VideoToolbox, CoreVideo and IOSurface take
   no GPU fence (no `MTLEvent`/`MTLSharedEvent` in any of their headers), so completion is established on the CPU: the
   hand-off runs after the submission that last writes the surface has signalled the queue's `MTLSharedEvent`
   (`notifyCompleted`, or `wait` in the synchronous mode). Nothing else was needed for the media engine to see the
   GPU's writes: no flush, no extra barrier, no IOSurface lock (decoded frames equal the sources). Control
   `--unsafe-early` (hand-off right after commit, W-3d source, 60 frames): with a 'BGRA' surface 43–44 of 60 frames
   (two runs per Mac) come out as another frame's content or half-written (luma PSNR down to 10 dB), because
   VideoToolbox converts a BGRA surface as soon as it is handed over. With a '420v' surface the same race went
   uncaught (0 of 60 on both): the encoder reads 4:2:0 input late, after its look-ahead, so the GPU had finished by
   then. That is timing, not a guarantee; the rule holds for every surface kind.
2. **A surface may be written again only after the pool hands it out again.** The encoder retains the `CVPixelBuffer`
   while it reads it and releases it when done; the pool hands a surface out only when no buffer holds it (a pool
   buffer keeps its IOSurface "in use": `IOSurfaceIsInUse` = 1, use count 1). Control `--unsafe-ring N` (N surfaces
   reused round-robin, GPU completion awaited, encoder release not): 'BGRA' with 2 surfaces leaves 2–11 of 60 frames
   (four runs over the two Macs) with bands closer to a neighbouring frame than to their own, torn mid-picture (in one
   run the strips of a frame read f, f and f+2); '420v' with 4 surfaces gives 55 of 60 frames the wrong number on both
   Macs (the encoder holds 4:2:0 input much longer).
3. **The texture over a surface does not hold the surface.** A Metal texture over an IOSurface does not raise its use
   count (0 once the pool buffer is released) and the pool hands the same surface out again while the texture lives.
   So textures are created once per surface and cached by `IOSurfaceID` (the pool cycles a small set; an import costs
   0.15 ms per surface, both planes, median over 316 timed runs on the two Macs, 5.5 ms at worst, once per surface),
   and the renderer must hold the pool buffer itself from acquisition until hand-off; the cached texture neither
   blocks recycling nor protects the surface.

How many surfaces are in flight (pool high-water mark, from the timed runs): the GPU's frames in flight plus what the
encoder holds, so it depends on how far the producer runs ahead. With the encoder the bottleneck (cheap source):
'BGRA' 5 with one frame in flight and 6–8 with three (VideoToolbox converts and releases BGRA input early);
'420v'/'x420' 12 and 16 (the encoder keeps 4:2:0 input through its look-ahead and reordering). With the renderer the
bottleneck (W-3d): 4 and 6–7. At 4K that is 16 × 12.4 MB = 199 MB of '420v' or 8 × 33 MB = 265 MB of 'BGRA', allocated by
the pool, not by the renderer. A renderer must not bound its in-flight frames by a surface count of its own: the pool
grows to what the encoder holds (CoreVideo's `kCVPixelBufferPoolAllocationThresholdKey` can cap it and make acquisition
fail instead; not used here).

Metal 4 specifics, from the headers and the runs: a texture made over an IOSurface is an ordinary `MTLAllocation` (it
goes into the queue's residency set like every texture; `MTLResidencySet.h`), `MTLStorageModeShared`, and Metal 4
command buffers do not retain it (the cached RHI texture does). The backend's pass-boundary queue barriers cover it
unchanged; no barrier is needed against the media engine because the media engine never runs inside the queue's
timeline. Every battery run under `MTL_DEBUG_LAYER=1`: zero API validation messages, zero commit-feedback errors. The session's
pool marks its surfaces `IOSurfacePurgeWhenNotInUse`: a surface that is back in the pool may lose its contents, which
is harmless because the final pass overwrites it (load action don't-care) after the next acquisition.

## 5. What the RHI needs

The seam, as implemented in `rhi.h` and `rhi_mtl4.mm` and used by the harness for every zero-copy number above:

```cpp
enum class Format { ..., BGRA8Unorm, RG8Unorm, R16Unorm, RG16Unorm };     // video-surface plane layouts
struct ExternalImage { void* handle; uint32_t plane; };                   // Metal: IOSurfaceRef + plane index
Texture* Device::importTexture(const TextureDesc&, const ExternalImage&);  // null if unsupported or layout mismatch
void Device::notifyCompleted(SubmitSerial, std::function<void()>);        // completion callback on a device thread
```

- **"A texture the encoder can take"** is not a kind of texture the device allocates: it is the encoder's surface,
  imported. The encoder module (above the RHI, it owns the `VTCompressionSession`) owns the surfaces through the
  session's own `CVPixelBufferPool`, because that pool carries the encoder's layout demands (64-byte row and plane
  alignment, 8 extra rows at the bottom on the M1 Max, cache mode, wiring) and recycles by the encoder's release. A
  pool of our own with only `IOSurfaceProperties` + `MetalCompatibility` (`--pool own`) encodes correctly (battery, both
  Macs: surface check and decode pass), but with '420v' the encoder then holds 5 surfaces instead of 16 and the latency
  rises from 34.6 to 47.1 ms, the BGRA path's figures (M1 Max, 240 frames, three in flight): VideoToolbox transfers our
  surfaces into its own layout before encoding, a hidden copy. The session's pool
  (`VTCompressionSessionGetPixelBufferPool`, "ideal source pixel buffers") is the one to use. The RHI never sees VideoToolbox
  types: the encoder hands it `{IOSurfaceRef, plane}`.
- **Formats.** `BGRA8Unorm` for the RGB surface (a 'RGBA' pool cannot allocate a buffer, so the prototype's
  `RGBA8Unorm` final target cannot be a surface; the final pass simply targets `BGRA8Unorm`, a free swizzle);
  `R8Unorm`+`RG8Unorm` and `R16Unorm`+`RG16Unorm` for the two planes of '420v' and 'x420'; `RGBA16Float` (already in the
  RHI) for 'RGhA'. The import checks the plane's size and its bytes per texel (bytes per element over element width ×
  height): Metal itself accepts a mismatched format without any error (a packed 10-bit '&xv0' plane as `R16Unorm`
  rendered garbage, PSNR 7 dB, silently), so the check belongs in the RHI.
- **Creation and lifetime.** Import once per surface, cache by surface identity, destroy when the encoder session ends
  (deferred like any texture). The import does not keep the surface out of the pool; the encoder module's buffer
  reference does. The contract of the write window (written only between acquisition and hand-off) is stated on
  `importTexture`.
- **Completion.** `notifyCompleted(serial, fn)` is the hand-off: Metal 4 implements it with `MTLSharedEventListener` on
  the queue's existing event; a Vulkan backend would wait on its timeline semaphore from a thread. `wait` alone also
  works (the synchronous mode) and gives the same rate whenever the encoder or the renderer bounds it, but it blocks
  the render thread and cuts the producer ceiling to a third to two thirds (section 2); the callback keeps the render
  thread recording while the CPU-side work of a hand-off (the readback path's copy, VideoToolbox's call) overlaps the
  GPU. The callback must not call into the device: the existing `wait`/`collect` are not thread-safe.
- **Nothing else.** No new barrier, no new queue, no residency API: on Metal 4 the imported texture is an ordinary
  allocation and the pass-boundary barriers already order the final pass before the completion signal.
- **Not part of the seam.** `DeviceOptions::timestamps` (default true) exists only so a pipelined harness can turn off the
  renderer's per-submission timestamp waits.

What the Vulkan side will need for the same contract (for `enc-l4`, not built here): `ExternalImage` becomes a tagged
handle (an fd or a CUDA-exported handle, with size, offset and row pitch or DRM modifier), or, with Vulkan Video encode,
no import at all but a usage flag on `createTexture` (`VIDEO_ENCODE_SRC`) and a per-plane view. The completion contract is
the same.

## 6. Capability facts and their sources

Every fact below was established by `s3enc probe` (session created with the hardware encoder required, its properties
read back, a buffer taken from its pool, Metal 4 textures made over every plane, three frames encoded) on both Macs
unless a row says otherwise, against the SDK headers named.

| Fact | Source |
|---|---|
| HEVC hardware encoder `com.apple.videotoolbox.videoencoder.ave.hevc`; `UsingHardwareAcceleratedVideoEncoder` = 1 for every session (Main and Main10, 1080p and 4K) | probe; `VTCompressionProperties.h` (`kVTVideoEncoderSpecification_RequireHardwareAcceleratedVideoEncoder`, `kVTCompressionPropertyKey_UsingHardwareAcceleratedVideoEncoder`) |
| The encoder's native input (`VideoEncoderPixelBufferAttributes`): Main '420v' '420f' '&8v0' '&8f0'; Main10 'x420' 'xf20' 'p420' 'pf20' '&xv0' '&xf0'. The M2 Pro adds lossy-compressed forms ('-8v0', '/8v0', '\|8v0' and 10-bit counterparts). RGB is not native: a session given 'BGRA' or 'RGhA' source attributes hands out pools of that format and converts inside VideoToolbox | probe; `CVPixelBuffer.h` (format codes) |
| 'BGRA' into Main, 'BGRA' into Main10, '420v' into Main, 'x420' into Main10 and Main, 'RGhA' (half-float RGBA) into Main10, '&8v0' and '&BGA' into Main: pool allocates, Metal 4 renders into it, frames encode | probe; battery |
| 'RGBA' source: the session is created but its pool cannot allocate a buffer | probe (`CVPixelBufferPoolCreatePixelBuffer` fails) |
| Pool surfaces are IOSurfaces; Metal-compatible; session pool for '420v' adds `BytesPerRowAlignment` 64, `PlaneAlignment` 64, `CacheMode`, `IOSurfaceWiringAssertion`, and on the M1 Max `ExtendedPixelsBottom` 8; every pool sets `IOSurfacePurgeWhenNotInUse` | probe (pool attributes) |
| Plane layouts: 'BGRA' 1 plane 4 B/px; '420v' Y 1 B/px + CbCr 2 B/px at half size; 'x420' 2 + 4 B/px; '&8v0' and '&BGA' compressed blocks (32×32 and 16×16 texels, 1 and 4 B/texel); '&xv0' packed 10-bit (1,280 B per 32×32 block = 1.25 B/texel), which no Metal pixel format matches | probe (`IOSurfaceGetBytesPerElementOfPlane`, `...ElementWidth/HeightOfPlane`) |
| `newTextureWithDescriptor:iosurface:plane:` accepts a format that does not match the plane (R16Unorm over '&xv0') and renders garbage without a debug-layer message | battery run before the RHI check existed (`--path yuv10 --compressed`: luma PSNR 6.9 dB) |
| Metal 4 renders into lossless-compressed IOSurfaces ('&BGA', '&8v0'); the decoded stream is bit-identical to the uncompressed path's | battery (`decodedHash` equal) |
| A pool buffer holds its IOSurface in use (`IOSurfaceIsInUse` 1, use count 1); a Metal texture over it does not (0 after the buffer's release); the pool returns the same surface next | probe; `IOSurfaceRef.h` (`IOSurfaceIsInUse` is the system-wide test) |
| No GPU fence crosses into VideoToolbox: no `MTLEvent`/`MTLSharedEvent`/fence in the VideoToolbox, CoreVideo or IOSurface headers; `VTCompressionSessionEncodeFrame` says only "the client should not modify the pixel data after making this call" | headers (grep), `VTCompressionSession.h` |
| `RecommendedParallelizationLimit`: 2 on the M1 Max, 1 on the M2 Pro (minimum subdivision 900 frames on both) | probe; `VTCompressionProperties.h` |
| Encoded slices are deterministic: the decoded frames of a configuration are bit-identical run to run; the stream bytes are not, because one byte of a prefix SEI NAL (type 39) changes per run. The M1 Max and M2 Pro encoders give slightly different streams for the same input (luma PSNR 62.59 vs 62.58 dB) | three runs per path, NAL-level comparison |
| VideoToolbox's own RGB → Y'CbCr conversion uses a different chroma filter or siting from a centre-sited 2×2 box (chroma PSNR against our reference 48 dB, our GPU conversion 61 dB; luma equal within 0.3 dB); it treats half-float RGBA as non-linear R'G'B' under the session's tags (luma 57 dB against the 10-bit reference) | battery `--verify` |
| Where VideoToolbox converts BGRA: not on the GPU as the driver accounts it (`Device Utilization %` unchanged against the '420v' path) and not in the encoder's XPC service (`VTEncoderXPCService` CPU unchanged); it costs this process 0.3–1.1 ms CPU per frame, adds 12–20 ms latency at 1080p and 37–71 ms at 4K, and releases the BGRA surface early. When a GPU restart hit a half-float run, VideoToolbox failed that frame with `kVTPixelTransferNotSupportedErr` (−12905), a hint that its conversion depends on the GPU after all | timed runs (section 2); `VTErrors.h`; the engine that converts was not identified |

## 7. Reproduce

M1 Max (scratch outside the repository; shaders via the shared build script):

```
source ~/.local/share/palladion-s3/env.sh && cd ~/.local/share/palladion-s3
S3_OUT=out-enc-mac S3_BUILD=build-enc-mac S3_SHADER_ARGS="--only spirv,metal" <repo>/spikes/s3/tools/mac.sh true   # shaders + s3
<repo>/spikes/s3/encode/mac/build.sh build-enc-mac/enc                                                             # s3enc
./build-enc-mac/enc/s3enc probe [--size 3840x2160]
<repo>/spikes/s3/encode/mac/battery.sh ./build-enc-mac/enc/s3enc out-enc-mac w3d.bin enc-mac/bat                  # debug layer; ends "BATTERY: 48 as expected, 0 unexpected" on both Macs
LOCK=~/.local/share/palladion-spikes/measure <repo>/spikes/s3/encode/mac/timing.sh ./build-enc-mac/enc/s3enc out-enc-mac w3d.bin enc-mac/timing_m1max all
python3 <repo>/spikes/s3/encode/mac/agg.py enc-mac/timing_m1max/timing.log
```

M2 Pro (`mini`, no cmake, no lock): `rsync -a spikes/s3/ mini:s3-enc-mac/src/`, the compiled `out-enc-mac/metal/` to
`~/s3-enc-mac/out/metal/`, `w3d.bin` to `~/s3-enc-mac/`; then `src/encode/mac/build.sh build` and the same battery and
timing commands with `LOCK=~/s3-enc-mac/quiet.sh` (waits until no other S3 run is active before each configuration).

One configuration by hand, e.g. the zero-copy GPU-converted 4K path end to end, checked:
`s3enc run --shader-dir out-enc-mac --list w3d.bin --source w3d --path yuv8 --size 3840x2160 --frames 24 --handoff sync --check-surface --out x.hevc --verify`.

First-round frames unchanged by the renderer edit (M1 Max, debug layer, five runs each): `s3 render --technique abuf
--frames 60:1:1` → image `7b4b6f29616e0cbe`, entity `8763f1998ffa9d88`; `--technique peel` → `f6858730efc99f74`, the
first round's hashes; `s3 fixtures --technique abuf,peel`: 12 of 12 pass, 0 errors.

## 8. What failed, what is open, what was not verified

- **'&xv0' (lossless-compressed packed 10-bit) is not renderable**: no Metal pixel format matches its packed layout;
  before the RHI's layout check it rendered garbage without any error. A 10-bit zero-copy master uses 'x420' (or 'RGhA').
- **GPU restarts on both Macs during the timed runs.** Three timed configurations ended with a commit-feedback error
  `MTL4CommandQueueErrorTimeout` ("the workload takes longer to execute than the system allows", `MTL4CommandQueue.h`):
  M1 Max `w3d 1080p rgbaf16 async` and `cheap 4K bgra sync, encoder off`, M2 Pro `cheap 1080p rgbaf16 async` (where
  VideoToolbox also failed one frame with −12905). They coincide with machine-wide GPU restarts: the M1 Max's
  `IOAccelerator` `recoveryCount` rose from 1 to 7 while this and other sessions ran, and WindowServer's own command
  buffers were aborted with a GPU hang error at one of them (system log, 16:37:04). The commands of this harness are
  sub-millisecond passes plus the renderer's 16–54 ms frames; repeating the three affected configurations six times
  afterwards gave no error and left `recoveryCount` unchanged. The affected rows, and rows whose GPU utilisation showed
  another GPU user, were re-timed (ᴿ in sections 2 and 3; both versions in section 9). Who hung the GPU was not
  established (the kernel's messages were no longer in the log).
- **The early hand-off race on 4:2:0 surfaces was not caught** (0 of 60 frames wrong): the encoder happened to read
  late. The battery records that control as a race (`ANY`), not as evidence that the rule can be relaxed.
- **Which engine performs VideoToolbox's BGRA → Y'CbCr conversion** was not identified (not the GPU by the driver's
  utilisation counter, not the XPC service's CPU). Its chroma filter and siting are undocumented; that is one more reason
  the renderer converts itself (section 0).
- **Mac timings are provisional** on the M1 Max: other sessions use its GPU between locked runs and during them (the
  lock serialises only measurements), which shows as wide spreads on the W-3d rows and on a few cheap-source rows (GPU
  utilisation above what the run itself uses). The M2 Pro numbers are the cleaner ones; `mini` has no lock, so each
  configuration waited until no other S3 process was running, which does not exclude other GPU users.
- **GPU utilisation** is the driver's machine-wide `Device Utilization %`, sampled every 20 ms; **encoder service CPU**
  sums every `VTEncoderXPCService` process of the user, so another application encoding at the same time would be
  counted (none was seen).
- **Not exercised**: HDR transfer functions and BT.2020 (the conversion here is BT.709 on the prototype's sRGB-encoded
  output, a stand-in until `C4` fixes the view transform and the master's colour), H.264/ProRes, the encoder's
  constant-quality mode, parallel sessions splitting one sequence with `MoreFramesBeforeStart/AfterEnd` (only two
  independent sessions at once were run), `CVMetalTextureCache` (the direct IOSurface import makes it unnecessary),
  multi-pass encoding.
- **Not verified**: that the media engine reads the surface no earlier than `VTCompressionSessionEncodeFrame` (it is
  the documented contract and every correct run is consistent with it); behaviour under memory pressure with
  `IOSurfacePurgeWhenNotInUse` surfaces cached as resident Metal textures (no purge was observed).

## 9. Every timed configuration

Generated by `agg.py` from the timing logs. Columns: fps mean [min–max] over the timed repeats; CPU ms/frame of this
process; encoder service = CPU of `VTEncoderXPCService` per frame; GPU util = driver's machine-wide utilisation; surfaces =
pool high-water mark; per-stage columns mean [min–max] (n = frames). `FAILED` = a backend error during the run (section 8).
Hand-off `sync` = one frame in flight with GPU timestamps; `async d3` = three in flight, no timestamps. Frames per
configuration: cheap 240 (1080p) / 120 (4K), W-3d 120 / 48, each × 3 timed repeats.

#### M1 Max, matrix

##### cheap 1920x1080

| path | hand-off | encode | fps (timed reps) | CPU ms/frame | encoder service ms/frame | GPU util % | surfaces | GPU produce | GPU convert/copy | GPU frame | CPU copy | CPU wait | latency ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| readback | sync | on | 301.7 [301.6-301.9] | 1.05 [1.02-1.07] | 0.32 [0.31-0.32] | 3 [1-6] | 0 | 0.122 [0.026-1.268] (n=696) | 0.068 [0.015-0.391] (n=696) | 0.190 [0.095-1.304] (n=696) | 0.281 [0.202-1.157] (n=696) | 0.590 [0.338-3.253] (n=696) | 44.719 [12.980-53.581] (n=696) |
| readback | async d3 | on | 299.2 [294.0-302.0] | 0.94 [0.91-0.97] | 0.30 [0.29-0.31] | 1 [0-1] | 0 | - | - | - | 0.215 [0.172-0.911] (n=696) | - | 45.064 [13.578-52.869] (n=696) |
| readback | async d3 | off | 3144.2 [3097.8-3181.0] | 0.47 [0.45-0.48] | 0.00 [0.00-0.00] | 73 [57-83] | 0 | - | - | - | 0.258 [0.203-0.574] (n=696) | - | - |
| bgra | sync | on | 301.3 [300.9-301.6] | 0.80 [0.77-0.85] | 0.34 [0.33-0.36] | 1 [0-1] | 5 | 0.091 [0.017-1.283] (n=696) | - | 0.107 [0.034-1.298] (n=696) | - | 0.554 [0.288-4.270] (n=696) | 44.621 [14.598-53.276] (n=696) |
| bgra | async d3 | on | 297.5 [290.1-301.8] | 0.77 [0.73-0.85] | 0.32 [0.31-0.35] | 1 [0-1] | 8 | - | - | - | - | - | 46.485 [13.491-69.994] (n=696) |
| bgra | async d3 | off | 6059.4 [5671.3-6336.1] | 0.15 [0.14-0.16] | 0.00 [0.00-0.00] | 83 [82-84] | 3 | - | - | - | - | - | - |
| bgra+lossless | sync | on | 298.6 [297.8-299.9] | 0.84 [0.82-0.85] | 0.35 [0.35-0.36] | 2 [0-6] | 5 | 0.109 [0.015-1.140] (n=696) | - | 0.127 [0.032-1.192] (n=696) | - | 0.518 [0.274-3.704] (n=696) | 44.681 [12.562-53.804] (n=696) |
| bgra+lossless | async d3 | on | 300.2 [300.0-300.5] | 0.79 [0.75-0.81] | 0.33 [0.32-0.34] | 2 [0-5] | 6 | - | - | - | - | - | 46.389 [13.885-56.209] (n=696) |
| bgra+lossless | async d3 | off | 7057.7 [6998.4-7104.8] | 0.11 [0.11-0.12] | 0.00 [0.00-0.00] | 82 [82-82] | 3 | - | - | - | - | - | - |
| yuv8 | sync | on | 294.0 [286.1-298.3] | 0.46 [0.43-0.51] | 0.31 [0.29-0.33] | 0 [0-1] | 12 | 0.062 [0.019-0.673] (n=696) | 0.255 [0.137-0.853] (n=696) | 0.317 [0.236-0.939] (n=696) | - | 0.775 [0.522-1.392] (n=696) | 33.913 [13.265-41.275] (n=696) |
| yuv8 | async d3 | on | 299.7 [299.4-300.3] | 0.48 [0.44-0.51] | 0.31 [0.29-0.33] | 0 [0-0] | 16 | - | - | - | - | - | 34.874 [17.158-42.239] (n=696) |
| yuv8 | async d3 | off | 3925.1 [3734.0-4051.5] | 0.21 [0.19-0.23] | 0.00 [0.00-0.00] | 69 [56-89] | 3 | - | - | - | - | - | - |
| yuv8+lossless | sync | on | 297.9 [297.2-298.3] | 0.49 [0.47-0.52] | 0.32 [0.31-0.34] | 7 [0-15] | 12 | 0.084 [0.018-1.013] (n=696) | 0.235 [0.078-0.956] (n=696) | 0.319 [0.108-1.264] (n=696) | - | 0.753 [0.401-2.211] (n=696) | 33.929 [12.418-41.514] (n=696) |
| yuv8+lossless | async d3 | on | 298.7 [297.4-299.9] | 0.56 [0.52-0.61] | 0.34 [0.33-0.36] | 0 [0-0] | 16 | - | - | - | - | - | 34.750 [15.895-44.351] (n=696) |
| yuv8+lossless | async d3 | off | 4532.3 [4455.5-4582.2] | 0.17 [0.16-0.18] | 0.00 [0.00-0.00] | 88 [88-88] | 3 | - | - | - | - | - | - |
| yuv10 | sync | on | 285.3 [284.6-286.0] | 0.54 [0.53-0.57] | 0.37 [0.36-0.38] | 0 [0-0] | 12 | 0.060 [0.022-0.214] (n=696) | 0.237 [0.131-0.526] (n=696) | 0.297 [0.244-0.591] (n=696) | - | 0.780 [0.521-1.942] (n=696) | 35.111 [12.304-42.953] (n=696) |
| yuv10 | async d3 | on | 283.0 [279.8-286.6] | 0.64 [0.55-0.69] | 0.41 [0.38-0.43] | 6 [0-13] | 16 | - | - | - | - | - | 35.776 [12.637-48.757] (n=696) |
| yuv10 | async d3 | off | 4100.0 [4040.1-4150.9] | 0.18 [0.17-0.20] | 0.00 [0.00-0.00] | 86 [79-90] | 3 | - | - | - | - | - | - |

##### cheap 3840x2160

| path | hand-off | encode | fps (timed reps) | CPU ms/frame | encoder service ms/frame | GPU util % | surfaces | GPU produce | GPU convert/copy | GPU frame | CPU copy | CPU wait | latency ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| readback | sync | on | 91.3 [90.1-92.0] | 2.62 [2.43-2.92] | 0.80 [0.78-0.85] | 3 [0-8] | 0 | 0.432 [0.148-1.889] (n=336) | 0.222 [0.034-1.109] (n=336) | 0.653 [0.378-2.210] (n=336) | 1.375 [0.712-48.664] (n=336) | 1.298 [0.617-8.475] (n=336) | 137.827 [23.169-172.663] (n=336) |
| readback | async d3 | on | 92.0 [91.6-92.4] | 2.43 [2.34-2.57] | 0.79 [0.77-0.81] | 1 [0-1] | 0 | - | - | - | 1.046 [0.699-18.702] (n=336) | - | 142.271 [39.856-170.197] (n=336) |
| readback | async d3 | off | 860.0 [807.4-922.6] | 1.40 [1.29-1.48] | 0.00 [0.00-0.00] | 21 [18-26] | 0 | - | - | - | 1.067 [0.716-2.265] (n=336) | - | - |
| bgra | sync | on | 92.9 [92.6-93.1] | 1.28 [1.22-1.33] | 0.76 [0.74-0.77] | 0 [0-1] | 6 | 0.329 [0.041-1.137] (n=336) | - | 0.349 [0.074-1.157] (n=336) | - | 0.812 [0.474-3.034] (n=336) | 143.184 [41.511-168.824] (n=336) |
| bgra | async d3 | on | 92.7 [92.6-92.9] | 1.27 [1.23-1.30] | 0.74 [0.74-0.75] | 0 [0-0] | 6 | - | - | - | - | - | 147.473 [47.804-173.456] (n=336) |
| bgra | async d3 | off | 3118.9 [2962.0-3296.2] | 0.23 [0.22-0.23] | 0.00 [0.00-0.00] | 72 [63-88] | 3 | - | - | - | - | - | - |
| bgra+lossless | sync | on | 92.8 [92.8-92.9] | 1.25 [1.23-1.29] | 0.73 [0.72-0.75] | 0 [0-0] | 5 | 0.287 [0.040-0.789] (n=336) | - | 0.308 [0.056-0.830] (n=336) | - | 0.813 [0.399-6.478] (n=336) | 143.560 [42.455-172.049] (n=336) |
| bgra+lossless | async d3 | on | 92.7 [92.5-93.1] | 1.31 [1.27-1.36] | 0.75 [0.74-0.76] | 0 [0-0] | 7 | - | - | - | - | - | 147.401 [47.739-173.625] (n=336) |
| bgra+lossless | async d3 | off | 3251.3 [2111.0-3899.7] | 0.25 [0.24-0.27] | 0.00 [0.00-0.00] | 54 [20-80] | 3 | - | - | - | - | - | - |
| yuv8 | sync | on | 93.0 [92.7-93.1] | 0.73 [0.68-0.76] | 0.73 [0.72-0.74] | 5 [5-5] | 12 | 0.292 [0.073-1.103] (n=336) | 0.706 [0.394-1.519] (n=336) | 0.998 [0.518-1.917] (n=336) | - | 1.485 [0.886-6.018] (n=336) | 108.656 [40.850-131.410] (n=336) |
| yuv8 | async d3 | on | 93.3 [92.7-93.7] | 0.93 [0.83-1.05] | 0.80 [0.78-0.83] | 6 [5-9] | 16 | - | - | - | - | - | 110.120 [46.692-133.298] (n=336) |
| yuv8 | async d3 | off | 1125.2 [566.4-1860.3] | 0.36 [0.30-0.45] | 0.00 [0.00-0.00] | 54 [33-73] | 3 | - | - | - | - | - | - |
| yuv8+lossless | sync | on | 87.2 [83.6-92.2] | 0.99 [0.94-1.06] | 0.85 [0.81-0.90] | 32 [12-61] | 12 | 1.042 [0.040-14.604] (n=336) | 1.150 [0.252-10.002] (n=336) | 2.192 [0.341-17.055] (n=336) | - | 3.032 [0.638-57.758] (n=336) | 104.522 [21.340-136.291] (n=336) |
| yuv8+lossless | async d3 | on | 86.7 [81.4-92.4] | 1.15 [1.07-1.30] | 0.90 [0.86-0.97] | 24 [14-32] | 15 | - | - | - | - | - | 105.121 [19.908-138.602] (n=336) |
| yuv8+lossless | async d3 | off | 2172.5 [2155.8-2194.8] | 0.23 [0.23-0.24] | 0.00 [0.00-0.00] | 90 [88-92] | 3 | - | - | - | - | - | - |
| yuv10 | sync | on | 90.9 [90.6-91.1] | 0.83 [0.81-0.87] | 0.97 [0.95-1.00] | 5 [5-6] | 12 | 0.301 [0.032-1.345] (n=336) | 0.720 [0.368-1.546] (n=336) | 1.021 [0.535-1.866] (n=336) | - | 1.533 [1.133-4.523] (n=336) | 108.895 [36.548-134.708] (n=336) |
| yuv10 | async d3 | on | 92.1 [91.8-92.4] | 0.78 [0.72-0.81] | 0.98 [0.93-1.03] | 5 [3-7] | 16 | - | - | - | - | - | 111.178 [48.335-133.641] (n=336) |
| yuv10 | async d3 | off | 2013.2 [1986.8-2044.5] | 0.24 [0.24-0.25] | 0.00 [0.00-0.00] | 88 [87-89] | 3 | - | - | - | - | - | - |

##### w3d 1920x1080

| path | hand-off | encode | fps (timed reps) | CPU ms/frame | encoder service ms/frame | GPU util % | surfaces | GPU produce | GPU convert/copy | GPU frame | CPU copy | CPU wait | latency ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| readback | sync | on | 54.4 [52.2-55.7] | 2.29 [2.19-2.40] | 0.47 [0.46-0.48] | 91 [89-93] | 0 | 0.289 [0.022-1.629] (n=336) | 0.028 [0.014-0.474] (n=336) | 15.721 [14.276-18.123] (n=336) | 0.320 [0.211-1.743] (n=336) | 0.000 [0.000-0.001] (n=336) | 39.779 [7.980-90.761] (n=336) |
| readback | async d3 | on | 54.5 [54.1-54.8] | 2.60 [2.51-2.72] | 0.59 [0.59-0.59] | 93 [92-93] | 0 | - | - | - | 0.542 [0.229-5.100] (n=336) | - | 40.911 [8.277-99.606] (n=336) |
| bgra | sync | on | 42.4 [39.7-46.6] | 2.50 [2.33-2.63] | 0.69 [0.52-1.03] | 78 [75-84] | 4 | 0.317 [0.097-9.290] (n=336) | - | 15.993 [14.217-42.313] (n=336) | - | 0.000 [0.000-0.050] (n=336) | 45.367 [7.658-148.481] (n=336) |
| bgra | async d3 | on | 51.7 [44.4-55.8] | 1.91 [1.79-1.98] | 0.53 [0.50-0.55] | 96 [94-97] | 4 | - | - | - | - | - | 41.130 [7.995-304.734] (n=336) |
| bgra+lossless | sync | on | 57.7 [56.6-58.6] | 1.68 [1.62-1.73] | 0.43 [0.41-0.44] | 94 [92-94] | 4 | 0.280 [0.041-3.291] (n=336) | - | 15.559 [14.120-18.811] (n=336) | - | 0.000 [0.000-0.001] (n=336) | 38.129 [7.888-92.158] (n=336) |
| bgra+lossless | async d3 | on | 59.5 [57.4-61.4] | 1.81 [1.56-2.18] | 0.50 [0.44-0.60] | 96 [95-97] | 4 | - | - | - | - | - | 37.753 [7.928-72.705] (n=336) |
| yuv8 | sync | on | 49.6 [43.4-53.4] | 1.83 [1.48-2.34] | 0.51 [0.46-0.58] | 88 [80-93] | 6 | 0.264 [0.016-1.187] (n=336) | 0.115 [0.013-1.097] (n=336) | 16.180 [14.447-18.732] (n=336) | - | 0.000 [0.000-0.035] (n=336) | 41.249 [6.788-123.851] (n=336) |
| yuv8 | async d3 | on | 41.6 [38.9-44.5] | 2.04 [1.92-2.10] | 1.04 [0.60-1.89] | 80 [78-81] | 8 | - | - | - | - | - | 49.808 [6.885-258.825] (n=336) |
| yuv8+lossless | sync | on | 51.2 [41.4-56.3] | 1.63 [1.33-2.19] | 0.18 [-0.33-0.43] | 93 [89-94] | 6 | 0.351 [0.042-9.744] (n=336) | 0.136 [0.041-2.374] (n=336) | 16.631 [14.301-32.497] (n=336) | - | 0.000 [0.000-0.003] (n=336) | 39.949 [6.603-102.927] (n=336) |
| yuv8+lossless | async d3 | on | 60.2 [59.7-60.7] | 1.23 [1.20-1.24] | 0.48 [0.47-0.48] | 98 [97-98] | 7 | - | - | - | - | - | 35.908 [6.665-76.064] (n=336) |
| yuv10 | sync | on | 53.6 [52.5-54.9] | 1.45 [1.32-1.63] | 0.49 [0.46-0.53] | 94 [93-94] | 6 | 0.262 [0.018-0.889] (n=336) | 0.125 [0.069-0.795] (n=336) | 16.297 [14.388-19.799] (n=336) | - | 0.000 [0.000-0.001] (n=336) | 38.491 [6.718-79.337] (n=336) |
| yuv10 | async d3 | on | 58.8 [57.5-60.2] | 1.30 [1.27-1.34] | 0.54 [0.54-0.54] | 98 [98-99] | 7 | - | - | - | - | - | 36.572 [6.732-77.051] (n=336) |
| yuv10 (f16 intermediate) | sync | on | 54.4 [52.8-56.1] | 1.54 [1.41-1.64] | 0.52 [0.49-0.55] | 93 [92-94] | 6 | 0.270 [0.035-1.084] (n=336) | 0.117 [0.095-0.543] (n=336) | 16.034 [14.234-20.179] (n=336) | - | 0.000 [0.000-0.001] (n=336) | 37.956 [6.683-73.925] (n=336) |
| yuv10 (f16 intermediate) | async d3 | on | 60.7 [60.4-60.9] | 1.20 [1.17-1.23] | 0.51 [0.51-0.53] | 98 [97-99] | 7 | - | - | - | - | - | 35.571 [6.584-67.032] (n=336) |
| readback | async d3 | off | 56.8 [56.2-57.8] | 1.51 [1.42-1.58] | 0.00 [0.00-0.00] | 97 [96-97] | 0 | - | - | - | 0.349 [0.224-1.470] (n=336) | - | - |
| bgra | async d3 | off | 60.8 [59.5-61.5] | 0.91 [0.89-0.96] | 0.00 [0.00-0.00] | 98 [98-99] | 2 | - | - | - | - | - | - |

##### w3d 3840x2160

| path | hand-off | encode | fps (timed reps) | CPU ms/frame | encoder service ms/frame | GPU util % | surfaces | GPU produce | GPU convert/copy | GPU frame | CPU copy | CPU wait | latency ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| readback | sync | on | 17.4 [17.3-17.5] | 3.80 [3.70-3.95] | 1.24 [1.21-1.27] | 95 [95-95] | 0 | 0.899 [0.727-1.306] (n=120) | 0.109 [0.037-0.147] (n=120) | 52.842 [50.229-61.815] (n=120) | 0.864 [0.701-2.551] (n=120) | 0.000 [0.000-0.000] (n=120) | 116.558 [21.868-221.718] (n=120) |
| readback | async d3 | on | 18.2 [18.1-18.2] | 3.38 [3.36-3.43] | 1.15 [1.13-1.17] | 97 [97-97] | 0 | - | - | - | 1.155 [0.840-2.685] (n=120) | - | 113.223 [21.611-217.463] (n=120) |
| bgra | sync | on | 17.6 [17.5-17.8] | 2.61 [2.55-2.72] | 1.21 [1.15-1.28] | 95 [95-96] | 4 | 0.942 [0.780-1.113] (n=120) | - | 52.645 [50.378-61.993] (n=120) | - | 0.000 [0.000-0.000] (n=120) | 114.998 [21.680-221.687] (n=120) |
| bgra | async d3 | on | 18.1 [18.0-18.2] | 2.54 [2.46-2.61] | 1.23 [1.21-1.25] | 97 [97-97] | 4 | - | - | - | - | - | 113.250 [21.949-215.948] (n=120) |
| bgra+lossless | sync | on | 17.6 [17.5-17.7] | 2.75 [2.71-2.79] | 1.24 [1.21-1.28] | 95 [95-95] | 4 | 0.858 [0.682-1.086] (n=120) | - | 52.610 [50.221-58.887] (n=120) | - | 0.000 [0.000-0.001] (n=120) | 115.053 [21.887-218.023] (n=120) |
| bgra+lossless | async d3 | on | 18.2 [18.1-18.2] | 2.43 [2.34-2.55] | 1.18 [1.17-1.21] | 97 [97-98] | 4 | - | - | - | - | - | 113.247 [21.686-215.583] (n=120) |
| yuv8 | sync | on | 17.4 [17.4-17.4] | 1.84 [1.80-1.89] | 1.13 [1.11-1.17] | 94 [94-94] | 6 | 0.847 [0.631-1.019] (n=120) | 0.285 [0.258-0.296] (n=120) | 52.626 [50.263-56.513] (n=120) | - | 0.000 [0.000-0.000] (n=120) | 111.092 [18.231-209.088] (n=120) |
| yuv8 | async d3 | on | 18.0 [17.9-18.1] | 1.75 [1.73-1.77] | 1.34 [1.34-1.35] | 97 [97-97] | 7 | - | - | - | - | - | 110.462 [18.459-219.750] (n=120) |
| yuv8+lossless | sync | on | 16.7 [16.4-16.9] | 2.43 [2.31-2.64] | 1.34 [1.30-1.40] | 93 [92-93] | 6 | 0.887 [0.582-1.155] (n=120) | 0.295 [0.259-0.348] (n=120) | 53.674 [50.980-63.528] (n=120) | - | 0.000 [0.000-0.001] (n=120) | 114.069 [18.274-221.574] (n=120) |
| yuv8+lossless | async d3 | on | 17.6 [17.4-17.8] | 2.23 [2.17-2.27] | 1.53 [1.52-1.54] | 97 [96-98] | 7 | - | - | - | - | - | 113.153 [18.636-224.461] (n=120) |
| yuv10 | sync | on | 16.9 [16.8-17.1] | 2.30 [2.28-2.34] | 1.70 [1.67-1.73] | 92 [92-93] | 6 | 0.864 [0.701-1.310] (n=120) | 0.303 [0.288-0.507] (n=120) | 53.298 [50.757-75.011] (n=120) | - | 0.000 [0.000-0.001] (n=120) | 112.293 [18.191-218.425] (n=120) |
| yuv10 | async d3 | on | 17.9 [17.6-18.1] | 2.23 [2.16-2.32] | 1.98 [1.96-2.00] | 97 [97-97] | 7 | - | - | - | - | - | 110.802 [18.287-212.295] (n=120) |
| yuv10 (f16 intermediate) | sync | on | 16.6 [16.4-16.9] | 2.60 [2.37-2.85] | 1.74 [1.68-1.81] | 92 [91-94] | 6 | 0.920 [0.735-1.210] (n=120) | 0.314 [0.289-0.364] (n=120) | 53.700 [50.683-74.461] (n=120) | - | 0.000 [0.000-0.011] (n=120) | 113.976 [18.177-240.590] (n=120) |
| yuv10 (f16 intermediate) | async d3 | on | 17.8 [17.8-17.9] | 2.23 [2.15-2.28] | 2.03 [2.00-2.08] | 98 [97-98] | 7 | - | - | - | - | - | 111.411 [18.492-212.933] (n=120) |
| readback | async d3 | off | 17.8 [17.5-18.4] | 2.75 [2.65-2.83] | 0.00 [0.00-0.00] | 99 [99-99] | 0 | - | - | - | 1.261 [0.744-4.626] (n=120) | - | - |
| bgra | async d3 | off | 18.4 [18.3-18.5] | 1.29 [1.23-1.33] | 0.00 [0.00-0.00] | 99 [99-99] | 2 | - | - | - | - | - | - |

#### M1 Max, supplement (half-float surface; synchronous producer ceiling)

##### cheap 1920x1080

| path | hand-off | encode | fps (timed reps) | CPU ms/frame | encoder service ms/frame | GPU util % | surfaces | GPU produce | GPU convert/copy | GPU frame | CPU copy | CPU wait | latency ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| rgbaf16 | sync | on | 284.3 [284.0-284.5] | 0.68 [0.64-0.71] | 0.35 [0.34-0.36] | 1 [0-1] | 5 | 0.131 [0.019-0.556] (n=696) | - | 0.148 [0.035-0.572] (n=696) | - | 0.366 [0.294-1.286] (n=696) | 47.347 [17.077-55.454] (n=696) |
| rgbaf16 | async d3 | on | 282.9 [280.0-284.7] | 0.74 [0.72-0.76] | 0.36 [0.34-0.37] | 1 [1-1] | 8 | - | - | - | - | - | 48.357 [16.343-56.313] (n=696) |
| readback | sync | off | 1023.9 [947.8-1074.0] | 0.54 [0.53-0.55] | 0.00 [0.00-0.00] | 6 [0-14] | 0 | 0.125 [0.012-25.246] (n=696) | 0.080 [0.012-0.269] (n=696) | 0.206 [0.050-25.273] (n=696) | 0.300 [0.215-1.127] (n=696) | 0.559 [0.299-25.469] (n=696) | - |
| bgra | sync | off | 2130.3 [1956.4-2369.5] | 0.18 [0.17-0.20] | 0.00 [0.00-0.00] | 5 [0-14] | 1 | 0.112 [0.013-16.243] (n=696) | - | 0.130 [0.022-16.270] (n=696) | - | 0.395 [0.089-16.531] (n=696) | - |
| yuv8 | sync | off | 1293.5 [1042.5-1469.0] | 0.25 [0.23-0.26] | 0.00 [0.00-0.00] | 18 [12-26] | 1 | 0.111 [0.016-0.887] (n=696) | 0.250 [0.089-1.686] (n=696) | 0.360 [0.111-1.744] (n=696) | - | 0.679 [0.473-6.015] (n=696) | - |

##### cheap 3840x2160

| path | hand-off | encode | fps (timed reps) | CPU ms/frame | encoder service ms/frame | GPU util % | surfaces | GPU produce | GPU convert/copy | GPU frame | CPU copy | CPU wait | latency ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| rgbaf16 | sync | on | 90.3 [88.4-91.2] | 1.29 [1.12-1.58] | 1.08 [1.04-1.15] | 2 [1-5] | 5 | 0.441 [0.043-1.121] (n=336) | - | 0.460 [0.078-1.156] (n=336) | - | 0.932 [0.533-6.063] (n=336) | 145.698 [36.196-175.391] (n=336) |
| rgbaf16 | async d3 | on | 91.2 [91.1-91.3] | 1.35 [1.24-1.52] | 1.10 [1.05-1.16] | 5 [1-13] | 8 | - | - | - | - | - | 149.884 [55.110-179.158] (n=336) |
| readback | sync | off | 536.3 [513.8-550.6] | 1.14 [1.08-1.21] | 0.00 [0.00-0.00] | 1 [0-3] | 0 | 0.355 [0.054-0.592] (n=336) | 0.241 [0.036-0.769] (n=336) | 0.596 [0.267-1.125] (n=336) | 0.821 [0.677-2.261] (n=336) | 0.868 [0.621-2.186] (n=336) | - |
| bgra | sync | off | 1050.4 [364.1-1592.5] | 0.24 [0.19-0.27] | 0.00 [0.00-0.00] | 32 [0-85] | 1 | 0.278 [0.047-0.788] (n=336) | - | 0.297 [0.063-0.831] (n=336) | - | 0.590 [0.411-2.866] (n=336) | - | FAILED

##### w3d 1920x1080

| path | hand-off | encode | fps (timed reps) | CPU ms/frame | encoder service ms/frame | GPU util % | surfaces | GPU produce | GPU convert/copy | GPU frame | CPU copy | CPU wait | latency ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| rgbaf16 | sync | on | 56.6 [55.8-57.4] | 1.83 [1.71-1.94] | 0.52 [0.51-0.53] | 94 [94-94] | 4 | 0.304 [0.019-0.907] (n=336) | - | 15.777 [14.336-34.876] (n=336) | - | 0.000 [0.000-0.002] (n=336) | 37.863 [7.095-84.735] (n=336) |

##### w3d 3840x2160

| path | hand-off | encode | fps (timed reps) | CPU ms/frame | encoder service ms/frame | GPU util % | surfaces | GPU produce | GPU convert/copy | GPU frame | CPU copy | CPU wait | latency ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| rgbaf16 | sync | on | 15.5 [13.4-16.6] | 3.35 [3.00-3.75] | 1.83 [1.72-1.99] | 94 [92-95] | 4 | 1.419 [0.846-12.968] (n=120) | - | 57.580 [50.942-120.930] (n=120) | - | 0.000 [0.000-0.003] (n=120) | 121.835 [18.969-307.486] (n=120) |
| rgbaf16 | async d3 | on | 15.3 [15.2-15.5] | 3.47 [3.29-3.61] | 2.08 [1.99-2.24] | 95 [93-98] | 4 | - | - | - | - | - | 125.170 [19.247-286.181] (n=120) |

#### M1 Max, re-timed (configurations hit by a GPU restart or by another GPU user in the matrix)

##### cheap 3840x2160

| path | hand-off | encode | fps (timed reps) | CPU ms/frame | encoder service ms/frame | GPU util % | surfaces | GPU produce | GPU convert/copy | GPU frame | CPU copy | CPU wait | latency ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| bgra | sync | off | 1215.1 [1132.8-1297.0] | 0.27 [0.26-0.29] | 0.00 [0.00-0.00] | 0 [0-0] | 1 | 0.316 [0.255-0.534] (n=336) | - | 0.336 [0.275-0.554] (n=336) | - | 0.655 [0.481-4.562] (n=336) | - |
| yuv8+lossless | sync | on | 93.0 [92.8-93.3] | 0.72 [0.69-0.75] | 0.71 [0.69-0.74] | 3 [3-4] | 12 | 0.277 [0.089-0.462] (n=336) | 0.675 [0.291-1.019] (n=336) | 0.953 [0.521-1.310] (n=336) | - | 1.456 [0.944-3.634] (n=336) | 108.414 [40.014-130.635] (n=336) |
| yuv8+lossless | async d3 | on | 93.5 [93.4-93.6] | 0.82 [0.75-0.90] | 0.75 [0.73-0.79] | 4 [3-5] | 16 | - | - | - | - | - | 110.734 [49.542-133.673] (n=336) |
| yuv8 | async d3 | off | 1553.4 [1430.6-1761.6] | 0.32 [0.31-0.34] | 0.00 [0.00-0.00] | 72 [61-79] | 3 | - | - | - | - | - | - |

##### w3d 1920x1080

| path | hand-off | encode | fps (timed reps) | CPU ms/frame | encoder service ms/frame | GPU util % | surfaces | GPU produce | GPU convert/copy | GPU frame | CPU copy | CPU wait | latency ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| rgbaf16 | async d3 | on | 58.3 [54.9-60.6] | 1.71 [1.49-1.91] | 0.53 [0.50-0.55] | 94 [90-97] | 4 | - | - | - | - | - | 37.663 [7.087-86.978] (n=336) |
| bgra | sync | on | 57.6 [56.7-58.4] | 1.72 [1.65-1.82] | 0.42 [0.41-0.44] | 93 [93-94] | 4 | 0.284 [0.143-0.503] (n=336) | - | 15.558 [14.190-25.667] (n=336) | - | 0.000 [0.000-0.001] (n=336) | 38.146 [7.992-82.430] (n=336) |
| bgra | async d3 | on | 61.9 [61.8-62.0] | 1.51 [1.47-1.54] | 0.42 [0.41-0.43] | 96 [95-97] | 4 | - | - | - | - | - | 36.433 [7.916-65.470] (n=336) |
| yuv8 | sync | on | 57.2 [57.0-57.4] | 1.30 [1.26-1.32] | 0.41 [0.41-0.42] | 92 [92-93] | 6 | 0.267 [0.132-0.504] (n=336) | 0.110 [0.100-0.534] (n=336) | 15.502 [14.265-17.148] (n=336) | - | 0.000 [0.000-0.001] (n=336) | 36.604 [6.681-67.312] (n=336) |
| yuv8 | async d3 | on | 60.4 [58.8-61.4] | 1.35 [1.20-1.54] | 0.50 [0.48-0.54] | 95 [93-97] | 7 | - | - | - | - | - | 35.758 [6.657-80.252] (n=336) |
| yuv8+lossless | sync | on | 56.6 [56.3-57.0] | 1.40 [1.35-1.47] | 0.44 [0.43-0.46] | 92 [91-92] | 6 | 0.262 [0.049-0.541] (n=336) | 0.107 [0.079-0.281] (n=336) | 15.557 [14.236-16.780] (n=336) | - | 0.000 [0.000-0.001] (n=336) | 37.018 [6.659-79.726] (n=336) |
| readback | sync | on | 57.4 [56.7-58.3] | 2.12 [1.95-2.33] | 0.45 [0.42-0.47] | 92 [91-93] | 0 | 0.271 [0.134-0.494] (n=336) | 0.025 [0.016-0.047] (n=336) | 15.443 [14.217-16.546] (n=336) | 0.284 [0.235-0.718] (n=336) | 0.000 [0.000-0.000] (n=336) | 38.141 [8.020-72.920] (n=336) |
| readback | async d3 | on | 59.3 [58.8-59.6] | 2.17 [2.06-2.32] | 0.51 [0.48-0.52] | 96 [96-97] | 0 | - | - | - | 0.324 [0.219-3.364] (n=336) | - | 37.678 [8.039-70.159] (n=336) |

##### w3d 3840x2160

| path | hand-off | encode | fps (timed reps) | CPU ms/frame | encoder service ms/frame | GPU util % | surfaces | GPU produce | GPU convert/copy | GPU frame | CPU copy | CPU wait | latency ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| rgbaf16 | sync | on | 17.6 [17.6-17.7] | 2.62 [2.55-2.65] | 1.68 [1.61-1.75] | 96 [96-97] | 4 | 1.036 [0.815-1.520] (n=120) | - | 52.987 [50.479-63.595] (n=120) | - | 0.000 [0.000-0.000] (n=120) | 112.546 [18.911-218.201] (n=120) |
| rgbaf16 | async d3 | on | 18.0 [17.8-18.1] | 2.54 [2.41-2.73] | 1.63 [1.60-1.67] | 98 [97-98] | 4 | - | - | - | - | - | 111.405 [19.086-228.453] (n=120) |

#### M2 Pro, matrix

##### cheap 1920x1080

| path | hand-off | encode | fps (timed reps) | CPU ms/frame | encoder service ms/frame | GPU util % | surfaces | GPU produce | GPU convert/copy | GPU frame | CPU copy | CPU wait | latency ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| readback | sync | on | 185.6 [185.3-185.9] | 2.73 [2.54-2.88] | 0.70 [0.66-0.74] | 0 [0-0] | 0 | 0.207 [0.129-0.570] (n=696) | 0.128 [0.068-0.391] (n=696) | 0.335 [0.205-0.699] (n=696) | 0.871 [0.262-8.708] (n=696) | 0.870 [0.001-5.991] (n=696) | 73.775 [23.969-86.976] (n=696) |
| readback | async d3 | on | 186.8 [185.1-188.2] | 2.78 [2.71-2.86] | 0.66 [0.64-0.68] | 0 [0-0] | 0 | - | - | - | 0.978 [0.251-8.293] (n=696) | - | 73.325 [18.557-86.616] (n=696) |
| readback | async d3 | off | 3602.2 [3576.7-3636.1] | 0.41 [0.41-0.41] | 0.00 [0.00-0.00] | 90 [89-91] | 0 | - | - | - | 0.255 [0.162-0.652] (n=696) | - | - |
| bgra | sync | on | 187.5 [186.2-188.8] | 1.73 [1.64-1.86] | 0.64 [0.61-0.70] | 0 [0-0] | 5 | 0.167 [0.023-0.562] (n=696) | - | 0.178 [0.035-1.392] (n=696) | - | 0.658 [0.001-2.200] (n=696) | 73.662 [25.212-86.028] (n=696) |
| bgra | async d3 | on | 185.0 [184.3-185.9] | 1.77 [1.63-1.97] | 0.65 [0.60-0.72] | 1 [0-2] | 8 | - | - | - | - | - | 76.135 [25.561-88.357] (n=696) |
| bgra | async d3 | off | 6898.2 [5961.7-7371.4] | 0.12 [0.10-0.12] | 0.00 [0.00-0.00] | 39 [37-40] | 3 | - | - | - | - | - | - |
| bgra+lossless | sync | on | 189.3 [188.8-189.7] | 1.65 [1.63-1.67] | 0.59 [0.58-0.60] | 0 [0-0] | 5 | 0.154 [0.076-3.041] (n=696) | - | 0.163 [0.080-3.046] (n=696) | - | 0.638 [0.001-3.978] (n=696) | 73.323 [24.193-85.336] (n=696) |
| bgra+lossless | async d3 | on | 188.6 [187.4-189.6] | 1.52 [1.29-1.71] | 0.53 [0.44-0.61] | 0 [0-0] | 7 | - | - | - | - | - | 75.277 [22.734-87.341] (n=696) |
| bgra+lossless | async d3 | off | 7532.6 [7385.1-7623.3] | 0.11 [0.10-0.11] | 0.00 [0.00-0.00] | 83 [81-87] | 3 | - | - | - | - | - | - |
| yuv8 | sync | on | 188.6 [188.0-189.0] | 1.09 [0.94-1.21] | 0.56 [0.49-0.62] | 0 [0-0] | 12 | 0.117 [0.018-0.843] (n=696) | 0.281 [0.132-0.548] (n=696) | 0.398 [0.298-1.008] (n=696) | - | 0.891 [0.000-2.165] (n=696) | 54.621 [18.754-66.507] (n=696) |
| yuv8 | async d3 | on | 189.9 [189.2-190.6] | 0.93 [0.88-0.97] | 0.48 [0.46-0.49] | 0 [0-0] | 16 | - | - | - | - | - | 56.195 [25.380-70.390] (n=696) |
| yuv8 | async d3 | off | 4497.5 [4443.1-4555.9] | 0.18 [0.18-0.18] | 0.00 [0.00-0.00] | 88 [88-89] | 3 | - | - | - | - | - | - |
| yuv8+lossless | sync | on | 188.1 [188.0-188.3] | 0.92 [0.90-0.94] | 0.50 [0.50-0.51] | 0 [0-1] | 12 | 0.108 [0.006-0.895] (n=696) | 0.274 [0.132-0.387] (n=696) | 0.382 [0.146-1.056] (n=696) | - | 0.881 [0.365-1.849] (n=696) | 54.906 [19.462-65.936] (n=696) |
| yuv8+lossless | async d3 | on | 190.2 [189.1-190.7] | 1.16 [1.12-1.22] | 0.60 [0.58-0.62] | 0 [0-0] | 16 | - | - | - | - | - | 56.019 [18.166-66.961] (n=696) |
| yuv8+lossless | async d3 | off | 4560.0 [4549.8-4571.7] | 0.15 [0.14-0.16] | 0.00 [0.00-0.00] | 61 [37-87] | 3 | - | - | - | - | - | - |
| yuv10 | sync | on | 189.0 [187.9-190.1] | 1.25 [1.22-1.28] | 0.69 [0.67-0.70] | 0 [0-0] | 12 | 0.110 [0.006-0.414] (n=696) | 0.286 [0.133-1.319] (n=696) | 0.396 [0.169-1.446] (n=696) | - | 0.939 [0.000-4.023] (n=696) | 53.887 [16.272-65.298] (n=696) |
| yuv10 | async d3 | on | 190.8 [190.7-190.9] | 1.23 [1.22-1.24] | 0.67 [0.67-0.68] | 0 [0-0] | 16 | - | - | - | - | - | 55.557 [25.341-66.303] (n=696) |
| yuv10 | async d3 | off | 4536.3 [4407.2-4647.7] | 0.15 [0.14-0.16] | 0.00 [0.00-0.00] | 90 [90-90] | 3 | - | - | - | - | - | - |

##### cheap 3840x2160

| path | hand-off | encode | fps (timed reps) | CPU ms/frame | encoder service ms/frame | GPU util % | surfaces | GPU produce | GPU convert/copy | GPU frame | CPU copy | CPU wait | latency ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| readback | sync | on | 51.2 [51.0-51.3] | 5.07 [4.84-5.35] | 0.91 [0.89-0.94] | 3 [2-3] | 0 | 0.477 [0.279-2.444] (n=336) | 0.458 [0.202-3.247] (n=336) | 0.935 [0.549-3.692] (n=336) | 3.089 [0.661-11.415] (n=336) | 1.485 [0.001-7.832] (n=336) | 271.175 [81.533-320.337] (n=336) |
| readback | async d3 | on | 51.3 [51.3-51.3] | 4.97 [4.87-5.14] | 0.87 [0.85-0.90] | 2 [1-3] | 0 | - | - | - | 3.043 [0.673-9.180] (n=336) | - | 271.556 [86.749-319.317] (n=336) |
| readback | async d3 | off | 860.5 [818.8-900.7] | 1.27 [1.25-1.31] | 0.00 [0.00-0.00] | 8 [0-11] | 0 | - | - | - | 1.109 [0.642-6.491] (n=336) | - | - |
| bgra | sync | on | 51.0 [50.7-51.2] | 2.67 [2.60-2.78] | 1.01 [0.99-1.03] | 1 [1-1] | 6 | 0.658 [0.404-1.949] (n=336) | - | 0.665 [0.407-1.957] (n=336) | - | 1.190 [0.245-3.367] (n=336) | 273.622 [83.248-320.239] (n=336) |
| bgra | async d3 | on | 50.9 [50.6-51.2] | 2.64 [2.41-2.93] | 0.98 [0.89-1.12] | 1 [1-1] | 8 | - | - | - | - | - | 278.947 [88.904-326.326] (n=336) |
| bgra | async d3 | off | 1982.0 [1903.2-2135.1] | 0.29 [0.23-0.32] | 0.00 [0.00-0.00] | 78 [53-94] | 3 | - | - | - | - | - | - |
| bgra+lossless | sync | on | 51.2 [50.9-51.3] | 2.53 [2.35-2.83] | 0.93 [0.87-1.05] | 1 [0-2] | 5 | 0.465 [0.201-1.312] (n=336) | - | 0.480 [0.205-2.199] (n=336) | - | 1.043 [0.367-4.798] (n=336) | 274.064 [92.397-320.128] (n=336) |
| bgra+lossless | async d3 | on | 50.9 [50.8-51.2] | 2.59 [2.37-2.81] | 0.97 [0.88-1.05] | 1 [0-1] | 8 | - | - | - | - | - | 279.165 [88.885-325.039] (n=336) |
| bgra+lossless | async d3 | off | 2874.2 [2520.6-3150.7] | 0.22 [0.18-0.29] | 0.00 [0.00-0.00] | 83 [81-86] | 3 | - | - | - | - | - | - |
| yuv8 | sync | on | 51.1 [50.9-51.2] | 1.49 [1.43-1.53] | 0.87 [0.85-0.89] | 3 [3-4] | 12 | 0.394 [0.191-2.218] (n=336) | 0.834 [0.491-4.579] (n=336) | 1.228 [0.682-4.998] (n=336) | - | 1.839 [0.875-6.252] (n=336) | 204.760 [78.213-246.635] (n=336) |
| yuv8 | async d3 | on | 51.4 [51.3-51.6] | 1.58 [1.43-1.68] | 0.94 [0.90-0.98] | 3 [2-3] | 16 | - | - | - | - | - | 207.896 [96.111-251.916] (n=336) |
| yuv8 | async d3 | off | 1361.7 [1322.6-1434.2] | 0.28 [0.27-0.29] | 0.00 [0.00-0.00] | 89 [80-94] | 3 | - | - | - | - | - | - |
| yuv8+lossless | sync | on | 50.9 [50.7-51.2] | 1.59 [1.55-1.65] | 1.01 [0.93-1.06] | 3 [2-4] | 12 | 0.489 [0.198-1.594] (n=336) | 0.783 [0.486-1.412] (n=336) | 1.273 [0.688-2.287] (n=336) | - | 1.851 [0.558-3.450] (n=336) | 205.455 [83.206-246.821] (n=336) |
| yuv8+lossless | async d3 | on | 51.4 [51.4-51.5] | 1.44 [1.38-1.48] | 0.86 [0.82-0.89] | 4 [2-6] | 16 | - | - | - | - | - | 207.812 [94.572-248.660] (n=336) |
| yuv8+lossless | async d3 | off | 1534.8 [1395.1-1633.9] | 0.28 [0.24-0.35] | 0.00 [0.00-0.00] | 87 [78-92] | 3 | - | - | - | - | - | - |
| yuv10 | sync | on | 51.6 [51.4-51.8] | 1.47 [1.37-1.65] | 1.06 [1.00-1.12] | 4 [3-5] | 12 | 0.400 [0.193-1.745] (n=336) | 0.837 [0.516-3.005] (n=336) | 1.237 [0.713-3.600] (n=336) | - | 1.857 [1.027-5.270] (n=336) | 202.070 [80.703-242.517] (n=336) |
| yuv10 | async d3 | on | 52.2 [52.1-52.2] | 1.42 [1.41-1.44] | 0.97 [0.96-0.98] | 4 [3-4] | 16 | - | - | - | - | - | 204.525 [93.378-244.248] (n=336) |
| yuv10 | async d3 | off | 1197.6 [900.3-1373.7] | 0.38 [0.27-0.55] | 0.00 [0.00-0.00] | 86 [74-93] | 3 | - | - | - | - | - | - |

##### w3d 1920x1080

| path | hand-off | encode | fps (timed reps) | CPU ms/frame | encoder service ms/frame | GPU util % | surfaces | GPU produce | GPU convert/copy | GPU frame | CPU copy | CPU wait | latency ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| readback | sync | on | 53.0 [50.3-57.6] | 3.46 [1.79-5.21] | 0.58 [0.31-0.83] | 89 [86-95] | 0 | 0.510 [0.376-0.844] (n=336) | 0.045 [0.003-0.181] (n=336) | 15.691 [14.458-17.682] (n=336) | 0.575 [0.226-6.841] (n=336) | 0.000 [0.000-0.001] (n=336) | 46.225 [10.100-98.213] (n=336) |
| readback | async d3 | on | 59.0 [58.8-59.1] | 4.36 [3.81-4.79] | 0.77 [0.68-0.84] | 96 [95-96] | 0 | - | - | - | 1.128 [0.345-6.815] (n=336) | - | 43.641 [10.806-76.460] (n=336) |
| bgra | sync | on | 56.9 [55.7-57.7] | 2.22 [1.68-2.68] | 0.43 [0.34-0.50] | 94 [92-97] | 4 | 0.541 [0.445-0.671] (n=336) | - | 15.670 [14.509-17.016] (n=336) | - | 0.000 [0.000-0.001] (n=336) | 43.845 [10.113-82.849] (n=336) |
| bgra | async d3 | on | 59.6 [59.1-60.1] | 3.33 [2.00-4.14] | 0.69 [0.43-0.84] | 96 [95-97] | 4 | - | - | - | - | - | 43.482 [10.144-76.850] (n=336) |
| bgra+lossless | sync | on | 56.3 [53.5-57.7] | 1.81 [1.54-2.00] | 0.38 [0.32-0.45] | 94 [91-95] | 4 | 0.487 [0.388-0.744] (n=336) | - | 15.777 [14.451-19.381] (n=336) | - | 0.000 [0.000-0.000] (n=336) | 43.985 [10.035-80.863] (n=336) |
| bgra+lossless | async d3 | on | 60.5 [59.4-61.8] | 2.42 [0.99-3.84] | 0.50 [0.21-0.76] | 97 [95-99] | 4 | - | - | - | - | - | 42.623 [10.102-78.318] (n=336) |
| yuv8 | sync | on | 56.2 [55.8-56.5] | 1.33 [1.19-1.59] | 0.30 [0.28-0.36] | 95 [93-96] | 6 | 0.491 [0.364-0.975] (n=336) | 0.097 [0.083-0.188] (n=336) | 15.918 [14.518-21.220] (n=336) | - | 0.000 [0.000-0.011] (n=336) | 42.700 [9.080-84.308] (n=336) |
| yuv8 | async d3 | on | 59.4 [59.0-59.8] | 2.82 [2.19-3.39] | 0.80 [0.67-0.93] | 95 [94-96] | 7 | - | - | - | - | - | 42.079 [9.024-75.337] (n=336) |
| yuv8+lossless | sync | on | 56.7 [56.1-57.5] | 1.21 [0.99-1.33] | 0.27 [0.22-0.31] | 94 [92-96] | 6 | 0.492 [0.360-5.375] (n=336) | 0.102 [0.094-1.121] (n=336) | 15.895 [14.340-22.492] (n=336) | - | 0.000 [0.000-0.000] (n=336) | 42.251 [9.098-78.758] (n=336) |
| yuv8+lossless | async d3 | on | 60.3 [59.9-60.6] | 1.50 [0.87-2.02] | 0.45 [0.28-0.56] | 97 [96-99] | 7 | - | - | - | - | - | 41.298 [9.078-74.683] (n=336) |
| yuv10 | sync | on | 58.0 [56.6-58.7] | 1.03 [0.95-1.19] | 0.25 [0.22-0.30] | 95 [95-95] | 6 | 0.448 [0.370-0.669] (n=336) | 0.105 [0.093-0.215] (n=336) | 15.578 [14.414-18.207] (n=336) | - | 0.000 [0.000-0.000] (n=336) | 41.806 [9.079-75.800] (n=336) |
| yuv10 | async d3 | on | 58.2 [57.6-58.7] | 2.40 [2.15-2.59] | 0.73 [0.68-0.78] | 95 [95-96] | 7 | - | - | - | - | - | 42.688 [8.968-77.780] (n=336) |
| yuv10 (f16 intermediate) | sync | on | 56.5 [53.4-58.3] | 1.44 [1.02-2.16] | 0.34 [0.24-0.53] | 93 [91-95] | 6 | 0.477 [0.356-3.381] (n=336) | 0.110 [0.095-0.270] (n=336) | 15.680 [14.466-19.235] (n=336) | - | 0.000 [0.000-0.000] (n=336) | 42.460 [9.004-82.080] (n=336) |
| yuv10 (f16 intermediate) | async d3 | on | 59.1 [58.2-59.8] | 1.71 [1.01-2.06] | 0.54 [0.37-0.65] | 97 [96-99] | 7 | - | - | - | - | - | 42.042 [9.066-76.330] (n=336) |
| readback | async d3 | off | 61.4 [60.8-61.9] | 1.02 [0.92-1.16] | 0.00 [0.00-0.00] | 98 [97-99] | 0 | - | - | - | 0.313 [0.242-2.021] (n=336) | - | - |
| bgra | async d3 | off | 60.7 [60.3-61.0] | 0.79 [0.72-0.86] | 0.00 [0.00-0.00] | 98 [97-99] | 2 | - | - | - | - | - | - |

##### w3d 3840x2160

| path | hand-off | encode | fps (timed reps) | CPU ms/frame | encoder service ms/frame | GPU util % | surfaces | GPU produce | GPU convert/copy | GPU frame | CPU copy | CPU wait | latency ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| readback | sync | on | 17.2 [16.9-17.6] | 3.72 [3.14-4.45] | 0.94 [0.82-1.05] | 93 [92-93] | 0 | 1.689 [1.504-2.341] (n=120) | 0.191 [0.027-0.268] (n=120) | 52.211 [49.114-59.676] (n=120) | 0.815 [0.643-5.203] (n=120) | 0.000 [0.000-0.000] (n=120) | 141.596 [34.779-254.507] (n=120) |
| readback | async d3 | on | 18.0 [17.9-18.1] | 7.63 [6.17-8.53] | 1.30 [1.16-1.39] | 95 [95-96] | 0 | - | - | - | 3.297 [0.661-8.726] (n=120) | - | 140.024 [34.799-249.623] (n=120) |
| bgra | sync | on | 17.5 [17.4-17.6] | 2.88 [2.46-3.15] | 1.02 [0.90-1.11] | 95 [94-95] | 4 | 1.832 [1.690-2.534] (n=120) | - | 51.903 [49.112-58.819] (n=120) | - | 0.000 [0.000-0.000] (n=120) | 139.985 [34.909-254.339] (n=120) |
| bgra | async d3 | on | 17.8 [17.8-17.8] | 3.18 [3.04-3.40] | 1.05 [1.01-1.09] | 96 [96-97] | 4 | - | - | - | - | - | 139.945 [34.729-251.674] (n=120) |
| bgra+lossless | sync | on | 17.3 [17.1-17.4] | 3.30 [3.18-3.41] | 1.06 [1.02-1.12] | 95 [94-96] | 4 | 1.682 [1.483-2.208] (n=120) | - | 52.129 [49.176-60.086] (n=120) | - | 0.000 [0.000-0.000] (n=120) | 140.838 [34.883-251.068] (n=120) |
| bgra+lossless | async d3 | on | 17.8 [17.7-17.9] | 3.60 [3.21-4.10] | 0.65 [-0.35-1.27] | 96 [96-96] | 4 | - | - | - | - | - | 140.448 [34.883-250.868] (n=120) |
| yuv8 | sync | on | 17.4 [17.1-17.5] | 1.93 [1.91-1.95] | 0.95 [0.87-1.06] | 93 [92-93] | 6 | 1.635 [1.475-2.001] (n=120) | 0.366 [0.358-0.435] (n=120) | 51.871 [49.373-57.974] (n=120) | - | 0.000 [0.000-0.001] (n=120) | 136.173 [31.650-246.476] (n=120) |
| yuv8 | async d3 | on | 18.3 [18.2-18.3] | 2.21 [1.86-2.44] | 1.09 [0.96-1.22] | 96 [96-96] | 7 | - | - | - | - | - | 134.498 [31.660-233.399] (n=120) |
| yuv8+lossless | sync | on | 17.5 [17.5-17.6] | 1.96 [1.69-2.44] | 1.02 [0.98-1.04] | 93 [92-94] | 6 | 1.562 [1.485-1.734] (n=120) | 0.358 [0.348-0.380] (n=120) | 51.203 [49.181-53.406] (n=120) | - | 0.000 [0.000-0.000] (n=120) | 134.693 [31.615-236.195] (n=120) |
| yuv8+lossless | async d3 | on | 18.2 [17.9-18.4] | 2.40 [2.22-2.73] | 1.21 [1.09-1.39] | 96 [96-97] | 7 | - | - | - | - | - | 134.798 [31.671-238.012] (n=120) |
| yuv10 | sync | on | 17.2 [17.0-17.4] | 2.04 [1.74-2.24] | 1.23 [1.15-1.35] | 93 [92-93] | 6 | 1.633 [1.452-2.040] (n=120) | 0.402 [0.384-1.042] (n=120) | 51.805 [49.324-56.558] (n=120) | - | 0.000 [0.000-0.000] (n=120) | 136.009 [30.972-244.319] (n=120) |
| yuv10 | async d3 | on | 18.2 [18.2-18.3] | 2.27 [2.15-2.35] | 1.26 [1.23-1.29] | 96 [96-97] | 7 | - | - | - | - | - | 134.457 [31.369-235.389] (n=120) |
| yuv10 (f16 intermediate) | sync | on | 17.3 [17.2-17.4] | 2.14 [1.76-2.89] | 1.29 [1.16-1.45] | 92 [91-94] | 6 | 1.603 [1.501-1.794] (n=120) | 0.406 [0.396-0.520] (n=120) | 51.518 [49.369-57.793] (n=120) | - | 0.000 [0.000-0.000] (n=120) | 135.266 [31.027-240.861] (n=120) |
| yuv10 (f16 intermediate) | async d3 | on | 17.9 [17.8-18.1] | 2.39 [1.98-2.60] | 1.29 [1.02-1.44] | 97 [96-97] | 7 | - | - | - | - | - | 136.148 [31.311-246.418] (n=120) |
| readback | async d3 | off | 18.4 [18.4-18.5] | 2.54 [2.48-2.60] | 0.00 [0.00-0.00] | 99 [99-99] | 0 | - | - | - | 1.363 [0.744-3.571] (n=120) | - | - |
| bgra | async d3 | off | 19.0 [19.0-19.1] | 0.76 [0.73-0.80] | 0.00 [0.00-0.00] | 100 [99-100] | 2 | - | - | - | - | - | - |

#### M2 Pro, supplement

##### cheap 1920x1080

| path | hand-off | encode | fps (timed reps) | CPU ms/frame | encoder service ms/frame | GPU util % | surfaces | GPU produce | GPU convert/copy | GPU frame | CPU copy | CPU wait | latency ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| rgbaf16 | sync | on | 187.1 [186.4-187.8] | 1.85 [1.75-1.91] | 0.72 [0.68-0.75] | 97 [92-99] | 5 | 2.645 [0.068-11.841] (n=696) | - | 2.651 [0.086-11.848] (n=696) | - | 2.899 [0.259-12.408] (n=696) | 68.348 [11.675-85.389] (n=696) |
| rgbaf16 | async d3 | on | 171.5 [139.1-188.4] | 1.72 [1.62-1.84] | 0.68 [0.62-0.74] | 67 [63-70] | 8 | - | - | - | - | - | 73.795 [-451.261-538.535] (n=696) | FAILED
| readback | sync | off | 1375.7 [969.0-1612.9] | 0.45 [0.32-0.65] | 0.00 [0.00-0.00] | 0 [0-0] | 0 | 0.094 [0.003-0.331] (n=696) | 0.070 [0.003-0.287] (n=696) | 0.164 [0.057-0.451] (n=696) | 0.266 [0.200-1.390] (n=696) | 0.432 [0.107-2.134] (n=696) | - |
| bgra | sync | off | 3588.0 [3547.6-3642.0] | 0.08 [0.08-0.08] | 0.00 [0.00-0.00] | 92 [91-93] | 1 | 0.024 [0.003-0.225] (n=696) | - | 0.028 [0.005-0.231] (n=696) | - | 0.249 [0.164-0.757] (n=696) | - |
| yuv8 | sync | off | 2858.1 [2811.9-2914.5] | 0.15 [0.13-0.16] | 0.00 [0.00-0.00] | 92 [91-94] | 1 | 0.073 [0.003-0.280] (n=696) | 0.090 [0.003-0.249] (n=696) | 0.163 [0.095-0.379] (n=696) | - | 0.311 [0.267-0.547] (n=696) | - |

##### cheap 3840x2160

| path | hand-off | encode | fps (timed reps) | CPU ms/frame | encoder service ms/frame | GPU util % | surfaces | GPU produce | GPU convert/copy | GPU frame | CPU copy | CPU wait | latency ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| rgbaf16 | sync | on | 51.5 [51.2-51.8] | 7.59 [4.18-9.30] | 0.94 [0.74-1.26] | 68 [11-99] | 5 | 3.754 [0.527-26.794] (n=336) | - | 3.759 [0.530-26.798] (n=336) | - | 4.657 [0.766-36.761] (n=336) | 260.940 [63.908-318.273] (n=336) |
| rgbaf16 | async d3 | on | 51.5 [51.3-51.7] | 3.74 [3.64-3.79] | 1.32 [1.30-1.35] | 3 [3-4] | 7 | - | - | - | - | - | 276.522 [93.420-321.217] (n=336) |
| readback | sync | off | 662.3 [587.4-702.4] | 0.91 [0.86-0.99] | 0.00 [0.00-0.00] | 2 [0-5] | 0 | 0.297 [0.266-1.169] (n=336) | 0.228 [0.189-0.383] (n=336) | 0.525 [0.475-1.380] (n=336) | 0.689 [0.630-1.490] (n=336) | 0.760 [0.641-1.657] (n=336) | - |
| bgra | sync | off | 1456.1 [1407.6-1526.6] | 0.18 [0.16-0.21] | 0.00 [0.00-0.00] | 84 [82-89] | 1 | 0.411 [0.192-3.860] (n=336) | - | 0.414 [0.194-3.863] (n=336) | - | 0.656 [0.534-5.680] (n=336) | - |
| yuv8 | sync | off | 987.4 [903.8-1079.5] | 0.40 [0.24-0.51] | 0.00 [0.00-0.00] | 58 [0-89] | 1 | 0.292 [0.003-7.193] (n=336) | 0.360 [0.157-0.385] (n=336) | 0.651 [0.363-7.565] (n=336) | - | 0.905 [0.485-9.200] (n=336) | - |

##### w3d 1920x1080

| path | hand-off | encode | fps (timed reps) | CPU ms/frame | encoder service ms/frame | GPU util % | surfaces | GPU produce | GPU convert/copy | GPU frame | CPU copy | CPU wait | latency ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| rgbaf16 | sync | on | 56.4 [54.0-58.7] | 3.08 [1.64-4.68] | 0.59 [0.32-0.89] | 93 [89-96] | 4 | 0.563 [0.472-2.757] (n=336) | - | 15.507 [14.412-17.988] (n=336) | - | 0.000 [0.000-0.001] (n=336) | 44.043 [9.475-81.546] (n=336) |
| rgbaf16 | async d3 | on | 59.5 [59.4-59.6] | 3.54 [2.91-3.99] | 0.76 [0.66-0.84] | 96 [96-96] | 4 | - | - | - | - | - | 43.205 [9.505-82.390] (n=336) |

##### w3d 3840x2160

| path | hand-off | encode | fps (timed reps) | CPU ms/frame | encoder service ms/frame | GPU util % | surfaces | GPU produce | GPU convert/copy | GPU frame | CPU copy | CPU wait | latency ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| rgbaf16 | sync | on | 17.8 [17.7-17.8] | 2.72 [2.62-2.84] | 0.90 [0.89-0.91] | 96 [95-96] | 4 | 1.974 [1.895-2.131] (n=120) | - | 51.345 [49.380-53.436] (n=120) | - | 0.000 [0.000-0.000] (n=120) | 137.361 [32.137-239.496] (n=120) |
| rgbaf16 | async d3 | on | 18.1 [18.0-18.2] | 4.73 [2.90-6.39] | 1.35 [1.06-1.56] | 96 [96-96] | 4 | - | - | - | - | - | 137.950 [32.098-239.615] (n=120) |

#### M2 Pro, re-timed

##### cheap 1920x1080

| path | hand-off | encode | fps (timed reps) | CPU ms/frame | encoder service ms/frame | GPU util % | surfaces | GPU produce | GPU convert/copy | GPU frame | CPU copy | CPU wait | latency ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| rgbaf16 | sync | on | 184.8 [183.0-187.1] | 1.87 [1.74-1.99] | 0.72 [0.69-0.76] | 0 [0-0] | 6 | 0.302 [0.155-0.814] (n=696) | - | 0.311 [0.163-0.901] (n=696) | - | 0.554 [0.001-2.009] (n=696) | 74.349 [24.494-86.904] (n=696) |
| rgbaf16 | async d3 | on | 183.9 [183.7-184.0] | 1.95 [1.89-2.06] | 0.74 [0.72-0.77] | 0 [0-0] | 8 | - | - | - | - | - | 76.346 [24.274-88.767] (n=696) |

##### cheap 3840x2160

| path | hand-off | encode | fps (timed reps) | CPU ms/frame | encoder service ms/frame | GPU util % | surfaces | GPU produce | GPU convert/copy | GPU frame | CPU copy | CPU wait | latency ms |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| rgbaf16 | sync | on | 51.6 [51.5-51.8] | 3.42 [3.01-3.92] | 1.28 [1.20-1.36] | 3 [2-3] | 6 | 0.831 [0.503-1.274] (n=336) | - | 0.837 [0.510-1.278] (n=336) | - | 1.289 [0.493-2.388] (n=336) | 271.904 [94.732-318.411] (n=336) |

Packages installed: none (ffmpeg 8 from Homebrew was already present on both Macs and is only used to decode for the
check). Scratch: `~/.local/share/palladion-s3/enc-mac/` and `build-enc-mac/`, `out-enc-mac/` on the M1 Max;
`~/s3-enc-mac/` on `mini`.
