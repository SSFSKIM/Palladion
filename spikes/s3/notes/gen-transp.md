# gen-transp: native transparency techniques (S3 follow-up)

Workstream `gen-transp` of the S3 follow-up round: the fastest exact transparency technique per backend on `W-3d` and the
12-layer fixture `f12`, among the A-buffer with early fragment tests and subgroup sorting, Vulkan fragment-interlock
variants, other native-only techniques, and plain peeling as the reference. Apple imageblocks with raster order groups
belong to workstream `apple-tile` and are not here. Branch `spike/s3-vk-transp`.

## Verdicts

- **Vulkan (L4, deciding machine): `abufpix+cs+nc`.** The per-pixel A-buffer, unchanged build, with its list resolve and
  the per-step 3D resolve fused into one compute pass (4 lanes per pixel, one per sample) and the layer-count pass dropped
  (the resolve reports the depth complexity). Whole frame against the first-round `abufpix` / plain peeling:
  W-3d 1080p 1 step **4.18** vs 4.82 / 10.97 ms (-13%); 8 steps **26.73** vs 31.66 / 85.30 (-16%); 4K 1 step **15.24**
  vs 17.82 / 37.15 (-14%); `f12` best **6.22** vs 6.65 / 13.74 (-6%, 128 MiB node budget). Transparency phase at 1080p 1 step: 2.43 vs 3.05 / 9.18 ms.
  It needs no extension and no optional feature beyond what the prototype already enables, plus storage images.
- **Metal (M2 Pro, clean machine; M1 Max provisional): the gated per-pixel A-buffer with a fused resolve.** Without the
  gate (`+g`, see "Apple: per-sample re-execution") the per-pixel A-buffer is 2.5-17x slower on Apple GPUs, so every
  Metal ranking below is of gated variants. At 1080p, `abufpix+cs+nc+g` leads (frame 14.93 ms at 1 step, 116.8 at 8
  steps); at 4K and on `f12`, `abufpix+fr+g+so` (fused fragment resolve, one sort per pixel) leads (40.65 ms 4K, `f12`
  14.11 best) with `cs+nc` 4-12% behind. Ranking of the portable techniques by M2 Pro whole frame, 1080p 1 step:
  `abufpix+cs+nc+g` 14.9 < `abuf+cs+nc` 15.5 ~ `abuf` 15.5 < `abufpix+fr+g` 16.1 < `abufpix+rs+g` 16.4 <
  `abufpix+g` 16.7 ~ `abufpix+fr+g+so` 16.7 < `abufpix+rz+g` 17.4 < `abufpix+ps` 17.5 < `abufpix+ef+g` 19.8 <
  `abufpix+cs+nc+sg+g` 24.6 << `abufpix` (ungated) 42.4 << `peel` 87.3.
- **One technique serves both backends**: `abufpix+cs+nc`, with the gate on Metal. Where Apple's 4K/`f12` margin for
  `fr+so` matters, that is a per-backend resolve choice (root I6), worth 4-12% of the frame there.
- **Lost:** fragment-shader interlock (+1.4 ms at 1080p on the L4: `ps+il` 6.71, `ps+ilu` 6.53 vs `ps` 5.30 vs `abufpix`
  4.82); subgroup rank sort (`cs+nc+sg` 4.91 vs 4.18); sort-once on the L4 (5.13); fixed slots (`ps`, 5.30, and 2.6x the
  memory). **Neutral:** early fragment tests (`ef` 4.85, `rz` 4.76 vs 4.82): W-3d has few translucent fragments behind
  opaque geometry. Register sort (`rs`) is within noise on W-3d and worse on `f12`. 64-bit-atomic insertion was not built
  (argument below).

All numbers: L4 = NVIDIA L4, Ubuntu 22.04, driver 580.196.07, Vulkan 1.4.312; M2 Pro = Mac mini, Apple8, macOS 27.0;
M1 Max = the shared MacBook, Apple7, macOS 27.2. Mean [min-max] over the timed frames, first repeat discarded
(`tools/timing.sh` protocol: 1080p 1 step 12 frames x 3 timed repeats = 36 frames; 1080p 8 steps and 4K 1 step 6 x 2 =
12 frames; `f12` best and mean of 8 repeats), `--no-validation`, under the machine's measurement lock.

## Techniques: how to select them

`--technique <base>[+mod...]` in `s3 render` and `s3 fixtures` (a comma list in fixtures). Bases are the first round's
(`peel`, `peelkey`, `dual`, `abuf` = per-sample nodes, `abufpix` = per-pixel nodes with a coverage mask). Modifiers
(`renderer/renderer.h`, `TranspVariant`; parsing and validity in `renderer/transp_native.cpp`):

| mod | what it does | backends | Vulkan needs | RHI needs |
|---|---|---|---|---|
| `ef` | A-buffer build with `[[early_fragment_tests]]` and a depth test biased toward the camera (constant 64, slope 1), so it never rejects what the shader's plane-depth test accepts; the shader test stays (plain peeling's rule) | both | none (SPIR-V `EarlyFragmentTests`); per-pixel nodes take `VK_EXT_post_depth_coverage` | depth bias in `DepthState` |
| `rz` | the early raster depth test is the occlusion test, no shader test; per-pixel nodes take the post-depth coverage | both | `VK_EXT_post_depth_coverage` | caps `postDepthCoverage` |
| `fr` | list resolve and per-step 3D resolve fused in one single-sample fragment pass (no 4x accumulation targets) | both | none | none |
| `cs` | `fr` as a compute pass: 32 lanes = 8 pixels x 4 samples, quad results combined with subgroup shuffles; writes the five 3D-resolve targets as storage images | both | storage images (format declared, so no `shaderStorageImageWriteWithoutFormat`), subgroup basic + shuffle + arithmetic in compute | `BindingType::StorageTexture`; storage textures rest in `GENERAL` (Vulkan); 4 lanes of a pixel in one subgroup |
| `nc` | no layer-count pass; the fused resolve publishes the max layers per sample by atomic max (needs `fr`/`cs`) | both | none | none |
| `sg` | `cs` with a group-shared rank sort across the quad | both | as `cs` | as `cs` |
| `rs` | resolve sort in registers (constant-indexed, `kReg` = 8) with the first round's selection fallback | both | none | none |
| `so` | fused resolve walks and sorts the pixel's list once, checks per-sample order (`kOnce` = 24, fallback beyond) | both | none | none |
| `psK` | K fixed slots per pixel (default 4) taken by atomic, exact overflow list | both | none | none |
| `il` / `ilu` | slots taken inside an ordered / unordered pixel interlock instead of an atomic | Vulkan | `VK_EXT_fragment_shader_interlock`, `fragmentShaderPixelInterlock` | caps `interlockPixel` |
| `g` | Metal: the per-pixel build runs once per fragment (`sample_id` gate before the first atomic) | Metal | (not used: on Vulkan `SampleId` forces sample-rate shading) | none |
| `v` | resolve reads a node with two 16-byte loads | both | none | none |

The first-round techniques are unchanged without modifiers: W-3d frame 60 on the L4 hashes the same at the branch point
`d82d8da` and at this branch head (`peel` `0f57b00892eca1f5`, `abuf` and `abufpix` `e7486ef3b1d6594f`).

Entry points (`shaders/`): `abuffer_native.slang` (ef/rz builds, gated builds, `fsCountRZ`), `peel_native.slang`
(`peel+rz`), `abuffer_sort.slang` (register sort, counted resolve, `roundHalf`), `abuffer_fused.slang` (fr, so),
`abuffer_cs.slang` (cs, sg), `abuffer_slots*.slang` (ps, il, ilu), `abuffer_vec.slang` (v). Slang cannot express
post-depth coverage, sample interlock or unordered interlock; `tools/build_shaders.py` applies `//! patch <entry> <kind>`
lines after compiling (SPIR-V: disassemble, edit execution modes and capabilities, reassemble, validate; MSL:
`[[sample_mask]]` -> `[[sample_mask, post_depth_coverage]]`).

## Exactness

