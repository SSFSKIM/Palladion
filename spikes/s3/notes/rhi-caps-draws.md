# S3 follow-up, `rhi-caps` / `draws`: push constants and bindless resource tables

Branch `spike/s3-vk-rhi-draws` (from `spike/s3-vk-rhi`). Contract text: "bindless resources and push constants". The
question: per-draw and per-pass data without a uniform buffer and a bind group per step, and resource tables indexed from
shaders, against the first round's form (rule 3 of `rhi.h`: immutable bind groups only, per-draw data in a storage-buffer
draw table indexed by `firstInstance`).

Machines: NVIDIA L4 (Vulkan 1.4.312, driver 580.196.07, host CPU AMD EPYC 9554, 28 vCPUs), Apple M1 Max (macOS 27.2.1,
the shared Mac, under the Mac lock), Apple M2 Pro (macOS 27.0, `mini`). Every timed number is `--no-validation`, first
repeat discarded, mean and min–max over the frames counted.

## 0. Verdicts

| Capability | Verdict | Deciding numbers |
|---|---|---|
| Push constants | **Stays a capability bit** (`caps().maxPushConstantBytes`, `RenderPipelineDesc::pushConstantBytes`, `RenderPass::setPushConstants`); the renderer's per-draw path stays the draw table. | W-3d: nothing to buy (44–551 draws per frame at one step; recording the whole frame 0.11–0.27 ms on the L4, 0.13–0.59 ms on the Macs, 0.3–1.5% of the frame). At 10^5 draws per pass: L4 GPU −0.39 to −0.49 ms (1.21 → 0.72–0.82 ms; the table's dependent per-instance read, not its buffer type or `firstInstance`), CPU recording +1.8 ms (+17–18 ns/draw); Apple GPUs gain nothing (M2 Pro 4.59 table vs 4.74 push) and pay +15–20 ns/draw of recording. At 10^4: L4 −0.04 ms GPU. A per-draw uniform binding gives the L4 the same GPU gain, so what pays is "data at a fixed binding". |
| Bindless resource tables | **Enter the interface in the smallest form**: an array binding inside an ordinary bind group (`BindGroupLayoutEntry::count`, `BindGroupEntry::arrayElement`, `caps().maxBindingArrayCount`), with the read-only rule of section 6. | Per textured draw, against a bind group per draw: recording −16 ns on the L4 (1.99 vs 3.51–3.58 ms per 100k draws), −35 to −47 ns on the Macs (M2 Pro 5.44 vs 8.90 ms), −39 to −45% everywhere; GPU −0.07 ms per 100k on the L4 (−5%), −1.15 ms on the M2 Pro (−20%), −0.8 to −1.3 ms on the M1 Max. W-3d has no per-draw textures, so nothing there; the gain is for many-texture passes and is the precondition for GPU-driven submission. |

## 1. Availability and form on each device

### Push constants

| | Vulkan (L4) | Metal 4 (M1 Max, M2 Pro) |
|---|---|---|
| Native mechanism | `vkCmdPushConstants`; pipeline layout carries one `VkPushConstantRange` | none: the `MTL4*Encoder` protocols have no `setBytes` (`grep setBytes MTL4*.h` in the macOS 27.2 SDK: 0 matches; it exists only on the Metal 3 encoders, e.g. `MTLComputeCommandEncoder.h`) |
| Limit | `maxPushConstantsSize = 256` (device report, `S3_VK_MANIFEST=1`; `~/.local/share/palladion-l4/vk.txt` line 167; the spec guarantees 128) | none in hardware; Apple's setBytes limit is 4 KB (Metal Feature Set Tables, "Maximum length of inlined buffer contents using setBytes"), kept as `caps().maxPushConstantBytes = 4096` |
| Form implemented | `RenderPass::setPushConstants` → `vkCmdPushConstants(VERTEX|FRAGMENT, 0, bytes)` | the native equivalent: the bytes are copied into a 4 MiB shared chunk owned by the encoder (recycled by `SubmitSerial`, in the residency set) and the address goes into argument-table buffer slot 4 with `MTL4ArgumentTable setAddress:atIndex:`. Valid because "Metal takes a snapshot of the resources in the argument table when you encode a draw" (`MTL4RenderCommandEncoder.h`, `setArgumentTable:atStages:`). 16-byte alignment (Feature Set Tables: minimum constant-buffer offset alignment 4 B on Apple7+; 16 keeps `float4` members aligned) |
| Slang (2026.17) | `[[vk::push_constant]] ConstantBuffer<T> gPush : register(b4, space4);` → a `PushConstant` block | the same declaration → `T constant* gPush [[buffer(4)]]` |

Slang findings that fix the declaration (each from `slangc` output, `~/.local/share/palladion-s3/draws/slang/`):
- Without `register`, the Metal buffer index of the push block is "after every ParameterBlock declared in the module" (2 in
  `draws_data.slang`, which declares two), which a pipeline that binds fewer groups cannot know.
- `register(b4)` gives `[[buffer(4)]]` but claims space 0 on SPIR-V and moves every ParameterBlock up one descriptor set.
  `register(b4, space4)` gives `[[buffer(4)]]` and leaves the sets at 0, 1, …. Hence `rhi::kPushConstantSlot = 4`.
- Entry-point `uniform` parameters become push constants on SPIR-V and `[[buffer(<after the blocks>)]]` on Metal, the
  same unknowable index.
- On Metal 4 the measured cost of the emulation depends on the chunk's CPU mapping: write-combined chunks made recording
  100k pushes take 15.3 ms on the M1 Max, the default cached mapping 8.1 ms (same binary, one run each, unlocked A/B; the
  rest of that cost is the per-draw `setAddress`, about the same as a bind-group switch). The branch uses the cached mapping.

### Resource tables

