# G3 — How a frame is produced on the GPU today, and how jobs schedule frames

Ground facts for the clean-sheet redesign below `ScenePackage`. Read from `main` at 22eb45f9 (2026-12-10).
Every claim carries `path:line`. **[inferred]** marks what I concluded rather than read. Where a document
and the code disagree, the code is taken and the disagreement is noted.

Paths are relative to the repository root.

---

## 0. The shape in one paragraph

One `palladiond` process, one serial job worker thread (`cpp/daemon/core/src/server.cpp:467`,
`cpp/daemon/core/src/job_queue.h:1-16`), one `rhi::Device` created lazily by the first GPU job
(`cpp/daemon/jobs/src/jobs.cpp:70-96`), and at most two `RenderDelegate`s (one per resolved preset key,
MRU) (`jobs.cpp:58`, `jobs.cpp:130-142`). A job walks its frame list in order on that one worker thread
(`cpp/render/delegate/src/delegate.cpp:319-354`): for each frame it evaluates the snapshot on the CPU,
hashes the frame key, then either reuses the previous frame, serves the frame cache, or calls
`FrameRenderer::submit`, which records the **whole frame into one command encoder / one submission**
(`cpp/render/frame/src/frame.cpp:672-702`). Up to `frames_in_flight` (preset tuning, 3 —
`cpp/rhi/src/preset.cpp:114`) frames are outstanding; delivery of the oldest frame (`finish`, which
`Device::wait`s) is what frees a slot (`delegate.cpp:341`). Everything — snapshot evaluation, Tier-0
strip building (on a worker pool), Tier-1 CPU prep, recording, readback, PNG/cache work, encoder hand-off —
is driven from that single thread. No job, frame or shard runs concurrently with another inside or across
daemons today.

---

## 1. One frame through `cpp/render/frame/`

### 1.1 Entry and ownership

- `FrameRenderer` (`cpp/render/frame/include/palladion/render/frame/frame.h:263-284`): `submit` records and
  submits the frame without waiting except for a slot (`frame.h:51-60`); `finish` waits and checks pools;
  `read` copies to CPU and blocks (`frame.h:274-275`, `frame.cpp:781-828`).
- Construction (`frame.cpp:287-335`): creates the Tier-0 `GpuResolve` with `slots` (`frame.cpp:293`), a
  `FrameSlots` rotation (`frame.cpp:294`), a strip-builder thread pool (`frame.cpp:291-292`); refuses
  anything but `output_transform == "sRGB"` and `samples_3d == 4` (`frame.cpp:304-308`).
- Tier 1 is made lazily by the first frame with Tier-1 content (`frame.cpp:624-628`).

### 1.2 Per-frame CPU work before any GPU recording (`FrameRenderer::submit`, `frame.cpp:600-666`)

1. `validate_snapshot` (`frame.cpp:608`).
2. If Tier-1 content: `Tier1Pass::prepare` — CPU matrices in double, draw records per 3D step, mesh cache
   lookups/uploads, card glyph/Slug data, pre-pass surface lookup/compile (`cpp/render/tier1/src/tier1.cpp:1132-1316`).
3. Tier 0: `overlay_lists` then `StripBuilder::build` per overlay step on a `ThreadPool`
   (`frame.cpp:640-657`; pool: `cpp/render/tier0/include/palladion/render/tier0/thread_pool.h`), the hybrid64
   sparse-strip build (`cpp/render/tier0/include/palladion/render/tier0/strips.h:1-35`).
