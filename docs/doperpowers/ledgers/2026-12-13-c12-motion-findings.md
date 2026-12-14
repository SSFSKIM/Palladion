# C12: moving overlays and moving translucent geometry

**Prioritize ordered composition and sparse overlays even when the view cannot be reused.** With a moving title over static geometry at 4K, rendering a fresh view and picking IDs every frame took 72.2 → 28.3 ms on the mini and 51.3 → 17.9 ms on the L4. With moving translucent geometry, eight views still had to be made. The applicable subset saved 9% and 14% of render time.

This tests physical choices **inside the existing frame renderer** on W-3d. It is neither the synthetic graph check nor a C12 port. It measures snapshot-to-finished-frame latency and synchronous colour-plus-ID readback, not package evaluation, concurrent frames, encoding or throughput through a sink. The N4/N5 three-way comparison remains open. No renderer default changes.

## Native measurements

Each cell is **GPU / render / through readback**, medians in ms. Render starts just before `FrameRenderer::render` and ends when it returns, including CPU preparation, submission and waiting. The GPU interval is the frame's timestamp pair, not per-pass brackets. The last figure starts at the same point as render and ends after `read` has copied both full planes into host vectors. These are nested intervals, not costs to add.

### Moving overlay, fresh IDs (the conservative N4 target)

Render the 3D view once per frame, never across frames. Vary the entity numbers of the meshes and cards each frame without changing their appearance. The production and optimized runs both regenerate the complete picture and ID plane. The variants combine eight composites over that one view into one dispatch (fold), compact the overlay (tiles) and schedule CPU strip work across steps (tasks). The 4K render ranges for production → all three: mini 71.59–73.36 → 28.25–28.70 ms; L4 50.76–51.83 → 17.23–19.39 ms.

| Fresh 3D and IDs | mini 1080p | mini 4K | L4 1080p | L4 4K |
|---|---:|---:|---:|---:|
| production | 19.497 / 23.001 / 23.815 | 67.238 / 72.172 / 75.091 | 10.704 / 16.711 / 22.193 | 41.266 / 51.274 / 108.969 |
| fresh + fold | 10.953 / 14.467 / 15.270 | 33.396 / 38.210 / 40.958 | 4.716 / 10.598 / 15.919 | 18.234 / 28.373 / 86.255 |
| fresh + fold + tiles | 9.061 / 12.676 / 13.496 | 25.567 / 30.444 / 33.204 | 2.705 / 8.707 / 14.060 | 9.228 / 19.444 / 77.315 |
| fresh + fold + tiles + tasks | 9.053 / 10.879 / 11.714 | 25.567 / 28.306 / 31.058 | 2.659 / 6.169 / 11.448 | 9.882 / 17.864 / 75.481 |

An ID-only edit on the first frame left the colour hash and all RGBA bytes unchanged while changing the ID plane (4,628,400 visible 3D pixels at 4K on each host). Every subsequent reference also contained current 3D IDs and no stale ones. This is why **none of the retain rows below should be budgeted as a C12 picking latency**. A still backdrop with no demand for IDs is a natural reuse candidate; colour-only timing is not measured here.

### Fixed numbering: how much reuse buys, and what survives moving geometry

At 4K, retaining a static view alone removed 19 ms of 72 on the mini and 9 ms of 52 on the L4. With fold, tiles and tasks, the same frames took 9.7 and 9.0 ms, without depending on any previous final picture. Reusing untouched parts of a completed target too brought them to 3.9 and 8.1 ms. The moving case never reuses a view or target. Compare each experiment against its own production row.

| Motion | Configuration | mini 1080p | mini 4K | L4 1080p | L4 4K |
|---|---|---:|---:|---:|---:|
| static 3D | production | 19.557 / 23.119 / 23.965 | 66.973 / 71.716 / 74.597 | 10.712 / 17.061 / 23.028 | 41.344 / 51.797 / 110.608 |
| static 3D | retain | 12.454 / 15.788 / 16.734 | 48.586 / 53.152 / 55.880 | 8.383 / 14.345 / 19.913 | 33.167 / 42.902 / 101.337 |
| static 3D | retain + fold | 3.854 / 7.211 / 8.066 | 14.732 / 19.359 / 22.177 | 2.381 / 8.114 / 13.520 | 9.496 / 19.407 / 78.256 |
| static 3D | retain + fold + tiles | 1.934 / 5.310 / 6.181 | 7.110 / 11.789 / 14.559 | 0.215 / 5.987 / 11.332 | 1.166 / 11.389 / 70.216 |
| static 3D | retain + fold + tiles + tasks | 1.933 / 3.595 / 4.420 | 7.098 / 9.658 / 12.448 | 0.215 / 3.503 / 8.870 | 1.140 / 8.960 / 67.405 |
| static 3D | retain + fold + tiles + damage | 0.395 / 3.723 / 4.573 | 1.322 / 6.023 / 8.988 | 0.072 / 5.813 / 11.190 | 0.312 / 10.442 / 69.207 |
| static 3D | retain + fold + tiles + damage + tasks | 0.394 / 2.023 / 2.880 | 1.318 / 3.915 / 6.874 | 0.072 / 3.393 / 8.845 | 0.289 / 8.106 / 66.592 |
| moving 3D | production | 70.218 / 73.872 / 74.672 | 197.887 / 203.141 / 206.191 | 27.252 / 34.449 / 40.262 | 100.114 / 111.044 / 169.552 |
| moving 3D | tiles | 66.046 / 70.018 / 70.829 | 181.219 / 186.557 / 189.454 | 24.408 / 31.413 / 37.017 | 86.408 / 97.704 / 155.906 |
| moving 3D | tiles + tasks | 65.949 / 68.235 / 69.077 | 180.964 / 184.022 / 186.996 | 24.148 / 28.740 / 34.337 | 86.299 / 95.288 / 153.611 |

