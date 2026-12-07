# apple-tile — transparency and resolve in Apple tile memory

Workstream `apple-tile` of the S3 follow-up round. Branch `spike/s3-apple-tile`. Two contract items, both on Apple
GPUs: the fastest exact transparency technique (tile-resident fragment lists with an exact overflow path, against
plain peeling and the first round's A-buffer), and the correlated resolve and per-sample composite done in tile
memory with memoryless multisampled targets, against store-then-resolve.

Machines. **M2 Pro** (`ssh mini`, Apple8 family, macOS 27.0, 16 GB): quiet, the reference for every Apple number
here. **M1 Max** (this Mac, Apple7 family, macOS 27.2.1): shared, and under unrelated load for the whole session
(load average between 9 and 100; the tables are from its calmest stretch, 13 to 18), so its spreads are wide and
its numbers are provisional; medians and minima are given beside the means for that reason.

## 1. Verdicts

1. **Transparency.** Fragment lists kept in tile memory, with an overflow list in device memory, are exact and are
   the fastest exact technique on Apple GPUs on both workloads and both machines. Frames are bit-identical to the
   per-sample A-buffer's and within one 8-bit code of plain peeling's. M2 Pro, GPU ms per frame: W-3d
   at 1080p 8.30 against 15.36 (A-buffer) and 86.55 (peeling); at 4K with 8 shutter steps 172.2 against
   407.8 and 1749.5; the 12-layer fixture 12.59 against 38.62 and 66.00. M1 Max (provisional): 1080p with
   8 steps 38.5 against 123.2 and 390.1; fixture 12.22 against 52.33 and 37.98.
2. **Resolve on tile memory.** Doing the opaque pass, the transparency, the correlated 3D resolve and the Screen
   composite in one render pass whose 4x attachments are all memoryless is faster than store-then-resolve and
   removes every stored multisampled target. M2 Pro at 1080p: 13.63 ms store-then-resolve
   with the same lists, 9.10 with the resolve in the tile, 8.30 with the composite there too; device memory
   883 -> 576 -> 410 MiB. At 4K: 36.0 -> 25.6 -> 23.4 ms and 3,413 -> 2,191 -> 1,525 MiB.
3. **Metal 4 expresses all of it.** Nothing is missing from the Metal 4 API for this pass; what is missing is in
   Slang (section 6), and there is one trap in the API and one in the driver (section 3).
4. **A first-round result is explained** (section 8): on Apple GPUs every device-memory write of a fragment function
   runs once per covered sample under multisampling, which is why the first round's per-pixel A-buffer "brought
   nothing on the M1". Guarded to run once per fragment it stores the node counts the L4 stores.

## 2. What was built

| File | What |
|---|---|
| `renderer/tile_step.h` | The step as the renderer sees it: rhi objects in and out, three modes. |
| `renderer/metal/tile_step_mtl4.mm` | The implementation: Metal 4 pipelines, pass and argument table, and the hand-written MSL (storage and plumbing only). |
| `renderer/tile_step.cpp` | `createTileStep` for builds without Metal: returns null. |
| `shaders/tile_shared.slang` | Everything radiometric or geometric the pass computes, in Slang (section 6). |
| `rhi/metal/rhi_mtl4_native.h` | The seam: what a backend-specific pass needs from the Metal 4 backend (section 7). |
| `app/tile_probe.mm` | Stand-alone Metal 4 capability probe (section 3). |
| `shaders/abuffer_once.slang` | Experiment: per-pixel A-buffer build with its writes guarded (section 8). |
| `tools/tile_battery.sh`, `tools/tile_timing.sh`, `tools/tile_hashes.py`, `tools/mini.sh` | Correctness battery, timed matrix, frame-hash comparison over a timed matrix, sync and build on the M2 Pro. |

Edits to shared files are small: `rhi_mtl4.mm` (the accessor functions of the seam, and `MTLStageTile` added to the
writer stage mask of the backend's barriers), `renderer.{h,cpp}` (three techniques, their targets and frame loop;
`encodeResolveAndComposite` split in three), `app/main.cpp` and `renderer/fixtures.cpp` (options), `app/common.h`
(`ShaderLib::dir()`), `CMakeLists.txt` (one source file). First-round techniques keep their frames: the
`peel` and `abuf` hashes of W-3d frame 60 (`f6858730efc99f74`, `7b4b6f29616e0cbe`) equal those of a build of another
workstream's branch, which has none of these changes.

Techniques (`--technique`), all exact:

| Name | Pass structure | 4x targets |
|---|---|---|
| `tile` | Store-then-resolve with the transparency in tile memory: opaque pass, count pass, **tile pass** (build lists by framebuffer fetch, per-sample resolve by a fullscreen fragment function), then the first round's `resolve3d`, overlay and Screen passes. | stored, as in the first round (opaque colour and depth, two accumulation targets, key) |
| `tiler` | One pass: opaque, list build, then a **tile kernel** that resolves each sample's list, does the correlated 3D resolve and writes the resolved representation (resolved targets and the unresolved-sample store). Overlay and Screen passes follow. | all memoryless |
| `tilec` | The same, and the kernel also does the per-sample Screen composite and the shutter accumulation. The overlay pass runs before it. The stored representation is written only with `--tile-stored`. | all memoryless |

Options: `--tile-k K` (fragments per sample kept in the tile; default 2 for `tile`, 1 for `tiler`/`tilec`; maximum 5
and 7), `--tile-block N` (fragments per overflow node, 1 to 8, default 1), `--tile-stripes N` (allocation stripes of
the overflow pool, default 64), `--tile-nearest` (eviction policy), `--tile-stored`, `--abuf-mib M` (overflow pool;
default 256 MiB or 128 bytes per pixel, whichever is more). None of them changes a single output bit (section 5).

### Layout in the tile

The lists live in an **implicit imageblock**: colour attachments of the pass, `RGBA32Uint`, memoryless, read back by
framebuffer fetch (`[[color(n), raster_order_group(0)]]`). Per sample:

- one-pass modes: a 16-byte header (opaque radiance as three halves, opaque draw id, number of fragments that
  arrived, head of the overflow list) and K slots of 16 bytes (depth, key = draw id << 16 | sub-id, colour as four
  halves): 32 bytes at K = 1, 64 at K = 3, 128 at K = 7. Depth is a memoryless `Depth32Float` attachment.
- store mode: the two stored accumulation targets (8 + 8 bytes), the stored key target (4 bytes, which during the
  build holds fragments in the tile, fill of the newest block and the head), and K slots: 52 bytes at K = 2.

A fragment that arrives when the K slots are taken goes to the sample's **overflow list** in device memory: a linked
list of 20-byte nodes (next, fragment), reached only through the head kept in the tile (`--tile-block N` makes a
node hold N fragments, 4 + 16 N bytes). Nodes come from a pool cut into stripes, each with its own atomic counter
on its own cache line; a 16x16 screen tile allocates from one stripe and neighbouring tiles from different ones
(section 4.4 for why). The resolve gathers slots and list, sorts by (depth, draw id, sub-id, colour) with coinciding fragments
of one key counted once, and composites front to back: the algorithm and bounds of the first round's
`abuffer_resolve.slang` (up to 16 fragments sorted in registers, longer lists by repeated selection). The order is
total, so the result does not depend on arrival order, on K, on the node size or on which fragments stayed in the
tile. When a stripe runs out its counter says so and the renderer redoes the work in twice as many horizontal bands
(`--abuf-mib 48` with K = 1 on W-3d: 16 bands, 4 retries, same hash).

### Three properties of the hardware the design rests on

- **Late Z gives the visibility test for free and keeps hidden fragments out of the lists.** In the one-pass modes
  the translucent fragment writes its own sample depth (the shader-computed depth plane every technique orders by)
  as `[[depth(any)]]` and the pass tests it `GreaterEqual`, no write, against the opaque depth in tile memory: the
  same comparison the other techniques make in their shaders. A sample that fails keeps its tile contents; a
  device-memory write it made stays, but the node it wrote is linked only through the tile, so it is never
  reachable (`tile_probe depthkill`).
- **Shading is at pixel rate although storage is per sample.** A fragment function that reads the framebuffer or
  the sample id runs "per sample", but the GPU runs its sample-independent part once per pixel
  (`tile_probe hoist`: a heavy sample-independent loop costs the same at 4x as at 1x, ratio 0.99 to 1.02 on the
  M2 Pro, for every variant: fetch, sample id, device write, depth output). So the shading and the depth plane are
  computed once per pixel and only the append runs per sample.
- **An attachment store rounds a float to a half toward zero; a shader cast rounds to nearest even**
  (`tile_probe halfround`: of 65,536 values the store equals truncation for all, the cast equals nearest-even for
  all; both Macs). The one-pass modes keep in registers what the stored path rounds through `RGBA16Float`
  attachments, so they round at the same places and, by default, the same way (`tileStoredHalf`). With
  `S3_TILE_ROUND_NEAREST=1` they round to nearest instead and differ from the A-buffer by one code on 62,425 pixels
  of W-3d frame 60 (still within one code of peel).

### Per-pixel or per-sample storage, K, eviction

- **Storage is per sample, and has to be.** Framebuffer fetch gives a fragment its own sample's data only, and a
  pixel-rate write would overwrite all samples with one value, so a per-pixel list in implicit tile memory cannot be
  built. Explicit imageblocks would allow other layouts but stop at 32 bytes per sample at 4x and cannot be combined
  with colour attachments (section 3). The overflow nodes are per sample too: two samples of a pixel cannot share a
  node because a fragment cannot see the other samples' state.
- **K.** At most 7 in the one-pass modes and 5 in store mode (128 bytes per sample is all the tile memory these two GPU families have
  at 4x). Larger is not better: every fragment reads and rewrites the whole K-slot record of its sample, so tile
  traffic grows with K while overflow traffic falls, and 32 bytes per sample (K = 1) is the most the wider 32x16 tile
  takes. K = 1 is the default of the one-pass modes: fastest on the M2 Pro, and not slower on the M1 Max once the
  allocator is striped (section 4.2). Since K changes no output bit, a production renderer can still pick it per
  device, or per render from a timed probe, without touching the bit-identity rule.
- **Eviction policy.** Two are implemented, both exact: the first K fragments stay (default), or the nearest K stay
  (`--tile-nearest`: the farthest of K + 1 goes to the overflow list). Neither
  dominates: nearest-K is 5 to 8% faster on the 12-layer fixture and equal within spread on W-3d (section 4.5).
- **Overflow node size.** One fragment per node (section 4.3): with the allocator striped, every overflow write is
  then an append at the stripe's frontier. Blocks of 4 fragments were the better layout only while all allocations
  went through one counter.

## 3. Capability facts

Established on both Macs unless a line says otherwise. "probe" is `app/tile_probe.mm`
(`clang++ -std=c++20 -fobjc-arc -O1 app/tile_probe.mm -framework Metal -framework Foundation -o tile_probe`), run
with `MTL_DEBUG_LAYER=1`; the subcommand is named. Headers are the macOS 27 SDK's
(`$(xcrun --show-sdk-path)/System/Library/Frameworks/Metal.framework/Headers`).

| Fact | Source |
|---|---|
| M1 Max: `MTLGPUFamilyApple7`, not Apple8. M2 Pro: Apple7 and Apple8, not Apple9. Both `MTLGPUFamilyMetal4`, `rasterOrderGroupsSupported = 1`, `maxThreadgroupMemoryLength = 32768`, sample counts 2 and 4 (8 unsupported). | probe `facts` |
| Metal 4 has tile pipelines: `MTL4TileRenderPipelineDescriptor : MTL4PipelineDescriptor` (`tileFunctionDescriptor`, `colorAttachments`, `rasterSampleCount`, `threadgroupSizeMatchesTileSize`), compiled by `-[MTL4Compiler newRenderPipelineStateWithDescriptor:compilerTaskOptions:error:]`, dispatched by `-[MTL4RenderCommandEncoder dispatchThreadsPerTile:]`; an `MTL4ArgumentTable` is set for `MTLRenderStageTile` like for the other stages. | `MTL4TileRenderPipeline.h` l.24-57, `MTL4Compiler.h` l.170, `MTL4RenderCommandEncoder.h` l.598, l.621; the built pass |
| `MTL4RenderPassDescriptor` has `tileWidth`, `tileHeight`, `imageblockSampleLength`; memoryless textures (`MTLStorageModeMemoryless`) are accepted as its attachments, multisampled included. | `MTL4RenderPass.h` l.45-66, `MTLResource.h` l.76-87; the built pass |
| **Trap: the tile size must be stated in the pass descriptor.** Left at 0, the debug layer stops at `dispatchThreadsPerTile` with "threadsPerTile (32, 16) must equal tile size (0, 0) when threadgroupSizeMatchesTileSize is true", although the pass does run with a 32x16 tile. | probe `implicit` |
| Implicit imageblock (colour attachments read by framebuffer fetch and by a tile kernel): up to 8 `RGBA32Uint` attachments = 128 bytes per sample at 4x in 16x16 tiles, every word intact on every pixel. That is 131,072 bytes of tile memory; one more byte is refused: "Total allocated tile memory (262144) cannot be greater than (131072)". The feature-set tables give 256 KB from Apple9. | probe `implicit 8 4`; Metal feature set tables (2026-10-23) |
| At 4x the tile is 16x16 or 32x16 ("4X MSAA does not support 32 x 32 tiles"). **Trap: 32x16 works up to 32 bytes per sample only.** With 48 or 64 bytes per sample (which would still be within 131,072 bytes) the debug layer accepts the pass and the GPU returns garbage or a command-buffer error (`MTL4CommandQueueErrorDomain` 1), on both Macs. The step therefore uses 32x16 up to 32 bytes per sample and 16x16 above. | probe `implicit 3 4 3216`, `implicit 4 4 3216`, `implicit 2 4 3216` |
| The pipeline's `imageblockSampleLength` reports 0 above 64 bytes per sample although the imageblock works. | probe `implicit` |
| Explicit imageblock: at most 32 bytes per sample at 4x ("Total allocated tile memory (49152) cannot be greater than (32768)"), and it cannot be combined with colour attachments: "Large MRT / Late Bound Render Targets / Unspecialized Pipelines are not supported with explicit image blocks". `raster_order_group` goes on the member, before the array extent: `uint w [[raster_order_group(0)]][N];`. | probe `explicit 48 4`, `explicit 16 4 0 1` |
| A fragment that writes its depth (`[[depth(any)]]`) and fails the depth test leaves the imageblock of that sample untouched; samples that pass are written; its device-memory writes happen for failing samples too. | probe `depthkill 4`: failing half 0 pixels changed, passing half 0 pixels wrong |
| With 4x multisampling every device-memory write of a fragment function executes once per covered sample (4.000 per fully covered pixel) in every variant tried: colour write only, no attachment written, void function, with `sample_mask` input, with framebuffer fetch, with `early_fragment_tests`, with `sample_id`. With 1 sample: 1.000. | probe `rate 4`, `rate 1` |
| The sample-independent part of such a function is not repeated: a heavy loop followed by a per-sample tail costs the same at 4x as at 1x (ratio 0.99 to 1.02, M2 Pro; 0.81 to 1.09 on the loaded M1 Max). | probe `hoist` |
| Under that per-sample execution `[[sample_mask]]` is still the fragment's whole coverage, so `sample_id == ctz(sample_mask)` selects exactly one invocation per fragment (1.008 per pixel on a full-screen triangle pair; I assume the excess is the pixels on the shared edge, and did not examine it). | probe `rate 4`, last variant |
| The imageblock tracks distinct colours per pixel: a pixel-rate write leaves 1, sample-rate writes of differing values 4. | probe `numcolors 4` |
| Storing a float into an `RGBA16Float` attachment truncates toward zero; `half(x)` in a shader rounds to nearest even. | probe `halfround` (65,536 values, both Macs) |
| Memoryless attachments add nothing to `MTLDevice.currentAllocatedSize`: for `tilec` at 1080p it is 409.6 MiB against 403.5 MiB of the renderer's own accounting of stored textures and buffers. | `MEMORY` line of `s3 render` |

Language sources for the pass: Metal Shading Language Specification (2026-06-04), the sections on imageblocks, tile
functions, `[[color(n)]]` fragment inputs, raster order groups, sample-rate execution and atomics (2.11, 4.5, 5.1.9,
5.2.1.2, 5.5, 5.6, 6.14). The specification does not say what the probe's `rate`, `hoist`, `depthkill` and
`halfround` established; those are observations of these two GPUs, not guarantees.

## 4. Timings and memory

Method: `tools/tile_timing.sh`. Every run is one process under the machine's measurement lock with `--no-validation`;
the first repeat is discarded; GPU time is the frame's GPU time as the first round measured it. Presets are the first
round's: 1080p 1 step (frames 0..110 by 10, 3 timed repeats), 1080p 8 steps (frames 5..105 by 20, 2 repeats), 4K 1
step (frames 0..100 by 20, 2 repeats), 4K 8 steps (frames 5, 45, 85, 1 repeat); `f12` is the 12-layer fixture
rendered 12 times with a pool large enough for one band (best and mean of the 11 after the first). `peel`, `abuf`
and the tile techniques were run in the same session, one after the other. Cells are **mean [min–max]** in
milliseconds per frame (M1 Max: **mean ~median [min–max]**, because of its load). On the M1 Max the one-step
presets are the least reliable: with other processes competing for the CPU the GPU idles between short frames, and
the same `tilec` configuration gave 21 and 30 ms at 4K with one step in two runs minutes apart. Its 8-step presets
and the fixture's best are steadier. The M1 Max tables are from a run with load average 13 to 18.

### 4.1 The matrix

**M2 Pro** (reference):

| | 1080p, 1 step (n=36) | 1080p, 8 steps (n=12) | 4K, 1 step (n=12) | 4K, 8 steps (n=3) | `f12`: best / mean (n=11) |
|---|---|---|---|---|---|
| `peel` | 86.55 [69.75–112.39] | 648.58 [566.45–738.55] | 221.24 [187.10–295.21] | 1749.45 [1546.22–1898.64] | 66.00 / 66.22 |
| `abuf` | 15.36 [14.42–16.15] | 120.07 [114.17–130.09] | 53.58 [49.45–63.36] | 407.83 [391.64–421.72] | 38.62 / 38.75 |
| `abufpix1` (experiment, section 8) | 16.72 [15.66–19.30] | 129.54 [123.29–135.83] | 44.41 [41.64–46.88] | 341.51 [322.92–356.47] | 18.11 / 18.29 |
| `tile` | 13.63 [12.76–14.69] | 104.94 [100.05–109.04] | 36.02 [33.59–37.98] | 279.68 [270.39–286.07] | 17.94 / 18.00 |
| `tiler` | 9.10 [8.44–11.00] | 67.92 [64.92–70.84] | 25.62 [24.63–26.49] | 190.81 [183.19–196.99] | 13.18 / 13.33 |
| `tilec` | 8.30 [7.81–9.54] | 62.58 [60.24–66.27] | 23.35 [22.27–24.33] | 172.17 [165.63–176.73] | 12.59 / 12.81 |

**M1 Max** (provisional: loaded machine):

| | 1080p, 1 step (n=36) | 1080p, 8 steps (n=12) | 4K, 1 step (n=12) | 4K, 8 steps (n=3) | `f12`: best / mean (n=11) |
|---|---|---|---|---|---|
| `peel` | 51.90 ~51.23 [41.94–67.55] | 390.14 ~393.56 [338.19–446.72] | 128.46 ~122.53 [110.89–173.80] | 1022.06 ~1044.10 [894.59–1127.49] | 37.98 / 38.34 |
| `abuf` | 16.17 ~16.25 [14.81–18.02] | 123.25 ~124.78 [115.49–131.74] | 61.26 ~59.66 [53.79–71.79] | 435.00 ~436.40 [417.36–451.25] | 52.33 / 53.20 |
| `abufpix1` (experiment, section 8) | 14.61 ~14.63 [12.33–18.41] | 103.58 ~105.86 [95.20–111.65] | 45.59 ~46.76 [39.44–51.22] | 297.27 ~299.74 [279.68–312.39] | 18.57 / 20.30 |
| `tile` | 12.00 ~12.83 [7.99–20.40] | 64.16 ~64.41 [58.75–70.22] | 34.71 ~34.59 [32.75–37.38] | 163.44 ~166.28 [155.16–168.87] | 14.85 / 21.18 |
| `tiler` | 11.95 ~12.41 [6.04–17.84] | 43.14 ~42.34 [40.70–47.79] | 30.07 ~30.54 [25.16–32.82] | 123.07 ~124.33 [117.50–127.38] | 12.62 / 15.27 |
| `tilec` | 8.91 ~8.41 [4.73–15.79] | 38.50 ~38.32 [36.63–41.24] | 30.47 ~31.25 [26.16–32.27] | 112.17 ~113.37 [106.84–116.31] | 12.22 / 19.39 |

Ratios of means (`f12`: of best), how many times faster `tilec` is:

| | 1080p, 1 step | 1080p, 8 steps | 4K, 1 step | 4K, 8 steps | `f12` |
|---|---|---|---|---|---|
| M2 Pro, against `peel` | 10.4 | 10.4 | 9.5 | 10.2 | 5.2 |
| M2 Pro, against `abuf` | 1.85 | 1.92 | 2.29 | 2.37 | 3.07 |
| M1 Max, against `peel` | 5.8 | 10.1 | 4.2 | 9.1 | 3.1 |
| M1 Max, against `abuf` | 1.81 | 3.20 | 2.01 | 3.88 | 4.28 |

GPU time per shutter step (the 8-step mean divided by 8), ms:

| | `peel` | `abuf` | `tile` | `tiler` | `tilec` |
|---|---|---|---|---|---|
| M2 Pro, 1080p | 81.07 | 15.01 | 13.12 | 8.49 | 7.82 |
| M2 Pro, 4K | 218.68 | 50.98 | 34.96 | 23.85 | 21.52 |
| M1 Max, 1080p | 48.77 | 15.41 | 8.02 | 5.39 | 4.81 |
| M1 Max, 4K | 127.76 | 54.38 | 20.43 | 15.38 | 14.02 |

Reading: on the M2 Pro `tilec` is 1.85 times as fast as the A-buffer on W-3d at 1080p,
2.37 times at 4K with 8 steps and 3.07 times on the 12-layer fixture, and 5 to 10 times as fast as
peeling. The first round's verdict on Apple GPUs was split (M1 Max: A-buffer 12.8 ms against peeling 49.1 on W-3d,
50.9 against 35.8 on `f12`); the tile technique is ahead of both on both workloads, on both machines. The M1 Max
shows the same order with larger margins over the A-buffer, whose single allocation counter costs that GPU more
(section 4.4: the A-buffer was not changed here).

