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

### Glyph choice: no alternates, before and after the binding half (C3 `AD9`, #151)

C1's condition on the glyph-choice member: a package without alternates keeps its bytes and its evaluation cost. The bytes are equal: all four packages have the same sha256 before and after. The cost is measured here.
- **The arms:** before is cff4a786, `V1`'s stage 1. After is a5253263, `V2`'s binding half on it, where a glyph's prepared item becomes a vector of one per choice.
- **The block:** in C3's timed block on `palladion-l4`, 2026-12-10, 02:15:17Z to 02:18:05Z. The L4 was held and quiet. The 1-minute load ran 0.20 to 3.86 over the runs.
- **The runs:** `GlyphCost.DISABLED_ManyEquations` at 715 and 7143 equations, `PLD_GLYPH_STEPS` 1 and 8, 5 repeats each, alternating which arm ran first. Build and evaluator do not depend on the step count, so each cell below pools 10 runs per arm.
- **The values:** medians in milliseconds, before → after.

| Scene | Build | Evaluator | Snapshot |
|---|---|---|---|
| 715 glyph | 154.7 → 190.6 | 110.5 → 129.3 | 17.2 → 18.9 |
| 715 whole | 20.1 → 21.8 | 9.4 → 10.7 | 1.2 → 1.2 |
| 7143 glyph | 2029.3 → 1866.0 | 1522.8 → 1366.7 | 237.1 → 220.6 |
| 7143 whole | 198.4 → 190.4 | 116.3 → 105.9 | 10.2 → 9.8 |

**Reading.** The whole form has no `Glyph` node, so the change cannot reach it, and it serves as the control. It moves with the glyph form in each half of the block: both slower in the 715 runs, both faster in the 7143 runs, by similar fractions. In every cell the before and after ranges overlap. So no cost of the per-choice vector shows beyond the run-to-run spread, and choice 0 stays in the vector.