| | Vulkan (L4) | Metal 4 (M1 Max, M2 Pro) |
|---|---|---|
| Native mechanism | descriptor indexing (core 1.2): a descriptor array binding, partially bound, dynamically indexed | argument buffers tier 2: an array of 8-byte `MTLResourceID`s inside the argument-buffer struct |
| Device report | `descriptorIndexing`, `runtimeDescriptorArray`, `descriptorBindingPartiallyBound`, `descriptorBindingVariableDescriptorCount`, `descriptorBindingSampledImageUpdateAfterBind`, `shaderSampledImageArrayNonUniformIndexing` (native) all true; `maxPerStageDescriptorSampledImages = maxDescriptorSetSampledImages = 1,048,576`, update-after-bind limits the same; `maxBoundDescriptorSets = 32`; `VK_EXT_descriptor_buffer` present (not used) | M1 Max and M2 Pro: `argumentBuffersSupport = tier2`, `maxArgumentBufferSamplerCount = 1024` (`S3_MTL_MANIFEST=1`). Feature Set Tables: 1 M textures per stage from an argument buffer (Apple6+), samplers 996 (Apple7–8), buffers unlimited |
| Form implemented | `BindGroupLayoutEntry::count > 1` → `descriptorCount = count`, `VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT`; `BindGroupEntry::arrayElement` → `dstArrayElement`. Features `descriptorBindingPartiallyBound` and `shaderSampledImageArrayDynamicIndexing` enabled only when `DeviceOptions::bindingArrays` (a delimited block in the constructor). The descriptor pool grows by further pools when exhausted (a table of 131,072 descriptors, or 10^5 per-draw sets in the `group` mode) | the elements take consecutive slots of the bind group's 8-byte-per-binding struct; a binding's first slot is its field index plus the extra slots of earlier arrays; `caps().maxBindingArrayCount = 262,144` (half the 4 MiB bind-group arena; the hardware bound is 1 M) |
| Slang (2026.17) | `Texture2D<float4> textures[131072];` (sized) → `OpTypeArray`, no extra capability. Unsized `Texture2D t[]` → `RuntimeDescriptorArray` (works on SPIR-V) | sized array → `texture2d<float, access::sample> data[131072]` inside the struct: compiles. **Unsized arrays fail**: Slang emits a flexible array member, and the Metal compiler rejects it ("flexible array members are a C99 feature"; "type 'texture2d<…>[]' cannot be used in buffer pointee type"). So the shader declares the table's capacity, and Vulkan then requires the layout's `descriptorCount` to cover it (VUID-VkGraphicsPipelineCreateInfo-layout-07991) |