`abufpix1` is the per-pixel A-buffer with its writes guarded (section 8). On `f12`, where every pixel is fully
covered, its per-pixel nodes close most of the gap to the tile techniques (18.11 ms against 38.62 for `abuf` and 12.59 for
`tilec` on the M2 Pro); on W-3d at 1080p it is no faster than `abuf` on the M2 Pro (16.72 against 15.36).

### 4.2 K (fragments per sample in the tile)

| | 1080p, 1 step (n=36) | 1080p, 8 steps (n=12) | 4K, 1 step (n=12) | `f12`: best / mean (n=11) |
|---|---|---|---|---|
| M2 Pro `tilec` K=1 (32 B, 32x16) | 8.30 [7.81–9.54] | 62.58 [60.24–66.27] | 23.35 [22.27–24.33] | 12.59 / 12.81 |
| M2 Pro `tilec` K=2 (48 B, 16x16) | 10.30 [9.66–11.31] | – | – | 17.55 / 17.69 |
| M2 Pro `tilec` K=3 (64 B, 16x16) | 10.21 [9.54–11.09] | 78.61 [74.39–82.25] | 30.86 [28.73–32.72] | 17.56 / 17.81 |
| M2 Pro `tiler` K=1 | 9.10 [8.44–11.00] | 67.92 [64.92–70.84] | 25.62 [24.63–26.49] | 13.18 / 13.33 |
| M2 Pro `tiler` K=3 | 10.44 [9.72–11.50] | – | – | 17.71 / 17.83 |
| M2 Pro `tile` K=2 (52 B, 16x16) | 13.63 [12.76–14.69] | 104.94 [100.05–109.04] | 36.02 [33.59–37.98] | 17.94 / 18.00 |
| M2 Pro `tile` K=1 (36 B, 16x16) | 13.85 [13.22–14.38] | – | – | 19.09 / 19.23 |

