# The pinned release's own cost per updater call (V10 for C3, 2026-12-14): the Manim bar for the bake

These are the release-side figures behind the bake's Manim bar of about 30–80 µs per call, which M1 §8 and the speed
page cite. Manim CE 0.20.1 ran on palladion-cpu from 10:36:30Z to 10:41:07Z, at no repository head. It was not a
host-alone window: the one-minute load at each run's start had a median of 41.6 (range 38.8–45.0), from other work.
Each run waited for load < 48 and 40 GB free, at nice 10 with one numeric thread.

The scenes are the updater_bake workload's class (a) scenes from c3/v5-updater-bake, translated to Manim: the same
mobjects, positions, updaters, fps and timeline. Each scene ran 5 times in each mode, each run a fresh process.
Drawing is stubbed: CairoRenderer.update_frame and add_frame are no-ops, and config.dry_run is set.
- `fn` mode wraps every updater through Mobject.add_updater, keeping its parameter names, in a perf_counter_ns pair.
  This gives (1), the updater's own time per call.
- `pass` mode times Scene.update_mobjects, the per-frame update pass, with no wrapper. Its total, divided by the calls
  that `fn` mode counts inside the pass, gives (2).

Medians of 5, in µs per call:

| scene | calls | (1) the updater | (2) the pass, per call |
|---|---|---|---|
| spin_10s_60 | 602 | 47.7 | 55.0 |
| spin_60s_60 | 3,602 | 46.5 | 55.3 |
| spin20_10s_60 | 12,040 | 40.0 | 43.9 |
| compile_heavy | 152 | 46.8 | 78.8 |
| form_rotate_about | 92 | 32.2 | 39.0 |
| form_scale_breathe | 92 | 29.4 | 30.4 |
| form_spin_under_play | 95 | 50.8 | 59.5 |
| form_no_dt_shift_unfrozen | 92 | 4.5 | 10.9 |

`form_no_dt_shift`, as written, makes no calls at all. Manim freezes a wait in which no mobject has a dt updater, so
it runs no update pass and renders no frames. The `_unfrozen` variant, `wait(..., frozen_frame=False)`, prices it.

- `percall.py` (ad77264e1f63e75d): the scenes and both modes. `python percall.py <scene> fn|pass <out.jsonl>`.
- `run.sh` (ef224066b9187688): 5 rounds of every scene in both modes, each start behind the load and disk check.
- `summary.py` (f10e8b7b888c21b4): `python3 summary.py percall.jsonl percall.loads > summary.out`.
- `percall.jsonl` (a3badb9192000c6f): 90 runs, with no stderr.
- `percall.loads` (a09cd47cebd42861): each run's start load.
- `percall.start` (ed4c87960ffe199e) and `percall.done` (a21400a3a728a3c3): the start and end lines.
- `summary.out` (45b22f60c49eed63): the table above.
