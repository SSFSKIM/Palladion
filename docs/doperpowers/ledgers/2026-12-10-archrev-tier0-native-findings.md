# Archrev spike A: the fastest exact Tier 0, native, per backend — findings

Dispatched 2026-12-10 by the below-the-package design session (`design.md`, section 4.7 and section 7), in two rounds:

- **Round one, byte identity kept** (Part I). With Vulkan 1.4 on the L4 and Metal 4 on Apple silicon used without
  portability constraints, what is the fastest mechanism for Tier 0 that meets production's correctness properties,
  per backend, by what margin over production, and what limits it?
- **Round two, byte identity lifted** (Part II, 2026-12-11; the owner's question). Does holding the GPU builder
  bit-identical to the CPU make it slow, and what does lifting the rule buy? Identity with production's bytes, and
  between builders, is not required. A ranked candidate must:
  - meet the visual properties;
  - be identical to itself on one machine from run to run, over frame order, threads and batch;
  - write every output pixel every frame.

  The builder becomes part of the render preset. The goal is the fastest 2D GPU frame, from resident paths to final
  pixels, on the L4 and the mini, judged in throughput terms against spike B's CPU path. Midway the design session
  asked that identity be kept in the other direction: one function, defined once, with a CPU executor that computes
  it exactly.

Code is on the local branch `spike/tier0-native-g2`, never pushed; `spike/tier0-native` and
`spike/tier0-native-g1-metal` are its ancestors. The CPU executor is on `spike/tier0-native-cpux`. Prototype code lives
under `spikes/tier0n/`, workstream notes under `spikes/tier0n/notes/`, and the timed runs' JSON lines under
`spikes/tier0n/results/`. Nothing on `main` changed.

Machines:
- `palladion-l4`: NVIDIA L4, driver 615.71.10, 28 CPU threads.
- `mini`: Apple M2 Pro, 6+4 cores, Metal 4.
- `palladion-cpu`: builds and CPU rows.
- The MacBook: its CPU only, at most 4 threads, no GPU work.

Claims are marked:
- **[timed]**: taken under `tools/measure` in a granted window, with machine, resolution, workload, commit and uptime
  token (section 5 and Part II list them);
- **[untimed]**: a development run on a shared host; an order of magnitude, never a margin;
- **[code]**: read from source.

## Verdict

**The owner's ruling (2026-12-11, about 21:00Z): "Replace it."** The integer function at 2^-10, with the two denormal
rules, replaces today's 2D coverage function. Identity with production's bytes is dropped. The other identities are
kept: one machine from run to run, and between executors. The visual rules are kept. What this report still carries
after the ruling is evidence for the work that builds it (N5), not for a decision:
- the timed L4 rows at 2^-10;
- the executor's cost on ARM (S-60k: geometry, emit and lists, after the coverage gap was closed);
- the form for frames with 3D (section 19, designed and not built).

**The owner's question: no. The arithmetic identity needs was not what made the GPU builder slow; copying the CPU's
shape was.**
- **R1 isolated the arithmetic** [timed]. G1 is production's function in Vulkan compute. Under FXP's integer edge rule,
  in place of binary64 and correctly rounded float primitives, it builds heavy frames 6-12% faster and mathematics
  frames 1-2% slower.
- **G2 changed the shape** [timed]. G2 is a Tier 0 designed for the GPU. It drops what G1 had to reproduce: production's
  order, its strip buffer, per-4 x 4-tile complexity, a chain of 60-98 dispatches, and a separate resolve. In their
  place it uses FXP's rule, 16 x 16 tiles, order-free integer binning, and coverage computed inside the pass that
  writes the final colour, in seven dispatches. On the L4 it beats the CPU path's whole-machine throughput with the
  CPU idle. On W-illus-flat 1080p it takes 3.87 ms of GPU a frame at 2^-10 (4.14 at 2^-8), against 8.93 ms of G1
  strips plus 2.32 ms of production's resolve.
- **Identity is kept in the other direction.** G2's function is defined once, by its CPU model. As ruled, it is FXP's
  edge rule on a 2^-10 px grid, with two rules fixing its float boundary. The CPU model, a CPU executor, Vulkan on the
  L4 and Metal on the mini compute it byte for byte, the directed denormal test included. A render may therefore
  choose its executor per frame, or per backend, without a pixel moving.

| backend | fastest exact Tier 0 found | margin | what limits it | status |
|---|---|---|---|---|
| Vulkan (L4) | **G2**: resident paths to RGBA8 in seven dispatches, 0.01-3.6 CPU core-ms a frame (S-60k's 3.3-3.6 includes a geometry key computed on every frame; with it computed only for reuse, 2.2 / 2.6, untimed) | **Against the CPU path's throughput** (spike B: a worker per core, one-thread C0+ builds, fused resolve), at 2^-10, 1080p / 4K: W-illus-flat **1.7x / 1.6x** (3.87 / 7.51 ms against 6.7 / 11.8); S-60k **1.2x** at 1080p (8.11 against 10); W-math **1.1x / 2.1x** (0.334 / 0.677 against 0.38 / 1.44, where the CPU path is GPU-bound). **Against production as built** (pipelined, retaken): 4.2x / 3.5x, 3.9x, 2.1x / 1.5x | The fine pass is 81-92% of a heavy frame (W-illus-flat 3.16 / 6.10 ms, S-60k 7.11), spread over every edged (tile, draw) entry and dearest in 64-sample pixels. On W-math, the fixed passes (an empty frame costs 0.087 / 0.264 ms) | timed at 2^-10 (21:05Z); first timed at 2^-8 (17:39Z) |
| Vulkan, frames that reuse | G2's composite-only entry for paint-only frames (split form); tiles served from a pinned reference frame where shapes move | Paint-only W-illus-flat-paint 0.78 / 1.71 ms (split) with no CPU work, 0.5-0.7x the CPU path's fused resolve (1.1 / 3.4 ms). A frame of the move class (`W-illus-flat-move40`) costs 44% / 38% less than the same frame in full with the reference one frame back, and served tiles fall only from 95.8 / 97.5% one back to 93.7 / 95.5% 28 back (untimed) | Records take 17.8 MB (W-illus-flat) and 31.9 MB (S-60k) per pinned 4K frame. On S-60k few tiles repeat (10-52%) | timed at 2^-10 (21:05Z); distances untimed |
| Metal (mini) | **The CPU executor, then G2's split composite on the GPU**, with no mixing. Byte-identical to the L4's frames | A whole render, W-illus-flat 1080p / 4K: 58-62 / 34-37 fps, against production as built at 46 / 22 (1.3x / 1.5-1.7x; indicative, untimed against timed). Level with round one's C0+ and `cs8b` (63 / 37) | The executor's ARM cost on S-60k: 21-28% under round one as a whole render, 16% / 3% dearer than C0+ per core after the ARM work (section 16; 24% / 10% before), untimed. G2 in full on Metal is 3.4-6.9x slower than this path, and mixing the two halves it | untimed; the executor's rows timed |
| CPU, any host | **C0+** for production's function; **the CPU executor** for G2's | The executor against C0+, frame-per-core cost (one thread), timed on the mini at 2^-10: W-illus-flat 9-14% less; W-math 1-19% more; S-60k 10-24% more. On palladion-cpu (x86) after the overhead fix: 0.69-1.05x on all three | S-60k on ARM, as above | timed on the mini and the L4 (W-math); palladion-cpu untimed |
| lost | H1-vk and H1-mtl (hardware raster, round one); G1 under either rule; mixing executors on the Mac | | | timed (H1, G1); untimed (mixing) |

**What each freedom bought, and what reuse added:**

| freedom | what it bought | evidence |
|---|---|---|
| The edge rule: FXP's int64 side test on a snapped grid (2^-8 measured in R1; 2^-10 as ruled), in place of binary64 and correctly rounded float primitives | On the GPU, 6-12% on heavy frames, almost all in the piece setup; light frames 1-2% slower. On a CPU core, nothing: FXP costs 19-27% more than production's rule. On Metal, which has no binary64, it makes a GPU builder possible at all. Exact integer side tests also make atomic order irrelevant, which the order-free binning needs. The grid moved from 2^-8 to 2^-10 at no measured cost | R1 [timed]; sections 12 and 16 [untimed] |
| Production's shape, replaced by seven dispatches, order-free binning, coverage inside the output pass and complexity per pixel. (Per-pixel complexity cannot be separated from dropping the strip buffer: the fine pass decides per pixel what production decides per tile) | Most of the gain. G1's strips plus production's resolve against G2's whole frame (G2 at 2^-8): W-illus-flat 1080p 11.25 to 4.14 ms; S-60k 14.0 to 8.41; W-math 0.92 to 0.385 | G1 round three, production's resolve and G2, all [timed] |
| Simple pixels in fixed point (coverage at 2^-16, colour at 2^-24) in place of float | Integer arithmetic that every executor computes alike, which is what lets the CPU executor and Metal equal the L4. No speed cost found: on Metal its multiplies are 12-14% of the composite, and float does no better | [untimed] |
| The opaque cut: a tile's list cut below its topmost opaque solid | 39% of W-illus-flat's entries removed (12.3 to 7.5 a tile); time not isolated | [counted] |
| Reuse per tile, by a key over values (not a freedom from identity; lever 2) | Paint-only frames 4-11x below the same frame in full; moving-shape frames 38-44% below | [timed at 2^-10] |

What the numbers say, in order of weight:

- **On the L4 the GPU path wins, with the CPU free.** On heavy frames G2 runs at 1.2-1.7x the CPU path's throughput
  on all 28 threads, using 0.4-3.6 ms of one core. On W-math both are GPU-bound: G2 is 1.1x at 1080p and 2.1x at 4K.
  Running both executors at once adds more (section 18; timed; every checked frame byte-equal). Over G2's own timed
  GPU rate, mixing adds 13-27% on the heavy frames (W-illus-flat 4K, S-60k) and nothing at W-illus-flat 1080p. A CPU
  frame still costs the GPU 1.0-3.1 ms of upload and composite, and on S-60k the device thread's packing limits it.
- **On the Mac the answer is the CPU executor plus G2's split composite.** G2's full GPU builder runs every phase
  10-20x slower on the M2 Pro than on the L4, so the GPU there should only composite. Two things made that possible:
  - The split composite, which runs simple pixels and complex pixels in separate kernels (complex pixels compacted
    one a lane), finishes W-illus-flat from kept coverage in 3.57 / 7.14 ms. That is round one's `cs8b` resolve
    time (3.68 / 9.52) or better.
  - The executor builds that coverage at about C0+'s cost on illustration.

  As a whole render this is level with round one's C0+ and `cs8b`, and 1.3x / 1.5-1.7x production as built on
  W-illus-flat (indicative). S-60k is the deficit: 21-28% under round one, which is the executor's remaining ARM cost.
- **Reuse is the larger lever on the owner's kind of change.**
  - A frame where nothing changed never reaches G2: the frame key repeats the picture upstream.
  - A paint-only frame costs 0.05-1.7 ms of GPU and no CPU, 4-11x below the same frame in full.
  - A frame where a few shapes move reuses 94-96% of W-illus-flat's tiles from the nearest completed frame, even with
    28 frames in flight. That is exact, guarded by a 128-bit key over values; the composite-only entry refuses unless
    the geometry key matches.
- **Where the function as ruled (2^-10) changes Tier 0's output.** These figures are against production's CPU mirror,
  on the model, which every executor equals (section 14).
  - Colour differs on 9.2e-4 (W-math 1080p) to 0.145 (S-60k 1080p) of pixels. 78-97% of the differing pixels are
    within two codes, and none is above 13 (W-illus-flat's worst is 9).
  - `b_s` differs on 0 to 3.1e-4 of pixels, at sample points the two edge rules place on opposite sides of an edge.
  - Bleed is 0, the anchor band is 0, every pixel is written, and FD15 is met on all 32 fixture renders, at
    production's margins or better on every fixture except F-axis 4K, 0.12 dB below.
  - **G2 is nearer the exact image than production.** Its whole-frame RMS error is lower on all nine frames checked,
    and at the worst pixel of every workload and size G2 is 0.2-5.9 codes from exact against production's 7.7-16.9.
    Most of the change is per-pixel complexity and exact area, where production masks a whole 4 x 4 tile.
  - The grid study (section 14) is why the grid is 2^-10. At 2^-8 the integer edge rule moved mathematics pixels
    away from exact, 37,655 of them by more than half a code on W-math 1080p; at 2^-10 it is 427. FD15's F-axis 4K
    loss is gone too.
- **Identity in the other direction costs little.** The CPU executor equals the model byte for byte on every check.
  The composite is the one step dear on a core and cheap on a GPU (20-50x the coverage on the CPU), so the executors
  join at coverage: the CPU hands the GPU kept per-tile coverage and the GPU only composites.
- **What exactness and the masks cost (section 22, 2026-12-12, untimed).** Measured under the owner's rule that a
  constraint capping speed is challenged:
  - On Metal, float32 coverage would render G2's heavy frames 1.6-2.0x faster than the integer function. An exact
    division (the same function, bit for bit, without the software 64-bit division) recovers 30-54% of that and joins
    the executors on both backends. Even float32 leaves G2 alone 2.4-3.6x below the Mac's CPU form and would lift an
    ideal mixed Mac render only 6-8% beyond the exact division, so nothing goes to the owner.
  - 64 samples stay: 32 samples buy 3-9% at FD15's coverage cap, 16 fail F-coverage, and no masks, which would buy
    1.19-1.34x on the Mac's CPU form [timed], bleed at every abutting edge.

**Round one's answer, byte identity kept** (Part I). Strips are byte-identical to production's throughout.
- **Vulkan: C0+.** Production's strip function, restructured on the CPU, with coverage kept across frames and strips
  delivered through the transfer queue. It is 1.7-1.9x production end to end on the L4 [timed].
- **G1** builds heavy frames as fast as 28 CPU threads and light ones 2.3x slower, while leaving the CPU free.
- **Metal: C0+'s strips and `cs8b`.**
- **Hardware raster lost on both backends.**

Production defects found, all of performance:
1. Production's Metal resolve at its default wide-tile width of 64 is 2.6-2.8x slower than at width 8 on heavy frames.
2. Withdrawn: a 38.6 ms pipelined W-illus-flat frame, taken under this spike's own load. Retaken quiet, it is 16.2 ms.

**Provisional, and why:**
- G2's figures and the L4 mixed rows are timed at 2^-10 (section 15.1, section 18). The reuse, composite-only and
  mixed figures quoted from development runs, and every round-two Metal figure, are untimed, from shared hosts.
- The Mac's whole-render rows are untimed and compared with production's timed ones.
- The executor's S-60k cost on ARM was worked to its stopping point (section 16, untimed): 16% / 3% over C0+ per
  core at 1080p / 4K.
- The float boundary rests on an argument, plus tests that pass on every executor, Metal included, where the rules
  are shown to matter.
- From round one: the mini's CPU rows (both takes loaded), the composed frames, the wide-tile cache (designed only),
  and S1's compositor figures.

# Part I. Round one: byte identity with production kept

Sections 1-10 are round one's findings, corrected where later evidence moved them (production's baseline,
retaken quiet, in section 5). Where round two supersedes a conclusion, the Verdict says so.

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
production's rule kept on Vulkan so the bit-identity proof stands (superseded: the ruled function uses the integer
rule on every backend, Part II). Details: `spikes/tier0n/notes/fxp.md`.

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
| L4 (NVIDIA L4, driver 615.71.10; strips at 28 threads) | production as built, C0+ (stages, delivery, classes, move) | d6e2fb9ae | boot id `cae81ee8…` | 1.5-9.6 (our own 28-thread rows raise it); production's row below is the 17:39Z retake, at 0.07 (provenance in section 11) |
| L4 | G1 round two | b03b52266 | `cae81ee8…` | 0.4-3.1 |
| L4 | G1 round three (14:14-14:17Z, after its identity check passed) | 8d4bcc479 | `cae81ee8…` | 0.4-0.8 |
| L4 | H1-vk trim set | a46f36694 | `cae81ee8…` | 0.8-2.5 |
| L4 | S1's prototype (`spike/s1` at 5197ba0, built outside the repository), script at d87c6175a | d87c6175a | `cae81ee8…` | 2.3 |
| mini (Apple M2 Pro, 10 threads) | H1-mtl variants and production's Metal resolve | 9c178d53f | boot session `29CB8E2C…` | 5.5-10.1 |
| mini | production as built, C0+ (stages, classes) | e022514c5 | boot time `1793222…` | 7.5-8.3 |
| mini, retake (15:18-15:21Z) | production's Metal resolve and replay, cs8b / y5b / tile, C0+ stages and classes, same binaries; script at 06842a110 | 9c178d53f, e022514c5 | boot session `29CB8E2C…` | 2.75 at start; 7 in the resolves; 43-48 from macOS daemons (Spotlight indexing a fresh checkout) through the CPU sections |

The first takes ran 2026-12-11 between 13:40 and 14:03Z, then G1 round three at 14:14Z and the mini retake at
15:18Z, each section under one `tools/measure` call; on the L4 the GPU held no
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
starts matched to the CPU `FxpBuilder` by offline models) and a Metal backend for its GPU layer, which round two
runs G2 on (section 15.4). Within the resolve, the 16-byte intermediate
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
  (both within FD15 of the exact reference) unless Vulkan adopts FXP too. G2 does, on both backends (section 13).
