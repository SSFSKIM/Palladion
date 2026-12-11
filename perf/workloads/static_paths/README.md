# Static paths: what a frame costs before it is drawn

- `static_paths.py` was written by `C3`'s child `V1` for its `K1.e` profile and is kept
  unchanged: 10^4 static closed paths of 8 cubics in 100 groups, one 10 s beat, nothing
  animated (a stand-in for W-illus).
- `measure.py` (`K1.f`) times `pld-ir keys` per frame on that scene, on
  `cpp/ir/tests/py/bench_builder.py`'s W-math-sized scene, and on that scene with one
  Transform (`w_math_morph`), at 1 and 8 shutter steps, for one or more builds of `pld-ir`
  side by side, under the measurement lock and with the load average beside the rows.
  `--scene` picks some of the scenes; `--profile` adds the split by category from
  `perf/tools/profile/` (Linux).

From a checkout root inside `tools/env`, with a release build:

    python3 perf/workloads/static_paths/measure.py \
        --pld-ir before=<old pld-ir> --pld-ir after=build/release/cpp/ir/pld-ir --profile

## Rows: `K1.e`, the static path

**A morph takes the static path** (`c3/v1-morph-static`). Until it, a package holding any morph
(every `Transform`, every `TransformMatchingTex`) ran without the static path on every frame at
more than one shutter step, morphing or not. Now the morph's own steps (its progress, its five
style steps and its points) run again only over the frames in which its progress moves, and a node
that reads the morph varies through what it reads: a live read of its style or box runs again at
every frame, as any live read of a node with a track does (the rule is in the header of
`cpp/eval/src/static_path.cpp`). Its rows,
`w_math_morph` before and after, are to be timed.