**C1's second look at 715 equations, on the mini.** C1 asked for the 715 cell to be timed again, because its L4 ranges were wide. The L4 had no capacity at its provider, so the rerun went to the mini.
- **The run:** the mini, 2026-12-10, 06:04:23Z to 06:04:57Z, as the command of `tools/gate hold mac --timed` (the mini's gate slot, its 90 s settle, no foreign job waited for), under the measurement lock. Same arms and binaries' commits as above.
- **The method:** `GlyphCost.DISABLED_ManyEquations` at 715 equations, 1 shutter step. 32 pairs interleaved run by run, ABBA (B A, then A B, alternating). Each process times the glyph form and its control, the whole form, so there are 32 runs per arm and form.
- **The load:** the mini's 1-minute load was 6 to 7.5 during the hold, falling from the job that had just ended there. The ABBA order is what makes the ratios sound; the absolute medians are not quiet-machine figures.
- **The values:** milliseconds as Q1 / median / Q3, before → after.

| Column | Form | Before (cff4a786) | After (a5253263) |
|---|---|---|---|
| Build | glyph | 112.50 / 112.75 / 113.07 | 112.30 / 112.50 / 112.77 |
| | whole (control) | 15.80 / 15.80 / 15.90 | 15.72 / 15.80 / 15.80 |
| Evaluator | glyph | 69.93 / 70.10 / 70.30 | 69.20 / 69.30 / 69.57 |
| | whole (control) | 7.20 / 7.30 / 7.30 | 7.20 / 7.30 / 7.30 |
| Snapshot | glyph | 5.40 / 5.50 / 5.50 | 5.40 / 5.40 / 5.50 |
| | whole (control) | 0.30 / 0.40 / 0.40 | 0.40 / 0.40 / 0.40 |

**C1's test.** The row stands if the glyph form's after/before ratio of medians lies within the control's ratio, give or take the larger of the control's two quartile spreads (IQR over median).

| Column | Glyph ratio | Control ratio | Control band | Result |
|---|---|---|---|---|
| Build | 0.998 | 1.000 | [0.994, 1.006] | inside |
| Evaluator | 0.989 | 1.000 | [0.986, 1.014] | inside |
| Snapshot | 0.982 | 1.000 | [0.750, 1.250] | inside |

The snapshot band is wide only because the control's snapshot, 0.3 to 0.4 ms, is at the timer's 0.1 ms resolution; the glyph form's own spread there is under 2%. In every column the after arm is equal or very slightly faster, so the per-choice vector stays, and C1 accepted the row on these figures.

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

### A trim on a glyph, before and after `V1`'s glyph trim (#134)

`V1`'s timed block on `palladion-l4`, 2026-12-09, 21:24:32–21:28:40Z, release build, under the line lock and the measurement lock, nothing else on the machine (load 0.10 at the start, 0.99 at the end, printed beside every run in the raw log). "Before" is stroke scale `32f859d4`, glyph trim's base, which ignores a trim on a glyph (#61). "After" is glyph trim `d6fea759`. Cells are the median over 5 repetitions per tree, with the range in brackets; each repetition is the harness's median of 5 frames. The two trees alternate which runs first within each repetition.

**No trim stated** (`C1`'s condition on #134: every existing scene takes this path). These are the four packages above, unchanged, timed as `PLD_GLYPH_EQUATIONS=<n> PLD_GLYPH_STEPS=<s>`.

| Scene | Steps | Load | Evaluator, before → after | Snapshot, before → after |
|---|---|---|---|---|
| 715 whole | 1 | 0.10–0.24 | 9.1 [8.8–11.5] → 8.9 [8.8–11.5] | 1.0 [0.9–1.1] → 1.0 [0.9–1.1] |
| 715 glyph | 1 | | 95.8 [95.2–106.4] → 95.1 [94.7–115.5] | 13.3 [12.5–15.4] → 12.8 [12.6–15.6] |
| 715 whole | 8 | 0.30–0.41 | 9.0 [8.8–9.2] → 9.2 [8.9–10.8] | 1.0 [0.9–1.0] → 1.0 [0.9–1.1] |
| 715 glyph | 8 | | 104.8 [95.5–107.5] → 103.6 [95.3–104.6] | 15.5 [13.0–16.1] → 14.8 [12.1–15.5] |
| 7143 whole | 1 | 0.41–0.75 | 91.1 [90.4–98.0] → 91.6 [90.8–98.1] | 8.2 [7.1–10.3] → 8.6 [7.1–10.0] |
| 7143 glyph | 1 | | 1204.8 [1200.9–1251.1] → 1204.4 [1202.9–1336.0] | 170.7 [168.4–177.8] → 176.9 [166.3–205.5] |
| 7143 whole | 8 | 0.77–0.91 | 90.5 [90.1–100.9] → 93.6 [91.5–98.3] | 9.1 [8.3–10.6] → 8.6 [7.8–10.4] |
| 7143 glyph | 8 | | 1327.6 [1201.5–1458.5] → 1211.8 [1205.0–1342.9] | 205.6 [171.5–226.6] → 169.5 [166.6–213.0] |

Every after median lies inside its before range, except one that is below it: 7143 glyph at 8 steps, snapshot 169.5 against 171.5–226.6. The path with no trim stated has not become slower. Tier 0 refuses the 7143-glyph frame, as in the rows above (¹), so its strips and resolve are left out.

**The reveal** (`PLD_GLYPH_REVEAL=1`, after tree only). Each equation is written by a per-glyph trim (Manim's `Write` lag) and created with a trim. The frame is timed before the reveal (frame 2), during it (frame 35, a partial trim drawn inline) and after it (frame 70, every trim exactly [0, 1], drawn by resource). The test asserts that the after frame's bytes equal the scene built without the trim tracks. The figures are the median of 3 repetitions, snapshot in ms, with the range in brackets. Beside them is the no-trim row from the table above (after tree, same count and steps).

| Scene | Steps | Before reveal | During | After (full trim) | No trim stated, after tree |
|---|---|---|---|---|---|
| 715 whole | 1 | 1.9 [1.8–2.3] | 3.3 [3.2–3.5] | 2.0 [2.0–2.2] | 1.0 [0.9–1.1] |
| 715 glyph | 1 | 20.1 [19.2–22.9] | 26.0 [25.1–31.9] | 22.1 [20.8–25.9] | 12.8 [12.6–15.6] |
| 715 whole | 8 | 2.0 [1.9–2.2] | 20.1 [19.3–20.3] | 2.0 [2.0–2.1] | 1.0 [0.9–1.1] |
| 715 glyph | 8 | 20.6 [19.6–25.4] | 205.7 [203.5–265.3] | 21.1 [21.0–26.8] | 14.8 [12.1–15.5] |
| 7143 whole | 1 | 24.4 [22.5–24.7] | 23.4 [22.6–23.8] | 25.4 [25.1–25.9] | 8.6 [7.1–10.0] |
| 7143 glyph | 1 | 187.4 [179.9–228.1] | 246.7 [236.6–316.6] | 200.2 [193.9–247.6] | 176.9 [166.3–205.5] |

**Reading the reveal.**
- **No before column.** The before tree ignores a trim on a glyph and has no reveal variant, so there it would time the untrimmed scene, which the table above already does.
- **The full-trim frame costs what the frame before the reveal costs.** Drawing by resource at exactly [0, 1] adds nothing over a frame whose trims have not begun. Only frames inside the reveal pay for drawing inline, and at 8 steps a moving trim is evaluated at every step.
- **Why the full-trim frame costs more than the no-trim row.** The reveal scene is not the no-trim scene. Its whole form has twice the nodes (1,431 against 716 at 715 equations), and both forms carry trim tracks that are evaluated at every frame. So the gap to the last column is the cost of the tracks being present, at every frame, before the reveal as much as after it. It is not the cost of drawing at full trim.

**What was measured, and how it was proven.** The L4's trees are `tools/on` syncs; their `.pld-sync-commit` reads `worktree`, not a sha. Each tree was accepted only when all three of these conditions held:
1. The gate run that synced and built it records the expected commit with `dirty: false`:

   | Tree | Commit | Gate run |
   |---|---|---|
   | before | `32f859d4` | 20261209-073240-v1-trial-32f859d-7518 |
   | after | `d6fea759` | 20261209-090640-v1-gate-d6fea75-53612 |
   | reuse (below, `perf/workloads/static_paths`) | `53e4f0da` | 20261209-121557-v1-gate3-53e4f0d-72660 |

2. The content check, run at about 21:24Z: `git hash-object` of every file in the tree's `.pld-sync-manifest` equals `git ls-tree -r` of the expected commit, with none missing and none extra:
   - before: 1264 files;
   - after: 1266 files;
   - reuse: 1267 files.

   Each tree also differs from its neighbouring commit, so the check tells the commits apart.
3. The test binary is newer than the sync record, and no manifest file is newer than the binary.

The preflight, at 21:24:32Z, pinned each timed binary to the mtime the proof read, and would have stopped the block had either moved. Each binary timed:

| Tree | Test target | Built | Used by |
|---|---|---|---|
| before | `pld_eval_paths_test` | 15:34:19Z | part 1, before |
| after | `pld_eval_paths_test` | 17:08:46Z | part 1, after; the reveal |
| reuse | `pld_eval_scene_test` | 20:17:57Z | the curve reuse row |

The trees' sync records were written at 15:33:11Z, 17:07:03Z and 20:16:54Z. Their newest manifest files date from 15:33:06Z, 17:06:56Z and 20:16:48Z.
