# The step clip: what the step stage costs

C3 `AD13`'s step stage iterates each `StepClip` once per frame at build. C1's property 3: its
cost is frames × plan (the evaluation steps a step's reads wait for), not the scene. Part (a) is
a counter test (`StepBake.CostIsFramesTimesThePlan`, `cpp/eval/tests/step_bake_test.cpp`); this
workload is part (b), the time.

- `step_clip.py` writes a scene: `clips` trackers stepped over `frames` frames, each step
  reading a tweened rate through a chain of `plan` untracked trackers, among `unrelated`
  tweened trackers nothing reads; with `--no-steps`, the same scene without the step clips.
- `measure.py` builds each arm with and without its step clips by `pld-ir build`; the stage's
  time is the difference, reported per frame per plan step, per frame, and as a share of the
  build, with the load average beside it. Arms: 1 and 16 clips × 300 and 3,000 frames × plans
  of 1 and 32; and 1 clip of 300 frames with a plan of 1 among 10^4 unrelated nodes, whose time
  per frame against the grid's shows a per-frame cost outside the evaluation steps (a scene
  allocated or copied per frame), which the counter in (a) cannot see.

Timed runs go under the machine's measurement lock (the script takes it through `tools/measure`)
and as a gate job on main's word; no pass or fail number. `--check` builds every arm once,
untimed, to show the workload runs:

    python3 perf/workloads/step_clip/measure.py --pld-ir build/release/cpp/ir/pld-ir --check

No rows are recorded yet.
