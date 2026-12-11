# Architecture revision, spike B: the GPU layer shaped from the native APIs (findings)

DRAFT: the measured sections are pending the timed windows.

The question (architecture revision, 2026-12-10): how fast do today's rendering algorithms go when the layer under them is shaped from Metal 4 and Vulkan 1.4 as they are, and the frame is executed as an offline renderer can; and what interface is that. Algorithms stay as they are (faster 2D algorithms are spike A's). The design this answers to is the revision's text, sections 4.6 (v3) and 4.12 (as rewritten after the critic's third round).

Everything here is on the local branch `spike/gpu-layer` (never pushed), under `spikes/gpulayer/`. Nothing on `main` changed. Machines: `mini` (Apple M2 Pro, Apple8, macOS 27.0, Metal 4), `palladion-l4` (NVIDIA L4, driver 615.71.10, Vulkan 1.4.351), the MacBook (M1 Max, Apple7: compile only, no GPU work), `palladion-cpu` (builds).

## 1. Verdict

PENDING the timed windows.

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
- So condition (d) can be met on both backends at build time instead of refusing fusion there; what it costs is §5's row. Transcendental functions and division keep implementation-defined precision, but the same instruction in two kernels compiled under the same mode is not covered by contraction and was not seen to differ (PENDING the fused-versus-unfused comparison).

## 5. Measurements

PENDING. Planned (all under `tools/measure`, the L4's uptime token recorded per run, never compared across a resume):

- Knock-outs of production's `encode` job (null sink, dispatches skipped with core-ms per stage, one recorded frame replayed, the strip build on one core) on vertex_form, expr_surface, foundation_seams at master-1080p and master-4k: branch `spike/gpu-layer-ko`.
- The layer matrix on W-math (120 frames x 5) at 1080p and 4K on each host: production baseline; today's shape on the layer; each change alone (root pointer against per-frame bind groups, direct mapped writes against copies, no serialisation, no CPU wait per frame, 8 frames per submission, a worker per core, buffer target); all together; plus fused output; plus NV12, unfused and fused; the package paint in both forms at two densities; contraction pinned off.

## 6. A package paint: separate kernel or specialised resolve (4.12, "What generality costs")

Built (`spikes/gpulayer/frame/shaders/paint*.slang`): the test paint is a two-octave value noise between two colours (`Grain`, an `IPaint` with `Params` and `eval`). Form (i): a package kernel (its block by value, a table index, no pointer) writes a frame-sized RGBA16Float product rounded with Y5's own half cast, so the store is exact whatever the device's conversion rounding; the resolve reads it where a command's paint is the package paint. Form (ii): the resolve specialised over the paint's type at build time, evaluating it only where a command covers the pixel, with the same rounding. Both on the unfused chain and the fused output. Form (i) equals form (ii) bit for bit, and fused equals unfused for each form, with the paint on every draw (K = 1) and on one draw in 16, as emitted and with contraction pinned off, at 1080p and 4K, on both machines (first harness report). Timings and build cost: PENDING. Untimed `slangc` wall times on the loaded MacBook (load average 230; indicative only): resolve 1.7 s (SPIR-V) and 0.8 s (MSL); resolve specialised over the paint 2.9 s and 1.05 s; the package kernel alone 0.4 s and 0.5 s.

## 7. Package kernels (4.11)

A package kernel receives its parameter block by value, table indices for the textures it declares, and the pixel position, and has no pointer. Checked without a GPU (`pgl_graph_test --gtest_filter=PackageKernel.*`): its SPIR-V declares no `PhysicalStorageBufferAddresses` capability and its MSL holds no `device*`, while the engine's kernels have both, so a builder can refuse a package kernel that reaches memory by address from its compiled code alone. It is created through the same pipeline path as the engine's kernels and runs inside the random graphs with its barriers derived, not placed.

## 8. Coverage reuse on paint-only changes

The key (`spikes/gpulayer/tools/pgl_reuse.cpp`): a strip buffer depends, apart from paints, on the frame size and, in paint order, each built draw's path, device transform and fill rule; a draw of zero alpha is left out, so a fade from or to zero changes the key. `--verify` builds every frame's strips and checks that an equal key means equal tiles, commands, data and lists. W-math: 0 of 120 frames share their geometry with the previous frame, at 1080p and 4K (every frame moves something); the key was sound on every frame. Example scenes: PENDING.

## 9. What could not be made to work, what was not built

- Not built: Vulkan render pipelines and render passes, hand-off on Vulkan, the descriptor-heap carrier; on Metal the render path beyond one probe draw. So the 3D path (Tier 1) was not ported; W-3d was not measured.
- Not run: anything on KosmicKrisp's GPU path (capabilities read only), a CPU Vulkan executor (none installed on `palladion-cpu`), an induced GPU fault, the watchdog, the pipeline cache.

## 10. Provisional

PENDING.
