# rhi-caps / caps: native capabilities — availability, Slang reach, half precision measured

Workstream `rhi-caps`, sub-workstream `caps`, branch `spike/s3-vk-rhi-caps` (from `spike/s3-vk-rhi`). Contract line
(Phase 1 spec, S3 "Follow-up", "Native RHI"): which native capabilities enter the interface and in what form (subgroups,
half-precision arithmetic, 64-bit atomics, early fragment tests), and where a pass is implemented per backend instead
(tile memory on Apple, interlock on Vulkan). This workstream establishes availability and reach; `gen-transp` measures
early tests and subgroups inside transparency.

Machines: NVIDIA L4 (Vulkan 1.4.312, driver 580.196.07, LunarG SDK 1.4.363.1 validation + synchronization validation);
Apple M1 Max (Apple7, macOS 27.2.1, Xcode 27.2, Metal 4); Apple M2 Pro (Apple8, macOS 27.0, Xcode 27.1, Metal 4).
Slang 2026.17-25-gc7954ebd1 (the LunarG macOS SDK's `slangc`, also used for the L4's SPIR-V through `build_shaders.py`).
KosmicKrisp (Vulkan on the M1 Max) appears only as a pre-flight remark.

## 1. Verdicts per capability

| Capability | L4 (Vulkan) | M1 Max (Apple7) | M2 Pro (Apple8) | Slang `spirv` | Slang `metal` | Form in the interface |
|---|---|---|---|---|---|---|
| Half arithmetic | yes: `shaderFloat16`; binary16 per op with runtime operands (probe) | yes (always); binary16 per op (probe) | yes; binary16 per op (probe) | `half`/`float16_t` → `Float16` (+`Int16` for bit casts); validates | `half`; accepted; no `asuint16` (use `bit_cast<uint16_t>`) | **Shader-only.** No bit (the prototype already requires `shaderFloat16`). **No measured gain** (section 4): keep binary32 shading |
| 16-bit storage | `storageBuffer16BitAccess`, `uniformAndStorageBuffer16BitAccess` yes | yes | yes | `RWStructuredBuffer<half>` declares `UniformAndStorageBuffer16BitAccess` (not the storage-only bit) | accepted, runs | Shader-only; a required Vulkan feature if ever used |
| Subgroups | size 32 (min = max = 32), all stages, basic/vote/arithmetic/ballot/shuffle/relative/clustered/quad/rotate, quad ops in all stages, extended types | SIMD width 32 (`threadExecutionWidth` of a compiled pipeline), all tested `simd_*`/`quad_*` correct in compute and fragment | same as M1 Max | `Wave*`/`Quad*` → `GroupNonUniform*` capabilities; validate; run correct in compute and fragment | `simd_*`/`quad_shuffle`; run correct; fragment quads are 2×2 (`QuadReadAcrossX` = x^1, `Y` = y^1) on both | **Shader-only + one caps field** (`subgroupSize`, 32 on all three). No size control needed: every device is fixed at 32. `[WaveSize(32)]` emits nothing on either target |
| 64-bit atomics | buffer, shared and image int64 atomics (manifest); on buffers every op probed is correct (max/min/add with carry/CAS) | **none**: `atomic_ulong` max/min rejected, "Unsupported i64 atomic operation for given target" | **max/min only** (`atomic_ulong`, device memory), correct (probe) | `Int64Atomics`; validates; runs | **miscompiled**: emits `atomic_fetch_max_explicit` on `atomic_ulong`, which MSL does not define; an `__intrinsic_asm` to `atomic_max_explicit` works on the M2 Pro. Add/CAS on 64 bits cannot exist on Metal ≤ Apple8 (MSL 4.1 §6.16.4.6) | **Capability enum** `atomic64 = none / minMax / all` (M1 Max / M2 Pro / L4). A technique built on it needs a second path on the M1 Max (Apple7) |
| Early fragment tests | core (EarlyFragmentTests execution mode, no feature bit) | `[[early_fragment_tests]]`, all families | same | `[earlydepthstencil]` → `EarlyFragmentTests`; validates | `[[early_fragment_tests]]`; accepted | **Shader-only**, nothing in the interface. Probe on all three: 0 invocations behind the depth buffer with it; without it, a shader with side effects runs on every fragment (4096 of 4096) |
| Fragment interlock (Vulkan) | sample, pixel and shading-rate interlock: yes | n/a | n/a | ROV / `beginInvocationInterlock()` → `PixelInterlockOrderedEXT`; validates, but **no `Coherent` decoration: wrong on the L4 (4096 of 4096 pixels)**; `globallycoherent` makes it exact (0 of 4096) | `beginInvocationInterlock` unavailable (E36107) | **Device capability bit** (`fragmentInterlock`), enabled at device creation (extension + feature); the per-backend pass states the mode in its shader. Resources it orders must be `globallycoherent` |
| Raster order groups (Metal) | — | `rasterOrderGroupsSupported` = 1; probe exact (control without the attribute: about 3,200 of 4,096 wrong, varies per run) | same (control: 2,173 wrong) | — | **dropped silently**: ROV buffer and ROV texture become plain `device`/`read_write` members (no `raster_order_group` string exists in Slang's compiler library); about 3,300 of 4,096 wrong on the M1 Max. Adding `[[raster_order_group(0)]]` to the emitted argument-buffer member (`probes/patch_rog.py`) makes it exact on both Macs | **Capability bit** (`rasterOrderGroups`) + a shader-toolchain step on Metal (patch or hand-written MSL). No per-pass API |
| Imageblocks / tile functions | — (Vulkan analogue: `dynamicRenderingLocalRead` yes, incl. depth and multisampled; no `VK_EXT_shader_tile_image`) | explicit layout + ROG + tile function: exact (probe) | same | — | not probed through Slang (no Slang spelling found) | **Per-backend pass** (render pass needs `imageblockSampleLength`, `tileWidth/Height`, tile pipelines): Metal-only code behind the pass, not the shared interface |
| 8× multisampling | colour and depth 1/2/4/8 for every format used | `supportsTextureSampleCount:8` = **NO** | **NO** | — | — | **Caps field** `maxSampleCount` (8 / 4 / 4). Agrees with the Feature Set Tables (8 samples from Apple10) |
| Push constants | `maxPushConstantsSize` 256; push descriptors (max 32) | via argument table | via argument table | `PushConstant` storage | a separate `constant T*` at `[[buffer(N)]]`, N numbered after the module's ParameterBlocks (and global across the module: an entry-point `uniform` got `buffer(2)` though `pc` held 1 and was unused there); accepted | reported for the `rhi-caps` session (bindless/push constants is theirs): on Metal 4 a push-constant call is an upload into a ring plus one argument-table address at the reflected slot |

Sources for each device fact: the manifest lines in section 2 (the device's own report) and the probe lines in
section 3; the Metal tables: Apple's Metal Feature Set Tables (October 23, 2026 edition,
https://developer.apple.com/metal/Metal-Feature-Set-Tables.pdf, pages 3-5 and 8-9) and the Metal Shading Language
Specification 4.1 (https://developer.apple.com/metal/Metal-Shading-Language-Specification.pdf, sections 2.11, 5.1.2,
5.2.1.2, 5.6, 6.10.2-6.10.3, 6.14.2, 6.16.4.6).

### Where the device and Apple's tables agree or not

| Table row (Feature Set Tables) | Table says | M1 Max | M2 Pro |
|---|---|---|---|
| 64-bit atomics (p.5, footnote 7) | Apple9; Apple8 has `ulong` min/max on buffers and textures, macOS only | none (compile error) — agrees | min/max correct — agrees |
| SIMD-scoped permute / reduction (p.4) | Apple6 / Apple7 | all correct — agrees | agrees |
| Quad-scoped permute / ballot / reduction (p.4) | Apple4 / Apple6 / Apple7 | `quad_shuffle_xor`, `quad_sum` correct — agrees | agrees |
| Raster order groups, imageblocks, tile shaders (p.4) | Apple4 | all three run exact — agree | agree |
| Max sample count in MSAA render passes (p.9) | 4 for Apple2-Apple9, 8 for Apple10-11 | `supportsTextureSampleCount:8` = 0 — agrees | 0 — agrees |
| Max threadgroup memory (p.8) | 32 KB | `maxThreadgroupMemoryLength` 32768 — agrees | agrees |
| Argument buffers tier 2 (p.4) | Apple6 | tier 2 — agrees | agrees |
| Barycentric coordinates (p.4) | Apple7 | `supportsShaderBarycentricCoordinates` = 1 — agrees | agrees |
| FP32 denormals (p.6) | Apple11 | not probed (binary16 subnormals are kept: probe) | — |

No disagreement found. The MSL specification says 64-bit atomics exist only as `atomic_max_explicit` /
`atomic_min_explicit` (void, relaxed) on `atomic_ulong`; `atomic_fetch_add_explicit` on `atomic_ulong` is rejected on
both Macs, as specified.

## 2. Capability manifests (the devices' own reports)

Printed by the backends with `S3_VK_MANIFEST=1` / `S3_MTL_MANIFEST=1` from `rhi/vulkan/manifest_vk.cpp` and
`rhi/metal/manifest_mtl4.mm`, each called by one line in the device constructor (the first round's lines are kept,
printed first). The Metal manifest also runs MSL probes through an `MTL4Compiler` with the backend's options
(`MTLMathModeSafe`, `preserveInvariance`). Commands:

```
# M1 Max (debug layer on)
S3_OUT=out-caps S3_BUILD=build-caps S3_SHADER_ARGS="--only spirv,metal" spikes/s3/tools/mac.sh \
  env MTL_DEBUG_LAYER=1 S3_MTL_MANIFEST=1 ./build-caps/s3_smoke --backend metal --shader-dir out-caps
# M2 Pro
S3_OUT=out-caps S3_MINI_DIR=s3-caps spikes/s3/tools/mini.sh "S3_MTL_MANIFEST=1 MTL_DEBUG_LAYER=1 ./build/s3_smoke --backend metal --shader-dir out"
# L4 (validation + synchronization validation on)
S3_L4_DIR=s3-caps spikes/s3/tools/l4.sh "S3_VK_MANIFEST=1 ./build/s3_smoke --backend vulkan --shader-dir out"
```

All three runs: `backend errors: 0`, smoke test PASS. Full outputs: appendix A.

Pre-flight remark (KosmicKrisp 1.4.363 on the M1 Max, `caps`-scratch `manifest-kosmickrisp-m1max.txt`): subgroups
only in fragment and compute, no 64-bit buffer atomics, **no `VK_EXT_fragment_shader_interlock`** although the Metal
device under it has raster order groups, sample counts up to 4. A layered Vulkan loses the ordering capability.

## 3. How Slang reaches each capability

Probe sources: `spikes/s3/probes/*.slang` (not compiled by the renderer's shader build). Compiled with the same script
as the renderer (`tools/build_shaders.py <probes> <out> --only spirv,metal`, i.e. `-O2`, column-major), then
`probes/analyze.py <out>` lists, per entry point, `spirv-val --target-env vulkan1.3`, the SPIR-V capabilities,
extensions, execution modes and relevant ops, and the MSL constructs (full listing: appendix B). `s3caps`
(`app/caps.cpp`) runs each probe through the RHI on one backend — the module goes through the backend's own path
(`vkCreateShaderModule`, or the Metal 4 backend's `MTL4Compiler`) — and checks the result against a closed form.

```
source ~/.local/share/palladion-s3/env.sh; cd ~/.local/share/palladion-s3
python3 <wt>/spikes/s3/tools/build_shaders.py <wt>/spikes/s3/probes out-caps/probes --only spirv,metal
python3 <wt>/spikes/s3/probes/analyze.py out-caps/probes
MTL_DEBUG_LAYER=1 ./build-caps/s3caps --backend metal --shader-dir out-caps/probes          # M1 Max
S3_L4_DIR=s3-caps spikes/s3/tools/l4.sh "python3 src/tools/build_shaders.py src/probes out/probes --only spirv; ./build/s3caps --backend vulkan --shader-dir out/probes"
rsync -a ~/.local/share/palladion-s3/out-caps/probes mini:s3-caps/ && S3_OUT=out-caps S3_MINI_DIR=s3-caps spikes/s3/tools/mini.sh "./build/s3caps --backend metal --shader-dir probes"
```

`s3caps` sets `S3_VK_CAPS_FEATURES=1`, under which `enableVulkanCapsFeatures` (manifest_vk.cpp, one line before
`vkCreateDevice`) enables what the probes declare: `shaderInt64`, int64 buffer/shared atomics, subgroup extended
types, size control, 16-bit storage (both bits), and `VK_EXT_fragment_shader_interlock` with sample and pixel
interlock. The renderer needs none of them.

Compiled: SPIR-V 20 of 20 entry points (all pass `spirv-val`); Metal 18 of 20 (the two `beginInvocationInterlock`
entries are rejected by Slang for Metal with E36107).

| Probe (entry) | SPIR-V (capabilities / modes) | L4 | MSL | M1 Max | M2 Pro |
|---|---|---|---|---|---|
| `csHalf`: half arithmetic, `float16_t`, `half4` dot, `normalize(half3)`, overflow, packing | `Float16 Int16` | dot, overflow, packing, normalize, subnormals: exact. `2048+1+1` with **literal** addends = 2050 (the SPIR-V has two half adds: the driver folded them, allowed, see 5.1); with the addend read from memory: 2048 (each add rounded). Binary32 `2^24+1+1` = 2^24+2, folded by Slang's -O2 SPIR-V (5.1) | `half`, `as_type<ushort>` | all exact, each add rounded | same |
| `csHalfStorage`: `RWStructuredBuffer<half>` | `UniformAndStorageBuffer16BitAccess Float16 Int16` | exact (after enabling `uniformAndStorageBuffer16BitAccess`: Slang declares that bit, not `StorageBuffer16BitAccess`) | `half` | exact | exact |
| `csWave` (compute): `WaveActiveSum`, `WavePrefixSum`, `WaveReadLaneAt`, `WaveActiveBallot`, `QuadReadAcrossX`, `WaveActiveMax`, lane index/count | `GroupNonUniform{,Arithmetic,Shuffle,Ballot,Quad}` | 32 lanes, all correct | `simd_sum`, `simd_prefix_exclusive_sum`, `simd_shuffle`, `simd_ballot`, `simd_max`, `quad_shuffle` | 32 lanes, all correct | same |
| `csWaveHalf`: `WaveActiveSum(half)` | `GroupNonUniformArithmetic Float16` | correct (needs `shaderSubgroupExtendedTypes`) | `simd_sum(half)` | correct | correct |
| `csWaveSize32`: `[WaveSize(32)]` | nothing emitted | 32 | nothing emitted | 32 | 32 |
| `fsWave` (fragment): the same plus `QuadReadAcrossY` | as compute | all correct on 4,096 pixels | as compute | all correct | all correct |
| `csAtomic64MinMax`: `InterlockedMax/Min` on `uint64_t` | `Int64 Int64Atomics`, `OpAtomicUMax/UMin` | correct | `atomic_fetch_max_explicit` on `atomic_ulong` (not MSL) | rejected by the compiler | rejected by the compiler |
| `csAtomic64MinMaxMsl`: the same through `__intrinsic_asm "atomic_max_explicit(...)"` on metal | as above | correct | `atomic_max_explicit` | library compiles, pipeline rejected (Apple7 has no 64-bit atomics) | **correct** |
| `csAtomic64Cas`: 64-bit `InterlockedAdd` (carry across halves) and `InterlockedCompareExchange` | `Int64Atomics`, `OpAtomicIAdd`, `OpAtomicCompareExchange` | correct (one CAS winner) | `atomic_fetch_add_explicit`, `atomic_compare_exchange_weak_explicit` on `atomic_ulong` | rejected (not in MSL) | rejected |
| `fsEarly` / `fsLate`: `[earlydepthstencil]`, depth cleared to 0.25, triangle at 0.75, test Less | `EarlyFragmentTests` | 0 invocations / control 4,096 | `[[early_fragment_tests]]` | 0 / 4,096 | 0 / 4,096 |
| `fsRovBuffer`: `RasterizerOrderedStructuredBuffer`, 64 ordered read-modify-writes per pixel | `FragmentShaderPixelInterlockEXT`, `PixelInterlockOrderedEXT`, Begin/End around the whole body, **no `Coherent`** | **wrong: 4,096 of 4,096** | plain `uint device*` (ordering dropped) | wrong: 3,328 of 4,096 | wrong: (appendix C) |
| `fsRovBufferCoherent`: `globallycoherent` ROV | the same + `Coherent` | **exact** | plain member | wrong: 3,192 | wrong |
| `fsInterlock` / `fsInterlockCoherent`: `beginInvocationInterlock()` around the read-modify-write | `PixelInterlockOrderedEXT` + Begin/End | wrong (4,096) / **exact** with `globallycoherent` | E36107 in Slang | — | — |
| `fsRovBuffer` with `[[raster_order_group(0)]]` added to the emitted member (`patch_rog.py`) | — | — | `rov_0 [[raster_order_group(0)]]` | **exact** | **exact** |
| `fsUnordered` (control) | — | 4,096 wrong | — | 3,344 wrong | (appendix C) |
| `fsRovTexture`: `RasterizerOrderedTexture2D<uint>` (accepted only: the RHI has no storage-texture binding) | `PixelInterlockOrderedEXT`; validates | — | plain `texture2d<uint, access::read_write>` (ordering dropped) | accepted | accepted |
| `csPushConst`: `[[vk::push_constant]] ConstantBuffer<PC>`; `csEntryUniform`: entry-point `uniform uint2` | `PushConstant` storage for both | not run (the RHI has no push-constant range) | `constant PC_0* [[buffer(1)]]`; entry uniform `[[buffer(2)]]` | accepted | accepted |

What Slang drops or miscompiles (all silent unless noted):
1. Metal: rasterizer ordering (`RasterizerOrdered*` → plain resources). Wrong results, no diagnostic.
2. SPIR-V: no `Coherent` on rasterizer-ordered buffers, so the interlock orders the critical sections but a write need
   not be visible to the next one. Wrong on the L4. Workaround: `globallycoherent`.
3. Metal: 64-bit `InterlockedMax/Min/Add/CompareExchange` emitted with `atomic_fetch_*` / CAS on `atomic_ulong`, none of
   which MSL defines; compile error (not silent). Workaround for max/min: `__intrinsic_asm` (in `probes/atomic64.slang`).
4. `[WaveSize(32)]`: nothing on either target (on Vulkan a required size is pipeline state:
   `VkPipelineShaderStageRequiredSubgroupSizeCreateInfo`; moot on these devices, all fixed at 32).
5. `asuint16` unavailable on Metal (E36107, not silent); `bit_cast<uint16_t>` works on both.
6. `RWStructuredBuffer<half>` declares `UniformAndStorageBuffer16BitAccess`, the broader feature.
7. `beginInvocationInterlock` has no Metal lowering (E36107); on SPIR-V it is the same pixel interlock as a ROV. I
   found no Slang spelling for sample interlock (`SampleInterlockOrderedEXT`), which per-sample techniques would need;
   unverified.

## 4. Half precision, measured

### What was changed
`shaders/abuffer_half.slang` (new file, new entry points `fsABuildSampleHalf`, `fsABuildPixelHalf`), selected by
`RenderOptions::halfShading` (`s3 render --half`; fixtures: `S3_FIX_HALF=1`), default off. The forward shading of the
A-buffer build pass (`shadeFragment`'s GGX lighting) runs in binary16; positions, the depth plane, the opaque-depth
test and the key stay binary32. The node colour is packed from the half values directly. The A-buffer's "peel"
phase (build + resolve) is the phase it changes.

Binary16 needed two numerical rules (in the file's comments):
1. GGX D in the form 1 − (n·h)² = |n×h|² (Filament's mediump form); the textbook form cancels in binary16.
2. **Every denominator is clamped to the smallest normal half (2^-14), not below.** The first version clamped
   Smith V's denominator to 1e-5 (as the binary32 code does) and left **2,122 pixels black (NaN) on W-3d frame 60 on
   the L4** (max difference 247 codes) while the M1 Max was exact. The SPIR-V keeps the source order
   (`0.5 / max(..)`, then `* n·l`, then `D * F * (V n·l)`: checked with `spirv-dis`), so the L4's compiler rewrote it:
   the Vulkan environment assumes `AllowReassoc`/`AllowRecip` for every operation not decorated `NoContraction`
   (Vulkan spec, "Precision and Operation of SPIR-V Instructions",
   https://docs.vulkan.org/spec/latest/appendices/spirvenv.html), and 0.5 × (1/1e-5) overflows binary16 → inf × (n·l = 0)
   = NaN. Bisection on the L4: ε = 2^-14 alone is exact (0 pixels > 1 code); a `min(V·n·l, 0.5/α)` bound alone turns
   the NaN into 43 too-bright pixels (`min(NaN, x)` returns x). The committed variant has both: the `min()` also
   protects `D * V` from a reassociation the rules permit but the L4 was not seen doing.

### Gate (exactness)
| Machine | `f12` (S3_FIX_HALF=1) | W-3d frame 60, half vs plain peeling | half vs the float A-buffer | Five runs |
|---|---|---|---|---|
| L4, validation + sync | PASS for `abuf` and `abufpix` (0 pixels > 1 code, entity ids exact); all 6 fixtures PASS; 0 errors | 0 pixels > 1 code; 48,607 (2.34%) differ by one (float A-buffer: 31,565, 1.52%); entity ids identical | 38,702 differ by one, none by more | `f62572e49b70de2d` ×5 for `abuf` and ×5 for `abufpix` |
| M1 Max, MTL_DEBUG_LAYER=1 | PASS for both, all 6 fixtures; 0 errors | 0 pixels > 1 code; 53,165 (2.56%) by one (float: 39,777, 1.92%); entity ids identical | 36,159 by one, none by more | `7868bdc62618417d` ×5 for each |

Commands (gate): `S3_FIX_HALF=1 s3 fixtures --technique abuf|abufpix`, then `s3 render --list w3d.bin --steps 1
--frames 60:1:1 --dump-raw --technique peel|abuf|abufpix [--half] --tag f32|half` and `s3 diff`; the L4 script is in
appendix D.

### Speed
W-3d, 1920×1080, 1 step, `--frames 0:12:10 --repeat 4 --no-validation`, first repeat discarded: 36 frames per run.
Phase "peel" (A-buffer build + resolve), ms, mean [min–max]; "paired" is the mean per-frame difference half − float
over the same 36 frames (`probes/paired.py`). Runs alternate order (float first, then half first).

**L4** (under `flock ~/locks/measure`; two blocks of two rounds):

| Technique | Run | float | half | paired half − float |
|---|---|---|---|---|
| `abufpix` (L4 winner) | 1 | 2.461 [2.273–2.635] | 2.476 [2.288–2.658] | +0.015 ms (+0.6%) |
| | 2 | 2.511 [2.317–2.696] | 2.528 [2.351–2.685] | +0.017 ms (+0.7%) |
| | 3 (half first) | 2.484 [2.281–2.658] | 2.496 [2.305–2.666] | +0.012 ms (+0.5%) |
| | 4 (half first) | 2.483 [2.281–2.661] | 2.498 [2.301–2.681] | +0.014 ms (+0.6%) |
| `abuf` | 1 | 3.308 [3.152–3.466] | 3.183 [3.028–3.347] | −0.126 ms (−3.8%; this float run sat 4% above the other three float runs) |
| | 2 | 3.173 [3.023–3.348] | 3.183 [3.028–3.354] | +0.009 ms (+0.3%) |
| | 3 (half first) | 3.306 [3.156–3.473] | 3.303 [3.152–3.457] | −0.003 ms (−0.1%) |
| | 4 (half first) | 3.300 [3.150–3.466] | 3.305 [3.159–3.471] | +0.004 ms (+0.1%) |

**M1 Max** (under the Mac lock; provisional, the machine is shared):

| Technique | Run | float | half | paired half − float |
|---|---|---|---|---|
| `abuf` (M1 Max winner) | 1 | 12.596 [11.557–13.543] | 12.689 [11.713–13.527] | +0.094 ms (+0.7%) |
| | 2 (half first) | 13.890 [11.501–21.456] | 14.076 [11.625–25.210] | +0.186 ms (+1.3%; per-frame spread ±5 ms) |
| `abufpix` | 1 | 38.122 [27.102–51.025] | 38.320 [26.361–53.039] | +0.197 ms (+0.5%) |
| | 2 (half first) | 38.763 [27.331–53.315] | 38.533 [27.595–51.742] | −0.230 ms (−0.6%) |

**M2 Pro**: section 4.1 below.

Verdict: **half-precision shading buys nothing measurable** in the phase it changes, on any of the three GPUs: on the
L4's winner +0.5 to +0.7% (slower, consistently), on the M1 Max's winner +0.7 to +1.3%, everything else within ±1%
except one outlying run. It costs numerical care whose failures differ by vendor: the first version was exact on the
M1 Max and had 2,122 NaN pixels on the L4. The A-buffer
build is bound by its node writes and atomics, not by the GGX arithmetic; a binary16 win would have to come from
register pressure or bandwidth (half storage), which this pass does not have. Recommendation: no interface entry, no
capability bit beyond the `shaderFloat16` the prototype already requires; keep binary32 shading; revisit only for an
ALU-bound pass with measured register pressure.

## 5. Other findings for the interface

### 5.1 Neither the toolchain nor the Vulkan driver keeps the source's rounding steps
The Vulkan environment for SPIR-V assumes `AllowContract`, `AllowReassoc`, `AllowRecip` and `AllowTransform` for any
operation not decorated `NoContraction` (Vulkan spec, appendix "Vulkan Environment for SPIR-V", "Precision and Operation
of SPIR-V Instructions" and "Evaluation of Expressions"). Observed:
- the L4's driver folds binary16 constants: the SPIR-V holds two `OpFAdd %half` (2048 + 1, then + 1) and the result is
  2050; with the addend read from memory it is 2048 (each add rounded). It also rewrote a half division into a
  reciprocal (section 4, rule 2);
- Slang's own `-O2` SPIR-V folds binary32 constants: `float(2^24) + 1.0 + 1.0` is emitted as one `OpFAdd ... 2.0`
  (result 2^24 + 2 on the L4), while Slang's MSL keeps both adds and Metal (`MTLMathModeSafe`) gives 2^24. `precise`
  emits no `NoContraction` on SPIR-V at `-O0` or `-O2`, and on Metal Slang warns that it ignores it (E56005).

Same-host determinism is unaffected (one module compiles one way) and the exactness gates pass, but a claim that a GPU
value equals a CPU reference bit for bit, or that two different shaders compute the same value (why the peeling key uses
one shared vertex shader), holds on Vulkan only as long as nothing is rewritten. The L4 has `shaderFloatControls2` = yes:
`FPFastMathDefault` with no flags would forbid the rewrites. Open point for `C1` (shader toolchain): whether Slang can
emit it, or a SPIR-V post-pass must, and whether Slang's own optimiser can be held to the source's rounding steps.

### 5.2 The Vulkan backend's successive `writeBuffer` copies race
Two `writeBuffer` calls into one buffer before a submit are recorded as two transfer copies with no barrier between
them; synchronization validation reports `WRITE_AFTER_WRITE` (seen in the first probe runs). The interface promises
WebGPU `queue.writeBuffer` semantics (ordered uploads). The renderer never does this; `s3caps` now uploads each buffer
once. Pre-existing; for the `rhi-caps` session's barrier work.

### 5.3 Queues and binding (manifest, for the sessions that own them)
L4 queue families: 0 graphics|compute|transfer|sparse ×16 (64 timestamp bits), 1 transfer ×2, 2 compute ×8, 3 video
decode ×4, 4 video encode ×2 (32 timestamp bits), 5 optical flow ×1. Descriptor indexing with update-after-bind
(1,048,576 per stage), `VK_EXT_descriptor_buffer` (descriptor sizes: storage buffer 16 B, sampled image 4 B), push
descriptors (32), buffer device address, timeline semaphores, `synchronization2`, maintenance 4-6. Absent:
`VK_EXT_descriptor_heap`, `VK_EXT_shader_tile_image`, `VK_EXT_shader_atomic_float2`, `VK_KHR_unified_image_layouts`.

## 6. What was built (files)

| File | What |
|---|---|
| `rhi/vulkan/manifest_vk.cpp` | the Vulkan manifest; `enableVulkanCapsFeatures` (probe features, under `S3_VK_CAPS_FEATURES`) |
| `rhi/metal/manifest_mtl4.mm` | the Metal manifest and its MSL probes (own `MTL4CommandQueue`, residency set, argument table) |
| `rhi/vulkan/rhi_vk.cpp`, `rhi/metal/rhi_mtl4.mm` | one-line hooks (plus declarations); the old manifest blocks moved out |
| `probes/*.slang`, `probes/analyze.py`, `probes/patch_rog.py` | Slang probes, emitted-code listing, the ROG patch |
| `app/caps.cpp` (`s3caps`) | runs the probes through the RHI and checks them |
| `shaders/abuffer_half.slang` | the half-precision build passes |
| `renderer/renderer.{h,cpp}`, `renderer/fixtures.cpp`, `app/main.cpp` | `halfShading` option, `--half`, `S3_FIX_HALF` (4 lines) |
| `probes/time_half.sh`, `probes/paired.py`, `probes/idle.sh` | timed blocks, paired comparison, wait-for-idle on mini |
| `CMakeLists.txt` | the two manifest files, `s3caps` |

`rhi.h` is unchanged; the WebGPU backend is untouched.

Packages installed: none on any machine (cmake and ninja on mini were already there). Scratch:
`~/.local/share/palladion-s3/{out-caps,build-caps,caps}` on the Mac, `~/s3-caps` on the L4 and on mini.

## What is not verified
- Sample-rate interlock through Slang (no spelling found); ROV textures run (accepted only); push constants run.
- The ROG patch is a text substitution shown on one probe, not a toolchain design.
- Why the M1 Max's float `abuf` runs vary ±5 ms per frame in one block: the machine is shared (provisional numbers).
- The cause of the L4's lack of a half-precision gain is inferred (memory/atomic bound pass), not profiled.
