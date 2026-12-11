# Spike B: the Vulkan backend, and what the executors offer

The backend is `src/vulkan/` (`vk.h` states how Vulkan meets `gpu.h`; `device_vk.cpp` holds the device, memory, the
table, submission and completion; `record_vk.cpp` holds recording and the legacy binder). Every fact below about a
machine was read from it on 2026-12-11: `vulkaninfo` and the backend's own manifest (`pgl_vk_validation_test
--gtest_filter=VulkanCaps*`) on the L4, and `vulkaninfo` alone against KosmicKrisp on the MacBook (no GPU work there).

## Results on the L4 (NVIDIA L4, driver 615.71.10, Vulkan 1.4.351; untimed)

| Test | Without validation | `PGL_VALIDATION=1` (validation + synchronisation validation) |
| --- | --- | --- |
| `pgl_smoke_test` (10 tests x Derived, Oracle) | 20/20 pass; 5 repeats pass | 20/20 pass, zero messages; 5 repeats pass, zero messages |
| `pgl_smoke_test`, `PGL_VK_STREAM=host` | | 20/20 pass, zero messages |
| `pgl_sync_test` | 8/8 pass | |
| `pgl_graph_test` (24 graphs) | pass; the negative control changed 21 | pass, zero messages from Derived and Oracle; the negative control changed 19 and drew 466 hazard reports |
| `pgl_contract_test` | pass (counts below) | pass, same counts |
| `pgl_vk_validation_test` | | synchronisation scenarios as below; GPU-AV case with `PGL_VK_GPUAV=1 PGL_VK_GUARD=65536` |

Not run: anything on KosmicKrisp (the mini is closed to the spike; the MacBook runs no GPU work), anything on a CPU
Vulkan driver (`palladion-cpu` has none: no ICD directory, no Mesa Vulkan package, none in the dependency install;
nothing was installed).

## What each executor offers

| | L4 (driver 615.71.10) | KosmicKrisp (Vulkan SDK 1.4.363, Apple M1 Max) |
| --- | --- | --- |
| Vulkan | 1.4.351 | 1.4.363 |
| `VK_EXT_descriptor_heap` | rev 1; `descriptorHeap` and `descriptorHeapCaptureReplay` true | absent |
| its properties | descriptor sizes: sampler 32, image 32, buffer 16 bytes (alignments 32, 32, 8); `maxPushDataSize` 256; heap alignments: sampler 32, resource 64; max heaps: sampler 128 KiB (4096 samplers), resource 32 MiB (1 M images); reserved ranges: resource 96768 bytes, sampler 512 (65536 with embedded samplers); 2032 embedded samplers; sparse heaps yes | |
| `VK_KHR_unified_image_layouts` | rev 1; `unifiedImageLayouts` true (video true) | rev 1; true (video false) |
| `VK_EXT_mutable_descriptor_type` | rev 1; true | rev 1; true |
| `VK_KHR_shader_untyped_pointers` | rev 1; true | rev 1; true |
| buffer device address | true; capture/replay true | true; capture/replay false |
| descriptor indexing | runtime arrays, partially bound, update-after-bind for sampled and storage images, update-unused-while-pending, non-uniform image indexing: all true; update-after-bind limits 1,048,576 sampled images, storage images and samplers | the same, the same limits |
| `maxSamplerAllocationCount` | 4000 | 4000 |
| memory heaps | 0: 22.49 GiB device-local; 1: 91.39 GiB host | 0: 24.96 GiB device-local (unified) |
| memory types | 0: heap 1, none; 1: heap 0 `DEVICE_LOCAL`; 2: heap 1 `HOST_VISIBLE\|HOST_COHERENT`; 3: heap 1 `HOST_VISIBLE\|HOST_COHERENT\|HOST_CACHED`; 4: heap 0 `DEVICE_LOCAL\|HOST_VISIBLE\|HOST_COHERENT` | 0: `DEVICE_LOCAL\|HOST_VISIBLE\|HOST_COHERENT\|HOST_CACHED` |
| device-local host-visible | yes, type 4, over the whole 22.49 GiB heap: a resizable BAR covering all of VRAM | yes, all memory |
| `maxPushConstantsSize` | 256 | 256 |
| subgroup size | 32 (32 to 32) | 32 (32 to 32) |
| timestamps | period 1.0 ns, 64 valid bits on the graphics queue | period 41.667 ns, 64 valid bits; published as none (cpp/rhi measured they do not bracket the work) |
| `maxMemoryAllocationSize`, `maxBufferSize` | unbounded (2^64-1), 1 TiB | 18.7 GiB, 18.7 GiB |
| min uniform / storage offset alignment | 64 / 16 | 64 / 16 |
| `VK_EXT_external_memory_host` | yes | yes |

## What the backend does with it

- **Carrier: descriptor indexing on every executor**, the dispatcher's ruling (the heap enters only if it measures a gain
  and every executor has it; KosmicKrisp has not). The global table is set 0 as Slang 2026.23.1 lowers
  `DescriptorHandle<T>` by default (its `VkMutable` preset): samplers at binding 0, sampled and storage images at
  binding 2, which the backend declares as a `VK_EXT_mutable_descriptor_type` binding of {sampled image, storage
  image}. So one slot space serves both kinds, no shader option is needed, and a texture that is both sampled and
  storage (the graph test's) takes two slots of the one binding. Both bindings are update-after-bind, partially bound
  and updatable while unused-pending; slot 0 is never written, so a handle of 0 means none. A handle's value is its slot
  in the low word: the SPIR-V indexes `__slang_resource_heap` with the `uint2`'s `.x`. Table size: 65536 images and
  4000 samplers on the L4 (the sampler count is `maxSamplerAllocationCount`).
- **The heap is not built.** Built or not, nothing chose it: KosmicKrisp lacks it. If it is ever measured, it needs no
  second SPIR-V payload: `VkShaderDescriptorSetAndBindingMappingInfoEXT` can map set 0 binding 0 to the sampler heap
  and binding 2 to the resource heap (a constant offset, the descriptor size as stride), with no pipeline layout, and
  push constants become push data. Slang's `-capability spvDescriptorHeapEXT` output is the alternative. Neither was
  tried.
- **Memory on the L4.** Stream and Resident go to type 4, which `Caps::deviceLocalMapped` reports (22.49 GiB). Scratch
  goes to type 1. Readback goes to type 3, cached and coherent, so no flush or invalidate is needed. `PGL_VK_STREAM=host`
  moves Stream to type 2 (write-combined system memory) for the placement measurement; both pass the smoke test.
- **Images** move from `UNDEFINED` to `GENERAL` at the head of the first submission after their creation, and never
  change layout again. `Caps::unifiedImageLayouts` is true on the L4.
- **Push constants**: 128 bytes (`kMaxPushBytes`) visible to every stage, in one pipeline layout that every pipeline
  shares.
- **Timestamps** bracket each submission: a reset, then a top-of-pipe write at its head, and an all-commands write at
  its tail. They are read when the submission is collected.

## What the validation layer can check of this design

`pgl_vk_validation_test` runs each scenario as one list of two passes, with the barrier between them dropped
(`SyncMode::DropPassBarriers`), against Derived:

| Scenario | Derived | Barrier dropped |
| --- | --- | --- |
| fill, then copy | 0 | 1 (READ_AFTER_WRITE) |
| shader write by address, then copy | 0 | 0 |
| storage write through the table, then copy of the texture | 0 | 0 |
| fill, then shader read by address | 0 | 0 |
| shader write by address, then indirect dispatch reading it | 0 | 0 |

The shader-access heuristic does not change this: the same counts come back with it off
(`PGL_VK_SYNCVAL_NO_HEURISTIC=1`). So synchronisation validation sees copies and fills only. Every shader access
through a pointer or through the update-after-bind table is invisible to it. Zero reports from it therefore prove
nothing about shader accesses. Derived against Oracle, bit for bit (the smoke and graph tests), is the proof there, and
the graph test's negative control shows that the proof has teeth.

GPU-assisted validation (`PGL_VK_GPUAV=1`, which replaces synchronisation validation) checks buffer device addresses.
`PGL_VK_GUARD=65536` makes each arena's memory run 64 KiB past its buffer, so a read just past an arena's end reaches
mapped memory inside no buffer, and faults nowhere. Such a read was reported once per invocation as `Out of bounds:
trying to read 4 bytes at [...] but this range does not belong to any buffer`, naming the arena just below the
address. A read inside the arena drew no report. GPU-AV also prints three setup notices as warnings (settings it
adjusts), which the backend counts like any validation warning. A read that lands inside another live buffer is valid
to GPU-AV by construction.

## Contraction (`pgl_contract_test`, L4)

| Shader | Expression | Inputs where one rounding and two differ | Unfused | Fused | Neither |
| --- | --- | --- | --- | --- | --- |
| as emitted | `a * b + c` | 146110 | 0 | 146110 | 0 |
| as emitted | `c + (1 - a) * b` | 146819 | 0 | 146819 | 0 |
| contraction off | `a * b + c` | 146110 | 146110 | 0 | 0 |
| contraction off | `c + (1 - a) * b` | 146819 | 146819 | 0 | 0 |

NVIDIA's driver contracts every such expression as emitted, and keeps one rounding per operation where every float
operation carries `NoContraction`. The counts are the same with validation on. Not measured on lavapipe or KosmicKrisp
(above).

## What failed, and what changed outside `src/vulkan/`

- **A host reset of the timestamp pool** (`vkResetQueryPool`) was refused by validation once submissions overlapped:
  `vkResetQueryPool(): can't be called on VkQueryPool 0x40000000004 that is currently in use by VkCommandBuffer ...`.
  It is refused even when the queries being reset are not the pending ones. The reset now runs on the queue
  (`vkCmdResetQueryPool` at the head of each submission).
