# Architecture revision, spike B: the GPU layer shaped from the native APIs (findings)

The question (architecture revision, 2026-12-10): how fast do today's rendering algorithms go when the layer under them is shaped from Metal 4 and Vulkan 1.4 as they are, and the frame is executed as an offline renderer can; and what interface is that. Algorithms stay as they are (faster 2D algorithms are spike A's). The design this answers to is the revision's text, sections 4.6 (v3) and 4.12 (as rewritten after the critic's third round).

Everything here is on the local branch `spike/gpu-layer` (never pushed), under `spikes/gpulayer/`. Nothing on `main` changed. Machines: `mini` (Apple M2 Pro, Apple8, macOS 27.0, Metal 4), `palladion-l4` (NVIDIA L4, driver 615.71.10, Vulkan 1.4.351), the MacBook (M1 Max, Apple7: compile only, no GPU work), `palladion-cpu` (builds).

## 1. Verdict

**How fast.** Production's 2D algorithms, unchanged and bit for bit, on a layer shaped from Metal 4 and Vulkan 1.4 and run as an offline renderer can (no CPU wait per frame, a worker per core with each frame on one core, the resolve fused into the output), on W-math against production's frame loop:

| Machine | Resolution | Workload | Production's frame loop | The layer, frame delivered to the CPU | The layer, consumer on the GPU (RGBA8 / NV12) | Bound after the changes | Commit | Uptime token |
|---|---|---|---|---|---|---|---|---|
| mini (Metal 4) | 1080p | W-math, 120 frames x 5 | 433 fps | 3,012 fps (7.0x) | 3,084 / 1,983 fps | neither saturated: GPU 85% busy, CPU strip build next (1.8 ms a frame per worker) | `spike/gpu-layer-frames` sources at `1d8f71eb` (with the layer at `2dd40125`; later commits add scripts and notes only) | macOS: none (timed gate hold) |
| mini (Metal 4) | 4K | W-math | 146 fps | 928 fps (6.4x) | 967 / 558 fps | GPU (0.97 ms a frame) | the same | the same |
| L4 (Vulkan) | 1080p | W-math | 425 fps | 1,567 fps (3.7x) | 2,237 / 3,304 fps | delivered: the CPU's memcpy of the frame; on the GPU: GPU 84% busy, CPU strip build next (2.5 ms) | the same | `cae81ee8-9fda-46d2-a59b-af998dfb9945` |
| L4 (Vulkan) | 4K | W-math | 119 fps | 388 fps (3.3x) | 649 / 1,143 fps | delivered: the memcpy (2.4 ms a frame); on the GPU: GPU (1.44 ms RGBA8, 0.75 NV12) | the same | the same |

Every figure is timed (section 5); the layer's frames equal production's bit for bit in every configuration of the identity set, on both machines at both sizes (section 4). Where the gain comes from, in order: no CPU wait per frame (1.4x to 2.2x alone), a worker per core (1.5x to 3.1x alone), fusion (halves the frame's GPU time). The interface's own changes, the root pointer with a global table and direct mapped writes, are neutral for speed (within 1%); their worth is what they remove (bind groups, layouts, staging, upload ordering) and that synchronisation stays provable.

**What bounds a finished file is elsewhere.** Production's encode job on the example scenes is bound by the mini's hardware encoder (192 fps at 1080p, 52 at 4K, on every scene, against render ceilings of 533 to 2,782 and 145 to 845) and, on the L4, by the CPU's strip build for 2D at 1080p and by the GPU for 3D at 4K (5.1). So on the mini the layer's gains reach a file only with spike D's encoder work; on the L4 they reach it for 2D directly.

**Choices, each against the alternative a reader of `cpp/rhi` expects** (section 2 holds the full table):
- Mapped arenas, a pushed block with a root pointer, a global texture table, one binding path (descriptor indexing; the heap is absent on KosmicKrisp): kept. Neutral for speed, simpler, and run on both GPUs.
- Many recorders, one submitter, frames in parallel each on one core: kept; the largest gain.
- Packs of frames recorded phase by phase: not a default. They pay each barrier once, but barriers were not the cost, and on the L4 they raised the GPU time per frame (likely L2 locality of the Y5 intermediate).
- The frame target straight into host-visible memory: per backend. A gain on the unified mini, a loss on the L4 across PCIe. CPU writes into the L4's BAR are free; GPU writes into host memory are not.
- Synchronisation by ownership class with derived global barriers and a join at submit: kept; proved on both GPUs by bit identity against an oracle over random graphs, single and multi-list, with negative controls (section 3).
- Fusion: kept, with contraction pinned off at build time (Metal pragma, SPIR-V `NoContraction`), which costs nothing measurable and makes the fused output's identity a guarantee (section 4).
- A package paint: the resolve specialised over the paint's type (form (ii)) costs 0 to 20% of the fused frame's GPU time; a separate kernel with a frame-sized product (form (i)) costs 16% on the L4 and 128% on the mini (section 6).

## 2. The interface (`spikes/gpulayer/include/palladion/gpu/gpu.h`)

rhi.h's three binding rules are kept, word for word in intent: (1) a pass declares what it touches and synchronisation is derived; (2) submit never blocks, completion is per serial, a failed submission is never taken for a completed one; (3) the hand-off contract. What changed is every noun under them.

| Choice | The alternative a reader of `cpp/rhi` expects | Why, and the evidence |
|---|---|---|
| Memory is a few large mapped **arenas** (CPU pointer and GPU address), sub-allocated as Regions; four memory classes (Resident, Stream, Scratch, Readback) | one buffer per resource, `writeBuffer` copying into it (today: renderer vector to staging to GPU on Vulkan; staged on Metal when a frame is in flight) | The L4 exposes all 22.49 GiB of VRAM as device-local, host-visible, coherent (type 4: resizable BAR); KosmicKrisp and Apple GPUs are unified. A mapped write needs no copy and, into Resident memory written before submit, no dependency. Cost of mapped against staged: §5. |
| One **pushed block** of at most 128 bytes per dispatch or draw, whose first field is by convention the root pointer; textures and samplers are 8-byte **handles** in memory (Slang `DescriptorHandle<T>`) | bind groups and layouts per pipeline, made per frame to pick a uniform offset | Vulkan `maxPushConstantsSize` is 256 on both Vulkan executors; Metal's argument table is snapshotted at each dispatch, so one table per recorder rewritten per dispatch is correct (smoke tests on the mini). Resource ids in structs need argument buffers tier 2 (Apple6). The pinned Slang (2026.23.1) emits working pointers on both targets: `T device*` in MSL (`float4*` becomes `packed_float4 device*`), PhysicalStorageBuffer in SPIR-V; checked by `spirv-val`, `xcrun metal`, and every GPU test on both machines. Cost of the binding change measured apart: §5. |
| **One binding path**: buffer device addresses plus descriptor indexing, the table as Slang's default bindless layout (set 0; samplers at binding 0; sampled and storage images sharing binding 2 as one `VK_EXT_mutable_descriptor_type` binding) | `VK_EXT_descriptor_heap` (the API's newest shape) | The L4 has the heap (rev 1: sampler, image, buffer descriptors 32, 32, 16 bytes; `maxPushDataSize` 256); KosmicKrisp has not, and the rule is one path on every executor. Adopting it later needs no second SPIR-V: `VkShaderDescriptorSetAndBindingMappingInfoEXT` maps set 0's two bindings onto the two heaps. Not measured: no executor set would let it bind. |
| **Many recorders, one submitter**: a Recorder per thread (Metal 4: a command allocator per list, an argument table per recorder; Vulkan: a command pool per recorder), `Device::submit` takes lists in a stated order as one queue submission | one thread, one encoder at a time, one frame one submission | Metal 4's allocator serves one command buffer at a time (header text), so a recorder with several open lists takes one per list. One queue; a copy queue would enter only behind a multi-queue stress test, and nothing here needed one. Cost: §5. |
| **GPU-sized work**: indirect dispatch and draw from a Region; `GpuBumpState` (counter, capacity, overflow flag) read at completion | CPU-sized dispatches only | Smoke test `GpuSizedWork` on both. Determinism rule: GPU allocation keeps same-host bit identity only by count plus prefix sum, order-insensitive consumers, or a sort by a total key. |
| Synchronisation **by ownership class** (Resident, FrameLocal, SharedDerived, EncoderSurface; Tracked as the fallback), barriers **derived per list** over the execution plan as recorded, **global** barriers, a **join** at submit | per-resource tracking with layout transitions, per-encoder scopes, two queues, uploads into an open encoder (`cpp/rhi/src/common.cpp`) | §3. |
| Images stay in one layout (`GENERAL`; `VK_KHR_unified_image_layouts` makes it optimal) | derived layout transitions | The extension is present on the L4 and KosmicKrisp. Metal has no layouts. So the derivation has no layout state. |
| **Floating-point contraction pinned off at build time**, module-wide, on both backends | fusion refused where contraction is uncontrolled (4.12, condition 4) | §4. |

