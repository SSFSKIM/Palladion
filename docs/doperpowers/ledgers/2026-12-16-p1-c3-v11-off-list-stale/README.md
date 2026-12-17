# An object off Manim's scene list keeps its last-updated state (C3 V11, 2026-12-16)

**Question.** Manim CE runs an object's updaters only while the object is on the scene list. Is an always_redraw object whose inputs change while it is off the list drawn stale by the play that brings it on? Does Palladion draw the same?

**Answer.** CE draws the stale state through the whole play and jumps to the updater's state a frame after the play ends. That holds both for an object never added since it was built and for one removed and brought back. Palladion draws the updater's current state throughout. At 1080p the plot rows below differ by 101.25 px, with no refusal, so the difference is silent.

This is the boundary-execution design's rows OFF-LIST-STALE/never-added and OFF-LIST-STALE/removed (its §5.5). Its §2.2 states the rule: no scene-pass updater runs off the list, and nothing is refreshed implicitly on re-add.

## Rows

| row | CE 0.20.1 mid play | CE at the play's last frame | CE a frame after | ours (mid play, last frame, a frame after) |
|---|---|---|---|---|
| plot `a·x²/4`, never added; `a` 1 → 2 off screen; `Create` | a = 1 | a = 1 | a = 2 | a = 2 (0.56 px from a = 2, 101.25 px from a = 1) |
| the same with `FadeIn` | a = 1 | a = 1 | a = 2 | a = 2 (0.56 px, 101.25 px) |
| plot on screen, `FadeOut`; `a` 1 → 2; `FadeIn` | a = 1 | a = 1 | a = 2 | a = 2 (0.56 px, 101.25 px) |
| `GrowArrow` of an always_redraw arrow built at y 1.5, its tracker 1.5 → 0.35 off screen (an owner scene's shape, ap2-u10c04 scenes.py:345-351) | top at 1.42 (built) | 1.42 | 0.27 (the tracker's) | not run |

For the CE plot rows, "a" is the coefficient the plot's points draw: the median of 4y/x² in axes coordinates. For ours, the figures are the one-sided Hausdorff distance, at 1080p, from the plot's stroke in a pld-ir snapshot to each curve. The 0.56 px is the plot's own sampling against the exact curve.

## Control: an updater that writes its own argument is drawn fresh

The class is narrower than "an object with updaters, off the list". In S13_TwoKindsOfForce's shape (ap1-u2c05-friction-springs, patch/2026-11-03-t195/scenes.py:2820-2835), Dots are made at the origin, each given `add_updater(lambda m: m.move_to(ax.c2p(...)))`, never added, then brought on by `FadeIn(scale=0.4)`. CE draws them fresh: at their updaters' places mid-play, at the play's last frame and after. The state as made, the origin, is never drawn (`ce_s13_rows.py`, `ce_s13_rows.out`).

Why, in the pinned release's source (manim 0.20.1):
- `Animation.begin` suspends only `self.mobject`. Its comment calls updating the play's other mobjects "okay and desirable" (`animation/animation.py:205-214`).
- Each frame `Animation.update_mobjects` updates every play mobject but `self.mobject` (`animation/animation.py:289-311`). For a Transform, FadeIn's base, those are `starting_mobject`, `target_mobject` and `target_copy` (`animation/transform.py:223-229`). `Mobject.copy` keeps the updaters (`mobject/mobject.py:884`).
- An updater that writes its argument (`m.move_to(...)`) therefore refreshes each copy, and the drawn object, interpolated between refreshed copies, is fresh.
- `always_redraw`'s updater writes the captured name: `mob.add_updater(lambda _: mob.become(func()))` (`animation/updaters/mobject_update_utils.py:104-105`). Its copies stay as made, so the play draws the stale state. That is the class this ledger records.

So the class is an object whose updater writes a captured name, not its argument, off the list while its inputs change, then brought on by a play. An updater that writes its argument is drawn fresh, and refusing it would refuse a scene that draws as CE does.

The S13 row was run in CE 0.20.1 on palladion-cpu, 2026-12-17 at a load of 5, nice 10, one process. Its second dot stands in for the scene's spring constant with 150; neither dot's place depends on it at the tracker's 0.

## Runs

- `ce_offscreen_rows.py` (`ce_offscreen_rows.out`): the pinned release (Manim CE 0.20.1, dry run, 30 fps) on palladion-cpu, 2026-12-16 23:05Z, at a load of 1.2, nice 10, one process. It samples each frame with a scene updater, which runs after the mobjects' own updates.
- `ours_offscreen.py` (`ours_offscreen.out`), with `snapdraw.py`: the same three plot scenes through the SDK with `frame_clock="manim"`, built by `pld-ir` from native tree ae7a3f27 and read by `pld-ir snapshot`, on palladion-eng2, 2026-12-16 23:06Z, nice 10. Run as `python3 -I ours_offscreen.py <pld-ir> <work dir>` from a checkout's root.

## Frequency

A static floor over the owner's scripts finds 49 plays in 27 files that bring on an always_redraw object whose tracker changed while it was off the list. A hand refresh (`g.update()`) before the play is counted as fresh. One owner scene does exactly that, with the comment "redraw was built at y = 0 (empty); refresh before animating it" (ap1-u3c02 scenes.py:171). The static floor reads the whole owner set. The probe runs only the census's 793 exact-pass scenes [1,032 files], and over those the measured count is **0 scenes [0 files]**, from V10's stale-at-play probe as corrected. Its first pass counted 1 scene [3 files], S13_TwoKindsOfForce. That pass compared an object's state at the play's entry with its updaters run once, which misses an argument writer refreshed through the play's copies. The corrected probe works in a fork:
- the writer kind is decided by which object changes when the updater runs on a deep copy;
- fresh is the object itself after `resume_updating` at dt 0 (a deep copy would hide always_redraw's captured write);
- the verdict reads what CE draws at the play's last frame.

S13's two Dots, in all 3 files, are argument writers, drawn 0 px from fresh. The other 4 probed subjects are drawn at most 7.5e-15 px from fresh. The corrected probe's own dry run separates the two kinds: an argument writer is not stale, and a captured-name writer (an always_redraw arrow) is stale at 155 px. So the class this ledger records is real (CE draws it stale and Palladion fresh), and no scene in the census meets it. V10's record of the probe, with the first and the corrected predicate side by side, is the census's stale item, under `docs/doperpowers/ledgers/2026-12-15-p1-c3-v10-visibility/census-all/`. It was re-checked over the 6 files behind the 5 probed plays, 2026-12-17 01:32-01:33Z, at main 872d3d50a.