| | 1080p, 1 step (n=36) | 1080p, 8 steps (n=12) | 4K, 1 step (n=12) | `f12`: best / mean (n=11) |
|---|---|---|---|---|
| M1 Max `tilec` K=1 | 8.91 ~8.41 [4.73–15.79] | 38.50 ~38.32 [36.63–41.24] | 30.47 ~31.25 [26.16–32.27] | 12.22 / 19.39 |
| M1 Max `tilec` K=2 | 14.32 ~14.53 [10.11–21.41] | – | – | 12.31 / 16.93 |
| M1 Max `tilec` K=3 | 12.80 ~13.02 [7.83–19.36] | 45.16 ~45.46 [42.72–47.04] | 26.19 ~26.51 [20.78–32.95] | 12.71 / 17.74 |
| M1 Max `tiler` K=1 | 11.95 ~12.41 [6.04–17.84] | 43.14 ~42.34 [40.70–47.79] | 30.07 ~30.54 [25.16–32.82] | 12.62 / 15.27 |
| M1 Max `tiler` K=3 | 10.81 ~10.58 [5.89–17.91] | – | – | 13.39 / 20.55 |
| M1 Max `tile` K=2 | 12.00 ~12.83 [7.99–20.40] | 64.16 ~64.41 [58.75–70.22] | 34.71 ~34.59 [32.75–37.38] | 14.85 / 21.18 |
| M1 Max `tile` K=1 | 13.25 ~13.18 [8.90–25.38] | – | – | 17.00 / 20.63 |

