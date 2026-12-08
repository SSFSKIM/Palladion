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

On `palladion-l4`, release, `measure.py` under the measurement lock. "Before" is
`c8a0e13` (the evaluator before `K1.e`), "after" is `19a331d` (the static path with
its review's fixes; `perf/` as of `59a87cb`). Load is the 1-minute average at the
start and end of each run, on 28 CPUs.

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

At one step the static path reuses nothing (it reuses a value only within a frame).
On 10⁴ paths "after" at one step came out 0 to 7% slower in each of four runs, a
cause not found: at one step it runs no comparison and copies no scene.

Where a frame's time goes, run 4: the shares of the frame loop alone (the samples
under the package's load and the evaluator's creation left out), times the row's
ms per frame, by `perf/tools/profile/report.py`'s categories. Samples are classified
with their inlined frames, and what `Realizer::overlay` packs, encodes or compares to
decide whether the steps collapse is its own category, apart from the frame's
serialization and its key.

| Scene, steps, build | Evaluation (first step; before: every step) | Inheritance (later steps) | Overlay step comparison | Realize (draws, freeing) | Serialization (`Pack`) | Keys | Check | `snapshot()` and other |
|---|---|---|---|---|---|---|---|---|
| 10⁴ static paths, 8, before | 37.6 | — | 45.1 | 30.4 | 24.0 | 2.7 | 0.3 | 8.6 |
| 10⁴ static paths, 8, after | 5.8 | 0 (every frame holds) | 0.4 | 5.6 | 2.9 | 3.0 | 0.6 | 0.2 |
| W-math, 8, before | 7.7 | — | 2.7 | 3.6 | 4.6 | 3.3 | 0.2 | 1.2 |
| W-math, 8, after | 1.1 | 1.9 | 0.0 | 4.8 | 2.5 | 3.2 | 0.2 | 0.1 |
| 10⁴ static paths, 1, after | 5.0 | — | 0.1 | 5.5 | 2.9 | 3.8 | 0.2 | 0.1 |

The whole process, load included, puts 10.8% of its samples in the load on 10⁴
paths at 8 steps after (40 frames), 1.4% before, and 3.2% and 1.9% on W-math; the
per-frame times above subtract a one-frame run instead. On W-math every frame moves
(a tween per group), so its eight overlay steps are all realized, packed and hashed;
inheritance is mostly the copy of the first step's scene.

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
