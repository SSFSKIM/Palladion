# Architectural read 4: the all-external form (unsound as written)

Reviewer `a29ea119a191c5c8b` (doperpowers:adversarial-reviewer), 2026-12-12, of the bake-session page's fourth version
(frozen copy, 243 lines; sections 1, 2 and 4). Links are from the repository root. Static review only: no builds, no
interpreter, no golden decoding, no new release runs. The per-call and value-event producer, the stage changes and the
live rule are not implemented, so the scene variants below are deductions, not observed failures.

## Verdict

**Unsound as written.** Keep all scheduled updaters external, but require every read, including an animation's, to
have a demonstrably available version or a named refusal before fixing the wire. All seven areas of the brief were
examined. No separate issue with direct Python-to-Python order, copy reset across fresh processes, normal
between-sample mixing, or publishing a traced package before a failed probe; the per-key comparison is useful for
bounds, not proof of call coverage.

## Findings

1. **[Critical] The ending seed reads the sample it is supposed to compute** (sections 2, 4.1–4.2). In
   `/docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-m1-runs/follower_boundary.out` (5–13) the counter must enter the
   ending callout with 1, leave with 3 and enter the starting callout with 3. S1 of the counter at the cut is **3**, not
   1, and is not written yet. The held clip demands End, which calls `step_value(N)` and trips `BUILD_INTERNAL`
   (`/cpp/eval/src/captures.cpp`, 925; `/cpp/eval/src/scene.cpp`, 1473–1488). At a marked start, unwritten sample 0
   instead falls back to `start_of`; using `take` for this seed leaves the pre-call value cached in the shown scene,
   which becomes `prev` on the next frame (`/cpp/eval/src/step_bake.cpp`, 238–248, 273). S2 is a memo walk, not a
   fourth arbitrary-query scene. *Mechanism required:* distinguish pre-call absolute inputs from published samples and
   caches. Carry the prior absolute sample where uninterrupted, apply actual intervening value events, seed starts from
   the selected predecessor or base, and expose the committed ending value before taking dependent captures. Never
   prime a shown-state scene with unpublished seeds.
2. **[Critical] A newly attached key has no ending sample to carry the first call** (sections 1.5, 2, 4.1, 4.4–4.5).
   Golden case 23, `attach set_x where the ending play shifts x: dt` (`/tests/parity/test_updater_calls_golden.py` on
   c3/v10-updater-calls, 733–736): D ends the animation at 1; the wait-entry call produces 1 + 1/64 and the first-frame
   call 1 + 2/64. D has no ending external piece; the animation owns the preceding span. The ending reply cannot return
   D, and the starting request reseeds it from 1, losing a call even if every scheduled call ran. A
   `call_updater=True` before an animation capturing D also needs that first write **in the package** before S2, not
   just in Python. Cases 43–44 start with wait-entry and first-frame calls at 0, where no positive span can end. A
   single spanning heartbeat has one j at an interior cut, not two, and no bounds marking cuts with no other writer. A
   `Do` before first attachment can even lie outside its span. *Mechanism required:* encode session demand for each
   side including clipless sides and body events, compare that coverage, and carry a left-only working result into the
   next call without reseeding over it. Lower an escaping left write to an instant or equivalent carrier, or
   explicitly refuse that escape. The single-instant-only refusal does not cover D.
3. **[Critical] An expression between external writers still reads stale state** (sections 1.1–1.4, 2, 4). Insert B
   between counter A and follower C in golden case 34: B is `B.always.next_to(A, UP)`
   (`/python/palladion/mobject/animate.py`, 1723–1741); C accumulates B.x. At frame 1 A goes from −1 to 0. Inferred
   from the golden's list order, Manim places B at x = 0 before C. Traced A below C can supply that value;
   all-external C asks the stage about B, whose only moving dependency is A at E. The unchanged equal-order rule gives
   −1, or an explicit S3 request hits unwritten A. No mixed-state refusal applies. B's final rendered value can be
   right while C is wrong. *Mechanism or refusal:* track transitive dependence on in-call writes, including
   expressions, boxes and exports; evaluate from updated leaves at the correct call position or refuse. One immutable
   stage answer cannot do this, even when the reach contains just one clip.