Slang also has `DescriptorHandle<Texture2D>` in 2026.17. On Metal it is the native handle stored in the data (the record
holds the texture's `MTLResourceID`; the MSL compiles); on SPIR-V it is a `uint2` index into a runtime array
`__slang_resource_heap` that Slang places at the set after the module's blocks, binding 2. That is the truly bindless form
(no table bound per pass on Metal) but it needs an RHI call returning a per-backend 64-bit handle per texture; it was not
benchmarked, because the whole GPU cost of the table form over an untextured draw is already unmeasurable (M2 Pro 4.58 vs
4.59 ms per 100k draws, section 4.3), which bounds what the handle form could save on the GPU.

## 2. What the branch adds to `rhi.h` (all defaults keep the first round's behaviour)

```cpp
constexpr uint32_t kPushConstantSlot = kMaxBindGroups;      // Metal argument-table slot of the push block
struct BindGroupLayoutEntry { ...; uint32_t count = 1; };    // > 1: array binding (resource table)
struct BindGroupEntry       { ...; uint32_t arrayElement = 0; };
struct RenderPipelineDesc   { ...; uint32_t pushConstantBytes = 0; };
class RenderPass { ...; virtual void setPushConstants(const void* data, uint32_t bytes); };   // default: "unsupported", abort
struct Caps          { ...; uint32_t maxPushConstantBytes = 0, maxBindingArrayCount = 0; };
struct DeviceOptions { ...; bool bindingArrays = false; };   // Vulkan: descriptor-indexing features
```
The frozen WebGPU backend compiles unchanged (new fields have defaults; the new virtual has a default body). Compute
passes have no push constants yet (not needed by the benchmark; the Metal compute argument table would need a fifth slot).

Found on the way, not fixed (pre-existing, the `rhi-caps` session owns the barrier code): two `writeBuffer` calls to the
same device-local buffer before one submit make the Vulkan backend's upload pre-pass record two `vkCmdCopyBuffer` to one
buffer without a barrier, which synchronization validation reports as a WRITE_AFTER_WRITE hazard. The benchmark avoids it.
The Vulkan `writeBuffer` also allocates a fresh host-visible staging buffer per call; that dominates the `upload` column
of the Vulkan tables (7–14 ms, with one 201 ms outlier, for the 25.6 MB of the `group` mode at 100k draws).

## 3. The benchmark

`s3 draws bench` (`renderer/draws_bench.cpp`, shaders `draws_*.slang`): N draws of one quad (4 vertices, 6 indices) on a
1024×1024 RGBA8 target in one render pass, each draw with its own 48-byte record (clip-space rectangle, colour, texture
index), laid out on a grid so no two quads touch. Modes, one image per experiment:

- per-draw data: `table` (record in a storage buffer, `firstInstance` = draw index, one bind group: the first round's form);
  `tableubo` (the same table read as uniform buffers, 1024-record chunks, a bind group per chunk); `push` (push constants /
  the Metal ring); `group` (record in a uniform-buffer slice behind a bind group switched per draw: N bind groups).
  Variants `push --first-instance` and `group --first-instance` pass `firstInstance = i` without using it.
- per-draw texture (8×8 RGBA8, nearest): `bindless` (record by `firstInstance`, texture from one table of 131,072 entries
  indexed by the record) against `grouptex` (record by `firstInstance`, texture through a bind group switched per draw).
  Draw i uses texture i mod T, T = min(N, 4096), so consecutive draws always differ in texture.

Per frame: `upload` = CPU time writing the per-draw data (`writeBuffer`; none for `push`); `record` = `beginCommands` to
just before `submit` (pass begin, binds, pushes, draws, end, timestamps); `submit` = the `submit()` call; GPU = timestamps
around the render pass. Each repeat starts with one untimed frame that is read back, hashed and probed: the pixel under every
quad's centre must carry that draw's colour (times one of the texels around the sampled one), so a wrong record or texture
reaching a draw fails the run.

Correctness (validation on): every mode at 1,000, 10,000 and 100,000 draws on the L4 (Khronos validation + synchronization
validation), on the M1 Max and the M2 Pro (`MTL_DEBUG_LAYER=1`; on the M1 Max also `MTL_SHADER_VALIDATION=1` for `push`,
`bindless`, `grouptex` at 1,000), and on KosmicKrisp (Vulkan on the M1 Max) at 1,000 (`tableubo`, added last: all counts on
the M2 Pro, 1k and 100k on the L4, 100k on the M1 Max, not on KosmicKrisp): zero backend errors, zero probe mismatches, and
within each experiment every mode gives the same image hash, the same in every repeat:

| draws | L4 data / texture | M1 Max data / texture | M2 Pro data / texture |
|---|---|---|---|
| 1,000 | `5d6deb4e32f91ebb` / `d45510c808910052` | `555bd4fa38c5e7ab` / `b7a827c9707cab0d` (KosmicKrisp: the same two) | the M1 Max's |
| 10,000 | `ed9ee3c9df29ef76` / `de320878edacd396` | `00623124253261ac` / `1c3906e6e076361e` | the M1 Max's |
| 100,000 | `4ab318f7710050df` / `2b6abd4d34fdc6c7` | `1cc278538beaf698` / `7f3e5dc9b8ece8f4` | the M1 Max's |

The first-round renderer is unchanged by the backend edits: on the L4 `s3 fixtures` gives the first round's result (29 of 30,
`f12` with dual depth peeling failing by design) with zero validation errors, and `tools/battery.sh` gives `W-3d` frame 60
with no pixel over one code between plain peeling and the exact techniques; the same on the M1 Max with `MTL_DEBUG_LAYER=1`.

## 4. Results

Columns: `upload` = CPU time writing the frame's per-draw data, `record` = CPU time recording the frame, `submit` = the
`submit()` call, GPU = the render pass from timestamps; mean (min–max) over the frames counted (3 kept repeats × 30 frames,
or × 20 at 100k). The image column is the first 8 hex digits of the frame hash (equal within an experiment).

### 4.1 NVIDIA L4, Vulkan (second matrix; the first agrees to within 4% on every record and GPU mean)

| draws | mode | frames | upload ms | record ms | record ns/draw | submit ms | GPU ms | image |
|---|---|---|---|---|---|---|---|---|
| 1000 | table | 90 | 0.111 (0.104–0.149) | 0.038 (0.034–0.069) | 37.6 | 0.009 | 0.026 (0.025–0.027) | `5d6deb4e` |
| 1000 | tableubo | 90 | 0.115 (0.107–0.150) | 0.037 (0.034–0.049) | 37.2 | 0.009 | 0.026 (0.025–0.033) | `5d6deb4e` |
| 1000 | push | 90 | 0.000 (0.000–0.000) | 0.044 (0.041–0.064) | 44.0 | 0.004 | 0.020 (0.019–0.022) | `5d6deb4e` |
| 1000 | group | 90 | 0.158 (0.149–0.204) | 0.054 (0.049–0.076) | 53.8 | 0.009 | 0.021 (0.020–0.022) | `5d6deb4e` |
| 1000 | bindless | 90 | 0.116 (0.109–0.169) | 0.040 (0.035–0.057) | 39.9 | 0.009 | 0.027 (0.027–0.028) | `d45510c8` |
| 1000 | grouptex | 90 | 0.116 (0.110–0.155) | 0.054 (0.050–0.077) | 54.4 | 0.009 | 0.026 (0.025–0.027) | `d45510c8` |
| 10000 | table | 90 | 0.180 (0.171–0.220) | 0.215 (0.208–0.242) | 21.5 | 0.010 | 0.133 (0.132–0.136) | `ed9ee3c9` |
| 10000 | tableubo | 90 | 0.194 (0.185–0.221) | 0.216 (0.207–0.241) | 21.6 | 0.009 | 0.132 (0.132–0.140) | `ed9ee3c9` |
| 10000 | push | 90 | 0.000 (0.000–0.000) | 0.382 (0.371–0.415) | 38.2 | 0.005 | 0.092 (0.091–0.126) | `ed9ee3c9` |
| 10000 | group | 90 | 1.014 (0.945–1.257) | 0.360 (0.345–0.398) | 36.0 | 0.011 | 0.069 (0.068–0.076) | `ed9ee3c9` |
| 10000 | bindless | 90 | 0.280 (0.258–0.405) | 0.218 (0.210–0.232) | 21.8 | 0.011 | 0.134 (0.132–0.149) | `de320878` |
| 10000 | grouptex | 90 | 0.436 (0.269–7.958) | 0.375 (0.359–0.443) | 37.5 | 0.012 | 0.140 (0.139–0.145) | `de320878` |
| 100000 | table | 60 | 1.928 (1.872–2.006) | 1.986 (1.951–2.088) | 19.9 | 0.015 | 1.211 (1.210–1.220) | `4ab318f7` |
| 100000 | tableubo | 60 | 1.377 (1.335–1.549) | 1.989 (1.944–2.378) | 19.9 | 0.012 | 1.211 (1.210–1.226) | `4ab318f7` |
| 100000 | push | 60 | 0.000 (0.000–0.000) | 3.819 (3.783–3.931) | 38.2 | 0.009 | 0.723 (0.716–0.783) | `4ab318f7` |
| 100000 | group | 60 | 7.417 (7.098–9.459) | 3.476 (3.392–3.958) | 34.8 | 0.018 | 0.589 (0.576–0.931) | `4ab318f7` |
| 100000 | bindless | 60 | 2.167 (2.102–2.426) | 1.994 (1.951–2.115) | 19.9 | 0.016 | 1.219 (1.217–1.231) | `2b6abd4d` |
| 100000 | grouptex | 60 | 2.206 (2.120–2.376) | 3.513 (3.443–3.939) | 35.1 | 0.018 | 1.285 (1.284–1.309) | `2b6abd4d` |
| 10000 | push+fi | 60 | 0.000 (0.000–0.000) | 0.386 (0.377–0.485) | 38.6 | 0.005 | 0.092 (0.091–0.093) | `ed9ee3c9` |
| 100000 | push+fi | 60 | 0.000 (0.000–0.000) | 3.815 (3.764–3.892) | 38.2 | 0.013 | 0.817 (0.810–1.022) | `4ab318f7` |
| 10000 | group+fi | 60 | 1.095 (1.064–1.145) | 0.357 (0.344–0.380) | 35.7 | 0.011 | 0.069 (0.068–0.069) | `ed9ee3c9` |
| 100000 | group+fi | 60 | 10.957 (10.455–12.248) | 3.646 (3.517–4.848) | 36.5 | 0.031 | 0.578 (0.577–0.593) | `4ab318f7` |

`push` GPU time at 100k draws is bimodal between processes: 0.723 ms (both matrices) or 0.813–0.817 ms (the probe run and
`push+fi` above); `table` and `group` repeat to within 0.01 ms in every process. The 201 ms `upload` maximum of the first
matrix's `group` row at 100k is a staging allocation (section 2).

### 4.2 Apple M1 Max, Metal 4 (second matrix, after the push-chunk fix; shared machine, see section 7)

| draws | mode | frames | upload ms | record ms | record ns/draw | submit ms | GPU ms | image |
|---|---|---|---|---|---|---|---|---|
| 1000 | table | 90 | 0.003 (0.002–0.006) | 0.178 (0.081–1.478) | 178.0 | 0.016 | 0.206 (0.134–0.602) | `555bd4fa` |
| 1000 | tableubo | 90 | 0.005 (0.002–0.106) | 0.244 (0.090–1.275) | 243.9 | 0.020 | 0.213 (0.139–0.899) | `555bd4fa` |
| 1000 | push | 90 | 0.000 (0.000–0.000) | 0.169 (0.093–0.721) | 169.2 | 0.012 | 0.186 (0.062–0.780) | `555bd4fa` |
| 1000 | group | 90 | 0.011 (0.006–0.087) | 0.116 (0.084–0.226) | 116.5 | 0.012 | 0.178 (0.050–0.530) | `555bd4fa` |
| 1000 | bindless | 90 | 0.003 (0.002–0.026) | 0.123 (0.074–0.555) | 123.1 | 0.014 | 0.209 (0.089–0.373) | `b7a827c9` |
| 1000 | grouptex | 90 | 0.002 (0.001–0.006) | 0.134 (0.107–0.216) | 134.4 | 0.010 | 0.235 (0.036–0.896) | `b7a827c9` |
| 10000 | table | 90 | 0.016 (0.010–0.060) | 0.684 (0.578–1.061) | 68.4 | 0.017 | 0.748 (0.468–1.483) | `00623124` |
| 10000 | tableubo | 90 | 0.015 (0.010–0.041) | 0.693 (0.630–0.818) | 69.3 | 0.015 | 0.738 (0.382–1.127) | `00623124` |
| 10000 | push | 90 | 0.000 (0.000–0.000) | 0.850 (0.792–0.940) | 85.0 | 0.018 | 0.730 (0.394–1.047) | `00623124` |
| 10000 | group | 90 | 0.076 (0.054–0.134) | 0.765 (0.722–0.843) | 76.5 | 0.016 | 0.722 (0.381–0.905) | `00623124` |
| 10000 | bindless | 90 | 0.016 (0.010–0.049) | 0.660 (0.577–1.066) | 66.0 | 0.015 | 0.773 (0.427–1.285) | `1c3906e6` |
| 10000 | grouptex | 90 | 0.029 (0.010–0.587) | 1.219 (1.003–3.666) | 121.9 | 0.028 | 0.925 (0.604–1.536) | `1c3906e6` |
| 100000 | table | 60 | 0.170 (0.097–1.100) | 6.460 (5.796–9.229) | 64.6 | 0.032 | 5.610 (4.742–6.681) | `1cc27853` |
| 100000 | tableubo | 60 | 0.127 (0.094–0.181) | 6.536 (6.192–9.953) | 65.4 | 0.025 | 5.541 (4.750–6.547) | `1cc27853` |
| 100000 | push | 60 | 0.000 (0.000–0.000) | 7.990 (7.750–9.664) | 79.9 | 0.022 | 5.496 (4.538–6.487) | `1cc27853` |
| 100000 | group | 60 | 0.634 (0.555–0.853) | 7.209 (6.945–7.522) | 72.1 | 0.023 | 5.552 (4.731–7.301) | `1cc27853` |
| 100000 | bindless | 60 | 0.144 (0.103–0.223) | 5.784 (5.524–6.250) | 57.8 | 0.026 | 5.539 (4.563–12.558) | `7f3e5dc9` |
| 100000 | grouptex | 60 | 0.141 (0.098–0.218) | 9.723 (9.289–10.263) | 97.2 | 0.028 | 6.796 (5.499–8.047) | `7f3e5dc9` |

First matrix (write-combined push chunks), the rows that differ: `push` 100k record 14.095 ms (13.743–14.723), 10k
2.821 ms (1.458–19.003); `bindless` / `grouptex` at 100k: record 5.812 / 10.529 ms, GPU 5.742 (4.974–6.341) / 6.563
(5.712–8.447) ms.

### 4.3 Apple M2 Pro, Metal 4 (1k and 10k from the first matrix, 100k from the second, both on an otherwise idle machine)

Device report: Apple7 and Apple8 families, `argumentBuffersSupport = tier2`, `maxArgumentBufferSamplerCount = 1024`.
Hashes equal the M1 Max's at every count. The first matrix's 100k block had GPU outliers up to 14 ms (means 4.6–7.2 ms);
it was rerun once nothing else was running and those rows are the ones below.

| draws | mode | frames | upload ms | record ms | record ns/draw | submit ms | GPU ms | image |
|---|---|---|---|---|---|---|---|---|
| 1000 | table | 90 | 0.001 (0.001–0.003) | 0.068 (0.064–0.110) | 68.0 | 0.005 | 0.120 (0.079–0.188) | `555bd4fa` |
| 1000 | tableubo | 90 | 0.001 (0.001–0.003) | 0.070 (0.065–0.113) | 70.5 | 0.004 | 0.136 (0.090–0.298) | `555bd4fa` |
| 1000 | push | 90 | 0.000 (0.000–0.000) | 0.082 (0.080–0.108) | 82.3 | 0.003 | 0.128 (0.070–0.209) | `555bd4fa` |
| 1000 | group | 90 | 0.004 (0.004–0.007) | 0.075 (0.073–0.092) | 75.4 | 0.003 | 0.129 (0.072–0.215) | `555bd4fa` |
| 1000 | bindless | 90 | 0.001 (0.001–0.002) | 0.061 (0.060–0.068) | 61.2 | 0.003 | 0.107 (0.074–0.164) | `b7a827c9` |
| 1000 | grouptex | 90 | 0.001 (0.001–0.002) | 0.102 (0.098–0.150) | 102.2 | 0.004 | 0.120 (0.080–0.297) | `b7a827c9` |
| 10000 | table | 90 | 0.012 (0.008–0.018) | 0.563 (0.545–0.607) | 56.3 | 0.005 | 0.458 (0.445–0.532) | `00623124` |
| 10000 | tableubo | 90 | 0.008 (0.007–0.020) | 0.589 (0.578–0.650) | 58.9 | 0.003 | 0.470 (0.456–0.671) | `00623124` |
| 10000 | push | 90 | 0.000 (0.000–0.000) | 0.759 (0.736–0.918) | 75.9 | 0.003 | 0.472 (0.456–0.686) | `00623124` |
| 10000 | group | 90 | 0.041 (0.040–0.058) | 0.684 (0.670–0.696) | 68.4 | 0.003 | 0.490 (0.446–0.612) | `00623124` |
| 10000 | bindless | 90 | 0.008 (0.007–0.013) | 0.548 (0.534–0.645) | 54.8 | 0.003 | 0.475 (0.466–0.555) | `1c3906e6` |
| 10000 | grouptex | 90 | 0.012 (0.008–0.018) | 0.920 (0.894–1.086) | 92.0 | 0.005 | 0.555 (0.538–0.623) | `1c3906e6` |
| 100000 | table | 60 | 0.094 (0.075–0.150) | 5.377 (5.271–5.541) | 53.8 | 0.005 | 4.594 (4.365–4.846) | `1cc27853` |
| 100000 | tableubo | 60 | 0.090 (0.075–0.190) | 5.802 (5.666–6.430) | 58.0 | 0.008 | 4.623 (4.326–6.477) | `1cc27853` |
| 100000 | push | 60 | 0.000 (0.000–0.000) | 7.397 (7.271–7.623) | 74.0 | 0.008 | 4.740 (4.596–7.472) | `1cc27853` |
| 100000 | group | 60 | 0.512 (0.474–0.580) | 6.717 (6.604–6.975) | 67.2 | 0.006 | 5.090 (4.721–5.852) | `1cc27853` |
| 100000 | bindless | 60 | 0.099 (0.077–0.146) | 5.435 (5.229–5.750) | 54.3 | 0.008 | 4.584 (4.391–5.107) | `7f3e5dc9` |
| 100000 | grouptex | 60 | 0.115 (0.076–0.157) | 8.895 (8.742–9.302) | 88.9 | 0.009 | 5.730 (5.342–8.037) | `7f3e5dc9` |

### 4.4 W-3d: recording time per frame (1920×1080, `s3 draws w3d`, frames 0..110 step 10 at one shutter step, 5/45/85 at eight)

Draws and binds are those of the last frame counted (the peeling techniques' counts vary with each frame's layer count).
`frame wall` is the renderer's whole frame including its waits for the GPU (it waits per step to read the layer count and
timestamps).