At 4K the production overlay allocation alone was **1,024 MiB** per slot; tiles used **64 MiB** on both devices (256 → 16 MiB at 1080p). These are real buffer capacities after allocator rounding, not total VRAM. Fold also removes the three full-resolution float4 run buffers (379.7 MiB at 4K). The moving case keeps those buffers and uses the renderer's existing single reused set of 3D outputs. No gain here is credited to the graph allocator.

The 4K render ranges for production → the combined path: static mini 71.49–72.10 → 3.69–4.05 ms, L4 51.03–52.08 → 7.87–8.21; moving mini 202.22–204.65 → 183.32–185.10, L4 110.57–111.47 → 94.91–96.26. These are within-run ranges, not confidence intervals across machines or days. Do not rank near-ties. The L4's synchronous transfer and CPU copy of two 4K planes cost about 59 ms even when rendering took only 8 ms; this is not a measure of the hardware encoder path. For interactive feedback, measure GPU-side sheet reduction and on-demand picking before pulling full planes across.

## What changed per arm

- **Production:** existing Tier 0 strips and resolve, Tier 1 Metal tile transparency or Vulkan A-buffer, AgX, 4× MSAA, eight shutter steps, colour and entity IDs. The static case already renders just one 3D view **within** each frame but runs eight composites.
- **Retain:** keep the last successfully completed 3D output across frames of one renderer with fixed resources and preset, checking canonical view and Tier 1 section hashes. This includes the unresolved sample store, not a flattened RGB backdrop. Measured hits issue zero 3D passes. This spike uses a fixed scene with fixed entity assignments; the colour key is not a production ID cache key.
- **Fold:** one dispatch over the retained view and the eight overlay records per pixel. Weight unresolved samples by that step's coverage, add in order and close runs on changes of the packed overlay record. No substitution of one sample for a repeated sum. The eight overlay steps are still built; this does not fuse arbitrary geometry or require eliding the stored view.
- **Tiles:** keep a 64×4 tile if any shutter step has a command there. Resolve it on every step, including transparent steps, and treat missing tiles as transparent with no overlay ID. This bundles compact storage, less dispatch work and skipped reads/writes (including closed-run traffic outside the overlay on moving 3D); the experiment does not attribute the saving to packing alone.
- **Damage:** for a valid, exclusively owned prior colour and ID target under the same view, recomposite the union of the previous and current overlay footprints, restoring the backdrop where the overlay moved away. A full-grid dispatch exits early outside that union. Tested with one slot; no proof for concurrent readers or changing view/ID assignments.
- **Tasks:** the same CPU pool (10 threads on mini, 16 on L4) schedules one serial strip builder per shutter step instead of parallelizing within each step in sequence. This is evidence for the port of today's renderer, not a reason to retain CPU strips in N5.

## Implications for the port (advisory)

1. Keep a complete current-frame path that never depends on history. Start with the sparse overlay plus folded composite for a retained backdrop. A sparse form is private to compatible readers; preserve any requested dense output or capture. Include the support of filters and sample footprints and keep a dense option for high occupancy. The 16× storage ratio belongs to this particular title, not arbitrary scenes.
2. Treat a prior final target as an optional optimization, never an input to the frame key. Only reuse it with proven identical dependencies for every untouched pixel, correct ownership and a successful completion. Do not publish or reuse prior entity IDs under a colour hash: N3 IDs are frame-local. Rebuild them for the requested frame, or establish an independently permitted exact strategy before counting this arm. Measure this separately on Apple, where the additional gain is substantial. Check slot rotation, evictions, retry, nonsequential seeks, disappearing overlays and ID-only edits against the full path.
3. When the view changes every step, target the cost of generating and resolving transparency next. Keep all eight contributions. Compare a resolve feeding the ordered accumulator against the stored result per backend, preserving half rounding, coverage and run boundaries. Avoid making the hot static path a prerequisite for the moving one.

## Reproduction and limits

