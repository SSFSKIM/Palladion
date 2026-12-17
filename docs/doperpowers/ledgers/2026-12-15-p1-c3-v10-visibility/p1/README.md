# P1: the share of the owner's scenes each refusal class blocks, at b60c79f4b (V10 for C3, 2026-12-15 and 16)

**Every figure here is a mirror, not an SDK build.** The SDK cannot build the owner's Manim scripts, because it has no
construct or play. So each owner scene was run through the pinned release (Manim CE 0.20.1, 30 fps, raster stubbed,
on palladion-cpu), and each SDK refusal predicate of main b60c79f4b was decided on the release's state. A row is
**run** when it was decided on observed run state, and **shape** when it was decided by name or pattern.

Population: the 432 distinct core scenes [557 files] of the owner's reference set (`pick-reads.json`, run6's core),
distinct under copies.py's union of rules (i) and (ii), each component keeping its latest copy. Counts give distinct
scenes first, then files with their copies in brackets. The reference set itself is not here.

## What decides a scene at b60c79f4b (read from the source)

- A scene whose updater fails head 1's admission is **baked, not refused**, whatever the clause, except clause 2
  (`updaters.plan` → `bake.takes`). Clause 2 (a carrier with no node) refuses only where clause 1 does not fire first
  (`_read_alone`). So admission clauses 1, 3, 4, 5 and 6, and TIME_VARYING_READ in a step, are **routing** rows: they
  send the scene to the bake. What refuses is clause 2, the traced path's refusals, the bake's refusals, the
  construct-time classes (MANIM_IDIOM, TIME_VARYING_READ, BASE_EDIT_AFTER_TIMELINE), the scene list and the engine.
- Under `Scene(frame_clock="manim")`, a scene whose updaters all trace is refused (`_refuse_frame_clock`). A bake scene
  bakes under either clock.

## Results (`sum/summary.md`; per scene, `sum/scenes.json`)

- On both clocks, 0 [0] scenes build, 431 [556] are refused, and 1 [1] is a rider crash, the bare release completes
  (apchem-u5c01 S07_TempCatalyst). The rider's run raises `ValueError: zip() argument 2 is shorter than argument 1`.
  The same scene run through `../census-all/plain.py` completes with no error: same guards, config and raster stub,
  none of the rider's hooks. Its verdict under the SDK predicates is therefore unknown (see `../census-all/`). It was
  counted here as a release error until 2026-12-16. With every shape-match class switched off, 1 [1] builds.
- Updater path: bake 199 [247], clause 2 231 [307], traced 1 [2].
- Blocking is multi-causal: switching off any single class frees at most 12 [13] scenes (always_redraw).

| group switched off whole | builds with the group off | refused by the group alone, all else off |
|---|---|---|
| MANIM_IDIOM, every family | 24 [33] | 379 [490] |
| the updater path (clause 2, bake, traced) | 30 [35] | 402 [516] |
| TIME_VARYING_READ in construct | 0 [0] | 160 [215] |
| BASE_EDIT_AFTER_TIMELINE | 0 [0] | 48 [64] |
| scene list | 0 [0] | 12 [15] |
| PROPERTY_CONFLICT | 0 [0] | 7 [10] |

These are default-clock figures; on the Manim clock the first two rows read 23 [31] and 404 [520]. The per-class table,
with fires, first in build order and alone for both clocks, is in `sum/summary.md`. `class_map.json` maps each of P2's
1093 classes (`classes.json` at b60c79f4b) to its family and its status (run, shape, routing, not mirrored, or not a
scene refusal), with the reason.

## Approximations against the SDK's real predicates

- **Admission:** held4's mirror at 1716b4b70 (`held4_summary.py`'s `judge`, unchanged). Clause 2 is read as a nodeless
  carrier by ancestry only. held3's off-the-scene reading is dropped, because `_tops` includes every handle the
  timeline names. The new pieces at b60c79f4b are not mirrored separately: `_refuse_unviewed`, `_refuse_passed_tests`,
  `_refuse_partly_together` and `_refuse_seeded`, all of them routing. Update order is taken as attach order.
- **Hold and live copy:** Manim's own suspension within the updater's window, and Manim's copy calls. V3's
  `suspenders` is assumed equal to Manim's.
- **Two writers and PROPERTY_CONFLICT:** compared by aspect (points, fill, stroke, width, members), not by SDK
  property. A move and a turn both write points. A leaf's writes are sampled at progress 0.25, 0.5 and 1. The window
  runs from attachment to removal, by play.
- **BAKE_ANIMATED_READ:** by object, not by property, over held4's getters and `.points`. The bake's own working values
  are not exempted.
- **BAKE_LIVE_OBJECT_WRITE:** the play's leaf families are taken as animated over the whole play.
- **BAKE_MAKES_MOBJECT:** the author's own constructor, copy, add or remove calls only, by caller frame. Calls from the
  owner's check harness (scene_checks.py) are excluded, as they are for idioms and TIME_VARYING_READ.
- **OwnerRefused:** plays only, not Add or Remove items, with no version compare. ModelStopped is a shape match: a
  replace, together with an exact Group added between plays or a matching-transform play.
- **MANIM_IDIOM:** the compat table's 146 raise rows. They are counted by the author's own call where a hook sees it
  (run), else by a name in the scene class's source (shape). play, wait, construct, setup, render and tear_down are the
  translation's frame and are not counted. Module-level calls are not seen.
