# A2 sweep closure census

Settles what the closing-edge cut (A2, review wave 1) does to the four single-chord tests that
assumed a cut piece is a lone open `{MoveTo, LineTo}` (`curve_clip_test.cpp` :1011, :1061, :1083
and `TheSweepHoldsEveryProperty`). The table and the class-4 example are in
`out/sweep-closure-census.txt`. C3 ruled on it: keep the closing piece, with no one-segment rule.
:1011 and :1061 state the closure. :1083 is unchanged once the candidate gate is in (its failure
was an invented closure on an end float32 cannot hold). The sweep checks the authored piece
with every existing check and the closing piece with its own.

**The probe.** Apply `scripts/sweep-closure-census.probe.patch` with `git apply` at head
c95b023b2. It was never committed. Inside `Sweep::run`, for each chord whose clipped output
has more than two verbs, it does four things:

- tests the uncut chord with the clip's closure predicate: float32-narrowed ends, the
  narrowed scene map, and `curve::manim_points_equal_2d`;
- picks out the authored piece by its structure and tests it the same way;
- counts the five classes;
- skips that chord's sweep checks, so that all five sizes run (otherwise the sweep's
  first fatal failure ends the test).

The patch is the second version. It adds the class-4 breakdown by matrix and the first
example's scene and world values to the first version's counts. Both versions gave the same
counts.

**Build and run**, on palladion-cpu, niced, one job:

```
cmake --build build/release --target pld_eval_scene_test   # incremental
PALLADION_SELF_CHECK=1 build/release/cpp/eval/pld_eval_scene_test \
  --gtest_filter=CurveClip.TheSweepHoldsEveryProperty
```

**Host conditions.** The two runs ended at 07:51 and 07:52 UTC on 2026-12-13 (host clock).
The one-minute load at their starts was 36.5 and 35.3 on 64 cores, with 57 and 55 GB free
on /home. No build or test of the other V7 executors' checkouts was running. The census
takes about 16 to 19 s a run.