Departures the backends needed, each now stated in the interface or the notes:
- Metal: Slang places a module's pushed blocks at `buffer(0)`, `buffer(1)`, … in declaration order and gives every entry all of them; the backend reads each entry's indices from its MSL and binds the block at each. A module may not mix a global pushed block with `uniform` entry parameters. Per-entry reflection in the shader tool would remove the scan.
- Metal: pushed bytes live in per-list 64 KiB Stream chunks returned at completion, not a ring closed at submit (the submitter is another thread than the recorder).
- Metal: a full queue barrier at the start of every encoder after a list's first. The derivation treats a barrier as global over the list, and Metal's intra-encoder barrier covers its own encoder only. Cost: a list that changes encoder kind (3D: render then compute) cannot overlap earlier frames past that point. The 2D path is one compute encoder per list and never pays it. An `MTLFence` per list would scope the wait; it is unprobed.
- Both: pins are released when a list is recycled (its recorder's next `begin`), not at completion itself; a list ended and never submitted cannot be dropped through the interface (a gap: `Recorder::discard` is the fix); a Recorder must not outlive its Device.

## 3. Synchronisation stays provable

**The derivation** (`spikes/gpulayer/src/common/sync.{h,cpp}`, 450 lines, shared by both backends). A list is derived while it is recorded, from an empty state: a resource's first use in the list is a requirement, later uses get barriers from the list's own obligations. Barriers are global, so one barrier covers every earlier write of its source stages, whatever the resource, and a pack of frames recorded phase by phase pays each barrier once. Results are memoised by the list's shape (a trie over passes, each a pass's uses as ordinal, stages, access, write/overwrite, ownership), so the derivation runs once per shape. At submit, under the submit lock and in submission order, each list's requirements meet the resources' global obligations: at most one barrier before the list, recorded in a small command buffer of its own placed ahead of it (Vulkan: a pipeline barrier, whose scopes span command buffers in submission order; Metal 4: a producer barrier, `barrierAfterStages:beforeQueueStages:`, in an otherwise empty encoder).

**Ownership** removes most joins. Resident (written by the CPU into mapped memory before submit, immutable after) and SharedDerived (one producer, immutable after its serial, the first reader joins once) are pinned at lookup and released at completion; `destroy` waits for the pins. FrameLocal memory (`FrameSlot`) joins nothing right after its slot is acquired, because the slot's last frame completed and its contents are dead; a frame recorded across several lists joins its own earlier lists as any resource does. Completion is never taken as visibility: a later read of what a completed submission wrote still gets a join. `Access::Overwrite` lets observed completion retire write-after-write and write-after-read ordering.

A correction made during the spike: FrameLocal first skipped the join unconditionally, which left a frame recorded across several lists unordered against its own earlier lists. The randomised graphs, cut into several lists, would have exposed it; it was found in review of the model before they ran, and the rule above replaced it.

**The proof carries to many threads and packs** as cpp/rhi's did, by bit identity against an oracle and by negative controls:
- `SyncMode::Oracle`: a full barrier before every pass and between every two lists, one submission in flight. `SyncMode::DropPassBarriers`, `DropListJoins`, `RetireWritesForReads`: Derived with one part removed.
- `pgl_graph_test`: random execution plans from a small vocabulary (fill, a mixing kernel slow enough to race, copy, buffer to texture, texture to buffer, and a package kernel inserted after a texture is written), recorded as packs of 1 to 4 frames phase by phase in FrameLocal memory of separate slots. Derived must equal Oracle bit for bit for every buffer and texture of every frame; dropping in-list barriers must change some graph. The second test cuts the same graphs into several lists at random steps, records each list on a thread of its own, submits them together or one by one, and must equal Oracle's single list; dropping the joins must change some graph.
- `pgl_sync_test` (no GPU): the derivation's cases, and the memo against a fresh derivation over 400 random shapes. `PGL_SYNC_CHECK=1` compares memo and fresh derivation in every list of a GPU run.
- Per-backend probes of each barrier kind against a negative control on a workload built to race (`pgl_metal_probe`): the join, the intra-encoder barrier, the barrier before an indirect argument read.

Results (untimed runs):

