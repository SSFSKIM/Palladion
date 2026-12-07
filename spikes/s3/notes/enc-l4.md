# enc-l4 — zero-copy video encode on the NVIDIA L4

Follow-up round of S3, bullet "Zero-copy encode". Branch `spike/s3-enc-l4`. Every number below is from the L4
(`palladion-l4`: NVIDIA L4, driver 580.196.07, Vulkan 1.4.312, NVENC API 13.0, 2 NVENC engines) unless marked otherwise.
Timed runs: validation off, each run under `flock ~/locks/measure`, first repeat discarded, mean [min–max] over the
timed repeats. Raw data: [`enc-l4-data/l4-stats.jsonl`](enc-l4-data/l4-stats.jsonl) (one JSON object per run) and
[`enc-l4-data/l4-summary.log`](enc-l4-data/l4-summary.log), from the campaign of 2026-12-07 01:05–01:17 UTC.

## 0. Verdicts

| Question | Verdict |
|---|---|
| Hand-off | **Vulkan external memory → CUDA → NVENC**, NV12 written by our GPU pass straight into the exported buffer. Exact (decoded frames match their sources, order and staleness checked), zero validation errors, no CPU copy, 0.02 MB/frame of PCIe traffic. |
| Against readback | Pre-rendered frames, one session: **1.08× / 1.09×** (HEVC / AV1) the NV12 readback path at 1080p, **1.15× / 1.15×** at 4K. Against the first round's RGBA readback: **1.14× / 1.15×** at 1080p, **2.7× / 2.9×** at 4K. CPU per frame: 0.16–0.28 ms against 0.45–1.4 (NV12 readback) and 0.8–4.9 ms (RGBA readback). With both engines busy (2 sessions, 1080p): **1.23× / 1.16×** the NV12 readback. |
| End to end (`W-3d`, abufpix, 1 step) | 139.4 / 140.1 fps at 1080p against 93.9 / 90.4 for the first round's readback + NVENC (**1.48× / 1.55×**) and 103.4 for the renderer alone with its readback. At 4K the renderer is the bottleneck: zero-copy 46.9 / 48.1, NV12 readback 48.9 / 44.0, RGBA readback 29.0 / 25.8. |
| (b) CUDA/NVENC or (c) Vulkan Video | Both work exactly on the L4. **(b) is faster**: HEVC 4.1× at 1080p (1,659 against 401 fps with both engines busy) and 4.4× at 4K (441 against 100); AV1 1.12–1.15×. HEVC through Vulkan Video is the driver's limit (4.8 ms/frame per engine, FFmpeg's `hevc_vulkan` the same). **(c) is simpler to keep correct**: one API, and synchronization validation sees both sides of the hand-off. In (b) a missing wait corrupts frames silently (shown below), so the decode-and-compare check has to be a standing gate. |
| Synchronization | Vulkan: the writing submission ends with a queue-family release to `VK_QUEUE_FAMILY_EXTERNAL`; the frame's `SubmitSerial` is the value of the exported timeline semaphore. CUDA: `cuWaitExternalSemaphoresAsync(timeline, serial)` on the stream NVENC is ordered on (GPU-side, no CPU wait). Reuse after `NvEncLockBitstream` has returned that frame and its input is unmapped; the next writing submission starts with the acquire. Without the wait, 84–90 of 120 frames come out stale or garbage (94–100 order failures, three runs), and no API reports an error. |
| RHI | Five additions to `rhi.h`, all used by the harness (section 9): `kBufExport`, `Device::exportMemory`, `Device::exportTimeline`, `CommandEncoder::handOff`/`takeBack`, `Caps::deviceUUID`. The encoder takes an **NV12 buffer** with a 256-byte pitch, not a texture. Vulkan Video adds `Device::createVideoEncoder` and `kBufVideoSrc`. |
| Chunks | The L4 accepts 4 NVENC sessions and 4 Vulkan Video sessions. Two sessions saturate its 2 engines: NVENC 1080p HEVC 897 → 1,659 → 1,621 fps for N = 1, 2, 4; AV1 965 → 1,829 → 1,822. At 4K one session already uses both engines (implicit split-frame encoding), so chunks add nothing. Vulkan Video scales only with **one `VkQueue` per session: one queue runs on one engine**. |

