# Which of P1's outcome() classes can move with the frame rate (a static read, M1 for V10, C3, 2026-12-17)

The census runs CE once per scene at 30 fps (`admit.py` settle(), :1309; it reads no environment). This read of
`p1/admit.py`, `p1/admit_summary.py`, `p1/held4_summary.py`, `census-all/mkcensus.py` and `census_summary.py` at
origin/main asks which classes `outcome()` fires or routes on could differ for the same scene at 15 or 60 fps.

**No decision counts frames or compares frame numbers.** Every frame index in the admit record is either tested for
presence (`is None` / non-empty) or used as a sort key (admit_summary.py:125-136, 179-180, `min()` at :225), which
picks only `outcome()[1]`, the first class: events sharing a frame at 15 fps can split at 60.

The frame rate still moves classes and the route through three places where the rider samples on the grid:
- **[S] leaf sampling:** a play leaf's write set is what changes at its first interpolate call with progress >= 0.25,
  >= 0.5 and >= 1 (admit.py:783 `SAMPLE_AT`, 800-822). Which call that is depends on the grid; a lagged leaf (Create,
  Write) records only the members active then; a there-and-back rate or a leaf of 2 frames or fewer can show no change.
- **[C] per-call unions:** one updater call per rendered frame, plus the dt=0 calls at a play's start and end, merged
  per updater (admit.py:393-476, 322-327, 633-660, 708-711, 994-1054). In a one-frame play a timed updater gets dt=0
  calls only; AnimationGroup and Succession update a member's copies only inside its window.
- **[K] one cap:** `tvr_construct` keeps at most 20 entries (admit.py:1211); per-frame code fills one per frame.

| class | moves with fps | through |
|---|---|---|
| PROPERTY_CONFLICT | yes | [S] (two leaves' sampled write sets) |
| TIME_VARYING_READ:construct | yes | [S] (`x[-1]`), [K] |
| TIME_VARYING_READ:step, :step-shape | yes | [S] (`tvr[-1]`, `animated_read`) |
| admission:clause-1 | writes only | [C] write routes; `bound`, `parted` static |
| admission:clause-2 | author Mobject/VMobject subclasses only | [C] `kinds` |
| admission:clause-3 | verbs_step, "captured value changed", draws | [C]; mutables, unsteppable, selfref static |
| admission:clause-4 | read_written_outside_family | [C]; unclassified_attrs, typed static |
| admission:clause-5 | reads_own_write, together_stateful | [C]; holds, timed static |
| traced: _refuse_two, _check_drawn, _refuse_passed, _check_writers(beside); _refuse_return, _refuse_stranded through "stateful" | yes | [C] |
| traced:frame_clock | through the route | |
| bake:live-copy, BAKE_MAKES_MOBJECT, BAKE_EDITS_UPDATERS, BAKE_LIVE_OBJECT_WRITE, STEP_NOT_FINITE | yes | [C] |
| BAKE_ANIMATED_READ, bake:two-writers | yes | [S] and [C] |
| release-error | yes | the scene's own code |
| MANIM_IDIOM, BASE_EDIT_AFTER_TIMELINE, scene-list:OwnerRefused / ModelStopped, _refuse_call_updater (traced and bake: a play count), _refuse_blocked, schedule._placed, _refuse_transform, bake:hold | no | |

Not frame-based here: frozen-Wait detection (CE's `should_update_mobjects`, no fps input); sub-frame run times (the
rider uses each animation's own run_time, and `outcome()` never reads the validated duration); boundary calls,
hand-offs and begin/body/clean-up origins (separated by the call stack and the play index).

**The route** (`outcome()[3]`): None (no author updater) is static; otherwise it can move through the [C]/[S] routing
inputs above. A 30 fps record cannot show a class that would fire only at another rate: the sampled leaf writes and the
near-misses of the unions are not stored.
