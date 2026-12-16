# (a2) play reads: the census mirror of the proved list (C3 V3, 2026-12-17)

**A mirror over CE 0.20.1, not SDK builds.** `playreads.py` runs each scene of the
(a2) census builds (`pick-a2-builds.json`: 792 scenes in 263 files) in the census's pinned
CE 0.20.1 environment on palladion-cpu. It applies both rules for a plain read after a play
to the release's own objects, and compares what each rule would answer with CE's value at
that read:

- the **new rule**: the proved list in `python/palladion/timeline/script_state.py`
  (`_leaves`, `_decide`, `_settle`), mirrored as `new_leaves`, `new_decide` and
  `_settle_new`;
- the **old rule**: a play's end replayed on shadows, `old_leaves` and `_replay_old`.

A scene is *newly refused* where the new rule refuses a read the old rule answers. Its
first such read is *wrong* (the old answer differs from CE's by more than the tolerance,
so the refusal was owed) or *right* (the old answer matches CE: AD14 asks that each such
case be proved or ruled on). Reads the renderer makes after `construct` are not counted
(`closed`). `.animate`'s eager target build at the line is not counted (`_quiet`).

The SDK's coverage test for two `.animate` chains on one subject is modelled here, not
called: CE has no compiler and no per-property writers. The SDK's test is
`cowrites.composed` over `_differs`, the predicate PLAY_COWRITE_COMPOSED uses. The model,
`_chain_keys` and `_composed_model`, maps each paint setter to the keys it writes, and
every other call to the points.

## Files

- `start-playreads.sh`: the run. It takes C3's queue lock, starts below a one-minute load
  of 48 at nice 10, and runs four steps. (1) The planted scenes (`playreads.py ... planted`),
  stopping on any misclassified. (2) The proved list's CE record
  (`timeline/tests/play_ends_manim.py`). (3) The driver at width 4. (4) `summarize.py`.
- `drive-playreads.py`: the census driver (V10's) with the `playreads` mode.
- `playreads.py`, `summarize.py`: the mirror and its summary.
- `planted.jsonl`, `playreads.jsonl`, `run.log`, `summary.txt`: the final run.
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
3. **Run 3 (final)**, 21:54:23–22:03:32Z, SDK rule at 91cb45a5c. The mirror is this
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