## 1. What was built

| Part | Where |
|---|---|
| RHI seams (export, hand-off, video encoder) | `spikes/s3/rhi/rhi.h`, `rhi/vulkan/rhi_vk.cpp`, `rhi/vulkan/rhi_vk_internal.h` |
| Vulkan Video encoder, H.265 Main and AV1 Main, 8-bit 4:2:0 | `rhi/vulkan/rhi_vk_video.cpp` (951 lines), self-test `encode/linux/vv_selftest.cpp` (`s3vvtest`) |
| R'G'B' → Y'CbCr 4:2:0 pass (BT.709, limited range, 2×2 mean chroma) | `shaders/nv12.slang` (`csToNv12`) |
| NVENC through CUDA, run-time loaded (nv-codec-headers), NVML sampling | `encode/linux/nvenc.{h,cpp}` |
| Harness: paths, sources, sessions, verify, stats | `encode/linux/s3enc.cpp` (`s3enc`) |
| Renderer hook: the final submission records the hand-off instead of the readbacks | `renderer/renderer.{h,cpp}` (`RenderOptions::encodeHook`, off by default) |
| Scripts | `encode/linux/{setup,battery,timing,run_all}.sh`; `tools/l4.sh` takes `S3_L4_HOST` |

First-round output is unchanged with the hook off: `W-3d` frame 60 with abufpix has the same image and entity hashes
(`e7486ef3b1d6594f`, `8763f1998ffa9d88`) as the first-round binary, and `s3 fixtures` passes 12 of 12 with validation on.

## 2. Paths compared

| Path | Per frame |
|---|---|
| `rb-rgba` | the first round's path: RGBA8 copied to a host-visible buffer, the CPU waits, copies it into an NVENC input buffer (`NvEncLockInputBuffer`); NVENC converts RGB to Y'CbCr itself (on CUDA) |
| `rb-nv12` | our NV12 pass into a device buffer, copied to a host-visible buffer, CPU wait and copy into an NVENC input buffer |
| `zc-rgba` | RGBA8 copied (GPU) into an exported buffer imported into CUDA and registered with NVENC as `ABGR` |
| `zc-nv12` | our NV12 pass writes the exported buffer, registered with NVENC as `NV12` |
| `vv` | our NV12 pass writes a `kBufVideoSrc` buffer; the encoder copies its planes into its source picture and encodes, on the encode queue |
| `none` | no encoder: the renderer alone with its first-round readback (the end-to-end baseline) |

Sources: **cheap** = 24 distinct `W-3d` frames rendered once and kept on the GPU, so the per-frame work is only the
hand-off; **w3d** = the real renderer, one frame per encoded frame. Encoder settings everywhere: I and P frames only,
GOP 60, constant QP (HEVC QP 22, AV1 qindex 96), NVENC preset P1 with high-quality tuning. Two threads: one renders
and submits into 4 slots, one per session hands frames to the encoder, keeps 3 queued and collects the oldest.

## 3. Synchronization

| `--sync` (zc-nv12, GPU work delayed about 4 ms behind each submission) | Verify | Hand-off CPU per frame | fps |
|---|---|---|---|
| none | **FAIL**: 84–90 of 120 frames below 35 dB (Y down to 7.7), 94–100 order failures (three runs) | 0.05 ms | 394 |
| sem: wait on the stream given to NVENC with `NvEncSetIOCudaStreams` | PASS | 0.06 ms | 219 |
| semdefault: wait on CUDA's default stream, which `NvEncMapInputResource` orders against | PASS | 0.05 ms | 220 |
| cpu: `Device::wait(serial)` before mapping | PASS | 4.18 ms | 159 |

These are single unlocked runs (1080p, HEVC, `--gpu-delay 150`). Without the delay, `none` passes by luck because the
0.05 ms pass is finished before the encoder looks.

