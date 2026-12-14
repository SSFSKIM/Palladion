# Following numbers: what a number that follows a value costs

C3 `V6` M2 (execution file `docs/doperpowers/plans/2026-12-05-p1-c3-v6-math-text.md`, "M2 — numbers that
follow a value"): the evidence `C1` asked for once the glyph-choice member is built. A following number is one
equation whose composed source holds every glyph its range can show; each digit slot is one `Glyph` node that
names its ten items and draws the one its `Choice` selects, placed by a `Translation` over a few `Tracker`
registers (`python/palladion/tex/following.py`). The default format (|v| < 10^6, two places) is 12 glyph nodes,
11 registers and the value tracker: 24 nodes per number.

- `following_numbers.py` builds a scene of ten numbers in one of two forms through the daemon:
  - **following:** each counts from 0 to its own target over the whole scene (`ChangeDecimalToValue`, linear), so
    every frame shows new digits;
  - **constant:** the same ten numbers at their targets, held: a glyph node per character, no registers. The control.
- `measure.py` builds both and times, per frame over every frame, `pld-ir keys --steps 1`, `pld-ir keys --steps 8`
  (the snapshot producer: evaluation and the frame key, at one and eight shutter steps) and `pld-ir evaluate` (the
  evaluator alone), arms alternating within each run, each timed command under the machine's measurement lock
  (`tools/measure`), the load average beside it.

The row to compare against is the form this one replaced, ten numbers as ten glyph nodes per slot with nine hidden
(V2's tiling at 966 glyph nodes on `palladion-l4` under load 8 to 10): 2.0 ms a frame with all drawing and 2.1 to
2.4 ms with one in seven drawing; 8.9 and 6.0 to 6.5 ms at eight shutter steps.

Timed runs go on a quiet machine, on the coordinator's word, never as a side effect: no pass or fail number.
Both need a release build of the targets `palladion`, `palladiond`, `pld-ir` and `pld-measure`; the daemon runs in a
short runtime directory of its own under the system's temporary directory. `--check` builds both forms and runs
each command once, untimed and without the lock, to show the workload runs:

    tools/env python3 perf/workloads/following_numbers/measure.py <out> --check

No rows are recorded yet.