NVIDIA L4 (first matrix):

| technique | steps | frames | draws/frame | setBindGroup/frame | render+compute passes | record ms/frame | submit ms | frame wall ms | record/wall |
|---|---|---|---|---|---|---|---|---|---|
| peel | 1 | 24 | 296 | 75 | 38+2 | 0.231 (0.201–0.277) | 0.037 | 15.9 (14.3–18.2) | 1.5% |
| peel | 8 | 3 | 2055 | 518 | 263+16 | 1.533 (1.458–1.572) | 0.262 | 111.6 (108.3–116.8) | 1.4% |
| peelkey | 1 | 24 | 551 | 105 | 53+2 | 0.265 (0.228–0.310) | 0.043 | 18.8 (15.7–22.6) | 1.4% |
| peelkey | 8 | 3 | 3806 | 724 | 366+16 | 1.607 (1.527–1.679) | 0.194 | 132.7 (126.4–143.8) | 1.2% |
| abuf | 1 | 24 | 44 | 19 | 8+2 | 0.119 (0.109–0.140) | 0.029 | 9.3 (9.0–11.1) | 1.3% |
| abuf | 8 | 3 | 345 | 138 | 57+16 | 0.547 (0.543–0.553) | 0.105 | 53.6 (52.6–54.2) | 1.0% |
| abufpix | 1 | 24 | 44 | 19 | 8+2 | 0.114 (0.106–0.128) | 0.028 | 8.5 (8.2–8.6) | 1.3% |
| abufpix | 8 | 3 | 345 | 138 | 57+16 | 0.520 (0.507–0.529) | 0.100 | 48.7 (47.5–50.1) | 1.1% |
| dual | 1 | 24 | 180 | 35 | 18+2 | 0.161 (0.144–0.181) | 0.033 | 12.8 (11.8–13.7) | 1.3% |
| dual | 8 | 3 | 1246 | 244 | 126+16 | 0.921 (0.898–0.934) | 0.163 | 85.4 (83.2–88.7) | 1.1% |

