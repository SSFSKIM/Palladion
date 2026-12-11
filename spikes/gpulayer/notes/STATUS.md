# Spike B (GPU layer): status

Brief: the dispatcher's (architecture revision, 2026-12-10). Findings report, when written:
`docs/doperpowers/ledgers/2026-12-10-archrev-gpu-layer-findings.md`. Branch `spike/gpu-layer`, local only.

## Built
- The interface: `include/palladion/gpu/gpu.h` (proposal), `include/palladion/gpu/legacy.h` (test-only: today's
  bind groups on the layer, for measuring the binding change apart).
- The derivation shared by both backends: `src/common/sync.{h,cpp}` (per-list derivation, join at submit,
  `Access::Overwrite`); `tests/sync_test.cpp` passes (no GPU).
- `StreamRing` (Stream memory retired by serial): `src/common/stream_ring.cpp`.
- Smoke and conformance tests for any backend: `tests/smoke_test.cpp` (+ `tests/smoke*.slang`), not yet run.
- Shader embedding with production's slangc flags: `tools/pgl_shaderc.py`, CMake `pgl_shader()`.
- Facts checked on the pinned Slang 2026.23.1 (CPU only): pointers emit as `device T*` in MSL and
  PhysicalStorageBuffer in SPIR-V; `DescriptorHandle<T>` emits resource ids in MSL structs, descriptor indexing
  (`__slang_resource_heap`, set 0: samplers at binding 0, sampled and storage images at binding 2) by default in
  SPIR-V, and `SPV_EXT_descriptor_heap` with `-capability spvDescriptorHeapEXT`; all pass spirv-val and `xcrun metal`.

## In progress
- Vulkan backend (worktree `spike-gpu-layer-vk`), Metal backend (worktree `spike-gpu-layer-mtl`): subagents.
- Today's 2D path on the layer (Tier 0 resolve, composite, fused resolve-to-output) and the frame harness: me.

## Hosts
- L4: untimed work allowed under `tools/l4 hold` (sibling spikes share it: no figures). mini: closed.
- Timed batches: none requested yet.

## Measured
- Nothing yet.
