# Archrev spike A: the fastest exact Tier 0, native, per backend — findings

Dispatched 2026-12-10 by the below-the-package design session (`design.md`, section 4.7 and section 7).
Branch `spike/tier0-native` (local only, never pushed); prototype code under `spikes/tier0n/`, workstream
notes under `spikes/tier0n/notes/`, the timed runs' JSON lines under `spikes/tier0n/results/`. Claims are marked
**[timed]** (taken under `tools/measure` in a granted window, with machine, resolution, workload, commit and
uptime token; section 5 lists them), **[untimed]** (a development run on a shared host: an order of magnitude,
never a margin), or **[code]** (read from source).

## Verdict

| backend | fastest exact Tier 0 found | margin over production as built | what limits it | status |
|---|---|---|---|---|
| Vulkan (L4) | **C0+**: production's strip function on the CPU, restructured; coverage kept across frames under the geometry key (the whole section on paint-only and unchanged frames, strip rows on geometry frames); strips delivered through mapped staging plus a transfer-queue copy (ReBAR in place for small frames); production's resolve unchanged. Strips byte-identical to production's. | end to end with every frame rebuilt, against production retaken at load 0.07 (17:39Z): W-math 1.8x at 1080p (0.39 vs 0.69 ms a frame), 1.7x at 4K (0.59 vs 1.03); W-illus-flat 1.8x (8.9 vs 16.2 ms), 1.9x (13.6 vs 26.2); C0+'s delivery rows ran at load 2.6-7.7. Paint-only and unchanged frames: 0.01-0.6 ms of CPU and nothing rebuilt (production as built rebuilds every frame). | the CPU row pass (6.2 and 10.7 ms of W-illus-flat's 9.8 and 17.4 ms build at 1080p and 4K, 28 threads); then the resolve (2.3-3.7 ms on W-illus-flat), which is all that is left on most frames once coverage is reused | timed |
| Vulkan (L4), GPU strips | **G1** round three: production's function in Vulkan compute, byte-identical, deterministic, 0.1-1.7 ms of CPU a frame. Level with C0+ on heavy frames, behind on light ones; not the winner on this host. | strip build against C0+'s on 28 threads: W-math 2.3x slower (0.79 / 1.24 ms of GPU at 1080p / 4K against 0.35 / 0.54 ms of CPU); W-illus-flat level (8.9 / 16.8 against 8.2-9.8 / 13.1-17.4); S-60k level (12.9 against 11.7-12.8). Against production's builder: 1.5x / 1.2x faster on W-illus-flat, 2.1x on S-60k, 1.2-1.3x slower on W-math. A frame, strips then resolve on one GPU: W-illus-flat 1080p about 11.2 ms against C0+'s 8.9 and production's 16.2 | a chain of 60-98 dependent dispatches (0.28 ms a frame, a third of W-math's); the per-tile sweep (4.1 / 7.8 ms of W-illus-flat) and its traffic; strips and resolve serialise on the GPU where C0+ overlaps them | timed |
| Metal (mini, M2 Pro) | **C0+'s CPU strips, then one compute pass from strips straight to the final colour** (`cs8b`: every pixel written every frame, no 16-byte intermediate). Strips identical to production's; colour within one code of production's CPU mirror (99.988% of pixels exact), `b_s` identical. | the resolve: 1.2-1.3x faster than production's Metal resolve on W-math, 2.8-4.2x on W-illus-flat and S-60k at production's wide-tile width 64 (1.2-1.8x against production's own resolve at width 8), while also doing the composite production leaves to a second pass; the frame, composed from the measured parts, about 1.3-1.7x (CPU-bound) | the CPU strip build: 16 ms (1080p) and 26 ms (4K) of W-illus-flat on the mini against 4-10 ms of resolve. GPU strips on Metal are the open lever: G1 with the fixed-point edge rule and a Metal backend is written and compiles, not run on a GPU | resolve rows timed and reproduced (retake within 0-4%); the CPU side **provisional**: only the mini measures Metal, and both takes of its CPU rows ran loaded (5.5-10, then 43-48) |
| lost | H1-vk (hardware raster, ordered interlock): 2-2.5x production's resolve on W-math, 15x on W-illus-flat. H1-mtl's tile-memory and fragment resolves: 1.2-2.1x slower than the compute pass above. | | | timed |

What the numbers say, in order of weight:

- **Neither backend's winner moves strip building to the GPU yet.** The gain over production comes from finishing the
  CPU path (1.1-2.4x in the builder at 28 threads), from delivering strips without production's per-frame loss (below),
  and on Metal from a resolve that writes the final colour in one pass. G1 shows that an exact, deterministic GPU strip
  builder exists: after round three (timed) it builds heavy frames as fast as 28 CPU threads and light ones 2.3x
  slower, while leaving the CPU free. On a host whose CPU has nothing else to do, C0+ wins by overlapping its build with
  the GPU's resolve; where the CPU is needed for other work (3D, encode, other frames in flight), G1 is the better
  trade, and the deciding measurement is a whole frame of the renderer, not this spike's (section 6).
- **Reuse is the larger lever than the mechanism, and its grain decides it.** Unchanged and paint-only frames cost
  0.01-0.6 ms of CPU with no rebuild [timed]. On geometry frames where about 10% of draws move, keeping strip rows
  saves only 6-23% over rebuilding them [timed], because a moving shape crosses every 4-px row; 72-85% of the
  row-pass words on W-math and W-illus-flat sit in wide tiles that did not change [counted] (11% on S-60k). An exact
  wide-tile cache is designed (section 6), not built.
- **Once coverage is reused, the resolve is the frame.** A paint-only frame of W-illus-flat costs 0.2 ms of CPU and
  2.3-3.7 ms of resolve on the L4, 4.5 ms on the mini. S1's prototype resolves the same frame on the L4 in 0.94 ms and
  H1's compute pass on the mini in 3.7 ms: the resolve is now worth the engineering the builder got.
- **Production defects found (performance, none of correctness):** (1) withdrawn: the 38.6 ms pipelined W-illus-flat
  frame first reported here was taken under the load of this spike's own batch; retaken at load 0.07 it is 16.2 ms
  (11.2 ms of strips, 2.32 ms of resolve), in line with C1's trace on a quiet L4 (18.97 ms). (2) Production's Metal resolve at wide-tile width 64, its default, is 2.6-2.8x slower
  than at width 8 on W-illus-flat and S-60k; H1's port of the same function is not.
- **Where the winners change Tier 0's output.** Vulkan: nowhere (strips byte-identical, production's resolve). Metal:
  the one-pass resolve's colour differs from the CPU mirror by at most one code on 0.012% of pixels (simple tiles'
  float colour, within FD15), `b_s` identical. If strips move to the GPU on Metal, the fixed-point edge rule changes
  2e-4 to 2.5e-2 of pixels (worst 18 codes, within FD15) and Metal then differs from Vulkan unless Vulkan adopts it
  too. The anchor form changes output only where today's float32 form is wrong (deep zoom, section 4).

Provisional, and why: the Metal CPU figures (one machine, both takes loaded; the GPU figures reproduced); G1's whole frame and the Metal frame, each composed
from separately measured parts; the wide-tile cache (designed, not built); S1's compositor figures (S1's
prototype, not exactness-checked here).

## 1. The question and what "exact" means here

The question: with Vulkan on the L4 and Metal on Apple silicon used without portability constraints, what is the
fastest mechanism for Tier 0 that meets production's correctness properties, by what margin, and what limits it.
The properties every ranked candidate meets (from `strips.h`, `resolve.h`, the K5 plan and report, `FD15`, `A3`,
root `I4`): zero conflation bleed where edges of different draws abut; `FD15`'s accuracy against the exact-area
reference; `b_s` as an exact point test at the four 3D sample positions; nonzero and even-odd; same-host bit
identity across runs, frame order and thread counts. The design's critic added run-to-run identity for GPU
candidates (no float reduction over an order that varies) and three frame classes (nothing changed, paint only,
geometry changed).

The strongest check used throughout is the cheapest one: the candidate's strip buffer compared with production's
builder, layout-independent and per wide tile (`spikes/tier0n/common/include/tier0n/compare.h`), and production's
CPU mirror run on both, compared bit for bit. A candidate equal there meets every property production meets on
those frames, `FD15` included, without re-judging fixtures.

## 2. Candidates built