Apple M1 Max (first matrix):

| technique | steps | frames | draws/frame | setBindGroup/frame | render+compute passes | record ms/frame | submit ms | frame wall ms | record/wall |
|---|---|---|---|---|---|---|---|---|---|
| peel | 1 | 24 | 296 | 75 | 38+2 | 0.494 (0.425–0.610) | 0.042 | 52.3 (43.1–66.9) | 0.9% |
| peel | 8 | 3 | 2055 | 518 | 263+16 | 3.265 (3.046–3.612) | 0.207 | 392.8 (372.7–430.7) | 0.8% |
| peelkey | 1 | 24 | 551 | 105 | 53+2 | 0.534 (0.427–0.673) | 0.038 | 42.0 (35.4–53.7) | 1.3% |
| peelkey | 8 | 3 | 3806 | 724 | 366+16 | 3.826 (3.233–4.489) | 0.209 | 314.7 (296.2–341.0) | 1.2% |
| abuf | 1 | 24 | 44 | 19 | 8+2 | 0.286 (0.237–0.351) | 0.031 | 17.4 (16.4–19.5) | 1.6% |
| abuf | 8 | 3 | 345 | 138 | 57+16 | 2.104 (1.986–2.315) | 0.217 | 127.5 (123.2–131.1) | 1.6% |
| abufpix | 1 | 24 | 44 | 19 | 8+2 | 0.522 (0.321–1.145) | 0.148 | 44.5 (32.0–56.8) | 1.2% |
| abufpix | 8 | 3 | 345 | 138 | 57+16 | 2.470 (2.107–2.663) | 0.298 | 372.4 (293.3–444.3) | 0.7% |
| dual | 1 | 24 | 180 | 35 | 18+2 | 0.593 (0.376–3.594) | 0.055 | 36.0 (28.6–52.5) | 1.6% |
| dual | 8 | 3 | 1246 | 244 | 126+16 | 2.811 (2.643–3.076) | 0.265 | 281.4 (257.3–323.6) | 1.0% |

