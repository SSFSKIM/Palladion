# Palladion Specifications Index

On 2026-12-31, **Phase 1 closed as-is** (Landing 55 `e72493de2f` + repairs `ba7459fdb2`) and serialized phases (`P1`–`P5`, `PC`, `PA`) were retired in favour of **eight long-term dependency-driven subsystems (`S1`–`S8`) plus an independent viewer**. Existing Phase 1 files remain in place so git history, ledgers and PR links never break; this index separates living architecture specs from active baseline references and closed/superseded Phase 1 records.

## 1. Living Long-Term Architecture Specs (Source of Truth)

- [`2026-12-05-palladion-design.md`](2026-12-05-palladion-design.md) — **Program Root Specification:** standing purpose, `H1`–`H5`, core invariants `I1`–`I6`, active research unknowns (`R1`–`R9`) & frontier bets, long-term subsystem definitions (`S1`–`S8` + Independent Viewer), dependency map, and historical phase lineage (`P1`–`P5`, `PC`, `PA` → `S1`–`S8`).
- [`2026-12-14-crossings-map.md`](2026-12-14-crossings-map.md) — **Cross-Subsystem Crossings Map:** index of shared boundaries between `S1`–`S8` (attributed time-sampled data, incremental invalidation, bake/checkpoint semantics, light-matter interface, NVIDIA CUDA/OptiX boundary, 2D/stylized/compositing, assets/phonemes).

## 2. Active Baseline Engine References (Current Shipped Mechanics)

These documents specify core mechanisms that remain active in today's shipped engine (`main`) until explicitly superseded by a new subsystem spec (`S1`–`S8`), without freezing future subsystem architecture:

- **GPU, Frame Graph, 2D Function & Edit Loop (`S8`):** [`2026-12-11-below-package-design.md`](2026-12-11-below-package-design.md), [`2026-12-13-c12-streamed-composition-design.md`](2026-12-13-c12-streamed-composition-design.md), [`2026-12-22-c12-n5-2d-function-design.md`](2026-12-22-c12-n5-2d-function-design.md) & [`2026-12-23-n5-kept-layers-design.md`](2026-12-23-n5-kept-layers-design.md) (delegated to by below-package §4.7), [`2026-12-22-edit-preview-design.md`](2026-12-22-edit-preview-design.md), [`2026-12-22-film-of-shots-design.md`](2026-12-22-film-of-shots-design.md).
- **Exact Picture & Colour/Finish Definitions (`I4`, `S3`/`S6`):** [`2026-12-24-2d-picture-definition.md`](2026-12-24-2d-picture-definition.md), [`2026-12-24-c4-leaning-layers-design.md`](2026-12-24-c4-leaning-layers-design.md) (arithmetic and picture rules incorporated by the 2D picture definition), [`2026-12-24-3d-light-definition.md`](2026-12-24-3d-light-definition.md), [`2026-12-23-c4-one-camera-design.md`](2026-12-23-c4-one-camera-design.md), [`2026-12-25-c4-film-look.md`](2026-12-25-c4-film-look.md), [`2026-12-26-c4-vivid-soft.md`](2026-12-26-c4-vivid-soft.md), [`2026-12-26-c4-finish.md`](2026-12-26-c4-finish.md).
- **Assets, Bakes & Scientific Claims (`I5`, `H5`, `S4`/`S7`):** [`2026-12-26-3d-assets.md`](2026-12-26-3d-assets.md), [`2026-12-25-bakes.md`](2026-12-25-bakes.md), [`2026-12-25-what-a-film-claims.md`](2026-12-25-what-a-film-claims.md).
- **Shared Baseline Data Records (until `S1` Common Ground locks):** [`2026-12-24-sampled-field.md`](2026-12-24-sampled-field.md), [`2026-12-24-table-of-rows.md`](2026-12-24-table-of-rows.md), [`2026-12-25-shapes-by-samples.md`](2026-12-25-shapes-by-samples.md).

## 3. Closed Phase 1 Records & Superseded First Slices (Reference Only — No New Feature Growth)

Do **not** treat these documents as binding targets for post-Phase-1 subsystem design (`S1`–`S6`); use them strictly for historical context, measured baselines, or repairs to today's shipped code:

- **Closed Phase 1 Composite & Decision Record:** [`2026-12-05-phase1-studio-visual-core.md`](2026-12-05-phase1-studio-visual-core.md) — closed as-is on 2026-12-31 (retains the full chronological Decision Record).
- **Closed Phase 1 C12 3D Renderer Record:** [`2026-12-24-c12-3d-picture-design.md`](2026-12-24-c12-3d-picture-design.md) — explicitly closed as Phase 1's record; its opening section summarizes hard L4 measurements useful as baseline data for fresh `S3` threads.
- **First Slices Frozen to Repairs-Only (Rebuilt on `S1` Common Ground):**
  - Characters first slice: [`2026-12-25-solid-figures.md`](2026-12-25-solid-figures.md) → rebuilt from first principles in `S5`.
  - Simulation first slice: [`2026-12-25-simulation-design.md`](2026-12-25-simulation-design.md) → rebuilt from first principles in `S4`.
- **Phase 1 Feature & Authoring Design Notes (`2026-12-22`–`2026-12-28`):** all remaining Phase 1 `c2-*`, `c3-*`, `c4-*` (not listed in Section 2), `c5-*`, `c12-*` (not listed in Section 2), and feature notes (`bending`, `colour-scale`, `copies-*`, `data-from-data`, `drawing-from-performance`, `drawn-view`, `footage`, `heaps`, `inside-a-body`, `kept-results`, `linear-outline`, `liquids`, `maps-and-globes`, `marks`, `materials-exactly`, `modelling-by-script`, `names-in-space`, `plants-and-wind`, `rows-*`, `shader-in-space`, `sky-picture`, `solids-cut-open`, `triangles-by-the-picture`, `views`, `wakes-and-splashes`, `water`). With `I1`'s SDK language free to evolve and `S1`–`S6` designing from first principles, these document what Phase 1 built and bind no new subsystem architecture.
