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

## What can cross shutter samples? Camera, object and light edits

**Reuse resolved regions for local object motion, not for a camera orbit. For relighting, separate visibility from radiance.** A single moving translucent torus saved 22–23% of 4K render time on both GPUs with a conservative rectangle. Four movers saved about 15%. These are within-frame savings on the RHI renderer with [#353](https://github.com/SSFSKIM/Palladion/pull/353), not the earlier direct-accumulation branch, and not additive with its figures.

W-3d, 4× MSAA, eight shutter steps at 60 fps and a half-frame shutter. Frames 0, 17, …, 119 start from their own ordinary first step, identical across cases. Within each frame hold cards (including the sphere label), screen overlay, materials and everything except the named input. Objects = the sphere, torus, saddle and band. Light = one directional light ramping from 3 to 3.875 lux in 0.125 increments; **experimental step uniforms**, not a new snapshot feature. The ordinary snapshot has one light set, and without this change would collapse the light case to one 3D step. No shadows, interreflection or textured material workload.

### Opportunity measured before reuse

For each later step compare the four sorted sample stacks at the same pixel against step zero. **Estimated matches, percent**, at 1080p across 116,121,600 pixel comparisons per case. First four columns exclude pixels empty at both steps (~69 million occupied pairs per case). Order is the draw/sub-element sequence and count, not primitive or barycentric identity. Visibility adds translucent depths and the exported opaque depth (sample 0 only); colour adds packed layer colours to order, independently of depth. Both requires all three. Layers weights matching pixels by their later accepted layer count across samples. Clean 16×16 tiles have no mismatch, including empty tiles. Rounded results for both devices (L4 / mini where different).

| Change | Order | Visibility | Colour | Both | Layers | Clean tiles |
|---|---:|---:|---:|---:|---:|---:|
| Camera | 96.40 | 1.10 / 1.11 | 32.17 | 0.66 | 0.29 | 38.15 |
| Four objects | 98.53 | 76.54 | 79.37 | 76.54 | 50.92 | 84.81 |
| Torus | 98.95 | 84.08 | 85.58 | 84.08 | 60.02 | 89.59 |
| Light intensity | 100 | 100 | 2.83 | 2.83 | 1.68 | 40.32 |

Diagnostic-only GPU fingerprints after duplicate coalescing can collide. They describe what matched, not what can safely be skipped. The eight ramp steps at 640×360 matched independent held renders of their respective light values in every fingerprint and exported depth. Accepted layers count sample contributions, not fragment shader invocations. Four moving objects concentrate in high-overlap regions: the 76.54% match covers only 50.92% of the layer work by this measure.

The warm mesh cache already shares vertex and index uploads. Of 993,444 mesh triangles (excluding cards), 66.1% keep their model transform with four movers and 85.2% with just the torus, by the generator's grid counts. Camera and light edits keep all models, but camera motion changes their projections. CPU Tier-1 preparation includes cards, matrices and cache lookups. It is small here; these 13 mesh draws do not establish the cost for thousands of instances.

### Full redraw control

Medians in ms. 1080p and 4K columns are **GPU / render** excluding readback. Last two columns are 4K: CPU time inside Tier1Pass::prepare and GPU Step3D summed over the frame (separate bracketed run; brackets serialize Metal passes). Held means one 3D view but eight composites. Ambient is the camera case without the directional light: an image-changing cost probe, not a valid optimization or a pure shading timer.

| Device | Change | 1080p | 4K | Prepare | Step3D |
|---|---|---:|---:|---:|---:|
| mini | Held | 17.46 / 18.27 | 57.43 / 58.61 | 0.038 | 18.84 |
| mini | Camera | 71.07 / 72.78 | 190.91 / 192.85 | 0.130 | 151.79 |
| mini | Four objects | 68.34 / 69.95 | 191.53 / 193.50 | 0.142 | 149.40 |
| mini | Torus | 68.19 / 69.76 | 188.30 / 190.29 | 0.126 | 149.39 |
| mini | Light intensity | 68.18 / 69.80 | 188.45 / 190.37 | 0.127 | 149.31 |
| mini | Ambient | 62.17 / 63.79 | 171.33 / 173.17 | 0.127 | 131.96 |
| L4 | Held | 8.85 / 10.06 | 33.48 / 35.06 | 0.126 | 8.40 |
| L4 | Camera | 26.31 / 28.35 | 93.61 / 96.61 | 0.516 | 68.30 |
| L4 | Four objects | 26.78 / 28.79 | 92.60 / 95.28 | 0.523 | 68.35 |
| L4 | Torus | 26.64 / 28.91 | 94.10 / 96.99 | 0.534 | 69.75 |
| L4 | Light intensity | 26.71 / 28.74 | 93.58 / 96.43 | 0.526 | 70.42 |
| L4 | Ambient | 25.47 / 27.51 | 91.36 / 93.95 | 0.504 | 69.02 |

### Actual object reuse, paired with full redraw

Render step zero completely. Project cached mesh bounds at **all** poses and round their union outward to a common tile-aligned rectangle. In steps 1–7 scissor the scene, including static occluders, to that rectangle and write the resolve only there. Save the first step's unresolved-sample counter on GPU and restart later steps at that offset so the untouched edges still reference their original samples. Rebuild from zero on retry. No previous frame, previous ID plane or fingerprint test. All draws still issue, and all eight composites still run full-screen.

| Device | Change | 1080p render full → reuse | 4K render full → reuse | 4K GPU full → reuse | 4K Step3D full → reuse |
|---|---|---:|---:|---:|---:|
| mini | Four objects | 70.30 → 62.36 | 190.74 → 163.02 | 188.76 → 161.49 | 149.89 → 122.41 |
| mini | Torus | 69.74 → 57.91 | 191.68 → 148.54 | 189.85 → 146.66 | 149.86 → 107.46 |
| L4 | Four objects | 27.76 → 23.85 | 94.63 → 80.67 | 91.61 → 77.55 | 67.87 → 52.69 |
| L4 | Torus | 27.67 → 22.02 | 94.76 → 72.51 | 91.84 → 69.63 | 68.57 → 46.24 |

The median 4K rectangle covered 30.81% for four objects and 21.40% for the torus. For four movers, bounds increased 4K prepare by 0.040 ms on mini and 0.152 ms on L4. L4's bracketed 4K build went 28.71 → 24.34 ms and resolve 34.08 → 24.90 ms. Metal's combined tile pass went 147.57 → 120.87 ms. The preserved store prefix grew reported Tier-1 allocations by up to 6.9 MiB at 1080p; at 4K it fit the existing capacity. Neither result measures total peak VRAM.

**Provisional direction for N4.** Prefer a damage-aware physical variant when changed draws have bounded local effects. Require a conservative screen influence bound (including old positions, coverage and filter support), otherwise redraw. This spike uses single-band W-3d with a scene-specific numerical pad; broader cameras, deformation, shadows and secondary effects need their own coverage argument. Next compare disjoint dirty tiles and skipping repeated composition outside them, preserving ordered arithmetic. For camera motion share world-space data, not a reprojected answer. For lighting-only changes test sorting visibility once and evaluating the eight light states on those fragments before resolve; preserve per-step rounding and coincident colour winners. Measure storage traffic against recomputation, especially on tile GPUs. No relighting speedup is claimed.

### Reproduce

Use the following commits on [spike/c12-shutter-reuse](https://github.com/SSFSKIM/Palladion/tree/d5841ec5b41340899f2d8c5c7d5f48eab09d0b0f) separately. Build release target `pld-upstream`. No arguments runs native validation at 640×360 (Metal API + shader validation on mini). Gate hold IDs below are UTC, L4 then mini, with common prefix `20261214-` and infix `-hold-c12-advisor-stream-` between the time and suffix.

- [7d186236f](https://github.com/SSFSKIM/Palladion/tree/7d186236fc74c80b508c4fd01e71ce46984f785b): diagnostic build only; run `pld-upstream census` for 1080p. Validation and census holds 025809/32051, 025911/32437.
- [f1f007637](https://github.com/SSFSKIM/Palladion/tree/f1f0076375c4da97b1b98a00c898fa0f0ec81be6): uninstrumented shaders, full redraw matrix. Validation 030048/36389, 030139/39591. Timed 030232/43907, 030401/70217.
- [d5841ec5b](https://github.com/SSFSKIM/Palladion/tree/d5841ec5b41340899f2d8c5c7d5f48eab09d0b0f): paired full rectangle vs restricted rectangle in the same binary. Validation 030722/97262, 030903/7272. Timed 030801/99129, 030941/9227. Native validation forced pool overflow and checked intermediate colours, depth, entity, edge presence and all dereferenced samples at each step. Every pair including warm-up at all sizes matched every final RGBA byte and ID on its own device.

Timed holds use `tools/measure build/release/bin/pld-upstream time`, validation off, one frame slot. Eight warm-ups then 16 measurements, two passes over the eight frames with reversed pair order the second time. Separate pass timing runs use eight warm-ups and eight measurements. No measured retries or counted device errors; L4 uptime token recorded in both timed logs. Compare within holds, not between the matrix and paired runs.

## Local composition after geometry reuse

**Carry the conservative influence bound through composition.** With a fixed overlay the six middle composites need only the changing region. Step zero writes the complete run buffers and IDs. The last step writes every pixel: outside the region it loads the held backdrop once, weights its actual samples by overlay coverage, accumulates all eight contributions locally in the original order and closes the run. It does not multiply one contribution by eight or substitute a one-step resolve. There is no previous-frame dependency.

Medians in ms, **full redraw → swept-region 3D only → also local composition**, within the same binary on each device. Render includes CPU preparation through completion, not readback; the composite column uses separate pass-bracketed measurements.

| Device | Change | 1080p render | 4K render | 4K GPU | 4K composite |
|---|---|---:|---:|---:|---:|
| mini | Four objects | 70.37 → 63.84 → 58.57 | 190.84 → 165.79 → 146.92 | 188.93 → 163.84 → 144.93 | 37.98 → 38.30 → 18.24 |
| mini | Torus | 69.81 → 58.95 → 53.15 | 191.16 → 152.33 → 129.54 | 189.49 → 150.25 → 127.56 | 38.40 → 39.01 → 15.48 |
| L4 | Four objects | 27.55 → 24.07 → 21.16 | 122.09 → 105.54 → 91.02 | 119.06 → 102.34 → 87.91 | 24.08 → 23.95 → 10.37 |
| L4 | Torus | 27.41 → 22.36 → 18.70 | 124.74 → 95.12 → 81.35 | 121.85 → 91.98 → 78.30 | 24.04 → 23.95 → 8.32 |

For the four movers, local composition alone saved another 18.87 ms on the mini and 14.52 ms on the L4 at 4K. The two optimized arms use the same bounds and unchanged allocations for the composite. Compare within these triples only. In particular the L4 full-redraw 4K four-object resolve measured 62.67 ms here vs 34.08 ms in the previous experiment with the same resolve shader; the cause of that change is unverified. The paired composite figures were 23.95 → 10.37 ms while the corresponding resolve stayed at 49.07 → 49.13 ms.

[Spike 0d90f0649](https://github.com/SSFSKIM/Palladion/tree/0d90f0649c31a6959f0ff7803d462ad044aa2527) on `spike/c12-local-composition`. The two optimized arms include the cost of N1's snapshot bridge, not needed when the description is already available. The CPU planner in `cpp/render/regions` checks the camera before mesh variance, includes all poses, uses the actual clip matrices and local bounds and falls back to the whole view on unknown influence. Its disjoint spans are enclosed by one scissor in this single-band RHI experiment. The more conservative projection here covered a median 33.09% of the 4K frame for four movers and 23.60% for the torus. A varying overlay disables the local fold independently of geometry reuse. No measurement here permits local reuse with unbounded secondary lighting or a moving camera. The native stage still submits all mesh draws, so the next question is how much work can be excluded **inside** the rectangle and before rasterization.

Same W-3d inputs, build target and timed command as above. The starting arm rotates with the frame and the second timed visit reverses the triple. At 640×360, Metal API and shader validation and Vulkan validation passed, including moving-camera fallback, forced overflow replay, per-step intermediate comparisons and a deliberately undersized 16×16 region that had to change the final colour. At both timed sizes every warm-up and measured frame matched full redraw in every RGBA byte and ID on its own device, with no timed retries or counted backend errors. Six CPU planner cases passed in release and sanitize. Gate holds (UTC 2026-12-14, L4 then mini): validation `20261214-043038-hold-c12-advisor-stream-95374`, `20261214-043849-hold-c12-advisor-stream-20161`; timed `20261214-043123-hold-c12-advisor-stream-97182`, `20261214-044007-hold-c12-advisor-stream-29689`. This is a renderer experiment, not the N4 port or a package-to-sink comparison.

## Before rasterization: mesh submission on the L4

**Keep full index lists with the restricted scissor by default for these views.** Rejecting 64-triangle clusters in source order retained 99.99% of triangles for camera motion, 94.22% for four movers and 87.72% for the torus at 4K. Yet a frame's 104 draws became a mean 1,647 for four movers and 3,117 for the torus. Packing a table of surviving block starts kept the original indices and primitive IDs in about 101 and 100 draws respectively. That removed the command penalty but did not recover the CPU cost of selection. Even the clearest GPU gain, 0.098 ms for the torus at 1080p, cost 0.379 ms more CPU through submit. These intervals can overlap in a pipeline; they are not additive. Reconsider for sparser views or heavier vertex programs.

Medians in ms across eight shutter steps, **unculled → contiguous selected ranges → packed**. The same raster scissor in all three: whole first step, then the same swept rectangle (whole for the camera). N2 resident W-3d positions and indices; 1× raster with full clears and stores of colour and original draw/primitive ID at every step. No depth, materials, transparency, cards, overlay, composite or sink. This isolates submission, not the benefit of preservation or a comparison of whole frames.

| Change | 1080p GPU | 1080p CPU | 4K GPU | 4K CPU |
|---|---|---|---|---|
| Camera | 1.8688 → 1.8606 → 1.8688 | 0.1541 → 0.1767 → 0.1784 | 4.6546 → 4.6513 → 4.6514 | 0.1827 → 0.2118 → 0.2062 |
| Four objects | 1.5784 → 1.6194 → 1.5620 | 0.2868 → 0.7748 → 0.5115 | 4.0159 → 4.0917 → 4.0159 | 0.2944 → 0.8200 → 0.5340 |
| Torus | 1.4856 → 1.5383 → 1.3878 | 0.1972 → 1.1234 → 0.5757 | 3.5641 → 3.7805 → 3.5598 | 0.2183 → 1.1734 → 0.5910 |

[Spike 048d3d41c](https://github.com/SSFSKIM/Palladion/tree/048d3d41ca0a91ef263f4045c9c4e223a23f2794), release targets `pld-mesh-work` (counts and every packed primitive checked against the selected intervals) and `pld-mesh-time` (no arguments: Vulkan validation, all colour and ID bytes of all eight steps checked against unculled at both sizes for each of frames 0,17,…,119; not a comparison of hidden layers). Timed hold `20261214-055415-hold-c12-advisor-stream-54284` on palladion-l4, one uptime token in the log: `tools/measure build/release/bin/pld-mesh-time time`, API validation off, one frame in flight, eight warm-ups then 16 rotating triples with the second visit in reverse order. GPU timestamps enclose the eight passes without readback. CPU starts before bounds and selection and ends after submit, excluding snapshot expansion, resident setup, upload of immutable meshes and the completion wait. No Metal timing inferred.

## C12: a held overlay needs just one open run

**Use the 32-byte accumulator for a held or absent overlay. Keep pairing experimental.** A pixel then has no earlier closed run and needs neither a stored overlay for comparison nor a closed subtotal. This halves the run buffer and removes work even when no region is excluded. It changes no sample weighting, shutter order or rounding. Pairing the interior steps (1+2, 3+4, 5+6, zero-based) also saves three dispatches and store/load round trips, but needs two resolved views at once. This test has all views available and cannot price that lifetime in a streamed renderer.

GPU milliseconds, **general 64 B → single run 32 B → single run plus pairing**, 8 → 8 → 5 composition passes. Both dispatch policies see the **same** synthetic input, changing within the upper-left quarter. Full processes every pixel at every step. Local processes 8×8 groups covering that quarter between the first and last full passes. Run MiB excludes all other storage, including the resolved views.

| Dispatch | Run MiB | L4 | mini |
|---|---:|---:|---:|
| 1080p full | 126.56 → 63.28 | 10.87 → 7.29 → 5.09 | 14.69 → 9.58 → 6.70 |
| 1080p local | 31.88 → 15.94 | 3.76 → 2.24 → 2.22 | 4.99 → 3.46 → 2.69 |
| 4K full | 506.25 → 253.13 | 43.14 → 29.08 → 20.28 | 59.56 → 38.97 → 27.08 |
| 4K local | 126.56 → 63.28 | 16.44 → 13.22 → 11.02 | 19.72 → 13.65 → 10.63 |

[Experiment 7aba48366](https://github.com/SSFSKIM/Palladion/tree/7aba48366825e7065aef81c783bedd0d11dfe9d6), release target `pld-motion-check`, `--gtest_filter=Fold.Matrix`. N3 over N2, AgX, fixed screen overlay, four samples per pixel, two full rows unresolved and one pixel per 16 elsewhere. GPU timestamps bracket only `motion.composite`; no raster, transfer or sink time. One frame at a time, three warm-ups then 12 measured triples, rotating the starting arm and reversing the order halfway through measurement. Medians within a device; every triple compares every RGBA32Float byte and ID with the general arm. Not the W-3d workload, a frame rate or a timing of [the unpaired implementation](https://github.com/SSFSKIM/Palladion/pull/374).

Validation then timing (`PLD_TIME_FOLD=1` under `tools/measure` with validation off). L4 Vulkan holds `20261214-070533-hold-c12-advisor-stream-29798` and `20261214-070640-hold-c12-advisor-stream-42884`, one uptime token in the timed log. For mini, apply [e0eb420b2](https://github.com/SSFSKIM/Palladion/commit/e0eb420b2760addf839ecd39ce234f10dc0b1e22) on top: fresh Metal command buffers under validation, ordinary reuse when timed. Without it MetalTools crashed during validation, before timing. With it, Metal API and shader validation passed in `20261214-073612-hold-c12-advisor-stream-69094`; timed hold `20261214-073652-hold-c12-advisor-stream-70762`. The fixture and shaders were identical across hosts.

## C12: band height and the destination of a readback write on the L4

**Try device-local output plus a copy for a wide readback; keep direct writes in the comparison for packed bytes.** At 3840×2160, one step, one band, the same 8×8 output kernel took 156.66 ms with the composite when writing RGBA32F directly to host memory, against 17.56 ms **including** the copy when staged. Moving to 7-row bands brought direct to 14.86 ms, but those 309 bands cost CPU time. For four packed bytes, changing the direct kernel to 256×1 gave 8.90 ms, against 9.59 ms staged. This is a lowering choice, not a kernel identity or a universal preference. Choose on total frame time at the real sink. Nothing here measures one, W-3d, or Metal.

**GPU milliseconds.** N3 L8 schedules the N4 composite and a test output pass over the same rows. Direct writes the output straight to `Readback`. Staged writes it to `Scratch`, then copies the whole buffer once. Its two numbers are **through the last output dispatch → through the copy**, measured from the same starting timestamp; the right number includes the extra timestamp boundaries. The composite also writes first-step picking IDs directly to readback in **all** arms. No GPU number is the composite in isolation. Every arm processes the full frame; the row count is a scheduling choice, not a damage bound.

| Output | Steps | Rows (bands) | Direct 8×8 | Direct 256×1 | Staged 8×8 | Staged 256×1 |
|---|---:|---:|---:|---:|---:|---:|
| RGBA32F | 1 | 2160 (1) | 156.66 | 139.15 | 7.50 → 17.56 | 7.52 → 17.59 |
| RGBA32F | 1 | 121 (18) | 148.15 | 132.23 | 6.57 → 16.63 | 6.60 → 16.67 |
| RGBA32F | 1 | 7 (309) | 14.86 | 14.59 | 5.96 → 16.03 | 5.94 → 16.01 |
| RGBA32F | 8 | 2160 (1) | 159.37 | 43.17 | 30.12 → 40.18 | 30.15 → 40.22 |
| RGBA32F | 8 | 121 (18) | 137.09 | 30.46 | 11.94 → 22.01 | 12.26 → 22.33 |
| RGBA32F | 8 | 7 (309) | 24.03 | 23.98 | 14.97 → 25.03 | 15.02 → 25.09 |
| sRGB8 | 1 | 2160 (1) | 12.83 | 8.90 | 7.04 → 9.56 | 7.07 → 9.59 |
| sRGB8 | 1 | 182 (12) | 12.66 | 8.87 | 6.51 → 9.02 | 6.65 → 9.16 |
| sRGB8 | 1 | 32 (68) | 11.87 | 8.31 | 6.00 → 8.51 | 6.29 → 8.80 |
| sRGB8 | 1 | 8 (270) | 11.18 | 6.96 | 5.25 → 7.76 | 5.07 → 7.59 |
| sRGB8 | 8 | 2160 (1) | 31.59 | 31.58 | 29.71 → 32.22 | 29.73 → 32.24 |
| sRGB8 | 8 | 182 (12) | 11.33 | 11.31 | 9.18 → 11.69 | 9.30 → 11.81 |
| sRGB8 | 8 | 32 (68) | 13.61 | 13.61 | 11.34 → 13.86 | 11.50 → 14.02 |
| sRGB8 | 8 | 8 (270) | 19.24 | 19.25 | 17.27 → 19.79 | 17.42 → 19.94 |

**One-warp control.** Same RGBA32F output, one band. Both 32×1 arms assign adjacent lanes adjacent pixels. The first launches 120×2160 groups. The flat one launches 64800×4, with the linear output offset given by the dispatch thread's x plus y times 2,073,600. Vulkan guarantees no issue order between groups.

| Steps | Direct 8×8 | Direct 256×1 | Direct 32×1 | Direct 32×1 flat | Staged 8×8 | Staged 32×1 flat |
|---|---:|---:|---:|---:|---:|---:|
| 1 | 156.83 | 140.09 | 20.54 | 21.71 | 7.47 → 17.54 | 7.51 → 17.58 |
| 8 | 167.71 | 162.50 | 44.13 | 162.99 | 30.12 → 40.18 | 30.14 → 40.20 |

The natural 32×1 launch recovered most of the direct penalty, but did not beat staging at either step count. Direct writes were sensitive to more than contiguous addressing: flat 32×1 was slow at eight steps, and 256×1 at eight steps measured 43.17 and 162.50 ms in separate holds on one boot. The reason for that variation is unresolved. Compare within holds. The large launch-shape difference disappears with the same kernels writing device-local bytes. That locates the interaction at the destination of the output write, not a tenfold improvement in shutter arithmetic.

**CPU cost matters.** At eight steps, packed sRGB8 and direct 8×8, one band → 182 rows → 8 rows gave GPU 31.59 → 11.33 → 19.24 ms. CPU instance construction took 0.26 → 0.58 → 7.00 ms and recording 0.38 → 0.65 → 6.72 ms. These are separate medians over the unit (including fixture producers), not additive frame times. They exclude preparation, admission, submission, waits and the CPU copy from the hook. Staging costs an extra full-size slot: 126.56 MiB for RGBA32F, 31.64 MiB for packed sRGB8.

**Memory check.** On the same NVIDIA L4 boot, queried Vulkan memory properties and buffer requirements under Khronos validation with the exclusive storage, transfer source/destination, indirect and device-address usage of `cpp/gpu/vulkan/device_vk.cpp` at `1cd48e966`. At 33,177,600 and 132,710,400 bytes and 32, 128 and 256 MiB the mask was `0x1f`. Applying the backend's first-match preferences to that device read selects:

- Readback: type 3, heap 1, flags `0x0e` (host-visible, host-coherent, host-cached, not device-local). This is the cached type, not type 2 (`0x06`).
- Scratch: type 4, heap 0, flags `0x07` (device-local, host-visible and host-coherent, not host-cached). Host visibility alone does not distinguish the two. Vulkan exposes no separate write-combining flag here. This was an independent query, not instrumentation of the timed allocations.

**Method.** The synthetic held-overlay input above, AgX, full dispatch and the 32-byte specialization for eight steps. One frame in flight. The output pass reads the display-linear picture and writes four floats or rounds sRGB to the nearest code and packs opaque RGBA8. GPU timestamps surround the interleaved run as a whole; the staged route also brackets the copy. Fixture producers and CPU readback are outside the GPU interval. Every measured and warm-up set matched the first arm in every output byte and ID at that band height. Separately, the uninstrumented 65×33 control compared one- and seven-row runs to runs disabled, dense and sparse, for three transforms including a varying overlay, validated hold 091224/93893 at `8168cf8fd`.

Local measurement heads, release `pld-motion-check --gtest_filter=BandCost.Matrix`, validation first, then `PLD_TIME_BAND=1` under `tools/measure` with validation off. Hold IDs use `20261214-HHMMSS-hold-c12-advisor-stream-N`, listed as HHMMSS/N. One uptime token across all three timings. Rotate starting arm and reverse order halfway through measurement.

- `1cd48e966`, RGBA32F: 091116/76605, 091636/18454. Four warm-ups and 16 measured sets of four.
- `77b0b085e`, packed sRGB8: 091331/5290, 091503/13394. Same counts.
- `5966d5f3b`, RGBA32F one-warp control: 092130/30802, 092205/31879. Six warm-ups and 12 measured sets of six.

## C12: view lifetime when streaming the shutter

**Scheduling a fold earlier does not bound view storage.** At `1ceef6fc6`, N3's `stream_steps` gives priority to an unjudged step-axis pass with an accumulator. N4's composite uses separate pass templates for the opening, interior and closing steps, not that declaration. More importantly, the graph keeps earlier view products (Y10) across overflow checks so it can replay only the failed 3D suffix. In the local `efcc0f4c4` trace control (W-3d frame 17, fixed camera and cards, four movers, no overlay, 320×180, eight steps), the swept fold cut accumulator storage from 3,686,400 to 1,372,160 bytes. The whole unit's reservation fell only from 82,357,504 to 80,049,408 bytes on AppleTile and 89,730,304 to 87,422,208 on VulkanCore. These are planned bytes with oversized test pools, not live memory or native timings.

**Trial for the full comparison, not a default.** For a private view consumed once, have N3 schedule production and consumption together and reuse its storage after the last read. On overflow, discard the partial fold and replay from the first folded step, regenerating released views with the learned capacities. For a retained or shared view, preserve its readers and reuse the valid prefix: replay only the failed 3D suffix, restarting composition in shutter order. N3 owns the lowering; N4 compares both policies on each native backend, including forced early and late overflows. Check every display-linear word, sRGB8 byte and opening-step ID against the whole path; report peak storage, work repeated and time through the sink, including retries.

## C12: where the first native 3D pixels differed

At `aba038f61` plus `122726a34`, W-3d frame 17 at 320×180, AgX to
sRGB, 4× MSAA, eight shutter steps, `abuf_px_cs` on each side. The old
renderer made the comparison image and, for the moving-bar shot only,
supplied Y5 (including the opening IDs). No 3D result from the old renderer
entered the new one. The new path recorded and judged its own opaque,
transparency and resolve passes through the graph. This is a wiring
control, not the 2D producer or a real sink.

**Metal 4, mini.** With API and shader validation, a strict comparison
failed on the same two channels without any overlay and with the moving
bar. IDs matched everywhere. Diagnostic `7df229cbd` copied both sides'
Y10 per step, comparing the seven consumed half values (O, W, S), the
edge flag and, at an edge, the four samples by dereferencing each side's
own index, not by pool allocation order. All 460,800 pixel-steps, 84,683
of them edges, agreed per shot. The diagnostic's second C12 build changed
only whether the composite could contract a multiply and add: the two
generated Metal sources differed by the single leading
`#pragma METAL fp contract(off)` in the production one. Default contraction
restored the old picture exactly with the **same separate encode**.
At (268,96) blue, default to pinned, linear float bits 3e1e20ce →
3e1e20d5 became codes 109 → 110; at (165,133) red, 3e37d49c →
3e37d4aa became 117 → 118. This attributes the rounding to the
composite's contraction policy, not to the 2D node, visibility or a
blanket tolerance. The production pin stays for fusion.

Standing check `8d9a10fbb`: default-contraction control exact against
legacy, pinned repeat exact including linear bits, IDs exact throughout,
and every changed channel identified by the toggle. With four movers,
camera and cards held, whole and swept composition agreed in every linear
word, RGBA8 byte and opening ID; freezing the opening pose changed the
picture, not the IDs. Still rendering every 3D view, 670 active tiles
reduced run storage from 3,686,400 to 1,372,160 bytes and the unit's
reservation from 83,466,496 to 81,158,400 bytes. This is accounting,
not a device-memory measurement.

**Validated diagnostic only, not a speed row.** `622104890` bracketed
just the composite on the mini at the same extent, including encoder
boundaries, four ABBA blocks alternating the leader after warmup, eight
observations per arm per shot. The pin moved the median by less than 1%
both with and without the overlay under Metal API and shader validation.
This cannot establish its unvalidated cost at delivery resolutions.

**Vulkan 1.4.351, palladion-l4, driver 615.71.10.** The original
`122726a34` control passed under validation: already exact with
contraction pinned off. No changed channels or IDs on either shot, so
no second build for attribution here. Whole vs swept for the four movers
also passed including the linear bits and freeze control. Same active
tiles and run storage as Metal, reservation 95,657,984 → 93,349,888
bytes. The old RHI counted its declared race-free in-pass notices (16
Tier 0, 768 Tier 1); neither device counted an error.

Reproduce with `tools/gate run n4-view3d-pixels --host mac` (or
`--host l4 --machine l4=palladion-l4`) on the stated pins. The original
assertion and the instrumented diagnostic both report the Metal difference
as a failure and stop before the four movers. Gate runs on 2026-12-14,
identified by start UTC and suffix: Metal 17:42:05 / 1402 (build passed
but its empty artifact fetch failed; native test log available), 17:48:57 /
19823 (Y10), 17:51:47 / 27047 (standing check), 17:53:30 / 29796
(validated intervals), Vulkan 18:02:58 / 45676. No claim of a cross-host
byte comparison, or of the later test fixture having run on Vulkan.