| id | mechanism | where | status |
|---|---|---|---|
| C0 | production Tier 0 as built: CPU strips (28 threads), `writeBuffer` upload, GPU compute resolve to `Y5` | `cpp/render/tier0/` | baseline |
| C0+ | the same function, restructured CPU builder (spin pool, fused flatten+bucket, heaviest rows first, stable counting sorts, one write into the final layout), a coverage cache keyed on the geometry part (whole section, and per strip row with per-item flatten reuse), and four upload paths (staging + copy, host memory, ReBAR in place, transfer queue) | `spikes/tier0n/cpu/` | built, identical to C0, timed |
| G1 | production's builder as Vulkan compute kernels: prepare, flatten, bucket, pieces (tile-owner CAS), sweep (a subgroup per (draw, strip row), lanes = samples), assemble; resident and per-frame regimes; batches of frames per submission; coverage reuse; the anchor-form transform. Round two parallelises every stage; round three removes the serial loops left | `spikes/tier0n/g1/`, `spikes/tier0n/gpu/` | rounds two and three byte-identical to C0 on the L4, both timed |
| H1-vk | hardware rasterisation into per-pixel coverage state: one instanced quad per (draw, pixel row), 64-sample winding in registers, production's composite under ordered pixel interlock | `spikes/tier0n/h1/` | built, bit-identical to C0's mask64; stopped |
| H1-mtl | Apple: production's strips resolved in tile memory (tile shader into an imageblock) straight to the final colour, every pixel written each frame; beside it a fragment pass, compute to RGBA8 (`cs8b`), compute to `Y5`, and production's two-pass shape | `spikes/tier0n/h1/metal/` | built, correct on the mini, timed; `cs8b` wins |
| FXP | the canonical-edge rule re-derived in fixed point (1/256 px snap, exact int64 orientation, no binary64), on the CPU | `spikes/tier0n/fxp/` | built, judged |

## 3. Correctness evidence

### G1 (L4, NVIDIA L4, driver 615.71.10) [untimed runs; correctness only]
- Strip buffers byte-identical to production's (`same_content`) and the CPU mirror's overlays identical: W-math,
  all 120 frames at 1080p and 4K (240/240); W-illus-flat every 6th frame at both (20/20); S-60k all frames at both
  (16/16); F-abut-white, F-abut-color, F-axis, F-coverage, all frames at both. Wide-tile widths 8/16/32 identical.
  Per-frame and resident regimes identical. The deep-zoom fixture (Z-*) identical.
- Determinism: W-math 10 passes in shuffled order at batch 1 (2,400 frames), 3 at batch 8 and 3 at batch 32 (720
  each), the paint-class workloads 10 passes at batch 4 with reuse on, S-60k 10 passes, W-illus-flat every 6th 10
  passes at batch 8: all identical. Every allocation is a count and a prefix scan (no bump allocator); the
  tile-owner CAS id may vary but its consumers read only the complex bit.
- Coverage reuse: `-paint` rebuilds frame 0 only; `-paint-zero` rebuilds at 0, 4 and 5; reuse on and off both equal
  production's from-scratch build on every frame.
- Round three (8d4bcc479, the timed binary), on the L4 under the measurement lock: selftest; the S-60k 1080p-to-4K
  overflow-and-grow path 16/16; W-math all frames at both sizes 240/240, W-illus-flat every 6th 20/20, S-60k 16/16,
  overlays included; shuffled repeats W-math 10 x 240 at batch 1 and 3 x 240 at batch 8, S-60k 5 x 16, W-illus-flat
  every 6th 5 x 20 at batch 8: all identical. Its one atomically ordered list (big sweep pairs) orders only work, each
  entry writing scratch the scan placed, so the order reaches no output byte; the path ran (about one big pair a
  frame on W-illus-flat).
- Exactness engineering: every float op decorated NoContraction (a SPIR-V post-pass; slangc emits none); float32
  division and sqrt correctly rounded in integer arithmetic; production's binary64 piece setup in native fp64.
  Caveat: the L4 flushes float32 subnormals unless the module declares DenormPreserve, which it honours without
  advertising `shaderDenormPreserveFloat32`: the identity rests on a per-device selftest there, outside the Vulkan
  contract.

### C0+ [untimed runs; correctness only]
- Equal to production on every frame built: hybrid64 at wide 64, W-math 1080p and 4K at 1, 8, 28 threads (L4),
  W-illus-flat and S-60k at 1, 8, 28 (palladion-cpu), the fixtures; W-math in analytic and mask64 at wide 8 and 64.
- Identity over thread counts, shuffled order and repeats; whole-sequence hashes equal between NEON and AVX2 hosts.
- The cache: every frame of the three classes and the zero-opacity fixtures equal to a fresh build; rebuilds exactly
  where the visible set changes.
- The per-row cache (a row's key: the frame header and, for every item with segments bucketed in the row, its
  geometry key and paint index; an item with an unchanged geometry key at the same draw index keeps its flattened,
  bucketed segments): every frame equal to a fresh build on the three `*-move` workloads, both zero-opacity fixtures
  and W-math as captured, and in the timed batch's second pass; identity over 1, 8, 28 threads, shuffled and
  repeated (144 runs on W-illus-flat-move).

### H1-vk and H1-mtl [untimed runs; correctness only]
- H1-vk: overlays bit-identical to production's mask64 mirror and `Y5` halves equal, on the four fixtures (all
  frames, 1080p and 4K), W-math every 4th frame, W-illus-flat every 6th, S-60k; Y5 bytes identical over 10 shuffled
  repeats; Khronos validation silent.
- H1-mtl (M2 Pro): nine variants, 197 frame cases and 962 M pixels each, against the mirror's colour over the
  background quantised round half up: 0 pixels beyond one code, 99.988% exact (the rest are simple tiles' float
  colour, which `FD15` allows), `b_s` identical; all final-colour variants byte-identical at widths 8 and 64 and over
  shuffled repeats; the paint class with reuse equal to fresh builds.

### The edge rule on backends without binary64 (FXP)
Production decides an edge's crossing and slope in binary64 (`strips.cpp` make_pieces), which Metal lacks. FXP
re-derives the rule in fixed point: segments snapped to 1/256 px after flattening, a sample counts for the canonical
edge T->B exactly when T.y <= Y < B.y and (X - T.x)(B.y - T.y) - (Y - T.y)(B.x - T.x) > 0 in int64, strict ties,
far segments cut into the frame +-1024 px band, float32 piece setup. On the CPU: zero bleed on F-abut-white (frames
0-3, 1080p and 4K) and on edges reaching 1e5, 1e9 and 1e30 px; `FD15` met with production's margins (F-abut-white
62.73 / 66.23 dB against 62.93 / 66.34; F-coverage max 0.0734 / 0.0723 against 0.0787 / 0.0717); output differs from
production on 2e-4 to 2.5e-2 of pixels (worst 18 codes, each traced to a sample on a snapped edge or a
fragment-merge decision). Recommendation adopted: the fixed-point rule on Metal (and wherever binary64 is absent),
production's rule kept on Vulkan so the bit-identity proof stands. Details: `spikes/tier0n/notes/fxp.md`.

## 4. Two input classes and deep zoom

(see `spikes/tier0n/notes/lead.md`; summarised here)

- Where CPU-generated polylines (class b) enter: in C0 and C0+ they are segments handed to the builder after
  flattening, through the same transform, and cost only their share of the row pass. In G1 they enter as Line-verb
  paths in the frame's per-frame geometry, through the same transform and flatten kernel (one segment a line), so
  they cost their upload (the per-frame regime's cost for those paths only: 3.6-9.2 MB a frame when a whole
  workload is sent that way) and nothing else. H1 takes them as it takes any path.
- Shared straight edges between a resident path and a CPU-generated polyline partition their samples exactly when
  both draws' local points are bit-identical, their device transforms are bit-identical values, one implementation
  applies them, and both sides are straight segments. On a 10,368-triangle two-class mesh (1.47 M interior pixels):
  0 wrong pixels under that rule; 165 with the polyline pre-transformed by its generator in binary64; 268 with the
  same map's coefficients rounded differently; 476 with one side's edges written as straight cubics. Under FXP's
  snapping the violations do not shrink (211, 478, 13,070): the rule stands as stated.