4. `GpuResolve::check` (limits) (`frame.cpp:662`).
5. `FrameSlots::acquire` — **the only blocking point in submit**: blocks while every slot is in flight
   (`frame.cpp:670`; `cpp/rhi/src/frames.cpp:31-32` settles the slot's last serial).

### 1.3 The GPU passes, in recording order (one encoder, one submission per frame)

Order stated in `frame.h:155-163` and implemented in `frame.cpp:672-702` + `record_frame` (`frame.cpp:566-589`):

| # | Pass | Kind | When | Reads | Writes | Shader | Where |
|---|------|------|------|-------|--------|--------|-------|
| 0 | (uploads) | staged copies ahead of the encoder | every frame | CPU data | see §2 | — | backend `submit` |
| 1 | Expression pre-pass: per KernelGeometry surface 3 compute passes `evaluate`, `fixup`, `flags` | compute | frame has Tier-1 KernelGeometry | job/leaves/aux/uv buffers | surface's `out` buffer (vertex+index+storage) | `shaders/expr/expr_interp.slang` (`exprInterpret`/`exprFixup`/`exprFlags`) or a generated kernel | `cpp/render/expr/src/prepass.cpp:355-366`, called `frame.cpp:676`, `tier1.cpp:1318-1339` |
| 2 | Tier-0 resolve: one compute pass, per overlay step 2 dispatches (simple wide tiles, complex wide tiles) | compute | overlay non-empty | `tier0.words`, `tier0.paints`, `tier0.uniforms` (slot's) | Y5 `overlay` (16 B/px/step) and optional `entity` (slot's) | `shaders/tier0/tier0_resolve.slang` (`resolve_simple`/`resolve_complex`), `tier0_resolve_entity.slang` at step 0 with entity | `cpp/render/tier0/src/gpu_resolve.cpp:234-327` |
| per shutter step k (0..n-1): | | | | | | | |
| 3a | Tier-1 `abuf_px_cs`: Opaque | render, 4x MSAA, 2 colour (RGBA16F colour, R32Uint draw) + D32F | step k < steps_3d | scene group (uniforms, draws), mesh/pre-pass VB/IB | `tier1.opaque.color/draw/depth` (shared, 4x) | `shaders/tier1/tier1_opaque.slang` (`vsMesh`, `fsOpaque[L<n>]`) | `tier1.cpp:1403-1423` |
| 3b | clears | `clearBuffer` heads (W·H·4 B), resolve counters | | | | | `tier1.cpp:1425-1426` |
| 3c | per band: Build | render, 4x, no colour, read-only depth; fragment atomics into node pool | translucent draws or cards | depth, opaque draw id, heads, build counter, nodes; cards: glyph/curve/word buffers | heads, nodes, counter | `tier1_build.slang` (`fsBuild`/`fsBuildGated` on Metal), `tier1_card_build.slang` | `tier1.cpp:1455-1491` |
| 3d | per band: Resolve | compute (fused list resolve + I4 3D resolve) | always (per band) | opaque colour/draw/depth (4x), heads, nodes, entities | Y10 `ow`,`s`,`edge`,`entity`,`depth`, `store`, counters | `tier1_resolve.slang` (`csResolve`) | `tier1.cpp:1492-1503` |
| 3e | counter copies to slot readback | copy | per band + per step | counters | `tier1.readback` | — | `tier1.cpp:1489`, `1504` |
| 3a' | Tier-1 `tile` (Metal): per band one **native** render pass: opaque draws, translucent lists in imageblock tile memory, card draws, tile-kernel resolve; memoryless 4x attachments; depth MSAA-resolved (sample 0) | native (Metal 4 render + tile) | step k < steps_3d | as above | Y10 textures, store, nodes, stripes, counters; `tier1.tile.depth` | `tier1_tile.slang` MSL + hand-written MSL in `tile_mtl.mm` (`fsTileOpaque`, `fsTileBuild`, `fsTileCard`, `tkTileResolve`) | `cpp/render/tier1/src/tile_mtl.mm:435-523`, driver `tier1.cpp:1039-1106` |
| 3b' | per band: TileDepth | compute | tile variant | `tier1.tile.depth` | Y10 `depth` rows | `tier1_tile_depth.slang` (`csTileDepth`) | `tier1.cpp:1089-1100` |
| 4 | Composite step k | compute, 8×8 groups | every step | slot uniforms, Y5, view tables, Y10 (3D variant), run buffers | slot target (RGBA8, sRGB-encoded) and/or run accumulators, slot entity buffer at k=0 | `shaders/frame/composite_{2d,3d}.slang` in 5 variants each (`one`, `one_entity`, `run`, `run_entity`, `last`) | `frame.cpp:494-543`, variants `frame.cpp:38-44`, `475-491` |
| 5 | capture hook (optional) | caller's passes in the same encoder | per step | Y10, Y5 | caller's | — | `frame.cpp:578-586` |

Variants by frame content:
- **2D only** (Tier-1 section empty): passes 2, then n × composite (2D variant, background as backdrop).
  No 3D pass at all (`frame.h:12-20`; `frame.cpp:614`, `572`).
- **3D only** (overlay empty): pre-pass (if KernelGeometry), Tier 0 records nothing and returns `steps=0`
  (`gpu_resolve.cpp:239`, `gpu_resolve.h:8-12`), then per step 3D + composite (3D variant with a dummy Y5,
  `frame.cpp:507`).
- **Both**: all of the above.
- **3D steps**: `steps_3d` = 1 when no per-step vector of the view or Tier-1 section has length >1, else n
  (`tier1.cpp:1151-1159`); a frame with one 3D step reuses that Y10 for all n composites
  (`frame.cpp:572`). Built-in presets all use n = 1 shutter step (`cpp/rhi/include/palladion/rhi/preset.h:82`,
  `preset.cpp:84`), so per-frame today = 1 3D step + 1 composite.
- **Bands**: the A-buffer splits into horizontal bands only after a node-pool overflow at the binding limit
  (`tier1.cpp:1546-1556`); the frame is then re-recorded in a new submission inside `finish`
  (`frame.cpp:726-755`).

### 1.4 Resources: per slot, shared across frames, created once

Per frame slot (rotates with `FrameSlots`):
- `frame.target` RGBA8Unorm storage|sampled|copysrc; `frame.uniforms` (n × 256 B); `frame.entity`
  (W·H·4, lazily) (`frame.cpp:321-330`, `682`).
- Tier 0: `tier0.words`, `tier0.paints`, `tier0.uniforms`, Y5 `tier0.overlay` (n·W·H·16 B — 33 MB/step at 1080p,
  133 MB at 4K), `tier0.entity`; grown to pow2, kept (`gpu_resolve.cpp:116-124`, `276-280`; sizes `gpu_resolve.h:61-64`).
- Tier 1: `tier1.uniforms`, `tier1.draws`, `tier1.entities`, card `glyphs/curves/words`, `tier1.readback`
  (`tier1.cpp:616-631`, `1341-1378`).
- Bind groups made per frame (destroyed when the slot comes round) — see §7.

Shared by every slot, **rewritten by every frame** (one set per renderer):
- Tier 1: 4x `opaque.color` (RGBA16F), `opaque.draw` (R32Uint), `depth` (D32F); `heads`; `build_counter`;
  `resolve_counters`; `nodes` pool (starts at W·H nodes × 32 B); `y10.store` (starts W·H/16 × 64 B); Y10
  textures `ow`,`s` (RGBA16F), `edge`,`entity` (R32Uint), `depth` (R32F) (`tier1.cpp:807-831`).
  "Y10 ... one set shared by every slot and rewritten by each 3D step of every frame" (`frame.h:32-34`,
  `tier1.h:180-182`).
- Frame: `run_ow`, `run_s`, `frame_out` (W·H·16 B each, only when n > 1) (`frame.cpp:315-320`); `view_tables`
  (OCIO LUTs, written once, `frame.cpp:313-314`); `dummy_ro`.
- **[inferred]** Because Y10, the 4x targets, heads and nodes are single shared resources that each frame
  writes and the next frame's composite/resolve reads, the derived synchronisation (rule 1, `rhi.h:7-25`)
  serialises frame N+1's Tier-1 passes behind frame N's composite (write-after-read on Y10, write-after-write
  on heads/nodes). Frames in flight therefore overlap **CPU work of frame N+1 with GPU work of frame N**, not
  GPU work of two frames. `frames.h:5-7` states this design choice ("Resources the frames share ... need
  no slot: the backend's derived synchronisation orders successive frames' passes on them").

Created once per renderer (or per device): pipelines and modules (Tier 0 at construction
`gpu_resolve.cpp:138-157`; composite variants lazily on first use `frame.cpp:477-491`; Tier-1 modules at
`Tier1Pass` construction and the opaque/build pipelines per light form on first use, on the recording
thread `tier1.cpp:718-787`; card pipelines on first card `tier1.cpp:691-712`; tile pass compiles its MSL
library at construction `tile_mtl.mm:318-373`, pipelines per light form on first use `tile_mtl.mm:420-425`).
Meshes: `MeshCache` by hash, 512 MiB budget (`tier1.h:197`, `cpp/render/tier1/src/mesh_cache.cpp:29-96`).

### 1.5 Frames in flight, blocking, CPU waits on GPU

- `FrameSlots` (`cpp/rhi/include/palladion/rhi/frames.h:1-62`): `acquire` blocks only when every slot is in
  flight (`frames.h:34-37`), via `Device::settle` (`frames.cpp:31`).
- `FrameRenderer::finish` **waits** on the frame's serial (`frame.cpp:725`), then for Tier-1 frames
  `mapRead`s the slot's pool counters (`tier1.cpp:1516`) and may re-record and wait again (`frame.cpp:727-755`),
  then `failedBetween` (`frame.cpp:757`, blocks until outcomes known — `rhi.h:827-831`).
- `FrameRenderer::read` records a `copyTextureToBuffer` into **one** renderer-wide readback buffer, submits,
  and `wait`s (`frame.cpp:785-803`), then copies rows to a `std::vector` (`frame.cpp:812-826`).
- **[inferred]** `read` submits the copy on the main queue after frames already in flight; since `wait`
  waits for that serial "and every earlier one" (`rhi.h:789-791`), a `read` drains the pipeline of every
  frame submitted before it.
- `Tier1Pass::check` (counter readback) is per frame and needs the frame's completion: every Tier-1 frame
  costs a CPU wait in `finish` regardless of readback (`frame.cpp:726-737`).

---

## 2. Uploads

### 2.1 Per-frame `writeBuffer`/`writeTexture` callers (render path)

| Caller | Data | Size per frame | Path:line |
|---|---|---|---|
| Frame composite uniforms | `CompositeUniforms` per step | n × 256 B | `frame.cpp:545-563` |
| Tier 0 strips | wide-tile table (16 B per 64×4 wide tile: ~130 KB/step at 1080p, ~518 KB at 4K **[inferred from strips.h:16-19, 89]**) + commands (8 B each) + MASK/ALPHA data (scene-dependent) | scene-dependent, per step | `gpu_resolve.cpp:281` |
| Tier 0 paints | 48 B per paint | per draw | `gpu_resolve.cpp:282` |
| Tier 0 uniforms | 64 B per step in 256 B stride | n × 256 B | `gpu_resolve.cpp:283` |
| Tier 1 step uniforms | 352 B in 512 B stride per (3D step × band) | 512 B typical | `tier1.cpp:1351-1362` |
| Tier 1 draw records | 240 B per draw + per card plane + per glyph map, per 3D step | 240 B × records | `tier1.cpp:1363-1366` |
| Tier 1 entity table, card glyphs (112 B each), Slug curves, band words | whole arrays every frame (not cached across frames) | scene-dependent | `tier1.cpp:1367-1374` |
| Expression pre-pass | job record, leaves (params), aux (tape words or kernel constants, only when dirty), uv | small; per KernelGeometry surface per recording | `cpp/render/expr/src/prepass.cpp:345-348` |
| Meshes (first use only, cached) | 24 B/vertex + 4 B/index | once per mesh hash | `mesh_cache.cpp:87-90` |
| OCIO view tables (once) | LUT floats | once | `frame.cpp:313-314` |
| Encode job, cached frames | full RGBA8 frame into an upload texture (8.3 MB at 1080p, 33 MB at 4K) | once per run of equal render keys | `cpp/daemon/jobs/src/jobs.cpp:810-826` |
| Media converter uniforms (once per sink) | 64 B | once | `cpp/media/src/convert.cpp:74-75` |

A frame re-recorded after an overflow re-uploads Tier-1 records (`tier1.h:287-289`) and re-records the
pre-pass (`frame.cpp:743`).

### 2.2 How each backend carries an upload

**Vulkan** (`cpp/rhi/src/vulkan/device_vk.cpp`):
- Every non-readback buffer is `DEVICE_LOCAL` (`device_vk.cpp:1689-1695`); readback buffers host-visible,
  coherent, cached. No host-visible device-local (ReBAR) path.
- `writeBuffer` = `memcpy` into a pooled 4 MiB host-visible staging chunk (`device_vk.cpp:160`, `2105-2147`,
  `writeBuffer` at `2171-2186`, `writeTexture` at `2187`) and an `Upload` record.
- At `submit`, the uploads become one extra command buffer of `vkCmdCopyBuffer`/`vkCmdCopyBufferToImage`
  with derived barriers, submitted in the **same `vkQueueSubmit2` ahead of the encoder** on the main queue
  (`device_vk.cpp:2362-2430`, `2563-2610`). For a copy-queue encoder the uploads go in their own main-queue
  submission that the copy queue waits on (`device_vk.cpp:2585-2595`).
- Uploads are ordered "after every submission made before the call and before the next one" (`rhi.h:779-784`):
  so an upload made while recording frame N lands before frame N's encoder.

**Metal** (`cpp/rhi/src/metal/device_mtl.mm`):
- Every buffer is `MTLResourceStorageModeShared` ("Unified memory: shared storage serves uploads, GPU use
  and readback alike", `device_mtl.mm:1462-1464`); textures are `Private` (`device_mtl.mm:1376`), imported
  IOSurface textures `Shared` (`device_mtl.mm:1438`).
- `writeBuffer` writes **in place** only when nothing is in flight and no upload is queued
  (`device_mtl.mm:1750-1760`); otherwise it stages into a 4 MiB shared chunk (`device_mtl.mm:128-129`,
  `1712-1735`) and copies on a compute encoder (no blit encoder in Metal 4, `device_mtl.mm:24`) in a command
  buffer committed ahead of the encoder (`device_mtl.mm:16-17`, `1888-1891`). With 3 frames in flight the
  render path therefore normally stages **[inferred]**; `rhi.h:588-590` reports 0.53–0.79 staged per frame
  with one in flight and 0.97–1.00 with three.
- `writeTexture` always stages (`device_mtl.mm:1769-1783`).

---

## 3. Tier 1 (`cpp/render/tier1/`)

- **Contract**: per shutter step, opaque at 4x with reversed Z, exact transparency, the I4 3D resolve into Y10
  (`tier1.h:5-19`, Y10 layout `tier1.h:48-67`).
- **Vulkan / shared path `abuf_px_cs`**: opaque forward pass (render), per-pixel A-buffer build (render pass
  writing linked-list nodes with device atomics; Metal gates side effects to one sample:
  `fsBuildGated`, `rhi.h:84-89`, `tier1.cpp:756`), fused list + 3D resolve in one compute pass, no count
  pass (`tier1.h:7-9`; `tier1.cpp:1400-1509`). Requires 32-wide subgroups (`tier1.cpp:649`).
- **Metal `tile`**: one native Metal 4 render pass per band holding opaque draws, per-sample fragment lists
  in the implicit imageblock (header + one slot per sample, 32 B/sample; overflow to a striped device-memory
  node pool), and a tile kernel resolving into Y10; 4x attachments memoryless; depth MSAA-resolved to
  sample 0 (`tile_mtl.mm:1-36`, `360-372`, `462-482`); 32×16 tiles where the tile kernel allows 512 threads,
  else 16×16 (`tile_mtl.mm:8-11`, `345`). Raster order groups required (`tile_mtl.mm:321`). Its own MSL
  library compiled at runtime from Slang output + hand-written MSL (`tile_mtl.mm:322-333`), its own
  argument table (`tile_mtl.mm:354-358`), binds bind groups by GPU address (`tile_mtl.mm:492-502`).
  Measured bit-identical to `abuf_px_cs` in every compared frame (`tier1.h:14-17`).
- **Mesh cache**: MeshData verified, converted (flat normals when absent) and uploaded once per hash, kept
  to 512 MiB, evicted when unpinned and unused for more frames than slots (`mesh_cache.cpp:29-108`,
  `tier1.h:197`). Slug data for card paths cached by path hash (`tier1.cpp:901-912`, `slugs(2·slots+2)` at
  `tier1.cpp:642`).
- **Rebuilt per frame**: all draw records and matrices (double on CPU) for each 3D step
  (`tier1.cpp:1212-1311`); the entity table; the frame's card glyph records, curves and words (re-placed
  per frame, `tier1.cpp:874-968`); per-slot uploads (`tier1.cpp:1341-1378`); every bind group
  (`tier1.cpp:1387-1394`, `1427-1454`); every Tier-1 GPU pass (no reuse of Y10 across frames).
- **Static-view reuse (root I4, `docs/doperpowers/specs/2026-12-05-palladion-design.md:106`)**: **not built
  across frames.** Within a frame, one 3D step serves all shutter steps when nothing varies per step
  (`tier1.cpp:1151-1159`, `frame.cpp:572`). Across frames, only whole-frame reuse exists: equal frame keys
  (`delegate.cpp:327-331`) and the render-key frame cache. An overlay animating over a static 3D view
  re-runs the full Tier-1 pass every frame (**[inferred]** from `frame.cpp:572-576` running `tier1->record`
  for every frame with Tier-1 content, and Y10 being shared and overwritten, `frame.h:32-34`). The spec's
  "selected by snapshot equality" mechanism has no code.
- **Entity-id buffer (FD5)**: Y10 `entity` R32Uint (front translucent layer at sample 0, else opaque draw)
  written by the resolve (`tier1.h:52-54`); Tier 0's entity at sample position 0 (`gpu_resolve.h:41-45`);
  the composite's step-0 entity variant merges them into the slot's `frame.entity` storage buffer
  (`frame.cpp:515-519`, `frame.h:21-30`). Requested per frame; with it the frame cache and non-adjacent
  repeats are off (`delegate.h:182`, `delegate.cpp:231`, `316`). Used by `render --entity` and `pick`.
- **Pool growth**: node pool and unresolved-sample store sized by readback after completion; overflow →
  grow (pow2) or double the bands, then re-record the frame (`tier1.cpp:1511-1573`).

---

## 4. Expression geometry (`cpp/render/expr/`)

- Two evaluators fixed by the preset (`settings.expr_evaluator`), never switched at run time
  (`prepass.h:1-13`): **Tape** (`preview`) runs a fixed interpreter kernel over a per-surface tape
  (`shaders/expr/expr_interp.slang`, `prepass.cpp:387-396`); **Kernel** (`master-1080p`, `master-4k`,
  `preset.cpp:71-73`) emits MSL or SPIR-V directly from the lowered graph (`emit_msl.cpp`,
  `emit_spirv.cpp`, shared walker `codegen.h:1-40`), one kernel per structure hash
  (`prepass.cpp:420-438`).
- **When compiled**: at `Tier1Pass::prepare` time a new structure is queued to a compile pool of
  min(hw threads, 8) threads (`prepass.cpp:400-403`), which emits and calls `createShaderModule` +
  `createComputePipeline` off the recording thread (`prepass.cpp:198-216`; allowed by `rhi.h:91-93`).
  `Prepass::check` — called from `prepare` for every job before anything is recorded
  (`tier1.cpp:1195-1197`) — waits for the compile (`prepass.h:120-123`), as does `record`
  (`prepass.cpp:218-226`). A constant-only edit uploads constants and compiles nothing (`prepass.h:6-8`);
  under Tape an edit uploads a tape and compiles nothing (`prepass.h:4-5`).
- **How results reach Tier 1**: in the frame's own encoder before Tier 0, three compute passes per surface
  write one `out` buffer holding P/N per sample, flags and 6 uint32 indices per cell, per step
  (`prepass.cpp:355-366`, `prepass.h:80-98`); Tier 1 points the draw's geometry at offsets in that buffer
  and draws it as vertex+index buffer (`tier1.cpp:1323-1336`). A surface is recorded at most once per
  submission (`prepass.h:131-132`), so an overflow re-record re-runs the pre-pass (`frame.cpp:743`).
- **What the edit loop pays** (code view): preview preset = Tape → no compile, an upload. Kernel presets pay
  a compile per new structure, waited for inside `prepare`; caches live per `Prepass` (per Tier1Pass, per
  renderer), and graphs/surfaces not drawn for `slots` frames are evicted (`tier1.cpp:1018-1023`). No disk
  cache of generated kernels **[inferred: none found]**. Measured figures: see §9.

---

## 5. Output (`cpp/media/`)

- **Sink interface**: `FrameSink::record(enc, target)` records the sink's passes into a command encoder after
  the frame; `submitted(serial)`; `finish()` (`cpp/media/include/palladion/media/sink.h:54-68`). Accepted
  target: RGBA8Unorm sRGB-encoded (`sink.h:19-23`).
- **Colour conversion**: one compute pass, `shaders/media/convert.slang`, `csPlanes` (into an encoder
  surface's R8 + RG8 planes, 8×8 groups over half-resolution) or `csBuffer` (NV12 into a buffer)
  (`cpp/media/src/convert.cpp:101-120`); matrix from `kVideoTags` (`convert.cpp:14-39`). A fresh source bind
  group per frame (`convert.cpp:105-107`).
- **Metal → VideoToolbox (HEVC)**: surfaces come from the VT session's own `CVPixelBufferPool`, each IOSurface
  imported once as two textures (`cpp/media/src/vt_sink.mm:141-160`, `329-330`); conversion writes them, then
  `handOff`; VT gets the surface only after `notifyCompleted` observes completion on the CPU (VT takes no GPU
  fence) (`vt_sink.mm:228-233`, `sink.h:10-13`). Back-pressure: at most `depth` = 16 frames outstanding,
  else wait or `CompleteFrames` flush (`vt_sink.mm:117-139`, `sink.h:102-107`). `AllowFrameReordering =
  false`, `RealTime = false` (`vt_sink.mm:69-72`). Muxed by a pinned `ffmpeg` subprocess
  (`vt_sink.mm:100`).
- **Vulkan → NVENC via CUDA**: conversion writes NV12 into a ring of exported `kBufExport` buffers (pitch
  256-aligned, `nvenc_sink.cpp:25`), imported once into CUDA; CUDA waits on the exported timeline semaphore
  for the frame's serial before `nvEncEncodePicture` — no CPU wait (`nvenc_sink.cpp:84-86`, `242-291`,
  `303-325`). NVENC is in **synchronous mode**: bitstreams collected by blocking `nvEncLockBitstream` in
  `receive`, called when a ring slot comes round (`nvenc_sink.cpp:1-4`, `47`, `337-369`).
- **Readback paths**: `ReadbackSink` / `RawSink` — rotation of 4 readback buffers, NV12 written straight
  into the readback buffer by the conversion or RGBA8 copied, mapped on the recording thread when the
  buffer's turn comes round, piped to ffmpeg (FFV1 by default) or a callback (`cpp/media/src/readback.cpp:1-3`,
  `24-55`; `sink.h:121-149`). Frame `read()` (§1.5) is the other readback path, used by render/sheet/frame/
  pick and by every frame-cache write.
- **Encode job shape** (`jobs.cpp:713-937`): one sink, one encoder session, one output file per job; per
  delivered frame **one extra submission** holding only the sink's pass (`jobs.cpp:828-852`). Frames served
  from cache are uploaded with `writeTexture` (`jobs.cpp:810-826`). Cache writes off by default for encode
  (`jobs.cpp:805`).
- **Chunking**: none. No closed-GOP chunks, no concurrent encoder sessions; chunked encode, assembly and
  `--frame-range` workers are C7's, unbuilt (`docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md:367-374`).
- What reports say bounds throughput: §9.

---

## 6. Jobs (`cpp/daemon/`)

- **Threads in `palladiond`**: the socket loop (main), **one** job worker (`server.cpp:467`,
  `job_queue.h:1-2`), Tier-0 strip-builder pool per renderer (hw threads, `frame.cpp:291`, preset tuning
  `worker_threads 0` = one per core, `preset.cpp:116`), expression compile pool per Prepass (≤8,
  `prepass.cpp:400-403`), frame-cache `EntryWriter` threads (min(4, hw/2)) for zstd + file write
  (`cpp/render/delegate/include/palladion/render/delegate/frame_cache.h:118-138`), the device's notification
  thread (`rhi.h:838-841`) and Metal watchdog (`rhi.h:807-809`), VT's callback threads.
- **Jobs are serial**: "runs jobs one at a time on its worker thread in arrival order"
  (`cpp/daemon/core/include/palladion/daemon/core/jobs.h:3-8`). One device per daemon; every checkout whose
  `palladiond` has the same bytes shares one daemon (CLAUDE.md trap). No two jobs, and no two frames of
  different jobs, are produced at once.
- **How a render job walks frames** (`render_frames`, `delegate.cpp:204-376`): in the order given; per frame:
  `PackageFrames::snapshot` (CPU evaluation) → `frame_key` (hash of the snapshot) → `render_key(frame key,
  preset key, epoch)` (`delegate.cpp:321-325`). Then:
  1. equal to the previous frame's key → `Reused`, no render (`delegate.cpp:327-329`) — **this is the
     "static interval"** (`delegate.h:22-24`);
  2. with `repeat` (render job sets it, `jobs.cpp:488`) a key seen earlier in the call → `Reused` with
     `repeats` (`delegate.cpp:330-332`);
  3. frame-cache hit by render key (zstd lossless entry) → `Cached` (`delegate.cpp:334-339`);
  4. else `submit`; at most `slots()` frames in flight; `deliver_front` finishes the oldest
     (`delegate.cpp:341-344`, `305-308`).
  Delivery is strictly in frame order on the same thread. A rendered frame whose entry is written to the cache
  is read back (`fetch()` → `FrameRenderer::read`, blocking) on that thread (`delegate.cpp:290-298`).
- **Per job type**:
  - `render`: every frame's pixels are read back (`f.pixels()`, `jobs.cpp:503`) and written as raw `.rgba`
    files; repeats become hard links (`jobs.cpp:494-530`).
  - `sheet`: 12 cells × 480 px wide by default from the Python runner (`python/palladion/runner/__init__.py:447-462`),
    frames spread evenly (`jobs.cpp:325-331`, `615`), each rendered at the preset's full output size,
    read back, box-downscaled on the CPU, one PNG encoded (`jobs.cpp:593-660`).
  - `encode`: §5. `frame`, `pick`: one frame, read back (`jobs.cpp:938-1020`, `1139-1180`).
  - `keys`, `lint`, `dump`: CPU only, no device (`jobs.cpp:1022-1135`).
- **Renderer caching across jobs**: two delegates (by preset key) kept warm with pipelines, slots, workers
  (`jobs.cpp:53-60`); any backend error drops them all (`jobs.cpp:106-110`).
- **The "about one second" edit loop**: the Python runner's default is `--build`; an agent's loop is
  `scene.py --lint --sheet` (`perf/tools/editloop/editloop.py:1-9`): Python builds the scene and sends its
  wire form to the daemon's `build` job (`runner/__init__.py:390-409`, `916`), then `lint` (CPU swept checks
  over the evaluated scene, one check today: OFF_FRAME — `cpp/daemon/lint/include/palladion/daemon/lint/lint.h:1-11`),
  then `sheet` (12 full-size frames at `preview` 1920×1080 with Tape evaluator, through the frame cache) —
  `runner/__init__.py:916-926`. The spec calls one second "the design intent ... not a gate"
  (`docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md:112`). Measured: §9.
