# Spike B: the Metal 4 backend

Backend: `src/metal/` (`mtl.h`: the shape and the shared declarations; `device_mtl.mm`: device, memory, pipelines,
submission, completion, watchdog; `list_mtl.mm`: recorders, lists, passes, the legacy binder). Probe:
`probes/metal/barrier_probe.cpp` (`pgl_metal_probe`, GPU work: the mini only).

Sources: the macOS 27.2 SDK headers on the MacBook (`MTL4*.h`, `MTLResidencySet.h`, `MTLCommandEncoder.h`), Apple's
Metal feature set tables (developer.apple.com/metal/Metal-Feature-Set-Tables.pdf, dated 23 Oct 2026: primary), and
runs on the mini (Apple M2 Pro, macOS 27.0 build 26A428; `family.apple8 = yes`, `family.apple9 = no`; argument buffers
tier 2; untimed, other lanes' jobs beside it, so no figures).

## What ran on the mini (2026-12-11)

- `pgl_smoke_test`: 18 of 18 pass (Derived and Oracle); 30 repetitions pass with `PGL_SYNC_CHECK=1` (the memo's
  barriers never differed from a fresh derivation); 10 repetitions pass under `MTL_DEBUG_LAYER=1
  MTL_SHADER_VALIDATION=1` with no Metal error. Lists are recycled: a recorder that submits and waits six times made
  one list and one push chunk over its life (`PGL_METAL_STATS=1`), and six submissions in flight took five lists.
- `pgl_graph_test` (the lead's random frame graphs; Derived must equal Oracle bit for bit): passes 24, 300, and 60
  under the debug layer and shader validation. The negative control (no barrier inside a list) changed 1 of 24, 13 of
  300, and 41 of 60 under validation, whose slower kernels widen the races. So the control is real but weak at full
  speed, and a few dozen graphs are needed for it to bite. On Metal every graph is one compute encoder per list (it
  records compute passes, copies and fills only), so it does not exercise the full barrier at later encoders; only the
  probe's render case below does.
- `pgl_contract_test` (whether `a*b+c` is fused): with `MTLMathModeSafe` and the MSL as emitted, the GPU fuses every
  time: `a * b + c` gave unfused 0, fused 146110, neither 0 of 146110 inputs where one rounding and two differ, and
  `c + (1 - a) * b` gave unfused 0, fused 146819, neither 0. With `#pragma METAL fp contract(off)` prepended it never
  fuses: unfused 146110, fused 0, neither 0, and unfused 146819, fused 0, neither 0. The GPU's compiler honours the
  front end's `llvm.fmuladd` (safe mode sets the FP contract to on, MSL 4.1 §1.6.3) and the pragma alike, so
  contraction is pinned off only by the pragma.
- `pgl_metal_probe 20`: each barrier kind against a negative control that drops it, on a workload built to race.
  A control failing while Derived never fails shows the barrier is what orders the work on this GPU.

  | probe | Derived | control |
  |---|---|---|
  | join: two lists in one submission, the second reads the first's output (producer barrier in a command buffer of its own) | 0 / 20 | DropListJoins 14-18 / 20 |
  | indirect arguments written by the dispatch before, same encoder (intra-encoder barrier before Dispatch) | 0 / 20 | DropPassBarriers 20 / 20 |
  | dispatch reads the tail another dispatch of the same encoder writes (intra-encoder barrier) | 0 / 20 | DropPassBarriers 20 / 20 |
  | compute, render, copy in one list (three encoders; vertex pulling through the pushed block; render pipeline) | 0 / 20 | Oracle 0 / 20 |

  The same holds under the debug layer and shader validation (3 trials each; controls still fail). The probe was
  needed: the obvious read-after-write (reader in the writer's order) never failed without a barrier, because the
  reader's early groups read words written long before; only a reader of the writer's last words races.

## Metal 4, point by point

**Argument tables** (`MTL4ArgumentTable.h`; feature tables: Metal 4, Apple7). Limits: 31 buffer slots, 128 texture
slots, 16 sampler slots per table (`maxBufferBindCount` etc.; the per-function tables of the feature tables say the
same for Apple7-11). When contents are read: "Metal takes a snapshot of the resources in the argument table when you make
dispatch or execute calls on this encoder" (compute), at draws for render. So one table per recorder, rewritten before
each dispatch (`setAddress:atIndex:`), is correct: every smoke test dispatches several times through one table with
different pushed blocks, and all pass. The backend's tables have 8 buffer slots (`kTableSlots`), `initializeBindings`.
Not settled: whether the snapshot's cost scales with `maxBufferBindCount` (a measurement for the binding comparison).

**GPU addresses and resource ids.** `MTLBuffer.gpuAddress` (Metal 3) is `Arena::gpu`; `MTLResourceID` is
`struct { uint64_t _impl; }` (`MTLTypes.h`), `gpuResourceID` of a texture or a sampler state (made with
`supportArgumentBuffers = YES`). One id per texture serves every access: the shader's `texture2d<T, access::...>` type
says how it is used, so `Texture::sampled == Texture::storage` when both usages are set. Resource ids in structs in
device or constant memory need argument buffers tier 2 (feature tables: Apple6). The mini confirmed sampled and storage
access through ids stored in pushed blocks (`TextureHandles`). Each address keeps its (buffer, offset) beside it: a
Region is (arena, offset) and an arena holds its `MTLBuffer`.

**Residency sets** (`MTLResidencySet.h`; feature tables: Apple6; 32 sets per queue and per command buffer). Additions and
removals are pending until `commit`. The backend uses one set attached to the queue (`addResidencySet:`). It commits it
under its own mutex in `submit` before the queue commit, and only when something changed (any thread may create or
destroy). An object leaves the set once the work submitted before its destruction completed, and, for a Region or
Texture, once its pins are zero. Every arena, texture and push chunk is in the set. Indirect argument addresses need
residency too (`dispatchThreadgroupsWithIndirectBuffer:` says so); they are arena bytes, so they have it.

**Command allocators, command buffers and threads** (`MTL4CommandAllocator.h`, `MTL4CommandBuffer.h`; feature tables:
Metal 4, Apple7).
- An allocator services one command buffer at a time ("If you need to issue multiple calls to this method
  simultaneously, for example, in a multi-threaded command encoding scenario, create multiple instances of
  MTL4CommandAllocator and use one for each call"). It is reusable once `endCommandBuffer` is called, and its memory is
  reclaimed only by `reset`, which is allowed once every command buffer from it has completed.
- The backend gives each list its own allocator and command buffer, pooled by the recorder and reset when the list is
  reused after its submission completed. A recorder may have several lists open, which one allocator cannot serve.
  Join command buffers (below) share one allocator per submission, reset when that submission completed.
- `MTL4CommitOptions` is not thread-safe (its header). The backend makes one per submit, under the submit mutex.
- An argument table has no thread-safety statement. It belongs to the recorder's thread.

**Barriers and fences** (`MTL4CommandEncoder.h`; "Command barriers": Metal 4, Apple7). Stages are `MTLStages`
(Vertex, Fragment, Tile, Object, Mesh, ResourceState, Dispatch, Blit, AccelerationStructure, MachineLearning).
- Intra-encoder barrier, `barrierAfterEncoderStages:beforeEncoderStages:`, orders this encoder's earlier commands
  before its later ones. Its stages must be ones the encoder can encode: Dispatch, Blit, AccelerationStructure for
  compute. The backend uses it between passes that share the compute encoder.
- Consumer queue barrier, `barrierAfterQueueStages:beforeStages:`, holds this encoder's later work at `before` until all
  work encoded before this encoder (any command buffer on the queue) at `after` completes. "Metal can reorder the exact
  point where it applies the barrier, so encode the barrier as close to the command that consumes the resource as
  possible."
- Producer barrier, `barrierAfterStages:beforeQueueStages:`, holds later encoders at `beforeQueue` until this encoder's
  and earlier encoders' work at `after` completes. The join is a command buffer whose one compute encoder holds only
  such a barrier. The mini shows it orders the list after it (table above): Metal does not drop an encoder that holds
  a barrier and no work.
- Visibility: `None` makes an execution barrier, `Device` flushes to the device coherence point, `ResourceAlias` covers
  aliased virtual addresses. The backend uses `Device` when the dependency's source wrote.
- Fences: `updateFence:afterEncoderStages:` and `waitForFence:beforeEncoderStages:`, update and wait on the same queue.
  They scope to the encoders that use them, and the MTL4 API gives them no visibility option. The backend does not
  use them (below).
- Indirect arguments have no stage of their own. A barrier before `Dispatch` covers the argument read of a
  `dispatchThreadgroupsWithIndirectBuffer:`: the mini shows it, at 20 of 20 failures without it. The backend maps
  `kStageIndirect` to Dispatch | Vertex and masks to the encoder's kind. The Vertex half (indirect draws) is unprobed.

**Commit feedback** (`MTL4CommitFeedback.h`, `MTL4CommandQueue.h`). One feedback per `commit:count:options:` call, on
Metal's feedback queue (`MTL4CommandQueueDescriptor.feedbackQueue`, an internal serial queue by default). It carries:
- `error`: an `NSError`, in `MTL4CommandQueueErrorDomain` with the codes Timeout, NotPermitted, OutOfMemory,
  AccessRevoked and Internal. DeviceRemoved is deprecated: it "cannot occur on Apple Silicon".
- `GPUStartTime` and `GPUEndTime`: host time in seconds (CFTimeInterval, the clock of `mach_absolute_time`), for the
  committed command buffers as a whole.

`gpuTime` reports them in nanoseconds; the mini returned increasing pairs (`CompletionAndGpuTime`). The backend keeps
cpp/rhi's outcome machinery whole: a submission fails on its feedback's error, a reader waits up to 10 s for late
feedback (`kFeedbackBound`), and the watchdog aborts after 20 s without progress while work is outstanding. Neither
bound was reached on the mini, and a GPU fault was never induced.

## Slang 2026.23.1's MSL (generated by `pgl_shaderc.py`; all of it compiles with `xcrun metal` 32023.922)

- A pointer in a pushed block or a struct becomes `T device*`. `float4*` becomes `packed_float4 device*`, which has the
  same 16-byte stride and only 4-byte alignment. `Ptr<T>`, `Ptr<T, Access.Read>` and `Ptr<T, Access.ReadWrite,
  AddressSpace.Device>` all become `T device*`: read-only is not carried into MSL, so there is no `const`. Atomics
  through a pointer cast to `atomic_uint device*`. Probed in `build/probe`, not committed: the shapes `T*`, `Ptr<T>`,
  a pointer to a struct of pointers, `float4*` and atomics.
- A pushed block (`[[vk::push_constant]] ConstantBuffer<P>`) becomes `P constant* [[buffer(k)]]`. **k is the block's
  place in the module's declaration order, not 0**, and every entry point of a whole-module compile declares all of the
  module's blocks: in `smoke_tex`, `csRead` reads its block at `buffer(1)`. Compiling one entry (`-entry csRead`) drops
  the other blocks but keeps `buffer(1)`. An entry's `uniform` parameters become one `EntryPointParams constant*` at the
  next index.
- So the backend reads each entry's `[[buffer(i)]]` indices from its MSL when it makes the pipeline, and binds the
  pushed block's address at every one of them. The entry reads only its own block; the others hold the same address,
  unread. That costs one `setAddress` per extra block in the module (usually none). It cannot serve a module that mixes
  a global pushed block with `uniform` entry parameters (both would get the same bytes). One pushed block per module,
  or per-entry reflection in `pgl_shaderc.py`, would remove the scan.
- `DescriptorHandle<Texture2D<float4>>` in a struct becomes `texture2d<float, access::sample>` (8 bytes: the resource
  id); `DescriptorHandle<WTexture2D<...>>` becomes `access::write`.
- `ParameterBlock<S>` becomes `S_default constant* [[buffer(g)]]` with 8-byte fields: `ConstantBuffer<T>` gives
  `T constant*`, `StructuredBuffer<T>` gives `const T device*`, `RWStructuredBuffer<T>` gives `T device*`. That is
  what cpp/rhi writes and what the legacy binder writes.
- A block passed by value, the shape of a package's raw-Slang kernel (owner, design 4.11), is still `P constant*` at
  its index. Nothing in the backend reads or assumes pointers in a block; it copies the bytes.
- **shader-slang/slang #14142** (open, "reproduced"; filed 2026-11-01 by Slang's automated coworker, checked here):
  a `Ptr` with `AddressSpace.VaryingInput` as a `uniform` parameter or a buffer field aborts the Metal emitter
  ("Unknown addressspace encountered") and gives SPIR-V that fails validation. Both repros reproduce on our pin
  2026.23.1. It needs a user-written `AddressSpace.VaryingInput`, which no layer shader uses (our pointers are the
  default address space (`Device`)), and every shape we use compiles and passes `xcrun metal` and spirv-val. It does
  not affect us. The open issues it cites with the same Metal error (#14005, #11981, #12487) need `export` functions or
  `ref` accessors, which we do not write either.

## GPU families the backend needs (feature tables, 23 Oct 2026)

| feature | family |
|---|---|
| Metal 4: decoupled queues and command buffers, command allocators, argument tables, command barriers, compiler (`MTL4Compiler`), pipeline dataset serialization | Apple7 |
| Argument buffers tier 2 (resource ids in device and constant memory) | Apple6 |
| Residency sets | Apple6 |
| Indirect dispatch and draw arguments | Apple3 |
| Non-uniform threadgroups (not used: the 32-bit fill dispatches whole groups) | Apple4 |
| Minimum constant buffer offset alignment: 4 B, every family (pushed blocks sit at 16) | all |

So everything needs Apple7 (the MacBook's M1 Max), which `createMetalDevice` requires. The mini is Apple8. Nothing
here needs Apple9: indirect mesh draws and address-driven acceleration-structure builds do, and the backend uses
neither.

## Choices in the backend that depart from the brief, and why

- **Pushed data lives in per-list chunks of Stream memory, not a StreamRing closed at submit.** The submitter is
  another thread than the recorder, so a ring closed at submit races the recorder's next allocations. A recorder can
  also have several lists open, or submit them out of recording order, and a single close would then retire one list's
  bytes under another's serial. Instead each list takes 64 KiB chunks from its recorder's pool and returns them when its
  submission completed. Each chunk is one Stream arena. A dispatch's push costs a bump, a memcpy and one `setAddress`
  per declared index.
- **The 32-bit fill**: `fillBuffer:range:value:` writes a byte value. A value whose four bytes are equal uses it, and the
  fill declares the copy stage. Any other value is written by a small kernel the device makes at start, pushed like
  any dispatch, and the fill declares the compute stage.
- **A full barrier at every encoder after a list's first** (design v3's request). The derivation treats a barrier as
  global over the list; an intra-encoder barrier covers its own encoder only. Example: a resource written in encoder
  E1 is made visible within E1, and the derivation then treats it as visible to a later encoder E3 too. Cost: the
  barrier waits for all earlier work on the queue at every stage, other lists and in-flight submissions included, so a
  list with an encoder change (3D: render, then compute) cannot overlap earlier frames past that point. The 2D path
  records one compute encoder per list and never pays it. An `MTLFence` per list (updated at each encoder's end,
  waited at the next one's start) would scope the wait to the list. It is unprobed, and the MTL4 fence API has no
  visibility option, so it would need a probe like the ones above before it is trusted.
- **Pins are released when a list is recycled**: when its recorder next begins a list or runs out of push chunks,
  after its submission completed, not at the completion itself. A destroyed pinned Region or Texture is freed that much
  later.
- **Native passes**: the pass gets the command buffer and makes its own encoders. The barrier for its declared uses
  goes ahead of them, as a producer barrier in an encoder of its own (after every stage, before every stage). The next
  encoder after it gets the full barrier.

## Not settled (nothing measured; little of the render path run)

- Costs. The binding comparison (root pointer against the legacy binder), the argument-table snapshot against the slot
  count, write-combined against default-cached Stream memory (default now, as in cpp/rhi), and the full barrier above
  all wait for a timed run.
- The render path, beyond the probe's draw. Untested: blending, MSAA resolve, depth, `drawIndexed`, `drawIndirect` (and
  whether a barrier before Vertex covers the indirect read), cull state.
- Untested: native passes, hand-offs, the pipeline cache, the watchdog, the feedback bound, a failed submission's path,
  `publish()`, and `notifyCompleted` ordering under bursts. Smoke ran six submissions in a row; `deliver` orders
  notifications itself, whatever order Metal fires its blocks in.
- Copy offset alignment on Apple GPUs (the smoke copies are 4-byte aligned).