| | mini (Metal 4) | L4 (Vulkan) |
|---|---|---|
| `pgl_smoke_test` (Derived, Oracle) | 18/18; 30 repeats with `PGL_SYNC_CHECK=1`; 10 under the Metal debug layer and shader validation | 20/20; 5 repeats; 20/20 under validation (synchronisation validation included) with zero messages |
| `pgl_graph_test`, one list per pack | Derived = Oracle over 24, 300, 60 (validation) and 100 graphs; negative control changed 1/24, 13/300, 41/60, 5/100 | Derived = Oracle over 24 and 100 graphs; negative control changed 21/24, 70/100 |
| `pgl_graph_test`, the same graphs cut into lists recorded on a thread each, submitted together and one by one (at 2dd40125) | Derived = Oracle's single list over 100 graphs, three groupings each; dropping the joins changed 99/100 | the same over 100 graphs; dropping the joins changed 14/100 |
| barrier probes | join: control fails 14-18/20, Derived 0/20; intra-encoder and indirect: control 20/20, Derived 0/20 | (not probed apart; the graph test's control fails 21/24) |

The negative control is weak at full speed on the mini (a race must actually occur), so the test's default is now 100 graphs.

**A negative control can hang an Apple GPU.** In the frame harness, the in-list barrier dropped on Metal (`--sync drop-pass`, untimed, 2026-12-11 about 06:32Z) gave no wrong pixels: the GPU made no progress, the backend's watchdog aborted the process after 20 s ("submission 14 outstanding with no progress"), and the process then stayed in the exiting state (`?E`) through SIGKILL for at least 18 minutes, presumably until the hung command buffer leaves the GPU. A second run did the same at submission 40. The likely mechanism (not established): without the barrier the resolve reads a tile's command count before it is written and loops over garbage. So: a crash-only abort does not free an Apple GPU from a hung command buffer, which bears on production's watchdog as much as on this layer; and mutation runs on Metal belong where a hang is acceptable, behind an explicit switch. The random-graph test's kernels are bounded whatever they read, which is why its controls change bits instead of hanging.

The rule that came out of it: **a negative control is safe on an Apple GPU only if no loop bound or index in any kernel it can reach depends on data another pass writes.** The graph test meets it (fixed loop counts, indices from the thread id), so its controls stay, as the only proof of the joins on Metal, run on the mini only, never on the MacBook, and never inside a timed turn or as the last thing before one. The frame harness's mutations do not meet it (the resolve's loops are bounded by counts another pass writes), so on Metal they run only with `--allow-hang`.

**What a validation layer can check of this design.** Vulkan synchronisation validation sees copies and fills only: with the in-list barrier dropped it reported fill-then-copy and was silent for a shader write by address then a copy, a storage write through the table then a texture copy, a fill then a shader read by address, and a shader write then an indirect read (its shader-access heuristic changes nothing). So zero reports from it prove nothing about shader accesses; bit identity against the oracle is the only proof there. GPU-assisted validation does check buffer device addresses: with 64 KiB of mapped memory past each arena, a read just past an arena's end was reported per invocation, naming the arena; a read landing inside another live buffer is valid to it by construction. No CPU Vulkan driver exists on `palladion-cpu` (no ICD, no Mesa package), so the guard-region test on a CPU executor was not run.