- The release barrier to `VK_QUEUE_FAMILY_EXTERNAL` follows the spec. VK_KHR_external_memory, issue 4, says the
  external queue family carries the cache maintenance a hand-off between APIs needs. NVIDIA buffers likely work
  without it; it costs one barrier.
- `NvEncMapInputResource` guarantees ordering only against graphics work and CUDA's default stream (nvEncodeAPI.h).
  Both stream variants were correct. `sem` is the one built.
- Linux NVENC runs in synchronous mode only (NVENC programming guide 13.0, section 6.2). In that mode NVENC keeps the
  last frame until `NV_ENC_PIC_FLAG_EOS`, even without B frames or lookahead (observed: the final lock blocks forever
  without it).
- Vulkan Video: the encode-queue submission waits on the device timeline for `ready`. The source buffer is
  `VK_SHARING_MODE_CONCURRENT` across the graphics and encode families, so no ownership transfer is needed. This was
  checked by synchronization validation. Separate per-frame submissions need an explicit DPB write→read barrier.
- A CUDA context left to process exit hangs the exit. Tear down in order: NVENC, then the imported objects, then the
  context.

## 4. Correctness

Validation and synchronization validation were on throughout. Every stream was decoded by `~/ffmpeg/bin/ffmpeg` and
compared per frame in Y'CbCr with the NV12 our pass produced from the same source. PASS means every frame is present,
every plane is ≥ 35 dB, and each frame is closer to its own source than to its neighbours.

| | Y / CbCr PSNR (dB), mean | Errors | Verdict |
|---|---|---|---|
| 1080p cheap, HEVC: rb-rgba, rb-nv12, zc-rgba, zc-nv12 (sem, semdefault, cpu), vv | 53.41 (NVENC), 53.04 (vv) / 51.6–52.2 | 0 | PASS, order margin ≥ 26.6 dB |
| 1080p cheap, AV1: same paths | 51.06 (NVENC), 50.12 (vv) / 49.4–49.6 | 0 | PASS, margin ≥ 23.0 dB |
| 1080p `W-3d` end to end: rb-nv12, zc-nv12, zc-rgba, vv, both codecs | 53.6 / 51.3 (HEVC / AV1 NVENC) | 0 | PASS |
| 4K cheap: rb-rgba, rb-nv12, zc-nv12, vv, both codecs | 56.0 / 53.4 | 0 | PASS |
| Concurrent sessions, 2 and 4 chunks, zc-nv12 and vv, both codecs | as single sessions, per chunk | 0 | PASS for every chunk |

- **NVENC's own RGB→Y'CbCr conversion uses the VUI matrix.** With BT.709 signalled, decoded Y from `ABGR` input is
  identical to Y from our NV12 (53.41 dB both). Chroma is 0.4 dB lower, from a different chroma filter.
- Streams carry BT.709 primaries and matrix, sRGB transfer (13) and limited range. ffprobe reads them back from the
  Vulkan Video streams. The transfer is a placeholder until C4 fixes the colour pipeline.

## 5. Throughput, pre-rendered frames (the hand-off is the work)

fps over 900 (1080p) or 360 (4K) timed frames per run. CPU = process CPU time per frame, both threads and the driver
included. PCIe = MB per frame device→host / host→device, NVML's device-wide counters, so they include other
processes' traffic. GPU = hand-off pass alone, timestamps.

| 1080p | fps HEVC | fps AV1 | CPU ms HEVC / AV1 | PCIe MB (HEVC run) | GPU ms |
|---|---|---|---|---|---|
| rb-rgba | 789.2 [768.0–804.7] | 845.8 [814.2–869.9] | 0.86 / 0.76 | 9.8 / 8.4 | 0.321 |
| rb-nv12 | 834.0 [814.8–846.3] | 888.9 [866.3–903.2] | 0.46 / 0.45 | 3.9 / 3.1 | 0.182 |
| zc-rgba | 912.3 [888.8–924.3] | 968.8 [942.1–984.9] | 0.15 / 0.15 | 0.02 / 0.01 | 0.244 |
| **zc-nv12** | **900.7 [880.5–913.0]** | **971.0 [944.0–984.5]** | **0.18 / 0.16** | **0.02 / 0.01** | **0.053** |
| vv | 201.5 [201.3–201.6] | 844.7 [822.5–855.9] | 0.29 / 0.17 | 0.06 / 0.11 | 0.051 + copy 0.13 |