L4 gate, run `l4-b` (`tools/transp_matrix.sh`, Vulkan validation + synchronization validation on): `s3 fixtures` passes
for all 18 techniques (108 of 108; `f12` against its CPU reference with entity ids: 0 pixels over one code, 0 entity
mismatches); `W-3d` frame 60 renders with `errors=0` for all 18; five-run frame hash identical for all 18.

`s3 diff` against `--technique peel`, W-3d frame 60, 1080p, one step (L4):

| technique | pixels differing | over one code | max | frame hash |
|---|---|---|---|---|
| `abuf`, `abufpix`, and every `+ef`, `+rs`, `+fr`, `+fr+so`, `+cs`, `+cs+nc`, `+cs+nc+sg`, `abuf+cs+nc`, `+ef+cs+nc`, `+ps`, `+ps+il`, `+ps+ilu` | 31,565 | 0 | 1 | `e7486ef3b1d6594f` (all 15 identical) |
| `abufpix+rz`, `abuf+rz` | 31,571 | 5 | 8 | `cb123f5afa0c97d3` |

The 31,565 one-code pixels are the first round's (A-buffer against peeling, `abuf` and `abufpix` alike). Every exact
variant is bit-identical to the first-round A-buffer on the L4. On Metal (M1 Max, `MTL_DEBUG_LAYER=1`, build before the rounding fix below) the fixtures
pass with `errors=0` for `peel, abuf, abufpix, abufpix+g, +ef+g, +rz+g, +cs+nc+g, abuf+cs+nc, +ps+g, +cs+nc+sg+g`; on the
M2 Pro for `peel, abuf, abufpix, +g, +ef+g, +cs+nc+g, abuf+cs+nc, +ps` (48/48) and, after the rounding fix below,
`+fr+g, +fr+g+so, +cs+nc+g, abuf+cs+nc` (24/24). On both Apple GPUs `abufpix+g`, `+fr+g` and `+cs+nc+g` hash the same
(`7b4b6f29616e0cbe`, 92,269 unresolved pixels).

**The early-test reference.** `ef` keeps plain peeling's occlusion rule (the shader compares the plane depth against the
opaque depth; the biased early test only discards what that comparison would discard), so plain `peel` is its
like-for-like reference, and `ef` is bit-identical to `abufpix`. `rz` changes the rule (rasteriser depth against
rasteriser depth). A `peel+rz` (Vulkan) was built to give it a like-for-like reference and does not serve: in a
sample-rate fragment shader on the L4, `SV_Position.z` is not the value the depth test compares, and `peel+rz` differs
from `abufpix+rz` on 267 pixels by more than one code. So `rz` is compared with plain peeling and its 5 pixels are
explained individually: in the whole frame 10 samples keep a different fragment set under the two rules; each of the 5
pixels has one sample where a fragment of draw 5 (the sheet) or draw 6 (the torus) has its plane depth and its raster
depth on opposite sides of the opaque depth: (580,677) s0, (470,697) s3, (799,743) s0, (747,787) s2, (758,789) s0.
That is a legitimate rule difference at grazing intersections, not an error, but it is not exact by this round's
definition, and `rz` buys 0.06 ms; it is not a candidate.

**Rounding of the fused resolves.** `fr` and `cs` composite in registers where the two-pass path stores to RGBA16F
accumulation targets and reads back, so they round the composite to half before the 3D resolve. With
`f32tof16`/`f16tof32` (SPIR-V `OpFConvert` to half and back), the L4 kept float32 differences between samples that the
stores remove: the unresolved-pixel store grew from 92,386 to 174,714 pixels (the stored halves of all 82,328 extra
pixels were equal; only the float32 values differed). Rounding with integer ops to nearest-even brought it to 92,022
with 19,615 / 19,979 pixels unresolved in one path only; rounding toward zero made both GPUs bit-identical to the
two-pass path (`S3_DIAG_EDGE` dumps compared with `edgecmp.py`). So the RGBA16F render-target stores round toward zero
on the L4 and on the M1 Max; the Vulkan specification leaves the mode undefined ("Floating-Point Format Conversions":
"The rounding mode is not defined"). `roundHalf` in `abuffer_sort.slang` now truncates with float-only ops. On a GPU
whose stores round otherwise, `fr`/`cs` would differ from the two-pass path by one half-ulp in intermediates (well
under one 8-bit code); the five-run identity is unaffected.

## Timings