- **Shards**: none built. The spec requires shard parity across non-aligned frame ranges and seam-free
  cross-host chunks (`phase1-studio-visual-core.md:46-48`); `C7` owns stateless `--frame-range` workers
  (`phase1-studio-visual-core.md:374`). Today the only distribution primitive is the content-addressed frame
  cache and the closed package; `render --frames LIST` takes an arbitrary frame list
  (`cpp/daemon/cli/src/palladion.cpp:5-6`).

---

## 7. RHI rules the renderer relies on, and where it fights them

### 7.1 Rules relied on (`cpp/rhi/include/palladion/rhi/rhi.h`)

- Rule 1, declared resources → derived sync (`rhi.h:7-25`): every pass lists its bind groups and VB/IBs;
  Tier 1 passes the whole frame's vertex/index buffer lists to each pass (`tier1.cpp:1414-1415`,
  `1470-1471`). `raceFreeBuffers` used for Tier-0 overlay/entity (`gpu_resolve.cpp:302-308`) and the A-buffer
  node pool (`tier1.cpp:1473`).
- Rule 2, non-blocking submit, serials, `wait`/`settle`/`notifyCompleted`, frame slots belong to the renderer
  (`rhi.h:26-30`; `frames.h`).
- Rule 3, hand-off/take-back for encoder surfaces (`rhi.h:31-39`; `vt_sink.mm:164-175`,
  `nvenc_sink.cpp:47-54`).