| 4K | fps HEVC | fps AV1 | CPU ms HEVC / AV1 | PCIe MB (HEVC run) | GPU ms |
|---|---|---|---|---|---|
| rb-rgba | 161.1 [155.9–164.9] | 161.5 [158.7–163.8] | 4.85 / 4.83 | 41 / 32 | 1.265 |
| rb-nv12 | 383.7 [373.9–389.6] | 403.6 [393.2–409.8] | 1.38 / 0.97 | 15 / 13 | 0.653 |
| zc-rgba | 447.2 [437.2–452.3] | 469.5 [456.6–476.1] | 0.23 / 0.21 | 0.05 / 0.02 | 0.942 |
| **zc-nv12** | **441.0 [431.7–446.1]** | **464.5 [451.7–470.9]** | **0.25 / 0.28** | **0.05 / 0.02** | **0.190** |
| vv | 50.6 [50.6–50.6] | 221.2 [220.0–221.9] | 0.79 / 0.29 | 0.2 / 0.4 | 0.184 + copy 0.52 |

- At 1080p one session is bound by one NVENC engine (NVML encoder utilisation 50%). The readback costs fps only
  through CPU and PCIe contention, so the margin is small in fps and large in CPU (2.6–5×).
- At 4K the RGBA readback is the bottleneck (33 MB per frame each way over PCIe, 4.8 ms CPU). The NV12 readback carries
  a third of that and is 13–15% behind zero-copy.
- `zc-rgba` is as fast as `zc-nv12` because NVENC's conversion is cheap. But it needs a 4–5× costlier GPU copy, and
  only an NV12 buffer also feeds Vulkan Video. Hence the NV12 pass.

## 6. Concurrent sessions (chunks) and split-frame encoding

Aggregate fps of N independent sessions, each encoding its own chunk, fed at once from one render thread. Pre-rendered
frames; 600 (1080p) or 180 (4K) timed frames per session.

| | N = 1 | N = 2 | N = 4 |
|---|---|---|---|
| zc-nv12 HEVC 1080p | 896.5 | **1,659.1** [1,596–1,692] | 1,620.9 |
| zc-nv12 AV1 1080p | 965.0 | **1,829.0** [1,751–1,868] | 1,822.0 |
| rb-nv12 HEVC 1080p | 822.1 | 1,350.4 [1,171–1,475] | 1,419.4 |
| rb-nv12 AV1 1080p | 886.2 | 1,573.5 | 1,551.2 |
| vv HEVC 1080p, one queue per session | 201.4 | 401.0 | 401.9 |
| vv AV1 1080p, one queue per session | 842.5 | 1,597.1 | 1,631.1 |
| zc-nv12 HEVC / AV1 4K | 437.1 / 462.9 | 443.8 / 476.8 | 445.6 / 474.9 |
| rb-nv12 HEVC / AV1 4K | 380.3 / 399.6 | 387.1 / 406.9 | 381.9 / 407.3 |
| vv HEVC / AV1 4K, one queue per session | 50.7 / 221.0 | 100.2 / 416.8 | 100.2 / 419.1 |

- **Mapping to engines.** NVENC has no API to place a session on an engine; `NV_ENC_CAPS_NUM_ENCODER_ENGINES` (2 here)
  is all it shows. NVML's encoder utilisation is aggregate: one session ≈ 50%, two ≈ 100%, so the driver spreads
  sessions. Split-frame encoding (`splitEncodeMode`) is the only steering, within one session.
- **Vulkan Video queues.** With all encoders on one `VkQueue`, aggregate fps did not move with N: HEVC 199–200,
  AV1 837–843, utilisation 43–48% (campaign data). With each encoder on its own queue of the encode family (2 queues on
  the L4) it doubles, as above. So the queue is the steering handle. On the RTX PRO 6000 (4 engines) the encode family
  has 3 queues (its vulkaninfo), so Vulkan Video can reach at most 3 engines there if the same holds.
