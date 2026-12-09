# Glyph tiling

Glyph nodes at scale (C3 `V2`, composite `AD9`). One equation, `x^2 + \frac{a_1}{b} = \sum_{k=1}^{n} k`, has 14 typeset items. It is tiled over the 16:9 frame, every copy visible:

- 715 copies make about 1e4 glyphs;
- 7143 copies make about 1e5.

Each count is built in two forms:

- **whole:** each equation is one node and one draw;
- **glyph:** each item is a `Glyph` node of its own.

The scenes and the typeset stand-in are in `cpp/eval/tests/glyph_tiling.{h,cpp}`. The equations are composed for this workload and carry nothing else.

## Reproducing the four packages

From a clean checkout, after `tools/bootstrap`:

```sh
tools/env cmake --preset release && tools/env cmake --build --preset release --target pld_eval_paths_test
mkdir -p <dir> && PLD_GLYPH_WRITE=<dir> tools/env build/release/cpp/eval/pld_eval_paths_test \
  --gtest_also_run_disabled_tests --gtest_filter=GlyphTiling.DISABLED_WritePackages
```

This writes `glyph_tiling_{715,7143}_{whole,glyph}.pldn` to `<dir>`. The packages are produced on demand and never committed. They are byte-identical from run to run (sizes 381864, 4245328, 3698728 and 42170576 bytes at the first row below).

The measurement below is `GlyphCost.DISABLED_ManyEquations` in `cpp/eval/tests/glyph_nodes_test.cpp`. Run it as `PLD_GLYPH_EQUATIONS=<n> ... --gtest_filter=GlyphCost.*`, under the measurement lock (`flock ~/locks/measure`), and record the load average beside its row.

**The typeset stand-in.** Until `K9.b`'s typeset stage is on trunk, the packages are typeset by the stand-in in `glyph_tiling.cpp`. It writes each equation as one path and, in glyph form, writes its items bound by key. When `K9.b` is on trunk, whoever next measures replaces the stand-in with the real stage and notes it in a row here, so rows before and after that change are not read as one series.

## Rows

These are timings in milliseconds on `palladion-l4`, a release build. "Build" is the ir stages and excludes the stand-in. "Frame" is the median of 5 frames after a warm-up: snapshot / display list / strips / resolve at 1920×1080, in Hybrid64. Python is the builder's `Scene` plus `to_wire`, with placeholder glyph keys.

| Date, commit, load (1 min) | Scene | Package | Build | Evaluator | Frame | Python |
|---|---|---|---|---|---|---|
| 2026-12-07, V2 glyph branch before the index, 3.3 | 715 whole | 0.38 MB | 19 | 10 | 1.3 / 0.1 / 8.8 / 49 | 2.5 + 30 |
| | 715 glyph | 4.2 MB | 141 | 95 | 25.6 / 1.4 / 8.1 / 47 | 32 + 240 |
| | 7143 whole | 3.7 MB | 161 | 136 | 8.0 / 0.5 / 34 / 42 | 30 + 385 |
| | 7143 glyph | 42 MB | 1797 | 2197 | 363 / 17 / refused¹ | 987 + 3352 |
| 2026-12-07, V2 `878dc05` (typeset index built once), 8.6 | 715 whole | 0.38 MB | 15 | 8.5 | 1.2 / 0.1 / 8.1 / 41 | |
| | 715 glyph | 4.2 MB | 135 | 75 | 21.7 / 0.9 / 7.1 / 37 | |
| | 7143 whole | 3.7 MB | 161 | 83 | 8.9 / 0.5 / 35 / 42 | |
| | 7143 glyph | 42 MB | 1627 | 881 | 271 / 16 / refused¹ | |

¹ Tier 0 refuses a frame with more than 65,536 visible draws, the strip format's paint index. This ceiling is inherited by `C2`.

### Hidden glyphs (C3 `V6`'s numbers that follow a value)

These rows were measured by `V6`'s executor, using the `PLD_GLYPH_CANDIDATES` and `PLD_GLYPH_STEPS` variant of `GlyphCost.DISABLED_ManyEquations`. That variant is `V6`'s and is committed here by `V2`.

- **Scene:** 69 equations, glyph form: 966 glyph nodes.
- **Setup:** release build on `palladion-l4`, under the measurement lock, two repetitions.
- **The cases:**
  - **constant:** every glyph drawing, with constant properties.
  - **expressions:** every glyph drawing, with `Visible` and `Translation` as expressions of Time.
  - **one in seven:** the same expressions, with `j mod 10 = 0` drawing, which is 2 of each equation's 14 items, or 138 draws.
- **Timings:** snapshot per frame, median of 5, in milliseconds, at 1 and at 8 shutter steps.

**These rows are indicative only.** The load average was 8 to 10 during the run. The 686-equation rows (10,291 nodes) were not stable under that load and are left out.

| Date, load (1 min) | Case | Draws | Snapshot, 1 step | Snapshot, 8 steps |
|---|---|---|---|---|
| 2026-12-07, 8–10 | constant | 966 | 2.0 | 8.9–9.0 |
| | expressions | 966 | 2.7–2.8 | 11.0–11.4 |
| | one in seven | 138 | 2.1–2.4 | 6.0–6.5 |

**Reading.** A hidden node still pays its property evaluation, transform and bounds. Emitting no draw saves the snapshot's draw work, roughly half the per-node cost at 8 steps in these rows. At 1 step it saves little.

### `pld-ir keys` per frame, before and after `K1.e`

The four packages above, timed as `perf/workloads/static_paths/measure.py` times its scenes: (time of frames 0..1+F) − (time of frame 0 alone), over F, the median of 5 runs, the two builds alternating within each run. F is 20, and 5 for 7143 glyph. On `palladion-l4`, release, under the measurement lock, load 3.0 at the start and 10.3 at the end. "Before" is `c8a0e13`, "after" `19a331d` (the static path with its review's fixes). Nothing in these scenes moves, so after `K1.e` a frame at 8 shutter steps costs what one at 1 step does.

| Scene | 1 step, before → after (ms) | 8 steps, before → after (ms) |
|---|---|---|
| 715 whole | 0.54 → 0.54 | 4.83 → 0.54 |
| 715 glyph | 11.05 → 10.58 | 97.36 → 10.45 |
| 7143 whole | 6.85 → 6.50 | 71.66 → 6.85 |
| 7143 glyph | 232.2 → 223.8 | 1827.2 → 213.0 |