- "Uploads ordered after every submission made before the call and before the next" (`rhi.h:779-784`) —
  Tier 1 and Tier 0 upload per slot just before recording; "uploads cached across frames ride the next
  submission ... whoever made it" (`frame.h:90-95`) drives the renderer-wide `failedBetween` window.
- One recording thread per device, one encoder at a time (`rhi.h:91-93`, `510-514`); pipeline creation from
  any thread (`rhi.h:92-93`) — used only by the expression compile pool.
- `setPipeline` unbinds every bind group (`rhi.h:480-482`) → `draw_list` re-sets all groups on each pipeline
  change (`tier1.cpp:224-239`).
- Per-draw data is a storage record indexed by instance index (`rhi.h:58`): Tier 1 draws one instance with
  `firstInstance = draw index` (`tier1.cpp:237`) and one `drawIndexed` per draw; no instancing, no indirect.
- Bind groups only through generated layouts, ≤4 groups (`rhi.h:55-57`, `236`); no push constants, no
  dynamic offsets in the interface **[read: none in rhi.h]** — per-step/per-band uniforms are selected by
  **creating a new bind group with a different offset** (`tier1.cpp:1387-1394`, `frame.cpp:506`).

### 7.2 Where the renderer works around the interface

- **Bind-group churn per frame**: composite creates 1–2 groups per step (`frame.cpp:520-532`); Tier 1 creates
  per step a scene group per (band × module) plus build, resolve and card groups (`tier1.cpp:1387-1454`);
  tile path a depth and card group plus scene groups (`tier1.cpp:1043-1055`, `1065`, `1090`); media converter
  a source group per frame (`convert.cpp:105`); destroyed when the slot comes round (`frame.cpp:567-568`,
  `tier1.cpp:1344`). Vulkan allocates descriptor sets from shared pools (`device_vk.cpp:1791-1840`); Metal
  writes 8 B/binding into a 4 MiB arena (`device_mtl.mm:1500-1540`, `128`).