- **Split-frame encoding**, zc-nv12, one session:
  - 4K: off 237.4 / 249.2, auto 441.1 / 467.4, forced 2 strips 441.0 / 467.3 (HEVC / AV1). The driver already splits
    at 4K with P1 and high-quality tuning (guide 13.0 section 8.14: height ≥ 2112 for HEVC, ≥ 2048 for AV1).
  - 1080p: off and auto ≈ 901 / 970, forced 2 strips 1,506.6 / 1,628.7. That is +67%, close to two sessions, but NVIDIA
    states split encoding costs quality. Not measured here.

## 7. End to end with the renderer (`W-3d`, abufpix, one shutter step)

The renderer waits for each of its submissions (GPU timing on), so one frame is in flight. The encode of frame n
overlaps the render of frame n+1. Timed frames: 240 (1080p) and 96 (4K).

| | 1080p HEVC | 1080p AV1 | 4K HEVC | 4K AV1 | CPU ms/frame (HEVC 1080p / 4K) |
|---|---|---|---|---|---|
| none (renderer + its readback, no encode) | 103.4 [86.4–120.3] | | 30.2 [29.0–31.5] | | 3.55 / 15.9 |
| rb-rgba (first round + NVENC) | 93.9 [92.3–95.4] | 90.4 | 29.0 | 25.8 | 5.71 / 16.9 |
| rb-nv12 | 134.9 | 134.6 | 48.9 | 44.0 | 2.77 / 4.08 |
| zc-rgba | 138.4 | 132.7 | 50.0 | 46.4 | 2.52 / 3.33 |
| **zc-nv12** | **139.4 [137.2–141.7]** | **140.1** | **46.9 [41.1–52.6]** | **48.1** | **2.51 / 3.22** |
| vv | 141.3 | 141.3 | 45.8 | 47.9 | 2.54 / 3.60 |

- The biggest end-to-end cost was the renderer's own final readback (RGBA plus entity IDs, then CPU copies into
  `FrameOutput`), not the encoder. Render wall per frame is 9.7–10.0 ms at 1080p with it and 6.9–7.4 ms with the hook.
  At 4K it is 30–35 ms against about 20 ms.
- With the readback gone the renderer is the bottleneck. NV12 readback then comes within noise of zero-copy in fps,
  and still costs more CPU and 4 / 3 MB (1080p) or 15 / 12 MB (4K) of PCIe per frame.
- The spreads of `none` 1080p and `zc-nv12` HEVC 4K come from other workstreams' unlocked runs on the same GPU. NVML
  also shows 8 MB/frame device→host in the zero-copy AV1 4K run, which none of our paths generates.

## 8. Vulkan Video against CUDA/NVENC

| | CUDA + NVENC | Vulkan Video |
|---|---|---|
| Speed, both engines busy | HEVC 1,659 (1080p) / 444 (4K); AV1 1,829 / 477 | HEVC 401 / 100; AV1 1,597–1,631 / 417–419 |
| Our code | 363 lines (`nvenc.cpp`) + about 90 in `rhi_vk.cpp`. NVENC owns parameter sets, DPB and rate control | 951 lines: VPS/SPS/PPS and the AV1 sequence header from std structs, DPB slots, reference lists, rate-control state, feedback queries |
| Synchronization visible to validation | Vulkan side only; the CUDA wait is not | Yes, both queues |
| Failure mode of a missed wait | silent stale or garbage frames | reported by synchronization validation |
| Driver quirks met | EOS needed to flush the last frame; CUDA context must be destroyed before exit | DPB barrier between submissions; AV1 `pSegmentation` must be null; HEVC 4.8 ms/frame per engine |
| Vendor | NVIDIA only | any Vulkan Video driver |

**Recommendation:** CUDA + NVENC for masters on NVIDIA, with the decode-and-compare check (`battery.sh`, including
the race control) as a standing gate. Keep the Vulkan Video encoder for a non-NVIDIA Linux GPU. On NVIDIA it is only
competitive for AV1 (0.87–0.90× NVENC).