- **TIME_VARYING_READ:**
  - **run:** a ValueTracker's value used as a number by the author's code, carried through arithmetic by a float
    subclass, with the tracker animated by some play. That subclass can change the release in rare paths, such as
    `.item()`.
  - **shape:** in a step, concrete-use opcodes together with a read of an animated object.
- **BASE_EDIT_AFTER_TIMELINE:** the release's literal spelling, compared between the end of one play and the start of
  the next for objects a play (or an add after the first play) named, excluding updater writes in the gap. An edit right
  after an add between the same plays is missed, and a constructor that edits its argument counts as a false positive.
  The SDK's message names `.animate(run_time=0)` as the remedy.
- **Build order:** construct, then scene list, then updaters, then engine. Within the bake, order is by frame, with ties
  broken as `_Loop._calls` orders them.

## Not mirrored (reasons in `class_map.json`)

- **Not scene refusals:** argument-or-internal and infrastructure classes (582 of P2's classes).
- **Lowerings not implemented** (210, grouped by module): whether a scene reaches one depends on the SDK's lowering of
  its own spelling.
- **Engine codes other than PROPERTY_CONFLICT:** package and frame checks.
- **waits-for-v3 seams other than beside.**
- **Bake:**
  - `_first_write`'s late first write;
  - `_cuts`;
  - `_refuse_unkeyed`;
  - `_refuse_sdk_writes`;
  - `_instant_between`;
  - `_play` (the two runs disagreeing);
  - BAKE_FIRST_SAMPLE_CONFLICT;
  - the callform refusals (box, camera, tips, paint kinds, points after an owner moved).
- **Do-only sites:** no Manim counterpart.
- **RUNTIME_INPUT_READ:** a Manim scene has no runtime inputs.
- **BAKE_NEEDS_RUNNER:** the runner's refusal, not the scene's.
- **SDK model state:**
  - `_refuse_followed`, `_refuse_pending`, `_refuse_unordered`, `_refuse_unplaced_hold`, `_plan_segment` and
    `_refuse_stopped`;
  - the Manim-clock producer's refusals;
  - the step lowering refusals;
  - owners' `_unfollowed` and `_unordered`;
  - SceneRemove's Unmodelled.
- **ManimRaises:** the release itself errors.

## Runs (palladion-cpu, `~/c1/c3-v10-p1/`, jobs at nice 10, started under a one-minute load of 48 with 40 GB free)

| run | started (UTC) | load at start | free | ended (UTC) | exit |
|---|---|---|---|---|---|
| smoke 1 | 2026-12-15 15:17:27 | 17.24 | 140G | 15:17:47 | 0 |
| smoke 2 | 2026-12-15 15:23:17 | 45.96 | 133G | 15:23:37 | 0 |
| smoke 3 | 2026-12-15 15:36:55 | 43.77 | 68G | 15:37:35 | 0 |
| full, 8 wide | 2026-12-15 15:46:41 | 12.99 | 66G | 16:19:04 | 0 |

- **Smokes:** each ran the same 3 units, 3 wide. Smoke 1 found Manim's same-object calls taken for the author's.
  Smoke 2 found the check harness taken for scene code. Both are fixed in `mkadmit.py`. Smokes 2 and 3 waited in the
  start script for a load under 48.
- **Full run:** 184 of 184 units, exit 0 on every unit, 557 admit lines, no rider errors, longest unit 706 s. The full
  run started 8 wide beside P2's census. The start and done markers are `admit.jsonl.start` and `admit.jsonl.done`, and
  `admit.jsonl.log` holds one line per unit.
- **Loads during the run** were not logged. The driver checks LOADMAX before each unit, but its waits are not recorded.
- **Summaries:** `admit_summary.py` and `class_map.py` ran on the host on 2026-12-16, at loads under 48 and nice 10.

## Files

- **`mkadmit.py`** builds `admit.py`, the rider, from `held4.py` (V10's, sha256 b1f7a181…) by asserted exact
  replacements; regenerating gives `admit.py` byte for byte (fb1ab830…).
- **Driver and scripts:**
  - `drive-admit.py`: drive-reads.py with mode `admit` added;
  - `start-admit.sh` and `stop-admit.sh`: start under the load gate, and stop by pid only;
  - `admit_summary.py`, `class_map.py`, `threed.py` and `held4_summary.py` (whose `judge` the summary takes by AST);
  - `idiom_rows.py` reads `compat/table.py` at b60c79f4b by AST; `idiom_raise_rows.json` holds its raise rows.
- **`threed-count.out`:** a shape match on the same population, ThreeDScene, ThreeDAxes, Surface,
  set_camera_orientation and move_camera; the union is 1 [2] (ap2-u10c03 S07_Landscape).
- **Not committed** (raw records over 1 MB, by sha256):
  - `admit.jsonl`: 1,137,211,842 bytes, 004bf2dc08d1ed4d8aab90cf43c0f77cf662754eef1a69df211514cc0f63bd3c;
  - `smoke.jsonl`: b571ccd654bdd1d3…;
  - `smoke2.jsonl`: 12bcaa95086641ad…;
  - `smoke3.jsonl`: 1abfa2473f0d704b….
- **Inputs not committed:** `copies.json` (c0d7704d31e7fda9…), `pick-reads.json`, run6's core list, and P2's
  `classes.json`.

Rerun the summary with
`python3 admit_summary.py admit.jsonl run6-core.jsonl copies.json classes.json sum`, then
`python3 class_map.py classes.json class_map.json`.