K = 1 is the fastest setting of the one-pass modes on the M2 Pro on both workloads: W-3d 8.30 ms against
10.30 (K = 2) and 10.21 (K = 3), `f12` 12.59 against 17.55 and 17.56; at 4K, 1 step, 23.35 against
30.86 for K = 3. On the M1 Max K = 1 is ahead at 8 steps (38.50 ~38.32 against 45.16 ~45.46 for
K = 3) and the one-step and `f12` differences are inside that machine's spread. Before the allocator was striped the
M1 Max preferred K = 3 on `f12` (11.5 ms against 17.6 for K = 1, nodes of 4): fewer overflow nodes meant fewer trips
to the one counter. Store mode cannot use the 32x16 tile (36 bytes per sample at K = 1) and shows no clear
preference between K = 1 and 2.

### 4.3 Overflow node size

| | 1080p, 1 step (n=36) | 1080p, 8 steps (n=12) | 4K, 1 step (n=12) | `f12`: best / mean (n=11) |
|---|---|---|---|---|
| M2 Pro, 1 fragment per node (20 B) | 8.30 [7.81–9.54] | 62.58 [60.24–66.27] | 23.35 [22.27–24.33] | 12.59 / 12.81 |
| M2 Pro, 2 (36 B) | 8.41 [8.00–9.33] | – | – | 12.86 / 13.20 |
| M2 Pro, 4 (68 B) | 8.44 [8.06–8.83] | – | – | 14.23 / 14.60 |
| M2 Pro, 8 (132 B) | 9.33 [8.93–9.98] (2 bands) | – | – | 14.60 / 14.78 |