[Experiment only, 95365e37e](https://github.com/SSFSKIM/Palladion/tree/95365e37e50e8efba5728e176ce4145f318ab6cc) on `spike/c12-w3d-shutter`, based on `7d366b729`. Build the release target `pld-motion`. Run without arguments under native validation (Metal debug and shader validation; Vulkan Khronos validation), then `tools/measure build/release/bin/pld-motion time` inside a timed gate hold on each native host, validation off. The spike is deliberately not a shipping implementation of the public frame/capture interfaces.

W-3d's title and translucent panel move across the geometry; its progress bar grows. In the first case the camera, cards and mesh transforms are frozen at frame 37. In the second the same overlay moves over the normal orbit and moving geometry (eight translucent draws, 982,336 translucent triangles; up to 15 layers observed on the first measured 4K frame). The harness checks view identity, pass counts and that consecutive reference pictures and ID planes actually differ. These cases do not cover dense overlays or many-instance material workloads.

Validation used 640×360. Timings used 1920×1080 and 3840×2160, one slot, two blocks in opposite arm order, two warm-ups per arm per block then frames 34–41, 16 samples per arm and size. Snapshots and independent production references were prepared outside timing so all timed CPU outputs have the same lifetime. Every warm-up and measured frame compared equal to the same-device reference in every RGBA8 byte and uint32 ID. No measured retries or counted device errors. The check is not cross-device equality.

Fixed-numbering gate holds (UTC, 2026-12-14): validation `20261214-010929-hold-c12-advisor-stream-66475` (L4), `20261214-011055-hold-c12-advisor-stream-67579` (mini); timed `20261214-010956-hold-c12-advisor-stream-66711` (L4, uptime token recorded in its log, load 0.56) and `20261214-011113-hold-c12-advisor-stream-67747` (mini, load 1.97). All comparisons for each device are within its single timed hold.

Fresh-ID control: [9151eaaaa](https://github.com/SSFSKIM/Palladion/tree/9151eaaaa0dce1058cc1ea2e4eb4af41f8cf0745), same branch, protocol and checks, with `pld-motion ids` for validation and `pld-motion ids time` for timing. Validation holds `20261214-011619-hold-c12-advisor-stream-70930` (L4) and `20261214-011712-hold-c12-advisor-stream-71282` (mini); timed `20261214-011645-hold-c12-advisor-stream-71093` (L4, same uptime token, load 0.38) and `20261214-011723-hold-c12-advisor-stream-71425` (mini, load 2.26).

## Direct accumulation on moving geometry (follow-up)

**This wins over the optimized control on both devices.** For the six middle steps of an eight-step shutter, the Vulkan compute resolve and the Metal tile kernel add directly to the open shutter sum wherever no step has an overlay command. There is only one run there. At an edge use the four packed samples in order with weight ¼, not the half-rounded summary. For occupied tiles keep the sample store and run the existing composite over a compact list, preserving every change in per-sample coverage. The first and last steps stay full-frame to initialize sums and IDs and to close runs with the original view transform. There are still eight geometry steps and eight composite dispatches, six of the latter sparse. This skips traffic, not allocations. Not for captures or separate readers of the skipped outputs.

Same moving W-3d protocol and units as above (GPU / render / through readback in ms); compare within these holds only. The control has the same sparse overlay and parallel preparation. At 4K, direct accumulation saved a further 8.5% of render time on the mini and 8.8% on the L4 over that control. It does not remove the cost of building and sorting the lists.

| Path | mini 1080p | mini 4K | L4 1080p | L4 4K |
|---|---:|---:|---:|---:|
| production | 70.268 / 74.027 / 74.860 | 199.039 / 204.290 / 207.269 | 27.082 / 34.257 / 40.199 | 100.553 / 111.480 / 170.050 |
| tiles + tasks | 66.050 / 68.307 / 69.103 | 181.516 / 184.607 / 187.491 | 23.828 / 28.405 / 34.057 | 86.509 / 95.531 / 153.900 |
| direct | 62.086 / 64.261 / 65.083 | 165.862 / 168.972 / 172.022 | 22.459 / 27.032 / 32.631 | 78.153 / 87.146 / 146.020 |

[Experiment, 3afe97a90](https://github.com/SSFSKIM/Palladion/tree/3afe97a9012a13033e51a43dd4dc65fed0ad1982) on `spike/c12-direct-resolve`; L4 built at `cf8008de5` (only Metal changed after). `pld-motion direct` under validation forces the direct arm to overflow on its first frame and checks that replay succeeds. `pld-motion direct time` under the measurement lock had no retries. Same-device RGBA and IDs matched exactly, including warm-ups and retry. Validation holds `20261214-013454-hold-c12-advisor-stream-78460` (L4), `20261214-013615-hold-c12-advisor-stream-79191` (mini); timed `20261214-013647-hold-c12-advisor-stream-79476` (L4, uptime token in log, load 0.80), `20261214-013713-hold-c12-advisor-stream-79654` (mini, load 2.34).