4. **[Critical] An outright writer can hide an animation from an earlier reader** (sections 1.18, 2, 4.2–4.3). Move the
   probe in `/docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/split_rule_same.py` (B1) **before** the
   carrier and have it position another dot. At t = .4 it must read the interpolated y ≈ .154 before the carrier's
   outright `move_to` resets y to 0 (inferred; B1 and B4 record both sides in `split_rule_same.out`, 54). The ordinary
   seed is yesterday's y = 0, and the one absolute output is also y = 0. The reader is not an incremental writer. Even
   unmodified B1 skips dt = 0, leaving (.2, 1), not the prior (.4, 0), at finish. *Mechanism or refusal:* retain the
   animation's otherwise overwritten result as an input at its actual event, invalidate earlier working values there,
   and account for skipped writes. Refuse an observed read or pass-through needing an unavailable version. The same
   distinction matters when a copy writes the captured original and its item's interpolation subsequently overwrites
   it.
5. **[Critical] Non-updater reads can be wrong away from any cut** (sections 2, 4.6). Run
   `MoveAlongPath(dot, horizontal_line)` for at least four frames; a scene updater shifts the line up one unit only on
   positive dt. No left-side call changes it. By the lifecycle page's 3.1 (line 58) the dot takes y = 0, 0, 1, … before
   the scene updater (inferred). Movement's plan (`/python/palladion/animation/movement.py`, 108) selects captured or
   live before updater planning; `may_change_during` (`/python/palladion/timeline/compile.py`, 1385) sees neither a
   second animation nor a followed transform, so the path stays captured at 0. Merely making it live would give
   0, 1, 2, … at playback. *Mechanism or refusal:* check every animation read against the producer's place, including
   ordinary interpolations and interior hand-offs; lower a delayed value or refuse. For the ending check use the
   actual transitive live End dependencies, not just clip names or captured reads.
6. **[Important] One animation alone can have a fifth read value** (sections 2, 4.1). Give D at x = 0 a callback
   recording `D.get_x()` in shared Python state, `FadeOut(D, shift=RIGHT)`, and let a remaining object's updater
   display the recorded value. Golden `boundary counts: static after a play that leaves no time-based updater` pins the
   original's finish call and removal; the lifecycle page (line 59) puts resume between interpolate(1) and clean-up.
   That call sees 1 (inferred). `/python/palladion/animation/fading.py` (98–100) and `compile.py` (1175–1187) fold the
   restore into p = 1, so S1, S2 and S3 all give 0 and k − 1 is short of 1. *Named refusal suffices:* require existence
   of the requested version even for one clip; otherwise lower finish separately from clean-up. A per-clip choice
   among four states alone cannot fix this.
7. **[Important] The query identity forbids a necessary second state** (sections 1.6, 3, 4.1). In
   `play(A.animate.shift(UP), B.animate.shift(RIGHT))`, let A's copy updater and an unrelated scene updater first
   branch into reading B.x at the same positive-dt frame. By the lifecycle page (line 58) the former needs k − 1, the
   latter k. These are two single-state reads, not a mixed read. If both are declared it works; when first queried, the
   second is forbidden by the interface ledger's Y8 row (`/docs/doperpowers/plans/phase1-interface-ledger.md`, 54), or
   caching by property silently reuses yesterday's answer. *Mechanism required:* answer once with all available states
   for the logical read, or amend Y8's duplication key to include state; cache, validate and replay by full read
   identity and state.
8. **[Important] A compile-time Do comparison misses a reset to the initial value** (sections 1.1, 6). Use the
   traceable `state['x'] += 4*dt` fixture (`/python/palladion/animation/tests/test_updater_emit.py` on c3/v5-schedule,
   1104–1118) and `Do(reset_to_zero)` between waits. The test asserts that tracing leaves the dictionary at 0.
   Comparing 0 → 0 at compile misses the reset of a positive accumulator at the real boundary. A `Do` that sets it from
   an animated handle additionally needs stage reads before the decision to start the stage. The result is a missed
   bake or a spurious no-effect refusal. *Mechanism required:* conservatively restart bake-all on `Do` itself and
   decide its effect and refusals in scheduled execution; do not run it speculatively on unstepped state.
9. **[Important] Composed seeds double-apply additive layers** (sections 2, 4.2). An earlier additive translation
   holds +10, absolute x = 1, and a later external step increments x by 1. No simultaneous animation writer is needed.
   Feeding composed 11 stores 12, and `scene.cpp` (1446–1460) adds 10 again, showing 22 instead of 12. This is the
   native absolute-layer contract (`/cpp/ir/schema/package.fbs`, 761), not a Manim inference. *Mechanism:* keep
   absolute recurrence and pass-through state separate from composed reads, as the lifecycle page's 3.5 requires;
   alternatively refuse affected seeds.
