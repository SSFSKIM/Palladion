# (a2) play reads: the census mirror of the proved list (C3 V3, 2026-12-17)

**A mirror over CE 0.20.1, not SDK builds.** `playreads.py` runs each scene of the
(a2) census builds (`pick-a2-builds.json`: 792 scenes in 263 files) in the census's pinned
CE 0.20.1 environment on palladion-cpu. It applies both rules for a plain read after a play
to the release's own objects, and compares what each rule would answer with CE's value at
that read:

- the **new rule**: the play form's rule in `python/palladion/timeline/script_state.py`
  (`_leaves`, `_decide`, `_settle`, and since run 4 the cut's `_several`), mirrored as
  `new_leaves`, `new_decide` and `_settle_new`;
- the **old rule**: a play's end replayed on shadows, `old_leaves` and `_replay_old`.

A scene is *newly refused* where the new rule refuses a read the old rule answers. Its
first such read is *wrong* (the old answer differs from CE's by more than the tolerance,
so the refusal was owed) or *right* (the old answer matches CE: AD14 asks that each such
case be proved or ruled on). Reads the renderer makes after `construct` are not counted
(`closed`). `.animate`'s eager target build at the line is not counted (`_quiet`).

Runs 2 and 3 modelled the SDK's test for two `.animate` chains on one subject
(`cowrites.composed`). The cut removed that test from the SDK and the model from the
mirror, because a multi-leaf play is now refused whole.

The mirror is more conservative than the SDK in one place: its `owners()` marks every
parent, VGroups included.

## Files

- `start-playreads.sh`: the run. It takes C3's queue lock, starts below a one-minute load
  of 48 at nice 10, and runs four steps. It holds that lock for the whole run, which
  kept short rows waiting about 37 minutes; a later run takes it per step. (1) The planted scenes (`playreads.py ... planted`),
  stopping on any misclassified. (2) The proved list's CE record
  (`timeline/tests/play_ends_manim.py`). (3) The driver (width 1 in run 4). (4) `summarize.py`.
- `drive-playreads.py`: the census driver (V10's) with the `playreads` mode.
- `playreads.py`, `summarize.py`: the mirror and its summary.
- `planted.jsonl`, `playreads.jsonl`, `run.log`, `summary.txt`: run 4 (the cut). In
  `playreads.jsonl` each scene's list of refused reads (up to 20) is reduced to the first
  one (`newly_first`), the list's length (`newly_count`) and the sites it was read at
  (`newly_sites`). `summary.txt` was made from the full record on the host.
- `split.py`, `author-refused.json`: run 4's newly refused scenes, split by where the
  refused reads are made.
- `run3-*`: run 3, the final run before the cut.
- `run2-playreads.jsonl`, `run2-summary.txt`: the run before the ordered co-write rows
  (7 newly refused, all right-read). It is kept because the rows were added for its cases.

## Runs

1. The first run is not reported. Its mirror counted reads after `construct`, and its
   co-write check counted shared owners. That second fault was a real SDK bug, fixed on the
   branch: two subjects write each other only where their families share a member
   (`siblings_in_one_owner`).
2. **Run 2**, 21:09–21:18Z, at 5923f0f48: 792 of 792 recorded, 0 errors, planted 5/5. Newly
   refused 7, wrong-read 0, right-read 7. C3 ruled on the four classes:
   - AddTextLetterByLetter: 2 scenes. A row was approved, but the SDK has no such class
     (its compat row is V5's, unbuilt), so the 2 scenes are census verdicts, not SDK builds.
   - Two `.animate` chains on one subject: 3 scenes. Approved as
     `two_writers`/`two_paint_writers`, kept where the build draws Manim's end.
   - A fade beginning after a move in one Succession: 1 scene. Approved as
     `succession_fade_after_move`; a lagged group stays refused.
   - calcab-u1c04 S08_UnitCircle: stays refused. Create(arc), listed after MoveAlongPath(dot,
     arc), finishes after it, so CE leaves the dot on the last frame's partial arc, which
     depends on the frame rate.
3. **Run 3**, 21:54:23–22:03:32Z, SDK rule at 91cb45a5c. The mirror is this
   directory's `playreads.py`, which was not yet committed when the run started. These
   files are byte-identical to the ones the run used (sha256 checked against the host's
   copies). A launch at 21:53:38Z stopped at its planted gate: a leftover `False` start in
   the mirror's leaf walk faulted 2 planted scenes. That was fixed before this run.
   - 792 of 792 recorded, 0 errors, 0 scenes with instrument faults, planted 9/9.
   - Newly refused 4, wrong-read 0, right-read 4; refused by both rules 8; newly answered 37.
   - The 4 newly refused: the 2 AddTextLetterByLetter scenes (residue: the row comes with the
     class), S08_UnitCircle (ruled), and ranal-u1c01 S12_Payoff. S12's play dims each Dot
     with `set_stroke(opacity=.35)` and then `set_fill(opacity=.35)`; the build draws both,
     Manim keeps the last. Its first refused read, `get_num_points` of a VGroup
     (library-internal), would be answered by a read classification that carries keys in
     `_covered`'s vocabulary (residue).
4. **Run 4 (the cut)**, 23:11:46–23:49:20Z, SDK rule as committed with this run. The rule:
   every read after a multi-leaf play is refused, except that a play whose acting leaves
   only paint leaves geometry answered. ChangeSpeed is answered only for a float-lag
   linear `.animate`. This directory's `playreads.py` and `start-playreads.sh` are
   byte-identical to the host's copies (sha256), and the CE record is identical to
   `timeline/tests/play_ends_manim.json`.
   - 792 of 792 recorded, 0 errors, planted 10/10.
   - Newly refused 697: wrong-read 12, right-read 684, unclassified 1. Refused by both
     rules 45; answered by both 50; newly answered 0.
   - The 12 wrong-read scenes: 11 are a library read of `get_points_defining_boundary`
     after a `TransformFromCopy`, which the points mark now refuses. CE and the old rule both
     gave no value there, which the mirror scores as a difference (`diff inf`), so these 11
     count as owed only loosely. The 12th is a multi-leaf FadeIn's `width` (0.55 off).
   - Split by the site of the refused reads (`split.py`):
     - **Scene-author reads: 73 scenes in 49 files**, every one right-read on main: the
       AD14 exposure. In each one, the play that left the read unknown has leaves that would
       each be answered alone (noop or edit decisions on separate subjects, e.g. eight
       Indicates, or FadeIn with Create). The reads are mostly `get_center`, `copy` and the
       edge reads. The list with files is `author-refused.json`.
     - 325 scenes are refused only at reads made by the bundled QA checker
       (`scene_checks.py`). Translations do not carry it, so it is no SDK exposure.
     - 299 scenes are refused only at reads made inside CE's library (for example
       `get_num_points` in the next animation's setup). The SDK compiles those reads away,
       except where an author's call such as `next_to` made them. The mirror does not record
       which caller made a library read, so how many of these the SDK would refuse is
       unknown.
   - 73 is a lower bound: each scene's record keeps 20 refused reads, and the checker's
     reads can crowd a scene read out. The mirror does not build on the SDK, so whether main
     builds these scenes on the exact clock is not established here.