Apple M2 Pro (first matrix; `abuf` from the second: in the first, its eight-step run failed once with
`MTL4CommandQueueErrorDomain error 1` and passed on the rerun; the last `dual` rows overlapped by about 20 s with another
session's run that started on `mini`):

| technique | steps | frames | draws/frame | setBindGroup/frame | render+compute passes | record ms/frame | submit ms | frame wall ms | record/wall |
|---|---|---|---|---|---|---|---|---|---|
| peel | 1 | 24 | 296 | 75 | 38+2 | 0.272 (0.199–0.389) | 0.016 | 88.3 (71.8–113.8) | 0.3% |
| peel | 8 | 3 | 2055 | 518 | 263+16 | 2.134 (1.921–2.312) | 0.111 | 678.1 (640.0–745.6) | 0.3% |
| peelkey | 1 | 24 | 551 | 105 | 53+2 | 0.360 (0.255–0.462) | 0.020 | 69.7 (58.2–88.5) | 0.5% |
| peelkey | 8 | 3 | 3806 | 724 | 366+16 | 2.582 (2.470–2.783) | 0.118 | 590.0 (505.4–641.6) | 0.4% |
| abufpix | 1 | 24 | 44 | 19 | 8+2 | 0.216 (0.109–0.490) | 0.023 | 52.8 (35.5–163.2) | 0.4% |
| abufpix | 8 | 3 | 345 | 138 | 57+16 | 2.455 (1.623–3.851) | 0.340 | 402.1 (367.1–449.5) | 0.6% |
| dual | 1 | 24 | 180 | 35 | 18+2 | 0.266 (0.210–0.417) | 0.023 | 64.5 (51.8–83.8) | 0.4% |
| dual | 8 | 3 | 1246 | 244 | 126+16 | 1.698 (1.604–1.829) | 0.112 | 483.4 (464.1–517.5) | 0.4% |
| abuf | 1 | 24 | 44 | 19 | 8+2 | 0.133 (0.126–0.142) | 0.011 | 16.9 (15.9–17.7) | 0.8% |
| abuf | 8 | 3 | 345 | 138 | 57+16 | 0.970 (0.947–0.993) | 0.067 | 124.1 (119.4–127.6) | 0.8% |

Recording one W-3d shutter step (eight-step minus one-step frame, divided by seven): L4 0.06–0.19 ms, M1 Max 0.26–0.47 ms,
M2 Pro 0.12–0.32 ms, depending on the technique.

## 5. What the numbers say, per capability

### Push constants

- **GPU, NVIDIA L4.** At 10^5 draws the first round's table costs 1.211 ms of GPU time (1.210–1.226, four processes);
  push constants 0.72–0.82 ms (process means 0.723, 0.723, 0.816, 0.817), a per-draw uniform binding (`group`) 0.58 ms.
  The probes separate the cause: a nonzero `firstInstance` costs nothing (`push` 0.816 vs `push+fi` 0.813 in one
  process, `group` 0.580 vs `group+fi` 0.579), and reading the same table through uniform buffers instead of a storage
  buffer changes nothing (`tableubo` 1.211–1.213). What costs is the shader's dependent read of a record indexed by the
  instance index; data the driver can place at a fixed binding before the draw (a push block, a bound uniform slice) does
  not pay it. About 4–6 ns per draw on a draw of four vertices; at 10^4 draws 0.133 → 0.092 ms (−0.04 ms).
- **GPU, Apple.** Nothing to gain. M1 Max at 100k draws: table 5.61, push 5.50, group 5.55, tableubo 5.54 ms, each
  spread over about ±1 ms. M2 Pro (the clean machine): table 4.59 (4.37–4.85), tableubo 4.62, push 4.74 (4.60–7.47),
  group 5.09 (4.72–5.85) ms; at 10k 0.458 / 0.470 / 0.472 / 0.490 ms. If anything the table is the fastest form on Apple
  GPUs. They spend 45–55 ns of GPU time per tiny draw whatever carries its data, four to five times the L4's table form.
- **CPU.** Recording a push costs +17–18 ns per draw on the L4 (`vkCmdPushConstants`; 38 vs 20 ns/draw), +15 ns on the
  M1 Max (ring copy + `setAddress`, 80 vs 65 ns/draw) and +20 ns on the M2 Pro (74 vs 54 ns/draw). It removes the table
  upload: 1.9 ms per 100k draws through this Vulkan backend's staging path (a fresh staging buffer per `writeBuffer`; a
  persistently mapped upload ring would make it a 4.8 MB memcpy), 0.09–0.17 ms on the Macs (shared memory, a memcpy). Net CPU per frame at 10^5 draws:
  L4 3.83 (push) vs 3.93 ms (table); M1 Max 8.0 vs 6.6 ms; M2 Pro 7.4 vs 5.5 ms.