## 9. What the RHI needs

As implemented in `rhi.h` and used by `s3enc`:

- **Creation.**
  - `BufferUsage::kBufExport`: a dedicated allocation, exportable as an opaque fd.
  - `DeviceOptions::exportMemory`: the external memory and semaphore extensions.
  - `Caps::memoryExport`, and `Caps::deviceUUID` so the importer opens the same GPU.
- **Format.** NV12 (8-bit 4:2:0, Y rows then interleaved CbCr rows, pitch a multiple of 256) in a buffer, written by
  our pass from the final target.
  - A texture is not the shape. NVENC registers pitch-linear device pointers. Vulkan Video's source picture cannot be
    written by a compute pass: allowed usages are `0xd407`, no `STORAGE` (`vkGetPhysicalDeviceVideoFormatPropertiesKHR`).
  - 10-bit will be the same shape with P010 (NVENC `YUV420_10BIT`, Vulkan `G10X6_B10X6R10X6_2PLANE_420`). Not
    verified.
- **Memory export.** `Device::exportMemory(Buffer*, ExportedMemory{fd, size, dedicated})`.
- **Completion.** `Device::exportTimeline()`: the existing completion timeline as an fd. The `SubmitSerial` is the
  value the importer waits for, so there is no new sync object. `Device::wait` became callable from any thread
  (the encoder thread).
- **Hand-off.** `CommandEncoder::handOff(Buffer*)` / `takeBack(Buffer*)`: queue-family release and acquire with
  `VK_QUEUE_FAMILY_EXTERNAL`. A no-op where an API has no such concept.
- **Vulkan Video, if kept.**
  - `DeviceOptions::videoEncode`, `Caps::videoEncodeHEVC/AV1`.
  - `kBufVideoSrc` (concurrent sharing with the encode family).
  - `Device::createVideoEncoder(VideoEncoderDesc)` → `VideoEncoder::encode(Buffer*, pitch, SubmitSerial ready)` /
    `receive(bytes)`. The backend owns the encode queues: one per encoder, up to the family's count.
  - The renderer never sees a video queue.

Not needed: texture export, a barrier API, or a renderer-visible queue. The production subset, given the verdict, is
the first five items, about 90 lines in the Vulkan backend.

## 10. Capability facts

| Fact | Source |
|---|---|
| NVENC API up to 13.0 on driver 580.196.07 | `NvEncodeAPIGetMaxSupportedVersion` (run on the L4; `setup.sh` repeats it) |
| 2 NVENC engines | `nvEncGetEncodeCaps(NV_ENC_CAPS_NUM_ENCODER_ENGINES)` |
| Encode queue family 4: 2 queues, H.264/H.265/AV1 encode, 32 timestamp bits; decode family 3; graphics family 0 | `~/.local/share/palladion-l4/vk.txt` (`VkQueueFamilyVideoPropertiesKHR`) |
| `VK_KHR_video_encode_{queue,h265,av1,quantization_map}`, `video_maintenance1/2`, `external_memory_fd`, `external_semaphore_fd` | same file |
| H.265 Main: coded extent 160×64–8192×8192, picture access and input granularity 32×32, 16 DPB slots, 15 active references, 5 quality levels, rate control off/CBR/VBR, CTB 32 only, QP 0–51 | `vkGetPhysicalDeviceVideoCapabilitiesKHR` (`S3_VV_CAPS=1`) |
| AV1 Main: coded extent 192×128–8192×8192, picture access granularity 64×64, input 2×2, 17 DPB slots, 7 active references, 7 quality levels, 64×64 superblocks only, qindex 1–255, no segmentation | same |
| Encode source picture: NV12, optimal tiling, usages `0xd407` (no storage, no colour attachment) | `vkGetPhysicalDeviceVideoFormatPropertiesKHR` |
| One `VkQueue`'s encodes run on one engine | sessions block, section 6 (inferred from throughput and NVML utilisation) |
| Split-frame encoding is on by default at 4K with P1/HQ | split block, section 6; NVENC guide 13.0 section 8.14 |
| NVENC `ABGR` input is converted with the signalled matrix | section 4 |
| Linux NVENC is synchronous only; the last frame waits for EOS | NVENC guide 13.0 section 6.2; observed |
| FFmpeg n8.1's Vulkan encoders on this machine need `LD_LIBRARY_PATH=~/sdk/1.4.363.1/x86_64/lib/VulkanLoader/lib` (no system libvulkan) | run on the L4 |
| RTX PRO 6000 Blackwell: same encode extensions, encode family with 3 queues | `~/.local/share/palladion-pro6000/vk.txt` (not connected) |