| | 1080p, 1 step (n=36) | 1080p, 8 steps (n=12) | 4K, 1 step (n=12) | `f12`: best / mean (n=11) |
|---|---|---|---|---|
| M1 Max, 1 fragment per node | 8.91 ~8.41 [4.73–15.79] | 38.50 ~38.32 [36.63–41.24] | 30.47 ~31.25 [26.16–32.27] | 12.22 / 19.39 |
| M1 Max, 2 | 12.18 ~13.11 [8.54–15.93] | – | – | 10.06 / 13.30 |
| M1 Max, 4 | 12.22 ~12.95 [8.74–16.22] | 37.20 ~37.26 [35.56–39.60] | 21.62 ~21.98 [16.33–24.18] | 11.18 / 14.38 |
| M1 Max, 8 | 12.73 ~11.76 [5.58–20.33] (2 bands) | – | – | 12.93 / 18.39 |

On the M2 Pro one fragment per node is the fastest layout on `f12` and equal to 2 and 4 on W-3d, and it is the
smallest: W-3d at 1080p uses 100.6 MiB of list with nodes of 1, 98.9 with 2, 130.1 with 4, 227.5 with 8 (which then
needs a second band in the default pool). On the M1 Max the layouts are within its spread. With one counter for the
whole pool the order was the opposite (M2 Pro, `f12`, K = 1, measured before striping: 27.5 ms with nodes of 1,
18.4 with 2, 15.9 with 4, 15.2 with 8): larger nodes were hiding the cost of the counter, not improving locality.
With stripes every overflow write is an append at the stripe's frontier, which nodes of more than one fragment
give up (they go back to an older node to fill it).

### 4.4 Allocation stripes

| | 1080p, 1 step (n=36) | 1080p, 8 steps (n=12) | 4K, 1 step (n=12) | `f12`: best / mean (n=11) |
|---|---|---|---|---|
| M2 Pro, 1 counter | 8.86 [8.29–9.72] | 67.56 [64.31–70.46] | 29.31 [26.92–31.18] | 27.75 / 27.92 |
| M2 Pro, 1 counter, nodes of 4 | 8.57 [8.04–11.50] | – | – | 15.76 / 16.07 |
| M2 Pro, 16 stripes | 8.23 [7.82–9.07] | – | – | 12.79 / 12.95 |
| M2 Pro, 64 stripes (default) | 8.30 [7.81–9.54] | 62.58 [60.24–66.27] | 23.35 [22.27–24.33] | 12.59 / 12.81 |
| M2 Pro, 256 stripes | 9.10 [8.70–9.88] (2 bands) | – | – | 12.55 / 12.97 |

| | 1080p, 1 step (n=36) | 1080p, 8 steps (n=12) | 4K, 1 step (n=12) | `f12`: best / mean (n=11) |
|---|---|---|---|---|
| M1 Max, 1 counter | 12.74 ~12.65 [9.02–18.08] | 66.29 ~68.51 [61.10–70.53] | 34.89 ~34.81 [28.72–41.07] | 37.33 / 37.62 |
| M1 Max, 1 counter, nodes of 4 | 9.57 ~9.07 [5.19–17.73] | 39.93 ~39.97 [38.04–42.43] | 25.91 ~26.43 [19.85–31.07] | 17.37 / 17.59 |
| M1 Max, 16 stripes | 11.16 ~11.16 [4.97–16.05] | – | – | 19.08 / 19.39 |
| M1 Max, 64 stripes (default) | 8.91 ~8.41 [4.73–15.79] | 38.50 ~38.32 [36.63–41.24] | 30.47 ~31.25 [26.16–32.27] | 12.22 / 19.39 |
| M1 Max, 256 stripes | 13.89 ~14.56 [10.46–20.66] (2 bands) | – | – | 12.57 / 18.83 |

One atomic counter for the whole pool is a word every GPU core writes once per node. With single-fragment nodes
that costs `f12` a factor 2.2 on the M2 Pro (16 GPU cores) and 3.1 on the M1 Max (32 cores); on W-3d at 4K the M2 Pro
goes from 29.31 to 23.35 ms, at 1080p with 8 steps from 67.56 to 62.58; the M1 Max at 1080p with
8 steps from 66.29 to 38.50 (medians 68.51 and 38.32). Nodes of 4 with one counter, the layout this work used
before it found the cause, hide most of it (15.76 ms on `f12` on the M2 Pro, 17.37 on the M1 Max) and are still
slower than stripes.

- **How many stripes.** 16 are enough on the M2 Pro (`f12` 12.79 ms) and not on the M1 Max (19.08 against 12.22
  with 64). 256 are no faster and fill unevenly.
- **Stripe by tile, not by pixel.** Striping by pixel took 40.7 ms (64 stripes) and 59.4 ms (256) on `f12` on the
  M1 Max where one counter took 18.3 (nodes of 4): the counters then never stay in the cache of the core that
  shades a tile.
- **What stripes cost: pool headroom.** The stripes are equal static shares of the pool, so the pool must hold the
  fullest stripe. With 64 stripes the fullest holds 1.22 times the mean on W-3d at 1080p (worst of 12 frames),
  1.09 at 4K, 1.02 on `f12`, 1.56 at K = 3 (fewer nodes); with 256 stripes 3.51, which is why W-3d then needs two
  bands in the default pool. A stripe that draws chunks from a global counter on demand would remove this (section 9).
- The A-buffer of the first round allocates from one counter too. On `f12` the M1 Max is slower than the M2 Pro
  with it (52.33 against 38.62 ms) although it is 1.7 times faster at peeling it: the same effect, not fixed here.

### 4.5 Eviction policy

| | 1080p, 1 step (n=36) | `f12`: best / mean (n=11) |
|---|---|---|
| M2 Pro, K=1, first stays | 8.30 [7.81–9.54] | 12.59 / 12.81 |
| M2 Pro, K=1, nearest stays | 8.40 [7.91–9.15] | 11.96 / 12.09 |
| M2 Pro, K=3, first 3 stay | 10.21 [9.54–11.09] | 17.56 / 17.81 |
| M2 Pro, K=3, nearest 3 stay | 10.18 [9.56–10.90] | 16.12 / 16.66 |