Columns: *transparency* = count pass + A-buffer build and resolve (or the peel passes) + per-step 3D resolve, the GPU time
a step spends on transparency (the variants move work between these phases: `cs` absorbs the 3D resolve, `nc` drops the
count pass); *whole frame* = the frame's GPU time; *A-buffer MiB used* = heads + the nodes actually written (the node
pool is a 2 GiB allocation, not use). `f12`: the whole fixture frame's GPU time, best and mean of 8 repeats, at two node
budgets (128 MiB forces bands for the per-sample A-buffer; slots alone exceed 128 MiB). On Metal, timestamps around
compute passes do not split sub-phases reliably (the `cs` resolve's time lands in "build"), so Metal rankings use the
whole frame.

### L4 (Vulkan), run `l4-b`, deciding

#### w1080s1
| technique | transparency ms mean [min-max] | of which peel phase | whole frame ms mean [min-max] | frames | textures MiB | A-buffer MiB used (heads + nodes) |
|---|---|---|---|---|---|---|
| `peel` | 9.18 [7.62-11.41] | 8.59 | 10.97 [9.39-13.20] | 36 | 633 |  |
| `abuf` | 3.88 [3.70-4.05] | 3.30 | 5.65 [5.46-5.83] | 36 | 380 | 179 |
| `abufpix` | 3.05 [2.82-3.26] | 2.48 | 4.82 [4.59-5.04] | 36 | 380 | 129 |
| `abufpix+ef` | 3.07 [2.86-3.26] | 2.50 | 4.85 [4.62-5.04] | 36 | 380 | 129 |
| `abufpix+rz` | 2.98 [2.76-3.17] | 2.46 | 4.76 [4.52-4.95] | 36 | 380 | 129 |
| `abuf+ef` | 3.88 [3.71-4.05] | 3.31 | 5.66 [5.46-5.84] | 36 | 380 | 179 |
| `abuf+rz` | 3.78 [3.61-3.94] | 3.26 | 5.55 [5.37-5.73] | 36 | 380 | 179 |
| `abufpix+rs` | 2.97 [2.69-3.21] | 2.40 | 4.75 [4.43-4.99] | 36 | 380 | 129 |
| `abufpix+fr` | 3.17 [2.93-3.40] | 2.78 | 4.90 [4.66-5.13] | 36 | 380 | 129 |
| `abufpix+fr+so` | 3.40 [3.11-3.63] | 3.02 | 5.13 [4.83-5.36] | 36 | 380 | 129 |
| `abufpix+cs` | 2.79 [2.62-2.92] | 2.40 | 4.54 [4.35-4.68] | 36 | 380 | 129 |
| `abufpix+cs+nc` | 2.43 [2.27-2.54] | 2.42 | 4.18 [4.00-4.29] | 36 | 380 | 129 |
| `abufpix+cs+nc+sg` | 3.16 [2.89-4.28] | 3.15 | 4.91 [4.63-6.02] | 36 | 380 | 129 |
| `abuf+cs+nc` | 3.44 [3.27-3.61] | 3.43 | 5.19 [5.01-5.37] | 36 | 380 | 179 |
| `abufpix+ef+cs+nc` | 2.46 [2.30-2.57] | 2.45 | 4.21 [4.04-4.33] | 36 | 380 | 129 |
| `abufpix+ps` | 3.52 [3.27-3.75] | 2.95 | 5.30 [5.04-5.53] | 36 | 380 | 332 |
| `abufpix+ps+il` | 4.94 [4.54-5.24] | 4.37 | 6.71 [6.31-7.01] | 36 | 380 | 332 |
| `abufpix+ps+ilu` | 4.76 [4.42-5.01] | 4.18 | 6.53 [6.19-6.79] | 36 | 380 | 332 |
#### w1080s8
| technique | transparency ms mean [min-max] | of which peel phase | whole frame ms mean [min-max] | frames | textures MiB | A-buffer MiB used (heads + nodes) |
|---|---|---|---|---|---|---|
| `peel` | 78.04 [68.84-88.22] | 72.83 | 85.30 [76.10-95.54] | 12 | 633 |  |
| `abuf` | 29.95 [28.66-31.42] | 25.11 | 37.01 [35.61-38.55] | 12 | 380 | 178 |
| `abufpix` | 24.60 [23.22-25.93] | 19.69 | 31.66 [30.20-33.07] | 12 | 380 | 128 |
| `abufpix+ef` | 24.75 [23.29-26.18] | 19.85 | 31.81 [30.28-33.34] | 12 | 380 | 128 |
| `abufpix+rz` | 23.98 [22.39-25.15] | 19.49 | 31.03 [29.33-32.29] | 12 | 380 | 128 |
| `abuf+ef` | 29.95 [28.67-31.57] | 25.11 | 37.01 [35.62-38.71] | 12 | 380 | 178 |
| `abuf+rz` | 29.18 [27.89-30.72] | 24.74 | 36.23 [34.83-37.86] | 12 | 380 | 178 |
| `abufpix+rs` | 24.08 [21.91-25.90] | 19.37 | 31.13 [28.87-32.99] | 12 | 380 | 128 |
| `abufpix+fr` | 25.92 [24.09-27.36] | 22.81 | 32.98 [31.08-34.48] | 12 | 380 | 128 |
| `abufpix+fr+so` | 27.83 [25.83-29.12] | 24.71 | 35.15 [33.08-36.48] | 12 | 380 | 128 |
| `abufpix+cs` | 22.46 [21.29-23.37] | 19.32 | 29.73 [28.51-30.66] | 12 | 380 | 128 |
| `abufpix+cs+nc` | 19.47 [18.32-20.34] | 19.41 | 26.73 [25.52-27.65] | 12 | 380 | 128 |
| `abufpix+cs+nc+sg` | 25.28 [23.86-26.93] | 25.22 | 32.53 [31.11-34.24] | 12 | 380 | 128 |
| `abuf+cs+nc` | 26.38 [25.26-27.81] | 26.32 | 33.63 [32.44-35.10] | 12 | 380 | 178 |
| `abufpix+ef+cs+nc` | 19.69 [18.48-20.56] | 19.63 | 26.92 [25.63-27.84] | 12 | 380 | 128 |
| `abufpix+ps` | 28.60 [26.67-30.41] | 23.70 | 35.67 [33.64-37.51] | 12 | 380 | 330 |
| `abufpix+ps+il` | 40.99 [38.78-43.29] | 36.09 | 48.05 [45.76-50.37] | 12 | 380 | 330 |
| `abufpix+ps+ilu` | 39.44 [37.04-41.95] | 34.55 | 46.51 [44.02-49.06] | 12 | 380 | 330 |
#### w2160s1
| technique | transparency ms mean [min-max] | of which peel phase | whole frame ms mean [min-max] | frames | textures MiB | A-buffer MiB used (heads + nodes) |
|---|---|---|---|---|---|---|
| `peel` | 29.98 [26.19-39.18] | 27.38 | 37.15 [33.35-46.43] | 12 | 2531 |  |
| `abuf` | 16.51 [15.49-17.50] | 13.81 | 23.67 [22.70-24.48] | 12 | 1519 | 704 |
| `abufpix` | 10.66 [9.83-11.98] | 8.14 | 17.82 [17.02-19.18] | 12 | 1519 | 402 |
| `abufpix+ef` | 10.72 [9.83-11.52] | 8.18 | 17.88 [17.03-18.54] | 12 | 1519 | 402 |
| `abufpix+rz` | 10.73 [9.68-11.94] | 8.09 | 17.89 [16.87-19.16] | 12 | 1519 | 402 |
| `abuf+ef` | 16.51 [15.41-18.41] | 13.81 | 23.67 [22.58-25.40] | 12 | 1519 | 704 |
| `abuf+rz` | 16.09 [15.18-17.09] | 13.66 | 23.26 [22.37-24.14] | 12 | 1519 | 704 |
| `abufpix+rs` | 10.00 [9.13-11.09] | 7.42 | 17.16 [16.31-18.29] | 12 | 1519 | 402 |
| `abufpix+fr` | 9.99 [9.24-10.70] | 9.14 | 17.13 [16.42-17.86] | 12 | 1519 | 402 |
| `abufpix+fr+so` | 9.99 [9.40-10.56] | 9.14 | 17.13 [16.58-17.74] | 12 | 1519 | 402 |
| `abufpix+cs` | 8.85 [8.40-9.26] | 8.01 | 16.07 [15.66-16.51] | 12 | 1519 | 402 |
| `abufpix+cs+nc` | 8.02 [7.60-8.40] | 8.01 | 15.24 [14.86-15.64] | 12 | 1519 | 402 |
| `abufpix+cs+nc+sg` | 10.13 [9.45-10.74] | 10.12 | 17.34 [16.71-17.99] | 12 | 1519 | 402 |
| `abuf+cs+nc` | 14.36 [13.70-14.94] | 14.36 | 21.58 [20.91-22.19] | 12 | 1519 | 704 |
| `abufpix+ef+cs+nc` | 8.05 [7.62-8.45] | 8.04 | 15.27 [14.88-15.70] | 12 | 1519 | 402 |
| `abufpix+ps` | 12.93 [11.63-14.18] | 10.25 | 20.09 [18.84-21.36] | 12 | 1519 | 1239 |
| `abufpix+ps+il` | 14.34 [12.82-15.89] | 11.56 | 21.50 [20.02-23.07] | 12 | 1519 | 1239 |
| `abufpix+ps+ilu` | 14.09 [12.87-15.99] | 11.43 | 21.25 [20.07-22.98] | 12 | 1519 | 1239 |
#### f12
| technique | node budget MiB | bands | nodes | best ms | mean ms | build / resolve / resolve3d ms (last run) |
|---|---|---|---|---|---|---|
| `peel` | 128 | 1 | 0 | 13.74 | 13.75 | 0.00 / 0.00 / 0.28 |
| `abuf` | 128 | 8 | 26905600 | 10.19 | 10.20 | 3.17 / 3.03 / 0.24 |
| `abuf` | 2048 | 1 | 26905600 | 12.39 | 12.42 | 5.52 / 2.88 / 0.25 |
| `abufpix` | 128 | 2 | 6735280 | 6.65 | 6.66 | 1.13 / 1.57 / 0.25 |
| `abufpix` | 2048 | 1 | 6735280 | 6.79 | 6.80 | 1.32 / 1.52 / 0.25 |
| `abufpix+ef` | 128 | 2 | 6735280 | 6.65 | 6.66 | 1.14 / 1.57 / 0.25 |
| `abufpix+ef` | 2048 | 1 | 6735280 | 6.78 | 6.80 | 1.33 / 1.52 / 0.25 |
| `abufpix+rz` | 128 | 2 | 6735280 | 6.60 | 6.62 | 1.18 / 1.57 / 0.25 |
| `abufpix+rz` | 2048 | 1 | 6735280 | 6.62 | 6.64 | 1.24 / 1.51 / 0.25 |
| `abuf+ef` | 128 | 8 | 26905600 | 10.16 | 10.17 | 3.15 / 3.03 / 0.25 |
| `abuf+ef` | 2048 | 1 | 26905600 | 12.38 | 12.40 | 5.51 / 2.89 / 0.25 |
| `abuf+rz` | 128 | 8 | 26905600 | 10.02 | 10.04 | 3.11 / 3.01 / 0.24 |
| `abuf+rz` | 2048 | 1 | 26905600 | 12.00 | 12.05 | 5.25 / 2.87 / 0.25 |
| `abufpix+rs` | 128 | 2 | 6735280 | 6.78 | 6.80 | 1.10 / 1.75 / 0.25 |
| `abufpix+rs` | 2048 | 1 | 6735280 | 6.96 | 6.98 | 1.33 / 1.71 / 0.25 |
| `abufpix+fr` | 128 | 2 | 6735280 | 6.91 | 6.92 | 1.10 / 2.12 / 0.01 |
| `abufpix+fr` | 2048 | 1 | 6735280 | 7.06 | 7.07 | 1.33 / 2.05 / 0.01 |
| `abufpix+fr+so` | 128 | 2 | 6735280 | 6.53 | 6.55 | 1.11 / 1.73 / 0.01 |
| `abufpix+fr+so` | 2048 | 1 | 6735280 | 6.65 | 6.66 | 1.32 / 1.64 / 0.01 |
| `abufpix+cs` | 128 | 2 | 6735280 | 6.58 | 6.59 | 1.12 / 1.74 / 0.01 |
| `abufpix+cs` | 2048 | 1 | 6735280 | 6.72 | 6.74 | 1.32 / 1.70 / 0.01 |
| `abufpix+cs+nc` | 128 | 2 | 6735280 | 6.22 | 6.23 | 1.12 / 1.74 / 0.01 |
| `abufpix+cs+nc` | 2048 | 1 | 6735280 | 6.39 | 6.40 | 1.32 / 1.70 / 0.01 |
| `abufpix+cs+nc+sg` | 128 | 2 | 6735280 | 7.42 | 7.43 | 1.08 / 2.96 / 0.01 |
| `abufpix+cs+nc+sg` | 2048 | 1 | 6735280 | 7.62 | 7.63 | 1.34 / 2.93 / 0.01 |
| `abuf+cs+nc` | 128 | 8 | 26905600 | 9.85 | 9.87 | 3.09 / 3.35 / 0.01 |
| `abuf+cs+nc` | 2048 | 1 | 26905600 | 12.24 | 12.25 | 5.55 / 3.29 / 0.01 |
| `abufpix+ef+cs+nc` | 128 | 2 | 6735280 | 6.25 | 6.26 | 1.14 / 1.74 / 0.01 |
| `abufpix+ef+cs+nc` | 2048 | 1 | 6735280 | 6.39 | 6.40 | 1.33 / 1.70 / 0.01 |
| `abufpix+ps` | 2048 | 1 | 2293921 | 8.96 | 8.98 | 3.16 / 1.84 / 0.25 |
| `abufpix+ps+il` | 2048 | 1 | 2293921 | 9.48 | 9.50 | 3.71 / 1.83 / 0.25 |
| `abufpix+ps+ilu` | 2048 | 1 | 2293921 | 9.50 | 9.52 | 3.71 / 1.84 / 0.25 |

### M2 Pro (Metal 4), deciding for Metal

Two sessions. `m2`: every technique, built before the rounding fix (the fused resolves then rounded with
`f32tof16`, which on Metal left 91,975 unresolved pixels against 92,269; their arithmetic differs from today's by a few
ALU ops per value). `m2b`: the fused resolves at this branch head, with `abufpix+g` as the in-session reference.

#### Session `m2`

##### w1080s1
| technique | transparency ms mean [min-max] | of which peel phase | whole frame ms mean [min-max] | frames | textures MiB | A-buffer MiB used (heads + nodes) |
|---|---|---|---|---|---|---|
| `peel` | 85.31 [68.70-112.18] | 82.70 | 87.29 [70.69-114.13] | 36 | 633 |  |
| `abuf` | 13.64 [12.67-15.04] | 10.99 | 15.50 [14.43-16.86] | 36 | 380 | 179 |
| `abufpix` | 40.51 [31.17-58.42] | 37.81 | 42.40 [32.92-60.30] | 36 | 380 | 244 |
| `abufpix+g` | 14.94 [13.90-15.78] | 12.28 | 16.79 [15.63-18.00] | 36 | 380 | 129 |
| `abufpix+ef+g` | 17.86 [16.18-25.55] | 15.13 | 19.76 [18.10-27.47] | 36 | 380 | 129 |
| `abufpix+rz+g` | 15.61 [14.43-16.90] | 14.14 | 17.43 [16.28-18.79] | 36 | 380 | 129 |
| `abufpix+rs+g` | 14.60 [12.97-16.20] | 11.96 | 16.39 [14.73-18.08] | 36 | 380 | 129 |
| `abufpix+fr+g+so` | 14.80 [13.68-16.65] | 12.64 | 16.57 [15.48-18.54] | 36 | 380 | 129 |
| `abufpix+cs+nc+g` | 12.51 [11.77-13.47] | 12.39 | 14.58 [13.87-15.44] | 36 | 380 | 129 |
| `abufpix+cs+nc+sg+g` | 22.44 [20.87-24.09] | 22.33 | 24.61 [23.07-26.12] | 36 | 380 | 129 |
| `abuf+cs+nc` | 13.03 [12.19-14.38] | 12.92 | 15.11 [14.32-16.57] | 36 | 380 | 179 |
| `abufpix+ps` | 15.81 [14.63-17.23] | 13.14 | 17.54 [16.36-18.95] | 36 | 380 | 332 |
##### w1080s8
| technique | transparency ms mean [min-max] | of which peel phase | whole frame ms mean [min-max] | frames | textures MiB | A-buffer MiB used (heads + nodes) |
|---|---|---|---|---|---|---|
| `peel` | 636.12 [553.95-727.42] | 615.57 | 647.62 [565.38-739.18] | 12 | 633 |  |
| `abuf` | 108.71 [103.24-116.61] | 87.57 | 119.64 [114.07-127.70] | 12 | 380 | 178 |
| `abufpix` | 319.41 [255.00-402.74] | 298.45 | 330.26 [265.66-413.29] | 12 | 380 | 242 |
| `abufpix+g` | 118.59 [112.62-124.07] | 97.59 | 129.44 [123.47-135.36] | 12 | 380 | 128 |
| `abufpix+ef+g` | 138.60 [131.29-145.57] | 117.55 | 149.34 [142.12-156.29] | 12 | 380 | 128 |
| `abufpix+rz+g` | 124.48 [116.60-131.27] | 113.10 | 135.32 [127.37-142.27] | 12 | 380 | 128 |
| `abufpix+rs+g` | 119.33 [106.11-144.68] | 98.20 | 130.09 [116.54-155.61] | 12 | 380 | 128 |
| `abufpix+fr+g+so` | 118.43 [111.64-122.67] | 101.19 | 129.23 [122.23-133.33] | 12 | 380 | 128 |
| `abufpix+cs+nc+g` | 100.42 [97.00-105.11] | 99.57 | 113.52 [110.11-118.17] | 12 | 380 | 128 |
| `abufpix+cs+nc+sg+g` | 179.02 [169.81-186.75] | 178.16 | 192.20 [182.77-200.43] | 12 | 380 | 128 |
| `abuf+cs+nc` | 104.37 [99.52-109.19] | 103.50 | 117.54 [112.38-122.48] | 12 | 380 | 178 |
| `abufpix+ps` | 126.46 [117.79-133.12] | 105.30 | 137.34 [128.75-144.18] | 12 | 380 | 330 |
##### w2160s1
| technique | transparency ms mean [min-max] | of which peel phase | whole frame ms mean [min-max] | frames | textures MiB | A-buffer MiB used (heads + nodes) |
|---|---|---|---|---|---|---|
| `peel` | 212.21 [180.36-289.00] | 206.45 | 219.25 [187.40-296.09] | 12 | 2531 |  |
| `abuf` | 46.41 [42.86-48.68] | 40.61 | 53.36 [49.74-55.56] | 12 | 1519 | 704 |
| `abufpix` | 183.05 [139.84-232.95] | 177.10 | 190.37 [147.27-239.97] | 12 | 1519 | 955 |
| `abufpix+g` | 37.73 [34.97-40.08] | 31.87 | 44.88 [41.99-47.06] | 12 | 1519 | 402 |
| `abufpix+ef+g` | 41.78 [38.68-44.29] | 35.90 | 48.84 [45.76-51.28] | 12 | 1519 | 402 |
| `abufpix+rz+g` | 38.14 [35.11-40.63] | 34.39 | 45.28 [42.25-47.77] | 12 | 1519 | 402 |
| `abufpix+rs+g` | 36.04 [31.82-41.10] | 30.20 | 43.03 [38.70-48.16] | 12 | 1519 | 402 |
| `abufpix+fr+g+so` | 33.49 [31.49-35.28] | 29.41 | 40.74 [38.51-42.68] | 12 | 1519 | 402 |
| `abufpix+cs+nc+g` | 34.05 [32.40-35.48] | 33.93 | 42.33 [40.91-43.74] | 12 | 1519 | 402 |
| `abufpix+cs+nc+sg+g` | 65.98 [61.26-70.24] | 65.86 | 74.36 [69.53-78.34] | 12 | 1519 | 402 |
| `abuf+cs+nc` | 49.44 [46.09-51.72] | 49.32 | 57.69 [54.47-59.81] | 12 | 1519 | 704 |
| `abufpix+ps` | 45.74 [36.24-53.27] | 37.87 | 53.36 [43.26-61.24] | 12 | 1519 | 1239 |
##### f12
| technique | node budget MiB | bands | nodes | best ms | mean ms | build / resolve / resolve3d ms (last run) |
|---|---|---|---|---|---|---|
| `peel` | 128 | 1 | 0 | 66.46 | 66.82 | 0.00 / 0.00 / 0.41 |
| `abuf` | 128 | 8 | 26905600 | 40.89 | 41.26 | 25.47 / 11.97 / 0.49 |
| `abuf` | 2048 | 1 | 26905600 | 38.79 | 39.54 | 25.04 / 10.70 / 0.45 |
| `abufpix` | 128 | 16 | 26905600 | 292.19 | 299.95 | 25.02 / 283.05 / 0.51 |
| `abufpix` | 2048 | 1 | 26905600 | 309.21 | 313.39 | 24.28 / 289.11 / 0.52 |
| `abufpix+g` | 128 | 2 | 6735280 | 18.73 | 18.90 | 6.20 / 9.06 / 0.50 |
| `abufpix+g` | 2048 | 1 | 6735280 | 18.47 | 19.56 | 6.17 / 8.72 / 0.50 |
| `abufpix+ef+g` | 128 | 2 | 6735280 | 20.17 | 20.31 | 7.67 / 9.05 / 0.44 |
| `abufpix+ef+g` | 2048 | 1 | 6735280 | 19.75 | 20.84 | 7.64 / 8.60 / 0.49 |
| `abufpix+rz+g` | 128 | 2 | 6735280 | 19.58 | 19.70 | 7.78 / 9.06 / 0.53 |
| `abufpix+rz+g` | 2048 | 1 | 6735280 | 19.20 | 19.46 | 7.77 / 8.65 / 0.49 |
| `abufpix+rs+g` | 128 | 2 | 6735280 | 29.32 | 29.84 | 6.23 / 19.73 / 0.46 |
| `abufpix+rs+g` | 2048 | 1 | 6735280 | 28.75 | 29.01 | 6.18 / 18.95 / 0.51 |
| `abufpix+fr+g+so` | 128 | 2 | 6735280 | 14.51 | 14.71 | 6.20 / 5.16 / 0.07 |
| `abufpix+fr+g+so` | 2048 | 1 | 6735280 | 14.13 | 16.25 | 6.28 / 4.82 / 0.01 |
| `abufpix+cs+nc+g` | 128 | 2 | 6735280 | 15.59 | 15.75 | 6.21 / 6.96 / 0.13 |
| `abufpix+cs+nc+g` | 2048 | 1 | 6735280 | 15.62 | 16.12 | 6.17 / 7.10 / 0.13 |
| `abufpix+cs+nc+sg+g` | 128 | 2 | 6735280 | 29.64 | 29.83 | 6.24 / 20.89 / 0.12 |
| `abufpix+cs+nc+sg+g` | 2048 | 1 | 6735280 | 29.45 | 29.73 | 6.19 / 20.86 / 0.12 |
| `abuf+cs+nc` | 128 | 8 | 26905600 | 39.83 | 40.14 | 25.49 / 11.65 / 0.18 |
| `abuf+cs+nc` | 2048 | 1 | 26905600 | 39.08 | 40.13 | 25.05 / 11.33 / 0.08 |
| `abufpix+ps` | 2048 | 1 | 2293921 | 16.50 | 16.65 | 3.80 / 9.27 / 0.42 |

#### Session `m2b` (branch head)

##### w1080s1
| technique | transparency ms mean [min-max] | of which peel phase | whole frame ms mean [min-max] | frames | textures MiB | A-buffer MiB used (heads + nodes) |
|---|---|---|---|---|---|---|
| `abufpix+g` | 14.89 [13.90-16.46] | 12.25 | 16.69 [15.62-18.23] | 36 | 380 | 129 |
| `abufpix+fr+g` | 14.34 [13.18-15.56] | 12.17 | 16.13 [14.95-17.40] | 36 | 380 | 129 |
| `abufpix+fr+g+so` | 14.95 [13.69-16.57] | 12.79 | 16.74 [15.44-18.53] | 36 | 380 | 129 |
| `abufpix+cs+nc+g` | 12.85 [12.19-14.22] | 12.74 | 14.93 [14.13-16.28] | 36 | 380 | 129 |
| `abuf+cs+nc` | 13.41 [12.42-14.68] | 13.30 | 15.53 [14.51-16.83] | 36 | 380 | 179 |
##### w1080s8
| technique | transparency ms mean [min-max] | of which peel phase | whole frame ms mean [min-max] | frames | textures MiB | A-buffer MiB used (heads + nodes) |
|---|---|---|---|---|---|---|
| `abufpix+g` | 119.89 [112.78-124.63] | 98.67 | 130.83 [123.65-135.47] | 12 | 380 | 128 |
| `abufpix+fr+g` | 113.77 [106.74-121.25] | 96.58 | 124.68 [117.79-131.97] | 12 | 380 | 128 |
| `abufpix+fr+g+so` | 119.36 [111.48-127.22] | 102.23 | 130.19 [122.16-138.15] | 12 | 380 | 128 |
| `abufpix+cs+nc+g` | 103.46 [99.48-108.35] | 102.49 | 116.81 [112.56-121.85] | 12 | 380 | 128 |
| `abuf+cs+nc` | 107.26 [101.48-113.71] | 106.39 | 120.36 [114.54-126.84] | 12 | 380 | 178 |
##### w2160s1
| technique | transparency ms mean [min-max] | of which peel phase | whole frame ms mean [min-max] | frames | textures MiB | A-buffer MiB used (heads + nodes) |
|---|---|---|---|---|---|---|
| `abufpix+g` | 37.60 [34.86-40.03] | 31.83 | 44.50 [41.78-46.95] | 12 | 1519 | 402 |
| `abufpix+fr+g` | 34.52 [31.98-36.97] | 30.49 | 41.38 [38.77-43.84] | 12 | 1519 | 402 |
| `abufpix+fr+g+so` | 33.84 [31.89-35.71] | 29.80 | 40.65 [38.66-42.60] | 12 | 1519 | 402 |
| `abufpix+cs+nc+g` | 35.14 [33.34-36.68] | 35.03 | 43.23 [41.28-44.83] | 12 | 1519 | 402 |
| `abuf+cs+nc` | 49.81 [46.51-51.84] | 49.73 | 57.92 [54.61-60.14] | 12 | 1519 | 704 |
##### f12
| technique | node budget MiB | bands | nodes | best ms | mean ms | build / resolve / resolve3d ms (last run) |
|---|---|---|---|---|---|---|
| `abufpix+g` | 128 | 2 | 6735280 | 18.52 | 18.62 | 6.20 / 8.98 / 0.45 |
| `abufpix+g` | 2048 | 1 | 6735280 | 18.22 | 18.35 | 6.18 / 8.81 / 0.47 |
| `abufpix+fr+g` | 128 | 2 | 6735280 | 17.97 | 18.19 | 6.21 / 8.70 / 0.08 |
| `abufpix+fr+g` | 2048 | 1 | 6735280 | 17.60 | 17.76 | 6.18 / 8.38 / 0.10 |
| `abufpix+fr+g+so` | 128 | 2 | 6735280 | 14.40 | 14.56 | 6.22 / 5.18 / 0.07 |
| `abufpix+fr+g+so` | 2048 | 1 | 6735280 | 14.11 | 14.31 | 6.27 / 4.87 / 0.07 |
| `abufpix+cs+nc+g` | 128 | 2 | 6735280 | 15.93 | 16.24 | 6.21 / 7.35 / 0.08 |
| `abufpix+cs+nc+g` | 2048 | 1 | 6735280 | 15.80 | 16.01 | 6.17 / 7.30 / 0.08 |
| `abuf+cs+nc` | 128 | 8 | 26905600 | 39.65 | 40.19 | 25.39 / 12.23 / 0.15 |
| `abuf+cs+nc` | 2048 | 1 | 26905600 | 39.02 | 39.13 | 25.03 / 11.33 / 0.13 |

### M1 Max (Metal 4), provisional

The shared MacBook, other sessions active: spreads of 30-60% at 1080p. Built before the rounding fix. The gate and the
fused resolves win here as on the M2 Pro (`cs+nc+g` 90.8 ms at 8 steps against `abufpix+g` 102.4), but the slots
technique `ps` leads at 4K (35.4 ms) and on `f12` (12.3 best), which it does not on the M2 Pro (53.4 ms, 16.5): the
Apple7 and Apple8 GPUs differ here, and the M1 Max is the noisier machine.

#### w1080s1
| technique | transparency ms mean [min-max] | of which peel phase | whole frame ms mean [min-max] | frames | textures MiB | A-buffer MiB used (heads + nodes) |
|---|---|---|---|---|---|---|
| `peel` | 49.35 [40.60-65.18] | 47.73 | 50.57 [41.86-66.47] | 36 | 633 |  |
| `abuf` | 16.38 [14.10-25.08] | 14.24 | 17.56 [15.12-26.58] | 36 | 380 | 179 |
| `abufpix` | 41.86 [30.93-58.66] | 40.13 | 42.99 [31.96-59.71] | 36 | 380 | 244 |
| `abufpix+g` | 15.38 [12.08-20.39] | 13.08 | 16.63 [13.12-21.80] | 36 | 380 | 129 |
| `abufpix+ef+g` | 14.88 [11.74-21.66] | 12.83 | 16.03 [12.79-23.20] | 36 | 380 | 129 |
| `abufpix+rz+g` | 13.99 [11.29-18.41] | 12.82 | 15.16 [12.41-19.92] | 36 | 380 | 129 |
| `abufpix+rs+g` | 15.21 [10.82-20.86] | 13.18 | 16.41 [12.12-22.28] | 36 | 380 | 129 |
| `abufpix+fr+g+so` | 14.97 [12.70-19.40] | 13.28 | 16.33 [13.88-21.62] | 36 | 380 | 129 |
| `abufpix+cs+nc+g` | 14.87 [11.23-19.67] | 14.77 | 16.32 [12.46-21.21] | 36 | 380 | 129 |
| `abufpix+cs+nc+sg+g` | 16.14 [14.39-19.28] | 16.05 | 17.40 [15.54-20.82] | 36 | 380 | 129 |
| `abuf+cs+nc` | 14.78 [12.88-19.53] | 14.67 | 16.09 [14.12-20.95] | 36 | 380 | 179 |
| `abufpix+ps` | 15.75 [12.11-19.53] | 13.36 | 17.00 [13.15-20.96] | 36 | 380 | 332 |
#### w1080s8
| technique | transparency ms mean [min-max] | of which peel phase | whole frame ms mean [min-max] | frames | textures MiB | A-buffer MiB used (heads + nodes) |
|---|---|---|---|---|---|---|
| `peel` | 532.43 [339.92-732.34] | 515.20 | 540.68 [346.91-741.99] | 12 | 633 |  |
| `abuf` | 116.00 [108.62-126.29] | 102.61 | 121.88 [114.20-132.23] | 12 | 380 | 178 |
| `abufpix` | 382.52 [279.31-515.33] | 365.80 | 390.11 [288.96-525.03] | 12 | 380 | 242 |
| `abufpix+g` | 96.43 [89.07-103.52] | 82.91 | 102.38 [94.90-109.80] | 12 | 380 | 128 |
| `abufpix+ef+g` | 96.34 [89.91-102.75] | 82.93 | 102.27 [95.55-108.68] | 12 | 380 | 128 |
| `abufpix+rz+g` | 90.88 [83.96-96.69] | 82.59 | 96.84 [89.96-102.62] | 12 | 380 | 128 |
| `abufpix+rs+g` | 112.20 [87.74-162.11] | 98.76 | 118.03 [93.67-167.93] | 12 | 380 | 128 |
| `abufpix+fr+g+so` | 107.21 [97.18-116.56] | 96.18 | 113.34 [103.07-123.33] | 12 | 380 | 128 |
| `abufpix+cs+nc+g` | 82.81 [77.85-87.75] | 82.06 | 90.82 [85.77-95.75] | 12 | 380 | 128 |
| `abufpix+cs+nc+sg+g` | 122.45 [114.59-130.18] | 121.77 | 130.44 [122.43-138.50] | 12 | 380 | 128 |
| `abuf+cs+nc` | 110.88 [104.35-117.76] | 110.27 | 118.85 [112.32-125.78] | 12 | 380 | 178 |
| `abufpix+ps` | 83.72 [76.09-92.49] | 69.93 | 90.00 [82.30-100.03] | 12 | 380 | 330 |
#### w2160s1
| technique | transparency ms mean [min-max] | of which peel phase | whole frame ms mean [min-max] | frames | textures MiB | A-buffer MiB used (heads + nodes) |
|---|---|---|---|---|---|---|
| `peel` | 125.37 [102.44-169.88] | 120.12 | 130.07 [106.19-175.12] | 12 | 2531 |  |
| `abuf` | 58.03 [49.66-63.88] | 52.15 | 62.76 [54.78-68.13] | 12 | 1519 | 704 |
| `abufpix` | 170.81 [126.56-213.58] | 164.35 | 175.72 [132.07-218.75] | 12 | 1519 | 955 |
| `abufpix+g` | 38.23 [32.97-46.66] | 33.09 | 42.56 [37.27-51.02] | 12 | 1519 | 402 |
| `abufpix+ef+g` | 38.44 [33.14-43.91] | 33.34 | 42.81 [37.42-49.22] | 12 | 1519 | 402 |
| `abufpix+rz+g` | 38.28 [31.25-42.66] | 35.05 | 42.94 [36.45-47.88] | 12 | 1519 | 402 |
| `abufpix+rs+g` | 38.53 [32.13-48.04] | 32.40 | 43.38 [37.18-53.13] | 12 | 1519 | 402 |
| `abufpix+fr+g+so` | 35.77 [31.88-38.91] | 30.93 | 40.80 [36.10-43.86] | 12 | 1519 | 402 |
| `abufpix+cs+nc+g` | 35.46 [30.33-41.92] | 35.34 | 41.02 [35.25-47.77] | 12 | 1519 | 402 |
| `abufpix+cs+nc+sg+g` | 51.66 [45.02-58.74] | 51.57 | 57.05 [50.25-63.90] | 12 | 1519 | 402 |
| `abuf+cs+nc` | 59.94 [49.40-69.30] | 59.86 | 65.77 [54.25-75.36] | 12 | 1519 | 704 |
| `abufpix+ps` | 30.11 [26.04-40.75] | 23.86 | 35.38 [30.89-49.36] | 12 | 1519 | 1239 |
#### f12
| technique | node budget MiB | bands | nodes | best ms | mean ms | build / resolve / resolve3d ms (last run) |
|---|---|---|---|---|---|---|
| `peel` | 128 | 1 | 0 | 37.90 | 41.68 | 0.00 / 0.00 / 0.31 |
| `abuf` | 128 | 8 | 26905600 | 53.34 | 56.71 | 43.16 / 8.15 / 0.41 |
| `abuf` | 2048 | 1 | 26905600 | 52.58 | 54.45 | 45.16 / 5.89 / 0.30 |
| `abufpix` | 128 | 16 | 26905600 | 190.86 | 196.08 | 42.00 / 150.42 / 0.55 |
| `abufpix` | 2048 | 1 | 26905600 | 169.40 | 174.62 | 42.42 / 124.57 / 0.36 |
| `abufpix+g` | 128 | 2 | 6735280 | 18.50 | 19.43 | 12.31 / 6.78 / 0.31 |
| `abufpix+g` | 2048 | 1 | 6735280 | 18.26 | 19.40 | 10.58 / 5.55 / 0.31 |
| `abufpix+ef+g` | 128 | 2 | 6735280 | 18.30 | 19.45 | 10.34 / 5.82 / 0.33 |
| `abufpix+ef+g` | 2048 | 1 | 6735280 | 18.19 | 19.86 | 10.62 / 5.54 / 0.37 |
| `abufpix+rz+g` | 128 | 2 | 6735280 | 17.84 | 19.43 | 10.29 / 5.92 / 0.30 |
| `abufpix+rz+g` | 2048 | 1 | 6735280 | 17.40 | 18.51 | 10.58 / 5.52 / 0.33 |
| `abufpix+rs+g` | 128 | 2 | 6735280 | 27.29 | 28.09 | 10.45 / 15.08 / 0.29 |
| `abufpix+rs+g` | 2048 | 1 | 6735280 | 26.30 | 27.07 | 10.64 / 13.58 / 0.29 |
| `abufpix+fr+g+so` | 128 | 2 | 6735280 | 16.52 | 17.74 | 10.57 / 4.31 / 0.14 |
| `abufpix+fr+g+so` | 2048 | 1 | 6735280 | 16.32 | 17.80 | 10.59 / 3.83 / 0.04 |
| `abufpix+cs+nc+g` | 128 | 2 | 6735280 | 15.64 | 16.98 | 15.12 / 0.05 / 0.06 |
| `abufpix+cs+nc+g` | 2048 | 1 | 6735280 | 15.42 | 15.84 | 14.00 / 0.02 / 0.06 |
| `abufpix+cs+nc+sg+g` | 128 | 2 | 6735280 | 23.45 | 24.06 | 22.02 / 0.05 / 0.06 |
| `abufpix+cs+nc+sg+g` | 2048 | 1 | 6735280 | 23.22 | 23.92 | 21.79 / 0.01 / 0.16 |
| `abuf+cs+nc` | 128 | 8 | 26905600 | 52.82 | 53.11 | 51.01 / 0.26 / 0.17 |
| `abuf+cs+nc` | 2048 | 1 | 26905600 | 54.01 | 54.96 | 44.45 / 8.17 / 0.06 |
| `abufpix+ps` | 2048 | 1 | 2293921 | 12.28 | 14.99 | 4.39 / 9.47 / 0.35 |

## Where the time goes (L4, `abufpix`, W-3d 1080p, one step)

Phases: frame 4.77 ms; A-buffer 2.47 (build 1.06, resolve 1.40); 3D resolve 0.18; count pass 0.37 (quick 24-frame
runs). These set what each variant could win:

- **Resolve 1.40 ms** (`f12` 1.50): without the sort 1.14 / 1.23; the walk and sort without the composite 1.39 / 1.43;
  an empty full-screen sample-rate shader 0.16 / 0.16 (experiments with `S3_PROF_RESOLVE_REPEAT` and stripped shader
  copies, since deleted; an earlier "no sort" run that suggested ~1.0 ms was invalid, see below). So the sort is
  ~0.26 ms and the resolve is memory-bound on list walks. nsys GPU metrics during repeated resolves (`--gpu-metrics-set=ad10x-gfxt`): SM issue
  active 16%, L2 throughput 72%, VRAM bandwidth 32%, L1 hit 69%, 39 pixel warps per SM (register-limited: 37 registers
  + 256 B local), 42% of warp slots unallocated. Pipeline statistics (`S3_VK_PIPESTATS=1`): `fsAResolvePixel` 37
  registers + 256 B local; fused `fsAFusedPixel` 72 + 400 B; `fsAFusedPixelOnce` 80 + 1152 B (why `so` loses on the L4).
- **Lists** (`S3_DIAG_LISTS=1`, W-3d f60): 70% of pixels empty, per-pixel lists up to 21+ nodes, at most 12 nodes covering
  any sample, 85.7% of nodes with partial coverage, 0.39% of pixels whose order at some sample differs from the order at
  the pixel centre. `f12`: lists of 12, full coverage, consistent order.
- **Build 1.06 ms**: shading ~0.07, stores ~0.27, atomics ~0.5. Wave-aggregated allocation (one counter atomic per
  subgroup) gave nothing: the counter is not the bottleneck.
- Sample-rate invocations of one pixel never share a subgroup (probe on the L4 and the M1 Max: 1 same-pixel lane per
  subgroup for all 2,073,600 pixels), so a sample-rate fragment pass cannot share a pixel's list walk across its
  samples. That is why `cs` wins: in compute the 4 samples of a pixel are 4 adjacent lanes, the walk is shared through the
  cache, the result is combined by shuffles, and the 3D resolve, its 4x targets and the count pass disappear.

`cs` without `nc` (4.54) still pays the count pass; with `nc` (4.18) the depth complexity comes from the resolve's atomic
max. Banding the resolve (2/4/8/16 bands) and vector loads (`v`, the same binary on the L4) changed nothing.

## Not built: 64-bit-atomic insertion

A K-buffer that inserts `(depth << 32 | id)` keys by 64-bit atomic min (`shaderBufferInt64Atomics` is present on the L4;
on Metal the backend reports no 64-bit atomics and I did not explore them) saves the resolve's sort, which costs ~0.26 ms on W-3d. It costs up to K atomics per fragment where the
A-buffer pays 2 (counter + head exchange, together ~0.5 ms for 3.87 M nodes), so at W-3d's list lengths (up to 21) its
insertion alone exceeds what it saves; the 64-bit key holds no room for colour, so nodes still live elsewhere; and a fixed
K is not exact beyond K without the overflow path `ps` already has. A multi-pass variant pays at least one geometry pass
over the translucent set per K layers (~0.3 ms each on the L4), more than the whole A-buffer for 12 layers. Argued, not
measured.

## Apple: per-sample re-execution and the gate

On the M1 Max and the M2 Pro, a fragment function under 4x MSAA that performs a device-memory atomic runs the code from
that atomic onward once per covered sample; every copy sees the full `[[sample_mask]]` and the pixel-centre position.
The first-round per-pixel build therefore wrote each node four times (`f12`: 26,905,600 nodes instead of 6,735,280;
the resolve then walks 4x lists, hence ungated `abufpix` at 42 ms vs 17 ms). Isolated with a standalone repro
(`rate.mm`, a matrix of 30 variants: colour on/off, depth state, early tests, sample mask, position, interpolation
modes, `sample_id`, fast math, non-atomic read-modify-writes): only atomics trigger it, and non-atomic RMWs run once.
The fix, `+g`: take `[[sample_id]]` and return before the first atomic unless `sample_id == firstbitlow(coverage)`. It
is Metal-only: on Vulkan an input `SampleId` makes the whole shader sample-rate (Vulkan spec, `SampleId` built-in), so
the same code would quadruple the work there (Vulkan specification, Sample Shading: an input decorated `SampleId`
enables sample shading with `minSampleShading` 1.0). The MSL specification allows partial per-sample execution ("The
implementation may decide to only execute the code that depends on the per-sample values to execute per-sample",
Metal Shading Language Specification 4.1, section 5.5); the archived Metal Programming Guide says a fragment function
may be "executed between 1 and N times, where N is the number of samples covered", and gpuweb issue #4696 reports the
same behaviour (both found by the probe subagent; I did not re-read them for this note). The trigger by atomics is
measured, not documented. Repro: `~/.local/share/palladion-s3/gen-transp/apple-rate/` on the Mac and
`~/s3-gen-transp/apple-rate/` on the mini (`variants.sh` prints atomics per pixel per variant).

## What failed and why

- Interlock (`ps+il`, `ps+ilu`): +1.4 ms build at 1080p on the L4 (`ps` build 1.44, with interlock 2.86 / 2.67);
  unordered saves only 0.2 ms, so the cost is the critical section, not its ordering. Slang can only express an ordered pixel interlock (and a
  ROV type wraps the whole SPIR-V entry point); sample and unordered interlock come from the patch step.
- Subgroup rank sort (`cs+sg`): group-shared node and order arrays plus barriers cost more than the per-lane insertion
  sort (resolve 2.05 vs 1.33 ms; `f12` 2.95 vs 1.74).
- `so` on the L4: 80 registers + 1152 B local per invocation; occupancy loss outweighs the shared walk (it wins on
  Apple at 4K and on `f12`).
- `rs`: lists longer than 8 fall back to repeated selection, so `f12` is worse (resolve 1.75 vs 1.52).
- `ps`: four slots per pixel cost 2.6x the A-buffer memory (332 vs 129 MiB at 1080p) and a slower resolve.
- An early "no sort" experiment was invalid: the experimental file included `abuffer.slang` first, so Slang placed the
  resolve's parameter block in descriptor set 2, which was never bound (Slang numbers `ParameterBlock` sets in
  declaration order across includes). Redone in a separate file.