- Metal contracts multiply-adds even in safe math mode: the offline Metal compiler emits `fmuladd` for `a*b+c` under
  `MTLMathModeSafe` (G1's reading; production's Metal backend sets only that and `preserveInvariance`, H1's resolve
  adds clang's contract pragma, which MSL does not honour). Plain multiplies and adds need `#pragma METAL fp
  math_mode(safe)` and `#pragma METAL fp contract(off)`. Same-host identity is unaffected (one binary, one result);
  it may account for part of `cs8b`'s 0.012% one-code differences from the CPU mirror, and any Metal port that claims
  bit identity (FXP's integer arithmetic aside) needs the pragmas. Not checked against production's shaders.

## 10. Housekeeping and what remains provisional

- Code (local branches, never pushed): `spikes/tier0n/{common,tools,cpu,g1,gpu,h1,fxp,g2}`. The whole spike, every
  workstream merged, is on `spike/tier0-native-g2`; round one's `spike/tier0-native` and `spike/tier0-native-g1-metal`
  are its ancestors. The CPU executor is on `spike/tier0-native-cpux`. Nothing touches production code
  on `main`; the top-level `CMakeLists.txt` lists `spikes/tier0n` on these branches only.
- G1 after round three: round four (the sweep takes 8 tiles of a pair per subgroup and carries the winding) and the
  FXP rule as a kernel variant ran in round two's R1 (section 12); the Metal backend of the spike's GPU layer
  (`spikes/tier0n/gpu/`) runs G2 on the mini (section 15.4).
- Provisional: the Metal CPU figures (one machine; both takes loaded); G1's whole-frame cost with the resolve (composed from
  its strips and the resolve, not run as one pipeline); the Metal frame composed from separately measured strips and
  resolve; the wide-tile cache (designed); S1's compositor figures (S1's prototype); ReBAR's slow resolve on the L4
  (not traced).
- Not built: the wide-tile cache; a resolve that splits wide tiles on the GPU (C0+'s option e,
  which S1's resolve suggests is worth having); paint-index widening.

# Part II. Round two: byte identity lifted

## 11. The rules, the judge and the opponent

**The rules.** Identity with production's bytes, and between builders, is not required. A ranked candidate meets
three requirements:
- **The visual properties.** Bleed 0, FD15, `b_s` as exact point tests, nonzero and even-odd, the anchor rule.
- **Same-machine identity** from run to run, over frame order, threads and batch.
- **Every pixel written** every frame.

The builder becomes part of the render preset. Midway the design session reversed the direction of identity. The new
function is defined once and may be shaped for the GPU, and a CPU executor computes it exactly, so one render may mix
executors frame by frame. The proof that an executor computes the function is byte equality with the function's CPU
model.

**The judge** replaces byte equality with production (`spikes/tier0n/common/include/tier0n/judge.h`,
`notes/judge.md`). It checks:
- FD15, through `perf/tools/pdl/judge_fixtures.py`, by a shim or by the candidate's own tool;
- the difference from production's CPU mirror, as a distribution (pixels differing, a histogram by 8-bit codes, the
  worst, the same for `b_s`, pixels left unwritten);
- identity hashes over threads, repeats and shuffles;
- bleed on the F-abut-* fixtures;
- the deep-zoom band on Z-*.

Its oracles are production's builder (binary64 rule) and FXP's (production's builder under FXP's rule), each resolved
by production's CPU mirror.

**The opponent, in throughput terms.** These are spike B's figures, taken by its harness (timed 2026-12-11,
`spike/gpu-layer` at c516caa7f, its findings 5.5). The CPU path there runs:
- a worker per core;
- each frame's strips built on one thread;
- the resolve fused into the output;
- frames bit-identical to production's.

Below are steady frames per second, strip core-ms a frame per worker at the full worker count, and GPU ms a frame.

| machine | workload | fps (production's builder / C0+) | core-ms a frame | GPU ms (busy) | G2 wins below (GPU ms a frame) |
|---|---|---|---|---|---|
| L4 (28 threads) | W-illus-flat 1080p | 131 / 150 | 208 / 184 | 1.1 (11%) | 6.7 |
| L4 | W-illus-flat 4K | 77 / 85 | 357 / 320 | 3.4 (20%) | 11.8 |
| L4 | S-60k 1080p | 97 / 100 | 274 / 269 | 1.0 | 10 |
| L4 | W-math 1080p / 4K | 2,237 / 649 (RGBA8, GPU-bound) | | 0.38 / 1.44 (84% at 1080p) | 0.38 / 1.44 |
| mini (6+4 cores) | W-illus-flat 1080p | 56 / 68 | 165 / 144 | 10.2-10.7 (51-62%) | about 14 |
| mini | W-illus-flat 4K | 32 / 36 | 280 / 250 | 26 (75-80%) | about 27 |
| mini | S-60k 1080p | 44 / 45 | 210 | 10.9 | about 22 |
| mini | W-math 1080p / 4K | 3,084 / 967 | | 0.28 / 0.97 | 0.28 / 0.97 |

On heavy frames the CPU path is bound by its cores and G2 is not. On mathematics frames the CPU path is GPU-bound, so
G2 wins only if its whole frame costs less GPU than the fused resolve. On the mini, spike B's fused resolve is
production's at width 64. With `cs8b` (4.1 / 10.5 ms) the CPU path's GPU side would shrink and its frame would stay
CPU-bound.

**Round two's timed runs** (uptime token `cae81ee8…` on the L4; on the mini, a timed gate hold):

| machine | what ran | commit | when, load (1 min) | raw lines |
|---|---|---|---|---|
| L4 | R1: G1 under production's rule and under FXP's, the same binary | b5a57eaec | 15:22-15:28Z; 0.4-3 until another checkout's build at 15:25:30Z (7-16; the rows after it have inflated CPU columns, and their GPU times match unloaded counterparts within 1-2%) | `results/tier0n-g1-{fp64,fxp}-l4-20261211T1522Z.jsonl` |
| L4 | production as built, retaken (`pld-tier0-gpu` replay) | d6e2fb9ae | 17:39Z; 0.07 at start, under 2.2 | `results/tier0n-prod-retake-l4-1739Z.jsonl` |
| L4 | G2 (kernels equal to 504eb0a34's; binary sha256 `af423914326f5c45…`) | 977eec4fc | 17:39-17:41Z, same call; under 2.2; no other GPU process | `results/tier0n-g2-timed-l4-1739Z.jsonl` |
| L4 | the CPU executor on W-math (no GPU work) | ae1384afe | 18:33:27-18:34:49Z; 1.7-2.7 | `results/tier0n-cpux-wmath-l4-1833Z.jsonl` |
| mini | the CPU executor and C0+ (no GPU work) | 5095b5e05 | 18:36:01-18:37:30Z; 2.55 at start, rising to 5.5 under its own threads | `results/tier0n-cpux-mini-1836Z.jsonl` |
| L4 | G2 at 2^-10 (mul32, split composite; binary `7c649d328e097626`), then the mixed rows (`tier0n-mixed` `89afd8a6ce151b6a`, 9e6c6a800), under one `tools/measure` in one hold | 8c768d488 | 21:05:21-21:09:15Z; 0.02 at start, under 0.3 through G2's batch, rising to 13 under the mixed rows' own workers; foreign CPU 0-0.16 cores | `results/tier0n-g2-timed-l4-g10-2104Z.jsonl`, `results/tier0n-cpux-mixed-l4-timed-g10-2107Z.jsonl` |
| mini | the CPU executor at 2^-10 and C0+ (no GPU work), after the overhead fix | 28608e518 | 20:18:42-20:21:46Z; 2.16 at start; foreign CPU 0.5-1.2 cores | `results/tier0n-cpux-mini-g10-2018Z.jsonl` |

Rows from 18:40Z on (the last three above) also record the CPU time of processes other than ours (the foreign-CPU
column); the rows before them predate it.

## 12. What the freedom buys a builder of production's shape

**On a CPU core: nothing worth having** [untimed; one thread; palladion-cpu for W-illus-flat and S-60k, the MacBook's
CPU for W-math]:

| | production | FXP, float32 or binary64 setup | C0+ |
|---|---|---|---|
| W-illus-flat 1080p / 4K | 146 / 244 core-ms a frame | 185 / 309 (1.26-1.27x) | 120 / 203 (0.82-0.83x) |
| S-60k 1080p | 382 | 474-480 (1.24-1.26x) | 300 (0.79x) |
| W-math 1080p / 4K | 1.73 / 2.88 | 1.19-1.25x | 0.91-0.96x |

FXP's float32 and binary64 setups cost the same, so the binary64 that identity pins is free on a CPU core. FXP's snap
pass and int64 side test cost 19-27% more. The CPU path keeps production's rule through C0+.

**R1: what fp64 and the correctly rounded primitives cost G1** [timed]. Same binary under each rule; GPU ms a frame,
resident, batch 1, strips only:

| workload | production's rule (fp64) | FXP's rule | change | where they differ most |
|---|---|---|---|---|
| W-math 1080p / 4K | 0.961 / 1.434 | 0.977 / 1.449 | +2% / +1% | flatten +0.05-0.06 (FXP's grid stage); sw_tile -0.03 |
| W-illus-flat 1080p / 4K | 9.01 / 16.97 | 8.15 / 14.90 | -10% / -12% | pieces 1.77 to 1.02 / 3.70 to 1.98; sw_tile -0.3 / -0.6; flatten +0.3 |
| S-60k 1080p | 12.92 | 12.13 | -6% | pieces 1.92 to 1.21; sw_tile -0.6; flatten +0.6 |
| empty frame 1080p / 4K | 0.286 / 0.303 | 0.332 / 0.350 | +16% | 90 dispatches against 76 |

Under FXP's rule both builders are checked identical to FxpBuilder: selftest, every workload, shuffled repeats,
batches, regimes and widths. Dropping binary64 and the correctly rounded primitives buys 6-12% on heavy frames, almost
all in the piece setup. FXP's snap stage gives part of it back, and on small frames all of it. The arithmetic that
identity pins is not what makes G1 slow.

Round four's sweep, which takes 8-tile chunks, made small frames slower than round three (W-math 0.96 / 1.43 against
0.79 / 1.24 ms) and left heavy frames level (9.01 / 16.97 / 12.92 against 8.93 / 16.80 / 12.86). The comparison above
is within one commit.

## 13. G2: a Tier 0 shaped for the GPU [code]

G2's function is defined by its CPU model (`spikes/tier0n/g2/src/model.{h,cpp}`); `notes/g2.md` states it in full. The
GPU kernels (Slang; Vulkan on the L4, Metal on the mini) equal the model byte for byte, RGBA8 and `b_s` halves, and
that equality is the proof that the GPU computes the function.

- **Geometry.** Production's flatten (its view and tolerance), then FXP's grid: segments snapped to 2^-10 px (2^-8 as
  first built), and the edge rule as an exact int64 side test over the rows an edge spans. So `b_s` equals FXP's oracle
  at F = 10 bit for bit.
- **Tiles of 16 x 16 px.** A segment is listed in every tile its box meets and adds a backdrop delta where it crosses
  a tile-row top line. A tile's backdrop per draw is a prefix of integer deltas, so the binning order is free (atomics,
  then a rank sort restores paint order per tile).
- **Per pixel and draw**, the coverage is one of:
  - *solid*;
  - *uniform*: one winding;
  - *analytic*: at most 8 segments forming one open chain, monotone in x or y, with the winding integral as an integer
    at 2^-16 per pixel; exact, because the winding then takes two adjacent values;
  - *mask*: 64 point samples on FXP's snapped pattern.
- **Complexity is per pixel.** A pixel that two edged draws meet resolves with production's fragment rule (KF = 6,
  fixed point, masks). Simple pixels composite in fixed point at 2^-24.
- **The opaque cut.** A tile's list is cut below the topmost draw that covers the whole tile with an opaque paint.
- **Output.** The final colour over the frame's background, by the judge's rule, written straight to RGBA8. `b_s` is
  the transmittance product at the four 3D sample positions, in paint order, as production computes it.
- **The float boundary**, ruled into the function (section 14): denormal input floats are flushed to a zero of the
  same sign on the host, and a curve's direction is chosen with coordinates below 2^-100 px taken as 0.

The passes are seven dispatches with no host round trip:

| pass | work |
|---|---|
| P0 | draws: their tiles from the path's bounds through the transform |
| P1 | prep: counters reset, the draws' counts scanned to bases |
| P2 | count: flatten, snap; per segment a count in every path tile it meets, plus the backdrop deltas (atomics) |
| P3 | rows: the backdrop prefix, the class and the entry count per tile |
| P4 | scan: the tiles' entry offsets |
| P5 | place: entries into their tiles; flatten again and place every incidence |
| P6 | fine: a group per tile, a thread per pixel |

The fine pass, per tile:
- loads and rank-sorts the tile's entries;
- applies the opaque cut;
- computes the tile key;
- marks complexity;
- computes coverage per edged entry: a thread per segment and pixel row, then a thread per pixel, with a subgroup per
  64-sample pixel;
- composites and writes.

Every region that must start at zero is zeroed by its last reader. Every loop has a hard bound. An overflow re-runs the
frame with grown regions.

Where the freedoms sit against production:

| | production (identity) | G2 |
|---|---|---|
| edge rule | binary64 canonical edges | FXP's 2^-10 grid, int64 side test (no binary64, so Metal-capable) |
| binning order | serial: draw, then row, then x | atomics; per-tile order restored by a rank sort |
| strip buffer | 4 x 4 tiles, wide tiles of 64, commands and data, then a resolve | none: the fine pass composites from the segments |
| complexity | per 4 x 4 tile | per pixel |
| simple-pixel arithmetic | float `over`, coverage as a byte | fixed point at 2^-24, coverage at 2^-16 |
| analytic rule | `single_arc`, with a contact test of every pair | one open chain, monotone in x or y |
| opaque cut | none | below the topmost opaque solid |
| reuse | the whole frame, classed as geometry, paint or none | per tile, by a key over values (section 17) |

