# Static paths: what a frame costs before it is drawn

- `static_paths.py` was written by `C3`'s child `V1` for its `K1.e` profile and is kept
  unchanged: 10^4 static closed paths of 8 cubics in 100 groups, one 10 s beat, nothing
  animated (a stand-in for W-illus).
- `measure.py` (`K1.f`) times `pld-ir keys` per frame on that scene and on
  `cpp/ir/tests/py/bench_builder.py`'s W-math-sized scene, at 1 and 8 shutter steps, for
  one or more builds of `pld-ir` side by side, under the measurement lock and with the
  load average beside the rows. `--profile` adds the split by category from
  `perf/tools/profile/` (Linux).

From a checkout root inside `tools/env`, with a release build:

    python3 perf/workloads/static_paths/measure.py \
        --pld-ir before=<old pld-ir> --pld-ir after=build/release/cpp/ir/pld-ir --profile

## Rows: `K1.e`, the static path

On `palladion-l4`, release, under the measurement lock. "Before" is `c8a0e13` (the
evaluator before `K1.e`), "after" is `45f0583` (a step that holds over the frame is
evaluated once; overlay steps compared by value). Load is the 1-minute average at the
start and end of the run, on 28 CPUs; the second run shared the host with a build.

| Run, load | Scene | Steps | Before, ms/frame | After, ms/frame |
|---|---|---|---|---|
| 1, 1.7 → 6.3 | 10⁴ static paths | 1 | 16.40 | 16.41 |
| | 10⁴ static paths | 8 | 143.68 | 16.37 |
| | W-math (2,337 paths) | 1 | 1.81 | 1.82 |
| | W-math (2,337 paths) | 8 | 23.18 | 13.42 |
| 2, 28.5 → 10.8 | 10⁴ static paths | 1 | 19.36 | 20.79 |
| | 10⁴ static paths | 8 | 155.43 | 17.83 |
| | W-math (2,337 paths) | 1 | 1.79 | 1.80 |
| | W-math (2,337 paths) | 8 | 22.98 | 13.20 |

At one step nothing changes, as expected: the static path reuses a step's value only
within a frame. What remains after, by `perf/tools/profile/report.py`'s categories
(run 2, ms per frame from the shares; "load" is the evaluator's creation, once per
process over the 40 or 120 frames sampled):

| Scene, steps | Evaluation, first step | Inheritance, later steps | Realize (draws, comparison, freeing) | Serialization (`Pack`) | Keys | Check | Load |
|---|---|---|---|---|---|---|---|
| 10⁴ static paths, 8 | 4.25 | 0 (every frame holds) | 4.62 | 2.44 | 3.89 | 0.36 | 2.08 |
| W-math, 8 | 1.10 | 1.74 | 4.52 | 2.12 | 3.22 | 0.10 | 0.41 |
| W-math, 8, before | 7.52 (every step) | — | 2.89 | 4.15 | 5.82 | 0.23 | 0.45 |

On W-math every frame moves (a tween per group), so its eight overlay steps are all
built, packed and hashed; inheritance is mostly the copy of the first step's scene.