**What of `cpp/rhi/src/common.cpp` survives** (1,399 lines plus `common.h`'s 588):
- *Goes:* bind groups and resource tables as a special case (`appendGroupUses`, the table settle and confirm machinery, `markTables`, about 150 lines); image layouts and transitions (`layoutClass`, the transition rule in `deriveOne`); the copy queue's cross-queue waits; per-encoder scopes (replaced by global barriers, and on Metal the full barrier at a later encoder); uploads into an open encoder with their leading and trailing dependencies (`deriveUpload`), since the CPU writes mapped memory before submit; four of production's six mutations (`SecondReaderUnordered`, `LateUploadDropped`, `DeclaredWriteDropsWait`, `OwnWriteMasksOtherQueue`), whose mechanisms are gone.
- *Simplifies:* the obligation model (accumulated writes and reads, visible (stage, access) pairs, a read needs a dependency only for pairs not yet covered) survives as is, restated per list with a join; `CompletionRetiresWrites` survives as `RetireWritesForReads`.
- *Survives:* descriptor checks, copy checks, the hand-off held state, per-submission outcomes, the watchdog (`stallAbort`), the error channel.
- *Left to derive with unified layouts:* only execution and memory dependencies, per list and at the join. No layout, no queue ownership, no table state.

## 4. Today's 2D path on the layer, fusion, contraction

**The port.** `spikes/gpulayer/frame/port_shaders.py` generates the layer's 2D shaders from production's (`shaders/tier0/tier0_resolve_common.slang`, `shaders/frame/composite_common.slang`, `composite_2d.slang`) at build time, replacing only the binding (the ParameterBlock becomes the pushed block, field names kept) and the target store; each replacement must match exactly once, so a production change fails the build instead of drifting. Variants: resolve to Y5, composite, and the fused resolve-to-output (`fused2d`), each with a texture or buffer target, as emitted and with contraction pinned off.

**Frame identity against production** (harness `pgl-frames`, branch `spike/gpu-layer-frames`; untimed, first report, to be confirmed in the harness notes):
- The configurations are a pairwise-covering set over the switches (every pair of switch values appears in some configuration: 12 configurations), not their full product: threads 1 to 28, packs 1 to 32, shuffled frame order, serialised or not, CPU wait or not, fused or not, texture, buffer or buffer-readback target, mapped or copied uploads, root pointer or bind groups, Derived or Oracle.
- L4 (Vulkan), W-math at 1080p and 4K: the layer's frames equal production's reference on all 120 frames in every configuration of the set. Example packages at 1920 x 1080: production's FrameRenderer, the reference and the layer (today's shape, and every change on with fused output) agree on foundation_seams' 1,228 2D frames, vertex_form's 522 and circle_area's 331 (Tier-1 frames left out; expr_surface is all Tier 1).
- mini (Metal), W-math at 1080p and 4K: every configuration of the set matched on all 120 frames (at 4K the configurations fitted to memory: one frame in flight per slot at packs of 4 and more, at most 10 threads). Example packages at 1920 x 1080: FrameRenderer, the reference and the layer (today's shape, and every change on with fused output) agree on foundation_seams' 1,228 2D frames and vertex_form's 522. One configuration of an earlier, unfitted run failed for memory, not for bits: 64 frame slots on one worker at 4K (about 12.7 GB of frame memory) gave `MTL4CommandQueueErrorDomain` error 1 on submission, reported as a failed submission (rule 2 held: no crash, no frame taken for completed); the matrix now fits slots to memory.
- So frame bits are independent of thread count, pack size, frame order and what was in flight (brief item 4), for every pair of switch values, on the backends and sizes listed.

**Fusion against the four conditions of 4.12.** (a) Nothing memoisable is fused across: the fused resolve elides Y5 only, which no frame reuses. (b) The elided product's storage rounding is applied: the fused kernel makes Y5's colour words with production's own cast (`f2h`) and decodes them as the composite does (`unpackHalf2`, exact), then runs the composite's own text (`closeRun`, `writeFinal`, extracted verbatim). (c) The unfused chain is the oracle, per device: fused output equals the unfused chain bit for bit on every W-math frame at 1080p and 4K, to RGBA8 and to NV12, on both the L4 and the mini, both as emitted and with contraction pinned off (first harness report). As emitted, both kernels contract the composite's arithmetic the same way, so the elided product changes nothing; pinning contraction off is what makes that a guarantee rather than an observation. (d) Contraction:

| | `a*b+c`: inputs where one rounding and two differ | GPU gave one rounding | GPU gave fused | `c+(1-a)*b` | one | fused |
|---|---|---|---|---|---|---|
| mini, MSL as emitted, `MTLMathModeSafe` | 146,110 | 0 | 146,110 | 146,819 | 0 | 146,819 |
| mini, `#pragma METAL fp contract(off)` | 146,110 | 146,110 | 0 | 146,819 | 146,819 | 0 |
| L4, SPIR-V as emitted | 146,110 | 0 | 146,110 | 146,819 | 0 | 146,819 |
| L4, `NoContraction` on every float operation | 146,110 | 146,110 | 0 | 146,819 | 146,819 | 0 |

(`pgl_contract_test`, 2^20 uniform inputs in [0, 1]; untimed.) So:
- **`MTLMathModeSafe` does not forbid contraction.** MSL specification 4.1 (2026-06-04), section 1.6.3, p.16: "If you set the option to safe, it disables unsafe floating-point optimizations … This sets the FP contract to on"; p.16-17: "on allows contractions with[in a] statement". The front end shows it (`xcrun metal -fmetal-math-mode=safe -S -emit-llvm`): `a*b+c` becomes `llvm.fmuladd`, which the GPU's compiler fuses on every input. With the pragma under safe math the front end emits plain `fmul` and `fadd` with no fast-math flags. The pragma with the default fast mode is not enough (it keeps `reassoc`).
- **Emitted SPIR-V is contracted by NVIDIA on every input**, as issue #261 suspected; `NoContraction` on every float operation gives one rounding per operation.
- Slang's `precise` emits `NoContraction` on SPIR-V and is dropped on Metal (warning E56005); there is no module-wide switch. The spike's shader tool (`pgl_shader(... NO_CONTRACT)`) post-processes the SPIR-V (decorates every `OpFAdd`, `OpFSub`, `OpFMul`, `OpFDiv`, `OpFNegate`, vector-times-scalar, matrix and dot result) and prepends the pragma to the MSL.
- So condition (d) can be met on both backends at build time instead of refusing fusion there; what it costs is §5's row. Transcendental functions and division keep implementation-defined precision, but the same instruction in two kernels compiled under the same mode is not covered by contraction; the fused-versus-unfused comparison above found no difference on either machine.

## 5. Measurements

All timed, under `tools/measure`, on 2026-12-11: the mini through `tools/gate hold mac --timed`; the L4 with uptime token `cae81ee8-9fda-46d2-a59b-af998dfb9945` on every row (unchanged before and after), no other GPU process inside the measurement lock before or after a batch (`nvidia-smi --query-compute-apps`), load 1.9 / 1.2 / 1.4 at the start. Raw rows: `spikes/gpulayer/results/*.jsonl`; harness sources at `1d8f71eb` on `spike/gpu-layer-frames` (later commits add only the supplementary scripts and notes), knock-outs `dc0c1151` (`spike/gpu-layer-ko`). Every layer row ran W-math's 120 frames five times (600 frames) and delivered each frame to the CPU (a memcpy of the tight frame out of Readback memory, what a CPU consumer pays); every repeat of a frame hashed the same, and no row had an error.

### 5.1 Production's encode job, knocked out part by part (example scenes)

Frames per second of the whole `encode` job through the hardware encoder, the median of three encodes after a warm-up, production's code (`spike/gpu-layer-ko`). Null sink: everything but the encoder (the render ceiling). Dispatches skipped: every CPU stage and submission, no GPU work (the CPU ceiling). One frame replayed: one frame's GPU work again and again with no CPU frame work (the GPU ceiling). One core: the CPU ceiling with the strip build on the job's thread alone. foundation_seams holds 343 distinct frames in 1,696; per-frame figures there count the held frames.

| Scene, preset | Host | Baseline (encoder) | Null sink | Dispatches skipped | One frame replayed | Dispatches skipped, one core | Strips on one core, ms | Strip pool, core-ms |
|---|---|---|---|---|---|---|---|---|
| vertex_form 1080p | mini | 192 | 1397 | 1414 | 1582 | 531 | 1.67 | 2.50 |
| vertex_form 1080p | L4 | 744 | 825 | 658 | 2413 | 303 | 2.74 | 5.12 |
| vertex_form 4K | mini | 52 | 441 | 983 | 429 | 310 | 2.97 | 4.33 |
| vertex_form 4K | L4 | 343 | 614 | 594 | 619 | 137 | 5.60 | 9.13 |
| expr_surface 1080p | mini | 192 | 533 | 1502 | 535 | 471 | 2.00 | 2.50 |
| expr_surface 1080p | L4 | 703 | 815 | 787 | 992 | 287 | 3.04 | 4.78 |
| expr_surface 4K | mini | 52 | 145 | 959 | 145 | 266 | 3.60 | 4.73 |
| expr_surface 4K | L4 | 247 | 275 | 618 | 275 | 161 | 5.54 | 8.07 |
| foundation_seams 1080p | mini | 196 | 2782 | 4031 | 1562 | 1816 | 0.42 | 0.61 |
| foundation_seams 1080p | L4 | 878 | 2731 | 2842 | 3589 | 1087 | 0.70 | 1.32 |
| foundation_seams 4K | mini | 52 | 845 | 3049 | 430 | 1138 | 0.74 | 1.06 |
| foundation_seams 4K | L4 | 444 | 1718 | 2175 | 700 | 667 | 1.23 | 2.14 |

- **The mini's file is bound by its hardware encoder**: 192 fps at 1080p and 52 at 4K on every scene, against render ceilings of 533 to 2,782 (1080p) and 145 to 845 (4K). Nothing below the encoder reaches a finished file on the mini until the encoder does (spike D's question).
- **The L4's 2D frame is bound by the CPU** at 1080p (vertex_form: dispatches skipped 658 fps, about the baseline's 744, against a GPU ceiling of 2,413), and the 3D frame by the GPU at 4K (expr_surface: null sink 275 = one frame replayed 275).
- **The strip build is the frame's CPU**, and today's pool spends more than it saves: on one core it is 1.7 to 3.0 ms a frame on the mini and 2.7 to 5.6 ms on the L4 (vertex_form, expr_surface), while the pool's workers burn 2.5 to 9.1 core-ms on top of the calling thread. One frame per core (the layer's worker per core) is the cheaper use of the cores.