## 11. Reproduce

```
# everything on one host (setup, build, correctness, timed matrix): ~/<dir>/runs/<host>-<time>/{stats.jsonl,summary.log}
S3_L4_DIR=s3-enc-l4 spikes/s3/tools/l4.sh "src/encode/linux/run_all.sh"
S3_L4_HOST=palladion-pro6000 S3_L4_DIR=s3-enc spikes/s3/tools/l4.sh "src/encode/linux/run_all.sh"    # another host, same layout
# parts, from ~/s3-enc-l4/runs
../src/encode/linux/battery.sh 1920x1080                                          # correctness, every path
EXTRA='--gpu-delay 150' ../src/encode/linux/battery.sh 1920x1080 zc-nv12:none,zc-nv12,zc-nv12:semdefault,zc-nv12:cpu hevc
SESSION_PATHS=vv ../src/encode/linux/timing.sh sessions1080,sessions2160          # the queue-per-encoder rows of section 6
../build/encode/linux/s3enc --path zc-nv12 --codec av1 --qp 96 --source w3d --size 3840x2160 --frames 48 --repeat 3 \
    --shader-dir ../out --list ~/s3/w3d.bin --no-validation                       # one run; add --verify --out x.ivf
../build/encode/linux/s3vvtest --codec hevc --size 1920x1080                      # Vulkan Video self-test
```

The section 6 Vulkan Video rows with one queue per session come from the last command group, run after the campaign
(commit `e0f622d`). Everything else is from the campaign at commit `5fc8ac8`. Section 3 is from single unlocked runs.

## 12. Limits, failures, open items

- Not measured: 10-bit; NVENC presets slower than P1 (the encoder-bound regime, where the hand-off's share shrinks);
  the quality cost of split-frame encoding; B frames; NVENC fed from a CUDA array (an exported optimal-tiled image).
- The `s3 render` command's own timing of the renderer alone (80 fps at 1080p, 28 at 4K) uses another frame set and
  per-frame hashing. The like-for-like baseline is the harness's `none` path.
- Review findings shipped with their reason (an independent review at medium rung of `d82d8da..5fc8ac8`; the rest
  were fixed in `e0f622d`):
  - A slot is recycled after a failed NVENC lock: a failure path, and the run is already reported failed.
  - Vulkan Video's edge-replication copy is illegal for widths that need horizontal padding (offsets not 4-byte
    aligned on a transfer-only queue), and leaves the bottom-right corner unfilled when both paddings apply. Never
    reached at 1920 and 3840 widths; a production encoder must pad in the NV12 pass instead.
  - The encode-queue family is assumed to be distinct from graphics and transfer-capable: true on NVIDIA.
  - FFmpeg is started through `popen` with the output path in the command: the harness uses fixed names.
  - `s3vvtest` checks luma only.

## 13. Installed

Nothing system-wide on any machine. On the L4:
- `~/s3-enc-l4/third/nv-codec-headers`: git clone of FFmpeg's nv-codec-headers at tag `n13.0.19.1`. Headers only;
  `setup.sh` fetches it.
- `~/s3-enc-l4/{src,build,out,runs}`.
- The Vulkan Video encoder was developed in `~/s3-enc-l4-vv/` (with an FFmpeg source clone as a reference), since
  deleted.

On the Mac: logs in `~/.local/share/palladion-s3/enc-l4-runall*.log`.