| | 1080p, 1 step (n=36) | `f12`: best / mean (n=11) |
|---|---|---|
| M1 Max, K=1, first stays | 8.91 ~8.41 [4.73–15.79] | 12.22 / 19.39 |
| M1 Max, K=1, nearest stays | 12.87 ~13.75 [8.11–17.03] | 11.20 / 12.31 |
| M1 Max, K=3, first 3 stay | 12.80 ~13.02 [7.83–19.36] | 12.71 / 17.74 |
| M1 Max, K=3, nearest 3 stay | 13.60 ~14.80 [6.91–18.12] | 14.95 / 21.49 |

Neither policy dominates. On the M2 Pro keeping the nearest K is faster on `f12` (11.96 against 12.59 ms at
K = 1, 16.12 against 17.56 at K = 3) and the same within spread on W-3d (8.40 against 8.30, 10.18
against 10.21). The M1 Max numbers do not separate them. The default stays "the first K stay", the simpler
append; I did not look for why nearest-K helps the fixture.

### 4.6 Store-then-resolve against resolve in tile memory

Phases, M2 Pro, mean ms per frame, 1080p 1 step:

| | opaque | count | transparency (`peel` label) | tile pass | resolve3d | overlay | screen | frame |
|---|---|---|---|---|---|---|---|---|
| `peel` | 0.29 | 2.07 | 82.01 | – | 0.50 | 0.17 | 0.78 | 86.55 |
| `abuf` | 0.29 | 2.08 | 10.96 | – | 0.55 | 0.18 | 0.77 | 15.36 |
| `tile` | 0.29 | 2.10 | 9.13 | – | 0.59 | 0.18 | 0.80 | 13.63 |
| `tiler` | – | – | – | 7.20 | – | 0.18 | 1.14 | 9.10 |
| `tilec` | – | – | – | 7.54 | – | 0.18 | – | 8.30 |
| `tilec-stored` | – | – | – | 7.58 | – | 0.18 | – | 8.34 |

4K 1 step:

| | opaque | count | transparency (`peel` label) | tile pass | resolve3d | overlay | screen | frame |
|---|---|---|---|---|---|---|---|---|
| `peel` | 1.04 | 4.11 | 208.39 | – | 1.78 | 0.62 | 3.16 | 221.24 |
| `abuf` | 1.04 | 4.10 | 40.82 | – | 1.83 | 0.63 | 3.16 | 53.58 |
| `tile` | 1.05 | 3.94 | 23.31 | – | 1.88 | 0.63 | 3.18 | 36.02 |
| `tiler` | – | – | – | 18.62 | – | 0.63 | 4.18 | 25.62 |
| `tilec` | – | – | – | 20.49 | – | 0.63 | – | 23.35 |

Store-then-resolve with the same list technique (`tile`) spends, at 1080p, 0.29 (opaque) + 9.13 (lists and
per-sample resolve) + 0.59 (3D resolve) + 0.80 (Screen) + 0.18 (overlay), and 2.10 ms for the count
pass, which only reports depth complexity for the techniques that do not peel (the one-pass modes get that number
in the kernel). `tiler` does opaque, lists and 3D resolve in 7.20 ms; its Screen pass costs 1.14 (more
than after a stored resolve; not investigated). `tilec` does all of it in 7.54 ms plus the overlay pass.

| M2 Pro, ms per frame | 1080p, 1 step | 1080p, 8 steps | 4K, 1 step | 4K, 8 steps |
|---|---|---|---|---|
| store-then-resolve (`tile`) | 13.63 | 104.94 | 36.02 | 279.68 |
| the same without the count pass | 11.53 | 88.44 | 32.08 | 248.01 |
| resolve in tile memory (`tiler`) | 9.10 | 67.92 | 25.62 | 190.81 |
| resolve and composite in tile memory (`tilec`) | 8.30 | 62.58 | 23.35 | 172.17 |

Part of the one-pass modes' advantage is structural and not the resolve itself: with nothing stored, the sample's
record is 32 bytes at K = 1 and the pass gets the 32x16 tile, which store mode (36 bytes with the stored targets'
own attachments beside the slots) cannot have.

Memory, MiB (identical on both machines; it does not depend on the number of shutter steps). "Stored textures" and
"buffers" are the renderer's own accounting of what it created, "device allocated" is
`MTLDevice.currentAllocatedSize` at the end of the run; the list pool is allocated whole, the last column is what a
frame used of it at most.

| | preset | stored textures | buffers | of which list pool | device allocated | list nodes (max) | list bytes used |
|---|---|---|---|---|---|---|---|
| `peel` | 1080p | 632.9 | 234.2 | – | 884.6 | – | – |
| `abuf` | 1080p | 379.7 | 2313.9 | 2048 | 2706.2 | 7,745,333 | 147.7 |
| `tile` | 1080p | 379.7 | 490.5 | 256 | 883.1 | 3,840,599 | 73.3 |
| `tiler` | 1080p | 79.1 | 490.5 | 256 | 576.2 | 5,272,124 | 100.6 |
| `tilec` | 1080p | 39.6 | 363.9 | 256 | 409.6 | 5,272,124 | 100.6 |
| `peel` | 4K | 2531.3 | 851.2 | – | 3428.3 | – | – |
| `abuf` | 4K | 1518.8 | 3025.8 | 2048 | 4574.6 | 30,265,778 | 577.3 |
| `tile` | 4K | 1518.8 | 1864.0 | 1013 | 3413.1 | 15,362,298 | 293.0 |
| `tiler` | 4K | 316.5 | 1864.0 | 1013 | 2191.0 | 20,641,654 | 393.7 |
| `tilec` | 4K | 158.2 | 1357.7 | 1013 | 1525.1 | 20,641,654 | 393.7 |

- **The stored 4x targets go away**: 300.6 MiB at 1080p and 1,202 MiB at 4K (stored textures 379.7 -> 79.1 and
  1,518.8 -> 316.5; the brief's 152 bytes per pixel). Device allocation confirms that the memoryless attachments
  cost nothing: for the one-pass modes it is the renderer's own accounting plus 6 to 11 MiB (for the techniques
  with stored 4x targets, plus 13 to 46).
- **Stored form or not.** `tiler` and `tilec --tile-stored` keep the resolved representation (resolved (O3, W3) and
  S3, the index target, and the unresolved-sample store sized for every pixel): 39.5 MiB of textures and 126.6 MiB
  of buffer at 1080p, four times that at 4K. `tilec` without it needs only the overlay targets, the entity target
  and the two accumulators. In time the stored form is free: `tilec --tile-stored` 8.34 ms against 8.30 on
  W-3d, 12.57 against 12.59 on `f12` (M2 Pro). What `tiler` pays over `tilec` is the separate Screen pass.
- **Without the list pool**, device allocation is: `abuf` 658 MiB, `tile` 627, `tiler` 320, `tilec` 154 at 1080p;
  2,527 / 2,401 / 1,179 / 513 at 4K.
