# The decisive pass and M1's counts (C3 V10, 2026-12-12)

## The decisive pass: the facts that decide X or Y for the bake's M2 (section (g))

- **Record.** `decisive-part1.jsonl` and `decisive2.jsonl`, 21,961 lines together (`51acceba…` concatenated; both hashes in `decisive.record`). They were written by `steps3.py` (`86ef51f0…`, fields revision 2, `decisive-fields.md` in the frame-clock runs ledger) through `drive.py`'s `steps3` mode (`cdbc567d…`) on palladion-cpu, with `BAKE_FILE` = `decisive-scenes.json`, `PROBE_OBJS=32`, `PROBE_CAP=800` and `PREV_TEST=1`. Each unit has a budget of 5,400 s of processor time and 9,000 s of clock time. The run had three stretches on 2026-12-12:
  - 05:52Z to 06:42:02Z, 8 wide: 331 units. The run was frozen at 06:42:02Z and the VM then stopped as idle.
  - 09:35:25Z to 11:05Z, 8 wide, over the remaining 521 units in `pick-decisive-rest.json`: 476 units. A host stop ended this stretch.
  - 15:10:56Z to about 15:17Z, 16 wide: the last 45 units.

  `drive.py` appends a unit's lines and its closing `unit` line only when the unit finishes, and skips every recorded unit on restart, so a stop loses only the units in flight. In the record no unit is missing and none appears twice.
- **Population.** The 852 scenes of `decisive-scenes.json`, each its own unit (`pick-decisive.json`):
  - core: 557 scenes, 184 files, 95 videos;
  - sample: 291 of its 294 scenes, 180 files, 134 videos;
  - control: 1.

  849 units exit 0 and none is late. Three sample units exit 1 with no scene line: linalg-u6c02-engineering `S06_Energy`, and quantum-u1c01-why-quantum-computers-are-fast `S08_PeriodToPrimes` (the file and its repair copy). No recorded scene raises. There are 2,509 `bake` lines: core 1,709, sample 799, control 1.
- **Checked against the hand-known toys.** `bake3_toys.py` (the toys `decisive-fields.md` names, plus box, verbs, write-during and transform-read cases) was run through the final `steps3.py`, and `view3.py` printed the result (`bake3_toys-view3.out`). It was rerun on palladion-cpu; its output (which prints the release's version) differs from the pilot instrument's run only in per-scene label numbers and their order, and that run matched every toy's stated outcome.
- **What the record holds beyond revision 2, and what it does not record** (`decisive-fields-check.out`, from `decisive_fields_check.py`):
  - Extra fields per shared entry:
    - `interp_frames`, `changed_frames` and `begin_changed`;
    - the probe call's `call`, `frame` and `dt`;
    - `straddles`, a fifth timing for an animation that spans a window's edge (244 entries).
  - Extra fields per bake line:
    - `transform_reads` (reads of the current play's Transform-family mobject or target, or of a `ReplacementTransform` source afterwards);
    - `forks`, `ref_mismatch` and `probe_errors` (none had a mismatch or an error);
    - `notes`.
  - One `rateshape` line per play.
  - **Overwrite.** Of 40,209 shared entries, 11,781 carry a probe.
    - 17,848 are `not probed`, because the narrowed rule fails without one: `after_gap` fails before `O` is written (9,834), or no call writes `O` after the animation (8,014).
    - 10,580 are `not recorded`: 10,559 because the probe's snapshot would exceed 32 objects (`PROBE_OBJS`), and 21 because the fork cap was reached. These fall in 116 bake lines of 112 scenes in 35 videos, most of them many-particle scenes.
  - Truncated lists. A bake line's `boxes` keeps its first 300 distinct entries (41 lines are cut) and its `shared` its first 400 (24 lines are cut). Each cut line says so in `notes`.
- **The raw record stays on palladion-cpu.** It is 767 MB, so it is not committed. `decisive.record` gives each part's line count and sha256. Every `.out` here begins with the provenance line its reader prints: each input file, its line count and sha256, and the release it was recorded under.

## M1's counts over the record (for the M1 page; predicate agreed with V5)

Each count is marked as a **run**, meaning observed in the release's loop by `steps3.py`, or a **shape match**.

- `m1_counts.py` writes `m1_counts.out` and `m1_counts_detail.json`. The detail file gives each scene's failing clauses, so the counts can be recombined.
  - **Count 3, run: the scenes M1 builds.** A scene counts if its unit exits 0 and every baked updater passes all of these:
    - T1: no shared entry timed `before`, `between`, `within` or `straddles`. The strict form counts every such entry. The lenient form exempts an entry whose probe shows no read of what the step writes of the object: no component `other`, and no `carry` among the components the step's verbs write.
    - T2: no box read over an interpolated family or ancestor.
    - T3: no `transform_reads`.
    - M: no change to the drawn family or to the holder's size.
    - S: no schedule verb inside a step.
    - T4, a read of a traced updater's write, is reported in its own column.
    Results:
    - core: 82 lenient-buildable scenes of 557 (34 files, 28 videos), 81 strict;
    - sample: 26 lenient of 291, 24 strict;
    - no buildable scene needs an overwrite timed `within`;
    - unknown because of an unprobed or unrecorded entry: 14 core, 8 sample.
  - **Count 2, run: a step that edits the schedule.** 0. `sched_toy.py` and its record `sched_toy.out.jsonl`, run through the same `steps3.py` under the pinned release, show that the instrument records both `remove_updater` on the step's own dot and `clear_updaters` on another dot.
  - **Count 1, shape match: handles carrying a baked and a traced updater over a common frame.** A handle is named by class here, not by object. 64 core scenes and 52 sample. Among the buildable scenes: 5 of 82 and 4 of 26.
- `window_start.py` writes `window_start.out`. At each baked window's first frame, it records whether U's first call changes what it finds there (run) and whether an animation left that value (shape match, by elimination). Every such first call is a dt-0 boundary call.
  - Not left by an animation: core 102 scenes, of which 10 are buildable and all are U's first window; sample 86 scenes, of which 3 are buildable.
  - Later windows, the case where a body edit between plays is then overridden: 1 core scene and 2 sample scenes, none buildable.