- **W-3d.** 44–551 draws per frame at one shutter step (345–3,806 at eight) in 8–53 passes; recording the whole frame
  takes 0.11–0.27 ms on the L4, 0.29–0.59 ms on the M1 Max and 0.13–0.36 ms on the M2 Pro, 0.3–1.5% of the frame's wall
  time. At the L4's 4–6 ns per draw, push constants could save at most 3 µs of GPU time per W-3d frame and would add about
  as much recording time.
- **Verdict.** Stays a capability bit. Both backends offer it (Vulkan natively with 256 bytes on the L4, Metal 4 only as an
  emulation that is a bind-group switch plus a copy), it is an NVIDIA-side GPU gain that appears only past 10^4 draws per
  pass, and the same gain is available without it by binding per-draw data at a fixed slot. The smallest form, which the
  branch carries: `RenderPipelineDesc::pushConstantBytes` (vertex + fragment), `RenderPass::setPushConstants(data, bytes)`,
  `caps().maxPushConstantBytes`, Slang declaration `[[vk::push_constant]] ConstantBuffer<T> x : register(b4, space4)`.
  Worth keeping for per-pass constants (a pass index, a band rectangle) where a uniform buffer per step is the
  alternative; the renderer's per-draw path stays the table.

### Bindless resource tables

- **CPU.** One table bound per pass instead of a bind group per draw saves 16 ns of recording per textured draw on the L4
  (100k draws: 1.99 vs 3.51–3.58 ms; 10k: 0.218 vs 0.373–0.375 ms), 39–47 ns on the M1 Max (5.78–5.81 vs 9.72–10.53
  ms) and 35–37 ns on the M2 Pro (5.44 vs 8.90 ms; 10k 0.548 vs 0.920 ms), cutting recording by 39–45%. Recording with
  the table costs the same as an untextured table draw (L4 1.994 vs 1.986 ms).
- **GPU.** L4: 1.215–1.219 vs 1.285 ms per 100k draws (−0.07 ms, −5%), 10k: 0.133 vs 0.140 ms. M1 Max: 5.54–5.74 vs
  6.56–6.80 ms (−0.8 to −1.3 ms), over spreads of about ±1 ms. M2 Pro: 4.58 (4.39–5.11) vs 5.73 (5.34–8.04) ms (−1.15 ms,
  −20%; the minima differ by 0.95 ms), 10k: 0.475 vs 0.555 ms (−14%). On the Apple GPUs switching the texture's argument
  buffer per draw costs real GPU time; reading the handle from one table costs nothing measurable over an untextured draw
  (M2 Pro 4.58 vs 4.59 ms).
- **Memory and setup.** One descriptor set / one argument-buffer struct of 131,072 slots (1 MiB on Metal) against one bind
  group per distinct texture.
- **W-3d.** Its passes bind the same Slug textures for every draw; nothing changes. The payoff is for scenes with many
  distinct textures per pass (illustration sprites, material textures, glyph atlases per font), and it is the precondition
  for GPU-driven submission (indirect draws whose resources come from data, not from CPU binds), which this round did not
  measure.
- **Verdict.** Enters the interface, in the smallest form that works on both backends: an array binding inside an
  ordinary bind group, indexed by a value in per-draw data (`BindGroupLayoutEntry::count`, `BindGroupEntry::arrayElement`,
  `caps().maxBindingArrayCount`; Vulkan enables `descriptorBindingPartiallyBound` and
  `shaderSampledImageArrayDynamicIndexing`). The shader declares a sized array as the last field of its block. Growing a
  table while frames that use it are in flight needs `UPDATE_AFTER_BIND` on Vulkan (supported on the L4 with the same 1 M
  limits) and is not in the branch; on Metal it is a write into the argument buffer the GPU is not reading, which the
  application has to order itself. The handle form (`DescriptorHandle`, section 1) is the follow-on if per-pass table
  binding ever shows up in a profile.