- **`src/common/common.cpp`** called `createMetalDevice` on every platform, but only the `.mm` defines it, so Linux
  failed to link `pgl_smoke_test`. The call is now under `#ifdef __APPLE__`, and other platforms refuse Metal with a
  message.
- `tests/smoke_test.cpp` gained `StagedCopyThenReadByAddress`: a copy from Stream into a Resident region, read by
  address in the next list, over 64 rounds, half submitted together and half apart. It passes on the L4.

## Not built

- Render pipelines and render passes. `createRenderPipeline` and `beginRender` report that they are not built and
  return null.
- Hand-off (`handOff`, `takeBack`): an error.
- The descriptor heap carrier (above). With `DeviceOptions::descriptorHeap` set, the manifest says that descriptor
  indexing carries the table.

## Knobs (environment, tests and measurement only)

- `PGL_VK_STREAM=bar|host`: where Stream arenas live (default: the BAR when the device maps all of its device-local
  memory).
- `PGL_VK_GPUAV=1`: GPU-assisted validation, with buffer-address checking, in place of synchronisation validation.
- `PGL_VK_GUARD=<bytes>`: memory past each arena's buffer, mapped but inside no buffer.
- `PGL_VK_SYNCVAL_NO_HEURISTIC=1`: synchronisation validation's shader-access heuristic off.
