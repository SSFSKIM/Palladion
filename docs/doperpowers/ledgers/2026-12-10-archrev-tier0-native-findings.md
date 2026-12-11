# Archrev spike A: the fastest exact Tier 0, native, per backend — findings

Dispatched 2026-12-10 by the below-the-package design session (`design.md`, section 4.7 and section 7).
Branch `spike/tier0-native` (local only, never pushed); prototype code under `spikes/tier0n/`, workstream
notes under `spikes/tier0n/notes/`. Claims are marked **[timed]** (taken under `tools/measure` in a granted
window, with machine, resolution, workload, commit and uptime token), **[untimed]** (a development run on a
shared host: an order of magnitude, never a margin), or **[code]** (read from source).

> DRAFT: sections marked "pending the window" are filled from the timed batch.

## Verdict

(pending the window)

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
| C0+ | the same function, restructured CPU builder (spin pool, fused flatten+bucket, heaviest rows first, stable counting sorts, one write into the final layout), a coverage cache keyed on the geometry part, and four upload paths (staging + copy, host memory, ReBAR in place, transfer queue) | `spikes/tier0n/cpu/` | built, identical to C0 |
| G1 | production's builder as Vulkan compute kernels: prepare, flatten, bucket, pieces (tile-owner CAS), sweep (a subgroup per (draw, strip row), lanes = samples), assemble; resident and per-frame regimes; batches of frames per submission; coverage reuse; the anchor-form transform | `spikes/tier0n/g1/`, `spikes/tier0n/gpu/` | built, byte-identical to C0 on the L4 |
| H1-vk | hardware rasterisation into per-pixel coverage state: one instanced quad per (draw, pixel row), 64-sample winding in registers, production's composite under ordered pixel interlock | `spikes/tier0n/h1/` | built, bit-identical to C0's mask64; stopped |
| H1-mtl | Apple: production's strips resolved in tile memory (tile shader into an imageblock) straight to the final colour, every pixel written each frame; beside it compute to RGBA8, compute to `Y5`, and production's two-pass shape | `spikes/tier0n/h1/metal/` | built, correct on the mini |
| FXP | the canonical-edge rule re-derived in fixed point (1/256 px snap, exact int64 orientation, no binary64), on the CPU | `spikes/tier0n/fxp/` | built, judged |

(Per-candidate correctness and cost sections follow; pending the window for the timed parts.)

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

## 5. Costs (pending the window)

## 6. What limits each (pending the window)

## 7. How the rest of 2D rides on the winner (pending the window)

## 8. Memory and overflow

- C0 and C0+: every size is known on the CPU before upload; nothing can overflow on the GPU.
- G1: every variable region has a capacity; a kernel that would pass it records the size it needed and sets a flag;
  the host grows every region to the reported sizes and reruns the frame (and, under coverage reuse, every consumer
  recorded after it). Warm frames never overflowed; warm-up took 0 retries on W-math, 5 on W-illus-flat 4K, 3 on
  S-60k [untimed]. Device memory reached: about 48 MB of work buffer on W-math, 732 MB work plus 112 MB output on
  W-illus-flat 4K, 560 MB on S-60k [untimed]. A retry costs one frame's GPU time plus reallocation; output bits do
  not depend on capacity (the checks run at every size the warm-up passed through).
- H1: per-pixel state is fixed by the frame size; fragment overflow merges by production's rule, deterministically.

## 9. Limits named

- The 16-bit paint index (65,536 visible draws) is production's command format; G1 and C0+ inherit it and refuse
  S-100k as production does. Widening it is a command-format change for the resolve; not built.

## 10. Housekeeping and provisional items (pending)