Two pairs cannot be separated. Dropping the strip buffer and per-pixel complexity come together, because the fine pass
decides per pixel what production decides per tile. The edge rule and order-free binning come together, because exact
integer side tests are what make atomic order irrelevant.

## 14. G2's correctness, and how far its pixels are from production's

**The GPU computes the function** [untimed]. On the L4 and on the mini, G2's GPU output equals its CPU model byte for
byte (RGBA8 and `b_s`) on every frame checked. That covers:
- the F-* fixtures, all frames at 1080p and 4K;
- Z-*;
- S-60k, all frames;
- W-math every 4th frame and W-illus-flat every 6th;
- the `-paint` and `-move` files, with tile reuse on.

After pass 0 in order, later passes run shuffled and batched against pass 0's hashes. Every later change to the
kernels was checked the same way before a figure was taken.

**The function as ruled: FXP's edge rule on a 2^-10 px grid** (the design's ruling, 2026-12-11, from the grid study
below; model, kernels and judge at 776cc5e76, re-baselined at 72b2f51fc with 192 frame hashes). Unless marked 2^-10, G2 figures
in sections 15.2-15.4, 17 and 18's first rows were taken at 2^-8. The grid changes no tile, complexity rule, coverage
form or pass, and it costs the CPU executor nothing measurable (section 16, the grid's own A/B).

**The properties at 2^-10, on the model** [untimed; CPU]:
- **Bleed 0** on F-abut-white, all 8 frames.
- **The deep-zoom band** Z-V1: 0 px off. V0a and V2 are also 0; V0b, the failing form the fixture keeps on purpose,
  fails as before.
- **`b_s`** identical to FXP's oracle at F = 10 on every pixel of every frame judged.
- **Every pixel written**: 0 unwritten.
- **Identity**: each (frame, scale) hashes the same on every render.
- **The same bytes on every executor**: the model, the CPU executor, Vulkan on the L4 and Metal on the mini, on every
  check (sections 14-17), the denormal files included.
- **FD15**: 32 of 32 renders pass. Side by side with production through the same script and RGBA8 form (1080p / 4K,
  the worst of frames 0-3; "worst" codes are against the exact-area reference):

| fixture, 1080p / 4K | production (binary64 rule, production's resolve) | G2 at 2^-10 (as ruled) | G2 at 2^-8 (the study) | FXP's oracle at 2^-8 |
|---|---|---|---|---|
| F-abut-white | 62.93 / 66.34 dB; bleed 0 / 0; worst 16 / 14 | 63.19 / 66.46 dB; bleed 0 / 0; worst 12 / 13 | 62.95 / 66.33 dB; bleed 0 / 0; worst 12 / 13 | 62.73 / 66.23 dB; bleed 0 / 0; worst 16 / 16 |
| F-abut-color | 56.91 / 59.92 dB; worst 18 / 19 | 56.94 / 59.93 dB; worst 18 / 19 | 56.92 / 59.91 dB; worst 18 / 18 | 56.91 / 59.91 dB; worst 18 / 18 |
| F-axis | 66.79 / 73.16 dB; worst 9 / 8 | 66.79 / 73.04 dB; worst 8 / 8 | 67.07 / 71.00 dB; worst 8 / 7 | 66.98 / 70.97 dB; worst 8 / 8 |
| F-coverage | 56.79 / 59.96 dB; error max 0.0795 / 0.0702, RMS 0.0112 / 0.0109 | 57.26 / 60.13 dB; error max 0.0712 / 0.0690, RMS 0.0106 / 0.0107 | 57.23 / 60.08 dB; error max 0.0712 / 0.0690, RMS 0.0106 / 0.0107 | 56.76 / 59.91 dB; error max 0.0724 / 0.0730, RMS 0.0112 / 0.0110 |

At 2^-10 G2 meets production's margins or better on every fixture except F-axis 4K, 0.12 dB below; 2^-8 lost 2.2 dB
there. These are the RGBA8 form; section 3's FXP and production figures are the float form, so they differ slightly.

**How far G2's pixels are from production's, at 2^-10** [untimed; `tier0n-g2-diff` at grid 10, checked equal to the
2^-10 model bit for bit on all 60 frame-sizes judged (7b26daad8); its replica of production's resolve equals
production's mirror at every pixel]. The
frames are W-math every 10th, W-illus-flat every 6th and S-60k all. Each differing pixel is counted by its largest
channel difference in 8-bit codes:

| workload | frames | share differing | 1 code | 2 | 3-5 | 6-13 | above 13 | worst |
|---|---|---|---|---|---|---|---|---|
| W-math 1080p | 12 | 9.2e-4 | 13,972 | 3,782 | 4,329 | 751 | 0 | 11 |
| W-math 4K | 12 | 1.09e-3 | 97,967 | 3,159 | 6,041 | 1,023 | 0 | 11 |
| W-illus-flat 1080p | 10 | 1.20e-2 | 212,672 | 26,671 | 9,001 | 199 | 0 | 9 |
| W-illus-flat 4K | 10 | 6.10e-3 | 433,036 | 55,099 | 17,148 | 324 | 0 | 8 |
| S-60k 1080p | 8 | 1.45e-1 | 1,562,053 | 504,077 | 327,651 | 15,163 | 0 | 12 |
| S-60k 4K | 8 | 7.97e-2 | 3,805,470 | 905,341 | 555,627 | 23,054 | 0 | 13 |

No pixel differs by more than 13 codes. W-math 4K's share is above 2^-8's because of one horizontal line whose exact
value sits 0.012 code from a rounding boundary: the finer grid moves the edge toward exact and flips the line by one
code (72,963 of its edge-rule pixels).

`b_s` against production at 2^-10, pixels differing summed over the frames judged, 1080p / 4K: W-math 39 / 68
(1.6e-6 / 6.8e-7), W-illus-flat 0 / 0, S-60k 5,131 / 10,728 (3.1e-4 / 1.6e-4). Against FXP's oracle at F = 10 it is 0
everywhere: the edge rule is the only cause.

By cause, the share of each workload's differing pixels (the chain and its checks as described below; full buckets
per cause in the study's `g10/tables.md`):

| cause | W-math 1080p | W-math 4K | W-illus-flat 1080p | W-illus-flat 4K | S-60k 1080p | S-60k 4K |
|---|---|---|---|---|---|---|
| edge rule | 1,186 (5.2%) | 74,458 (68.8%, the line) | 27,910 (11.2%) | 55,901 (11.1%) | 46,842 (1.9%) | 99,510 (1.9%) |
| complexity (per pixel against per 4 x 4 tile) | 2,695 (11.8%) | 2,192 (2.0%) | 185,991 (74.8%) | 351,476 (69.5%) | 2,041,751 (84.8%) | 3,930,891 (74.3%) |
| analytic rule | 8,553 (37.5%) | 8,159 (7.5%) | 4,687 (1.9%) | 9,339 (1.8%) | 110,935 (4.6%) | 287,628 (5.4%) |
| coverage precision (always 1 code) | 7,394 (32.4%) | 19,083 (17.6%) | 26,215 (10.5%) | 81,714 (16.2%) | 161,139 (6.7%) | 846,652 (16.0%) |
| fixed-point composite | 0 | 0 | 2 | 8 | 103 | 184 |
| fragment merge | 0 | 0 | 25 | 14 | 9 | 1 |
| area arithmetic | 38 | 145 | 45 | 203 | 213 | 2,074 |
| two or more causes | 2,968 (13.0%) | 4,153 (3.8%) | 3,668 (1.5%) | 6,952 (1.4%) | 47,952 (2.0%) | 122,552 (2.3%) |

**Against the exact answer, at 2^-10** (the box-filtered exact value from `pld-exact`'s renderer at 1e-5 px chords).
At the worst pixel of every workload and size, G2 is nearer exact:

| worst pixel | cause | distance from exact (codes): G2 / production |
|---|---|---|
| W-math 1080p f0, 11 codes | analytic rule: G2 exact area, production a 20/64 mask | 5.9 (the flatten tolerance both share) / 16.9 |
| W-math 4K f0, 11 codes | analytic rule | 0.24 / 10.8 |
| W-illus-flat 1080p f24, 9 codes | complexity: G2 simple, production's 4 x 4 tile complex | 5.4 / 14.4 |
| W-illus-flat 4K f6, 8 codes | complexity and edge rule | 0.31 / 7.7 |
| S-60k 1080p f4, 12 codes | complexity | 0.43 / 11.6 |
| S-60k 4K f0, 13 codes | complexity | 0.40 / 12.6 |

Whole frames against the exact image (1e-3 px chords), RMS error in codes, G2 / production. G2 is lower on all
nine:

| workload | frames | RMS, G2 / production |
|---|---|---|
| W-math | f0 1080p, f110 1080p, f0 4K | 0.167 / 0.176, 0.169 / 0.183, 0.126 / 0.129 |
| W-illus-flat | f54 1080p, f0 1080p, f0 4K | 0.452 / 0.459, 0.454 / 0.461, 0.362 / 0.366 |
| S-60k | f0 1080p, f1 1080p, f0 4K | 1.03 / 1.14, 1.03 / 1.13, 0.756 / 0.818 |

The six worst pixels above are each workload's and size's worst; within single frames there are pixels the other
way (S-60k f0 (1610, 25): G2 9.7 codes from exact, production 0.4; W-illus-flat f54 (107, 430): 5.6 against 3.4). On
W-math 4K production is nearer at more of the differing pixels (6,544 against 1,377). These are the long line's
one-code flips, each within 0.03 code of a rounding boundary, and the RMS still favours G2.

The edge rule no longer pulls mathematics away from exact. On W-math f0 1080p it moves 122 pixels: 32 more than half
a code away from exact, 46 toward it. At 2^-8 it moved 3,485, production nearer at 3,248.

**The study that led to the grid ruling** (at 2^-8, the grid as first built). The tables below are the first
measurement of G2's distance from production. Their edge-rule rows and the grid study after them are what the ruling
rests on.

**How far G2's pixels were from production's at 2^-8** [untimed; the model, which the GPU equals; G2's model at
bb1959ada].
The frames are W-math every 10th, W-illus-flat every 6th and S-60k all, at 1080p and 4K. Each pixel's difference is
its largest channel difference in 8-bit codes. "Share" is the share of pixels that differ. The next columns split
those differing pixels by the size of their difference:

| workload | against | frames | share differing | 1 code | 2 | 3-5 | 6-13 | above 13 (pixels) | worst | `b_s` differing |
|---|---|---|---|---|---|---|---|---|---|---|
| W-math 1080p | production | 12 | 2.48e-3 | 82.9% | 7.7% | 8.1% | 1.2% | 0 | 11 | 4.6e-6 |
| | FXP | | 8.74e-4 | 55.7% | 21.9% | 19.3% | 3.0% | 0 | 11 | 0 |
| W-math 4K | production | 12 | 4.80e-4 | 77.1% | 6.7% | 14.0% | 2.2% | 0 | 11 | 3.4e-6 |
| | FXP | | 3.51e-4 | 75.7% | 8.9% | 12.6% | 2.8% | 0 | 11 | 0 |
| W-illus-flat 1080p | production | 10 | 1.54e-2 | 80.7% | 15.0% | 4.2% | 0.1% | 3 | 26 | 0 |
| | FXP | | 1.07e-2 | 88.1% | 8.3% | 3.5% | 0.1% | 0 | 9 | 0 |
| W-illus-flat 4K | production | 10 | 7.82e-3 | 81.0% | 15.1% | 3.8% | 0.1% | 0 | 9 | 0 |
| | FXP | | 5.50e-3 | 88.0% | 8.7% | 3.3% | 0.1% | 0 | 8 | 0 |
| S-60k 1080p | production | 8 | 1.52e-1 | 64.5% | 21.2% | 13.7% | 0.6% | 0 | 11 | 1.2e-3 |
| | FXP | | 1.43e-1 | 65.1% | 20.7% | 13.6% | 0.6% | 0 | 11 | 0 |
| S-60k 4K | production | 8 | 8.29e-2 | 72.0% | 17.1% | 10.4% | 0.4% | 0 | 13 | 6.1e-4 |
| | FXP | | 7.90e-2 | 72.1% | 17.0% | 10.5% | 0.4% | 0 | 13 | 0 |

These shares are larger than the figure the design carries today for the integer function: "the fixed-point edge rule
moves 2e-4 to 2.5e-2 of pixels". That figure is FXP's rule alone, under production's resolve. G2 adds its own resolve,
and against FXP's oracle, which shares G2's geometry, most of the difference remains: on S-60k almost all of it. So most
of what moves is G2's resolve, not its edge rule:
- per-pixel complexity in place of per-tile;
- fixed-point simple pixels with coverage at 2^-16 in place of float with a byte;
- the analytic rule.

`b_s` differs only through the edge rule, at sample points the two rules place on opposite sides of an edge, by up to
the full value (a sample inside or outside an opaque draw).

**The differences by cause at 2^-8** [untimed; MacBook CPU; `spikes/tier0n/g2diff/`, `tier0n-g2-diff attr`, figures under
the study's scratch]. A chain of functions runs from G2's model to production's resolve, changing one ingredient a
step:
1. G2's fragments without the KF = 6 merge;
2. production's 4 x 4-tile complexity class;
3. production's float composite;
4. byte coverage;
5. production's analytic-or-mask choice;
6. production's area arithmetic;
7. production's binary64 edge rule;
8. production's merge;
9. production's draw lists.

A pixel's causes are the steps that change it. The chain is exact at both ends: its first step equals G2's model at
every pixel, and its replica of production's resolve equals production's mirror at every pixel. Every differing pixel
has at least one cause, and the rows sum to the totals above. Each cell is the count of pixels with that cause alone,
with its share of the differing pixels:

| cause | W-math 1080p | W-math 4K | W-illus-flat 1080p | W-illus-flat 4K | S-60k 1080p | S-60k 4K |
|---|---|---|---|---|---|---|
| edge rule (binary64 against FXP's 2^-8 grid) | 40,377 (65%) | 14,110 (30%) | 104,591 (33%) | 215,245 (33%) | 188,851 (7.5%) | 428,780 (7.8%) |
| complexity (per pixel against per 4 x 4 tile) | 1,652 (2.7%) | 3,721 (7.8%) | 176,952 (56%) | 336,950 (52%) | 1,980,395 (79%) | 3,814,927 (69%) |
| analytic rule (exact area against `single_arc` or masks) | 8,215 (13%) | 7,706 (16%) | 4,530 (1.4%) | 9,154 (1.4%) | 107,659 (4.3%) | 278,452 (5.1%) |
| coverage precision (2^-16 against a byte; always 1 code) | 6,835 (11%) | 15,715 (33%) | 21,706 (6.8%) | 67,108 (10%) | 135,679 (5.4%) | 711,460 (13%) |
| fixed-point composite | 0 | 0 | 1 | 9 | 88 | 190 |
| fragment merge | 0 | 0 | 105 | 67 | 33 | 8 |
| area arithmetic | 48 | 127 | 45 | 199 | 213 | 2,004 |
| draw lists | 0 | 0 | 0 | 0 | 0 | 0 |
| two or more causes | 4,678 (7.6%) | 6,368 (13%) | 10,499 (3.3%) | 19,625 (3.0%) | 107,449 (4.3%) | 265,738 (4.8%) |

What the split says:
- **Complexity and the analytic rule** carry most of the change on illustration and S-60k. Production's 4 x 4-tile
  class forces 64-sample masks on pixels G2 resolves as exact area.
- **The edge rule** dominates only on W-math.
- **The fixed-point composite** is neutral.
- **The merge rule**, the same on both sides, only amplifies an upstream change. It is behind the largest
  differences, the 26-code pixel among them.

The split depends on the chain's order only for the 3-13% of pixels with two or more causes, which are reported apart.

**Against the exact answer at 2^-8** (the box-filtered exact value from `pld-exact`'s renderer at 1e-5 px chords; a binary64
supersample of the same paths agrees within 0.01 code):

| worst pixel | the two sides | cause | distance from exact (codes) |
|---|---|---|---|
| W-illus-flat 1080p f54, 26 codes | 27 draws, half translucent; complex on both sides, fragments merged on both | the edge rule moves one sample of a translucent draw (12 against 13 of 64), then production's merge folds a green fragment into the wrong colour; without the merge the two are 1 code apart | G2 4.5, production 21.5 |
| W-math 1080p f0, 11 | one opaque glyph draw; G2 exact area 0.272, production a 20/64 mask | analytic rule | G2 5.9 (the flatten tolerance both share), production 16.9 |
| W-math 4K f0, 11 | the same: G2 area 0.864, production 58/64 | analytic rule | G2 0.24, production 10.8 |
| W-illus-flat 4K f0, 9 | two opaque draws, complex on both sides, masks 17/64 against 20/64 | edge rule | **G2 9.3, production 0.35** |
| S-60k 1080p f1, 11 | one draw at alpha 0.95; G2 area, production's tile complex (44/64) | complexity and edge rule | G2 0.35, production 11.3 |
| S-60k 4K f0, 13 | one draw at alpha 0.99; G2 area, production 22/64 | complexity | G2 0.40, production 12.6 |

Whole frames against the exact image (1e-3 px chords), RMS error in codes and, at the pixels where the renders differ,
which is nearer:

| frame | RMS error, G2 / production | nearer exact: G2 / production / equal |
|---|---|---|
| S-60k f0 1080p | 1.03 / 1.14 | 214,169 / 93,553 / 11,950 |
| W-illus-flat f54 1080p | 0.453 / 0.459 | 19,007 / 10,558 / 1,455 |
| W-math f0 1080p | 0.170 / 0.176 | 1,032 / 3,594 / 75 |

Pixels changed by complexity or the analytic rule go G2's way 70-90% of the time, and precision is a wash. **The one
cause that moves pixels away from exact is the edge rule on mathematics content.** On W-math f0, production is nearer
at 3,248 of the 3,485 pixels the edge rule chiefly moves. FXP's 2^-8 grid shifts an edge by up to 1/512 px: up to half
a code on a full-contrast edge in area pixels, a few samples in masked ones.

**A finer snap grid** [untimed; a diagnostic copy of G2 with the grid as a parameter, checked bit-identical to the
model at 2^-8; the figures are in the study's scratch]. On W-math, 12 frames, the edge rule's pixels
against production. "Away" and "toward" count pixels where the grid's side is more than half a code farther from, or
nearer to, exact than production's:

| grid | moved, 1080p / 4K | away / toward, 1080p | away / toward, 4K | worst edge-only pixel | FD15 F-axis 4K | executor's 32-bit lanes exact for edges under |
|---|---|---|---|---|---|---|
| 2^-8 (as built) | 42,694 / 17,360 | 37,655 / 1,994 | 5,239 / 4,880 | 11 codes (G2 11.5 from exact) | 71.00 dB | 8,192 px |
| 2^-10 | 1,659 / 75,530 | 427 / 629 | 1,237 / 1,243 | 4 codes (G2 4.5) | 73.04 dB | 512 px (1,024 px with the extra bit the executor took) |
| 2^-12 | 1,145 / 4,419 | 58 / 223 | 375 / 350 | 4 codes (G2 4.5) | 73.58 dB | 32 px |

Production scores 73.16 dB on F-axis 4K. All 32 FD15 renders pass at every grid, and the other fixtures improve
slightly or stay level.

The large 2^-10 4K count is one horizontal line whose exact value sits 0.012 code from a rounding boundary: the finer
grid moves it closer to exact and flips the whole line by one code. `b_s` against production falls with the grid:
W-math 114 / 338 pixels at 2^-8, 39 / 68 at 2^-10, 16 / 13 at 2^-12.

What a finer grid costs:
- **The CPU executor's lanes.** Edges over the lane bound take its int64 path, correct but slower: 7-8% of W-math's
  mask side tests at 2^-10, 10-19% at 2^-12. With the executor's skip thresholds moved to ±2^31 the bound at 2^-10 is
  1,024 px, and 0.21% of W-math 4K's mask side tests fall back, 0 elsewhere (section 16).
- **int64 headroom** stays (terms under 2^53 at 2^-10, 2^57 at 2^-12).
- **Float exactness.** Snapped coordinates are exact floats only below 2^(24 - F) px. At 2^-12 that is 4,096 px,
  under a 4K frame's in-band spans, so the analytic setup's and the float boundary's exactness arguments would need
  redoing; 2^-10 keeps them for frames up to 16K.

Nothing else in the function moves. The recommendation was 2^-10, a one-parameter change, and it was ruled in (above).

**A viewing set for the owner** is kept outside the repository (`view-2d/` in the design session's scratch, with a
README in plain words). At its top level is the function as ruled (2^-10), and in `grid8/` the 2^-8 set, kept for
comparison. Each frame has:
- production's render and G2's;
- the difference amplified 32x;
- a map of causes;
- 8x crops at the worst pixels.

The frames are W-illus-flat f24 and f54, S-60k f0 and f4, and W-math f0, at 1080p.

**The float boundary** (ruled into the function's definition, 2026-12-11). Apple GPUs flush float32 denormals, inputs
and results alike; the CPU model and Vulkan on the L4 keep them. Two rules make every executor agree:
1. **Denormal inputs.** The host flushes denormal input floats (path points, transform entries) to a zero of the same
   sign before anything reads them.
2. **A curve's direction.** `Walk.start` picks a curve's direction by ordering its two computed endpoints. It compares
   them after replacing coordinates below 2^-100 px in magnitude with 0.

Why the rest of the function cannot see a flush. A nonzero float sum or difference is a multiple of the smaller
operand's ulp, so it is denormal only when an operand is below 2^-102. A denormal added to a value of at least 2^-102
is below half that value's ulp. A flush therefore moves only values already below 2^-101 px, and by less than 2^-126,
and a tiny value stays tiny through G2's later float operations (the largest factor is the snap's 1024 at 2^-10). Every float
primitive G2 calls falls into one of three groups (`notes/g2.md`, "Denormals on Metal", has the bounds per primitive):

| group | primitives | why a flush cannot change the bytes |
|---|---|---|
| never denormal | the coverage arithmetic in `part` (`div_rn(dx, dy)`, `area_right`'s terms, `div_rn(F1 - F0, du)`, h·area, ·65536 + ½); `eval_curve`'s parameter and Bernstein weights | operands are integer-snapped values below 2^25 (the band shrinks to 2^14 px at 2^-10), so every value is 0 or at least 2^-98: the slope chain at least 2^-58, div_rn(F1 - F0, du) at least 2^-88, h·area at least 2^-98 (t at least 2^-12, weights at least 2^-36) |
| estimates confirmed exactly | native division and floor in `visit_row`, `first_right`, `floor_tiles`; the native sqrt seeding `sqrt_rn` | their values are 0 or at least 2^-58, and each estimate is confirmed or corrected by exact integer tests (±1 column, the whole 0..16 walk, ±8 quotients, integer steps) |
| lands the same either way | the output arithmetic (float(c)·2^-24, 1 - c.w·2^-24, k·BG, sum, q8); `b_s` (1 - alpha, tr·(1 - alpha), 1 - tr, `to_half`); `curve_steps` (squares, sums, `sqrt_rn`, `div_rn`(·, tol), ceil); the affine maps, midpoints, ·1024 and `rne` in P0, P2 and P5 | a tiny k·BG is absorbed by the sum or quantises to 0; 1 - tr rounds to 1.0 for every tr below 2^-25; a denormal sum of squares gives v below 2^-23 and max(1, ceil v) = 1; tiny coordinates snap to 0, and comparisons against constants do not separate them from 0 |

The two rules close the only cases outside the table:
- a denormal input, where m·p would be 0 on Metal but not elsewhere (it reaches half a grid unit, 2^-11 px, only for a
  transform entry above 2^115 in magnitude);
- `Walk.start`, the one place two computed tiny values are compared with each other.

The rules are in the function at 36e72daec (`g2/src/denorm.h`). They apply on the host, in the model's bounds and
flatten (now a copy of production's `curve::flatten` with both rules), and in the kernels' `Walk.start`. With them
in place, the hashes of 60 frame-scales of the workloads did not move. The ruling attaches three conditions:
1. **A directed test** (`g2/tools/gen_denorm.py directed`, 46 draws). It covers denormal transform entries over huge
   local coordinates, denormal points under a scale of 2^126, long curves whose endpoint coordinate is a computed
   denormal, and endpoints at m·2^-100 px on both sides of the threshold. It is compared byte for byte on the model,
   the L4, Metal and the CPU executor.
   - On the CPU the rules change its output (every frame hash differs with them off), so it reaches the cases.
   - The L4 is identical to the model with the rules on, and also with them off, since it keeps denormals as the CPU
     does.
   - The CPU executor (d9e5bed9b, with the rules) equals the model on both files at 1080p and 4K, at 1 and 28
     threads. Against the model with the rules off, 4 of 4 and 90 of 96 runs differ.
   - Metal equals the model with the rules on, on both files. With the rules off it differs, as it must: G2-denorm
     0 of 2 renders identical (up to 220 codes; `b_s` on 1,874 and 2,626 pixels), the fuzz file 1 of 48. So the rules
     are what make Metal equal the model, and the test reaches the cases. This ran at 2^-10, the function as ruled.
2. **A standing fuzz arm** (`gen_denorm.py fuzz`: 40 groups a frame, about 75% in the band, fresh magnitudes each
   frame). `checks.sh` now runs both files; the L4 gave 48/48 identical.
3. **The CPU executor's floating-point mode** (`notes/cpux.md`). Nothing sets MXCSR or FPCR; flush-to-zero and
   denormals-are-zero read 0 on every pool thread, on arm64 and on x86 (palladion-cpu, whose binaries the L4
   runs). The SIMD lanes are int32, and
   AVX2's one float-typed operation reads sign bits only. Scalar code is built with `-O3 -ffp-contract=off
   -fno-fast-math` on every host, with no fast-math flag at compile or link.

No workload's output meets either case; the directed test reaches both. Every Metal check equals the model byte for
byte.

## 15. G2's costs

### 15.1 On the L4 [timed]

**At 2^-10, the function as ruled** (L4, 21:05-21:07Z, one `tools/measure` with the mixed rows after it; 8c768d488
with the exact 32-bit products and the split composite; load 0.02-0.26, foreign CPU 0-0.16 cores;
`results/tier0n-g2-timed-l4-g10-2104Z.jsonl`). GPU ms a frame at batch 1; batch 8 is within 0.2 ms:

| workload | G2, 1080p / 4K | of which the fine pass | CPU core-ms | the CPU path's bound (spike B) | G2 against it | production as built (pipelined) |
|---|---|---|---|---|---|---|
| empty frame | 0.087 / 0.264 | 0.06 / 0.20 | 0.01 | | | |
| W-math | 0.334 / 0.677 | 0.13 / 0.32 | 0.06 | 0.38 / 1.44 (GPU) | 1.1x / 2.1x | 0.69 / 1.03 (2.1x / 1.5x) |
| W-illus-flat | 3.87 / 7.51 | 3.16 / 6.10 | 0.37 / 0.39 | 6.7 / 11.8 (cores) | 1.7x / 1.6x | 16.2 / 26.2 (4.2x / 3.5x) |
| S-60k | 8.11 / 15.68 | 7.11 / 14.46 | 3.3 / 3.6 | 10 (cores) / — | 1.2x | 31.3 at 1080p (3.9x) |

Writing `b_s` as well: W-math 0.343 / 0.842, W-illus-flat 4.01 / 8.03.

**The CPU column.** It is the host packing of the frame's draws, and at this commit it includes a geometry key (the
reuse key over the frame's geometry) computed on every frame, in one serial hash chain, even with reuse off. That is
why it is about twice the 2^-8 column below. A fix (f23536dff) computes the key only for reuse, as two independent
64-bit sums. Host pack, ms on one core, 1080p / 4K [untimed, indicative; L4, 21:15Z]:

| | timed here (key every frame) | reuse off, new key | reuse on, new key | at 977eec4fc (2^-8, before the key) |
|---|---|---|---|---|
| S-60k | 3.23 / 3.52 | 2.23 / 2.55 | 4.11 / 4.35 | 1.40 / 1.69 |
| W-illus-flat | 0.345 / 0.350 | 0.216 / 0.230 | 0.268 / 0.279 | 0.178 / 0.171 |

S-60k's cost with reuse on (1.9 ms above reuse off, four times what the new key loop costs alone) and the 0.8 ms it
has gained since 977eec4fc with reuse off (per-draw work added since: the denormal flush, the visible and display-list
tables) are not separated. Both are host code that N5 rewrites, so they are a lever for it rather than a property of
the function.

Frames that reuse, in the same batch, each byte-checked against the model:

| frame | composite only, split | composite only, tg | the same frame in full |
|---|---|---|---|
| W-math-paint f1 | 0.054 / 0.174 | 0.077 / 0.319 | 0.342 / 0.688 |
| W-illus-flat-paint f1 | 0.78 / 1.71 | 1.03 / 2.83 | 5.27 / 11.50 |
| S-60k-paint f1 | 0.72 / 1.39 | 0.90 / 2.30 | 8.19 / 15.88 |
| W-illus-flat-move40 f1, tiles from R one back | 2.18 / 4.71 (with reference) | | 3.91 / 7.56 |

Against the 2^-8 rows below, taken at 17:39Z before the exact 32-bit products and the split composite, the workloads'
frames are 3-13% cheaper and the empty frame 5% dearer. The grid itself changes the work by under 0.1% (the model's
counts).

**At 2^-8, as first timed** (the rows the earlier figures in this report use):

L4, 17:39-17:41Z, in one `tools/measure` call after production's retake (section 11). GPU ms a frame at batch 1;
batch 8 is within 0.05 ms.

| workload | G2, 1080p / 4K | of which the fine pass | CPU core-ms | the CPU path's bound | G2 against it (fps) | production as built (pipelined) |
|---|---|---|---|---|---|---|
| empty frame | 0.083 / 0.248 | 0.05 / 0.19 | 0.01 | | | |
| W-math | 0.385 / 0.758 | 0.13 / 0.31 | 0.015 | 0.38 / 1.44 (GPU) | level / 1.9x | 0.69 / 1.03 |
| W-illus-flat | 4.14 / 7.91 | 3.19 / 6.14 | 0.20 / 0.21 | 6.7 / 11.8 (cores) | 1.6x / 1.5x | 16.2 / 26.2 |
| S-60k | 8.41 / 16.2 | 7.18 / 14.6 | 1.4 / 1.7 | 10 (cores) / — | 1.2x | 31.3 (1080p) |

Writing `b_s` as well costs: W-math 0.394 / 0.93, W-illus-flat 4.27 / 8.46.

The frame classes, played in sequence. This binary's tile key was over indices, so it kept nothing on illustration;
the key over values (section 17) replaced it.
- Paint only: W-math 0.37 / 0.70, W-illus-flat 5.56 / 11.9, S-60k 8.49 / 16.4.
- 10% of draws moving: 0.37 / 0.68, 4.18 / 8.21, 6.92 / 9.55.

A frame where nothing changed never reaches G2: the frame key repeats the picture upstream.

### 15.2 How it got there [untimed]

**G2's first battery** (L4, a52952eed): six passes. GPU ms, 1080p / 4K:

| workload | whole frame | of which the fine pass |
|---|---|---|
| empty | 0.33 / 1.24 | 0.30 / 1.12 |
| W-math | 0.96 / 2.12 | 0.53 / 1.29 |
| W-illus-flat | 86.7 / 48.9 | 84.2 / 45.2 |
| S-60k | 31.1 / 42.4 | 26.8 / 37.4 |

Every pass but fine was already small. The fine pass walked every segment of its tile per pixel, with int64 sample
tests and per-pixel local memory. That is why W-illus-flat was slower at 1080p than at 4K.

What moved it, on W-illus-flat 1080p:
- A sweep inside the tile, computing coverage only for segments that meet a pixel, took the fine pass from 84 ms to
  15.8 ms.
- Removing per-thread spills changed little.
- A cycle profiler showed the cost spread over all 47.5 k edged (tile, draw) entries, with no long tail, and
  concentrated in masked pixels computed by one thread over 64 samples. One subgroup per masked pixel, and per arc
  test, took it to 5.8 ms.
- The opaque cut removes 39% of the entries.

Before the timed run, on L4 bef95ec69, GPU ms 1080p / 4K:
- W-math 0.395 / 0.77;
- W-illus-flat 6.70 / 10.0;
- S-60k 9.94 / 18.8.

### 15.3 Exact 32-bit products [untimed, then timed]

Exact 32 x 32 to 64-bit products ("mul32", 4040b1580) in place of emulated int64. On the L4, GPU ms 1080p / 4K:
- W-math 0.322 / 0.636;
- W-illus-flat 3.88 / 7.40;
- S-60k 8.16 / 15.8.

These were 3-16% below the 2^-8 timed figures (16% on W-math, 6% on W-illus-flat, 3% on S-60k), and the 21:05Z timed
run at 2^-10 confirmed them: 0.334 / 0.677, 3.87 / 7.51 and 8.11 / 15.68.

### 15.4 On Metal [untimed; mini, shared, through the gate]

G2 runs on the mini byte-identical to its model on every check. It is 4-7x over the mini's targets, and every phase
takes 10-20x its L4 time:

| workload, 1080p | first port (2941c3790) | with mul32 | target (section 11) |
|---|---|---|---|
| W-illus-flat | 66.9 ms | 54.3 | about 14 |
| S-60k | 173 | 145 | about 22 |
| W-math | 1.84 | 1.46 | 0.28 |

mul32 made count and place 45% faster and fine 15% faster. A variant using half the threadgroup memory ("lite", 16 KB
in place of 31 KB, at most 128 entries a tile) was 10% slower, so occupancy is not the limit.

**The composite-only entry** runs on Metal too, exact: its records equal the model's per tile, and its frames equal
the model's render. It takes 5.7-5.8 / 13.8-14 ms on W-illus-flat, where round one's `cs8b` resolves the same frame
from production's strips in 3.7 / 9.5. None of the three loaders helps:
- plain: every pixel loads what it needs;
- lanes: 32 entries a batch, broadcast across a subgroup's lanes;
- tg: 32 entries a batch, staged in threadgroup memory.

There the composite is compute-bound, not load-bound.

What the cost is made of. Composite-only GPU ms on the mini, 1080p / 4K, tg loader. Each knob is applied alone unless
noted, and the knob branches themselves cost about 0.8 ms at 1080p, so read rows as differences from the base:

| knob | W-illus-flat | W-illus-flat-paint | S-60k |
|---|---|---|---|
| base (knob branches compiled in) | 6.58 / 16.55 | 11.97 / 32.06 | 10.11 / 21.58 |
| no multiplies in the simple composite | 5.78 / 14.41 | 10.46 / 27.47 | 8.94 / 19.00 |
| complex pixels composited as simple | 3.86 / 11.37 | 5.41 / 17.21 | 5.09 / 12.41 |
| both | 3.00 / 9.04 | 4.02 / 12.82 | 4.26 / 10.41 |
| no composite (loads kept) | 2.18 / 6.89 | 2.64 / 8.48 | 2.97 / 8.17 |
| no payload loads | 5.91 / 15.43 | 10.10 / 29.12 | 8.73 / 19.68 |
| no entries walked (prologue and write only) | 1.00 / 3.82 | 1.01 / 3.90 | 1.05 / 3.96 |
| one 64-bit multiply per product (byte-identical) | 6.11 / 15.42 | 11.06 / 29.46 | 9.26 / 19.75 |
| simple composite in float (a bound, not a proposal) | 6.06 / 15.25 | 10.97 / 28.98 | 9.27 / 19.74 |

**The fragment path costs about 40% of the composite** (55% on the `-paint` file). Only 7.1% of W-illus-flat's 1080p
pixels are complex, but 36% of the 16 x 2 subgroups hold one (S-60k: 72%), and each such subgroup runs the fragment
code on all 32 lanes. `cs8b` avoids this structurally: production dispatches complex wide tiles to a fragment kernel
and simple ones to a single-fragment kernel.

The fixed-point multiplies cost 12-14%. The exact 64-bit form recovers half of that and float does no better, so there
is no case for narrower fixed point or float simple pixels.

Per pixel, G2 walks fewer entries than `cs8b` walks commands on W-illus-flat (7.5 against 9.5 at 1080p, 4.8 against
8.3 at 4K). The cost is per entry, not in the walk. S-60k is the exception: a 16 x 16 tile collects many small shapes,
13.6 entries a pixel against 3.3.

A byte-preserving restructure, the split composite, followed with no function change:
- a simple kernel with no fragment code;
- a complex kernel that compacts each tile's complex pixels onto consecutive lanes.

Its Metal rows are below.

**The split composite on Metal** [untimed, indicative; mini, 2^-10 kernels at 72b2f51fc, gate hold 20:22-20:24Z, load
rising from 3.7 to 11.8]. It is byte-identical: kept records equal the model's on every tile, and split, tg and plain
composites equal the model's render. Composite-only GPU ms, 1080p / 4K:

| workload | split | tg | plain | `cs8b` (round one, from production's strips) |
|---|---|---|---|---|
| W-illus-flat | 3.57 / 7.14 | 5.96 / 14.77 | 6.28 / 14.88 | 3.68 / 9.52 |
| W-illus-flat-paint | 6.08 / 13.55 | 10.84 / 28.33 | 11.56 / 29.65 | |
| S-60k | 6.36 / 9.93 | 9.48 / 20.00 | 10.37 / 20.30 | 1.98 (1080p) |
| W-math | 0.24 / 0.85 | 0.40 / 1.47 | 0.38 / 1.46 | 0.19 / 0.64 |

On illustration, G2's composite from kept coverage now costs what `cs8b`'s resolve of production's strips costs, or
less at 4K. S-60k stays dearer, because a 16 x 16 tile collects many small shapes.

## 16. Identity in the other direction: the CPU executor

The function is defined once and shaped for the GPU, and a CPU computes it exactly. One render may then mix executors
frame by frame, or tile by tile, with no pixel moving. Built by the C0+ worker on `spike/tier0-native-cpux`
(`spikes/tier0n/cpux/`, `notes/cpux.md`). It works in three phases:
- geometry per draw in parallel (flatten, FXP's snap, G2's bins);
- tile lists in paint order by construction, with no sort;
- coverage per busy tile, heaviest first, per pixel row:
  - uniform pixels by one winding;
  - analytic pixels by an integer area sweep;
  - mask pixels with 64 int32 lanes in AVX2 or NEON.

Its frame hashes (RGBA8 and `b_s`) and its kept form (section 17) equal G2's model's on every frame checked:
- the four fixtures;
- W-math every 10th, W-illus-flat every 6th, S-60k all;
- the `-move` and `-paint-zero` files;
- 1080p and 4K, at 1 and 28 threads;
- on NEON and on AVX2.

**Timed on the mini** (5095b5e05). Arms interleave frame by frame, median of 5. Each cell is core-ms a frame at one
thread (a frame-per-core render's cost), then wall ms at 10 threads (one frame's latency). "Kept" is the executor up to
the join, with the kept form written:

| workload | C0+ | kept | vs C0+ | of which coverage | kept form |
|---|---|---|---|---|---|
| W-math 1080p / 4K | 1.29 / 0.38; 2.12 / 0.66 | 1.52 / 0.50; 2.38 / 0.95 | +18% / +32%; +12% / +44% | 1.24 / 0.28; 1.86 / 0.49 | 0.1 / 0.2 MB |
| W-illus-flat 1080p / 4K | 101.7 / 15.7; 170.7 / 26.0 | 91.2 / 15.9; 149.8 / 27.4 | -10% / +2%; -12% / +5% | 69.3 / 11.2; 118.1 / 20.7 | 9.1 / 16.9 MB |
| S-60k 1080p / 4K | 126.8 / 21.2; 223.9 / 35.9 | 171.6 / 28.9; 271.4 / 46.3 | +35% / +36%; +21% / +29% | 138.9 / 21.9; 224.9 / 36.8 | 17.4 / 31.0 MB |

**Timed on the L4's CPU, W-math** (ae1384afe). Each cell is core-ms at 1 thread / wall ms at 28, every 2nd frame of 60,
median of 5:

| size | C0+ | the executor to the join | executor with the CPU composite |
|---|---|---|---|
| 1080p | 1.81 / 0.307 | 1.84 / 0.398 (+2% / +30%) | 37.0 / 3.34 |
| 4K | 3.31 / 0.475 | 2.95 / 0.931 (-11% / +96%) | 143 / 15.1 |

**After the overhead fix** (c84ece2eb) [untimed; palladion-cpu, foreign CPU 15-23 of 32 cores, load about 31]. Two
things changed:
- per-tile passes now run over busy tiles only;
- a tile entry now carries its own segments, because S-60k's setup had been bound by cache misses gathering from
  60,000 draws' arrays.

Kept / C0+, arms interleaved:

| workload | 1 thread | 28 threads |
|---|---|---|
| W-math 1080p / 4K | 1.05 / 0.92 | 1.39 / 1.15 |
| W-illus-flat 1080p / 4K | 0.79 / 0.69 | 0.91 / 0.90 |
| S-60k 1080p / 4K | 0.95 / 0.81 | 1.08 / 1.35 |

The 28-thread column means little at that foreign load.

**Timed on the mini at 2^-10, after the fix** (28608e518; gate hold 20261211-201842, 20:18:42-20:21:46Z, start load
2.16, foreign CPU 0.5-1.2 cores on every row; `results/tier0n-cpux-mini-g10-2018Z.jsonl`). The same method as above:
core-ms at 1 thread / wall ms at 10.

| workload | C0+ | kept | vs C0+ | of which coverage |
|---|---|---|---|---|
| W-math 1080p / 4K | 1.19 / 0.39; 2.14 / 0.62 | 1.42 / 0.44; 2.16 / 0.63 | +19% / +12%; +1% / +3% | 1.15 / 0.24; 1.77 / 0.38 |
| W-illus-flat 1080p / 4K | 101.8 / 15.8; 171.3 / 26.7 | 92.7 / 16.8; 147.9 / 28.0 | -9% / +7%; -14% / +5% | 67.8 / 11.6; 112.4 / 20.8 |
| S-60k 1080p / 4K | 127.1 / 21.9; 224.6 / 35.6 | 157.0 / 27.6; 245.9 / 43.1 | +24% / +26%; +10% / +21% | 119.0 / 19.6; 194.1 / 32.7 |

The kept form equals the model's on the mini (untimed check after the timed rows, 0 mismatches). On ARM the fix took
W-math 4K from +12% / +44% to +1% / +3%. It took about a third of S-60k's overhead, against nearly all of it on x86.

**The grid's own cost** [untimed; palladion-cpu, loaded by a premerge to 14-25, foreign CPU 6-16 cores; c5e93560b].
One source built at both grids into one binary, arms interleaved frame by frame, executor at 2^-10 over executor at
2^-8: 0.973-0.999 at 1 thread on the three workloads, 0.934-1.078 at 28 threads, with W-math's sub-millisecond 28-thread
frames scattering 0.91-1.33 over repeated runs with no consistent sign. With the skip thresholds moved to ±2^31, the
int32 lanes hold edges under 1,024 px at 2^-10, and 0.21% of W-math 4K's mask side tests fall back to int64, 0
elsewhere (the grid study's 7-8% was at 512 px, without that bit). A directed file of edges spanning 1,000-1,050 px
(`F-lanes`, both sides of the bound) equals the model, and every frame rendered with the lanes equals the same frame
with every side test in int64. So the grid costs the executor nothing measurable.

**S-60k on ARM, worked to its stopping point** [untimed; mini through the gate, load 5-12; each change A/B'd against a
runtime switch in one gate hold and byte-checked against the model on palladion-cpu and on the mini; branch
`spike/tier0-native-cpux` at b083dec1b, rows in its `results/tier0n-cpux-mini-ab-g10.jsonl` and
`tier0n-cpux-mini-final-g10.jsonl`]. The work started from the timed 2018Z row: on S-60k, the executor to the kept
form cost 24% / 26% (1080p, 1 / 10 threads) and 10% / 21% (4K) more than C0+. Each change, by its effect on S-60k:

| change | effect on S-60k (mini) |
|---|---|
| a leaner NEON mask: range masks only on the end vectors, multiply-subtract, one narrowing movemask | kept -3.2% / -2.7% (1080p / 4K, 1 thread), -1.3% to -2.2% at 10 |
| the kept-form writer: chunk sizes computed once, short copies inlined | emit 8.6 to 7.2 ms (1080p), 16.5 to 13.8 (4K), about -1% |
| geometry: one-column and one-tile draws without divisions or sort | none measurable |
| the lanes' starting windings by fill and range adds; a pixel's edges from column bitmasks | kept/C0+ 1.189 to 1.139 (1080p, 1 thread), 1.072 to 1.053 (4K) |
| the list phase from a dense per-draw header | lists 4.8 to 3.7 ms, kept -1% |
| row edges: each edge's row span kept from the count, touched columns gathered while placing | kept -2.5% to -2.7% at 1 thread |
| wholly-left edges into the lanes once per row (reverted) | none |
| geometry's temporaries per thread (reverted) | -0.3% at 1 thread, +0.4% at 10 |

Two successive changes each under 2% ended the work, by the design session's rule. The closing row, executor (kept)
against C0+, 1 / 10 threads:

| workload | 1080p | 4K |
|---|---|---|
| S-60k | 1.162 / 1.196 | 1.030 / 1.135 |
| W-illus-flat | 0.842 / 0.979 | 0.801 / 0.980 |
| W-math (0.4-2 ms a frame) | 1.12 / 1.10 | 0.99 / 0.97 |

So on the Mac the executor is now 16% / 3% dearer than C0+ per core on S-60k, against 24% / 10% before. It is 16-20%
cheaper on illustration, and within about 10% on W-math. Where S-60k's remaining cost sits, executor against C0+ at
1080p and 1 thread:
- **geometry**: 24.4 ms against C0+'s items at 13.9. That is G2's per-draw rules: the flushed bounds pass (about 4),
  the snap (about 4), and binning with the incidence sort (about 8).
- **the kept form's emit**: 7.2 ms against C0+'s write at 1.0, for 17 MB a frame.
- **lists**: 3.7 ms against 0.7.
- **coverage**: now even, 111.0 ms against C0+'s rows at 110.4; at 4K the executor is ahead, 183 against 202.

At 10 threads geometry is most of what remains (5.4 against 2.4 ms). Its per-draw core time grows 1.85x at 10 threads
against 1.23x at 6, which points at the four efficiency cores and memory traffic, where C0+'s items scale 6x;
per-thread temporaries did not change it. These are levers for N5: a geometry pass shaped for ARM's mixed cores, and
an emit that writes the kept form in place rather than copying it.

So a CPU executor of G2's function costs about what C0+ costs, per core, timed on the mini at 2^-10: W-illus-flat 9-14%
less, W-math 1-19% more, S-60k 10-24% more, the last being ARM's mask cost above. On x86 after the fix it is level or
cheaper on all three at one thread. Its multi-thread scaling on small frames and on S-60k at 4K is still behind C0+'s.

What is dear on a core, measured:
- **FXP's snap pass**: about 4% of the frame up to the join.
- **int64 side tests**: free on a scalar core. The 64-sample SIMD lanes run in int32 exactly, without changing the
  function. The side test is the comparison G_k > -F, with G_k fitting 32 bits while an edge spans under 1,024 px at
  2^-10 (skip thresholds at ±2^31; 8,192 px at 2^-8); longer edges fall back lane by lane.
- **The per-tile sort**: free, since paint order falls out of scanning draws in order.
- **Per-pixel complexity**: masks fewer pairs than production's per-4 x 4 rule (647 k against 3.38 M on W-illus-flat).
- **The 64-sample masks**: about half the tile work, as in C0+.
- **The composite**: the one thing dear on a core and cheap on a GPU, 20-50x the coverage.

So no change to G2's function is needed for the CPU's sake, and the **join belongs at coverage**: the CPU executor
hands the GPU per-tile coverage, and the GPU only composites.

## 17. Kept coverage: one form for the join, for reuse and for the composite-only entry

**The form** (`notes/g2.md`, "Kept coverage"; accepted by the design as the join and as lever 2's stored form). Per
16 x 16 tile, in paint order from the opaque cut, a record holds:
- an entry word per draw: its display-list index, whether it has edges, whether it is an opaque solid;
- for each edged entry, row bits: the pixels a uniform winding covers and those its edges touch;
- per touched pixel, either one word (a simple pixel's coverage at 2^-16 and its four `b_s` bits) or two (a complex
  pixel's 64-sample mask).

Nothing in it depends on colour. A canonical serialisation, defined once, is what the GPU, the model and the CPU
executor must equal, tile by tile. Paints always come from the current frame's draw at the same rank, never from the
stored index.

**The key** is 128 bits: four 32-bit lanes, each a wrapping sum of murmur3-mixed terms, so atomic order cannot change
it. Its inputs are values, never indices:
- a header: frame size, tolerance, the 64-sample pattern;
- per entry: rank, rule, backdrop, edged;
- per segment: rank and its snapped ends in absolute frame-grid coordinates.

The full 128 bits are stored and compared.

**The composite-only entry** composites a frame from kept records and the current paints, with no flatten, binning
or coverage. It refuses (nothing written) unless all four hold:
- the current frame's geometry key and draw count equal those stored with the records;
- every tile has a record or needs none;
- every entry's draw is drawn;
- every solid's opacity is as recorded, because opacity decides the cut.

With the guard bypassed, stored draw indices give 6,444 wrong tiles after a removed draw and 2 after a swap, so the
guard carries weight. Records equal the model's on every tile, and frames composited from frame 0's records with each
frame's own paints equal the model's render byte for byte (RGBA8 and `b_s`; the three `-paint` files at 1080p and 4K).

**Paint-only frames on the L4** [untimed, indicative; no other GPU process, load 3-5]. GPU ms, composite only, `b_s`
on, 1080p / 4K, with the plain loader and the threadgroup-staged one (tg):

| workload | plain | tg | a full G2 frame |
|---|---|---|---|
| W-math | 0.06 / 0.33 | | 0.385 / 0.758 |
| W-illus-flat | 0.53 / 1.35 | 0.49 / 1.28 | 4.14 / 7.91 |
| W-illus-flat-paint | 0.88 / 2.39 | 0.84 / 2.24 | |
| S-60k | 0.90 / 1.87 | 0.77 / 1.74 | 8.41 / 16.2 |

In this untimed table a paint-only frame is 6-11x below a full G2 frame at 1080p, about half the CPU path's fused
resolve on the same frames, with no CPU work (timed at 2^-10 with the split composite: 4-11x, section 15.1). The tg
loader was chosen on both backends here; the split composite below supersedes it. Writing records costs the fine pass 12-17% (W-illus-flat
3.19 to 3.63 ms, S-60k 7.20 to 8.17 at 1080p), mostly the key pass over every segment. A frame writes records only when
the plan will pin it, so most frames pay nothing.

**The split composite** is byte-identical to the model on every check, and is faster than tg in the same run by 13-36%
[untimed, indicative; L4, e630780ea's parent]. It runs two kernels:
- every simple pixel, in a kernel with no fragment code;
- only the tiles with complex pixels, in one subgroup per tile, those pixels compacted one a lane.

1080p / 4K, split against tg: W-illus-flat 0.59 / 1.20 against 0.67 / 1.77, W-illus-flat-paint 0.82 / 1.94 against
1.13 / 3.01, S-60k 0.80 / 1.62 against 1.09 / 2.48, W-math 0.064 / 0.35 against 0.093 / 0.42. It was built for Metal
(section 15.4), where it gains more.

**Reuse by reference** [untimed, indicative; L4, 08f1bfe25, no other GPU process, load 3-5]. A frame N reuses tiles
from a pinned reference R, compared by key at the same position, with paints from N's draws at the same rank. Every N
is byte-identical to the model's render at 1080p and 4K, and an oracle mode that recomputes every served tile's record
finds 0 differing on all three files at both sizes.

The `-move40` files (`spikes/tier0n/tools/few_move.py`, 40 frames from frame 0) model the owner's kind of change. A
tenth of the visible groups translate a few pixels a frame (1.4-4.1 px in x and 0.6-1.2 px in y at 1080p), and
everything else stays still:
- W-illus-flat-move40: 413 of 10,055 draws move;
- S-60k-move40: 5,000 of the 40,000 draws visible in its frame 0 move.

Tiles served (% of non-empty tiles, 1080p / 4K) and GPU ms of N, by distance to R:

| file | R 1 back | 4 | 8 | 28 | GPU ms with R | N in full |
|---|---|---|---|---|---|---|
| W-illus-flat-move40 | 95.8 / 97.5 | 95.1 / 96.7 | 94.5 / 96.2 | 93.7 / 95.5 | 2.05-2.14 / 4.36-4.48 | 3.90 / 7.49 |
| S-60k-move40 | 24.9 / 52.4 | 14.9 / 39.3 | 9.8 / 36.4 | 10.7 / 38.2 | 7.72-8.6 / 11.4-13.4 | 8.20 / 15.9 |
| W-math-move | 78-79 / 76-77 at every distance up to 15 | | | | 0.34 / 0.66 | unchanged |

- On W-illus-flat, N costs 41-47% less, almost independent of distance (its fine pass drops from 3.20 to 1.22 ms and
  from 6.09 to 2.8).
- On S-60k at 1080p, writing N's own records costs more than the 10-25% of tiles served saves. Writing records only
  for pinned frames removes that loss.
- W-math's fine pass is 0.14 ms, so there is nothing to save.

Distance costs little on the owner's kind of change, where a few shapes move. With 28 frames in flight, the nearest
completed frame still serves 94-96% of W-illus-flat's tiles.

**Memory: copy, not point.** A frame the plan will pin copies the records it serves into its own region, so a chain of
references is always one hop and a reference can be released as soon as nothing pins it. At 4K with 28 frames in
flight:
- one pinned reference takes 17.8 MB (W-illus-flat) or 31.9 MB (S-60k);
- pinning all 28 would take 498 / 893 MB.

The plan pins few.

**The key's quality, as evidence** [untimed; palladion-cpu; every tile of every frame of the nine workload files at
1080p and 4K, 10.87 M tiles]. Truncated to b bits, the key's collisions between distinct inputs (each with different
coverage) are compared with the birthday expectation N(N-1)/2^(b+1):

| pool | distinct inputs | 32 bits | 40 bits | 48, 64, 128 bits |
|---|---|---|---|---|
| global, absolute ends | 1.61 M | 294 against 302 | 0 against 1.18 | 0 |
| global, tile-relative ends plus the tile's extent | 1.69 M | 317 against 332 | 3 against 1.3 (a 14% Poisson tail) | 0 |
| per tile, the design's comparison | 1.78 M | 0 | 0 | 0 |

The lanes behave as a random function on this structured content. A false keep then has probability 2^-b per changed
comparison. Over a ten-minute 4K60 video (1.2e9 comparisons) that is about 0.3 at 32 bits, 1e-3 at 40 and 7e-11 at 64;
the full 128 bits are stored.

Equal key inputs with different coverage:
- per tile: 0, in either form;
- across tiles with absolute ends: 50,639, because a segment shared by neighbouring tiles has the same absolute ends in
  both.

So the absolute key is right for the design's per-position comparison. A cache matching tiles across positions would
need the relative form; it is noted and not built.

**The fade test** [untimed; model and CPU executor]. One draw's opacity goes from 1 down to 0.55 and back over 16
frames.
- **A large opaque solid** above other content re-keys exactly the tiles where it is the cut (298 at 1080p, 866 at
  4K), once at each crossing, and nothing else. Frames inside the fade re-key nothing.
- **An edged draw's crossing** re-keys nothing, because the cut is defined by solids only.
- **The bottom solid's crossing** re-keys nothing, since nothing lies below it to cut. It changes only the record's
  opaque flag, which the composite's validity check catches, so the tile is recomputed once.

## 18. The mixed mode: both executors on one render [timed and untimed]

Under the CPU path the L4's GPU sits 80-89% idle on heavy frames, and under G2 the CPU sits idle. With one function and
a join at kept coverage, a render can give each frame to whichever executor is free:
- frames built on CPU cores by the executor are uploaded as kept records and composited by G2's composite-only entry;
- the GPU builds the other frames in full.

The driver (`spikes/tier0n/cpux/tools/mixed.cpp`) is built. One thread owns the device, a worker per core runs the
executor, and every frame is read back and compared with the model's hash. It reports combined frames per second
against G2 alone and against the CPU path alone, on W-illus-flat and S-60k at 1080p and 4K, on the L4 and then the
mini. The join is exact on both backends [untimed]. `Gpu::upload_records` (0133cf132)
stages a frame's kept records through its slot, and the composite-only entry composites them.
- With records uploaded from outside G2, every composited frame equals the model's render: on the mini W-illus-flat
  4/4 at each size, W-illus-flat-paint 7/7 from one upload, S-60k, S-60k-paint and W-math; on the L4 W-illus-flat
  8/8, W-illus-flat-paint 14/14 and S-60k 2/2.
- Frames whose geometry moved are refused (2/2).
- Two frames pipeline (staging per slot, each upload written to the bank not pinned); more in flight needs a bank per
  slot.
- On the L4 the upload's copy costs 0.44 / 0.83 ms of GPU on W-illus-flat and 0.83 / 1.49 on S-60k (from
  host-visible memory over PCIe). An entry that lets the executor emit straight into mapped staging
  (`map_records` / `upload_mapped`, e630780ea) was built next; the later rows use it ("in place"), and copies come out
  0-15% lower.

**The combined rows on the L4** [untimed, indicative]. L4, 19:17-19:19Z, one short hold, 384f3236d, foreign CPU at or
below 0.24 cores except one row at 0.96, load rising from 0.6 to 9.6 under our own workers; rows in
`results/tier0n-cpux-mixed-l4-1918Z.jsonl`.

The three modes:
- **G2 alone:** a G2 instance builds every frame in full, with no reuse and two slots.
- **The CPU path alone:** executor workers build every frame's kept form, which is uploaded and composited on a second
  instance.
- **Mixed:** each next frame goes to whichever side is free.

Each mode first runs a check pass, every frame read back against the model's RGBA8 and `b_s`: all equal, on both
sides. Then a rate pass reads nothing back. Workers run as 1 x 28 (one executor on all threads) or 4 x 7. Frames per
second:

| workload | workers | G2 alone | CPU path alone | mixed (GPU / CPU frames) | mixed against G2 alone |
|---|---|---|---|---|---|
| W-illus-flat 1080p | 1 x 28 | 200.5 | 109.5 | 244.2 (85 / 35) | +22% |
| W-illus-flat 1080p | 4 x 7 | 200.4 | 141.7 | 265.9 (72 / 48) | +33% |
| W-illus-flat 4K | 1 x 28 | 86.0 | 47.6 | 98.5 (79 / 41) | +15% |
| W-illus-flat 4K | 4 x 7 | 86.0 | 75.3 | 110.7 (60 / 60) | +29% |
| S-60k 1080p | 1 x 28 | 108.1 | 44.8 | 118.7 (46 / 18) | +10% |
| S-60k 1080p | 4 x 7 | 108.2 | 52.2 | 110.8 (36 / 28) | +2% |
| S-60k 4K | 1 x 28 | 50.3 | 29.6 | 56.3 (43 / 21) | +12% |
| S-60k 4K | 4 x 7 | 50.2 | 31.1 | 56.8 (35 / 29) | +13% |

**These rows compare against a handicapped G2.** The harness read every frame back to host memory, rate passes
included, and that capture held G2 alone at 200 fps on W-illus-flat 1080p at two slots and at three alike. A probe
without capture ran the same instance at 243.9 / 124.1 fps (4.10 / 8.06 ms a frame), close to G2's timed 4.14 / 7.91
ms at 2^-8. (The first reading blamed two slots in flight for idling the GPU. The slot count never mattered: capture
was the cause, and per-submission GPU spans could not show it, because overlapping submissions sum to the wall time
either way.) Against the probe's rate, the 4 x 7 mixed rows above are:
- +9% at 1080p (265.9 against 243.9);
- -11% at 4K (110.7 against 124.1).

The driver now measures each kind of submission alone, before the passes, and writes an estimated ceiling,
rate_cpu + (1 - rate_cpu x t_cpu_frame) / t_g2, beside each row.

**The retake at 2^-10** [untimed; L4, 20:20-20:25Z, three slots, foreign CPU 0-0.5 cores;
`results/tier0n-cpux-mixed-l4-g10-2020Z.jsonl`]. Every checked frame equals the model, 414 frames from both sides, the
2^-10 kernels' first run in this harness. The device thread is busy 16-27% of the time on W-illus-flat and 43-64% on
S-60k; that was under copy-outs, which slowed every frame, and without them (below) S-60k 1080p becomes bound by the
device thread at 65-67%. G2 alone still costs 5.0 / 11.7 ms a frame in the harness against its timed standalone
3.87 / 7.51 at 2^-10 (section 15.1), because every frame was copied out to host memory, rate passes included, about
25 / 100 MB a frame over PCIe.
Against G2's standalone rate the mixed rows were +0-5% at 1080p and -10-16% at 4K.

**The rerun without copy-outs** [untimed, rates indicative: beside a premerge's hold, foreign CPU 0-0.1 cores; L4,
20:45-20:50Z, 9e6c6a800 at 2^-10, three slots; `results/tier0n-cpux-mixed-l4-g10-2045Z.jsonl` on
`spike/tier0-native-cpux`]. Every checked frame equals the model: 552 frames from both sides, in every mode, split and
tg. With nothing copied out, G2 alone in the harness runs W-illus-flat at 3.96 / 7.86 ms, 2-5% above its timed
standalone 3.87 / 7.51, so capture was nearly all of the handicap. A CPU frame's upload and composite then costs the GPU 1.0 / 2.0 ms on
W-illus-flat and 1.6 / 3.1 ms on S-60k. Frames per second, with 4 x 7 workers and the split composite uploading in
place:

| workload | G2 alone | CPU path alone | mixed | ceiling | mixed against G2 alone (copy, tg, 1 x 27) |
|---|---|---|---|---|---|
| W-illus-flat 1080p | 252 | 147 | 296 | 362 | +18% (+15%, +21%, +22%) |
| W-illus-flat 4K | 128 | 88 | 165 | 193 | +29% (+30%, +31%, +35%) |
| S-60k 1080p | 121 | 61 | 126 | 171 | +4% (+3%, +14%, +15%) |
| S-60k 4K | 56 | 41 | 78 | 95 | +39% (+28%, +42%, +14%) |

**Timed** (L4, 21:07-21:09Z, in the same `tools/measure` as G2's batch above; 4 x 7 workers, split composite in place,
three slots; check passes first, every checked frame equal to the model; load rising from 2.1 to 13 under our own
workers, foreign CPU 0-0.03 cores; `results/tier0n-cpux-mixed-l4-timed-g10-2107Z.jsonl`). Frames per second:

| workload | G2 alone | CPU path alone | mixed (GPU / CPU frames) | ceiling | mixed against G2 alone in the same run | against G2's timed GPU rate |
|---|---|---|---|---|---|---|
| W-illus-flat 1080p | 227 | 149 | 260 (548 / 352) | 363 | +14% | +1% (258) |
| W-illus-flat 4K | 126 | 91 | 166 (569 / 331) | 195 | +32% | +25% (133) |
| S-60k 1080p | 111 | 60 | 139 (494 / 306) | 170 | +25% | +13% (123) |
| S-60k 4K | 63 | 40 | 81 (490 / 310) | 96 | +28% | +27% (64) |

In this pass G2 alone ran W-illus-flat 1080p 12% under its timed GPU rate (227 against 258 fps), which the run does
not explain. Against that rate, mixing adds nothing at W-illus-flat 1080p and 13-27% elsewhere.

**On the L4, mixing pays.** Timed, it adds +14% / +32% over G2 alone in the same run on W-illus-flat and +25% / +28%
on S-60k, reaching 72-85% of the ceiling, and 13-27% over G2's timed GPU rate except at W-illus-flat 1080p. W-illus-flat
1080p reaches 260 fps, 1.7x spike B's CPU path (150); the untimed rerun reached 296 there. On S-60k at 1080p the
device thread is the limit: in the untimed rerun it was busy 65-67% of the time, and packing G2's frame (`set_frame`)
takes 3.2 ms of each. Split and tg differ by less than the noise here.

Host costs on the device thread limit mixed mode on S-60k. With the copy, uploading a CPU frame's records took
3.3-3.6 / 7.1-7.5 ms of its time, and packing G2's frame (`set_frame`) 3.1-5.9 ms; on W-illus-flat, 1.2-2.9 ms and
0.35 ms. The in-place entry removes the copy. Packing remains, and the geometry key's fix (section 15.1) takes 1.0 ms
off S-60k's.

**The mini row** [untimed; gate hold 20:29-20:39Z, Metal, split composite, 2^-10, load 5-11, foreign CPU 1-3 cores;
`results/tier0n-cpux-mixed-mini-g10-2029Z.jsonl` on `spike/tier0-native-cpux`]. Every checked frame equals the model
(552 frames). "CPU path" is the executor's coverage composited on the GPU by G2's split entry; its two figures are for
worker layouts 1 x 9 / 3 x 3. Frames per second of a whole render:

| workload | G2 alone (GPU frame) | CPU path | mixed | ceiling | round one: C0+ with `cs8b`, composed | production as built (timed, section 5) |
|---|---|---|---|---|---|---|
| W-illus-flat 1080p | 17.1 (58 ms) | 58 / 62 | 31 / 32 | 72 / 75 | 63 | 46 |
| W-illus-flat 4K | 8.8 (113 ms) | 34 / 37 | 16 / 17 | 41 / 44 | 37 | 22 |
| S-60k 1080p | 6.3 (159 ms) | 33 / 34 | 11.6 / 12.1 | 38 / 39 | 46 | |
| S-60k 4K | 3.2 (311 ms) | 21.5 / 22 | 6.0 / 6.2 | 24 / 25 | 28 | |

On the mini, mixing halves the CPU path. G2's full frame costs 3.4-6.9x the CPU path's frame time, and with one
in-order queue each CPU frame's composite (3.6-10 ms) waits behind G2's frames in flight. The device thread is busy
only 2-6% of the time. A second queue for composites, unbuilt, would be worth at most the ceiling.

**The Mac's form is the CPU path alone**: the executor, then G2's split composite. It is level with round one's C0+
and `cs8b` on W-illus-flat, and 21-28% below it on S-60k, the executor's remaining ARM cost there. On illustration it
renders 1.3x / 1.5-1.7x production as built (46 / 22 fps at 1080p / 4K), with frames byte-identical to the L4's. The
mixed rows are untimed and production's are timed, so the ratio is indicative.

## 19. How the rest of 2D rides on G2: 3D and the compositor [reasoned; not built]

**Frames with 3D.** Production's 3D frames read Tier 0 through `Y5`: the overlay's area colour, plus `b_s` at the four
3D sample positions. So the frame resolve pairs each 3D sample's backdrop with the overlay's alpha at that sample, but
with the pixel's area colour.

G2's second form keeps `Y5` word for word and adds the correlation it lacks. Per 3D sample, it takes the paint-order
`over` of the paints whose coverage contains that point, using the same point tests that give `b_s`. That is four
fixed-point accumulators a pixel, written as 32 bytes of halves beside or instead of `Y5`'s 16. The resolve then
composites colour and coverage from one point per 3D sample.

G2 already produces `b_s` exactly, and the 2D form's colour before the background is `Y5`'s colour words.

**Layers, clips, mattes and blend modes.** As built, G2's function is over production's flat display list: fills
composited source-over onto one target. Production's Tier 0 has no layer concept either; its builders refuse a layer
with a clip.

Nothing in G2's front passes assumes one target beyond indexing tiles by position, so a target becomes one more
coordinate of the tile index. The flat-target assumptions are four:
1. **The opaque cut** is valid within one target, and only below an opaque draw composited source-over. Inside a
   group it cuts the group's list, and a draw with a backdrop-reading blend mode is never a cut point.
2. **One state per pixel**, with an output step that puts the background under and quantises to 8 bits. A group needs
   neither.
3. **`b_s`** is a product over draws. A group of opacity o transmits 1 - o (1 - the product over its draws), which is
   not a per-draw product, so `b_s` needs an accumulator per group depth.
4. **The tile key** covers the tile's own entries. A group's entry in its parent must carry the child target's tile
   keys as values.

What each would cost:
- **A clip** is a path flattened and binned like a draw. In the fine pass it is a per-pixel push, its 64-sample
  coverage intersected with the clipped draws' masks.
- **An isolated group** (opacity below 1, a non-normal blend, a filter, a matte) is a target of its own. The fine pass
  runs once per nesting depth. To keep zero bleed where its content shares an edge with a parent draw, it carries its
  complex pixels' fragments into the parent: up to 144 bytes a complex pixel and 16 a simple one. A group flattened to
  one colour per pixel would bring conflation bleed back.
- **A matte** is two such targets and a two-source composite op.
- **A blend mode** is a per-entry composite op that applies per fragment, and it enters the tile key.

S1 measured layers at +0.9 / 3.2 ms and filters at +3.1 / 4.0 ms of GPU on W-illus over strips (section 7). In G2 the
same pixels pass through the same fine arithmetic once per target, plus the fragment hand-over at group edges, so the
order of cost should carry over; it is unmeasured.

So G2 can carry the compositor without giving up a property. The work is:
- a target coordinate in the layout;
- a fragment-carrying group entry;
- a clip push;
- a `b_s` accumulator per depth;
- fine levels per depth.

## 20. What limits G2, the limits named, and what remains provisional

**What limits G2.**
- **On the L4**, the fine pass is 81-92% of a heavy frame at 2^-10. Its cost is spread over every edged (tile, draw)
  entry, with no long tail, and is dearest in 64-sample pixels; the passes before it are each under 0.3 ms on
  W-illus-flat. On W-math the fixed passes dominate: an empty frame costs 0.087 / 0.264 ms.
- **On S-60k**, a 16 x 16 tile collects many small shapes (up to 48 entries a tile), and few tiles repeat between
  frames.
- **Not the limit on the L4:**
  - barriers: the fine pass's per-entry barrier sequence costs 0.08 / 0.22 ms with no work on W-illus-flat, 2-6% of
    the pass;
  - empty tiles: skipping them by a tile list saves 19% / 34% of W-math's fine pass (0.124 to 0.100, 0.306 to 0.201
    ms) and nothing on W-illus-flat or S-60k.
- **On Metal**, G2's full frame runs every phase 10-20x its L4 time, so on the Mac the GPU only composites (the
  split composite, at `cs8b`'s cost on illustration). The Mac's frame is then bound by the CPU executor; on S-60k
  its 64-sample masks cost more on NEON's 4 lanes than on AVX2's 8.

**Limits named.**
- **Entries per tile.** A 16 x 16 tile reached by more than 512 draws fails the frame with an error; there is no
  fallback. The workloads peak at 103 (W-illus-flat 1080p).
- **The float boundary.** It rests on an argument (section 14), plus the directed test and the fuzz arm, which pass
  on every executor.
- **The key.** It is exact only for per-position comparison, which is the design's.
- **The 3D form and the compositor** are designed, not built.
- **Round one's limits** still apply to the CPU path (section 9).

**Provisional, and why.**
- Timed: G2 at 2^-10 and the mixed rows on the L4 (21:05Z), and the CPU executor on the mini (20:18Z) and on the
  L4's CPU (W-math). Untimed, from shared hosts: the development figures quoted beside them and every round-two
  Metal figure, the Mac's whole-render rows included.
- The CPU executor's palladion-cpu rows ran under foreign load.
- The executor's S-60k cost on ARM was worked to its stopping point (section 16): 16% / 3% over C0+ per core at
  1080p / 4K, in geometry, emit and lists.
- The function's distance from production is measured on the model, which every executor equals. The whole-frame
  comparison with the exact image covers nine frames, not every frame judged.

## 21. Hand-off to N5: where the function and its checks live

N5 builds the ruled function on the new foundation. Everything below is on local spike branches in this repository's
checkout on the design session's machine: never pushed, kept until N5 has ported what it needs, then deleted. Paths are
under `spikes/tier0n/`; each line names the last commit that touched the file.

**The function's definition** (branch `spike/tier0-native-g2`, tip cf1268cb7):
- `g2/src/model.{h,cpp}` (776cc5e76). The function on the CPU, and the oracle every executor is checked against. It
  holds:
  - the grid (`kGridBits` = 10, and `kGrid`, `kTileGrid`, `kAreaUnit`, `kInvGrid`, `kGridLimit` derived from it);
  - the kept-coverage form (`Model::keep`, `Output::kc`, `kc_off`, `ckey`);
  - the coverage key, seeded by the grid;
  - `composite_kept` and `geometry_key`.
- `g2/src/denorm.h` (36e72daec). The two float-boundary rules.
- `g2/shaders/g2_layout.h` (776cc5e76). The kernels' grid constant (`G2_GRID_BITS`, asserted equal to `kGridBits`) and
  the stored form's layout.
- The canonical serialisation of kept coverage is stated in `notes/g2.md`. Its code is `canonical()` and `kept_diff()`
  in `g2/src/main.cpp` (8c768d488).
- The FXP oracle's grid parameter (`fxp_bits`) is in `common/include/tier0n/judge.h` and `common/src/judge.cpp`
  (776cc5e76).

**The GPU executor** (same branch):
- `g2/src/g2.{h,cpp}` (f23536dff). `tier0n::g2::Gpu`, with:
  - resident paths, `set_frame`, `record`;
  - `record_compose`, `upload_records`, `map_records` / `upload_mapped` (the grid checked on upload);
  - `pin_reference`, `read_kept`.

  The geometry key is computed only when coverage is kept.
- Shaders (776cc5e76):
  - `g2_common.slang`: the edge rule, `mul32`, `floor_tiles`, the key mixer;
  - `g2_geom.slang`: passes P1-P5;
  - `g2_fine.slang`: P6 with the kept-coverage write, the composite-only entries, and the split composite
    (`g2_compose_s` for simple pixels, `g2_compose_c32` for one subgroup per tile over its complex pixels).

  `g2/CMakeLists.txt` builds SPIR-V and MSL.
- `g2/probes/compose-knobs.patch` holds the Metal composite probes, kept out of the kernels.

**The CPU executor** (branch `spike/tier0-native-cpux`, tip 48055ca1c; it merges the G2 branch for the model):
- `cpux/src/cpux.cpp` (734123074). Geometry, tile lists, coverage, the kept form.
- `cpux/src/lanes.{h,cpp}` (86c915b09). The 64-sample int32 lanes in AVX2 and NEON; the NEON mask is the leaner form.
- `cpux/src/flat.{h,cpp}` (c5e93560b). The executor's own flatten, carrying the two float-boundary rules. C0+'s copy is
  untouched.
- `cpux/include/tier0n/cpux{,8,10}.h`. The executor takes its grid from `kGridBits`; the 2^-8 build is kept for
  comparison.
- `cpux/tools/mixed.cpp` (9e6c6a800). The mixed-row driver: check passes, calibrated ceilings, rate passes.

**Byte checks worth porting:**
- `g2/checks.sh` (36e72daec). The GPU against the model byte for byte (RGBA8 and `b_s`), in quick and full forms. It
  covers:
  - the fixtures, Z-*, both denormal files, S-60k, W-math, W-illus-flat, the `-paint` and `-move` files;
  - repeats, shuffles and batches.
- `g2/baseline/grid10.txt` (72b2f51fc). The model's 192 frame hashes at 2^-10.
- `g2/tools/gen_denorm.py` (36e72daec). The float boundary's directed file (cases A-D) and fuzz arm.
- `cpux/tools/gen_lanes.py` (5cb38bfd7). Edges at the executor's 32-bit lane bound. `tier0n-cpux lanecheck` compares
  the lanes against int64 with no model.
- The guard tests (`g2/src/main.cpp`). Altered frames must be refused, and the model side shows what the guard
  catches:
  - `compose --swap A,B` and `--drop D`;
  - `mixed --ref R` on a `-move` file;
  - `tier0n-g2-model kept --drop/--swap --unguarded`.
- `tier0n-g2 ref FILE --back K --oracle`. Every tile served from a reference is recomputed and must equal it.
  `check --keep` compares records in canonical form.
- `tier0n-cpux check` and `kept`. The executor against the model, frame hashes and the stored form.
- `tier0n-g2-model` (`g2/src/model_main.cpp`). `render` (the FD15 shim's command form), `judge` (the distribution
  against both oracles, bleed, identity hashes) and `anchor` (Z-*).
- The judge: `common/` (`tier0n-judge`, the FD15 shim, `judge_bin.sh`); `notes/judge.md`.
- The distance study: `g2diff/` (branch `spike/tier0-native-diff`, 7b26daad8). `tier0n-g2-diff attr`, `pixel`,
  `truth` and `view`, the per-cause chain checked against the model and against production's mirror.

**Timed tools:** `g2/timed.sh` (8c768d488) and `g2/timed_l4.sh` (a0197929e); `cpux/mini.sh`, `cpux/mixed-timed.sh`
and `cpux/phases.sh`. Every row carries the foreign-CPU column.

**Notes, in reading order for a composite author.** In `notes/g2.md`:
- "The function";
- "Kept coverage", all of it: the record, bytes, the canonical serialisation, where a kept tile's paints come from,
  reuse by reference, the coverage key, groups, paint-only frames;
- "Denormals on Metal";
- "Findings" and "Results".

Then `notes/cpux.md`: how it computes the function, the kept form, the floating-point mode, the grid, the mixed row.
"The freedoms", "The passes" and "The 3D output form" in `g2.md` are background.

## 22. Addendum: what exactness and the 64-sample masks cost [untimed, as marked]

Asked 2026-12-11 under the owner's rule that a constraint capping rendering speed is measured, not assumed. Two
constraints were measured: the identity of G2's coverage between Metal, Vulkan and the CPU (section 22.1), and the
64-sample masks of root `I4`'s hybrid (section 22.2). Neither question produced a candidate to put to the owner. The
one change that comes out of them is a faster executor of the function already ruled: the exact division of section
22.1, which N5 takes on both backends.

### 22.1 Identity on Metal

**The question.** G2's full frame on the mini costs 58-323 ms (section 15.4), 3.4-6.9x the Mac's form's frame. How
much of that is arithmetic forced by exactness (64-bit integer side tests, the fixed-point area, correctly rounded
division and square root, the denormal rules), and how much is work any tile kernel would do? Section 15.4's knob rows
place the time (the fine pass is about 90% of the frame; its per-segment-row phase A and its per-pixel forms are most
of that) but cannot separate arithmetic from structure, so three builds of one kernel set were measured side by side.

**The three builds** (branch `spike/tier0-native-g2`) [code]:
- **Integer G2**, the ruled function, as in sections 13-15.
- **The exact division** (`G2_FASTDIV`, 4fd5ee025; the same function bit for bit, Metal in safe math). `div_rn`'s
  mantissa quotient used a 64-bit unsigned division, which an Apple GPU runs in software, once per flattened point in
  count and in place and twice per segment of every analytic pixel. It becomes a native float estimate corrected by up
  to 4 integer steps each way; the specials, unpacking and rounding are `div_rn`'s own.
  - **Its precondition is part of the function's definition for executors:** the corrected quotient step is valid
    only where both mantissas are in [2^23, 2^24). `div_rn`'s unpacking guarantees that at every call site. The
    spec's 2.5-ulp float division then puts the estimate within 3 of the quotient, and the 32-bit remainder is exact
    for any error under 127. A guard in `tier0n-fastdiv-check` refuses any call outside the range, in release builds
    too, and three directed out-of-range calls show the guard fires (2762b50f2).
  - Against `div_rn` on the CPU, with the device quotient modelled as every float within 2.5 ulp and as the correctly
    rounded one moved by up to two floats: 41.3 M cases, 370 M pairs, 0 mismatches, at most 4 steps.
  - 64-bit divisions in the compiled code: 1 / 1 in Metal's AIR (fine / geometry) and 2 / 6 in SPIR-V before, 0 / 0
    after. The new division is 66 32-bit and 7 float operations.
- **Float32** (`G2_FLOAT`, 90fa8e465), the bound on what freeing the arithmetic reaches; bytes differ by design.
  Coordinates, products, side tests, crossings, samples, count and place in float32; native division and square root;
  the snap as a native round; Metal fast math; no denormal rules. Two guards keep it a coherent render: binning widens
  a segment's tile extent by 4 grid units, and the backdrop column is found with the fine pass's own side test (else a
  vertex on a tile corner shifts a whole tile's winding). Tiles, passes, the opaque cut, the complexity rule and the
  split composite are unchanged.

**Measured** [untimed; mini, gate hold 00:04:33-00:13:43Z on 2026-12-12, Metal, 2^-10, load 2-9;
`results/tier0n-g2-q1-mini-g10-0004Z.jsonl`]. Integer G2 and the exact division each pass the quick battery byte for
byte against the model (fixtures, Z-*, both denormal files, S-60k, W-math every 4th, W-illus-flat every 6th, the
`-paint` and `-move` files). GPU ms a frame, 1080p / 4K, with the pipelined frames per second of G2 alone:

| workload | integer | exact division | float32 | exact / float | float's gain the division recovers |
|---|---|---|---|---|---|
| W-illus-flat | 61.6 / 117.8 (16.2 / 8.5 fps) | 54.6 / 104.1 (18.3 / 9.6) | 38.1 / 75.5 (26.3 / 13.2) | 1.43 / 1.38 | 30% / 32% |
| S-60k | 165.9 / 323.1 (6.0 / 3.1) | 127.4 / 236.8 (7.8 / 4.2) | 88.6 / 164.4 (11.3 / 6.1) | 1.44 / 1.44 | 50% / 54% |
| W-math | 1.76 / 3.75 (575 / 269) | 1.50 / 3.27 (673 / 307) | 1.12 / 2.63 (887 / 383) | 1.33 / 1.24 | 41% / 43% |

- The fine pass is 93-98% of every frame. The division takes 6-12 ms off W-illus-flat's and 37-85 ms off S-60k's,
  most where analytic pixels dominate.
- What stays between the exact division and float is the 64-bit side tests and crossings: 15 / 26 ms of W-illus-flat's
  fine pass and 36 / 69 ms of S-60k's. Per call, in compiled IR: `x_in_band` 35 64-bit operations, `first_right` 38,
  `visit_row` 29, `at_corner` 20, `meets` 19, the area's region tests 55.
- Count and place are 3-7% of a frame (W-illus-flat 4.27 -> 3.31 -> 1.54 ms at 1080p). Float wins them 2.2x with the
  snap kept, so the snap itself costs nothing measurable.
- **Float's pixels against the 2^-10 model** (all frames checked): 0.003-0.37% of pixels differ. The worst code is
  4-8 at 1080p, but at 4K single pixels reach 51 (W-illus-flat), 159 (S-60k) and 36 (F-abut-white), most likely a
  winding flip where float misorders a test at a shared vertex (not diagnosed). F-axis and F-coverage stay at 4.

**What it means for the Mac's render** [arithmetic on the rows above and section 18's mini rows]. The Mac's form is the
CPU executor with G2's split composite: 58-62 / 34-37 fps on W-illus-flat and 33-34 / 21.5-22 on S-60k. G2 alone even
in float32 renders 26 / 13 and 11 / 6 fps on the same files and sizes, 2.4-3.6x below it, so lifting exactness on Metal
does not change which form the Mac uses. A mixed render, where the GPU also renders whole frames, is bounded by the
CPU path's rate plus the GPU's time left after compositing every CPU frame (split composite 3.57 / 7.14 ms on
W-illus-flat and 6.36 / 9.93 on S-60k, so the GPU is 22-26% busy) divided by G2's frame time:

| workload | CPU path | mixed ceiling, integer | exact division | float32 |
|---|---|---|---|---|
| W-illus-flat 1080p / 4K | 62 / 37 | 74.6 / 43.2 | 76.3 / 44.1 | 82.5 / 46.7 |
| S-60k 1080p / 4K | 34 / 22 | 38.7 / 24.4 | 40.2 / 25.3 | 42.9 / 26.8 |

The exact division lifts the ceiling 2-4% over integer. Any further exact form reaches at most float's speed, which
lifts it another 6-8%. Neither ceiling exists yet: the measured mixed row is below the CPU path alone (section 18),
because one in-order queue holds each CPU frame's composite behind G2's frames, and a second queue is unbuilt. The
estimate also assumes the CPU is free for coverage; a render whose CPU is busy with other stages shifts the balance
toward GPU coverage, which N5 measures in the whole render. On W-math, G2's frame is cheap in every form (1.1-3.8 ms),
and the CPU path is cheaper still (about 0.45 / 0.67 ms of executor work at 10 threads in the executor's closing mini rows,
`results/tier0n-cpux-mini-final-g10.jsonl` on `spike/tier0-native-cpux`, with a 0.24 / 0.85 ms composite), so a mixed render gains nothing there.

**Decided** (the design session, 2026-12-12):
- The exact division joins the function's executors on both backends, for N5. It is the same function, so nothing
  goes to the owner.
- No further exact form is built now; it would buy under the 10% that would justify it. The deferred option, for N5
  if GPU coverage ever carries the Mac's frames: float-filtered exact predicates. Each side test and crossing is
  evaluated in float with a static error bound (operands are grid integers under 2^25, so a difference of products is
  under 2^51, and the threshold is about 2^-22 of the larger product), falling back to today's 64-bit test only within
  a fraction of a grid unit of an edge. Same bytes; estimated within about 1.1-1.2x of float, the risk being subgroup
  divergence on the fallback. The CPU executor's int32 lanes (section 16) were the first idea and are not the right
  form here: they make the per-sample test 32-bit, and section 22.2's probe shows per-sample tests are not where a
  GPU mask pixel's time goes.
- Float32 coverage is not proposed: no exact form was needed to stay within 1.3x of it on the frames the Mac renders,
  and its 4K outliers would need diagnosis first.
- **Vulkan** [untimed; L4, hold 01:49:39-01:52:22Z on 2026-12-12, no foreign compute process;
  `results/tier0n-g2-fastdiv-l4-g10-0149Z.jsonl`]. The exact division passes the quick battery on Vulkan byte for byte
  against the model. Integer against exact, alternated twice, 1080p / 4K: W-illus-flat 3.93 / 7.62 -> 3.89 / 7.45 ms,
  S-60k 8.17 / 15.75 -> 7.91 / 15.02, W-math 0.338 / 0.691 -> 0.336 / 0.684. The fine pass gains 1-5% (S-60k most),
  count and place move by under 0.04 ms either way. The L4 gains 1-5% of a frame where Metal gains 11-27%: NVIDIA's
  64-bit division routine is a small share of a 3-15 ms frame. The same bits on both backends, so it is kept on both.

### 22.2 The 64-sample masks

**Why a pixel takes a mask** [code; `cpux.cpp`]: two or more draws' edges meet it (the only case that makes it
complex and resolves fragments), or one draw's edges exceed 8 or 64, or they fail the chain test (two pieces of one
outline, a crossing, a tiny loop, a turning curve). Every other pixel takes exact area. Counted by reason (MacBook, 4
threads, untimed; `results/tier0n-cpux-q2-reasons-g10.jsonl` on `spike/tier0-native-cpux`):

| workload | two draws meet | chain failed | over 8 or 64 edges | complex pixels; draws each |
|---|---|---|---|---|
| S-60k 1080p / 4K | 96.7% / 96.9% | 3.3% / 3.1% | 0 | 388k / 652k; 2.7 / 2.3 |
| W-illus-flat 1080p / 4K | 99.8% / 99.8% | 0.2% / 0.2% | 0 | 145k / 277k; 4.4 / 4.1 |

**Three variants of the CPU executor** (`CPUX_SAMPLES`, 8fb300a26):
- 32 and 16 samples: new n-rooks, multi-jittered patterns on the 2^-10 grid that keep the four 3D sample positions (no
  every-2nd or every-4th subset of the 64-sample pattern is stratified in x). Worst single-edge coverage error 0.082
  and 0.125, against 0.041 for 64. Complexity rule, fragments and int32 lanes unchanged.
- No masks: every touched pixel takes the clamped winding integral and composites per draw (conflation).

All four builds render identically on x86 and arm64; the 64 build is still G2's function (0 mismatches on 6 files).

**Mask pixels' share of the frame.** Removing masks saves 17-18% of S-60k's frame and 10-11% of W-illus-flat's at one
thread on x86 [untimed]. The mask kernel alone is 6-10% of the frame on x86 and 13-20% on the mini (section 16's ARM
rows), about twice.

**Speed and quality** (x86, palladion-cpu under a premerge's load 14-23, untimed, two rounds, arms interleaved frame by
frame; `results/tier0n-cpux-q2-cpu-g10.jsonl`. FD15 on all four fixtures at 1080p / 4K, worst over frames 0-3;
`results/tier0n-cpux-q2-fd15-g10.jsonl`):

| variant | 1 thread | 32 threads (noisy) | FD15 | F-abut-white | F-abut-color | F-axis | F-coverage max error (cap 0.12) |
|---|---|---|---|---|---|---|---|
| 64 | 1 | 1 | 32/32 | 63.2 / 66.5 dB, bleed 0 | 56.9 / 59.9 dB | 66.8 / 73.0 dB, code 8 | 0.071 |
| 32 | 1.03-1.06x | 0.97-1.08x | 32/32 | 63.0 / 66.4, bleed 0 | 52.7 / 55.7 | 62.3 / 66.5, code 17 | 0.117 / 0.120 |
| 16 | 1.06-1.10x | 1.00-1.12x | 24/32 | 62.0 / 66.0, bleed 0 | 48.7 / 51.7 | 53.9 / 60.5, code 31 | 0.189 / 0.196: fails |
| none | 1.11-1.21x | 1.10-1.31x | 8/32 | 29.4 / 32.4, bleed 92: fails | 33.7 / 36.7: fails | 40.5 / 44.3: fails | 0.063 / 0.058 |

**On ARM** [timed; mini, gate hold 01:14:35-01:21:15Z on 2026-12-12, timing from load 2.98, foreign CPU 0.7-1.3
cores; `results/tier0n-cpux-q2-mini-timed-g10-0114Z.jsonl` on `spike/tier0-native-cpux`, b29b4bc16]. The executor's
checks equal the model on the mini (6 files and both kept forms, 0 mismatches). Speed-up over the 64-sample build,
two rounds, 1 / 10 threads:

| variant | S-60k 1080p | S-60k 4K | W-illus-flat 1080p | W-illus-flat 4K |
|---|---|---|---|---|
| 32 samples | 1.06-1.07 / 1.07-1.08x | 1.05-1.07 / 1.06-1.07x | 1.07-1.09 / 1.08x | 1.06-1.09 / 1.07x |
| 16 samples | 1.10 / 1.10-1.15x | 1.09-1.10 / 1.10-1.11x | 1.11-1.13 / 1.11-1.13x | 1.10-1.12 / 1.10-1.12x |
| no masks | 1.29-1.32 / 1.30-1.34x | 1.30-1.33 / 1.31-1.33x | 1.19-1.21 / 1.19-1.20x | 1.21-1.22 / 1.19-1.20x |

The mask-pixel branch is 20-24% of S-60k's executor frame on the mini and 29-31% of W-illus-flat's (profiling build,
1 thread; the mask kernel alone 11-12% and 16-17%). So on the Mac's CPU form, the masks cost about a quarter of
S-60k's frame and a sixth of W-illus-flat's: what no masks buys, at the price of F-abut-white's 92-code bleed. 32
samples buys 5-9%, the only variant FD15 allows.

**In G2's fine pass on Metal** [untimed; the section 22.1 hold, two probes, bytes unchecked]. Skipping every sample
test (all-ones masks) takes 8.0 / 11.5 ms off W-illus-flat's fine pass and 10.4 / 12.3 off S-60k's in integer G2
(6.3 / 9.1 and 10.7 / 14.2 in float): 4-13% of the integer frame. Testing 16 of the 64 samples saves under 0.8 ms in
every row. So on a GPU a mask pixel's cost is walking the segments that meet it (fetching them, the corner test, the
ballots past 8 segments), not the per-sample tests, and fewer samples would buy nothing there.

**The GPU composite's complex-pixel path** [untimed; section 15.4's knob rows]. Compositing complex pixels as simple
takes the tg composite from 6.58 / 16.55 to 3.86 / 11.37 ms on W-illus-flat and from 10.11 / 21.58 to 5.09 / 12.41
on S-60k, about 40% of it. The split composite moved most of that structurally (3.57 / 7.14 and 6.36 / 9.93), and in
the Mac's form the composite is not the bottleneck (the GPU is 22-26% busy, section 22.1).

**Decided** (the design session, 2026-12-12): 64 samples stay. Fewer samples cost coverage accuracy, not bleed:
abutting draws split every sample exactly at any count. Narrower masks shrink only the per-sample part of a mask
pixel's work, so even the mini's larger share caps 32 samples near 1.1x and 16 near 1.13-1.18x, and on the GPU they
buy nothing. Bleed comes only from compositing complex pixels one draw at a time, and the whole no-mask gain sits
there. No rule between "64 where needed" and "none" keeps zero bleed and pays: the rule already puts masks only where
two draws' edges meet, apart from 0.2-3.3% of mask records, and giving those exact area keeps zero bleed but buys
under 1% of the frame.