- `cs` first ran with Vulkan validation errors (`VK_IMAGE_LAYOUT_GENERAL` expected): storage textures first touched
  through a binding stayed in `UNDEFINED`. Fixed in `createTexture` (storage textures enter `GENERAL` at creation); the
  `l4-a` run's `cs` numbers are void for that and for the rounding issue above.
- `peel+rz`: not a like-for-like reference (above).
- Metal sub-phase timestamps around compute passes: unusable; whole frame used instead.

## Capability facts

| fact | where it holds | source |
|---|---|---|
| `VK_EXT_fragment_shader_interlock` with pixel, sample and shading-rate interlock | L4, RTX PRO 6000 | `~/.local/share/palladion-l4/vk.txt` lines 949, 1581-1583; `~/.local/share/palladion-pro6000/vk.txt` lines 1018, 1710-1711 |
| `VK_EXT_post_depth_coverage` | L4, RTX PRO 6000 | vk.txt line 981; pro6000 line 1052 |
| subgroup size 32, min = max = 32; `subgroupSizeControl`, `computeFullSubgroups` | L4 (pro6000 also 32/32) | vk.txt lines 686, 794-795, 1911-1912 |
| `shaderBufferInt64Atomics` | L4, RTX PRO 6000 | vk.txt line 1859; pro6000 line 2046 |
| RGBA16F colour-attachment stores round toward zero | L4, M1 Max (M2 Pro by the same hashes) | measured: bit identity of `fr`/`cs` with the two-pass path only under truncation; Vulkan spec 3.9.2 leaves it undefined |
| `f32tof16`/`f16tof32` round trip (OpFConvert) does not round in the shader | L4 driver 580.196.07 | measured (edge-store dump, above) |
| `SV_Position.z` in a sample-rate fragment shader is not the depth the test compares | L4 | measured (`peel+rz` vs `abufpix+rz`, 267 pixels) |
| sample-rate invocations of one pixel never share a subgroup | L4, M1 Max | measured (probe, 2,073,600 of 2,073,600 pixels) |
| device atomics in an MSAA fragment function run once per covered sample | M1 Max, M2 Pro | measured (`rate.mm`); MSL spec 4.1 section 5.5 permits partial per-sample execution |
| `[[sample_mask, post_depth_coverage]]` needs `[[early_fragment_tests]]`; macOS Metal 2.3+ | Apple | MSL spec 4.1, Table 5.5; compiled and passed fixtures on M1 Max and M2 Pro |
| raster order groups | Apple | `MTLDevice.rasterOrderGroupsSupported` (Metal.framework headers), reported as `caps.interlockPixel`; used by `apple-tile`, not here |
| Slang 2026.17 cannot express post-depth coverage, sample interlock, unordered interlock; `beginInvocationInterlock()` only on SPIR-V; `[earlydepthstencil]` -> `[[early_fragment_tests]]` | toolchain | compile attempts with slangc 2026.17 |