- Deep zoom (1000x about a point 1000 units out, a triangle and a polyline sharing an edge across the frame): today's
  float32 form places the edge 11 px off, and two draws placed differently 5 px apart (3,134 wrong pixels); the
  anchor form px = M(p - a) + b with one anchor for the view and both draws regenerated about it from binary64:
  under 1e-4 px, zero bleed. G1 carries the anchor form in its flatten kernel (64-byte draw record unchanged; a = 0
  is production's arithmetic) and is identical to an anchored CPU oracle. FXP's snap applies to anchored device
  coordinates; the 11 px error arises before any snap.

## 5. Costs [timed]

### Provenance

| machine | what ran | commit | uptime token | load (1 min) |
|---|---|---|---|---|
| L4 (NVIDIA L4, driver 615.71.10; strips at 28 threads) | production as built, C0+ (stages, delivery, classes, move) | d6e2fb9ae | boot id `cae81ee8…` | 1.5-9.6 (our own 28-thread rows raise it) |
| L4 | G1 round two | b03b52266 | `cae81ee8…` | 0.4-3.1 |
| L4 | G1 round three (14:14-14:17Z, after its identity check passed) | 8d4bcc479 | `cae81ee8…` | 0.4-0.8 |
| L4 | H1-vk trim set | a46f36694 | `cae81ee8…` | 0.8-2.5 |
| L4 | S1's prototype (`spike/s1` at 5197ba0, built outside the repository), script at d87c6175a | d87c6175a | `cae81ee8…` | 2.3 |
| mini (Apple M2 Pro, 10 threads) | H1-mtl variants and production's Metal resolve | 9c178d53f | boot session `29CB8E2C…` | 5.5-10.1 |
| mini | production as built, C0+ (stages, classes) | e022514c5 | boot time `1793222846` | 7.5-8.3 |
| mini, retake (15:18-15:21Z) | production's Metal resolve and replay, cs8b / y5b / tile, C0+ stages and classes, same binaries; script at 06842a110 | 9c178d53f, e022514c5 | boot session `29CB8E2C…` | 2.75 at start; 7 in the resolves; 43-48 from macOS daemons (Spotlight indexing a fresh checkout) through the CPU sections |

All taken 2026-12-11 between 13:40 and 14:03Z, each section under one `tools/measure` call; on the L4 the GPU held no
other process before or after each section (a first G1 attempt that overlapped another spike's process was stopped and
discarded). GPU times are at a sustained clock (each sampled frame submitted 10-20 times back to back, median of the
second half) or the pipelined rate. On Metal, render-pass command buffers submitted back to back overlap, so their
per-buffer GPU spans overstate the cost about 7x; the Metal rows below are the back-to-back throughput
(`gpu_rate_ms`), which equals the span for compute passes. Raw lines: `spikes/tier0n/results/`.

### L4: production as built, end to end (pld-tier0-gpu replay, hybrid64, wide 64, 28 threads)

| workload | CPU strips | GPU resolve | pipelined, a frame |
|---|---|---|---|
| W-math 1080p / 4K | 0.62 / 0.89 ms | 0.13 / 0.54 ms | 0.69 / 1.03 ms |
| W-illus-flat 1080p / 4K | 11.2 / 16.8 | 2.32 / 6.00 | 16.2 / 26.2 |
| S-60k 1080p | 25.4 | 1.15 | 31.3 |

Retaken 17:39Z at load 0.07 (rising to 2.2 under the replay's own 28 threads), binary from the C0+ checkout at
d6e2fb9ae (`results/tier0n-prod-retake-l4-1739Z.jsonl`). The first take (13:58Z) ran as the turn's load rose to 9.6
and read 0.91 / 1.02, 16.7 / 28.4 and 40.6 ms of strips and 1.11 / 1.22, 38.6 / 51.1 and 45.5 ms pipelined: not used.

### L4: the strip builders, CPU ms a frame (same function; every frame checked equal)

| workload | production 1 / 8 / 28 threads | C0+ 1 / 8 / 28 threads | of which C0+'s row pass at 28 |
|---|---|---|---|
| W-math 1080p | 2.37 / 0.76 / 0.68 | 1.94 / 0.56 / 0.35 | 0.11 |
| W-math 4K (28) | 0.97 | 0.54 | 0.23 |
| W-illus-flat 1080p | 209 / 33.2 / 13.2 | 179 / 25.2 / 9.8 | 6.2 |
| W-illus-flat 4K (28) | 19.8 | 17.4 | 10.7 |
| S-60k 1080p | 257 / 55.2 / 27.4 | 214 / 33.0 / 11.7 | 7.2 |

On one thread the restructuring gains 1.2x: the row pass (pieces, sorts, mask coverage) is the algorithm's floor on a
CPU core. At 28 threads it gains 1.1-2.4x by removing serial work, allocation, false sharing and the second copy.

### L4: G1, GPU ms a frame (resident regime, batch 1; production's resolve not included)

Round three (8d4bcc479; `sweep` split into sw_prep + sw_tile + sweep, `assemble` into rows + data + assemble):

| workload | total | prepare | flatten | bucket | pieces | sw_prep | sw_tile | sweep | rows | data | assemble |
|---|---|---|---|---|---|---|---|---|---|---|---|
| empty frame 1080p / 4K | 0.28 / 0.31 | 0.02 | 0.05 | 0.05 | 0.02 | 0.02 | 0.01 | 0.00 | 0.03 | 0.02 | 0.06 |
| W-math 1080p | 0.79 | 0.04 | 0.12 | 0.06 | 0.13 | 0.10 | 0.08 | 0.02 | 0.04 | 0.12 | 0.08 |
| W-math 4K | 1.24 | 0.04 | 0.13 | 0.06 | 0.22 | 0.20 | 0.12 | 0.04 | 0.04 | 0.22 | 0.16 |
| W-illus-flat 1080p | 8.93 | 0.07 | 0.61 | 0.66 | 1.68 | 0.66 | 4.07 | 0.29 | 0.09 | 0.43 | 0.36 |
| W-illus-flat 4K | 16.80 | 0.07 | 0.71 | 0.99 | 3.50 | 1.04 | 7.83 | 0.55 | 0.13 | 0.86 | 1.12 |
| S-60k 1080p | 12.86 | 0.28 | 1.16 | 0.74 | 1.79 | 0.88 | 4.62 | 0.52 | 1.34 | 0.47 | 1.05 |

Round two (b03b52266), for the split of what round three removed:

| workload | total | prepare | flatten | bucket | pieces | sweep | assemble | dispatches |
|---|---|---|---|---|---|---|---|---|
| empty frame 1080p / 4K (the floor) | 0.28 / 0.30 | 0.02 | 0.05 | 0.05 | 0.02 | 0.03 | 0.11 | 76 / 80 |
| W-math 1080p | 3.22 | 0.03 | 0.12 | 0.29 | 1.48 | 0.48 | 0.80 | 60 |
| W-math 4K | 6.89 | 0.04 | 0.13 | 0.51 | 2.94 | 0.91 | 2.35 | 64 |
| W-illus-flat 1080p | 11.57 | 0.07 | 0.52 | 0.78 | 3.52 | 5.78 | 0.93 | 87 |
| W-illus-flat 4K | 20.00 | 0.07 | 0.59 | 1.28 | 7.02 | 9.20 | 1.80 | 91 |
| S-60k 1080p | 12.29 | 0.28 | 1.09 | 0.59 | 2.01 | 6.43 | 1.89 | 98 |

CPU a frame, resident: 0.12-0.22 ms (W-math), 0.28-0.39 (W-illus-flat), 1.6-1.7 (S-60k: keying 60 k records). The
per-frame regime (paths uploaded every frame) leaves the GPU time unchanged and adds 0.5-3.8 ms of CPU and 3.6-9.2 MB
of upload a frame. Batches of 8 frames in one submission give the same per-frame GPU time (frames serialise on the
passes' barriers): batching saves submission cost only.

### L4: delivering C0+'s strips to production's resolve, end to end (per-frame, every frame rebuilt)

| workload | staging (production's packing + copy) | host memory | ReBAR in place | transfer queue |
|---|---|---|---|---|
| W-math 1080p | 1.86 ms a frame | 0.49 | **0.39** | 0.42 |
| W-math 4K | 0.72 | 0.60 | **0.59** | 0.59 |
| W-illus-flat 1080p | 11.6 | 9.5 | 9.6 | **8.9** |
| W-illus-flat 4K | 18.1 | 13.5 | 15.2 | **13.6** |

Resolve GPU time by delivery, W-illus-flat 1080p / 4K: from device memory 2.3 / 3.7 ms (transfer queue; 6.0 at 4K after
the staging copy); from host memory over PCIe 3.5 / 8.5; from ReBAR 3.7 / 17.5 (the resolve reading memory the CPU is writing; not traced). Every
delivery's first frame equals the CPU mirror within FD15. The transfer queue wins on large frames because the copy
overlaps; ReBAR on small ones.

### L4: the three frame classes and the move class, CPU ms a frame (28 threads; every frame equal to a fresh build)

| workload | nothing changed: production+cache / C0+ | paint only: production+cache / C0+ (upload) | geometry: production / C0+ |
|---|---|---|---|
| W-math 1080p | 0.34 / 0.012 | 0.34 / 0.012 (3 KB) | 0.69 / 0.30 |
| W-math 4K | 0.23 / 0.012 | 0.23 / 0.013 (3 KB) | 0.96 / 0.48 |
| W-illus-flat 1080p | 0.39 / 0.28 | 0.34 / 0.21 (483 KB) | 12.0 / 8.2 |
| W-illus-flat 4K | 0.42 / 0.28 | 0.35 / 0.21 (483 KB) | 17.1 / 13.1 |
| S-60k 1080p | 0.71 / 0.63 | 0.51 / 0.57 (2.9 MB) | 28.1 / 12.8 |

Path hashes resident; rehashing every path from its bytes each frame adds 0.01-0.6 ms to the key. G1's GPU for the same classes:
paint only 0.013 ms (W-math) and 0.046 ms (W-illus-flat), nothing changed 0.

Move class (`*-move`: about 10% of draws move each frame, the rest stand still):

| workload | production | C0+, whole-section cache | C0+, per-row cache | rows rebuilt | items re-flattened |
|---|---|---|---|---|---|
| W-math-move 1080p | 0.71 | 0.29 | 0.27 | 122 of 270 | 6 of 2,337 |
| W-illus-flat-move 1080p | 13.8 | 8.3 | 6.4 | 270 of 270 | 413 of 10,055 |
| W-illus-flat-move 4K | 17.5 | 13.2 | 10.9 | 540 of 540 | 413 |
| S-60k-move 1080p | 26.2 | 11.4 | 9.6 | 270 of 270 | 5,000 of 60,000 |

The per-row cache is exact and gains 6-23%, nearly all of it from not re-flattening the shapes that stood still: a
moving shape has edges in every 4-px row. The bound by counting (C0+, untimed: the share of units whose output equals the
previous frame's / the share of row-pass words they hold): rows 55-57% / 25-40%; wide tiles (64 x 4 px) 89-98% / 72-78%
on W-math-move and W-illus-flat-move, 13% / 11% on S-60k-move; 4 x 4 tiles 96-99.5% / 76-90%, 72% / 62% on S-60k-move.

### mini: Metal [timed; GPU rows reproduced, CPU rows provisional]

Production as built (pld-tier0-gpu, hybrid64, wide 64, 10 threads):

| workload | CPU strips | GPU resolve (to Y5) | pipelined, a frame |
|---|---|---|---|
| W-math 1080p / 4K | 0.52 / 0.76 ms | 0.25 / 0.78 | 0.57 / 0.87 |
| W-illus-flat 1080p / 4K | 19.7 / 32.2 | 12.0 / 28.9 | 21.7 / 45.4 |

Resolves of production's strips, GPU ms a frame (throughput), wide-tile width 64 (8 in brackets where it differs):

| workload | production's (Y5 only) | `cs8b` compute to final colour | `y5b` compute to Y5 | `y5c` Y5 then composite | `tile` tile memory | `frag` fragment |
|---|---|---|---|---|---|---|
| W-math 1080p | 0.24 (0.20) | **0.19** | 0.20 | 0.47 | 0.23 | 0.21 |
| W-math 4K | 0.79 (0.81) | **0.64** | 0.71 | 1.76 | 0.77 | 0.67 |
| W-illus-flat 1080p | 12.0 (4.48) | **4.14 (3.68)** | 4.70 | 4.91 | 8.61 | 8.78 |
| W-illus-flat 4K | 28.9 (11.1) | **10.5 (9.52)** | 12.0 | 12.9 | 17.3 | 21.2 |
| S-60k 1080p | 10.0 (3.64) | **2.39 (1.98)** | 2.70 | 2.91 | 4.87 | 4.80 |

The retake reproduces the GPU columns: `cs8b` and `y5b` within 0-4% everywhere (y5b W-math 1080p at width 8: -10%),
production's resolve within 0-3% (W-math 1080p at width 8: +37%, 0.20 to 0.28 ms); `tile` moves -32% to +25% and still
loses to `cs8b` by 1.3-2.1x. Its CPU rows ran at load 43-48 and confirm nothing; the CPU figures below are the first
take's (load 7.5-8.3).

A second tile-shader form (`tile2`, SIMD groups on 8 x 4 blocks) is slower than `tile` everywhere (0.58-35 ms). With
coverage reused (paint only), `cs8b` costs the same GPU time; the CPU side is C0+'s paint-only cost below.

C0+ on the mini, CPU ms a frame (10 threads): geometry W-math 0.35 / 0.66 (production 0.54 / 0.78), W-illus-flat 16.0 /
26.1 (19.7 / 36.4); paint only 0.010 / 0.055; nothing changed 0.010 / 0.09.

## 6. What limits each

**C0+ (both backends).** The row pass is the floor: on one core the restructuring gains only 1.2x, and at 28 threads
the row pass is about 62% of the build on the heavy workloads (a third on W-math). What remains above the row pass is the delivery (solved: transfer queue or
ReBAR), and on reuse frames the resolve. The next exact lever is the wide-tile cache (C0+'s design note in
`notes/cpu.md`): a filled shape changes only the wide tiles between its leftmost and rightmost piece in each row, so a
changed draw dirties the union of its old and new spans and every other wide tile keeps its words; its key costs in
proportion to the changed draws; it needs per-tile slabs with headroom (production's packing shifts every later index
when one tile grows), leaving the resolve unchanged. The bound is 72-78% of the row pass on the move workloads; the
4 x 4 grain (76-90%) would need a format change.

**G1: the GPU time it needs and what the gap to C0+ is made of.** Round three, at 1080p / 4K: W-math 0.79 / 1.24 ms,
W-illus-flat 8.9 / 16.8, S-60k 12.9 (1080p); production's resolve comes on top (0.13-6.0 ms). Round two was 3.2 / 6.9,
11.6 / 20.0 and 12.3: replacing the per-block serial loops with one subgroup per record took 2.4 / 5.7 ms off W-math
and 2.6 / 3.2 ms off W-illus-flat, as G1's split predicted, and nothing off S-60k (its sweep was already per pair).
Against C0+'s CPU build (0.35 / 0.54, 8.2-9.8 / 13.1-17.4, 11.7-12.8), what is left splits as follows (the
breakdown below was written from round two's split and still holds for what remains):
- *The mechanism costs*: a floor of 0.28 ms a frame, 60-98 dependent dispatches at about 3.7 us each; and memory
  traffic on large frames: W-illus-flat 4K writes 688 MB a frame (sweep 408, assemble 132, pieces 119), about 1-1.5 GB
  with reads, 4-5 ms at the L4's bandwidth. Compact piece records (64 bytes now, about 24 possible) and in-register
  tile data would roughly halve the traffic; fusing passes or recording several frames in the same dispatches would
  shorten the chain (the latter is an offline-throughput option, not latency).
- *More engineering removes*: serial loops left in round two. `pieces` (1.5 / 2.9 ms on W-math) walks every row of a
  long segment in one subgroup (an axis line spans 250 rows at 1080p, 500 at 4K, so the pass doubles with resolution
  though pieces grow 1.7x); `assemble` loops over wide tiles per block of pairs; the sweep's preparation and span
  walk run per pair. Round three replaced each with one subgroup per record and measured 0.79 ms on W-math against
  G1's estimate of 0.45-0.6: about 0.5 ms above the floor is spread over ten small passes (0.02-0.13 ms each), each
  paying its launch and barrier, which pass fusion would remove.
- On W-illus-flat and S-60k round three is level with the CPU path, and the per-tile sweep (`sw_tile`, 4.1 / 7.8 ms on
  W-illus-flat, 4.6 on S-60k) is now half the frame: the delta walk and coverage per 4 x 4 tile, plus the 128-byte data
  slot per tile it writes. That pass and its traffic are what the mechanism costs on large frames; compact records and
  in-register tile data are the engineering left that could cut them, by a margin not measured.
- So on small frames G1 can at best match the CPU path (the floor is a third of W-math's frame), and on large frames
  it is level now. Its standing advantage is the CPU it frees: 0.1-1.7 ms a frame resident, against the 28 threads C0+
  occupies. Its standing cost is that strips and resolve serialise on one GPU (W-illus-flat 1080p: 8.9 + 2.3 ms),
  where C0+ overlaps a CPU build with the previous frame's resolve.

**G1 and untouched tiles.** G1 can keep untouched strip rows (designed, `notes/g1.md`): a per-row 64-bit key summed
over hash(paint index, path, transform, rule, anchor) of the items reaching the row, computed on the CPU from binary64
bounds; clean rows keep their commands and data. Holding rows in place needs per-row slabs, so the strip buffer gets
gaps: decoded content and the resolve's output stay identical to production, its bytes do not (a compaction copy
restores them at about 0.25 ms on W-illus-flat 4K). The same holds at wide-tile grain. An overflow or fault
invalidates every row key. Measured on the CPU above, row grain keeps little on the move workloads; tile grain is the
one worth building on either path.

**Metal.** The frame is CPU-bound: on W-illus-flat the strip build is 16-26 ms on the mini against 4-10 ms of
`cs8b`. Moving strips to the GPU on Metal requires the fixed-point edge rule (FXP) instead of binary64, which changes
output on 2e-4 to 2.5e-2 of pixels within FD15 (section 3). G1 has the rule as a kernel variant (`--rule fxp`, no
binary64 in its modules, every module compiled as MSL by the offline Metal compiler, the clip walk, snap and contour
starts matched to the CPU `FxpBuilder` by offline models) and a Metal backend for its GPU layer: written, not run
on a GPU. Within the resolve, the 16-byte intermediate
costs 0.3-1.1 ms on W-math and 0.8-2.4 ms on W-illus-flat (`y5c` against `cs8b`); tile memory does not pay: the
tile-shader and fragment resolves keep the colour on chip and are still 1.2-2.1x slower than the compute pass (the
cause was not isolated).

**H1-vk.** Measured 0.33 / 1.08 ms on W-math (production's resolve 0.13 / 0.54) and 53.6 ms on W-illus-flat 1080p
(3.54): the row pass (49 ms) keeps per-pixel composite state in device memory, re-derives coverage per fragment and
serialises on the interlock. Structural; stopped.

## 7. How the rest of 2D rides on the winner

Measured with S1's prototype on the L4 (hybrid64, wide 64, 28 threads, GPU at a sustained clock), W-illus with 51
layer targets, clips, filters and gradients, against the same scene flattened:

| | strips (CPU) | upload (ReBAR) | GPU | dispatches |
|---|---|---|---|---|
| W-illus 1080p / 4K | 12.8 / 22.8 ms | 4.3 / 11.8 | 4.93 / 9.70 | 297 |
| W-illus without filters | 13.8 / 23.7 | 5.8 / 11.4 | 1.86 / 5.66 | 97 |
| W-illus-flat (one target) | 12.9 / 22.1 | 5.2 / 12.9 | 0.94 / 2.48 | 2 |

- Layered content costs the strip builder what flat content does: layers, clips and mattes are more draws in more
  targets, all in the strip format. Whatever builds strips (C0+'s CPU builder, or G1, whose buffers are byte-identical)
  carries the compositor unchanged; G1 would take a layer as another step of the same passes.
- The compositor's cost is on the GPU after the strips: layers add 0.9 / 3.2 ms (1080p / 4K), filters 3.1 / 4.0 ms.
  Gradients and image layers are paints (the paints table and the resolve's paint fetch), so an animated gradient
  is a paint-only frame and keeps its coverage; per-sample clips are coverage and follow the geometry key.
- Blend modes and layer composites run in the resolve's colour space per the rendering contract (sRGB-encoded
  blending among overlays), unchanged by any candidate here.
- On Metal, the one-pass resolve straight to the final colour applies to the root target; a nested layer still
  resolves into its own target, which is the intermediate it needs anyway. Unchanged layers are recognised by section
  hash (design 4.6) and keep their target, the compositor's form of coverage reuse.
- S1's flat resolve (0.94 / 2.48 ms) is 2.4-2.5x faster than production's on the same frame (2.32 / 6.00, retaken). S1's
  resolve was not exactness-checked here, so this is a lead for the resolve work, not a margin.

## 8. Memory and overflow

- C0 and C0+: every size is known on the CPU before upload; nothing can overflow on the GPU. Strip buffers: 0.36 /
  1.07 MB a frame (W-math 1080p / 4K), 34 / 68 MB (W-illus-flat), 32 MB (S-60k); paints 48 bytes a draw. The L4
  exposes device-local host-visible memory over the whole 23 GB heap (ReBAR); the transfer-queue delivery needs a
  mapped staging region of one frame's size per frame in flight.
- G1: every variable region has a capacity; a kernel that would pass it records the size it needed and sets a flag;
  the host grows every region to the reported sizes and reruns the frame (and, under coverage reuse, every consumer
  recorded after it). After an overflow every downstream kernel exits early and every loop is hard-bounded (round two
  lost the device once without this). Timed warm-up took 0 retries on W-math, 15 / 20 on W-illus-flat 1080p / 4K and
  10 on S-60k (round two has more regions than round one); warm frames never overflowed. Work memory 51 / 53 MB
  (W-math), 426 / 716 MB (W-illus-flat), 551 MB (S-60k); outputs 7 (W-math), 42 / 85 (W-illus-flat), 33 MB (S-60k). A retry costs one frame's GPU time
  plus reallocation; output bits do not depend on capacity.
- H1: per-pixel state is fixed by the frame size; fragment overflow merges by production's rule, deterministically.

## 9. Limits named

- The 16-bit paint index (65,536 visible draws) is production's command format; G1 and C0+ inherit it and refuse
  S-100k as production does. Widening it is a command-format change for the resolve; not built.
- G1's exactness on the L4 rests on two things outside the Vulkan contract's promises: NoContraction honoured on every
  float op, and DenormPreserve honoured though `shaderDenormPreserveFloat32` is not advertised (a per-device selftest
  checks both).
- Metal has no binary64: a GPU strip builder there computes the FXP rule, so Metal and Vulkan output would differ
  (both within FD15 of the exact reference) unless Vulkan adopts FXP too.
- Metal contracts multiply-adds even in safe math mode: the offline Metal compiler emits `fmuladd` for `a*b+c` under
  `MTLMathModeSafe` (G1's reading; production's Metal backend sets only that and `preserveInvariance`, H1's resolve
  adds clang's contract pragma, which MSL does not honour). Plain multiplies and adds need `#pragma METAL fp
  math_mode(safe)` and `#pragma METAL fp contract(off)`. Same-host identity is unaffected (one binary, one result);
  it may account for part of `cs8b`'s 0.012% one-code differences from the CPU mirror, and any Metal port that claims
  bit identity (FXP's integer arithmetic aside) needs the pragmas. Not checked against production's shaders.

## 10. Housekeeping and what remains provisional

- Code (local branches, never pushed): `spikes/tier0n/{common,tools,cpu,g1,gpu,h1,fxp}`. The whole spike, every
  workstream merged, is on `spike/tier0-native-g1-metal` (the lead's `spike/tier0-native` plus G1's last commits and
  its Metal backend); `spike/tier0-native` is its ancestor and fast-forwards to it. Nothing touches production code
  on `main`; the top-level `CMakeLists.txt` lists `spikes/tier0n` on these branches only.
- G1 after round three, written and not run on a GPU (`notes/g1.md` lists the checks a next gap runs): round four
  (the sweep takes 8 tiles of a pair per subgroup and carries the winding; row assembly back to round two's per-block
  form, which round three made dearer on S-60k; one add per subgroup in place of two atomics per piece), the FXP
  rule as a kernel variant, and the Metal backend. The Mac build passes at the head; the Linux build was last run
  one commit earlier.
- Provisional: the Metal CPU figures (one machine; both takes loaded); G1's whole-frame cost with the resolve (composed from
  its strips and the resolve, not run as one pipeline); the Metal frame composed from separately measured strips and
  resolve; the wide-tile cache (designed); S1's compositor figures (S1's prototype); ReBAR's slow resolve on the L4
  (not traced).
- Not built: the wide-tile cache; a resolve that splits wide tiles on the GPU (C0+'s option e,
  which S1's resolve suggests is worth having); paint-index widening.

## 11. Lifting byte identity (round of 2026-12-11, in progress)

The owner asked whether holding the GPU builder to byte identity with the CPU is what makes it slow. For this round
identity with production's bytes, and between builders, is not required; a ranked candidate meets the visual
properties (bleed 0, FD15, `b_s` as exact point tests, nonzero and even-odd, the anchor rule), same-machine identity
from run to run over order, threads and batch, and writes every pixel every frame; the builder becomes part of the
render preset. G2, a GPU-shaped Tier 0 (FXP's edge rule on both backends, order-free binning with integer sums,
coverage computed inside the resolve, final colour written directly, keyed tile reuse), is being built; the judge
that replaces byte equality is built (`notes/judge.md`: FD15 through `judge_fixtures.py`, the difference from
production's CPU mirror as a distribution, identity hashes, bleed, the Z-* band).

**What the freedom buys a CPU builder: nothing worth having** [untimed; one thread; palladion-cpu for W-illus-flat
and S-60k, the MacBook's CPU for W-math]:

| | production | FXP, float32 or binary64 setup | C0+ |
|---|---|---|---|
| W-illus-flat 1080p / 4K | 146 / 244 core-ms a frame | 185 / 309 (1.26-1.27x) | 120 / 203 (0.82-0.83x) |
| S-60k 1080p | 382 | 474-480 (1.24-1.26x) | 300 (0.79x) |
| W-math 1080p / 4K | 1.73 / 2.88 | 1.19-1.25x | 0.91-0.96x |

FXP's float32 and binary64 setups cost the same, so the binary64 that identity pins is free on a CPU core; FXP's snap
pass and int64 side test cost 19-27% more. The CPU path keeps production's rule through C0+; FxpBuilder stays as the
CPU oracle for GPU output under FXP's rule.

**R1: what fp64 and the correctly rounded primitives cost G1** [timed; L4, G1 at b5a57eaec (round four), the same
binary under each rule, uptime token `cae81ee8…`, 15:22-15:28Z; GPU ms a frame, resident, batch 1, strips only]:

| workload | production's rule (fp64) | FXP's rule | change | where they differ most |
|---|---|---|---|---|
| W-math 1080p / 4K | 0.961 / 1.434 | 0.977 / 1.449 | +2% / +1% | flatten +0.05-0.06 (FXP's grid stage); sw_tile -0.03 |
| W-illus-flat 1080p / 4K | 9.01 / 16.97 | 8.15 / 14.90 | -10% / -12% | pieces 1.77 to 1.02 / 3.70 to 1.98; sw_tile -0.3 / -0.6; flatten +0.3 |
| S-60k 1080p | 12.92 | 12.13 | -6% | pieces 1.92 to 1.21; sw_tile -0.6; flatten +0.6 |
| empty frame 1080p / 4K | 0.286 / 0.303 | 0.332 / 0.350 | +16% | 90 dispatches against 76 |

Under FXP's rule both builders are checked identical to FxpBuilder (selftest; every workload, shuffled repeats,
batches, regimes and widths). Dropping binary64 and the correctly rounded primitives buys 6-12% on heavy frames,
almost all in the piece setup, and FXP's snap stage gives part of it back (on small frames all of it): the arithmetic
identity pins is not what makes G1 slow. Round four's sweep in 8-tile chunks made small frames slower than round
three (W-math 0.96 / 1.43 against 0.79 / 1.24 ms) and heavy frames level (9.01 / 16.97 / 12.92 against 8.93 / 16.80 /
12.86); the comparison above is within one commit. Another checkout's build ran on the L4's CPU from 15:25:30Z (load
7-16): the rows above ran before it; the later fp64 rows' GPU times match their unloaded counterparts within 1-2% and
their CPU columns are inflated.

**The opponent, in throughput terms** (spike B's harness, timed 2026-12-11, `spike/gpu-layer` at c516caa7f, its
findings 5.5: a worker per core, each frame's strips built on one thread, the resolve fused into the output, frames
bit-identical to production's; steady frames per second, strip core-ms a frame per worker at full worker count, GPU
ms a frame):

| machine | workload | fps (production's builder / C0+) | core-ms a frame | GPU ms (busy) | G2 wins below (GPU ms a frame) |
|---|---|---|---|---|---|
| L4 (28 cores) | W-illus-flat 1080p | 131 / 150 | 208 / 184 | 1.1 (11%) | 6.7 |
| L4 | W-illus-flat 4K | 77 / 85 | 357 / 320 | 3.4 (20%) | 11.8 |
| L4 | S-60k 1080p | 97 / 100 | 274 / 269 | 1.0 | 10 |
| L4 | W-math 1080p / 4K | 2,237 / 649 (RGBA8, GPU-bound) | | 0.38 / 1.44 (84% at 1080p) | 0.38 / 1.44 |
| mini (6+4 cores) | W-illus-flat 1080p | 56 / 68 | 165 / 144 | 10.2-10.7 (51-62%) | about 14 |
| mini | W-illus-flat 4K | 32 / 36 | 280 / 250 | 26 (75-80%) | about 27 |
| mini | S-60k 1080p | 44 / 45 | 210 | 10.9 | about 22 |
| mini | W-math 1080p / 4K | 3,084 / 967 | | 0.28 / 0.97 | 0.28 / 0.97 |

On heavy frames the CPU path is bound by its cores and G2 is not; on mathematics frames the CPU path is GPU-bound, so
G2 wins only if its whole frame costs less GPU than the fused resolve. On the mini spike B's fused resolve is
production's at width 64; with `cs8b` (4.1 / 10.5 ms) the CPU path's GPU side would shrink and its frame stay
CPU-bound.

**G2, first battery** [untimed; L4, a52952eed, 15:56-15:58Z, load 0.2-4.1, no foreign GPU process]: GPU output equal
to G2's CPU model byte for byte (RGBA8 and `b_s`) on every frame checked (F-* all frames at 1080p and 4K, Z-*,
S-60k, W-math every 4th, W-illus-flat every 6th, the `-paint` and `-move` files, tile reuse on); on the model FD15
32/32, F-abut-white bleed 0, Z-V1 off 0, `b_s` identical to the FXP oracle. Six passes. GPU ms a frame, 1080p / 4K:
empty 0.33 / 1.24, W-math 0.96 / 2.12, W-illus-flat 86.7 / 48.9, S-60k 31.1 / 42.4, of which the fine pass 0.30 /
1.12, 0.53 / 1.29, 84.2 / 45.2, 26.8 / 37.4; CPU 0.017-2.7 core-ms a frame (100-700x below the one-core build).
Every pass but fine is already small; fine walks every segment of its tile per pixel (W-illus-flat is slower at
1080p than at 4K for that reason) with int64 sample tests and per-pixel local memory. Its rewrite (coverage scaled to
the edges a pixel touches) is under way.

**G2 after its fine-pass rework** [untimed, indicative: L4, bef95ec69, 17:21-17:23Z, a landing's premerge holding the
L4 alongside (no foreign GPU process seen at any step); every check byte-identical to G2's CPU model]. What moved it:
the fine pass first walked every segment of its tile per pixel (W-illus-flat 84 ms at 1080p); a sweep inside the tile
(coverage only for segments meeting a pixel) brought it to 15.8 ms; removing per-thread spills changed little; a cycle
profiler then showed the cost spread over all 47.5 k edged (tile, draw) entries (no long tail) and concentrated in
masked pixels computed one thread over 64 samples; one subgroup per masked pixel and per arc test brought it to 5.8 ms.
The opaque cut (a tile's list cut below its topmost opaque solid) removes 39% of W-illus-flat's entries (12.3 to 7.5 a
tile). GPU ms a frame:

| workload | G2 | the CPU path's bound (spike B) | fps, G2 / CPU path |
|---|---|---|---|
| W-math 1080p / 4K | 0.395 / 0.77 | 0.38 / 1.44 (GPU-bound) | 2,530 / 2,237; 1,300 / 649 |
| W-illus-flat 1080p / 4K | 6.70 / 10.0 | 6.7 / 11.8 (cores) | 149 / 150; 100 / 85 |
| S-60k 1080p / 4K | 9.94 / 18.8 | 10 (cores) / — | 101 / 100 |

G2 spends 0.015-2 CPU core-ms a frame against the CPU path's 144-320 on all 28 cores.

So far, the answer to the owner's question: exact arithmetic was not what made the GPU builder slow (R1: 6-12%);
reproducing the CPU's shape was (G1: a 60-98-pass chain, production's order, the strip buffer; 8.9 + 2.3 ms on
W-illus-flat 1080p). A design shaped by the output reaches the whole CPU path's rate with the CPU idle. The trade
behind the rule: under the CPU path the GPU is 80-89% idle on heavy frames, so both executors together could approach
the sum of their rates (about 1.8x on W-illus-flat 1080p), which needs bit identity between the executors (or
accepting a one-code difference at edges between neighbouring frames) because a render would mix them frame by frame.

**G2, timed** [L4, 17:39-17:41Z, one `tools/measure` call after production's retake, load 0.07 at start and under 2.2
throughout, no other GPU process; commit 977eec4fc (kernels equal to 504eb0a34's, whose only change is the timing
tool's pass list), binary sha256 `af423914326f5c45…`, uptime token `cae81ee8…`; `results/tier0n-g2-timed-l4-1739Z.jsonl`].
GPU ms a frame, batch 1 (batch 8 within 0.05 ms):

| workload | G2, 1080p / 4K | fine pass | CPU core-ms | the CPU path's bound | G2 against it (fps) |
|---|---|---|---|---|---|
| empty frame | 0.083 / 0.248 | 0.05 / 0.19 | 0.01 | | |
| W-math | 0.385 / 0.758 | 0.13 / 0.31 | 0.015 | 0.38 / 1.44 (GPU) | level / 1.9x |
| W-illus-flat | 4.14 / 7.91 | 3.19 / 6.14 | 0.20 / 0.21 | 6.7 / 11.8 (cores) | 1.6x / 1.5x |
| S-60k | 8.41 / 16.2 | 7.18 / 14.6 | 1.4 / 1.7 | 10 (cores) / — | 1.2x |

Writing `b_s` as well: W-math 0.394 / 0.93, W-illus-flat 4.27 / 8.46. Frame classes played in sequence (this binary's
tile key over indices kept nothing on illustration; the key over values, measured on the model since, keeps 117,269
of the 117,702 output-identical W-illus-flat-move tiles and never a changed one): paint only W-math 0.37 / 0.70,
W-illus-flat 5.56 / 11.9, S-60k 8.49 / 16.4; 10% move 0.37 / 0.68, 4.18 / 8.21, 6.92 / 9.55; a wholly unchanged frame
never reaches G2 (the frame key repeats the picture upstream). Coverage kept across frames (one stored form for reuse,
the CPU executor's output and a composite-only entry) is being designed.

**G2 on Metal** [untimed; mini, 2941c3790, shared, 17:37-17:41Z]: byte-identical to G2's CPU model on every check; 4-12x
over the mini's targets (W-illus-flat 1080p 66.9 ms against 14; S-60k 173 against 22; W-math 1.84 against 0.28), every
phase 10-20x its L4 time. Suspects: int64 products (emulated on Apple GPUs) and occupancy (31.3 KB of threadgroup
memory). Apple flushes denormals (Metal selftest of div_rn, sqrt_rn and unfused multiply-add fails; no checked output
reached a denormal): a latent difference from the CPU model, to be closed by the function (flush in the model too, or
avoid denormals in the kernels).

**G2 and frames with 3D** (designed, `notes/g2.md`; not built). Production's 3D frames read Tier 0 through `Y5`: the
overlay's area colour and `b_s` at the four 3D sample positions, so the frame resolve pairs each 3D sample's backdrop
with the overlay's alpha at that sample but with the pixel's area colour. G2's second form keeps `Y5` word for word
and adds the correlation it lacks: per 3D sample, the paint-order `over` of the paints whose coverage contains that
point (the same point tests that give `b_s`), as four fixed-point accumulators a pixel and 32 bytes of halves written
beside or instead of `Y5`'s 16. The resolve then composites colour and coverage from one point per 3D sample. G2
already produces `b_s` exactly; the 2D form's colour before the background is `Y5`'s colour words.

**G2 and the compositor (layers, clips, mattes, blend modes)** [reasoned from the function as built, checked against
it by G2's author; nothing here is built]. As built, G2's function is over production's flat display list: fills (path,
transform, rule, premultiplied colour) composited source-over onto one target. It has no layer, clip, matte or
blend-mode concept, as production's Tier 0 has none (its builders refuse a layer with a clip); S1's prototype expressed
them on strips as more draws into more targets. Nothing in G2's front passes (flatten, count, place, the scans) assumes
one target beyond indexing tiles by position: a target becomes one more coordinate of the tile index, a layout change
rather than a new pass. The fine pass's per-pixel state already suits a group's target: premultiplied fixed-point RGBA
(or KF = 6 fragments in complex pixels) starting transparent, with the background put under only at output. The
flat-target assumptions are four. (1) The opaque cut is valid within one target and only below an opaque draw
composited source-over; inside a group it cuts the group's list only, and a draw with a backdrop-reading blend mode is
never a cut point. (2) One state per pixel, with no stack, and an output step that puts the background under and
quantises to 8 bits; a group needs neither the background nor the quantisation. (3) `b_s` is a product over draws of
(1 - alpha) at each sample point; a group of opacity o transmits 1 - o (1 - the product over its draws), which is not
a per-draw product, so `b_s` needs an accumulator per group depth. (4) The tile key is over the tile's own entries (its
header holds the background, transparent for a group); a group's entry in its parent must carry the child target's
tile keys as values. What each costs in that form: a **clip** is a path flattened and binned like a draw and, in the
fine pass, a per-pixel push whose 64-sample coverage is intersected with the clipped draws' masks; exactness forces
masks wherever a clip edge meets an edged pixel (the complexity rule already does), tiles wholly outside the clip drop
the clipped entries in the coarse list, and tiles wholly inside pay nothing. An **isolated group** (opacity below 1, a
non-normal blend, a filter, a matte) is a target of its own: its draws go through the same dispatches, the fine pass
runs once per nesting depth (children before parents, so dispatches grow with depth, not with the number of groups).
It cannot enter its parent as one colour per pixel without bringing conflation bleed back where its content shares an
edge with a parent draw: to keep zero bleed it carries its complex pixels' fragments into the parent, up to KF = 6
times (a 64-bit mask and four 32-bit colour words) = 144 bytes a complex pixel, 16 bytes a simple pixel, which the
parent applies as masks with the group's opacity. A **matte** is two such targets and a two-source composite op in the
parent. A **blend mode** is a per-entry composite op in the fine pass: separable and non-separable modes apply per
fragment, since fragments carry colour, and the op enters the tile key. S1 measured layers at +0.9 / 3.2 ms and filters
at +3.1 / 4.0 ms of GPU on W-illus over strips (section 7); in G2 the same pixels pass through the same fine arithmetic
once per target, plus the fragment hand-over at group edges, so the order of cost should carry over, unmeasured. So
G2 can carry C2's compositor without giving up a property; the work is a target coordinate in the layout, a
fragment-carrying group entry, a clip push, a `b_s` accumulator per depth and per-depth fine levels. (S1's strip
compositor flattened a group to one colour per pixel; whether that bled at group edges is a question for C2 either
way.)

**A CPU executor of G2's function** (keeping identity between executors in the other direction: the function is defined
once, shaped for the GPU, and a CPU computes it exactly, so one render may mix executors frame by frame or tile by
tile with no pixel moving). Built by the C0+ worker on `spike/tier0-native-cpux` (ce8fbf839, `spikes/tier0n/cpux/`,
`notes/cpux.md`): geometry per draw in parallel (flatten, FXP's snap, G2's bins); tile lists in paint order by
construction (no sort); coverage per busy tile, heaviest first, per pixel row (uniform pixels by one winding, analytic
pixels by an integer area sweep, mask pixels with 64 int32 lanes in AVX2 or NEON). Frame hashes (RGBA8 and `b_s`)
equal G2's CPU model on every frame checked (the four fixtures, W-math every 10th, W-illus-flat every 6th, S-60k all,
the `-move` and `-paint-zero` files; 1080p and 4K; 1 and 28 threads).

[untimed; shared hosts; arms interleaved frame by frame in one run, median of 3; "cpux" up to the join (per-tile
coverage), "+composite" also compositing to RGBA8 on the CPU, "model" G2's CPU model as it stands (a run right after);
t1 core-ms a frame on one thread, full wall ms at the host's count]

| host, load | workload | threads | C0+ | cpux | vs C0+ | +composite | model |
|---|---|---|---|---|---|---|---|
| palladion-cpu, 15-18 | W-illus-flat 1080p | 1 / 28 | 122.7 / 10.7 | 106.2 / 9.2 | -13% / -14% | 206.9 / 16.4 | 1317 / 108 |
| | W-illus-flat 4K | 1 / 28 | 213.3 / 16.8 | 173.6 / 13.7 | -19% / -18% | 461 / 40.4 | 1962 / 194 |
| | S-60k 1080p | 1 / 28 | 189.8 / 13.8 | 206.3 / 16.1 | +9% / +16% | 328 / 21.9 | 1355 / 134 |
| | S-60k 4K | 1 / 28 | 361.6 / 23.6 | 330.8 / 24.5 | -9% / +4% | 622 / 48.6 | 2052 / 190 |
| MacBook CPU, 38-44 | W-math 1080p | 1 / 10 | 1.48 / 0.53 | 1.65 / 0.70 | +11% / +32% | 15.7 / 5.4 | 34.8 / 11.7 |
| | W-math 4K | 1 / 10 | 2.70 / 1.38 | 2.85 / 1.64 | +6% / +19% | 65.3 / 20.2 | 199 / 30.1 |

The S-60k rows ran 18:04:37-18:05:04Z, beside another lane's build on palladion-cpu from 18:04:51Z: disturbed, to be
retaken; the W-illus-flat rows finished before it. The W-math rows ran on the MacBook's CPU at 10 threads under load
38-44, outside the rule for that machine (at most 4 threads, nothing timed above load 30): to be retaken on the L4's
CPU.

So a CPU executor of G2's function costs about what C0+ costs: 13-19% less on W-illus-flat, within 4-16% on S-60k, and
within 6-11% on W-math at one thread (its 10-thread rows are sub-millisecond on a heavily loaded host; a clean row is
pending). What is dear on a core, measured: FXP's snap pass is about 4% of the frame up to the join; int64 side tests
cost a scalar core nothing (64-bit multiply and add cost what 32-bit ones do), and the 64-sample SIMD lanes already run
in int32 exactly without changing the function (f = F + G_k with G_k fitting 32 bits while an edge spans under 8192
px; longer edges fall back lane by lane); the per-tile sort is free (paint order falls out of scanning draws in order);
per-pixel complexity masks fewer pairs than production's per-4x4 rule (647 k against 3.38 M on W-illus-flat); the
64-sample masks are about half the tile work, as in C0+. The one thing dear on a core and cheap on a GPU is the
composite (+100-290 ms on one thread on the heavy workloads). So no change to G2's function is needed for the CPU's
sake, and the join belongs at coverage: the CPU executor hands the GPU per-tile coverage and the GPU only composites.
The form the executor emits naturally: per 16 x 16 tile, its complex pixels (16 rows of 16 bits); per entry in paint
order from the opaque cut up, the draw index and a solid flag, per pixel row the pixels a uniform winding covers and
those its edges touch (16 + 16 bits), and per touched pixel either a simple pixel's coverage at 2^-16 with its four
`b_s` bits (one word) or a complex pixel's 64-sample mask (two words). Plainly packed, a frame is 0.43 / 1.5 MB (W-math
1080p / 4K), 10.3 / 22.6 MB (W-illus-flat) and 18.9 / 32.3 MB (S-60k), against production's strip buffers of 0.36 /
1.07, 34 / 68 and 32 MB.

**Kept coverage and the paint-only frame** [untimed, indicative: L4, bb1959ada, 18:24-18:26Z, another lane's process
present]. The kept-coverage form (`notes/g2.md`, "Kept coverage"; accepted by the design as the join and as lever 2's
stored form) holds per tile, in paint order from the opaque cut, an entry word per draw, row bits for each edged
entry, and per pixel its segments meet one word (a simple pixel's coverage at 2^-16 and four `b_s` bits) or two (a
complex pixel's 64-sample mask); nothing colour-dependent. Its key is 128 bits of order-free sums over tile-local values
(ranks, rule, backdrop, snapped segment ends; a header with frame size, tolerance and the sample pattern). Records equal
the model's on every tile in the canonical serialisation; frames composited from frame 0's records with each frame's
own paints equal the model's render byte for byte (RGBA8 and `b_s`; W-illus-flat-paint, S-60k-paint, W-math-paint,
1080p and 4K). The composite-only entry refuses unless the current frame's geometry key equals the one stored with the
records (refused: a swap keeping the draw count, a removed draw); with the guard bypassed, stored draw indices give
6,444 wrong tiles after a removed draw and 2 after a swap, so the guard carries weight. Kept tiles on frames that are
not paint-only take paints from the current frame's draw at the same rank. GPU ms of a paint-only frame (composite
only, `b_s` on), 1080p / 4K: W-math 0.06 / 0.33, W-illus-flat 0.52 / 1.30, W-illus-flat-paint 0.86 / 5.65 (the 4K
figure under re-measurement), S-60k 0.87 / 1.82: 5-8x below a full G2 frame at 1080p, about half the CPU path's fused
resolve on the same frames, with no CPU work. Writing records costs the fine pass 12-17% (W-illus-flat 3.19 to 3.63 ms,
S-60k 7.20 to 8.17 at 1080p), mostly the key pass over every segment.

**The key's coordinates, and the fade test** [untimed; model and CPU executor]. The kept-coverage key takes segment
ends in absolute frame-grid coordinates. That is right for the design as it stands: a tile is compared only with the
reference frame's tile at the same position, and per tile the key study finds no case of equal key inputs covering
differently. A cache matching tiles across positions would need tile-relative ends plus the tile's in-frame extent
(a segment shared by neighbouring tiles has the same absolute ends in both); that form is noted and not built. On a
fade that takes one draw's opacity from 1 down to 0.55 and back over 16 frames: a large opaque solid above other
content re-keys, at each crossing, exactly the tiles where it is the cut (298 at 1080p, 866 at 4K) and nothing else,
and the frames inside the fade re-key nothing; an edged draw's crossing re-keys nothing (the cut is defined by solids
only); the bottom solid's crossing re-keys nothing (nothing lies below it to cut) and changes only the record's opaque
flag, which the composite's validity check against the current paints catches, recomputing the tile once.
**Composite-only on Metal** [untimed, indicative; mini, bb1959ada]: exact (records from the GPU's own coverage pass
equal the model's per tile; composited frames equal the model's render byte for byte; the swapped-draw variant
refused), 1080p / 4K GPU ms: W-illus-flat 5.69 / 13.8, W-illus-flat-paint 10.6 / 27.7, S-60k 9.17 / 18.4, W-math 0.36
/ 1.34, about 11x the L4; a byte-preserving fix (per-tile entry data staged once in threadgroup memory, entries skipped
per pixel by their row bits) is under way.

**The CPU executor on W-math, timed** [L4's CPU, 18:33:27-18:34:49Z, one `tools/measure` call, no GPU work in the run,
load 1.7-2.7; `tier0n-cpux` at ae1384afe, byte check against G2's model passed first;
`results/tier0n-cpux-wmath-l4-1833Z.jsonl`]. Core-ms a frame at 1 thread / wall ms at 28, every 2nd frame of 60,
median of 5: 1080p C0+ 1.81 / 0.307, the CPU executor to the join 1.84 / 0.398 (+2% / +30%), with the composite on the
CPU as well 37.0 / 3.34; 4K C0+ 3.31 / 0.475, executor 2.95 / 0.931 (-11% / +96%), with the composite 143 / 15.1. Level
at one thread; at 28 threads on this small frame its per-tile list phase (0.16 / 0.56 ms) does not yet scale. The CPU
composite costs 20-50x the coverage: the join belongs at coverage.

**Reuse by reference** [untimed, indicative: L4, 08f1bfe25, 18:32-18:35Z, no other GPU process, load 3-5 from the
model's renders on the CPU]. A frame N reuses tiles from a pinned reference R, compared by key at the same position,
with paints from N's draws at the same rank; every N byte-identical to the model's render at 1080p and 4K, and an
oracle mode (every served tile's record recomputed) finds 0 differing on all three files at both sizes. Tiles served, %
of non-empty tiles, 1080p / 4K, with R 1, 4, 8 and 28 frames back: W-illus-flat-move40 95.8 / 97.5, 95.1 / 96.7, 94.5 /
96.2, 93.7 / 95.5; S-60k-move40 24.9 / 52.4, 14.9 / 39.3, 9.8 / 36.4, 10.7 / 38.2; W-math-move 78-79 / 76-77 at every
distance (15 the farthest it holds). GPU ms of N with a reference against the same frame in full: W-illus-flat-move40
2.05-2.14 / 4.36-4.48 against 3.90 / 7.49 (41-47% less; the fine pass 3.20 to 1.22 and 6.09 to 2.8), almost
independent of distance; S-60k-move40 7.72 (R 1 back) and 8.3-8.6 (4 or more back) against 8.20 at 1080p, where writing
N's own records costs more than the 10-15% of tiles served saves, and 11.4-13.4 against 15.9 at 4K; W-math-move 0.34 /
0.66, unchanged (its fine pass is 0.14 ms). Writing N's records only when N will itself be pinned removes the S-60k
loss. Distance from the reference costs little on the owner's kind of change (a few shapes moving); with 28 frames in
flight the nearest completed frame still serves 94-96% of W-illus-flat's tiles. The paint-only W-illus-flat-paint 4K
row re-measured quietly: 2.82 ms (load 3.4-3.5, no other GPU process; the earlier 5.65 was contention), with a
composite variant that is about 20% slower on the L4 than the plain one, so about 2.3 ms is expected from the plain
kernel.

**The CPU executor on the mini, timed** [mini (M2 Pro, 10 cores), 18:36:01-18:37:30Z, one `tools/measure` call in one
timed gate hold, commit 5095b5e05, start load 2.55; arms interleaved frame by frame, median of 5;
`results/tier0n-cpux-mini-1836Z.jsonl`. These rows predate the foreign-CPU column: the load rule applies at a run's
start, and each row's one-minute load (rising to 5.5) mostly counts the run's own threads; from the next timed run on,
every row records the CPU time of processes other than ours]. Core-ms a frame at 1 thread (a frame-per-core render's
cost) / wall ms at 10 (one frame's latency); "kept" is the executor up to the join with the kept form written:

| workload | C0+ | kept | vs C0+ | of which coverage | kept form |
|---|---|---|---|---|---|
| W-math 1080p / 4K | 1.29 / 0.38; 2.12 / 0.66 | 1.52 / 0.50; 2.38 / 0.95 | +18% / +32%; +12% / +44% | 1.24 / 0.28; 1.86 / 0.49 | 0.1 / 0.2 MB |
| W-illus-flat 1080p / 4K | 101.7 / 15.7; 170.7 / 26.0 | 91.2 / 15.9; 149.8 / 27.4 | -10% / +2%; -12% / +5% | 69.3 / 11.2; 118.1 / 20.7 | 9.1 / 16.9 MB |
| S-60k 1080p / 4K | 126.8 / 21.2; 223.9 / 35.9 | 171.6 / 28.9; 271.4 / 46.3 | +35% / +36%; +21% / +29% | 138.9 / 21.9; 224.9 / 36.8 | 17.4 / 31.0 MB |

The stored form equals G2's model's on the mini (NEON path). Heavy illustration, the case the Mac's mixed mode turns
on, is level or better on ARM; S-60k's per-entry setup (110 k entries) and W-math's serial per-tile passes are the
executor's overheads, being cut.

**The key's quality, as evidence** [untimed; palladion-cpu; every tile of every frame of the nine workload files at
1080p and 4K, 10.87 M tiles]. Truncated to b bits, the key's collisions between distinct inputs (each with different
coverage) against the birthday expectation N(N-1)/2^(b+1): over the global pool with absolute ends (1.61 M distinct
inputs) 294 against 302 at 32 bits, 0 against 1.18 at 40, 0 at 48, 64 and 128; with tile-relative ends and the tile's
extent (1.69 M) 317 against 332 at 32 bits, 3 against 1.3 at 40 (a 14% Poisson tail), 0 beyond; per tile, the design's
comparison (1.78 M), 0 at every width. The lanes behave as a random function on this structured content. A false keep
then has probability 2^-b per changed comparison: over a ten-minute 4K60 video (1.2e9 comparisons) about 0.3 at 32 bits,
1e-3 at 40 and 7e-11 at 64, so at least 64 bits are stored (128 cost 8 bytes a tile more). Equal key inputs with
different coverage: 0 per tile in either form; 50,639 across tiles with absolute ends (a segment shared by neighbouring
tiles has the same ends in both): the absolute key is right for the design's per-position comparison.