- **Lists.** The one-pass modes at K = 1 use 100.6 MiB of nodes at 1080p and 393.7 at 4K where the per-sample
  A-buffer uses 147.7 and 577.3: one fragment per sample never leaves the tile. The default pool (256 MiB, or 128
  bytes per pixel) is 2.5 times that; 1.2 times is what the stripes need (section 4.4), the rest is margin, and a
  frame that exceeds it is redone in bands, not lost.

## 5. Correctness

`tools/tile_battery.sh`, Metal debug layer on, final code, **identical results on the M1 Max and the M2 Pro**:

- **Fixtures**: 222 fixture checks pass, none fails (the six closed-form fixtures, `f12` included with its entity ids
  and depth complexity 12/12, for `tile`, `tiler`, `tilec` in 11 configurations: defaults; K = 2; K = 3; K = 3 with
  nearest-K; nearest-K; K = 1 with a 64 MiB pool, which takes 16 bands and 4 retries; nodes of 2, 4 and 8
  fragments; 1 and 256 stripes; plus `tilec --tile-stored`, both one-pass modes with nearest-even rounding, and the
  guarded per-pixel A-buffer). `f12` forces overflow in every one of them: 12 fragments on a sample against K <= 3.
- **W-3d frame 60, one step, 1080p** (12 fragments on a sample at most), 30 tile runs = 3 techniques x 10
  configurations (defaults, K = 1, 3, 5, K = 2 nearest, K = 1 with a 48 MiB pool = 16 bands and 4 retries, nodes of
  4 fragments, nodes of 8 with K = 3, 1 and 256 stripes):
  - against `peel` (hash `f6858730efc99f74`): 39,777 pixels (1.92%) differ, every one by exactly one 8-bit code, none
    by more; entity ids identical; the float (O3, W3) differs in 856 values by at most 0.00049. This is the
    first round's A-buffer-against-peeling difference (peeling blends twelve times through half-float targets).
  - against `abuf` (hash `7b4b6f29616e0cbe`): **0 pixels differ, the float resolve targets are identical, entity
    hash equal (`8763f1998ffa9d88`)**, in all 30 runs and also for `tilec --tile-stored` and the guarded `abufpix`.
    Unresolved pixels 92,269 in each (peel: 92,798).
- **Same-host bit identity**: frame 60 rendered five times with each of the three techniques: one hash.
- Frame 60 with 8 shutter steps (14 fragments on a sample) and frame 0: image and entity hashes equal `abuf`'s
  (`27b7384fd37c4018` / `d1b171bf67127882`, `30eb85e5fbc92793` / `850f9a3c300ad9c8`).
- **Every frame of the timed matrix** (`tools/tile_hashes.py` on the statistics file; these runs have validation
  off): 27 (size, steps, frame) combinations at 1080p and 4K with 1 and 8 steps, up to 17 fragments on a sample;
  in each, every tile configuration that was timed (the three techniques and all variants of section 4) and the
  guarded per-pixel A-buffer have the A-buffer's image and entity hash. 0 failing on either machine.
- **Backend errors: 0 in all 98 runs** of the battery on each machine.

So K, the eviction policy, the node size, the stripe count, the pool size and the band count change no output bit.

## 6. How the shading stayed single-source

Slang has no `[[color(n)]]` inputs, raster order groups, imageblocks or tile kernels, so the entry points of the pass
are hand-written MSL. They contain storage and plumbing only: the attachment structs, the list append, the sort, the
kernel's loop over samples. Everything radiometric or geometric is Slang and compiled by `build_shaders.py` like every
other shader:

- `shaders/tile_shared.slang` exports `[noinline]` functions over scalars and vectors: the depth plane and the
  per-sample depth (`DepthPlane` of `scene.slang`), the shaded translucent fragment and its key (`shadeFragment`,
  the Slug text path included), the opaque fragment, the draw-table lookup, the under operator, the per-sample 3D
  resolve, the resolved (O3, W3) and S3, the unresolved-sample words, and the Screen composite. It has a dummy
  entry point (`fsTileShared`) so that Slang emits them.
- The step reads the emitted `metal/fsTileShared.metal`, appends its MSL and calls the functions by their emitted
  names (`tileTranslucent_0(..., &kc)` with `KernelContext_0 kc; kc.gScene_0 = gScene`). `vsMesh` is the Slang
  vertex shader itself; its outputs are matched by their `user(...)` names.
- Rules this needs from the Slang side: exported functions take and return scalars and vectors only (Slang passes
  structs by pointer and renames fields), are `[noinline]`, have names unique in the module, and those called from
  the kernel take no derivative and do not discard.

Two caveats. The 3D resolve and the composite in `tile_shared.slang` restate `resolve.slang` and `screen_core.slang`
over arguments instead of textures; I did not refactor those two shared files into one source (other workstreams edit
them), so today the two copies are held together by the battery, which requires bit-identical frames. Production
should move the arithmetic into functions both include. And the pass depends on Slang's emitted names (`_0` suffix,
`KernelContext_0`); the `msl-cross` shader variant (SPIRV-Cross output) names things differently, so the tile step
needs the Slang-direct `metal` variant (the cross variant was not tried).

## 7. The seam: what a per-backend pass needs from the RHI

`rhi/metal/rhi_mtl4_native.h` is the whole of it (12 functions); the renderer proper stays on `rhi.h` and sees the
step as `renderer/tile_step.h`. A production RHI needs to offer:

1. **A native pass between two RHI passes on the same command encoder**: the encoder's native command buffer
   (`commandBuffer(CommandEncoder*)`), with the rule that the RHI's own pass state does not leak into it.
2. **The native objects behind RHI handles**: device, compiler, texture, buffer, the GPU address of a bind group's
   argument buffer, the library and entry-point name of an RHI shader module (to reuse a Slang vertex shader), and
   the argument-table slot the backend uses for vertex buffer n.
3. **Residency for natively created resources** (`makeResident`), committed before the next submit; memoryless
   textures excluded.
4. **The barrier contract in both directions.** The native pass opens its encoder with the backend's consumer
   barrier (`barrierStages()` as the "after" stages), and the backend's own barriers must name every stage a native
   pass can write from. This needed a change in the backend: tile kernels write from `MTLStageTile`, which the
   writer mask did not include. Workstream `rhi-caps` is reworking barrier stage masks: the mask must keep `Tile`.
5. **Error accounting** (`reportError`) so native failures count toward the zero-error gate.
6. **Usage for kernel-written textures**: textures a tile kernel writes are created with storage (shader-write)
   usage through the ordinary RHI descriptor.
7. Not needed: any RHI concept of imageblocks, tile shaders or memoryless storage. The step creates its memoryless
   attachments, pipelines and argument table itself, which is the point of a per-backend pass.

What the renderer had to change to host it: its frame loop for the one-pass modes (one pass per shutter step, the
band retry around the whole frame because accumulation happens inside the pass), and target creation (no stored 4x
targets in those modes).

## 8. Side finding for the A-buffer workstream