## The RHI seam

What production needs for these techniques to exist (all small; each is implemented here):

1. `DepthState` depth bias (constant, slope, clamp), for the conservative early test (`ef`).
2. `BindingType::StorageTexture` (write, declared format) and texture storage usage; on Vulkan storage textures rest in
   `GENERAL` and enter it at creation. Needed by the winner (`cs`). For `rhi-caps`' derived barriers this is one more
   resource state: storage-written by a compute pass, then sampled or copied.
3. Compute passes binding the same multisampled textures and storage buffers as render passes (exists).
4. Capability bits: `postDepthCoverage`, `interlockPixel`, `interlockSample`, `subgroupFragment`, `int64Atomics`, with the
   Vulkan device enabling `VK_EXT_post_depth_coverage` and `VK_EXT_fragment_shader_interlock` when present. The winner
   needs none of them.
5. The compute resolve assumes the 4 lanes of a pixel share a subgroup (32-lane workgroups, lanes 4p..4p+3). True for any
   subgroup size that is a multiple of 4 with full subgroups; a production RHI should request `computeFullSubgroups` (or
   a required subgroup size) where the size can vary. The L4, the RTX PRO 6000 and Apple GPUs are fixed at 32.
6. Per-backend entry points for one pass (Metal takes the gated build). This is renderer-level selection by backend and
   caps; the RHI only reports them.
