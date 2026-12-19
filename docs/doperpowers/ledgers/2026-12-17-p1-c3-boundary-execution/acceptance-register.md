# Boundary execution: the acceptance-row register (C3.BX)

One entry per refusal class that ships because the build cannot yet produce the state a call or read sees. Every entry names its route back: the BX consumer PR that is to serve it. Kept by C3.BX for [the boundary-execution page](../../plans/2026-12-17-p1-c3-boundary-execution.md). The owning lanes send each class's rows as it ships; "owed" marks a figure not yet received.

**Counts** are distinct scenes [files], each labelled *run*, *mirror* or *static floor*. Only a run or mirror count decides an admission. "In 589 [783]" counts within V10's census scenes that pass exactly and still pass with V5's lag PR ([census](../2026-12-15-p1-c3-v10-visibility/census-all/README.md), per-scene list `census-all/items/lists/s589.jsonl`).

**States.**
- *refused*: the refusal ships and nothing serves its rows yet.
- *served by BX*: a BX consumer PR serves its rows, and the refusal is lifted for them (main's "given back by BX").
- *returned to its lane*: BX won't serve the class; its lane lifts it another way or keeps it refused.
- *silent*: main draws the class wrong and no refusal ships yet; the entry names the route that will draw it right.

## Register

| # | Refusal | Class | Lane | Scenes [files] | In 589 [783] | State | Route |
|---|---|---|---|---|---|---|---|
| 1a–1d | owed (V3) | The play form's mixed four: classes 2, 3, 5 and 6 | V3 | owed | owed | refused. V3 has 11 rows; 7 build right on main today and are given back by BX when P3 serves them | P3 |
| 2a | `PLAY_COPIES_UNMODELLED` | A play whose copies' class or parameters no row proves | V5 | owed | owed | refused (`c3/v5-copies-fallback`) | P2 |
| 2b | `FOLLOW_CONSTANT_RESTORED` | A play writes what a follow holds constant, and the end restores it | V5 | owed | owed | refused (`c3/v5-copies-fallback`) | P2 |
| 2c | `FOLLOW_STOPPED` | A follow that Manim stops | V5 | owed | owed | refused (`c3/v5-copies-fallback`) | P2 |
| 2d | `FOLLOW_HELD_INTO_PLAY` | A suspension holds a follow into a play | V5 | owed | owed | refused (`c3/v5-copies-fallback`) | P2 |
| 3a | `BAKE_UPDATER_BESIDE_MORPH` | M1b (ii)'s per-scene rule: a baked updater in a scene with a morph or an unlisted remover | V5 | owed | owed | refused (`c3/v5-m1b-r7`) | P1 |
| 3b | `BAKE_ANIMATED_READ` | M1b (ii): a read at a merged instant | V5 | owed | owed | refused (`c3/v5-m1b`) | P1 |
| 4 | `REPLACED_SOURCE_REUSED` | Shape A: a replaced source reused by a later play | V5 | owed: being re-measured (V5 classifies 64 refused test scenes and the remedy conflicts; V10's mirror on the final head gives the owner figure); rows owed for gen0096, own0281, own0453 and own0510 | owed | refused (`c3/v5-shape-a`), aimed at the 35th landing | P3 |
| 5 | `CHANGE_SPEED_UNPLACED` | ChangeSpeed outside the sole root: group clock, short beside long, lag slots, composite leaves | V3 | owed | owed | refused; deferred on issue #2 | P3 |
| 6 | owed (V3) | Succession route 2: a remover before a Succession's last member | V3 | owed | owed | refused | P3 |
| 7 | owed (V11) | Off-list stale: an updater that writes a captured name, drawn stale by the play that brings it on | V11 | 0 [0] in the census's 793 [1,032] (run); 49 plays in 27 files over the whole owner set (static floor) | 0 [0] (run) | not live: it needs `always_redraw`, refused today (`MANIM_IDIOM:always-redraw`), so it goes live when the redraw floor's emitter lands. Its stop by name is owed by the floor's builder lane, before or with that emitter, so it cannot land silent | P4 |
| 8a | none yet | Redraw floor item 7: a box read from the current family by receiver and getter | C3 | owed | owed | not admitted | P4 |
| 8b | none yet | V13's copy-event lift | V13 | owed | owed | not admitted | P2 |
| 9 | none: main draws it wrong, silently | A restoring remover beside a longer sibling in an AnimationGroup or LaggedStart: CE restores the subject when the whole group ends, so a member still animating it after the remover's end draws it whole, and a later Add shows it restored; main draws it as the remover left it | V3 | 0 [0] (static floor); by mirror, 4 census scenes undecided and none decided, and 11 outside the census's 793 undecided | owed | silent: the Succession form is refused by class (`c3/v3-nested-succession-presence`); the group form is not refused, since a gate by class also refuses G4, G5 and L2, which main draws right (16 main-right tests), so it waits on the owner count | P3 |

## The CE rows that pin each entry

- **1a–1d**: owed (V3's 11 rows).
- **2a–2d**: `animation/tests/test_play_copies.py` on `c3/v5-copies-fallback`. The page's §5.3 copy rows: `live_copies.json`, and `../2026-12-12-p1-c3-v5-m1-runs/live_copy_blend.out`, where the blend at .4 is .36, neither .2 nor .6.
- **3a, 3b**: `m1b_served_release.py` and `test_bake_served.py`, with the page's §5.2 owed rows and `../2026-12-12-p1-c3-v5-m1-runs/read_versions.out`.
- **4**: the six cases recorded in `animation/tests/test_transform_reuse.py` on `c3/v5-shape-a`. Four later uses are pending Manim-clock rows in `animation/tests/test_boundary_stream.py` on `c3/bx-stream`, wired in when shape A lands.
- **5**: owed (V3). Issue #2's deferral.
- **6**: `../2026-12-11-p1-c3-frame-clock-runs/` `handoff_restore.out`, `nonown_members.out` and `admitted_shapes.out`, in which 31 blocks with a remover before the last member differ. Pinned by `test_frame_clock.py`'s `test_a_succession_remover_before_its_last_member_is_refused`, and on the default clock by a strict xfail (issue #2, comment 7649985243).
- **7**: [V11's ledger](../2026-12-16-p1-c3-v11-off-list-stale/README.md): `/never-added` and `/removed`, plus the S13 argument-writer control, which must keep building. Owed: the §5.5 list.
- **8a**: the page's §5.5 redraw rows: floor items 3–7, `kinds.out`, and V10's `fade-rows.jsonl`.
- **8b**: the page's §5.3 rows. V13's `second_attachment`, `later_copy` and `unheld` rows (`../2026-12-16-p1-c3-v13-hold/boundary_controls.jsonl`) enter the differential once #510 carries them.
- **9**: V3's rows G1, L1 and L3, which main draws wrong, with G4, G5 and L2 as the controls main draws right (issue #2, comment 7794719116). The CE rows are recorded on palladion-cpu and owed to the repository (V3).

## Milestones, and which entries each serves

The milestones serve nothing on their own. M2 is in review. M1 waits for the post-Phase-1 design together with M3 (main's ruling, 2026-12-17): M1b (ii) ships in Phase 1 only as its waits-only refusal, and M1 binds served reads through M1b (ii)'s serving path.
- **M1** puts the stream and the ledger under the merged hold controls. It serves nothing new (the owner's bar).
- **M2** adds the build session's mixed-version query (§3).
- **M3** serves through the query, verifies the finished package against the execution, runs callbacks on copies, and adds the §5 differential.
  - **First item (main's ruling): reach comes from the evaluator's own reads, recorded per query.** It replaces M2's walk kept by hand beside the evaluator, where a missed input answers wrong silently. N1's author read the evaluator at db8e4943f (a reading plus grep, not a full call trace): every track read goes through the five hooked functions (`track_value`, `clip_value`, `base_value_of`, `end_value_of`, `Impl::step_value`) and captures.cpp's `in_state`, memo reads, `warp_end` and `warp_at`, except two direct reads in `run_geometry`; `frame_snapshot.cpp` reads no track, `static_path.cpp` reads clip spans only, and `run_step`'s Transform case reads no track. Main's conditions, binding:
    1. The render path pays nothing, proved: the evaluator is instantiated through a template parameter with a no-op recorder type, and either a symbol-level disassembly diff of the release build shows the render instantiation's object code for the hooked functions identical to the base's, or, if inlining moves anything, a timed pair on palladion-cpu (W-math and deep tiling at 1 step, the host booked through main) shows no cost. Being a template is not the proof.
    2. Curve reuse is off in the query workspace, asserted by a test.
    3. The under-reach differential below stays M3's gate until the derivation lands, then becomes its test over owner scenes.
    4. Hooks sit outside N1's mirrored regions where they can; a hook inside one carries its re-record in the PR.
    5. **Two named hook sites, inside `run_geometry`.** (a) The Geometry track's clip select (scene.cpp ~1950–1958, `tr.index.select(tr.clips, t, ...)`): with no warp clip in force no hooked function runs, yet "no warp" depended on the clip index at t, so the select records. (b) Trails: `trail_range(*p.trail, t)` (trail.cpp:93) binary-searches `TrailPrep::clips` at t and reads `c.start`, `c.end`, `c.step` and `c.samples`, so it records there. Each site gets its own under-reach differential case, no warp in force at t and a trail at t; exact by construction covers them only with those cases.
    6. **The tripwire.** The five hooked functions, `warp_end` and `warp_at` are outside N1's regions, but `run_geometry`'s whole extent and `run_step`'s Geometry case are inside, matched by signature text: a `template <class R>` line above an unchanged signature still matches, a changed signature (`Impl<R>::run_geometry(`, a recorder parameter) fails by name, and any edit inside the extent moves the digest (a recorder argument, `warp_at<R>`, a hook at the select or at `trail_range`). So the derivation touches that region: keep `run_geometry`'s signature text unchanged where possible (for example, thread the recorder through `Impl` state), send its diff to C3 for N1's author before the gate, and re-record N1's digest in the PR after that read; landing before N1's M4, the re-record falls to M4's head at its merge.
    7. **N1's read of the `run_geometry` change** is a condition of M3's gate, beside the render-path proof (1), the curve-reuse test (2) and the differential (3).
  - **Prerequisite: zero-length writes bound by record.** `ledger._zero_event` binds a zero-length write to its set-up, clean-up or body event by category and place, a correspondence rather than a record; two clips of one group on one property stay unmapped for the same reason. M3 makes it a record: the compile records each clip's executing event (`timeline/compile.py`, V3's file, planned with V3 when M3 starts). In M1 an unmapped binding, zero-length or not, is recorded and counted with its cause and never refused (C3's ruling), since M1 serves nothing; the differential asserts which known cases map. M1 still refuses a wrong binding, a catalogued fault and a digest mismatch.
  - **Gate condition: complete binding coverage of what M3 serves.** An unmapped binding on a served read stops publication by name (`LedgerMismatch`), and every read M3 serves has a mapped binding, shown by the differential over the served forms. Two coverage rows are owed with it, each with its CE row: presence written on a tracker the builder generates (no stream event of the author's names it), pinned as an unmapped row (`test_m3s_gate_a_presence_on_a_generated_tracker_is_recorded_unmapped_and_publishes`), and an edit that changes only the foreground membership, which today makes no binding and no edit-log entry, so M3's coverage must record it as an edit before serving anything its draw order decides; pinned as a no-binding row (`test_m3s_gate_a_foreground_only_edit_makes_no_binding_and_publishes`).
  - **Entry gate (binding).** No admission consumes a query answer until the under-reach differential passes over real owner scenes: for each query, perturbing any input outside the query's reach set changes no answer. The over-reach direction, an input in the reach set that no perturbation influences, refuses rather than misleads, and is ordinary M3 work.
  - **Admission on the lowered timeline (main's ruling, 2026-12-17: M1b (ii)'s route back).** M3 judges a baked updater's admission on the lowered IR timeline and answers its reads at the node and box layer every path shares, beside reach from the evaluator's reads: both make the evaluator's own record the boundary, not the SDK's surface. It needs a design and an adversarial read before code. Its acceptance cases are the leaks that closed M1b (ii)'s form, from V5's reviewer's delta read of `c3/v5-m1b-r7` at efb58c405, which stays as the route-back evidence (CE records and goldens there: `tests/parity/goldens/m1b_*.jsonl` and `updater_calls.json`). Each case either refuses by name or serves CE's value at every call, on both clocks:
    1. Nested explicit subjects: `AnimationGroup(AnimationGroup(Wait(0.3), group=d), run_time=0.9)` beside another dot's baked updater passed both compiles, the outer group's `mobjects` being empty and the inner one skipped as a child (Critical).
    2. Curved builder paths: `d.animate(path_arc=1.5).shift(...)` passed as the straight shift; `path_arc` and `path_arc_axis` sit outside `ANIMATION_ARGS` and no record describes them. Shifts and tracker ramps alike (Critical).
    3. Introductions and explicit groups at the read checkpoint: with `Wait(.5), Add(g), Wait(.5)` for a VGroup `g`, `g.visible` read True before the add; `AnimationGroup(Wait(.5), group=d)` let an observer read `d`'s background, since only the members' handles were listed (Critical).
    4. A saved live view's background read: `bg = d.live.get_stroke_opacity`, saved before the bake and called as `bg(background=True)` from another updater through `FadeOut(d)`, read 1.0, where the same call on `d` refuses (Critical).
    5. Indicate's colour compared after eight-bit truncation: `ManimColor((1., 1., .003))` matched the `#FFFF00` record, while a reader saw .003 blue at the midpoint (Important).
    6. Add's authored `suspend_mobject_updating=False`, replaced by `True` before matching (Important).
    7. Direct tracker box reads: `ValueTracker(7).node.read_box('points', 0)` returned 0.0 at every call, and `t.node.stored('value')[0]` stayed 7 while `get_value()` ran to 9 (Important).
    8. `Add(sq)` kept among the comparator's served cases (Minor).
    9. Rotate writes `sheen_direction` in CE (`VMobject.rotate` → `rotate_sheen_direction`; `interpolate_color` sets it at alpha 1), and Python can read it raw past any getter.

Consumer PRs follow, each lifting its entries' refusals only for rows that pass:

- **P1**: baked updaters beside plays, served through M3's admission on the lowered timeline. Serves 3a and 3b, which are restated when V5's Phase 1 head ships (a baked updater beside anything but waits refuses by name, with one code). Its binding report (owner scenes newly building, measured by mirror against the integrated baseline) is the register's first figure.
- **P2**: copies. Serves 2a–2d and 8b (§2.2, §5.3). M1's stream records a copy's birth (COPY, with its source) only for the classes in `live_copies.TABLE`; a copy of any other class is unrecorded, so P2 pins those births by CE rows before it serves them.
- **P3**: play return: multi-leaf play-end reads, the play form, the Succession drain and the enclosing clocks. Serves 1a–1d, 4, 5, 6 and 9 (§1.3–§1.5, §2.5, §5.6). Entry 5 runs through `speedmodifier.py`, which is V5's.
- **P4**: redraw and off-list state. Serves 7 and 8a (§2.2, §5.5).

The order of P2–P4 is provisional. The measured count of scenes newly building per class sets it once the lanes send their figures.

## Figures against the register

None yet. Each consumer PR adds its measured newly-building count here, per entry it serves.
