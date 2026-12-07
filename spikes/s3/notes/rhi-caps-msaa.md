# rhi-caps / msaa — 8× multisampling

Sub-workstream of `rhi-caps` (S3 follow-up, native first). Capability: "8× multisampling where present". Question for
the interface: does the sample count stay fixed at 4 (rule 6 of `rhi.h`), or does the interface carry 8 as a device
capability, and what does 8× cost. Branch `spike/s3-vk-rhi-msaa`, from `spike/s3-vk-rhi` at `feabb92`.

## Verdict

- **8× enters the interface as a capability, in the smallest form:** `Caps::sampleCounts`, a mask whose bit values are
  the counts (Vulkan's `VkSampleCountFlags` encoding), holding the counts every forward-target format supports as an
  attachment and a load source. `TextureDesc::sampleCount` and `RenderPipelineDesc::sampleCount` accept any count in the
  mask; rule 6 becomes "sample counts are 1 or a count in `caps().sampleCounts` (1|4 on every device)". Nothing else in
  the interface changes: no new call, no per-backend pass. The cost of 8× lives in the renderer (a shader variant per
  count, buffers sized by the count), not in the RHI.
- **Availability:** the L4 has 8× for every format the renderer uses (device limits and per-format image properties).
  Neither Apple GPU has it: M1 Max (Apple7) and M2 Pro (Apple8) both answer `supportsTextureSampleCount:8` = NO, and
  creating an 8× texture fails Metal's descriptor validation. On Metal the bit is false on Apple7/8.
- **Cost on the L4** (W-3d 1080p, 1 shutter step, 36 frames): the per-pixel A-buffer (`abufpix`, the L4's fastest exact
  technique) goes from 4.78 to 7.01 ms per frame (+47%); plain peeling from 10.79 to 21.43 ms (2.0×). With 8 shutter
  steps (12 frames): `abufpix` 33.0 → 50.9 ms (+54%), peeling 84.7 → 181.7 ms (2.1×). Textures +300 MiB at 1080p for
  `abufpix` (the forward targets go from 152 to 304 bytes per pixel), +554 MiB for peeling.
- **8× is exact under the same gate as 4×** (L4, validation + synchronization validation, 0 errors): `f12` and the other
  five fixtures pass against their closed-form references with every exact technique; on W-3d frame 60 both A-buffers
  are within one 8-bit code of plain peeling at 8×; the 8× frame hashes identically over five runs. 4× frames are
  bit-identical to the previous head on the L4 and on the M1 Max.
- **Consequence for presets (decision for the owner, not taken here):** an 8× preset can only render on Vulkan devices
  that report it; on the Apple machines it does not exist, so it cannot be one of the presets whose Metal and Vulkan
  frames must agree. It buys image quality at edges, not speed (section "What 8× changes in the image").

## Availability, from each device's own report

| Device | API, query | 2× | 4× | 8× | 16× | Source |
|---|---|---|---|---|---|---|
| NVIDIA L4 (driver 580.196.07, Vulkan 1.4.312) | `VkPhysicalDeviceLimits` `framebufferColorSampleCounts`, `framebufferDepthSampleCounts`, `sampledImageColorSampleCounts`, `sampledImageIntegerSampleCounts`, `sampledImageDepthSampleCounts`, `storageImageSampleCounts`; `VkPhysicalDeviceVulkan12Properties::framebufferIntegerColorSampleCounts` | yes | yes | yes | no | all `0xf` |
| NVIDIA L4 | `vkGetPhysicalDeviceImageFormatProperties` (2D, optimal, attachment + sampled) for rgba16float, rg16uint, r8unorm, depth32float (the forward targets), and rg32float, r32uint, rgba8unorm, rgba32float | yes | yes | yes | no | `sampleCounts = 0xf` for all eight |
| NVIDIA L4 | `standardSampleLocations` | | | | | `1`: the device uses the specification's standard positions at 1/2/4/8/16 |
| Apple M1 Max (Apple7, macOS 27.2) | `-[MTLDevice supportsTextureSampleCount:]` | yes | yes | **no** | no | manifest |
| Apple M1 Max | `newTextureWithDescriptor:` 64×64 `MTLTextureType2DMultisample`, render target + shader read, private | | created for all six formats tried (rgba16float, rg16uint, r8unorm, depth32float, rg32float, r32uint) | **rejected**: `-[MTLTextureDescriptorInternal validateWithDevice:]: failed assertion 'Texture Descriptor Validation MTLTextureDescriptor sampleCount (8) is not supported by device.'` (first format, rgba16float; the process aborts) | | manifest, `S3_MTL_MANIFEST=create` |
| Apple M2 Pro (Apple8, macOS 27.0) | the same two queries | yes | yes / created | **no** / the same assertion | no | manifest on `mini` |

Default 4× positions on both Apple GPUs: (0.375, 0.125) (0.875, 0.375) (0.125, 0.625) (0.625, 0.875), the Vulkan
standard 4× table. The orchestrator's belief "the M1 Max has no 8×" holds, and the M2 Pro has none either.

`caps().sampleCounts` as the backends now compute it: L4 `0xd` (1|4|8); M1 Max and M2 Pro `0x5` (1|4). Vulkan: the
intersection of the six device limits above, `framebufferIntegerColorSampleCounts`, and the image-format sample counts of
the four forward-target formats, restricted to 1|4|8 (the counts the renderer has shader variants for). Metal:
`supportsTextureSampleCount:` for 4 and 8 (4× textures of all six formats tried are created on both Apple GPUs; at 8×
there is nothing to intersect). The frozen WebGPU backend keeps the default `1|4` and still compiles
(`clang++ -fsyntax-only` against Dawn's headers).

8× sample positions used by the shaders: the Vulkan specification, chapter "Rasterization", section "Multisampling",
table "Standard Sample Locations" (anchor `standard-sample-locations`; source `chapters/primsrast.adoc` of
KhronosGroup/Vulkan-Docs at `ec77e84a`): (0.5625, 0.3125) (0.4375, 0.6875) (0.8125, 0.5625) (0.3125, 0.1875)
(0.1875, 0.8125) (0.0625, 0.4375) (0.6875, 0.9375) (0.9375, 0.0625). The spec ties them to `standardSampleLocations`:
"If the standardSampleLocations member of VkPhysicalDeviceLimits is VK_TRUE, then the sample counts
VK_SAMPLE_COUNT_1_BIT, ... VK_SAMPLE_COUNT_8_BIT, and VK_SAMPLE_COUNT_16_BIT have sample locations as listed in the
following table".

## What was built

- `rhi.h`: `Caps::sampleCounts` (default `1 | 4`); rule 6 and the `TextureDesc` comment name it. No new virtual.
- Vulkan backend: sample count 1/4/8 mapped as `VkSampleCountFlagBits(count)` for images and pipelines; a self-contained
  block computes `sampleCounts` and prints it under `S3_VK_MANIFEST` (lines prefixed `[vulkan][manifest] samples`).
- Metal backend: texture and pipeline creation already passed the count through; a self-contained block computes
  `sampleCounts` and prints it under `S3_MTL_MANIFEST` (`[metal4][manifest] samples`); `S3_MTL_MANIFEST=create`
  additionally creates 4× and 8× textures of six formats.
- Shaders: the sample count is a compile-time constant `S3_SAMPLES` (default 4) with `kSamplePos` and `S3_INV_SAMPLES`
  per count in `scene.slang`. `tools/build_shaders.py --samples 8` compiles every path with `-DS3_SAMPLES=8` into
  `out/<path>8` (`spirv8`, `metal8`); a file marked `s3-samples: 4` is skipped there (`screen_s1.slang`).
- Renderer: `RenderOptions::samples` (4 or 8); every multisampled target, every multisampled pipeline, the per-sample
  A-buffer heads and the unresolved-sample record (16 bytes per sample) follow it. 8× is refused unless
  `caps().sampleCounts` has it, and for `dual` (not exact, 4× only) and `--s1-overlay` (S1's output carries four
  sample alphas). Plain peeling and key pre-pass peeling generalized for free (their sample-rate passes need nothing;
  one loop in the key pass's shading shader).
- CLI: `s3 render|fixtures --samples 8` (defaults `--shaders` to `spirv8` / `metal8`); the render JSON line ends with
  `"samples"`. `app/common.h`'s shader loader accepts a count suffix on the variant name.
- `tools/msaa.sh check|time`: the gate and the timings below.

Default 4×: the regenerated 4× SPIR-V is byte-identical to the previous head's for 28 of 30 entry points; the two
Screen composite kernels differ because the overlay alphas became an array (`float b[S3_SAMPLES]` instead of `float4`,
same arithmetic in the same order). Metal source differs only in `#line` directives except for the same two kernels.
Frames: W-3d frame 60 at 1 and 2 shutter steps, every exact technique, hashes identical to the previous head on the
L4 (peel, peelkey, abuf, abufpix) and the M1 Max (peel, abuf, abufpix).

## Inventory: every place the prototype assumed four samples

Line numbers are in this branch's head; each site is now parameterized unless marked **4 only**. This is the list a
production renderer must carry as a parameter.

| Site | What depended on 4 |
|---|---|
| `rhi/rhi.h:17-18` (rule 6), `:70` (`TextureDesc::sampleCount`), `:167` (`RenderPipelineDesc::sampleCount`) | "Sample counts are 1 or 4" |
| `rhi/rhi.h:255`, `rhi/vulkan/rhi_vk.cpp:467-483` | `rg32FloatMsaa`: a 4×-only capability for dual depth peeling (**4 only**; dual is refused at 8×) |
| `rhi/vulkan/rhi_vk.cpp:557`, `:757` | image `samples` and `rasterizationSamples` mapped only 4 → `VK_SAMPLE_COUNT_4_BIT`, else 1 |
| `rhi/metal/rhi_mtl4.mm:332`, `:336`, `:450` | none: texture type, `sampleCount` and `rasterSampleCount` pass the count through |
| `rhi/webgpu/rhi_wgpu.cpp:463`, `:680` | passes the count through; core WebGPU has only 1 and 4 (frozen backend, caps stay 1|4) |
| `shaders/scene.slang:95-107` | `kSamplePos[4]`, the standard 4× positions (used by every depth-plane evaluation and by the glyph overlay sample pass) |
| `shaders/scene.slang:125` (`planeSample`) | evaluates the depth plane at `kSamplePos[s]`: every technique's per-sample depth |
| `shaders/layercount.slang:12`, `peel.slang:36`, `:57`, `composite.slang:16`, `abuffer.slang:27`, `abuffer_resolve.slang:120`, `:123`, `overlay.slang:70`, `ddp.slang:21`, `:37` | none: sample-rate passes (`SV_SampleIndex`) adapt to the attachment's count |
| `shaders/count.slang:15` | max layer count reduced over 4 samples |
| `shaders/peel.slang:84` | key pre-pass shading: coverage mask built over 4 samples |
| `shaders/peel.slang:76`, `abuffer.slang:49` (`SV_Coverage`), `abuffer.slang:77` (node word 7) | coverage masks: 32-bit, enough up to 32×; no change |
| `shaders/abuffer.slang:38`, `abuffer_resolve.slang:68` | per-sample A-buffer: list head index `pixel * 4 + s` |
| `shaders/abuffer.slang:57` | per-pixel A-buffer build: coverage ∧ depth test over 4 samples |
| `shaders/resolve.slang:34-35`, `:39`, `:50-51` | 3D resolve: `o[4]`, `L[4]`, loop over 4, `* 0.25` |
| `shaders/resolve.slang:17`, `:56-57`; `screen_core.slang:19` | unresolved-sample store record: 16 words = 4 samples × 4 words (64 bytes; 128 at 8×) |
| `shaders/resolve.slang:66-69` | `EntityID` and resolved depth taken at sample 0, whose position moves with the count (3,043 entity ids change on W-3d frame 60 between 4× and 8×); a production renderer should choose the id sample on purpose |
| `shaders/screen.slang:23-24`, `screen_core.slang:30`, `:40-48` | overlay alpha per sample `b` as a `float4`; `q_s` normalisation over 4; fallback weight `0.25` |
| `shaders/overlay.slang:75` | glyph overlay alpha evaluated at `kSamplePos[s]` (parameterized through the table) |
| `shaders/screen_s1.slang:27-28`; `s1_resolve_frag.slang` / `s1_resolve_simple.slang:12-13`, `:179`, `:285-288`, `:316` | S1's Tier-0 resolve tracks the overlay alpha at the four 4× positions (`b4`, picked from its 64-sample mask by four indices in `msaa_bits`) and outputs four unorm8 per pixel (**4 only**: at 8× S1 must output eight alphas at the 8× positions, indices for eight samples) |
| `renderer/renderer.cpp:147` | every multisampled target created with 4 samples |
| `renderer/renderer.cpp:300`, `:343`, `:358`, `:362` | every multisampled pipeline (mesh passes, peel under-composite, A-buffer resolve, overlay sample pass) at 4 |
| `renderer/renderer.cpp:181-184` | unresolved store capacity `maxBind / 64` and size `capacity * 64` |
| `renderer/renderer.cpp:204`, `:671` | per-sample A-buffer head count and clear size `pixels * 4` |
| `renderer/fixtures.cpp:184` | `f12` CPU reference at pixel centres: holds at any count (every edge on a pixel boundary) |
| `renderer/fixtures.cpp:15-16` | `swap-pixel-*`: needs half the samples left of x = 0.5 inside the pixel: samples 0, 2 at 4×; 1, 3, 4, 5 at 8× (holds) |

## Correctness at 8× (L4, validation + synchronization validation)

Command (from `spikes/s3`): `S3_L4_DIR=s3-msaa tools/l4.sh 'python3 src/tools/build_shaders.py src/shaders out --only spirv --samples 8; bash src/tools/msaa.sh check ./build/s3 vulkan out ~/s3/w3d.bin runs/check'`.

- Fixtures at 8×, techniques peel, peelkey, abuf, abufpix: **24 of 24 pass, 0 backend errors.** `f12`: 0 pixels off by
  more than one code, float error ≤ 0.00072, 0 entity mismatches, depth complexity 12 = reference, for all four.
  `swap-pixel-a/-b`: 0.50 / 1.00 with exactly 1,080 unresolved pixels, as at 4×.
- W-3d frame 60, 1 step, 1080p, against plain peeling at the same count:

| | 4×: differing / >1 code / entity ids | 8×: differing / >1 code / entity ids |
|---|---|---|
| peelkey | 0 / 0 / 0 | 1 / **1 (12 codes)** / 0 |
| abuf (per-sample nodes) | 31,565 / 0 / 0 | 32,128 / 0 / 0 |
| abufpix (per-pixel nodes) | 31,565 / 0 / 0 | 32,128 / 0 / 0 |

  The two A-buffers produce the same frame as each other at 8× (hash `84c4792541de863f`), and differ from peeling by
  exactly one code where they differ, as at 4× (peeling blends in half floats, the A-buffer once in 32-bit floats).
  Key pre-pass peeling misses one pixel by 12 codes at 8×: its shading pass matches depths across two shaders with a
  16-ulp tolerance, the reason it was already rejected in the first round (not exact by construction).
- Five runs at 8×, frame 60: `abufpix` image `84c4792541de863f` entity `e07149b158aa7096`, 5 of 5; `peel` image
  `de036c64a7e652fa`, same entity hash, 5 of 5. Errors 0 in every run.

Not run at 8×: Metal (no device has it), dual depth peeling (refused), the S1 overlay path (refused), 4K.

## Cost on the L4 (W-3d 1920×1080, 4× against 8×)

Timed under `flock ~/locks/measure`, `--no-validation`, one locked run per row, first repeat discarded. Command:
`S3_L4_DIR=s3-msaa tools/l4.sh 'python3 src/tools/build_shaders.py src/shaders out --only spirv --samples 8; export LOCK="flock $HOME/locks/measure"; bash src/tools/msaa.sh time ./build/s3 vulkan out ~/s3/w3d.bin runs/time.jsonl s1 abufpix,peel,abuf; bash src/tools/msaa.sh time ./build/s3 vulkan out ~/s3/w3d.bin runs/time.jsonl s8 abufpix,peel'`.
GPU time per phase per frame in ms, mean [min–max]; "transparency" is the `peel` phase of the renderer (the exact
technique's own passes); unresolved pixels and nodes are maxima over the timed frames; memory is the run's peak.

**1 shutter step** (`--steps 1 --frames 0:12:10 --repeat 4`, 36 frames timed):

| technique | samples | opaque | count | transparency | resolve3d | overlay | screen | final | **GPU total** | unresolved px | nodes | peak textures / buffers / driver (MiB) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| abufpix | 4 | 0.24 [0.23–0.28] | 0.37 [0.35–0.38] | 2.44 [2.25–2.62] | 0.19 [0.18–0.22] | 0.06 | 0.52 [0.51–0.54] | 0.32 | **4.78 [4.56–4.96]** | 99,652 | 3,974,895 | 380 / 2,290 / 2,684 |
| abufpix | 8 | 0.39 [0.36–0.47] | 0.67 [0.64–0.70] | 3.83 [3.50–4.18] | 0.53 [0.50–0.57] | 0.07 | 0.56 [0.53–0.58] | 0.32 | **7.01 [6.61–7.40]** | 133,661 | 4,818,542 | 680 / 2,417 / 3,114 |
| peel | 4 | 0.24 [0.23–0.28] | 0.37 [0.35–0.38] | 8.42 [6.91–10.59] | 0.21 [0.20–0.24] | 0.06 | 0.52 [0.51–0.54] | 0.32 | **10.79 [9.25–12.95]** | 100,252 | — | 633 / 234 / 883 |
| peel | 8 | 0.40 [0.36–0.48] | 0.70 [0.65–0.82] | 18.16 [15.50–23.81] | 0.55 [0.51–0.61] | 0.07 | 0.57 [0.54–0.59] | 0.33 | **21.43 [18.65–27.13]** | 133,864 | — | 1,187 / 361 / 1,568 |
| abuf | 4 | 0.24 [0.23–0.29] | 0.37 [0.35–0.40] | 3.39 [3.14–4.27] | 0.20 [0.19–0.22] | 0.06 | 0.52 [0.48–0.54] | 0.32 | **5.74 [5.46–6.61]** | 99,652 | 7,745,335 | 380 / 2,314 / 2,708 |
| abuf | 8 | 0.38 [0.36–0.39] | 0.73 [0.64–1.22] | 7.49 [7.08–7.95] | 0.54 [0.50–0.57] | 0.07 | 0.60 [0.53–1.46] | 0.32 | **10.77 [10.17–12.57]** | 133,661 | 15,490,774 | 680 / 2,472 / 3,169 |

**8 shutter steps** (`--steps 8 --frames 5:6:20 --repeat 3`, 12 frames timed):

| technique | samples | opaque | count | transparency | resolve3d | overlay | screen | final | **GPU total** | unresolved px |
|---|---|---|---|---|---|---|---|---|---|---|
| abufpix | 4 | 1.16 [0.95–1.31] | 3.15 [3.04–3.31] | 21.46 [20.07–22.67] | 1.63 [1.53–1.79] | 0.45 | 4.23 [4.04–4.41] | 0.30 | **33.03 [31.42–34.43]** | 98,628 |
| abufpix | 8 | 2.59 [2.38–2.74] | 5.65 [5.27–6.08] | 32.17 [28.66–37.08] | 4.51 [4.27–4.72] | 0.57 | 4.49 [4.27–4.62] | 0.32 | **50.93 [46.78–56.38]** | 130,444 |
| peel | 4 | 1.55 [1.50–1.58] | 3.36 [3.19–3.52] | 72.37 [61.85–82.37] | 1.79 [1.73–1.84] | 0.50 | 4.20 [4.10–4.27] | 0.33 | **84.74 [74.17–94.90]** | 98,864 |
| peel | 8 | 3.75 [3.64–3.84] | 6.69 [6.29–7.54] | 160.06 [134.68–175.99] | 4.94 [4.55–5.84] | 0.68 | 4.63 [4.35–5.15] | 0.33 | **181.72 [155.97–198.63]** | 131,104 |

(Readback 0.64 ms per frame in every row, not shown. The 4× rows reproduce the first round's numbers: `abufpix` 4.78
and peeling 10.76 ms total there.)

Reading:
- `abufpix` pays least for 8× (+2.2 ms, +47% at 1 step; +54% at 8 steps) because its build pass shades once per pixel
  and stores a coverage mask: only its resolve runs per sample. Its transparency phase grows 57%, nodes 21% (more pixels
  get a covered sample from small triangles). The fixed-cost passes double or worse: opaque +63%, layer count +81%, the
  3D resolve 2.8× (eight loads per target and more unresolved pixels to store, each record twice as large).
- Plain peeling doubles (transparency 2.2×): every layer pass runs at sample rate, and the count pass reports 17 layers
  per sample on frame 60 at 8× instead of 12 (eight positions find deeper spots of the stack; the A-buffers and peeling
  agree at 8×, so the extra layers are real or empty, never missing). The per-sample A-buffer also roughly doubles
  (nodes 2.0×).
- Frames per second end to end (wall clock, one frame in flight, timestamps on): `abufpix` 110.2 → 88.3 at 1 step,
  14.7 → 13.4 at 8 steps; peeling 69.1 → 37.6 and 9.2 → 4.8.
- Memory at 1080p: the forward targets go from 152 to 304 bytes per pixel (+300 MiB, exactly what the `abufpix` peak
  shows); peeling's layer targets double too (+554 MiB textures). The unresolved store's record doubles to 128 bytes
  (the prototype's full-size store: 127 → 253 MiB). Driver-reported device memory: +430 MiB for `abufpix`, +685 MiB for
  peeling. At 4K every texture figure is four times larger (`abufpix` ≈ 2.7 GiB of textures at 8×, which the L4's
  23 GiB holds; not run).

## What 8× changes in the image (observables, no quality verdict)

- Coverage at an edge is quantized in eighths instead of quarters: an edge pixel can take nine levels between the two
  sides instead of five.
- More pixels are edge pixels: the unresolved count (pixels whose 3D samples differ) rises by about a third, 99,652 →
  133,661 (4.8% → 6.4% of the frame, maximum over the timed frames, `abufpix`).
- W-3d frame 60, `abufpix`, 4× against 8×: 18,756 pixels (0.90%) differ, 11,325 by more than one code, at most 97 codes
  (histogram: 1 code 7,431; 2: 2,523; 3–4: 2,802; 5–8: 3,425; 9–16: 1,885; > 16: 690). The heat map
  (`s3 diff --png`) shows them along geometric edges only: silhouettes against other entities (6,463 pixels next to an
  entity boundary) and edges inside one entity (folds and overlapping translucent layers of one surface), plus single
  pixels of one code on surfaces. 3,043 `EntityID` values change, all from sample 0 moving.
- What it does not change: interiors of surfaces, the correlated resolve's formula, the exactness of the transparency.
  Whether the finer edges are worth +47% GPU time on the L4 (and an L4-only preset) is a taste and product call.

## M2 Pro

Not timed: it reports no 8× (above). The manifest run built the Metal binary there (`S3_OUT=out-msaa S3_MINI_DIR=s3-msaa
tools/mini.sh 'S3_MTL_MANIFEST=1 ./build/s3 render --backend metal --shader-dir out --list w3d.bin --technique abufpix --frames 60:1:1'`).

## Commands

- Mac build (4× and 8× shaders, Metal + Vulkan binary): `S3_OUT=out-msaa S3_BUILD=build-msaa S3_SHADER_ARGS="--only spirv,metal" spikes/s3/tools/mac.sh python3 <worktree>/spikes/s3/tools/build_shaders.py <worktree>/spikes/s3/shaders out-msaa --only spirv,metal --samples 8`.
- Manifests: `S3_VK_MANIFEST=1 ./build/s3 render --backend vulkan ...` on the L4; `S3_MTL_MANIFEST=1` and
  `S3_MTL_MANIFEST=create ./build-msaa/s3 render --backend metal ...` on the M1 Max (and on `mini` through `mini.sh`).
- 4× bit identity: W-3d frame 60, `--steps 1` and `--steps 2`, each exact technique, `imageHash`/`entityHash` from the
  render JSON, compared with the same loop run from an archive of `feabb92` (L4: peel, peelkey, abuf, abufpix; M1 Max:
  peel, abuf, abufpix).
- Gate and timings: `tools/msaa.sh` as above.

## What failed, caveats

- Creating an 8× texture on Apple7/8 is not a recoverable error: Metal's descriptor validation asserts and the process
  aborts (an `@try` does not catch it), so `S3_MTL_MANIFEST=create` ends at the first 8× format. The device query is
  the check a backend must make.
- The first pass of `tools/msaa.sh check` used a `sed` with more than nine capture groups and printed mangled hash
  fields; fixed and rerun (results above are from the rerun).
- Not verified: where on frame 60 the 17-layer samples are; 4K at 8×; the 8× sample positions by an empirical probe
  (the shaders rely on `standardSampleLocations = 1`; the `swap-pixel` fixtures check only the split at x = 0.5).

Packages installed: none.