7. A shader post-compile patch step for what Slang cannot express (`tools/build_shaders.py`, `//! patch`), needed only by
   `rz`, `il`/`ilu` and sample interlock; not by the winner.

## Reproduce

L4 gate and timed matrix (all 18 Vulkan techniques; about 25 minutes; writes `~/s3-vk-transp/runs/<tag>/{gate.log,
timing.log,stats.jsonl}` on the host):

    S3_L4_HOST=palladion-l4 S3_L4_DIR=s3-vk-transp spikes/s3/tools/transp_matrix.sh l4-b

Another Vulkan host with the same toolchain layout (the script copies `w3d.bin` to `~/s3` there if it is missing,
creates `~/locks`, and keys nothing on the host; every technique in the list runs on the L4, so nothing is excluded):

    S3_L4_HOST=palladion-pro6000 S3_L4_DIR=s3-vk-transp spikes/s3/tools/transp_matrix.sh pro6000

Tables from a run: `scp <host>:s3-vk-transp/runs/<tag>/{stats.jsonl,timing.log} . && python3
spikes/s3/tools/transp_summary.py stats.jsonl timing.log`. `TRANSP_TECHS=a,b,...` narrows the list; a second argument
narrows the blocks (`w1080s1,w1080s8,w2160s1,f12`).