## 6. Barriers and bindless tables

The `rhi-caps` derivation computes each pass's barriers from what it declares: its attachments and the resources of the bind
groups it binds. A table breaks the second half: a pass that binds a table of 10^5 textures "declares" all of them, and
which ones its shaders read is decided by data at run time. Taking the declaration literally costs O(table size) per pass
and makes any texture in the table that some pass writes look like a hazard for every later pass.

Rule I propose:
1. **A table holds read-only resources.** A resource in a table is never an attachment, a storage-write target or a copy
   destination while a table containing it can be bound; its contents are fixed by `writeTexture` (ordered before the next
   submit) or by work completed before it entered the table. The derivation then ignores tables entirely: no barrier, no
   layout change, no per-element tracking. On Vulkan the backend already keeps every sampled texture in
   `SHADER_READ_ONLY_OPTIMAL` between passes, which is the layout a table's descriptors are written with; on Metal 4 every
   texture is in the residency set and barriers are stage-scoped anyway.
2. **A GPU-written texture that shaders reach through a table is declared by the pass that reads it**, as an explicit read
   (for example `RenderPassDesc::reads` / `ComputePass` reads), beside its table entry. The derivation uses that declaration
   for the write→read barrier and, on Vulkan, for the layout transition; the table entry itself still contributes nothing.
   The alternative, giving table entries their own state transitions, puts per-element state tracking behind every bind of
   the table and is what rule 1 exists to avoid.
3. A pass may still write a texture that is also in a table, provided no draw of that pass reads it through the table
   (rule 1 of `rhi.h`, attachment or binding, never both, applied to the element the pass writes).

## 7. Caveats and what is not verified

- The M1 Max is a shared, busy machine: its GPU spreads are about ±1 ms at 10^5 draws and some 1k/10k runs have outliers
  (one bindless 10k run with a 26 ms frame); the M2 Pro numbers are the cleaner Apple numbers. The first M1 Max matrix ran
  with write-combined push chunks (push recording 14.1 ms at 100k); the second, after the fix, 8.0 ms. Only the second is
  used for push.
- The benchmark's draws are four-vertex quads 2 to 22 pixels wide: it isolates per-draw overhead. Heavier draws dilute
  every difference shown here.
- `upload` on Vulkan is this backend's `writeBuffer` (a new staging buffer and a copy per call), not a production upload path.
- Texture count is capped at 4,096 distinct textures (draw i uses texture i mod T), so the table's GPU behaviour with 10^5
  distinct live textures (descriptor and texture-cache footprint) is not measured.
- Not measured: the `DescriptorHandle` form, update-after-bind, push constants in compute passes, indirect draws.
- `mini` has no lock. Another session's encoder timing (`s3enc`) was running when my first debug-layer correctness run
  started there (a few seconds of `s3 draws` beside it, which may have disturbed that session's numbers); its waiting
  script does not recognise `s3 draws`, and its next script started 23 s before my first matrix ended (the last W-3d
  `dual` rows). My timed runs started only when `pgrep` showed nothing else; the 100k rows used are from a rerun that
  had the machine to itself from start to end.

## 8. Commands

```sh
# Mac (M1 Max): build, correctness, timed matrix
S3_OUT=out-draws S3_BUILD=build-draws S3_SHADER_ARGS="--only spirv,metal" spikes/s3/tools/mac.sh true
cd ~/.local/share/palladion-s3
MTL_DEBUG_LAYER=1 ./build-draws/s3 draws bench --backend metal --shader-dir out-draws --mode <mode> --draws <N> --frames 1 --repeat 2
MTL_DEBUG_LAYER=1 bash <worktree>/spikes/s3/tools/battery.sh ./build-draws/s3 metal out-draws metal draws/runs/battery
LOCK=~/.local/share/palladion-spikes/measure bash <worktree>/spikes/s3/tools/draws.sh ./build-draws/s3 metal out-draws metal bench,w3d
S3_MTL_MANIFEST=1 ./build-draws/s3 draws bench --backend metal --shader-dir out-draws --mode table --draws 10 --frames 1 --repeat 1
# L4
S3_L4_DIR=s3-draws spikes/s3/tools/l4.sh "./build/s3 draws bench --backend vulkan --shader-dir out --mode <mode> --draws <N> --frames 1 --repeat 2"
S3_L4_DIR=s3-draws spikes/s3/tools/l4.sh "LOCK='flock /home/ubuntu/locks/measure' bash src/tools/draws.sh ./build/s3 vulkan out spirv bench,w3d"
S3_L4_DIR=s3-draws spikes/s3/tools/l4.sh "flock ~/locks/measure ./build/s3 draws bench --backend vulkan --shader-dir out --no-validation --mode push --first-instance --draws 100000 --frames 20 --repeat 4"
S3_L4_DIR=s3-draws spikes/s3/tools/l4.sh "S3_VK_MANIFEST=1 ./build/s3 draws bench --backend vulkan --shader-dir out --mode bindless --draws 10 --frames 1 --repeat 1"
# M2 Pro (Metal shaders from out-draws on the Mac)
S3_OUT=out-draws S3_MINI_DIR=s3-draws spikes/s3/tools/mini.sh "MTL_DEBUG_LAYER=1 ./build/s3 draws bench --backend metal --shader-dir out --mode <mode> --draws <N> --frames 1 --repeat 2"
ssh mini 'cd ~/s3-draws && LOCK="" bash src/tools/draws.sh ./build/s3 metal out metal bench,w3d'
```
Raw logs: `~/.local/share/palladion-s3/draws/runs/` on the Mac (`l4-matrix-{1,2}.txt`, `m1max-matrix-{1,2}.txt`,
`m2pro-matrix-1.txt`). Packages installed: none.

