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
- `start-playreads5.sh`, `score.py`, `run5-*`: run 5, the cut and option 1 scored in one run.
  `run5-playreads.jsonl` keeps, per form, the first refused read, the counts by site, and
  the first judged read; for option 1, the count of its answers judged and any judged wrong.
  `run5-summary.txt` and `run5-exposure.json` were made from the full record on the host.
- `start-playreads6.sh`, `pick-opt1-refused.json`, `run6-*`: run 6, option 1 with
  TransformFromCopy beside others, over the scenes run 5's option 1 refused a read in. The
  record is slimmed as run 5's. `score.py` reads the forms from the record.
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
5. **Run 5 (option 1 beside the cut)**, 00:08:14–00:50:13Z on 2026-12-17, SDK rule at
   9c8e0be35 (C3's option 1, ruled 2026-12-17). The mirror scores both forms in one run.
   - The cut (`cut`) is as in run 4.
   - Option 1 (`opt1`) answers a play of several animations leaf by leaf where they stand
     apart (`script_state._apart`): each is on `_beside` at a proved end, no edit reads
     another object, and no two touch a shared object.
   - Option 1's answers are mirrored on shadows of their own. These are made when an edit
     first reaches an object, and members keep their state, as the SDK's memo does. Every
     read option 1 answers where the cut refuses is judged against CE.
   - Each read carries its site (`playreads.py`'s docstring). The exposure counts the
     scene's own lines (`author`) and reads under a call a scene line made to an object
     (`author-call`, e.g. `next_to`, `SurroundingRectangle(x)`). It excludes the checker,
     animation constructors and scene methods (`compiled`), and reads with no scene frame.
   - The lock and hold are checked per step, and the driver takes the lock per unit.
   - This directory's `playreads.py`, `drive-playreads.py`, `score.py` and
     `start-playreads5.sh` are byte-identical to the host's copies. The CE record is
     identical to `timeline/tests/play_ends_manim.json` (90 rows).
   - Totals: 792 of 792 recorded, 0 errors, planted 13/13. The planted scenes include the
     S12 shape (`PlantedOwnerAfter`), whose option-1 answers were each judged right.
   - **cut**: newly refused 697 (wrong-read 12, right-read 685, unclassified 0), the same as
     run 4. Exposure: 318 scenes in 173 files (owed 31, right 287).
   - **opt1**: newly refused 180 (wrong-read 20, right-read 160). Exposure: **59 scenes in 45
     files**. 34 are owed (a judged scene read is wrong on main), and **25 are right**: the
     AD14 exposure.
   - **Option 1's answers where the cut refuses**: 13,712 reads judged in 732 scenes, **0
     wrong**.
   - The cut's 12 wrong-read scenes:
     - 11 (TransformFromCopy library reads) stay refused under option 1.
     - ap chem u4c04 S12_Payoff is answered, and its 24 judged answers are right: main-wrong,
       now right. The old rule's member shadows went stale when an owner made after them was
       edited. The new rule's do not; the SDK test
       `test_apchem_s12s_owner_edit_after_two_apart_fades_answers_the_releases_ends` and the
       CE row `apart_owner_edit_after` pin it.
   - Run 4's 1 unclassified scene is classified: CE and the old rule raise the same exception
     (`get_end` of a Text with no points), so it reads right.
   - The 25 right scenes, by class:
     - TransformFromCopy beside others, its source and target touched by no other leaf: 13.
     - ReplacementTransform beside others: 4. FadeTransform beside others: 1.
     - `.animate` with a mobject operand in a play of several: 3.
     - MoveAlongPath beside a reveal of another object: 1.
     - Single plays whose subject holds an object left unknown earlier: 3.
     - A single TransformFromCopy points read under `next_to` (a likely mirror over-count:
       CE's `next_to` reads boundary points where the SDK's reads the box): 1.
     - AddTextLetterByLetter, which has no SDK class: 1.
   - Each scene with its file is in `run5-exposure.json` (`opt1.exposure`, less `opt1.owed`).
6. **Run 6 (option 1 with TransformFromCopy, `opt1t`)**, 00:59:31–01:15:04Z on 2026-12-17,
   SDK rule at b012d9c02 (C3's class 1). It covers the 225 scenes in 139 units where run 5's
   option 1 refused a read; elsewhere option 1 already answers, and `opt1t` answers more.
   - It scores `cut`, `opt1` and `opt1t`, and judges `opt1t`'s answers where the cut refuses.
   - **Runs 5 and 6 are not like for like.** Run 5's committed exposure counts (and run 4's)
     include the release's reads nested inside an author's read; run 6's do not. In runs 4
     and 5, `_wrap` released its busy count before making the read itself, so a read such as
     `get_points_defining_boundary` inside `get_center`, which the SDK never makes, counted as
     the scene's. The docstring excludes those. A launch at 00:58:28Z stopped at its planted
     gate on this.
   - Effect on runs 4 and 5: 11 of their 12 cut wrong-read scenes (the TransformFromCopy
     ones) read right on their first refused read. Their wrong reads were nested. All 11 stay
     refused, by checker or author-call reads.
   - This directory's `playreads.py`, `score.py`, `drive-playreads.py`, `start-playreads6.sh`
     and `pick-opt1-refused.json` are byte-identical to the host's copies (sha256). The CE
     record then held 95 rows; `together_off_list` was re-recorded afterwards with a
     ReplacementTransform, which changes no `opt1t` decision the run scored.
   - Totals: 225 of 225 recorded, 0 errors, planted 14/14.
   - Exposure: cut 107 scenes in 84 files (owed 8, right 99); opt1 45 in 38 (owed 11, right
     34); **opt1t 29 in 26 (owed 11, right 18)**.
   - `opt1t`'s answers where the cut refuses: 3,630 judged in 217 scenes, **0 wrong**.
   - CE row `tfc_then_next_to` settles class 6's suspected over-count: Manim's `next_to` of a
     TransformFromCopy's target lands where its box puts it, so the SDK's box read is right.
     Class 6 now holds reads of the target's points or a `copy`, where Manim's points are
     aligned to the source's (another count, the same shape).
   - `opt1t`'s exposure by class (`run6-exposure.json`, `table`). A scene counts in each class
     its judged scene reads fall in; main-wrong means one of them is wrong. C3's rulings of
     2026-12-17 are in the last column.

     | Class | Main-wrong | Main-right | C3's ruling |
     |---|---|---|---|
     | 2, ReplacementTransform or FadeTransform beside others | 2 [2 files] | 7 [7] | refused until BX; BX rows |
     | 3, an animation with an object operand in a play of several | 1 [1] | 3 [3] | the same |
     | 4, MoveAlongPath beside others | 0 | 1 [1] | main's behaviour, on a CE row; a BX row |
     | 5, a read of state an earlier play left unknown | 1 [1] | 4 [3] | refused until BX; BX rows |
     | 6, a TransformFromCopy target's points or copy | 7 [6] | 2 [2] | the same |
     | 7, AddTextLetterByLetter (no SDK class) | 0 | 1 [1] | nothing to admit; a BX row |

   - Classes 2, 3, 5 and 6 together: 16 distinct right-read scenes [22 copies] in 14 files
     and 11 distinct wrong-read scenes [13] in 10 files, none in both, all inside exact's 793.
   - The 5 wrong-read scenes: 4 in class 6, and 1 in a shared-object play of several (ranal
     u1c01 S12_Payoff, a checker read after its two paint writers, refused).
   - **Inside the 589 [783], an upper bound on SDK builds** (V10's census-all "builds today"
     list `s589.jsonl`, sha256 1f499979a45d8046885c…: exact's 793 [1,032] passes less item 5's
     run-time mirror refusals and V5's lag PR): classes 2, 3, 5 and 6 refuse **7 right-read
     scenes [11 copies] in 7 files** (the regression) and catch **4 wrong-read scenes [4] in 4
     files** (the silent frames removed). The 11 are acceptance rows for the
     boundary-execution design (BX):

     | Scene (video, file, scene) | Class | Row |
     |---|---|---|
     | amc10-u3c03-overcounting, repair/scenes.py, S19_VanDerange | 3 | given back by BX |
     | amc10-u4c02-step-by-step, scenes.py, S02_Journey | 5 | given back by BX |
     | apchem-u4c01-evidence-equations-particulate, repair/scenes.py, S10_Choose | 3 | given back by BX |
     | calcab-u6c03-ftc-accumulation, scenes.py, S07_Apply | 5 | given back by BX |
     | local-lucmp2-u1c03-lu, S03_TangledE.py, S03_TangledE | 2 | given back by BX |
     | scratch-kube23-assembled, S07_StableName.py, S07_StableName | 3 | given back by BX |
     | scratch-kube23-assembled, S19_Namespaces.py, S19_Namespaces | 2 | given back by BX |
     | ap1-u4c02-momentum-conservation-collisions, scenes.py, S02_ThirdLawPair | 6 | main-wrong, removed |
     | ap1-u5c01-rotational-kinematics, scenes.py, S08b_TheAnswer | 6 | main-wrong, removed |
     | ap2-u9c01-kinetic-theory-ideal-gas, scenes.py, S10_Moles | 6 | main-wrong, removed |
     | regress-g2-w7-eval933-ctvinm, scene.py, S07_MeltCheck | 2 | main-wrong, removed |

   - Not yet pinned: class 4's CE row (MoveAlongPath beside another animation, answered as
     main does) and its test. Class 7 has nothing to admit: AddTextLetterByLetter has no SDK
     class.
