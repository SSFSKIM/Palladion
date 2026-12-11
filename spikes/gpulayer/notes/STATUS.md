# Spike B (GPU layer): status

Brief: the dispatcher's (architecture revision, 2026-12-10), with the design's v3 (4.6) and 4.12 as rewritten after
the critic's third round. Findings report, when written: `docs/doperpowers/ledgers/2026-12-10-archrev-gpu-layer-findings.md`.
Branch `spike/gpu-layer`, local only (never pushed).

## Built (on this branch)
- The interface: `include/palladion/gpu/gpu.h` (proposal: arenas, pushed block <= 128 B, table handles, ownership
  classes Resident / FrameLocal / SharedDerived / EncoderSurface with Tracked as the fallback, many recorders and one
  submitter, GPU-sized work); `include/palladion/gpu/legacy.h` (test-only: today's bind groups, to price the change).
- Rule 1, shared by both backends: `src/common/sync.{h,cpp}`: per-list derivation over the execution plan as
  recorded (declared uses), global barriers, join at submit in its own small command buffer, completion never
  visibility, FrameLocal never joins, a shape memo checked against fresh derivation (`PGL_SYNC_CHECK=1`).
  `tests/sync_test.cpp` (no GPU) passes, including 400 random shapes memo-vs-fresh.
- `FrameSlot` (frame-local bump memory), `StreamRing`.
- GPU tests, not yet run (backends pending): `tests/smoke_test.cpp` (Derived and Oracle), `tests/graph_test.cpp`
  (random execution plans with an inserted package kernel, packs of 1-4 frames phase-interleaved: Derived == Oracle
  bit for bit; dropping in-list barriers must change some graph), `tests/contract_test.cpp` (does the driver
  contract a*b+c, as emitted and pinned off).
- Package kernel form (4.11): `tests/package.slang` and `frame/shaders/paint_kernel.slang` take their block by value
  with table indices and no pointer; their SPIR-V declares no PhysicalStorageBufferAddresses and their MSL no
  `device*` (checked without a GPU in `pgl_graph_test --gtest_filter=PackageKernel.*`).
- Contraction pinned off at build time: `pgl_shader(... NO_CONTRACT)` (NoContraction on every SPIR-V float op; MSL
  `#pragma METAL fp contract(off)`). Front-end evidence: MSL 4.1 §1.6.3 says safe math sets contraction "on";
  `xcrun metal -fmetal-math-mode=safe -S -emit-llvm` gives `llvm.fmuladd` for a*b+c, and plain fmul/fadd with the
  pragma. Slang's `precise` emits NoContraction on SPIR-V and is dropped on Metal (warning E56005).
- Today's 2D shaders on the layer's binding, generated from production at build time (`frame/port_shaders.py`):
  resolve, composite, fused resolve-to-output (`fused2d`), each with texture/buffer target, as emitted and `_nc`;
  and a package paint in two forms (`frame/shaders/paint*.slang`): (i) a package kernel writing a binary16 product
  the resolve reads, (ii) the resolve specialised over the paint's type.

## In progress (subagents, each in its own worktree and local branch off this one)
- Vulkan backend: `spike-gpu-layer-vk` / `spike/gpu-layer-vk` (descriptor indexing first; heap optional; L4, lavapipe,
  KosmicKrisp notes in `notes/vulkan.md`).
- Metal 4 backend: `spike-gpu-layer-mtl` / `spike/gpu-layer-mtl` (`notes/metal.md`).
- Frame harness: `spike-gpu-layer-frames` / `spike/gpu-layer-frames` (W-math and examples, production reference,
  every execution-model switch, fusion chain to NV12, package paint forms; `notes/harness.md`).
- Knock-outs of production's encode job: `spike-gpu-layer-ko` / `spike/gpu-layer-ko` (`notes/knockouts.md`).

## Hosts
- mini and L4 open for untimed work (L4 under `tools/l4 hold`); timed blocks of other lanes are relayed by the
  coordinator, and every agent stays off both hosts during one. Timed batches of this spike: none requested yet.

## Measured
- Nothing timed yet.