On `palladion-l4`, release, `measure.py` under the measurement lock. "Before" is
`c8a0e13` (the evaluator before `K1.e`), "after" is `19a331d` (the static path with
its review's fixes; the C++ is unchanged since). Runs 3 and 4 used `perf/` as of
`59a87cb`, run 5 as of `7099c8b`. Load is the 1-minute average at the start and end
of each run, on 28 CPUs.

| Run, load | Scene | Steps | Before, ms/frame | After, ms/frame |
|---|---|---|---|---|
| 3, 6.2 → 3.3 | 10⁴ static paths | 1 | 16.57 | 17.07 |
| | 10⁴ static paths | 8 | 144.11 | 17.54 |
| | W-math (2,337 paths) | 1 | 1.83 | 1.83 |
| | W-math (2,337 paths) | 8 | 23.03 | 13.31 |
| 4, 6.3 → 4.9 | 10⁴ static paths | 1 | 16.43 | 17.61 |
| | 10⁴ static paths | 8 | 148.87 | 18.55 |
| | W-math (2,337 paths) | 1 | 1.84 | 1.81 |
| | W-math (2,337 paths) | 8 | 23.37 | 13.74 |
| 5, 1.2 → 2.1 | 10⁴ static paths | 1 | 17.03 | 16.98 |
| | 10⁴ static paths | 8 | 143.87 | 16.43 |
| | W-math (2,337 paths) | 1 | 1.83 | 1.84 |
| | W-math (2,337 paths) | 8 | 22.69 | 13.11 |

At one step the static path reuses nothing (it reuses a value only within a frame).
On 10⁴ paths at one step "after" came out up to 7% slower in the loaded runs and
equal in the quiet one (run 5); at one step it runs no comparison and copies no scene.

Where a frame's time goes, run 5, by `perf/tools/profile/report.py`'s categories:
the shares of the frame loop alone (only samples under the per-frame calls:
`snapshot()`, the section hashes and frame key, the BLAKE3 of the bytes), times the
row's ms per frame. Samples are classified with their inlined frames. What
`Realizer::overlay` packs and encodes to decide whether the steps collapse is
attributed by its caller, apart from the frame's own `Pack` and its key, and apart
from the package's hash and verification at load.

| Scene, steps, build | Evaluation (first step; before: every step) | Inheritance (later steps) | Overlay step comparison | Realize (draws, freeing) | Serialization (`Pack`) | Keys | Check | `snapshot()` and other |
|---|---|---|---|---|---|---|---|---|
| 10⁴ static paths, 8, before | 35.3 | — | 64.8 | 30.9 | 2.4 | 3.2 | 0.1 | 7.3 |
| 10⁴ static paths, 8, after | 4.7 | 0 (every frame holds) | 0 | 4.7 | 2.9 | 3.9 | 0.3 | 0 |
| W-math, 8, before | 7.2 | — | 5.2 | 2.9 | 2.5 | 3.2 | 0.2 | 1.6 |
| W-math, 8, after | 1.0 | 1.9 | 0 | 4.5 | 2.4 | 3.2 | 0.1 | 0 |
| 10⁴ static paths, 1, before | 4.9 | — | 0 | 4.8 | 3.0 | 3.8 | 0.2 | 0.3 |
| 10⁴ static paths, 1, after | 4.9 | — | 0 | 5.2 | 2.8 | 3.9 | 0.2 | 0 |

Over the whole process, the samples classified as load (the package's load and the
evaluator's creation, by leaf; the resource hashing under `parse_container` falls in
keys) are 12.4% on 10⁴ paths at 8 steps after (the profile's 40 frames, `0:40`),
1.3% before, and 3.4% and 1.9% on W-math; the frame loop's split above leaves all
startup out by phase. After `K1.e` the
overlay's comparison (`same_step`) does not show at this sampling rate. On W-math
every frame moves (a tween per group), so its eight overlay steps are all realized,
packed and hashed; inheritance is mostly the copy of the first step's scene.

The 20,000-clip chain (`Captures.DISABLED_ChainSnapshotCost`, in process, 50 frames
over its first 5,000 clips, median of 5, under the lock; load 3.5 → 22.1, a build
started during it), ms per frame at 8 steps, two runs each:

| Path | Before the review's fix (linear `clips_vary`) | After it (binary search) |
|---|---|---|
| Reference (every step evaluated) | 0.078, 0.080 | 0.080, 0.078 |
| Static | 0.096, 0.098 | 0.088, 0.084 |

Every frame of the chain moves, so the static path saves nothing there; what it adds
is classifying the steps and copying the first scene. At one step both paths take
0.009 ms.

## Rows: `V1`'s curve reuse (#142), a plot at rest

A curve that varies only by what it reads takes its last sampling again while those values hold (`NodePrep::LastSampling`, `cpp/eval/src/scene_impl.h`). The row is `CurveReuseCost.DISABLED_PlotAtRest` in `cpp/eval/tests/curve_reuse_test.cpp`:
- **The scene:** a plot `(2 t r, sin(k t r))` revealed by a tracker `r` that tweens from 0 to 1 over frames [5, 35) and then holds.
- **What is timed:** 240 held frames from frame 50, each a `SceneEvaluator::snapshot` call (evaluation and the snapshot's bytes).
- **Modes:** the slot off (`set_curve_reuse(false)`, sampled at every instant) and on, alternating within each of 7 repeats, each evaluator warmed in its own mode.
- **The figure:** the median per-frame time over all 1,680 timed calls.
- **Check:** every timed frame's bytes are checked, outside the timed region, against a fresh evaluator's with the slot off.

Run, in a release build, from `build/release/cpp/eval`:

    PALLADION_SELF_CHECK=0 PLD_REUSE_FRAMES=240 PLD_REUSE_STEPS=<s> PLD_REUSE_REPEATS=7 \
        ./pld_eval_scene_test --gtest_also_run_disabled_tests --gtest_filter=CurveReuseCost.*

On `palladion-l4`, 2026-12-09, in `V1`'s timed block. The tree is `53e4f0da`, and its binary `pld_eval_scene_test` was built at 20:17:57Z; both are proven as recorded in `perf/workloads/glyph_tiling/README.md` ("What was measured, and how it was proven"). The block ran under the line lock and the measurement lock, load 0.98.

| Curve | Points | Steps | Slot off (ms per frame) | Slot on (ms per frame) |
|---|---|---|---|---|
| `sin(6t)` | 234 | 1 | 0.1913 | 0.0043 |
| `sin(60t)` | 918 | 1 | 0.7663 | 0.0096 |
| `sin(6t)` | 234 | 8 | 1.5182 | 0.0237 |
| `sin(60t)` | 918 | 8 | 6.1372 | 0.0650 |

Once the plot holds, a frame no longer resamples it. What remains is the snapshot's own work and the check of the read values against the slot. At 8 steps the slot-off figure is about eight times the 1-step one, so each step samples the plot again.
