# spike/tier0-native — status

Question: with Vulkan 1.4 on the L4 and Metal 4 on Apple silicon used without a portability constraint,
what is the fastest mechanism for Tier 0 that meets its correctness properties, per backend, by what
margin over production, and what limits it? Findings report (when written):
`docs/doperpowers/ledgers/2026-12-10-archrev-tier0-native-findings.md`. Branch is local only.

## Workstreams (each on its own local branch and worktree, merged here by the lead)

| id | what | branch / worktree | state |
|---|---|---|---|
| WL | workloads, oracles, shared comparison (`common/`, `tools/`) | this branch | built |
| C0+ | improved CPU strips (bit-identical to production) + coverage cache (geometry key with shows bit) + upload variants | `spike/tier0-native-cpu` (merged 1f52041d5) | done untimed (notes/cpu.md): FastBuilder ~1.5-2x production at 28 threads, same function; cache: geometry-unchanged frames 0.01-1 ms; ReBAR over 23 GB on the L4; timed.sh at 64995511e: L4 ~6 min, mini ~70 s |
| G1 | GPU compute strips (production's function, bit-identical), resident regime, batches, anchor form | `spike/tier0-native-g1` (round one merged dea7b0bf0) | bit-identical to production on every frame checked on the L4, deterministic over repeats/shuffles/batches, reuse classes correct; untimed GPU slow (W-math ~9-13 ms, W-illus-flat ~71-93 ms) because flatten and bucket walk a path per thread: round two (parallel flatten per curve/point, bucket per segment) in progress before the window; timed.sh ~8.5 min |
| H1 | hardware raster into per-pixel coverage state (Vulkan interlock; Metal ROG) | `spike/tier0-native-h1`, `.claude/worktrees/spike-tier0n-h1` | Vulkan round one done (merged 840163008): bit-identical to production mask64 on L4, untimed ~25-30x production's GPU on W-illus-flat (DRAM composite state + coverage re-derivation), ~2x on W-math; stopped on Vulkan, timed.sh in the round-one batch. Now: Metal tile-memory strip resolve straight to output (Apple no-intermediate candidate) |
| FXP | a snapped fixed-point canonical-edge rule (no binary64; same on every backend), on the CPU: property, FD15, cost | `spike/tier0-native-fxp` (merged a9f9044fd) | done: notes/fxp.md. Recommends adoption; Metal ports use it, Vulkan keeps fp64 for bit identity with production |
| PA | prior art (Vello sparse strips GPU, Li et al., Rive) | notes only | done: notes/prior-art.md |
| FX | two-class abutting fixture (resident paths vs CPU polylines) | this branch, `common/src/abut_classes.cpp` | done: notes/lead.md |

| G2 | (round of 2026-12-11, byte identity lifted) a GPU-shaped Tier 0: FXP edge rule, order-free binning, coverage computed in the resolve, final colour written, keyed tile reuse; Vulkan then Metal | `spike/tier0-native-g2` (G1 worker) | designing / building offline; hosts wait for the coordinator |
| JD | the judge without bytes: FD15 adapter for `judge_fixtures.py`, distribution against the CPU mirror, identity hashes, Z-* on outputs; and what the freedom buys a CPU builder | `spike/tier0-native-judge` (FXP worker) | building |

Rules of the round (coordinator, binding): identity with production's bytes or between builders is not required; a ranked
candidate meets the visual properties (bleed 0, FD15, `b_s` exact point tests, nonzero/even-odd, anchor rule), same-machine
run-to-run identity over order, threads and batch, and writes every pixel every frame. The report judges in throughput
terms: GPU ms and CPU core-ms a frame on each side, against the offline CPU path (a worker per core, one-core C0+ build,
the fused resolve).

## Workloads (outside the repository: `~/.local/share/tier0n/data/`)

| name | source | per frame (1080p / 4K) |
|---|---|---|
| `W-math` | blob store (`ci/blobs/k5.json`), 120 frames | 2,337 draws; 4.4–5.2 k / 5.8–6.5 k segments |
| `W-illus-flat` | `tools/flat_illus.py` over `spike/s1`'s `W-illus` (gradients to their mean stop, layers dropped, layer opacity folded): what production renders | 10,055 draws; 539 k / 708 k segments; 8.4 M / 16.8 M strip words |
| `S-60k`, `S-100k` | `tools/gen_stress.py` (circles, triangles, an abutting grid; 8 frames) | 60 k / 100 k draws; S-100k is refused by production (16-bit paint index) |
| `F-*` | `spike/s1` fixtures | |
| `*-paint-zero` (`W-math-paint-zero`, `W-illus-flat-paint-zero`, 8 frames) | `tools/paint_only.py --zero 4`: as `*-paint`, but one visible group's opacity is exactly 0 in frame 4 only (W-math: 1352 -> 889 -> 1352 commands over frames 3-5) | a coverage cache must rebuild at frames 4 and 5 |
| `*-paint` (`W-math-paint`, `W-illus-flat-paint`, `S-60k-paint`) | `tools/paint_only.py`: one frame's transforms and visible set held, group opacities varying every frame: the paint-only frame class | same strips every frame, different paints |

Frame classes every candidate reports (review of 2026-12-11): nothing changed (one frame repeated), paint only
(`*-paint`), geometry changed (the workloads as captured). Every ranked candidate also shows identical output
over repeated runs (run-to-run identity beside exactness).

## Checks

- `tier0n::compare` (`common/`): strip buffers equivalent per wide tile (commands, data words, complex bits,
  paints, lists) independent of layout; overlays bit-identical. `tier0n-selfcheck` exercises it on production.

## Measured

Timed turn 2026-12-11 13:40-14:03Z (L4: G1 round two, S1's compositor, H1-vk trim, C0/C0+ with the move class;
mini: H1-mtl resolves and production's Metal resolve, C0/C0+). Figures, provenance and verdict: the findings report
(`docs/doperpowers/ledgers/2026-12-10-archrev-tier0-native-findings.md`); raw lines in `results/`.

- Vulkan: C0+ wins (2.1-4.3x production end to end on geometry frames; reuse frames 0.01-0.6 ms of CPU). G1 round two
  exact but 1.2-14x slower than C0+'s CPU build (level on S-60k); round three written, gap granted 14:07Z.
- Metal (provisional): C0+'s strips + `cs8b` (compute to final colour); tile memory loses 1.2-2.1x.
- Per-row reuse keeps little on moves (6-23%); wide-tile cache designed (notes/cpu.md), not built.

## Next

See each workstream's notes in `notes/`.

Design v3 (2026-12-11) rules every candidate meets: a candidate that writes the final output writes every pixel
every frame (untouched tiles take the background as a constant fill in the same dispatch, timed with it); the
coverage cache's geometry key holds a per-draw "shows" bit computed by production's own expression (float32
alpha times opacity exactly zero drops the draw), path, transform, fill rule, stroke parameters, scene map, frame
and output size, Tier 0 mode, per-step structure; coverage kept across frames on the GPU is a shared derived
product (one named producer pass, immutable after, producer before consumers, a producer fault or overflow
invalidates every consumer, consumers' bits identical whether reused or rebuilt).