- **Module splitting for Metal**: "Slang's Metal output hands every block of a module to every entry
  point" → one module per pass in Tier 1 (`shaders/tier1/tier1_scene.slang:2-4`), separate entity modules
  in Tier 0 (`gpu_resolve.cpp:107-110`), 2 × 5 composite variants so each pipeline declares exactly what it
  writes ("a declared write a pass does not perform is not allowed", `gpu_resolve.cpp:108`;
  `composite_common.slang:17-22`).
- **The native seam** has exactly one renderer user: Tier 1's Metal `tile` variant
  (`tile_mtl.mm:459`; `grep` finds no other `rhi/metal/native.h` or `rhi/vulkan/native.h` include outside
  `cpp/rhi/`). It bypasses bind groups (own argument table, GPU addresses), uses imageblocks, raster order
  groups, memoryless MSAA, function constants and MSAA depth resolve — none expressible in the interface.
- **Single-sample gating on Metal**: `fsBuildGated`/`fsCardBuildGated` on Metal only, because device atomics
  in MSAA fragment shaders run per covered sample on Apple GPUs (`rhi.h:84-89`; `tier1.cpp:704`, `756`).
- **No copy queue use**: the preset turns on `copy_queue` (`preset.cpp:115`) but no renderer, media or daemon
  code begins a `Queue::Copy` encoder (`grep Queue::Copy` in `cpp/render cpp/media cpp/daemon`: none).
