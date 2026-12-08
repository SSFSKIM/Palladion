# Static paths: what a frame costs before it is drawn

- `static_paths.py` was written by `C3`'s child `V1` for its `K1.e` profile and is kept
  unchanged: 10^4 static closed paths of 8 cubics in 100 groups, one 10 s beat, nothing
  animated (a stand-in for W-illus).
- `measure.py` (`K1.f`) times `pld-ir keys` per frame on that scene, on
  `cpp/ir/tests/py/bench_builder.py`'s W-math-sized scene, and on that scene with one
  `Transform` (`w_math_morph`), at 1 and 8 shutter steps, for one or more builds of `pld-ir`
  side by side, under the measurement lock and with the load average beside the rows.
  `--scene` picks the scenes; without it, the first two. `w_math_morph` is opt-in, because a
  build before the morph evaluator refuses it. `--profile` adds the split by category from
  `perf/tools/profile/` (Linux).

From a checkout root inside `tools/env`, with a release build:

    python3 perf/workloads/static_paths/measure.py --scene static_paths_1e4 --scene w_math \
        --pld-ir before=<old pld-ir> --pld-ir after=build/release/cpp/ir/pld-ir --profile

For the morph rows, with two builds that both evaluate morphs:

    python3 perf/workloads/static_paths/measure.py --scene w_math --scene w_math_morph \
        --pld-ir before=<old pld-ir> --pld-ir after=build/release/cpp/ir/pld-ir

## Rows: `K1.e`, the static path

**Morphs.** A package with a morph takes the static path. Over a morph's span the morph's
node runs its `MorphProgress`, its five style steps and its points again at each later shutter
step, with whatever reads them; outside the span it holds like any other node, and every other
node keeps the static path throughout. The rows are under "One `Transform`" below.

**Limit: a live read of a tracked property in a base value re-runs on every frame.** Whether a
step can vary is decided by binding time. A node whose base value reads a tracked property live,
a morph's style or box included, is therefore time-varying on every frame, not only during the
span in which that property changes. The same read inside a clip re-runs only while that clip
runs (the clips on the reader's own track decide); a captured read in a `ProgressClip` holds.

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

## Rows: one `Transform`, the morph on the static path

`measure.py --scene w_math --scene w_math_morph`: W-math, and W-math with one `Transform` (a
glyph morphs into a square over the first beat, frames 0 to 60 of the 120 timed). On
`palladion-l4`, release, under the measurement lock, on 28 CPUs. "After" is `215668a`, where a
morph takes the static path. "Before" is the same tree with `K1.e`'s off switch put back for a
package holding a morph (a local build, not committed). W-math holds no morph, so its two
builds run the same code, and their difference is the noise.

| Run, load | Scene | Steps | Before, ms/frame | After, ms/frame |
|---|---|---|---|---|
| 1 (5 runs), 6.7 → 14.4 | W-math | 1 | 2.67 | 2.31 |
| | W-math | 8 | 16.04 | 14.98 |
| | W-math + `Transform` | 1 | 1.95 | 1.90 |
| | W-math + `Transform` | 8 | 20.40 | 15.70 |
| 2 (7 runs), 19.8 → 9.2 | W-math | 1 | 1.86 | 1.82 |
| | W-math | 8 | 13.71 | 14.09 |
| | W-math + `Transform` | 1 | 1.86 | 1.86 |
| | W-math + `Transform` | 8 | 18.57 | 14.25 |

At 8 steps, one morph used to cost the whole package 4.3 to 4.7 ms per frame (23% in run 2).
It now costs about what W-math without it does. Half the timed frames lie inside the morph's
span. At 1 step nothing changes.