The first round could not explain why the per-pixel A-buffer (`abufpix`) brought nothing on the M1. The probe does:
on Apple GPUs a fragment function's device-memory writes run once per covered sample under multisampling, whatever
the function asks for, so `fsABuildPixel` inserts four identical nodes for a fully covered pixel (the resolve's
duplicate removal hides it). `shaders/abuffer_once.slang` (`S3_EXP_ABUF_ONCE=1 --technique abufpix`) returns before
the insertion unless `SV_SampleIndex == firstbitlow(SV_Coverage)`. Same frames (hash equal to `abuf`, fixtures pass);
nodes on the 12-layer fixture 26,905,600 -> 6,735,280, on W-3d frame 60 7,482,660 -> 3,869,596 (the L4's count).
It is listed in the tables as `abufpix1`. On a GPU that does not hoist, the sample-index input would make the whole
function per-sample, so this is a Metal-only variant.

A second thing that probably applies to the A-buffer on every backend, not tested there: its node allocation is one
atomic counter. Section 4.4 shows what that costs the tile technique on the M1 Max.

## 9. What failed, and why

- **Explicit imageblocks** for the lists: 32 bytes per sample at 4x is one fragment and nothing else, and they cannot
  be combined with colour attachments. Dropped for implicit.
- **Per-pixel lists in tile memory**: impossible with framebuffer fetch (a fragment sees its own sample only).
- **K = 2, 3 with 32x16 tiles**: garbage or GPU error (section 3). Fixed by the tile-size rule.
- **Bit-identity with the A-buffer, first attempt**: 62,425 pixels one code off. Cause: attachment store truncates,
  shader cast rounds to nearest (section 2). Fixed with `tileStoredHalf`.
- **Large K as the default** (K = 5 and 7, the first design): slower than small K everywhere, and on the M2 Pro there
  is a cliff above 64 bytes per sample (`tiler` W-3d 1080p: K = 3 10.3 ms, K = 4 16.9, K = 5 21.2, K = 7 29.2,
  measured before blocks and stripes existed).
- **Striping the allocator by pixel** instead of by tile: 40 to 59 ms on the 12-layer fixture where no striping
  takes 18 (M1 Max, nodes of 4): the counters then never stay in a core's cache.
- **A lock-free chunk allocator** (stripes draw chunks from a global counter on demand, which would remove the
  static stripes' pool headroom) was designed and not built. If fragments of a batch execute in lockstep, as I
  assume, then when a chunk fills every fragment of the batch sees it full at once and each would take a new chunk;
  the allocator needs a claim-then-install protocol with a bounded spin, which I judged too much for the time left.
- **Hot/cold tiering** (a mid-pass kernel that moves full slots out) and **hardware early Z** against the rasterizer's
  depth: not built; the second would break bit-identity with the reference, which orders by the shader-computed
  depth plane.

## 10. Not done, not verified

- No L4 or Vulkan work: this workstream is Apple-only by brief.
- `--s1-overlay` (S1's Tier-0 overlay) with the tile techniques: `tilec`'s kernel composites the first-round overlay
  targets only; `tiler` goes through the ordinary Screen pass and should work with it, untested.
- The resolved opaque depth target (`depth`, written by `resolve3d`) is not produced by the one-pass modes; nothing
  in the spike reads it.
- K is not chosen automatically; the stripe count and block size were tuned on two machines and two workloads only.
- Apple9 and later (256 KB of tile memory, per the feature tables) were not available: K above 7, or 32x16 tiles
  with more bytes per sample, are unmeasured there.
- M1 Max timings were taken on a loaded machine; treat them as provisional. Its `hoist` probe ratios are noisy for
  the same reason.
- Against `peel`, only frame 60 at 1080p was compared pixel by pixel. On the other 26 frames of the matrix the tile
  techniques were compared with `abuf` (identical hashes), not with `peel` directly, and those runs had validation
  off.
- The `msl-cross` shader variant was not tried with the tile step and is not expected to work (section 6).
- Partial renders: whether the driver ever stores memoryless attachments under memory pressure (a partial render)
  was not provoked; none of the runs showed it in `currentAllocatedSize` or in the results.

## 11. Reproducing

```
# build (Mac), from the worktree
S3_OUT=out-apple-tile S3_BUILD=build-apple-tile S3_SHADER_ARGS="--only spirv,metal" spikes/s3/tools/mac.sh true
# build on the M2 Pro and run a command there (in ~/s3-apple-tile; w3d.bin copied there once)
S3_OUT=out-apple-tile spikes/s3/tools/mini.sh '<command>'

# correctness battery (debug layer on; about 90 s)
cd ~/.local/share/palladion-s3 && <worktree>/spikes/s3/tools/tile_battery.sh ./build-apple-tile/s3 out-apple-tile apple-tile/runs
#   on the M2 Pro: src/tools/tile_battery.sh ./build/s3 out runs

# timed matrix (each run holds the lock; first repeat discarded)
LOCK=~/.local/share/palladion-spikes/measure <worktree>/spikes/s3/tools/tile_timing.sh ./build-apple-tile/s3 out-apple-tile stats.jsonl
#   on the M2 Pro: LOCK=$HOME/locks/measure src/tools/tile_timing.sh ./build/s3 out stats.jsonl
# variants: a block list and a configuration list, e.g.
LOCK=... tile_timing.sh <bin> <shaders> stats.jsonl w1080s1,f12 "tilec-k3:tilec:--tile-k,3 tilec-near:tilec:--tile-nearest tilec-s1:tilec:--tile-stripes,1"

# one frame, by hand
./build-apple-tile/s3 render --backend metal --shader-dir out-apple-tile --list w3d.bin --technique tilec --steps 1 --frames 60:1:1
# capability probe
clang++ -std=c++20 -fobjc-arc -O1 spikes/s3/app/tile_probe.mm -framework Metal -framework Foundation -o tile_probe
MTL_DEBUG_LAYER=1 ./tile_probe facts | implicit <attachments> <samples> [tile] | explicit <bytes> <samples> [tile] [attachments] | depthkill | rate | numcolors | hoist | halfround
```

Environment knobs of the step: `S3_TILE_DUMP_MSL=<file>` (the assembled MSL), `S3_TILE_ROUND_NEAREST=1`,
`S3_TILE_WIDTH=<n>` (force the tile width), `S3_TILE_STRIPE_FILL=1` (prints how evenly the stripes filled);
fixtures: `S3_FIX_TILE_K`, `S3_FIX_TILE_BLOCK`, `S3_FIX_TILE_STRIPES`, `S3_FIX_TILE_NEAREST`, `S3_FIX_TILE_STORED`.

Raw outputs behind the tables (run logs, per-frame statistics, battery logs): `~/.local/share/palladion-s3/apple-tile/`
on the Mac, `~/s3-apple-tile/` on the M2 Pro. They are scratch and may be deleted once the branch is merged.

Packages installed: none (cmake and ninja were already in `/opt/homebrew/bin` on the M2 Pro).