- **Readback through one serial copy + wait** (`frame.cpp:795-803`) rather than per-slot readback buffers.
- **No disk pipeline cache in the daemon**: `DeviceOptions::pipelineCache` (`rhi.h:728-732`) is never set by
  `palladiond` (`jobs.cpp:80-85`; no other non-test setter found). On Metal every `createShaderModule`
  compiles MSL text at run time (`device_mtl.mm:1541-1560`).
- **Encode needs an extra submission per frame** because the sink records into an encoder the job opens
  after `finish` (`jobs.cpp:828-852`), not into the frame's own encoder.
- Document-side refusals/deferrals: §9.

---

## 8. Per-backend differences that already exist in renderer code

- Pass variant registry: only `tier1.transparency` has variants — `abuf_px_cs` (both) and `tile`
  (Metal + `kCapTileMemory`); Vulkan presets list `abuf_px_cs`, Metal presets `tile` then `abuf_px_cs`
  (`tier1.cpp:30-35`). The `shared` preset pins one variant on both backends (`preset.h:77-83`).
- Preset settings that vary by preset (not backend): output size and expression evaluator
  (`preset.cpp:71-73`); all built-ins 4x, 1 shutter step, AgX→sRGB, Tier 0 `Hybrid64`, 3 frames in flight,
  copy queue on, worker threads = cores (`preset.h:81-83`, `preset.cpp:83-88`, `114-116`).
- Chosen by backend in code, outside the variant table:
  - A-buffer build fragment entry `fsBuildGated` (Metal) vs `fsBuild` (`tier1.cpp:756`), card build
    likewise (`tier1.cpp:704`).
  - Expression kernels emitted as MSL vs SPIR-V; Metal fast-math on by default (`prepass.cpp:165-177`,
    `prepass.h:40-41`).
  - Max texture dimension 16384 (Metal) vs reported/4096 (`delegate.cpp:50-56`).
  - Hardware sink: VideoToolbox on Metal, NVENC/CUDA on Vulkan with external memory
    (`cpp/media/src/sink.cpp:34-40`); NV12 pitch 256-aligned for NVENC (`nvenc_sink.cpp:25`), width for VT.
  - Tile pass tile width 32 vs 16 by the tile kernel's max threads (`tile_mtl.mm:345`).
- Backend-internal differences that change renderer cost: Metal in-place `writeBuffer` when idle
  (`device_mtl.mm:1755`); Vulkan always stages (`device_vk.cpp:2171-2186`); Metal has no copy queue
  (`device_mtl.mm:20`); Metal timestamps split command buffers (`rhi.h:533-537`); Metal shared storage for
  all buffers vs Vulkan device-local.
- `DeviceOptions::spirvCrossMsl` selects an alternate Metal shader route (`rhi.h:733-735`); not set by the
  daemon.

---

## 9. What the documents say (K reports, interface ledger, spikes)

Shorthand: `F` = `docs/doperpowers/plans/2026-12-05-p1-c1-foundation.md`; `K2P` =
`docs/doperpowers/plans/2026-12-05-p1-c1-k2-gpu-substrate.md`; `LED` =
`docs/doperpowers/plans/phase1-interface-ledger.md`; `L/kN` =
`docs/doperpowers/ledgers/2026-12-05-p1-c1-kN-report.md`; `S3`, `S5` = the spike findings in
`docs/doperpowers/ledgers/`. Hosts: mini = Apple M2 Pro (Metal 4); L4 = NVIDIA L4 (Vulkan; driver 580 in
S3/S5, 615 from K5 on); M1 Max = the MacBook. This section was gathered by a sub-agent sweep; I spot-checked
L/k6:198-212, L/k9:183-197, F:317 and K2P:58 against the files. The K6, K0, K1, K1f, K3, K4 reports and the
interface ledger were read partly (greps and hit sections), not whole.

### 9.1 Requests of the RHI refused, deferred, or worked around

- **Multi-threaded recording**: never requested or offered in any document read. Only pipeline creation
  off-thread (F:201, LED:35; used by K8, L/k8:116) and cache writers off-thread (L/k9:101).
- **Serial daemon**: "a render job keeps its own frames in flight" (F:273, L/k3:83); jobs one at a time,
  two MRU renderers (LED:45).
- **Doc vs code**: K2P:58 says the battery runs "1–3 encoders per submission"; the code says "One
  CommandEncoder becomes one submission. A device records one encoder at a time" (`rhi.h:510-511`). Code
  taken; the plan's wording probably means submissions per frame **[inferred]**.
