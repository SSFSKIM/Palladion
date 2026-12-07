# S3 follow-up — `rhi-caps`: native capabilities for the RHI interface

Workstream `rhi-caps` of S3's follow-up round (contract: Phase 1 spec, S3, "Follow-up", bullet "Native RHI"). Branch
`spike/s3-vk-rhi`, worktree `.claude/worktrees/s3-vk-rhi`. This file covers precise barriers, frames in flight and a
second queue (built here), and summarizes the three sub-workstreams merged into this branch, whose full notes sit
beside it: [rhi-caps-draws.md](rhi-caps-draws.md) (push constants, resource tables),
[rhi-caps-msaa.md](rhi-caps-msaa.md) (8× multisampling), [rhi-caps-caps.md](rhi-caps-caps.md) (capability manifests,
Slang's reach, subgroups, half precision, 64-bit atomics, early tests, interlock, raster order groups, imageblocks).

Machines: NVIDIA L4 (Vulkan 1.4.312, driver 580.196.07), Apple M1 Max (Apple7, macOS 27.2, Metal 4), Apple M2 Pro
(Apple8, `mini`, macOS 27.0, Metal 4). Every number names its machine. Timed runs: under the machine's measurement lock
(L4 `flock ~/locks/measure`, Mac `~/.local/share/palladion-spikes/measure`, mini `~/locks/measure`, each also waiting
until no other `s3` process runs), `--no-validation`, first repeat discarded, mean [min–max] and the frame count. The
two Macs are shared machines: Apple numbers are provisional. Scene: W-3d (`w3d.bin`), 1920×1080.

## 0. Verdicts

| Capability | L4 (Vulkan) | M1 Max / M2 Pro (Metal 4) | Measured gain on this prototype | Verdict for `rhi.h` |
|---|---|---|---|---|
| Precise barriers derived from declared pass resources | stage-precise `vkCmdPipelineBarrier2` per pass, layouts tracked | consumer queue barrier with derived stage masks, or one `MTLFence` per pass | GPU time per frame, paired: L4 −1.7 to −2.6% (every frame faster); M1 Max −6 to −9%; M2 Pro −0.8 to −5.7%. Fences no better than derived barriers on either Mac | **enters**, as the only synchronisation the interface has: a pass declares the bind groups it will set (`RenderPassDesc/ComputePassDesc::bindGroups`); the backend derives everything else. No barrier API |
| Frames in flight on one queue | per-slot uniforms, readbacks, timestamp ranges | same | steady-state fps: L4 `abufpix` 117 → 178 (+52%), `abuf` 107 → 157 (+46%), peeling 61 → 70 (+14%), 8 steps +28–29%; M1 Max `abuf` 55 → 66 (+19%); M2 Pro `abuf` 59 → 66 (+13%) | **enters**: `submit` without a wait, timestamp ranges per frame; the renderer owns the slots |
| A second queue | transfer-only family 1 (2 queues), compute-only family 2 (8 queues) | a second `MTL4CommandQueue` (no separate engine exposed) | L4 readback on the copy queue: +6% (178 → 189 fps `abufpix`, 157 → 168 `abuf`), +2–4.5% at 8 steps; async `Screen` composite: none on L4 and M1 Max, +2–4% at 8 steps on the M2 Pro (one round) | **capability**: `QueueKind::Copy` where the device has one; async compute stays out |
| Push constants | `vkCmdPushConstants`, 256 B | no `setBytes` on Metal 4 encoders: a per-encoder ring in an argument-table slot | none on W-3d (recording is 0.3–1.5% of a frame); L4 −0.4 ms GPU at 100k draws, Apple none | **capability bit** (`maxPushConstantBytes`) (draws) |
| Resource tables (bindless) | partially bound descriptor arrays | argument-buffer slots (already the bind-group form) | −39–45% recording per textured draw vs a group switch; GPU −5% (L4), −20% (M2 Pro) at 100k draws | **enters** in its smallest form: array bindings (`count`, `arrayElement`); tables read-only for the barrier derivation (draws) |
| Half-precision arithmetic | `shaderFloat16`, binary16 per operation | always; binary16 per operation | A-buffer build + resolve in binary16: L4 +0.5–0.7% (slower), M2 Pro −0.9 to −1.1%, M1 Max +0.7/+1.3%; needs care (first version: 2,122 NaN pixels on the L4 only) | **stays out**: shader-only, no bit beyond the required `shaderFloat16`; keep binary32 shading (caps) |
| Subgroups | size 32 fixed, every operation class, all stages | SIMD width 32; `simd_*`, `quad_*` correct in compute and fragment | measured by `gen-transp` | **shader-only + one caps field** `subgroupSize` (32 on all three); no size control (caps) |
| 64-bit atomics | buffer, shared and image int64 atomics, all operations | M1 Max: none; M2 Pro: `ulong` min/max only; Slang's Metal output for them does not compile | — | **capability enum** `atomic64 = none / minMax / all`; a technique built on it needs a second path on Apple7 (caps) |
| Early fragment tests | core | `[[early_fragment_tests]]`, all families | measured by `gen-transp` | **shader-only** (`[earlydepthstencil]`), nothing in `rhi.h` (caps) |
| 8× multisampling | yes, every forward-target format | no (Apple7, Apple8: `supportsTextureSampleCount:8` = NO) | +47% GPU time (`abufpix`), 2.0× (peeling), +300 MiB at 1080p | **capability**: `Caps::sampleCounts` mask; a preset both backends must agree on cannot use it (msaa) |
| Tile memory (Apple), interlock (Vulkan) | pixel and sample interlock; exact only with `globallycoherent` (Slang omits `Coherent`) | raster order groups exact once `[[raster_order_group(0)]]` is added (Slang drops it); imageblocks + tile functions exact (MSL probe) | `apple-tile`, `gen-transp` | **per-backend pass implementations** behind capability bits (`fragmentInterlock`, `rasterOrderGroups`), not interface features (caps) |

The seam the interface must offer for this work to exist in production: **pass-level declarations** (section 8).
Every pass names, at its start, the bind groups it will set; attachments and copy operands name themselves; a bind-group
layout entry's type (read-only or read-write) and visibility (stages) give the access. With that, both backends derive
their synchronisation, frames can stay in flight, and a submission to a second queue can name the serials it waits on.

## 1. What was built (all behind options; defaults reproduce the first round)

| Option | Where | What |
|---|---|---|
| `--sync full\|derived\|fences` (`DeviceOptions::sync`) | `rhi/vulkan/sync_vk.h`, `rhi/metal/sync_mtl4.h`, hooks in both backends | how "everything a pass wrote is visible to every later pass" is implemented (section 2). `full` = the first round |
| `RenderPassDesc::bindGroups`, `ComputePassDesc` + `beginComputePass(const ComputePassDesc&)` | `rhi.h`; every pass of `renderer.cpp`, `s1_overlay.cpp` | the declaration the derivation needs; ignored under `full`; setting an undeclared group is a backend error under `derived`/`fences` |
| `--inflight F` (F ≤ 4), `Renderer::submitFrame/finishFrame` | `renderer/inflight.cpp` | frames in flight on one queue (section 3); plain peeling and both A-buffers |
| `--no-gpu-timing`, `--coarse-timing`, `--no-hash` | `renderer.cpp` `mark`, `app/main.cpp` | timing without a wait per submission; one timestamp pair per submission; no 16 MB byte-wise hash per frame on the CPU (throughput runs) |
| `Device::readTimestamps(first, out)`, 1,024 timestamp indices | both backends | disjoint timestamp ranges per frame slot (Vulkan resets each query right before writing it; Metal 4 has one counter heap per 256 indices, invalidated after it is read) |
| `--copy-queue`, `--async-compute` (`DeviceOptions::copyQueue/computeQueue`, `QueueKind`, `beginCommands(QueueKind)`, `submit(encoder, waitFor)`, `Caps::copyQueue/computeQueue`) | both backends, `inflight.cpp` | a second queue (section 4) |
| `THROUGHPUT` line | `app/main.cpp` | steady-state frames per second: first hand-out of a repeat ≥ 1 to the last hand-out, pipeline not drained between repeats; interval mean [min–max] |
| `tools/rhi_timing.sh`, `tools/rhi_campaign.sh`, `tools/rhi_paired.py`, `tools/rhi_thr.py`, `tools/mini.sh` | | timed matrices, paired per-frame comparison, throughput per round; `mini.sh` builds and runs on the M2 Pro |
| `S3_SYNC_STATS=1`, `S3_SYNC_DROP=1`, `S3_DROP_QUEUE_WAITS=1` | | barrier counts at exit; negative controls (states advance but no Vulkan barrier is recorded; cross-queue waits dropped) |

Also fixed: two `writeBuffer` calls into one buffer before a submit raced on Vulkan (`WRITE_AFTER_WRITE`, reported by
the draws and caps sub-workstreams); the upload pre-pass now orders them with a barrier.

Merged from the sub-workstreams: `spike/s3-vk-rhi-msaa` (`--samples 8`, `Caps::sampleCounts`, `S3_SAMPLES` shader
variants), `spike/s3-vk-rhi-draws` (`s3 draws`, push constants, array bindings), `spike/s3-vk-rhi-caps` (manifests in
`rhi/*/manifest_*`, `s3caps` probes, `--half`). The frozen WebGPU backend was not touched: every new virtual in `rhi.h`
has a default.

## 2. Precise barriers derived from declared pass resources

### 2.1 What "declared" has to mean

A pass's barrier must be recorded before the pass starts. On Vulkan this is a hard rule: inside a render pass instance
begun with `vkCmdBeginRendering`, `vkCmdPipelineBarrier2` is not allowed at all without `dynamicRenderingLocalRead`
(VUID-vkCmdPipelineBarrier2-None-09553), and with it only by-region, framebuffer-space memory barriers without layout
transitions (09554, 09556; spec, `vkCmdPipelineBarrier2` valid usage). So the backend must know, at `beginRenderPass`,
everything the pass will touch. What it already knows: the attachments with their load and store operations, and the
operands of a copy. What it does not: which bind groups the pass will set. Hence the one addition:

- `RenderPassDesc::bindGroups` / `ComputePassDesc::bindGroups`: every bind group the pass will set. Each group carries
  its resources, and its layout entries give the access (`Texture` and `StorageBufferReadOnly`/`UniformBuffer` read,
  `StorageBuffer` read-write) and the stages (`visibility`, masked to the pass kind). That is all the derivation needs;
  no per-resource access list is required from the renderer.
- Self-declaring: attachments (colour = colour-output read if `Load` + write; depth = test read + write, or read-only),
  resolve targets, copy and clear operands, readback buffers (a host-read barrier is added at the end of an encoder that
  wrote one).
- Outside the declaration, by rule: `writeBuffer`/`writeTexture` uploads (made visible to everything after them by one
  barrier per submission that carries uploads, and ordered after everything before them); resource tables (read-only,
  the draws sub-workstream's rule, [rhi-caps-draws.md](rhi-caps-draws.md) section 6); vertex, index and indirect
  buffers (not written by the GPU in this prototype; a production renderer that writes them must declare them).

The alternative that needs no declaration — record each pass into a deferred list or secondary command buffer and emit
its barrier when it ends — costs a second recording pass on the CPU; it was not built.

### 2.2 How each backend derives

Every texture and buffer carries a small state: the stages and accesses of its last write, the stages that read it
since, where that write is already visible, and (Vulkan) its layout.

- **Vulkan** (`sync_vk.h`): per pass, one `vkCmdPipelineBarrier2` holding an image barrier per layout transition (old
  layout `UNDEFINED` when the pass discards the contents) and one `VkMemoryBarrier2` per distinct (source stages,
  destination stages) pair for read-after-write, write-after-write and write-after-read (execution only); nothing when
  the pass depends on nothing pending. Layouts move only when a use needs another one; the first round's rest-layout
  round trip at every pass end is gone.
- **Metal 4, `derived`** (`sync_mtl4.h`): one consumer barrier (`barrierAfterQueueStages:beforeStages:`) whose "after"
  stages are the stages of the pending writes the pass reads or overwrites (and of pending reads it overwrites), and
  whose "before" stages are this pass's stages that touch them; none if nothing is pending. Attachment loads, stores and
  depth tests count as fragment-stage work (Apple's "Resource synchronization" article: a render pass loads and stores
  its attachments at its start and end; Apple's porting guide uses fragment→fragment barriers for attachment hand-off).
  A queue barrier is global: it narrows by stage, not by resource.
- **Metal 4, `fences`**: every pass updates its own `MTLFence` (a ring of 256) after its stages; a pass waits, before the
  stages that need it, on the fences of exactly the passes that last wrote what it reads and, for writes, of the passes
  that read or wrote it since (16 readers tracked; more fall back to a barrier). Resource-precise: unrelated passes may
  overlap. Fences are per queue (`waitForFence` doc: update and wait on the same queue), so `fences` refuses extra queues.

Barrier counts (`S3_SYNC_STATS=1`, the four exact techniques over all fixtures on the L4): 842 passes, 120 of them with
no barrier, 722 barrier calls holding 598 memory and 1,270 image barriers. Metal fixtures (peel + abuf): 440 passes, 108
without synchronisation; `fences` 725 waits and 440 updates.

### 2.3 Correctness

- L4, validation + synchronization validation on, `--sync derived`: fixtures 24/24 pass (four exact techniques); W-3d
  frames 56–60 bit-identical to `--sync full` for `peel`, `abufpix`, `abuf` in five separate runs each (frame 60
  hashes `0f57b008…` peeling, `e7486ef3…` both A-buffers), at 8 steps too, zero errors, also with three frames in flight
  and both extra queues. Negative control: `S3_SYNC_DROP=1` (states advance, no barrier recorded) makes synchronization
  validation report `READ_AFTER_WRITE` hazards and layout mismatches at once, so the validation run is a real check of
  the derivation.
- M1 Max and M2 Pro, `MTL_DEBUG_LAYER=1`: fixtures pass under `full`, `derived`, `fences`; W-3d frame 60 bit-identical
  across the three modes, with frames in flight and extra queues, and to the first round (`f6858730…` peeling,
  `7b4b6f29…` both A-buffers; the M2 Pro gives the same hashes as the M1 Max; M1 Max five runs per mode). Metal's debug
  layer does not check synchronisation; the evidence on Metal is the bit-identical frames, repeated.
- Derived frames are identical to the first round's, so the first round's `s3 diff` results (A-buffer vs peeling ≤ 1
  code) carry over unchanged.

### 2.4 Speed

GPU time per frame (sum of the frame's timestamp ranges), `--frames 0:12:10 --repeat 4` (36 frames per variant) at
1 step, `--steps 8 --frames 5:6:20 --repeat 3` (12 frames) at 8 steps. Between-run drift on the L4 is up to 10%
between lock windows, larger than the effect, so the comparison is **paired**: the same frame, two variants run
back to back in one block, difference per frame (`tools/rhi_paired.py`). "faster" = frames where the derived variant
took less time.

| Machine | Technique | Full, ms | 1 step: derived − full | 8 steps: derived − full | Metal `fences` − full (1 step / 8 steps) |
|---|---|---|---|---|---|
| L4 | peeling | 12.05 | −0.320 ms (−2.6%), 36/36 faster | −1.85 ms (−2.1%), 11/12 | — |
| L4 | `abufpix` | 4.85 | −0.089 ms (−1.8%) [−0.123, −0.057], 36/36 | −0.74 ms (−2.3%), 12/12 | — |
| L4 | `abuf` | 5.68 | −0.096 ms (−1.7%) [−0.125, −0.069], 36/36 | −0.37 ms (−1.0%), 11/12 | — |
| M1 Max | peeling | 50.3 | −4.37 ms (−8.6%), 36/36 | −1.5% (noisy, ±400 ms per frame) | −8.9% / −12.8% |
| M1 Max | `abufpix` | 43.5 | −3.62 ms (−7.4%), 32/36 | −3.3%, 10/12 | −5.4% / −3.6% |
| M1 Max | `abuf` | 15.5 | −0.98 ms (−6.3%), 36/36 | −3.2%, 10/12 | −4.3% / −0.8% |
| M2 Pro | peeling | 86.5 | −3.30 ms (−3.8%), 35/36 | −30.2 ms (−4.7%), 12/12 | −2.6% / −4.4% |
| M2 Pro | `abufpix` | 40.7 | −0.38 ms (−0.8%), 27/36 | −6.4 ms (−1.8%), 9/12 | −2.2% / −3.0% |
| M2 Pro | `abuf` | 15.4 | −0.89 ms (−5.7%), 36/36 | −5.8 ms (−4.9%), 12/12 | −5.2% / −3.4% |

- Timestamp placement does not explain the L4 gain: with one timestamp pair per submission (`--coarse-timing`),
  derived − full is −1.8% `abufpix`, −1.4% `abuf` (36/36 faster each), −1.1% peeling (21/36).
- Where it comes from (L4 `abufpix`, per phase): 10–20 µs per pass boundary that no longer drains the whole pipe —
  overlay −21%, 3D resolve −7.8%, depth count −5.1%, the build/resolve phase −0.5%. The gain is a fixed cost per pass,
  so it is largest where passes are short and many (peeling's layer passes, the Mac's tile-flushing render passes).
- Metal fences buy nothing over derived barriers on W-3d: its passes form a chain where each reads the previous one, so
  resource precision has nothing to overlap. Derived barriers are the simpler form and the recommendation; fences stay a
  backend-internal option for a frame graph with independent branches (not measured).

## 3. Frames in flight

`submitFrame` records every step of a frame into one of `framesInFlight` slots (own step uniforms, readback buffers,
timestamp range) and submits without waiting; `finishFrame` waits for the oldest slot, reads its timestamps and results,
and hands it out. Render targets and accumulators stay shared: the queue orders frames, the derived synchronisation
orders their passes. The only wait left inside a frame is one the technique needs (exact peeling reads its layer count
before recording the layer passes); the A-buffer's node budget is checked when the frame finishes, and a frame whose
pool overflowed is rendered again through `renderFrame` with twice the bands (output identical either way).

Steady-state throughput, frames per second, median of 3 rounds [min–max] on the L4 (35 frames per round at 1 step,
23 at 8 steps), one round on the Macs. "First round" = `--sync full` with per-phase GPU timing, the first round's mode.

| Machine | Configuration | `abufpix` | `abuf` | peeling | `abufpix` 8 steps | `abuf` 8 steps |
|---|---|---|---|---|---|---|
| L4 | first round | 117.0 [116.5–117.3] | 107.4 [102.0–112.1] | 61.1 [61.1–62.3] | 19.5 [19.5–20.0] | 17.7 [17.6–18.0] |
| L4 | no GPU timing | 121.4 [118.6–125.5] | 110.0 [109.7–115.2] | 60.9 [41.8–61.1] | | |
| L4 | derived, 1 in flight | 123.6 [122.4–127.6] | 111.6 [111.1–111.7] | 63.5 [62.8–63.6] | 20.2 [20.2–20.7] | 18.8 [18.4–19.0] |
| L4 | derived, 2 in flight | 176.1 [175.2–176.6] | 158.6 [156.8–159.4] | 68.1 [68.0–70.0] | | |
| L4 | derived, 3 in flight | **178.4** [177.6–180.9] (+52%) | **156.9** [156.7–158.2] (+46%) | **69.9** [69.5–71.6] (+14%) | **25.1** [25.0–25.5] (+28%) | **22.8** [22.6–22.9] (+29%) |
| M1 Max | first round | 21.8 (2 rounds: 20.1, 23.4) | 55.4 (54.7, 56.0) | 17.0 (15.2, 18.8) | | |
| M1 Max | derived, 3 in flight | 24.7 (+13%) | 66.0 (+19%) | 17.5 (+3%) | | |
| M2 Pro | first round | 23.6 (23.5, 23.6) | 58.7 (58.5, 58.9) | 11.3 | 2.95 (2.90, 2.99) | 7.96 (7.92, 8.01) |
| M2 Pro | derived, 3 in flight | 24.8 (+5%) | 66.3 (+13%) | 12.2 (+8%) | 3.06 (+4%) | 8.80 (+11%) |

Two in flight capture almost all of it on every machine (L4 `abufpix` 176 vs 178). The L4 gains most because its frame
is short (5–6 ms of GPU work) next to the CPU's recording and readback; on the Apple GPUs the GPU work is longer
and the gaps it fills are a smaller share (GPU time per frame 3–9× the L4's). Peeling gains least: its mid-frame layer-count read is a wait per frame.

## 4. A second queue

- **Vulkan**: the copy queue comes from the transfer-only family 1, the compute queue from the compute-only family 2
  (`S3_VK_EXTRA_SAME_FAMILY=1` takes them from the main family instead). Resources use `VK_SHARING_MODE_CONCURRENT`
  over the families in use, so no ownership transfers are recorded (exclusive sharing with release/acquire pairs was
  not tried). Each queue has a timeline semaphore; submission serials come from one counter across queues, and
  `submit(encoder, waitFor)` waits on the named serials of other queues. Requires `--sync derived` (the derivation
  emits the per-queue barriers, filtered to the stages the queue supports).
- **Metal 4**: a second `MTL4CommandQueue`, cross-queue waits through an `MTLSharedEvent`; `fences` mode refuses extra
  queues (fences do not cross queues).
- **Uses**: `--copy-queue`: each slot has its own final colour and entity targets and the frame's readback copies run
  on the copy queue, waiting for the frame's last main-queue submission. `--async-compute`: every step's `Screen`
  composite runs on the compute queue while the next step's geometry and transparency go ahead; only the next resolve
  waits for it.

Throughput (same runs and format as section 3, relative to 3 in flight on one queue):

| Machine | Configuration | `abufpix` | `abuf` | peeling | `abufpix` 8 steps | `abuf` 8 steps |
|---|---|---|---|---|---|---|
| L4 | + copy queue | **189.1** [187.5–191.3] (+6%) | **167.7** [166.7–169.2] (+7%) | 70.8 [70.2–72.8] (+1%) | 25.6 [25.6–26.3] (+2%) | 23.8 [23.7–23.9] (+4.5%) |
| L4 | + async compute | 178.1 [176.6–180.4] (0) | 157.8 [143.2–159.8] (0) | 69.9 (0) | 24.9 [16.1–25.8] (0) | 23.2 [22.5–23.2] (+2%) |
| L4 | + both | 181.0 (+1%) | 164.4 (+5%) | 70.3 (+1%) | 25.8 (+3%) | 23.3 (+2%) |
| M1 Max | + copy / async / both | 23.6 / 23.5 / 23.5 (−4 to −5%) | 65.4 / 64.5 / 65.4 (−1 to −2%) | 17.1 / 16.4 / 17.2 | | |
| M2 Pro | + copy / async / both | 24.7 / 24.7 / 24.7 (0) | 67.3 / 66.5 / 66.9 (+0–1.5%) | 12.3 / 12.3 / 12.2 (+1%) | 3.10 / 3.16 / 3.18 (+1–4%) | 8.83 / 8.95 / 8.95 (0–2%) |

The copy queue's L4 gain is about half of the readback phase it takes off the graphics queue: that phase is 0.64 ms of
GPU time per frame (16 MB of colour plus the entity ids), and the frame got 0.32 ms shorter (5.61 → 5.29 ms) as the
transfer engine copies while the graphics queue starts the next frame. Async compute buys nothing on the L4 at 1 step;
the work it moves is part of the 0.52 ms `screen` phase. Apple exposes no separate
copy or compute engine to a second queue; the M2 Pro's 8-step async gain is one round and inside the spread seen on
that machine.

Correctness: bit-identical frames with both queues on all three machines (sections 2.3). **Synchronization validation
does not check cross-queue waits**: with `S3_DROP_QUEUE_WAITS=1` (cross-queue waits dropped) the L4 reported zero errors
while the image hash was wrong. Cross-queue correctness rests on the bit-identical frames, so a production
multi-queue path needs a frame-identity test of its own.

## 5. Push constants and resource tables (sub-workstream draws)

Summary of [rhi-caps-draws.md](rhi-caps-draws.md): push constants are a **capability bit** (`Caps::maxPushConstantBytes`;
256 B on the L4; Metal 4 has no `setBytes`, so they are a ring buffer bound at a reflected argument-table slot), with no
gain on W-3d and −0.4 ms GPU only at 100k draws on the L4. Resource tables **enter** as array bindings
(`BindGroupLayoutEntry::count`, `BindGroupEntry::arrayElement`, `Caps::maxBindingArrayCount`, `DeviceOptions::
bindingArrays`): −39–45% CPU recording per textured draw against a bind-group switch; GPU −5% (L4) and −20% (M2 Pro) at
100k draws. Tables hold read-only resources (never an attachment, a storage-write target or a copy destination), so the barrier
derivation needs no tracking for them; a resource written on the GPU is bound through an ordinary bind group.

## 6. Shader capabilities (sub-workstream caps)

Summary of [rhi-caps-caps.md](rhi-caps-caps.md) (sections 1, 3, 4): subgroups are 32 wide on all three devices, so a
`subgroupSize` caps field is the whole interface; half precision buys at most 1% in the A-buffer build and costs
vendor-specific numerical care, so it stays out; 64-bit atomics differ per device (none / min-max / all) and Slang's
Metal output for them is invalid; early fragment tests are shader-only; fragment interlock (Vulkan) and raster order
groups (Metal) both run exact but Slang emits neither correctly (no `Coherent` decoration; the ROG attribute dropped),
so the per-backend passes that use them need a shader-toolchain step; imageblocks and tile functions run exact as
hand-written MSL. Open point for the shader toolchain (caps, section 5.1): on Vulkan neither Slang's optimiser nor the
driver keeps the source's rounding steps (constant folding, reciprocal rewrites); `FPFastMathDefault` from
`shaderFloatControls2` would forbid it. The caps sub-workstream added no fields to `rhi.h`; the fields named in
section 0 are its recommendation.

## 7. 8× multisampling (sub-workstream msaa)

Summary of [rhi-caps-msaa.md](rhi-caps-msaa.md): `Caps::sampleCounts` reports 1|4|8 on the L4 and 1|4 on both Macs
(Apple's tables give 8 samples from Apple10). On the L4, 8× costs +47% GPU time for `abufpix`, 2.0× for peeling, and
texture memory 380 → 680 MiB (`abufpix`) / 633 → 1,187 MiB (peeling) at 1080p. A render preset that must give the same frames on both
backends cannot use it; a Linux-only preset can.

## 8. The interface revision this asks for

Binding (costly to reverse once passes are written against it):
1. **Pass-level declarations**: `RenderPassDesc::bindGroups`, `ComputePassDesc{label, bindGroups}`. Every pass names the
   bind groups it will set before it starts; access and stages come from the layouts; setting an undeclared group is an
   error. No barrier, fence or layout API in `rhi.h`. Uploads through `writeBuffer`/`writeTexture` stay ordered.
2. **Submission without a wait**: `submit` returns a serial and never blocks; completion is polled or waited on per
   serial; timestamps are read per range (`readTimestamps(first, out)`), so a renderer can keep frames in flight.

Capabilities (fields, cheap to add):
3. `QueueKind::Copy` with `Caps::copyQueue`, `beginCommands(QueueKind)`, `submit(encoder, waitFor)`. Async compute
   (`QueueKind::Compute`) stays out until a pass shows a gain.
4. Array bindings with `Caps::maxBindingArrayCount`; push constants with `Caps::maxPushConstantBytes`.
5. `Caps::sampleCounts`; and, from caps, `subgroupSize`, `atomic64` (none / minMax / all), `fragmentInterlock`,
   `rasterOrderGroups` — the last two select per-backend pass implementations, they add no pass API.

## 9. Commands

```
# Mac (M1 Max): shaders + binary, then a correctness run
S3_OUT=out-rhi S3_BUILD=build-rhi S3_SHADER_ARGS="--only spirv,metal" spikes/s3/tools/mac.sh true
MTL_DEBUG_LAYER=1 ./build-rhi/s3 render --backend metal --shader-dir out-rhi --list w3d.bin --technique abufpix \
  --frames 58:3:1 --repeat 2 --sync derived --no-gpu-timing --inflight 3 --copy-queue --async-compute
# L4 / M2 Pro: build there
S3_L4_DIR=s3-vk-rhi spikes/s3/tools/l4.sh true
S3_OUT=out-rhi S3_MINI_DIR=s3-rhi spikes/s3/tools/mini.sh true
# timed blocks (run in the build directory; LOCK = the machine's lock prefix; Metal: SYNCS="full derived fences")
LOCK="flock $HOME/locks/measure ./idle.sh" src/tools/rhi_campaign.sh ./build/s3 vulkan out ~/s3/w3d.bin runs sync1 sync8 coarse fif1 fif8
python3 tools/rhi_paired.py runs/sync1.jsonl "abufpix sync full" "abufpix sync derived" overlay resolve3d
python3 tools/rhi_thr.py campaign.log
```

## 10. Caveats and what is not verified

- Apple numbers are one round on shared machines (the M1 Max is this Mac; mini is shared with other sessions): their
  direction is consistent across techniques for barriers and frames in flight; the queue results on Apple are noise-level.
- The pipelined path (`submitFrame`) covers plain peeling and both A-buffers, not `peelkey`/dual peeling. Copy queue and
  async compute need `--sync derived` on Vulkan and GPU timing off; with GPU timing on, Metal's per-phase times are
  inflated by frames in flight (overlapping command buffers), so timed phases are only read with one in flight.
- A frame re-rendered after an A-buffer overflow (`renderFrame` fallback) overwrites slot 0's timestamp range; no W-3d
  frame overflowed in these runs.
- Another session's `s3enc --verify` runs did not take the L4 lock and overlapped early blocks. The throughput blocks
  reported here ran with an idle check (`idle.sh`, waiting until no `s3`/`s3enc` process runs) under the lock; the
  barrier comparisons are paired per frame, which cancels drift common to both variants.
- Not built: exclusive sharing with queue-family ownership transfers; a deferred-recording alternative to declarations;
  fences across queues on Metal. Not verified: whether resource-precise fences gain on a frame graph with independent
  branches.

Packages installed: none on the L4; on mini, `cmake` and `ninja` through Homebrew (for `tools/mini.sh`). Created on
mini: `~/locks/measure`, its measurement lock, now used by the other sessions there too. Scratch: `~/.local/share/palladion-s3/{out-rhi,build-rhi,rhi}` on the Mac (raw JSON
lines and logs of every block in `rhi/`), `~/s3-vk-rhi` on the L4, `~/s3-rhi` on mini.
