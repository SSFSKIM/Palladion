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