- **Async compute**: not admitted — 0% gain moving the composite there on L4 and M1 Max (S3:644); "does not
  compose" with the fused resolve (S3:1042, S3:1170); "no asynchronous compute queue, no fences" (K2P:35);
  stays out until a pass shows a gain (F:196).
- **Copy queue**: a capability only. +6% fps for readback on the L4's copy queue in S3 (178.4→189.1, S3:643);
  none on Apple (no separate engine). On by default since K2.e (LED:35, L/k2:382), but "No production path
  submits on Queue::Copy today" (L/k2:382) — confirmed in code (§7.2).
- **Staging**: uploads deferred to submit and pooled inside the backends (L/k2:44, F:195). Without pooling,
  per-write staging alloc/free was 30% of process time on the L4 and erased the transparency gain under frames
  in flight (S3:1162-1165). Vulkan: "Each resource gets its own dedicated allocation ... A sub-allocator will
  be needed if allocation counts matter" (L/k2:375).
- **Bindless / arrays**: entered as read-only resource tables, untracked by derivation (F:191, F:196); S3
  measured 39-45% less CPU recording per textured draw, GPU -5% (L4) / -20% (M2 Pro) at 100k draws (S3:646).
  No renderer pass uses a table today (no `arrayCount`, `arrayElement` or `NonUniformResourceIndex` in `cpp/render`, `cpp/media` or `shaders`).
- **Push constants, dynamic offsets**: refused — "no dynamic offsets and no push constants. Per-draw data is a
  storage-buffer record indexed by firstInstance" (S3:194-195, S3:234-235); push constants showed no gain on
  W-3d and -0.4 ms GPU only at 100k draws on the L4 (S3:645); "stay out until a pass shows a gain" (F:196).
- **Specialisation constants**: not in the RHI; K6 notes light-count variants then need a module/entry per
  count (L/k6:578) — the code compiles `fsOpaqueL0..L2` + dynamic as separate entry points
  (`cpp/render/tier1/src/internal.h:27-38`); only the native tile pass uses Metal function constants
  (`tile_mtl.mm:75`, `383-385`).
- **Indirect draws, stencil**: deferred, "additive" (F:196; S3:263). **Mesh shaders**: not tried (S3:1043,
  S3:1069). Half precision, 64-bit atomics, fragment interlock, 8x MSAA: out or unused capabilities
  (S3:649-651, F:196); interlock +1.2-1.4 ms on the L4 (S3:667); 8x +47% GPU (F:196, S3:651).
- **Barriers**: Vulkan layout change = full ALL→ALL barrier, 1.5-2.5 µs each (F:191, LED:35); three per
  shutter step on `f12`; `VK_KHR_unified_image_layouts` deferred to C11 (L/k2:380); reading Y10 as storage
  images would remove 5 of 6 per step on W-3d, ~0.1 ms/frame, C11 candidate (L/k6:97). Metal per-encoder
  consumer barriers measured redundant on M1 Max/M2 Pro, removal deferred to C11 (L/k2:379).
- **Declared-but-unbound groups**: a draw-time check was measured and not adopted — it raised library compile
  at daemon start from 1,213 to 1,434 ms (F:203).
- **Pre-pass buffer reuse refused**: reusing output buffers across surfaces cut a tape edit on the L4 from
  ~1.7 to 0.35 ms but needs "an encoder or submission identity from the RHI, visible at record time"; two
  attempts failed; ruled out with no RHI change (L/k8:87-102, L/k8:286-292; F:244 "C11").
- **K7**: "The RHI has no CPU-gated producer wait" (L/k7:198-201); Metal "has no RHI-level count of host
  reads" (L/k7:202-204). An encode that writes the frame cache must read back, so `cache_write` defaults off
  to keep zero-copy (L/k9:109-110, LED:77). Open items: "the readback sink's double copy", "the recording
  thread's untimed write cost" (L/k9:214-215); K9 guesses the fresh 8.3 MB `CpuFrame` per frame (L/k9:164,
  "a guess").
- **Binding-size ceilings**: Y5 refused past one storage binding (`Y5TooLarge`, F:219, L/k5:98); node pool
  ≤ 2^32 words (F:213); the WebGPU-era 128 MiB binding cap forced banded re-render in S3 (S3:304).
- **Native seam**: only the Metal `tile` variant (F:197, F:212, L/k2:63-67); its pipelines are not looked up
  in the `MTL4Archive`, so every process compiles them cold (L/k6:685).
- **Failure handling cost**: accepted with no fast path — smallest frame alone 1.101→1.236 ms on M1 Max,
  nothing measurable with 3 in flight or on Vulkan (F:204, L/k2:165-169).
- **Origin**: the first-round interface was shaped by core WebGPU (S3:630); the owner's later ruling lifts
  that constraint (CLAUDE.md, GPU scope).

### 9.2 Measured figures that say what bounds a frame

- **Frames in flight (S3 spike, L4, W-3d 1080p, 1 step)**: 3 in flight took the per-pixel A-buffer from
  117.0 to 178.4 fps (+52%), 2 in flight 176.1 (S3:642); Apple +13-19% (M1 Max), +5-13% (M2 Pro). Composed
  stack 240.6 fps = 4.15 ms/frame vs 4.22 ms one-frame GPU time: "the stack is GPU-bound" (S3:1138-1148).
- **Production Tier 1, mini, W-3d 1080p, GPU ms** (L/k6:198-207, checked): `abuf_px_cs` 23.14 at 1 step
  (build 10.30, resolve 10.98, composite 0.956, Tier 0 0.455) and 186.85 at 8 steps; `tile` 12.85 at 1 step
  (tile 11.24) and 106.17 at 8. S3's own programs 14.81 / 8.70 at 1 step — production is ~1.5x S3, 85-90% of
  the excess in the per-step list passes (L/k6:225). "GPU time equals wall time throughout: the frame is
  GPU-bound"; CPU submit 0.45 ms (1 step) / 3.05 ms (8 steps), hidden by frames in flight (L/k6:212, 220).
- **Production L4, GPU/frame**: W-3d 1080p 8 steps 34.5 ms (1 in flight) / 36.5 ms (3); 4K 126 / 131 ms;
  `f12` 4.98 / 5.20 ms (184 / 189 fps) (L/k6:68-76).