### 5.2 The layer, one change at a time (W-math)

Frames per second, and in parentheses GPU time per frame in ms (the union of the submissions' GPU intervals over the frames). "Today's shape on the layer" is production's algorithms and frame loop on the new layer; each indented row adds one change to it; "all of them" is every change at once (a worker per core with a one-thread strip pool, packs of 8 frames at 1080p and 2 at 4K, one list in flight per worker, no CPU wait, direct writes, root pointer, target straight into Readback memory).

| Row | mini 1080p | mini 4K | L4 1080p | L4 4K |
|---|---|---|---|---|
| production (FrameRenderer shape: resolve, composite, blocking read, 3 in flight) | 433 | 146 | 425 | 119 |
| today's shape on the layer (1 thread, 1 frame per list, serialised, CPU wait per frame, copied uploads, bind groups, texture target) | 501 (0.60) | 234 (2.17) | 579 (0.40) | 177 (2.39) |
|   + root pointer instead of per-frame bind groups | 501 (0.61) | 235 (2.17) | 575 (0.40) | 177 (2.39) |
|   + direct mapped writes instead of copies | 504 (0.60) | 236 (2.15) | 583 (0.39) | 150 (2.39) |
|   + lists not serialised | 500 (0.60) | 236 (2.16) | 574 (0.39) | 140 (2.40) |
|   + no CPU wait per frame | 1101 (0.66) | 385 (2.53) | 1019 (0.45) | 257 (2.39) |
|   + 8 frames per list | 702 (0.58) | 257 (2.13) | 547 (0.60) | 149 (2.34) |
|   + a worker per core | 1337 (0.67) | 343 (2.68) | 1799 (0.46) | 378 (2.40) |
|   + root pointer and target written straight into readback memory | 528 (0.54) | 247 (1.85) | 543 (0.52) | 131 (3.03) |
| all of them (packs of 8 at 1080p, 2 at 4K) | 1363 (0.53) | 424 (2.12) | 1177 (0.58) | 227 (2.51) |
| all + fused resolve-to-output (no Y5) | 2499 (0.25) | 928 (0.96) | 1484 (0.32) | 247 (1.26) |
| all + NV12 output, unfused | 1400 (0.54) | 429 (2.15) | 2023 (0.41) | 571 (1.64) |
| all + NV12 output, fused | 1867 (0.45) | 561 (1.71) | 2738 (0.22) | 567 (1.20) |
| all, contraction pinned off | 1375 (0.52) | 429 (2.11) | 1321 (0.59) | 214 (2.64) |
| all + fused, contraction pinned off | 2503 (0.26) | 925 (0.97) | 1465 (0.32) | 189 (1.44) |
| reference: production's Tier-0 replay, resolve only, pipelined (pld-tier0-gpu) | 1748 (GPU 0.25) | 1190 (GPU 0.78) | 1421 (GPU 0.13) | 1029 (GPU 0.54) |

CPU per frame (ms; the stages a worker clocks: strip build, recording, submit, delivery; then the whole process):

| CPU ms per frame (strips / record / submit / delivery), process CPU | mini 1080p | mini 4K | L4 1080p | L4 4K |
|---|---|---|---|---|
| production | 0.67 / 0.070 / 0.000 / 0.61; 4.74 | 1.31 / 0.171 / 0.000 / 2.76; 11.55 | 0.50 / 0.068 / 0.000 / 1.23; 7.07 | 0.68 / 0.211 / 0.000 / 5.75; 18.91 |
| today on the layer | 0.43 / 0.012 / 0.008 / 0.21; 3.09 | 0.67 / 0.014 / 0.009 / 0.66; 5.33 | 0.49 / 0.024 / 0.014 / 0.50; 6.20 | 0.66 / 0.041 / 0.020 / 2.05; 11.24 |
| all | 1.61 / 0.006 / 0.002 / 0.48; 2.31 | 2.66 / 0.013 / 0.004 / 1.73; 4.76 | 2.46 / 0.012 / 0.003 / 0.64; 3.20 | 4.73 / 0.034 / 0.016 / 4.27; 9.31 |
| all + fused | 1.77 / 0.005 / 0.002 / 0.25; 2.13 | 2.67 / 0.010 / 0.004 / 0.80; 3.66 | 2.46 / 0.009 / 0.004 / 0.56; 3.12 | 4.54 / 0.026 / 0.014 / 3.91; 8.69 |


Frames per second against worker threads, everything else on (one-thread strip pool each):

| Thread sweep (all on) | mini 1080p | mini 4K | L4 1080p | L4 4K |
|---|---|---|---|---|
| 1 | 487 (0.46) | 202 (1.77) | 329 (0.58) | 68 (3.89) |
| 2 | 797 (0.52) | 291 (1.87) | 641 (0.58) | 140 (3.83) |
| 4 | 1426 (0.51) | 454 (2.10) | 1179 (0.58) | 150 (4.09) |
| 8 | 1446 (0.52) | 434 (2.12) | 1395 (0.58) | 144 (4.30) |

What the rows say:
- **The binding change and direct mapped writes cost nothing and gain nothing measurable** on either machine (within 1%, apart from the L4's 4K rows, which the memcpy of each frame dominates, below). The pushed block and the global table remove bind-group churn that was not a cost at this frame rate; mapped writes save one CPU copy of a few hundred KB a frame. Their value is the interface's simplicity (no layouts, no bind groups, no staging), not speed.
- **No CPU wait per frame is the largest single gain** on the mini (2.2x at 1080p, 1.6x at 4K) and large on the L4 (1.8x, 1.4x): today's loop leaves the GPU idle while the CPU builds the next frame's strips.
- **A worker per core is the other large one** (mini 2.7x / 1.5x; L4 3.1x / 2.1x), and it scales to 4 threads on the mini and 8 on the L4 at 1080p. Every frame stays on one core, so the strip pool's overhead (5.1) disappears.
- **Fusion halves the frame's GPU time** on both machines (mini 0.53 to 0.25 ms at 1080p, 2.12 to 0.96 at 4K; L4 0.58 to 0.32, 2.51 to 1.26) by removing Y5's write and read (16 bytes a pixel each way), and its frames are bit-identical to the unfused chain's (section 4).
- **Pinning contraction off costs nothing measurable** on the mini (1375 against 1363 fps, 2503 against 2499; 4K the same within 1%) or in the L4's GPU time at 1080p (0.59 against 0.58 ms unfused, 0.316 against 0.316 fused). The L4's 4K fused row with contraction off shows 1.44 against 1.26 ms of GPU time while its frame rate is bound by the frame's memcpy; with no difference at 1080p this is more likely interference than cost, but it was not repeated.
- **The final bound on the mini** (all changes and fusion): 2,499 fps at 1080p, GPU busy 63% of the wall time and the CPU about half of ten cores, so neither saturates (the remaining limit is frames in flight per worker); 928 fps at 4K, GPU-bound (0.96 of 1.08 ms). Against production's frame loop: 5.8x at 1080p, 6.3x at 4K.

### 5.3 What the L4 taught about a discrete GPU

The "all of them" configuration came out slower on the L4 than a worker per core alone (1,177 against 1,799 fps at 1080p; 227 against 378 at 4K). Kept as measured, because the design had assumed mapped memory is free on the L4, and it is not free in every direction:
- **Writing the frame straight into host-visible Readback memory slows the kernel**: the GPU writes it across PCIe (GPU time 0.52 against 0.40 ms at 1080p, 3.03 against 2.39 at 4K). On the mini, where memory is unified, the same change saves the copy (0.54 against 0.60, 1.85 against 2.17). Writes by the CPU into the BAR (Stream and Resident in device-local, host-visible memory) are free: direct uploads cost nothing, and Stream moved to system memory costs GPU time (0.43 against 0.39 ms at 1080p, 2.69 against 2.39 at 4K), because the GPU then reads the words across PCIe.
- **Packs of 8 frames phase by phase raised the GPU time per frame** (0.60 against 0.40 ms at 1080p). A likely mechanism, not established: Y5 at 1080p is 33 MB and fits the L4's 48 MB L2 when the composite follows its own resolve; eight resolves in a row push it to DRAM. Fusion removes Y5 and with it the effect. Packing pays barriers once per pack, but barriers were not this frame's cost.
- **At 4K the CPU's memcpy of each frame out of Readback memory bounds every row** (delivery 2 to 8 ms a frame per worker, about 33 MB a frame), which is why NV12 output (1.5 bytes a pixel) runs 2.5x the RGBA8 rate there. A consumer on the GPU (the hardware encoder reading the frame in device memory) does not pay it: section 5.4.

### 5.4 Supplementary rows: the frame target in device memory, and no CPU delivery

Granted after 5.3, same records (the L4's batch started at a load of 11.2 left by the batch before it; token unchanged; no other GPU process inside the lock). Every change on, one-thread strip pools, a worker per core; frames per second and GPU ms per frame:

| Row | mini 1080p | mini 4K | L4 1080p | L4 4K |
|---|---|---|---|---|
| every change on, the frame target in device memory (mini: Readback, unified), 1 frame per list, 2 in flight per worker, delivered to the CPU | 1493 (0.59) | 420 (2.16) | 1548 (0.46) | 385 (2.50) |
| the same, 2 frames per list, 1 in flight | 1567 (0.55) | 427 (2.10) | 1483 (0.60) | 387 (2.48) |
| the same as the first, fused, delivered to the CPU | 3012 (0.27) | 928 (0.97) | 1567 (0.37) | 388 (1.41) |
| fused, no CPU delivery (a consumer on the GPU) | 3084 (0.28) | 967 (0.97) | 2237 (0.38) | 649 (1.44) |
| fused to NV12 (texture target), no CPU delivery | 1983 (0.46) | 558 (1.72) | 3304 (0.19) | 1143 (0.75) |

- With the target in device memory and one frame per list, every change on beats a worker per core alone on the L4 at 4K (385 against 378) and nearly at 1080p (1,548 against 1,799, where the single-change row kept its CPU wait; the frame's memcpy is the limit either way). Packs of 2 again raised the L4's GPU time per frame (0.60 against 0.46 ms at 1080p).
- **The GPU-consumer ceiling** (fused, no CPU delivery): 3,084 / 967 fps on the mini and 2,237 / 649 on the L4. At 4K both are GPU-bound (0.97 of 1.03 ms; 1.44 of 1.54). At 1080p the L4's GPU is busy 84% of the wall time and the mini's 85%; the next bound is the CPU's strip build (1.8 ms a frame per worker on the mini, 2.5 on the L4).
- **NV12, fused, is the L4's best output** (3,304 / 1,143 fps; GPU 0.19 / 0.75 ms: it writes 1.5 bytes a pixel instead of 4), and **the mini's worst fused one** (1,983 / 558; GPU 0.46 / 1.72 ms, 1.7x the RGBA8 fused kernel). The cause on Metal is not found. The other lane's note (Metal expression kernels slowing 10 to 44% after a small source change, with lost occupancy from register pressure as one hypothesis) is the same kind of observation; the two kernels' MSL is what the build generates (`build/release/spikes/gpulayer/frame/pgl_shaders/fused2d.metal` and `fused_nv12.metal`, from `spike/gpu-layer-frames` at `5cf82dbb`), not committed.

### 5.5 Heavy 2D frames: a worker per core against threading inside one frame

Asked after the verdict, because the design had computed "about 120 to 156 fps with a frame per core" on the L4 from spike A's parts (W-illus-flat's strip build 179 ms on one core, 9.8 ms with 28 threads inside one frame; production's builder 209 / 13.2), against 26 fps for production as built. Inputs are spike A's (W-illus-flat: 10,055 draws a frame, 60 frames; S-60k: 60,000 draws, 8 frames), built with production's strip builder and with spike A's C0+ (`spike/tier0-native`, linked into the harness; its strips equal production's). Every row: fused output, frame target in device memory, direct uploads, root binding, one frame per list and at most two in flight per worker. Rows: (a) one worker whose strip pool has every core (today's threading inside a frame); (b) a worker per core, each building on one thread; and the sweep of (b) over workers. Each worker builds about 8 frames, so the whole-run rate includes start-up and tail; "steady" counts between the 10th and 90th percentile of delivery times. Every row's frames equal production's, frame for frame (identity on 42 rows on the L4, 36 on the mini, untimed, before timing). Timed: the L4 15:06-15:10Z (token `cae81ee8-9fda-46d2-a59b-af998dfb9945`, load 2.6 at the start, no other GPU process inside the lock), the mini 15:56-15:59Z (load 2.0 at the start, after a minute under 3). Raw rows: `spikes/gpulayer/results/*-percore-timed.jsonl`; harness `spike/gpu-layer-frames` at `bb8d7c60`.

**L4 (28 cores)**

| Input, size, builder | (a) one worker, full pool: fps GPU consumer / to CPU | (b) worker per core: fps GPU consumer (steady) / to CPU | strips CPU ms per frame per worker at 1, 2, 4, 8, 16, 28 workers | (a) strips wall ms | GPU ms per frame (a) / (b) | GPU busy (a) / (b) | process cores (a) / (b) |
|---|---|---|---|---|---|---|---|
| W-illus-flat 1080p, production | 57.8 / 59.2 | 93.9 (131.2) / 93.0 | 187 / 190 / 195 / 199 / 203 / 208 | 14.6 | 1.06 / 1.12 | 6% / 11% | 19.3 / 20.0 |
| W-illus-flat 1080p, C0+ | 81.0 / 88.3 | 101.1 (149.8) / 99.8 | 153 / 158 / 162 / 167 / 173 / 184 | 9.6 | 1.06 / 1.13 | 9% / 11% | 24.6 / 19.4 |
| W-illus-flat 4K, production | 36.5 / 35.0 | 56.6 (77.3) / 51.9 | 318 / 322 / 325 / 334 / 344 / 357 | 22.2 | 3.47 / 3.40 | 13% / 19% | 19.2 / 21.0 |
| W-illus-flat 4K, C0+ | 52.1 / 50.4 | 59.5 (85.2) / 58.0 | 264 / 272 / 274 / 283 / 296 / 320 | 14.0 | 3.38 / 3.41 | 18% / 20% | 22.0 / 20.0 |
| S-60k 1080p, production | 30.6 / 30.9 | 73.1 (96.7) / 72.7 | 237 / 242 / 245 / 254 / 259 / 274 | 29.3 | 1.17 / 1.05 | 4% / 8% | 16.3 / 20.7 |
| S-60k 1080p, C0+ | 69.2 / 70.1 | 69.0 (100.5) / 57.7 | 210 / 213 / 223 / 238 / 249 / 269 | 11.0 | 0.90 / 0.95 | 6% / 7% | 23.6 / 19.0 |

**mini (10 cores: 6 P + 4 E)**

| Input, size, builder | (a) one worker, full pool: fps GPU consumer / to CPU | (b) worker per core: fps GPU consumer (steady) / to CPU | strips CPU ms per frame per worker at 1, 2, 4, 8, 10 workers | (a) strips wall ms | GPU ms per frame (a) / (b) | GPU busy (a) / (b) | process cores (a) / (b) |
|---|---|---|---|---|---|---|---|
| W-illus-flat 1080p, production | 47.5 / 47.8 | 50.2 (55.8) / 51.4 | 119 / 125 / 131 / 155 / 165 | 20.1 | 9.32 / 10.17 | 44% / 51% | 8.5 / 8.4 |
| W-illus-flat 1080p, C0+ | 57.0 / 56.6 | 58.1 (67.5) / 57.5 | 103 / 106 / 112 / 136 / 144 | 16.3 | 9.17 / 10.71 | 52% / 62% | 8.8 / 8.5 |
| W-illus-flat 4K, production | 28.7 / 29.3 | 28.5 (32.0) / 31.3 | 194 / 213 / 209 / 267 / 280 | 33.1 | 23.30 / 26.29 | 67% / 75% | 8.4 / 8.1 |
| W-illus-flat 4K, C0+ | 34.2 / 34.7 | 31.0 (35.9) / 32.0 | 177 / 181 / 189 / 233 / 250 | 27.4 | 23.31 / 25.81 | 80% / 80% | 8.7 / 7.9 |
| S-60k 1080p, production | 29.5 / 30.1 | 40.0 (43.8) / 40.2 | 141 / 156 / 163 / 197 / 210 | 32.8 | 9.85 / 10.87 | 29% / 43% | 7.9 / 8.5 |
| S-60k 1080p, C0+ | 43.2 / 42.4 | 39.9 (44.5) / 40.2 | 134 / 140 / 155 / 196 / 211 | 21.9 | 8.49 / 10.95 | 37% / 44% | 8.9 / 8.5 |

- **On the L4 the estimate holds for a long render.** W-illus-flat at 1080p with production's builder: a worker per core gives 131 fps steady (138 in an untimed 24-frames-a-worker run, 116 over that whole run) against 58 for one worker with the full pool, and inside the design's 120 to 156. Over the short timed run it is 94: each worker's first frame and the tail weigh on 8 frames a worker.
- **Memory bandwidth costs the one-thread build 11 to 16% at 28 workers** on the L4 (W-illus-flat 1080p 187 to 208 ms, 4K 318 to 357, S-60k 237 to 274): a real effect, too small to break the estimate.
- **The idle cores in the short rows were start-up, not a lock** (untimed profile, L4): 24 of 28 cores busy over the longer run against 20 in the short one; each build 13% off a CPU against 27%; voluntary context switches the same per run whatever its length (a fixed start-up cost); no hypervisor steal (0.03%), no SMT (28 single-thread cores), and keeping large buffers out of their own mappings changed nothing. About 4,000 minor page faults a frame (16 MB of freshly touched memory) remain, not chased.
- **C0+ narrows the gap** (one worker with the pool 81 fps, a worker per core 150 steady at 1080p), because its build parallelises better inside a frame (9.6 ms with 28 threads).
- **On the mini a worker per core gains little, because the GPU becomes the limit.** The fused resolve of a W-illus-flat frame takes 9 to 11 ms of the M2 Pro's GPU at 1080p and 23 to 26 ms at 4K (1.1 and 3.4 ms on the L4), so the GPU is 50 to 80% busy; and the one-thread build costs 38 to 44% more at 10 workers than alone (119 to 165 ms), as the last four of its ten cores are efficiency cores and the GPU shares the memory. A heavy frame's resolve on Apple GPUs is spike A's question as much as this one.

## 6. A package paint: separate kernel or specialised resolve (4.12, "What generality costs")

Built (`spikes/gpulayer/frame/shaders/paint*.slang`): the test paint is a two-octave value noise between two colours (`Grain`, an `IPaint` with `Params` and `eval`), modulated by each draw's colour. Form (i): a package kernel (its block by value, a table index, no pointer) writes a frame-sized RGBA16Float product rounded with Y5's own half cast, so the store is exact whatever the device's conversion rounding; the resolve reads it where a command's paint is the package paint. Form (ii): the resolve specialised over the paint's type at build time, evaluating it only where a command covers the pixel, with the same rounding. Both on the unfused chain and the fused output.

**Bits.** Form (i) equals form (ii) bit for bit, and fused equals unfused for each form, with the paint on every draw and on one draw in 16, as emitted and with contraction pinned off, at 1080p and 4K, on both machines.

**Time** (frames per second, GPU ms per frame in parentheses; every change on, the paint on every draw or on one draw in 16; the L4's frame rates are bound by the frame's memcpy as in 5.3, so read its GPU times):

| Paint row (all + paint) | mini 1080p | mini 4K | L4 1080p | L4 4K |
|---|---|---|---|---|
| no paint, unfused | 1363 (0.53) | 424 (2.12) | 1177 (0.58) | 227 (2.51) |
| no paint, fused | 2499 (0.25) | 928 (0.96) | 1484 (0.32) | 247 (1.26) |
| (i) separate kernel, every draw, unfused | 901 (0.82) | 305 (3.04) | 1307 (0.65) | 211 (2.87) |
| (i) separate kernel, every draw, fused | 1437 (0.57) | 432 (2.20) | 1524 (0.37) | 246 (1.47) |
| (i) 1 draw in 16, unfused | 1022 (0.77) | 310 (2.99) | 1323 (0.64) | 199 (2.80) |
| (i) 1 draw in 16, fused | 1431 (0.57) | 431 (2.19) | 1562 (0.37) | 249 (1.47) |
| (ii) specialised, every draw, unfused | 1306 (0.55) | 420 (2.17) | 1315 (0.59) | 218 (2.50) |
| (ii) specialised, every draw, fused | 2326 (0.30) | 826 (1.10) | 1560 (0.32) | 269 (1.27) |
| (ii) 1 draw in 16, unfused | 1372 (0.53) | 428 (2.13) | 1269 (0.59) | 228 (2.47) |
| (ii) 1 draw in 16, fused | 2394 (0.27) | 873 (1.03) | 1497 (0.32) | 278 (1.26) |

- **Form (ii) costs the fused frame 0 to 20% of its GPU time**: nothing measurable on the L4 (0.316 against 0.316 ms at 1080p, 1.265 against 1.264 at 4K), 7 to 20% on the mini (0.30 against 0.25 ms, 1.10 against 0.96, every draw; less at one draw in 16), where the noise's arithmetic runs inside the resolve per covering command.
- **Form (i) costs 16% of the fused frame's GPU time on the L4 and 128% on the mini** (0.57 against 0.25 ms at 1080p, 2.20 against 0.96 at 4K), the same whether one draw in 16 or every draw takes the paint: the product is frame-sized (8 bytes a pixel written, then read), so its cost is bandwidth, which the mini has less of. A product cut to the paint's bounds would scale with the paint's area (not built).
- **What form (ii) costs at build** (pipeline creation with no cache, first in a fresh device): on the L4 the specialised resolve takes 68 ms against 47 ms for the plain one (fused: 68 against 48), and the package kernel alone 11.6 ms; on the mini 1.41 against 0.97 ms for the fused resolve (Metal's own compiled-shader cache probably served these: they are not a cold compile). `slangc` on the MacBook under a load average of about 230 (indicative only): resolve 1.7 s for SPIR-V and 0.8 s for MSL; specialised 2.9 s and 1.05 s; the package kernel alone 0.4 s and 0.5 s. Specialisation also ties the compiled blob to an engine build, which form (i) does not.
- So, for the design's choice: form (ii) is the fast form by a wide margin on the Apple GPU and costs nothing on the L4; form (i) keeps a package's compiled code independent of the engine at a cost set by memory bandwidth.

## 7. Package kernels (4.11)

A package kernel receives its parameter block by value, table indices for the textures it declares, and the pixel position, and has no pointer. Checked without a GPU (`pgl_graph_test --gtest_filter=PackageKernel.*`): its SPIR-V declares no `PhysicalStorageBufferAddresses` capability and its MSL holds no `device*`, while the engine's kernels have both, so a builder can refuse a package kernel that reaches memory by address from its compiled code alone. It is created through the same pipeline path as the engine's kernels and runs inside the random graphs with its barriers derived, not placed.

## 8. Coverage reuse on paint-only changes

The key (`spikes/gpulayer/tools/pgl_reuse.cpp`): a strip buffer depends, apart from paints, on the frame size and, in paint order, each built draw's path, device transform and fill rule; a draw of zero alpha is left out, so a fade from or to zero changes the key. `--verify` builds every frame's strips and checks that an equal key means equal tiles, commands, data and lists. Results (untimed; the key's cost and the build times are wall times on whatever ran them):

| Input | 2D frames | Geometry as the previous frame's | of which paint-only | of which identical | Key unsound | Key, ms a frame |
|---|---|---|---|---|---|---|
| W-math (1080p and 4K, MacBook) | 120 | 0 | 0 | 0 | 0 | 0.08-0.4 |
| foundation_seams (1920 x 1080, mini) | 1,228 | 1,223 | 263 | 960 | 0 | 0.035 |
| vertex_form (1920 x 1080, mini) | 522 | 82 | 47 | 35 | 0 | 0.033 |

- Identical frames are already skipped today (production reuses an equal frame); coverage reuse adds the paint-only frames, which keep the previous strip buffer and upload only paints: 263 of foundation_seams' 1,228 2D frames (21%), 47 of vertex_form's 522 (9%). W-math moves something every frame and gains nothing.
- On foundation_seams the frames whose strips could be kept (identical or paint-only) held 542 of the 544 ms of strip building; on vertex_form 37 of 271 ms.
- The key costs about 0.035 ms a frame against a strip build of 0.4 to 3 ms, and it was sound on every frame of all three inputs (equal key, equal strip words).
- The design's figure (862 of 892 changed draws in foundation_seams opacity-only) counts draws; per frame, a frame is paint-only only when every changed draw in it changed paint alone and no draw faded from or to zero alpha (which drops or adds the draw).

## 9. What could not be made to work, what was not built

- Not built: Vulkan render pipelines and render passes, hand-off on Vulkan, the descriptor-heap carrier; on Metal the render path beyond one probe draw. So the 3D path (Tier 1) was not ported; W-3d was not measured.
- Not run: anything on KosmicKrisp's GPU path (capabilities read only), a CPU Vulkan executor (none installed on `palladion-cpu`), an induced GPU fault, the watchdog, the pipeline cache; coverage-reuse counts on circle_area (its package was not where the run looked).

## 10. Provisional

- The interface itself (section 2), including the Metal full barrier at every later encoder (unprobed alternative: a fence per list), pins released at recycle, and the gaps named there.
- Single timed runs per row (each row five passes over 120 frames); the L4's 4K fused row with contraction off (1.44 against 1.26 ms of GPU time) was not repeated.
- Mechanisms not established: the L2 locality of Y5 behind packing's cost on the L4; the Metal NV12 fused kernel's cost.
- Metal's "first" pipeline-creation times probably came from its own compiled-shader cache.
- Identity is over a pairwise-covering set of configurations, not the full product, and over W-math and three example scenes.
- Coverage reuse was counted, not timed in a renderer.
- No 3D: Tier 1 was not ported (Vulkan render pipelines not built), so W-3d is unmeasured and the layer's 3D speed is the knock-outs' ceilings only.
