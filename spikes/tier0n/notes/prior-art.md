# Prior art (research summary, 2026-12-11)

Gathered by a research agent from primary sources where it could (repositories, issues, design documents,
the paper, author posts); items it could not verify are marked. Not re-checked by the lead line by line:
treat figures as the sources' own, mostly informal.

- **No shipped conflation-free GPU strip generator exists.** Vello's plan for one (linebender/vello issue
  #1953, 2026-09-25: tile, sort, strip-allocate scan, MSAA render, seam join; pixel state of two colours plus a
  16-bit mask, which fails at three or more colours) has no code; its sparse prototype's coverage is a stub.
  CPU groundwork (`make_tiles_msaa`, PRs #1293/#1319) has no consumer as of 2026-12-11.
- **Vello compute** (now `research/` after the Sept 2026 restructure; `vello_hybrid` became `vello_gpu`):
  flatten -> binning (256 px bins) -> tile_alloc (16x16 tiles) -> path_count (one thread per line, atomic +-1
  into tile backdrop at top-edge crossings) -> backdrop (prefix sum along tile rows) -> coarse (per-tile
  command lists) -> path_tiling -> fine. AA: analytic area, or MSAA8/16 from a 32x32 quantised mask LUT;
  either way per-path alpha then blend, so it conflates. Memory: bump counters with a `failed` mask, writes
  predicated on capacity, counters keep counting; the readback-and-retry loop (#175) was never shipped
  (#366: blocking readback unacceptable for WebGPU/UI; #2111, 2026-11-27: ptcl overflow silently draws a wrong
  frame). Offline rendering does not share Vello's latency constraint: a retry at the hand-off is affordable.
  Bottlenecks named by the authors: atomics in path_count/backdrop, coarse, backdrop in simple scenes (#670).
- **Sparse strips design documents** (Levien: "Sparse strips", "Scanline meets Vello", "Potato" draft
  2025-01-26): flatten, 4x4 tiles, sort by (path, y, x), scan to allocate strips and coarse winding, Li-style
  merge per 1x4 column. Their hybrid AA (analytic mean winding, exact when sample windings in a pixel differ by
  at most 1, else resolve samples; singletons skip samples) is close to production's hybrid64 rule. Estimates
  only (FidelityFX-style sort about 0.7 G keys/s on M1 Max). `vello_gpu`: CPU strips with u8 analytic alpha,
  GPU instanced quads with hardware blending (conflating); coarse rasterisation moved off the CPU path
  (PR #1759) because its overhead cancelled the GPU benefit. No published timings found.
- **Li, Hou, Zhou et al., SIGGRAPH Asia 2016** ("Efficient GPU Path Rendering Using Scanline
  Rasterization"): per-curve threads cut monotone pieces at pixel grid lines into boundary fragments,
  segmented sort by (path, y, x), merge; a comb sample pattern lets one prefix sum per scanline give every
  sample's winding; sample bits from a 256x256 LUT (approximate: 95% of fragments exact, worst 4 wrong samples
  at 32x); final drawing with hardware MSAA (8x/32x), so no conflation between paths. GTX 980: about 2.5x
  NV_path_rendering at UHD; Paris-30k 82 fps at 1096x1060. Sorting is the one superlinear step.
- **Rive** (rive-runtime): triangle patches with an AA ramp accumulate signed fractional coverage in pixel
  local storage; modes rasterOrdering (Metal raster order groups, memoryless attachments), atomics (32-bit
  word: path id plus 6:11 fixed-point coverage, a path resolved when the next path's first fragment arrives),
  clockwise (Vulkan pixel interlock), MSAA fallback. Per-path alpha, so abutting paths leak. Apple silicon is
  its sweet spot; serialisation costs more elsewhere (Levien, HN 2024-03-20). No NVIDIA/L4 figures found.
- **Skia Graphite**: path strategies include Vello compute MSAA8/16 and a new CPU sparse-strips MSAA8 (8x8
  tiles, 8 subsamples, 64x64 LUT, collapsed to u8 alpha), both off by default; tessellation plus atlas is the
  default. NV_path_rendering dropped in M91.
- **Pathfinder 3**: CPU or compute tiling, exact trapezoid area coverage, per-path alpha (conflates).
- **Apple tile shading for vector rendering**: no renderer found that uses imageblocks/tile shaders for paths.

What it means here: production's hybrid64 is already where Vello and Skia are converging, and is stricter (exact
per-sample side-of-edge tests, no LUT, conflation-free compositing). A GPU strip generator meeting these
properties would be new; the risk is in its exactness and determinism engineering, not in throughput.