M2 Pro (Metal shaders compiled on the Mac into `$S3_HOME/out-vkt` with `tools/build_shaders.py ... --only metal`):

    S3_OUT=out-vkt spikes/s3/tools/mini.sh "MTL_DEBUG_LAYER=1 build/s3 fixtures --backend metal --shader-dir out \
      --technique abufpix+g+fr,abufpix+fr+g+so,abufpix+cs+nc+g,abuf+cs+nc; LOCK=\$HOME/locks/measure \
      src/tools/timing.sh build/s3 metal out metal m2b/stats.jsonl \
      abufpix+g,abufpix+g+fr,abufpix+fr+g+so,abufpix+cs+nc+g,abuf+cs+nc w1080s1,w1080s8,w2160s1,f12"

(session `m2` used the list `peel,abuf,abufpix,abufpix+g,abufpix+ef+g,abufpix+rz+g,abufpix+rs+g,abufpix+fr+so+g,
abufpix+cs+nc+g,abufpix+cs+nc+sg+g,abuf+cs+nc,abufpix+ps`.) M1 Max, from `$S3_HOME` with `build-vkt` and `out-vkt`:

    LOCK=$HOME/.local/share/palladion-spikes/measure <worktree>/spikes/s3/tools/timing.sh build-vkt/s3 metal out-vkt \
      metal gen-transp/m1/stats.jsonl <the m2 list> w1080s1,w1080s8,w2160s1,f12

Diagnostics: `S3_DIAG_LISTS=1` (list statistics; `S3_DIAG_DUMP=<file>` raw lists), `S3_DIAG_EDGE=<file>` (unresolved-sample
store), `S3_VK_PIPESTATS=1` (driver statistics per pipeline), `S3_VK_MANIFEST=1` (capabilities),
`S3_PROF_RESOLVE_REPEAT=N` (N identical resolves, for profilers).

## Packages

None installed on the L4, the Mac or the mini. `sudo nsys` (already on the L4) was used for GPU metrics; it changes no
driver setting. `tools/mini.sh` uses Homebrew `cmake` 4.5.1 and `ninja` 1.13.2 that were already on the mini.