- **Tier 0 (W-math replay, hybrid64; F:317 checked, L/k5:104-111)**: L4 1080p CPU strips 0.79 ms vs GPU
  0.133 ms (1097 fps); L4 4K 1.16 / 0.541 (742); mini 1080p 0.51 / 0.436 (1753); mini 4K 1.29 / 1.747 (545).
  "The L4 is bound by the CPU strip builder and the mini by the GPU's store at 4K" (F:317). Resolve is
  "bound by storing Y5" (~2x S1's GPU time); cheaper layouts (12 B records; skipping untouched tiles, >97% of
  W-math's) are C11 candidates, unbuilt (L/k5:117, F:219). 4K W-illus: L4 17.0 ms strips / 9.80 ms GPU;
  mini 30.9 / 49.3 (L/k5:123-126).
- **Whole frame incl. readback & cache (K9, master-1080p, 240 frames, ms/frame, mini / L4; L/k9:139-147,
  202-207)**: GPU only 0.549 / 0.961; no cache 1.918 / 2.012; cold cache writing 2.588 / 5.072; warm hit
  1.003 / 1.093 (mostly zstd decode). "About 1.4 ms per frame on the recording thread is outside every part
  the tool times" (L/k9:164). **[inferred]** For light 2D frames, readback + CPU frame handling on the single
  thread costs more than the GPU.
- **Encode (pld-media-bench, L/k7:140-181, F:321-322)**: L4 zero-copy NVENC 822 fps 1080p / 363 fps 4K
  end-to-end vs readback→HEVC 242 / 56; mini zero-copy 194 / 51.6 vs readback 186 / 50 — "the hardware
  encoder is the ceiling. It caps at about 55 fps at 4K, whichever path feeds it" (L/k7:179-180); zero-copy
  buys CPU (1.1 vs 9.4 ms at 4K). FFV1 lossless bound by ffmpeg: 15 ms/frame (mini) / 22 ms (L4) at 1080p
  (L/k7:181). VT depth 8 → 145 fps vs 194 at depth 16 (L/k7:106-111). S3: W-3d + zero-copy NVENC 223.2 fps
  at 1080p, GPU 98-100%, NVENC 13-18% (S3:1150-1159). NV12 conversion 0.11 ms at 1080p, 0.29-0.40 ms at 4K
  on Apple (S3:876).
- **Multiple encoder sessions (S3:931-947)**: L4 NVENC 896 / 1,659 / 1,621 fps for 1 / 2 / 4 sessions at 1080p
  (two engines); at 4K one session already uses both. NVENC cannot pin a session to an engine. Apple: two
  sessions not exercised (S3:889, S3:1075).
- **Expression pre-pass (K8 production, per 2^20 samples; L/k8:192-200, F:323)**: tape frame 0.211 ms (L4) /
  1.196 ms (mini); kernel 0.085 / 0.241; tape edit to first dispatch 1.63 / 0.22 ms (L4's is almost all five
  buffers + a group, L/k8:221-223); kernel edit 10.4 / 18.0 ms; 200-term epicycle tape frame 59.8 / 356 ms vs
  kernel 0.55 / 5.97. Pipeline creation: `vkCreateComputePipelines` 9-10 ms "whatever the source"; Metal
  library 7-12 ms + pipeline 10-15 ms (S5:107-109); 20 pipelines 191 ms serial vs 29 ms on 8 threads (L4),
  396 vs 84 ms (M2 Pro) (S5:111).
- **Daemon start**: library compile 1,213 ms (F:203); build-id hash ~50 ms (F:274, L/k3:56).

### 9.3 The edit loop as measured (G4, L/k9:183-197, checked)

`scene.py --lint --sheet` at 1080p, warm daemon, medians of 7, edits that change what is drawn: total
0.52-0.80 s (mini) and 0.37-0.72 s (L4). Sheet (12 cells, 7-12 rendered) 0.082-0.103 s (mini), 0.108-0.140
s (L4); lint 0.002-0.029 s; `import palladion` + interpreter start 0.31 s (mini) / 0.17 s (L4) = 41-65% /
23-48% of the loop; daemon build stages "a few milliseconds"; the rest is the scene script's own construction.
"A warm interpreter or lazy imports is where the loop would be won." **[inferred]** GPU rendering is a
minority of today's edit loop; the sheet's cost is 12 serial full-size renders each followed by a blocking
readback, a CPU downscale, a zstd cache write, and one PNG encode (§6).

### 9.4 Sharding, chunks, concurrency in the documents

- C7 owns chunks, closed GOPs, concurrent sessions, other codecs and `--frame-range` workers (F:252, F:552);
  nothing built. No design for cross-machine rendering beyond the spec's seam rule.
- Constraints a shard design meets: the render epoch includes device fingerprint and driver, so frame keys do
  not carry across drivers (S3:1194); two NVIDIA GPUs differ by one code on 10 of 2,073,600 pixels
  (S3:1002-1004); the frame cache and package hashes are same-host properties (L/k9:61, L/k9:306-324); the
  cache layout is `<cache root>/frames/<epoch>/<hh>/<key>.frame`, written only by `palladiond` (LED:77).

### 9.5 Document claims that look stale (flagged by the sweep, not resolved)

- F:201 says the copy queue is off by default until K2.d; F:203 / LED:35 / L/k2:382 say on since K2.e (code:
  on, `preset.cpp:115`).
- L/k9:21-41 describe the 2026-12-09 hand-off state ("no frame cache", "no encode or frame job"); L/k9:98-124
  and the code show them built.
- S3's first-round interface text (S3:178-211) is superseded by its F2 revision (S3:628+) and F:196.
- S3/S5 figures are on L4 driver 580; K5-K9 on 615. S3's composed-stack figures predate production code;
  L/k6:77 says production later beat S3's stack on the same W-3d configurations (27.3 / 7.7 vs 21.0 / 6.1
  fps), so S3's numbers are not a ceiling.
- Mini rows of K7 and K8 were taken at load 16-21 or without the lock, "to retake at recomposition" (F:321,
  F:323); not known to be retaken.
- The design spec says the static-view path exists by snapshot equality (`palladion-design.md:106`); the code
  has no such path (§3).

---

## 10. Facts most likely to matter for a redesign (my reading, not a recommendation)

1. One thread does everything per job: snapshot evaluation, hashing, Tier-1 CPU prep, Tier-0 strip build
   (parallel inside, but one frame at a time), recording, readback, PNG/cache hand-off (§0, §6).
2. GPU work of successive frames is serialised by shared per-renderer targets (Y10, 4x MSAA targets,
   A-buffer heads/nodes, run accumulators); slots duplicate only uploads, outputs and bind groups (§1.4,
   **[inferred]**).
3. Every frame pays: all uploads staged and copied on Vulkan (and on Metal whenever anything is in flight);
   1-10+ bind groups created and destroyed; a CPU wait in `finish` for Tier-1 counter readback; for
   render/sheet/frame jobs and every cache write a blocking full-frame readback that drains the pipeline
   (§1.5, §2, §7.2).
4. No reuse of 3D results across frames (static-view reuse unbuilt), no per-region/tile skipping, no
   multi-frame batching in one submission (§3).
5. Measured bounds: heavy 3D frames are GPU-bound in the list passes (production ~1.5x S3's own programs);
   light 2D frames are bound by CPU strips (L4) / Y5 stores (mini 4K) and, end to end, by ~1.4 ms/frame of
   untimed recording-thread work and readback; 4K encode on the mini is capped by VideoToolbox at ~55 fps
   per session; the edit loop is dominated by Python start-up, not rendering (§9).
