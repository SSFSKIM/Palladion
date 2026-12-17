# V5 updater emitter, head 2: `Scene(frame_clock="manim")`

**What this is.** A plan for head 2 of V5's updater emitter. Head 1 (`c3/v5-updaters`, d87d13dc) built the default clock. Head 2 builds the emitter's half of `docs/doperpowers/plans/2026-12-11-p1-c3-frame-clock.md` on `main` ("the frame-clock plan" below).

**Status.** Plan, 2026-12-12; nothing is built. This is revision 3. Revision 2 applied C3's rulings on revision 1 (C8 moved out; the suspension rulings bound at 9e5139177). Revision 3 takes P1–P3 as settled by the frame-clock plan at 4f9b808b, and adds C0's list of what in head 1 leans on `Edge.child`.

**Landing order (C3, from main):** head 1; V3's table head; V3's rows head for the commonest introducers (`Write`, `Create` and others); V5's `Remove` head; V3's owners follow-up; V3's positional stops; then part 1 and head 2. Head 2's spans read the model, so landing the rows first widens its reach.

**Scope.** Head 2 is cuts C0–C7 and needs no architectural read. Re-entry and the forked number go to a later follow-up head with its own read (section 3, "Moved out").

**Base.** The first trunk after part 1 of the frame clock lands. Part 1's executor works from C3's brief for part 1 ("the brief"), which C3 holds. The reads head 2 consumes are named on main in the frame-clock plan's B3 and its ownership rows, so this plan cites the brief only for order.

**Binding sources.**
- The frame-clock plan: sections 2 (B1–B8), 5 (forms, boundary rows), 8 ("After part 1, with V5's emitter") and 10.
- V5's plan on `main`, lines 104–135: the updater emitter bullet and its membership sub-bullet.

Section 5 of this file says, for each statement here, whether it only orders bound work or binds something new.

## 1. What must be true (observable)

All of the following hold under the option, across plays. They are checked in evaluation of the built package against V10's records of the pinned 0.20.1 scene loop.

1. **A1, counts and static waits.**
   - `compiler.frames(child)` gives the registered counts for `FractionalPlayAndWaits` (16, 15, 16, 42, 7) and `TimeStepAcrossPlays` (15, 30, 16, 12, 30). These counts come from the emitter's real declarations, not from a test-only declaration.
   - A wait whose only `dt` updater sits on an object off the scene's lists is static, at a length that is not whole frames. These are `clock.py`'s `dt-off-scene` and `dt-faded-out`.
2. **A2, pictures across plays.** The pictures of `FractionalPlayAndWaits` and `TimeStepAcrossPlays` match `v10_composed.json` (frame-clock plan §8, "After part 1").
3. **A3, Manim's dt, bit for bit.** A `dt` accumulator across play/wait/play equals Manim's doubles at every frame. Two consequences:
   - a whole-second threshold fires on Manim's frame;
   - the last sample of each child carries a zero step.
4. **A4, boundary calls.** The calls at every boundary are the release's order, executed (C0b's producer), and equal the updater-calls golden (`tests/parity/goldens/updater_calls.json`, V10, 44 cases from the pinned release's loop) call for call: each call's frame, item, phase, handle, role and `dt`. That covers what a count rule stated before and what it missed: a finish's resume calls a holder's subtree once per level above each member, so an updater at depth k runs k + 1 times; a remover's object leaves the list at its clean-up and gets no after-loop call; a non-static wait's entry call; and at a static wait, no call between the play's end and the next item's first frame.

   A `dt` updater takes no step in a static wait.
5. **A5, the first call.**
   - At the scene's start, and on the first child after an `AddUpdater`, the first drawn frame shows `fn` applied once with `dt` = 0. That is `(0, 1, 1)`, and mid-scene `(5, 1, 0)` then `(6, 1, 1)`.
   - This removes head 1's named difference "the first write appears one frame after attachment".
   - Where form (3) is forced, frame f0 shows the value before the first call. That is the frame-clock plan's §10 named difference, stated where the author meets it.
6. **A6, live copies.** Under a play with live copies, state outside the copies is advanced once per call the executed order gives on each frame, in that order. A count per frame is not a fixed sum over the play's animations: an `AnimationGroup` calls no copy on its first frame (its masks are the previous frame's), never calls a member's starting copy (copied from an object the group already suspended), and a `Succession` member's copies are first called on the frame after its hand-off, at a full `dt` (the golden's `resume_counts` cases). Suspension cases 18–20, 26, 27 and 29 hold across their plays, not only within one.
7. **A7, membership across plays.** These hold over the whole run, not only within one play:
   - entry by add (case 34) and entry by FadeIn (case 35);
   - a captured write while its carrier is off (case 38).

   Return (cases 36–37) stays head 1's refusal in this head and belongs to the follow-up head.
8. **A8, `frozen_frame`.**
   - Under the option, part 1's tests per value hold with the emitter's real spans.
   - Under the default clock, `Wait(frozen_frame=True)` holds every step clip over the wait from its first frame to its last, and `False` and `None` step as usual (B8). Part 1's refusal is removed in the same head.
9. **A9, byte identity.** Every scene without the option builds to the bytes it built to before head 2. That covers `test_supported_bytes`, the 779 base outcomes and stage A's verdicts (B1).

## 2. What it takes from part 1, by name

| Consumed | Where part 1 gives it (the brief) | Use in head 2 |
|---|---|---|
| The option flag on `Scene` ("exact" default), read as `Compiler.frame_clock` | brief, advisory order 3; B3 (P2) | head 2's branch point |
| The declaration pass before `item(root)`, calling `h._declare_steps(compiler)` | brief order 4; frame-clock plan B3 | V5 writes `_declare_steps` on the handle; part 1 tests the pass only through a test-only declaration ("do not build the attach surface") |
| `compiler.declare_steps(node, span)` | brief order 4 | called from `_declare_steps` |
| `compiler.frames(child) -> int` | brief order 4; B2 | N_i for each piece, k at boundaries, `off_i` |
| `compiler.static(wait)` | brief order 4; B3 | the static-wait rows, A4 |
| `Wait(frozen_frame=...)` and B8's refusal under the default clock | brief order 3 | C6 gives the meaning and removes the refusal |
| `Compiler.root_child(item)`, `Compiler.first_frame(child)`, and `Edge.child` as the flattened root child | B3, "Root children and their frames" (P3) | forms (1) and (3), the k-fold's pieces, C0's adjustment |
| `on_lists` and `model_reached` from the declaration pass on | B3, "When" (P1) | C1's cut inside `_declare_steps` |
| F1's alpha and the `Succession` member windows | brief order 6; B4 | the windows of the copies that carry k |
| The guard G1–G3, with G2 run once declarations close | brief order 7; §4 | limits head 2's reach before part 2 (below) |
| `StepBake.ManimFrameClock*` and the first-child engine fixtures | brief orders 1–2; B6 | the guarantee forms (1)–(3) and `dt_m` stand on |
| `Compiler.stepped` (G2's stepped half) | the brief's "c3/v3-suspenders" section: built in full once that head is on trunk | form (2); `freeze_unwritten` skips stepped properties |

**Gaps against part 1, each with its owner and status:**
- **P1. `on_lists` inside the declaration pass.** B3 defines a span as "the interval of `Compiler.on_lists(handle)` that the author's attachment window meets", and says all declarations exist before the first interval. At V3's head, `on_lists` raised when asked before the intervals existed.
  - **Settled (4f9b808b, B3 "When"):** `Compiler.on_lists` and `Compiler.model_reached` answer from the declaration pass on. The model reads the tree, the authored handles and flags, and the scene's frame, never an interval. So C1 cuts the attachment window against `on_lists` inside `_declare_steps`.
  - **Where the model stopped before the timeline** (V10's cut shows the model wholly on its table in only 147 of 4,983 scenes): settled by the frame-clock plan's §10, "Membership past a stop of the scene-list model". C1 applies it.
  - **Owner and status:** V3 and C3, settled.
- **P2. Reading the option from the emitter.** The brief named the flag on `Scene` and no public read through which the emitter learns the clock.
  - **Settled (4f9b808b, B3 "Root children and their frames"):** `Compiler.frame_clock`, valued `"exact"` or `"manim"`.
  - **Owner and status:** part 1, settled.
- **P3. The root children as B2 flattens them.** Forms (1) and (3) and the k-fold need, for an item, its root child and that child's first frame f0.
  - **Settled (4f9b808b, B3 "Root children and their frames"):**
    - `Compiler.root_child(item)` gives the root child, as B2 flattens the root, that holds `item`;
    - `Compiler.first_frame(child)` gives that child's first frame. It answers under the option only and raises by name under the default clock.
    - `on_lists`' `Edge.child` becomes the flattened root child in the same commit. C0 lists what in head 1 leans on the old meaning.
  - **Owner and status:** part 1, settled.
- **P4. The interim refusal of updaters under the option.** The frame-clock plan §10 says: "Whichever of `V5`'s emitter head 1 and this plan's part 1 lands second, `V5`'s emitter refuses an updater in a scene under the option until head 2. Part 1 needs no change for it."
  - Head 1 lands first, before the option exists, so it cannot carry the refusal without a shim.
  - Part 1 lands second and says it needs no change.
  - So nothing refuses between part 1 and head 2. The fix is one of these:
    - head 2 lands in the slot right after part 1;
    - a small V5 commit lands with or right after part 1, for example in the `Remove` head if that lands after part 1;
    - part 1 carries the refusal under V5's leave.

  - **Ruled:** part 1 carries the refusal under V5's written leave. The patch is in the appendix. Head 2 removes it in C0.
  - **Owner and status:** part 1, in the brief.

**Not a gap, but a limit.** Until part 2, G2 refuses every declared step on a node that a short item suspends or writes. So under the option the k-fold reaches only items that span their root child. Cases with a short member under a live play wait for part 2 (part 2's acceptance names V10's suspension goldens under the option).

## 3. Cuts, in order

Each cut is one commit or a few, reviewable on its own. The dependencies are in brackets.

- **C0, base.**
  - Merge the trunk that carries part 1. Take V10's df5c3081 (suspension 34–38, `is_sq`) and the frame-clock goldens, if they are not already on trunk.
  - Drop the strict xfails for seams that are now on trunk.
  - The merge with part 1 brings `Compiler.child_bound` (de0dc4efe) and the flattened `Edge.child` together. C1's mapping reads both, so neither lands in head 2 without the other.
  - Part 1's names as built (ac5d3d3b2, `python/palladion/timeline/compile.py`): the pass is `Compiler._declare` (`:540`); it marks its start with `_declaration_begun` (`:547`), which is `on_lists`' guard; and its one family read is `Compiler._declaring_handles()` (`:558`), every handle the scene and its timeline reach, in Manim's update order. `_declare_steps(compiler)` is asked of each, once per compile, before any interval exists.
  - Remove P4's refusal and its test (appendix). Head 2's cuts replace it.
  - **The solve route's seam (V3's solve head; V5's yes of 2026-12-12), if the trunk carries it.** `suspension_spans` returns `(leaves, interval)` pairs in solved order, with touching runs merged. The emitter reads every frame it compares through `Compiler.solved_frame(interval, "start" | "end")`, not from the interval's points. On the windows route, a frame the tree does not prove raises `WindowsRouteUnanswered`, which the emitter does not catch. Retire the interim refusal of holds the build places no hold over (`_refuse_unplaced_hold`) and its test. Two tests move here from V3's head, because they need the emitter: (1) two disjoint pinned suspenders written in reverse authored order, with an updater stepping between the two spans (0–30 and 60–90 at 30 fps); (2) the suspension example with an updater on `e`, giving one span from 0 to 2 s, with the interim refusal no longer firing.
  - **Correct `ChangeSpeed`'s stale text** (C3, 2026-12-12). `speedmodifier.py`'s docstring and the `ChangeSpeed.add_updater` refusal say this build has no step clips, and head 1 (`stepped`) has them. Leave the refusal in place: that form is not built. The text should say instead that the form waits on a decision, not on step clips. **Residue to take or refuse in this plan:** `ChangeSpeed.add_updater` is now buildable. Manim wraps an updater that takes `dt` so that it reads `ChangeSpeed.dt`, the remapped step, while a ChangeSpeed with `affects_speed_updaters` plays. On head 1 that is a stepped updater whose `dt` is the ChangeSpeed's remap over its window.
  - **`Edge.child` now names the flattened root child.** Before part 1 it named the root `Sequential`'s direct child. What in head 1 (d87d13dc) leans on the old meaning, and what the merge carries:
    1. **`python/palladion/animation/updaters.py:2034-2035`, `_refuse_return`.** The remedy reads "Put `AddUpdater(h, fn)` after `{_play(last.on.child)}` at `{_where(last.on.child.site)}`, the child of the scene's root Sequential that brings h back on". With a flattened child, this can name an item inside a nested `Sequential`. An `AddUpdater` placed there is refused by `_placed` (`:1868-1883`), which admits updater items only as direct children of the root `Sequential`, and `_timed` (`:1897`) reads only those.
       - **Adjustment:** pass `_Lists.clock` from the call site (`:1981`) and walk `clock.parent` up from `last.on.child` until the parent is `clock.root`. Name that direct child. This keeps head 1's message for every timeline whose returning play is a direct child, and keeps the remedy buildable.
       - **Test:** `Sequential(Wait(0.5), FadeOut(d), Wait(0.5), Sequential(FadeIn(d), Wait(0.5)), Wait(0.5))` with `d.add_updater(f)` is refused, naming the inner `Sequential` and its line. The remedy as worded, `AddUpdater(d, f)` after that `Sequential`, builds.
    2. **`python/palladion/animation/updaters.py:259-266`, the stand-in `Edge`'s docstring** ("inside the root child `child`"). It applies only when V3's types are absent, which they will not be after the merge. Change it to "the root child as B2 flattens it (`Compiler.root_child`)", or delete the stand-in if V3's `listpresence` is certain on trunk. No test.
    3. **`python/palladion/animation/tests/updater_seams.py:74-103`, `on_lists_as_v3`.** This test double gives every `Edge` the direct root child (`kids = root.items`, then `_plays(child, child)`). The `emitting` fixture (`:106-111`) installs it only where `Compiler.on_lists` is absent, so on a trunk with V3's read it never runs. Delete it with the other seams now on trunk. If it must stay, flatten `kids` through `Sequential`s reached only through `Sequential`s, which is `Compiler.root_child`'s rule. Test: item 1's test runs through V3's real read.
    4. **`python/palladion/animation/tests/test_updater_emit.py:868`, `:936`, `:951`, `:1454`.** These tests build an `Edge` by hand with `root.items[0]` as `child`. Each is a `Wait` leaf, so it is its own flattened root child, and `:868`'s `succ` is a `Succession`, which B2 does not flatten. They need no change.

    Nothing else in head 1 reads `Edge.child`. `_edge_pt` (`:2000-2011`) and `_edge_text` (`:2013-2015`) read `Edge.item` and `Edge.at`, and no code maps a child to its interval through `Edge.child`.
- **C0b, the schedule module (C3, 2026-12-12)** [C0].
  - **What moves:** head 1's plan, out of `animation/updaters.py` into `python/palladion/animation/schedule.py`, behind the read interface of M1's page (`2026-12-12-p1-c3-v5-m1-stepped-bake.md`, section 3.1). Which symbols move and which stay with the tracer is that page's section 3.2. This cut moves them and changes no behaviour.
  - **Acceptance:** every supported scene, the 779 base outcomes (`test_supported_bytes`) and head 1's tests build to the same bytes as before the cut. The cross-cutting files under `python/palladion/tests/` (`test_core_privates.py` and its kind) pass, and are run before the gate.
  - **The golden becomes the module's tests.** The 44 cases of `tests/parity/goldens/updater_calls.json` become the schedule module's tests: each case's call list (object, frame, dt, order) is what `Schedule.calls` gives. Each is a strict expected failure from this cut until the cut that computes its calls lifts it (C2, C3, C4, C5, C7), and all pass at head 2's end.
  - **After it:** C2 to C5 and C7 build the module's producer of calls (next bullet) and the rows it feeds (pieces per root child, Manim's `dt`, the first-call forms), not inline in the emitter. *Why:* the module is the one schedule the stepped bake (M1) also reads (AD18's seventh condition: one order, not two).
  - **`[binding]` The calls are the release's order, executed, not a stated count.** The module computes `Schedule.calls` by running the control half of the play lifecycle's steps (`2026-12-12-p1-c3-play-lifecycle.md`, section 3.1, steps 0 to 5) on concrete numbers: the add pass and each begin (which copies are made, and the suspended flag they inherit), each frame's pass (each item's copies of the members begun and not finished, by the release's masks and `Succession`'s hand-off loop, then the scene's pass over its list), each finish with `resume_updating`'s recursion, each clean-up's removals, the after-loop call, the body's items (a resume's recursion, `call_updater`), and a non-static wait's entry call. Values are not computed here; the tracer and the bake supply them. Its inputs are the scene's lists (`V3`'s model), the solved frames or the grid, and the table of live copies (which copies each class makes, and whether at construction or at begin, so whether a copy is born suspended); none of them is a rule about counts. A count per piece is the compression of its output. *Why:* each count rule head 2 stated was a consequence of that loop's state, and V10's golden found three it missed (a resume's recursion, a remover's clean-up before the after-loop call, a group's masks). When `AD18`'s stage 5 lands, the lifecycle run becomes this producer and the interface does not move.
- **C1, declarations** [part 1's pass; P1 and P2, settled].
  - `_declare_steps` on the handle declares each attachment of an updater with a parameter named `dt`. It declares by signature, not body.
  - The window runs from the scene's start or an `AddUpdater` item to a removal item or the scene's end. `_declare_steps` cuts it against `on_lists`, which answers from the declaration pass on (P1). It declares `declare_steps(node, (start, end))`, each end a root child as B2 flattens the root, both covered, and `end=None` for the scene's end.
  - **The mapping from an `on_lists` edge** (V3's rule; frame-clock plan B3 at de0dc4efe, "The span's form"). C1 reads `Compiler.child_bound(edge)` and nothing else. It does not read the edge's `at`, which belongs to an item that is often nested.
    - An edge maps to its `Edge.child`, covered.
    - Two exceptions: an `on` whose `child_bound` is `"end"` starts at the next child, and an `off` whose `child_bound` is `"begin"` ends at the previous child.
    - An `off` of `STOPPED` maps to `end=None`.
    - The root's own begin maps to the first child. Where the root is not a `Sequential`, the child is the root.
    - `None` (an edge inside its child, or one that cannot be decided before the solve) covers the whole child. That costs at most one extra child.
  - C1 passes zero-length children as `on_lists` gives them and moves nothing. Q4's move, and the empty span it can leave, belong to `declare_steps`.
  - `child_bound`'s own rules (which edges are `"begin"` or `"end"` under each clock) are V3's and part 1's, and part 2 changes them. V5's side does not restate or test them; it tests only the mapping above.
  - **Binding:** `_declare_steps` asks no `frames()` of a wait; frame counts are read at emit, once the declarations close. *Reason:* `frames(child)` answers a play's count from the pass on, but a wait's count depends on `static`, which depends on the declarations, so asking it during the pass raises by name (ac5d3d3b2, `compile.py:445`). `child_bound` asks `frames()` only of a root child that holds a `Parallel` branch, so C1's mapping is safe during the pass. C2, C3, C3b, C4, C5 and C6 all count at emit.
  - A window that meets no interval declares nothing. One that meets two is head 1's return refusal, which stands in head 2.
  - **Where the model did not reach the holder** (frame-clock plan §10, "Membership past a stop"):
    - a span open at the stop runs to its removal item or the scene's end;
    - a handle not yet on the lists at the stop is refused by the emitter, with the `AddUpdater` remedy. Head 1's `_refuse_stopped` already gives this.

    So where the model stopped before the timeline, a handle listed at the root's begin declares its whole window, and one that comes on later is refused. V3's rows head and its positional stops, which land before head 2, shrink both cases.
  - Suspension neither ends nor splits a span.
  - Proves A1.
- **C2, one clip per root child and Manim's dt** [C1; P3, settled: `root_child`, `first_frame`, `frames`; B6].
  - Split each step clip at root-child boundaries.
  - `dt_m = where(eq(s.progress,1), 0, j·T − (j−1)·T)`, j = floor(elapsed/T + 0.5).
  - Where an updater reads time since attach, `off_i` across pieces.
  - A `dt` updater gets no clip over a static wait: the gap holds v[N].
  - Proves A3, and A2 for `TimeStepAcrossPlays`.
- **C3, boundary calls without `dt`, and the removal order** [C2].
  - The boundary's calls are the executed order's (C0b): each item's finish with its resume, its clean-up, the after-loop call, the body's items, and a non-static wait's entry call. They are traced in that order in the boundary's last step. A remover's object, taken off the list at its clean-up, gets its finish's calls and not the after-loop call.
  - **The order across handles (C3, 2026-12-12; binding):** the boundary's calls interleave across handles, in the scene's list order per call round: round 1 calls every handle's updaters in list order, then round 2 does, and so on. A handle's k calls are not traced as one block. *Why:* the pinned release runs each round as one `update_mobjects` pass over the scene's list, so a stateful updater that reads what an earlier handle writes takes that handle's value of the same round (`docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-m1-runs/follower_boundary.out`: across a play's end, a wait's entry and its first frame, a counter and its accumulating follower interleave, and the follower adds 2 + 3 + 4, where a handle's calls traced in sequence would add one value three times). The schedule's per-frame calls (`Schedule.calls`, M1's page section 3.1) carry this order; a count per piece is its compression.
  - At a static wait, the clip before it ends with `fn` once. A clip over the wait has identity steps and a final `fn`, visible on the next item's first frame.
  - **The removal order**, from V10's `boundary_toy.py` and the pinned `scene.py`:
    - the ending play's calls (`finish` → `resume_updating` → `update(0)` at 1376–1378 and `animation.py:225-227`; then `update_mobjects(0)` at 1379–1380) come before the body's statements;
    - the next child's calls (a non-static wait's entry `update_mobjects(0)` at 1316–1318; the first frame's `update_to_time(0)` at 1364–1369 and 1687–1697) come after.
  - So `RemoveUpdater` and `ClearUpdaters` between two children keep the ending child's end calls and lose the next child's first-frame call. `AddUpdater` gets the next child's first-frame call, and on a non-static wait its entry call too.
  - **Render-time form (approved by C3):** the clip over a static wait covers only the wait's last frame interval. Its v[0] is the held value and its one step lands on the next item's first frame, so the node stays on the static path for the rest of the wait. The picture and the samples are the row's.
  - Proves A4.
- **C3b, the item's start at a boundary's zero step** [C3; C4's form (2) for the base read; `Compiler.root_child`, `Compiler.child_bound`; C3's ruling, binding].
  - **The difference it closes.** At a boundary's zero step, `fn` at `dt` = 0 reads the value in force before a clip that starts at that boundary becomes active. So does form (2)'s base at t = 0. Manim instead reads the animation at progress 0.
    - The two differ only where an item that begins at that boundary writes a property from an authored start of its own, and `fn` reads that property. Examples: `FadeIn`'s opacity, `Create`'s trim, a grow's scale, a shifted fade's position. A tween from the value in force is not a case.
    - V1's part-1 fixture shows it: a tracker at 0.25 under a tween from 1.5 reads 0.25, where Manim reads 1.5. It is the step clip's standing left-limit difference.
  - **What must be true** (under the option; C3's ruling):
    1. **Detection, every case.** At each zero-step call (C3's k calls at a boundary, C4's form (2) base), the emitter finds each leaf read of `fn` whose node and property an item beginning at that boundary writes from a start that is not the value in force.
    2. **A stateful step** (the read folds into state: the write reads its old value or `dt`, or advances state kept in Python). Trace `fn` at `dt` = 0. Wherever the folded expression still reads such a property and the item's start can be written, write that start in place of the read with `replace_leaves`, as head 1 does (`updaters.py:1114`, `:1142` at d87d13dc). That is exact. Where the start cannot be written, refuse by name with one remedy, tested as worded.
    3. **A stateless step.** Write the start where it can be written. Where it cannot, record a named one-frame difference in Limits (the emitter's module docstring, `updaters.py:125` at d87d13dc). It is not a refusal.
    4. **The substitution is built** (decided by V10's zero-step differential, which ran every candidate play twice: once as Manim runs it, once with each item's start swapped for the value in force at the boundary's dt = 0 call).
       - *Population:* 4,575 scenes in 1,021 files of 330 videos; the 407 play-count scenes are left out, and 61 scenes ended in an error. Plays with an updater on the scene at begin: 34,479. Candidates (an animation whose begin writes its family from an authored start, beside a live updater): 20,554 plays in 2,476 scenes, 609 files, 292 videos.
       - *Result:* 25 plays differ, in 22 scenes, 16 files, 11 videos.
         - All 25 differ for one frame; none persists to frame 1 or the play's end.
         - By the class whose swap alone differs: `Create` 16, `FadeIn` 5, `Write` 4.
         - By updater: a `dt` updater in 3 plays, an updater without `dt` in 16.
       - One scene is enough under C3's ruling, so the substitution is built. Detection, the refusal and the named difference are built as before.
       - *Source:* V10's ordered pass, the parity registration ledger's section "The ordered pass" and `docs/doperpowers/ledgers/2026-12-11-p1-c3-v10-census-runs/dt0-summary.out`; the per-class figures there are reach, an upper bound, and only this differential is measured.
    5. **The control does not change.** A tween from the value in force builds to the bytes it built to under C3.
    6. Form (1)'s zero sample is read at f0, inside the item's clip at progress 0, so it already reads the start. A test asserts this rather than building anything.
  - **What it reads from the compile.**
    - The plays that begin at the boundary: those inside the next root child (`Compiler.root_child`) whose begin edge `Compiler.child_bound` answers `"begin"`. A `Succession`'s later member answers `None`, and Manim begins it later, so it is not a case. Every member of a lagged `AnimationGroup` counts, because Manim's `begin` puts every member at its start at progress 0.
    - Each such play's `Change`s as the compile writes them, a group's composed (`timeline/animation.py:228`). The start of a change is `value(0, current)`, with `current` the property's value in force, which is the read leaf itself. This is uniform for every class whose motion is `Change`s. The `tween` marker is not; only some classes set it.
    - **Advisory, the identity test.** A start is the value in force when `value(0, cur)` folds to `cur`. Where folding cannot show it, the change counts as a case (C3's amendment at landing: an equality sampled at a value or two could pass a start that differs elsewhere, and this test must not fail open; a class it over-counts is named and given a start that folds).
    - The traced `fn`'s leaf reads, from head 1's trace.
  - **`[binding]` What detection must follow** (V10's ordered pass). 20 of the 25 differing plays lie outside the reach bound the census used, which counted an updater whose own family an authored start reaches. They are reached two other ways, and detection must follow both:
    - **A read inside the function `always_redraw` wraps.** The rebuild is the updater's step, and its reads are the step's leaf reads, though the wrapper's holder is a new object each frame.
    - **A read by an updater whose write lands on an object other than its holder.** The leaf read is matched to the beginning items by its node and property, whichever object the updater writes.
    - *Tests:* one golden of each kind, taken from V10's differing plays (`dt0-rerun.jsonl`, records with outcome `differs`; the record stays outside the repository, pinned by hash in `playlist.record`). V10 names each golden's kind when it registers it. For example:
      - `ap2-u11c02-power-compound-circuits` `S07_Ranking`, play 0, `Create`, members built anew each frame;
      - `ap2-u11c02-power-compound-circuits` `S02_PowerFlow`, play 5, `Create`, an updater on a `Rectangle`.
  - **Blind plays count as cases.** 577 candidate plays are blind to the differential: a family's member count changed across begin, so the swap could not put the old members back. The identity test counts each as a case where folding cannot show the start is the value in force, as the advisory above already says. The control's bytes do not change.
  - **The classes, by how their start is exposed** (each `changes()` cited):
    1. **The start can be written** (`value(0, cur)` is the authored start):
       - `FadeIn`, its opacity from `base · alpha` and, with `shift`, `scale` or `target_position`, its backwards chain (`fading.py:85`, `:104`; chain `backwards=fade_in` `:51`).
       - `Create`, `Uncreate` (trim; `ShowPartial._set_up` `creation.py:104` through `_Prepared.changes` `:52`; a path's trim `mobject/vmobject.py:554`, a glyph's `glyphs/parts.py:163`, a traced plot's range tracker `plot/functions.py:377`).
       - `DrawBorderThenFill`, `Write`, `Unwrite` (outline paint and trim; `creation.py:344`, `_paint` `:362`, through `:52`).
       - `SpiralIn` (offset and opacity; `creation.py:542`, through `:52`).
       - `ShowIncreasingSubsets`, `ShowSubmobjectsOneByOne` (opacity by count; `creation.py:653`).
       - `GrowFromPoint`, `GrowFromCenter`, `GrowFromEdge`, `GrowArrow` (backwards chain from scale 0 at the point; `growing.py:93`, `Recorded.changes` `recorded.py:62`; arrow parts `_arrow.py:275`).
       - `SpinInFromNothing` (`growing.py:208`).
       - `MoveAlongPath` (the path's point at `rate(0)`; `movement.py:169`).
       - `ShowPassingFlash` (trim from 0; `indication.py:215` through `creation.py:52`).
       - `Blink` (its `_SetOpacity` members set opacity outright from the first frame; `indication.py:500`, `_shape` 1).
       - On nodes the animation makes itself, which no author's updater reaches, so nothing is built for them: `Flash` (`indication.py:290`), `ShowPassingFlashWithThinningStrokeWidth` (`:229`), `Circumscribe` (`:410`), `Broadcast` (`specialized.py:56`).
    2. **A start exists but cannot be written in place of the read.** Refused for a stateful step; a named difference for a stateless one, until the class exposes it.
       - `Homotopy`, `SmoothedVectorizedHomotopy`, `ComplexHomotopy`: a warp of geometry, not a property value (`movement_warp.py:108`, `homotopies.py:35`, `:52`). Their start is the homotopy at t = 0, which need not be the identity.
       - `TransformFromCopy` (`morph/kin.py:17`). The pinned release animates the target itself: at frame 0 it reads the source's shape, centre −3, fill 1.0 and the source's colour, against the target's own (3, 0.5, red) (`start_reads.out:34`). The SDK draws that start on the morph node and writes no property of the target's own node (`sdk_transform_reads.out`), so the start sits on another node than the one the read names. Refused for a stateful step and a named difference for a stateless one, until the `Transform` cut resolves the read.
    3. **A tween from the value in force, so not a case:**
       - `FadeOut`, its opacity `cur · (1 − alpha)` and its forward chain (`fading.py:85`).
       - `.animate` (`mobject/animate.py:498`, `_toward_changes` `:1546`). A layout container's pose (`:491`) also starts from the pose in force, and a read there is the base layout's whatever the timeline poses (`layout/containers.py`, `Flex`'s docstring), which is a standing difference and not C3b's.
       - `Rotate`, `Rotating` (`rotation.py:70`).
       - `Indicate` (`indication.py:188`, forward chain, `there_and_back`).
       - `Wiggle` (`indication.py:335`).
       - `FocusOn` (`indication.py:116`, from its own dot as built).
       - `FadeToColor`, `ScaleInPlace`, `ShrinkToCenter` (forward chains, `recorded.py:62`).
       - `ApplyPointwiseFunctionToCenter` (a forward chain, `recorded.py:62`). The pinned class cannot be constructed (`pinned_unbuildable.out:5`), so only the SDK's side applies.
       - `CyclicReplace`, `Swap` (`transform.py:85`).
       - `ApplyPointwiseFunction`, `ApplyComplexFunction`, `ApplyMatrix` (warps the identity at progress 0, `pointwise.py:223`; the pinned release reads the points unmoved at frame 0, `start_reads.out:27`, `:43`, `:28`). `MatrixTransform` is the SDK's subclass of `ApplyMatrix`, with no pinned class (`pinned_unbuildable.out:3`).
       - `PhaseFlow` (`phaseflow.py:223`).
       - `ApplyWave` (`homotopies.py:98`): at frame 0 the pinned release reads the subject's points unmoved (`start_reads.out:29`).
       - `ReplacementTransform`, `ClockwiseTransform`, `CounterclockwiseTransform`. The SDK draws a morph node in the source's place, with `morph_progress` from 0 (`morph/morphing.py:434`, `:454`), and writes no property of the source's or the target's own node, only presence. At frame 0 the pinned release reads both at the value in force (`start_reads.out:31-32`, `:35-36`, `:46-47`), so they are not a case. During the play Manim's source moves and restyles while the SDK's read holds; that is the `Transform` cut's (`sdk_transform_reads.out`).
       - `SpringTo` (`spring.py:143`): the SDK's own class, baked from the value in force; it has no pinned counterpart (`pinned_unbuildable.out:2`).
       - `Add` writes no property (`add.py:17`).
       - `ChangeSpeed` (`speedmodifier.py:127`) takes its held animation's group.
       - `AnimationGroup`, `LaggedStart`, `LaggedStartMap` (`timeline/composition.py:185`) take their members' groups. `Succession` takes member 0's.
       - `FadeTransform` (`morph/fade.py:228`; ghosts `:111`, set-up `:121`). It writes the source's own nodes as a forward chain onto the target's box, with opacity `cur · (1 − alpha)` and `finish` restoring them. At progress 0 that is the value in force. Its other writes all go to a copy of the target made at build (`_make_copy` `:103`, nodes keyed `<key>.target.<i>`): a backward chain from the source's box, opacity `base · alpha`. That start is authored, but it sits on copies no author's updater reaches. The target's own node gets no property clip, only its presence at the end (`introduces_at_end` `:208`). C3's run shows the pinned release leaves the target's centre and opacity unchanged too (`fade_transform_target.out`). So it is not a case at the boundary.
       - `FadeTransformPieces` (`morph/fade.py:342`; ghosts `:347`, set-up `:384`). The same, piece by piece: the source's member nodes move forward from the value in force, and the copy's member nodes move backward from their partners' boxes. Not a case.
       - `TransformMatchingShapes` (`morph/matching.py:531`; parts `:433-478`, `_write_clips` `:526`). It writes:
         - the morph pair nodes it makes, with `morph_progress` from 0 (`morphing.py:434`);
         - the inner `FadeTransformPieces`, as above;
         - a `FadeOut` of the source's unmatched members' own nodes, from the value in force (`:464`);
         - a `FadeIn` of a copy of the target's unmatched members (`:468`), on copy nodes only.

         The target's own nodes get no property clip. Not a case.
       - What a source reads during these plays, rather than at progress 0, is not this cut's question: "Reads during a play", below.
  - **Goldens, from V10's runner** (V10 registers each before C3b is reviewed). C3's ruling, 2026-12-12: a golden reads through one author's call, the same on both sides, and an SDK probe shows that read follows the animation's write before the golden is registered. A read that does not follow its writer is listed below and not tested here.
    - a shifted `FadeIn`'s position, `get_center()`, read by a follower (stateless; the pinned release reads the shifted start at frame 0, `start_reads.out:3`);
    - the same read folded into a counter (stateful);
    - a grow (`GrowFromCenter`; width 0 at frame 0, `start_reads.out:11`);
    - `Create` (width 0 at frame 0, `start_reads.out:5`);
    - the control: a tween from the value in force (`.animate`), which must not change.
    - The probe (`sdk_follow_reads_engine.out`, head 1's SDK evaluated by the release `pld-ir`): all three reads follow the animation and equal the pinned release on every frame. The goldens are evaluated by the engine, not by the timeline tests' wire model, which ignores trim in a box read: there `Create`'s width reads 2.0 throughout (`sdk_follow_reads.out`).
  - **Not this cut's, found while backing it: a read that does not follow its writer.** `get_fill_opacity()` and `get_stroke_opacity()` read the paint's opacity, which no fade writes, so under `FadeIn`, `FadeOut` and `FadeTransform` they read the authored value on every frame where the pinned release reads the faded one ("Reads during a play", below). The detection above finds no writer for such a read, so no golden of this cut reads opacity. It is a difference of the read itself at either clock; it gets its own entry, sized by a count of the owner's updaters that read opacity.
  - **Cost.** About 150–250 lines with the substitution, about 60 without (detection, the refusal and the named difference alone).
  - Proves A4 and A5 at the boundary for an item with an authored start.
- **C3c, an updater beside an animation of the same property** [`V3`'s compile, `AD7`'s ordering, slotted by C3 with this head (2026-12-12); `V5`'s emitter; binding].
  - **The difference it closes.** Head 1 raises `WAITING["beside"]` (`updaters.py`, `_check_writers`) where an animation writes what an updater writes and no animation suspends the updater's object. Which of the two the frame shows was left to V3's compile.
  - **Manim's order,** from the pinned 0.20.1 through a real `Scene`:
    - `update_to_time` runs the scene's updaters after `animation.interpolate`, so the updater's write shows on every frame of the play. Run B1 is `dot.move_to(pos)` under `dot.animate.shift(UP)`, B2 the same under `MoveAlongPath`, and B3 an outright colour under `Indicate` (`split_rule_same.out`; this and `split_rule.out` are in `docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/`).
    - On the play's boundary frame, what shows is what the boundary's dt = 0 calls leave: the animation's finish where the step skips that call (B1-B3, and `split_rule.out` A1), and the step's write where it writes there (`split_rule.out` A1b).
  - **What must be true:**
    1. The step clip ranks above the animation's clip on every frame of the play (V3's compile).
    2. On the boundary frame, the default clock shows the animation's finish, because head 1 makes no dt = 0 calls. Under `frame_clock="manim"`, the boundary's zero-step calls (C3, C4) decide it per step: the step's write where its trace at dt = 0 writes the property, the finish where it does not.
    3. The emitter's `WAITING["beside"]` goes, and an incremental live write keeps its refusal.
  - Goldens: B1 and B3 as V10 registers them, at both clocks.
  - The Python stepped bake takes the same order during a play (the bake amendment, section (g)).
- **C4, first-child forms** [C2; `Compiler.stepped`; `Compiler.first_frame` for f0; V1's first-child engine fixtures].
  - **Form (2), at t = 0:** the base is `fn` traced once at `dt` = 0, with live reads kept.
  - **Form (1), mid-scene:** the first clip starts at f0 − 1, and sample 1 is `fn` at `dt` = 0.
  - **Form (3):** only on `PROPERTY_CONFLICT` at f0 − 1, `where(lt(s.elapsed, 1.5·s.dt), fn(fn(v,0),dt), fn(v,dt))`, with §10's difference stated in the diagnostic.
  - **Form (2) under a suspending first play.** This is C3's ruling, from the pinned 0.20.1 through a real Scene with `m.animate.shift(RIGHT)` as the first play, and C3 writes it into the frame-clock plan's §5:
    - the object's own updater gets no call during the play, frame 0 included;
    - its 3 copies get one call each a frame, at `dt` 0 on frame 0;
    - at the play's end the object gets two calls at `dt` 0.

    So form (2)'s base does not carry `fn` for an object the first play suspends, and its first call is at the play's end. Suspension cases whose first play is the suspending one (1–9, 16–17) pin this.
  - **Bound on main at 9e5139177:** the frame-clock plan's §5, "Form (2) where the first play suspends the object", and §7's row for it (`animation.py:206`, `:226-227`; `mobject.py:933`; `scene.py:1376-1380`). The evidence is `docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/suspend_first.out:1-8`.
  - Removes head 1's "a frame late" difference from the docstring and the diagnostics.
  - Proves A5.
- **C5, calls under live copies** [C2; C0b's producer; the table].
  - The table of live copies is data in `animation/`, derived from `live_copies.json` with `is_sq` (true on scene self-calls and on `TransformFromCopy`'s target calls). It is an input of C0b's producer (which copies, made when), not a count: the calls on copies per frame are the executed order's.
  - Case 2's piece inside the play is `fn` traced once per call the producer gives on that frame, in its order; where that number changes inside the play, the piece splits there. Cases 1 and 3 are unchanged.
  - The Python stepped bake, when it lands, reads the same table.
  - Proves A6, within part 1's guard.
- **C6, `frozen_frame` under the default clock** [part 1's B8; V3 reads the hunk].
  - `True`: every step clip over the wait holds from the wait's first frame to its last.
  - Removes part 1's refusal in the same head (B8).
  - Proves A8.
- **C7, the attach surface's rest** [C3; V10's golden of suspension between plays, which C3 is requesting].
  - `SuspendUpdating(mob)` and `ResumeUpdating(mob)` items: root-only, zero length, named mechanically. They split nothing that `declare_steps` declares, because suspension leaves Manim's list intact.
  - **From the pinned 0.20.1:** after `m.suspend_updating()` between plays, `m` gets no call through the next wait. `m.resume_updating()` calls as the release's method does, recursively: each child resumes and updates first, then the holder updates its whole subtree, so an updater at depth k below `m` runs k + 1 times at `dt` 0 at the item's instant, before the next child's calls (the golden's "suspend and resume a two-level holder" cases: C, P, C). The step clip holds from the suspension to the resume, or to the finish of a play that animates the suspended holder, since that finish resumes it (the same cases' "the holder animated while suspended": no call during the play, whose copies are born suspended, then C, P, C at the finish; a later `ResumeUpdating` calls again). C3's earlier ruling, "exactly one call", held only for a holder with no members.
  - **`[binding]` A play's finish resumes an author-suspended object** (C3's ruling of 2026-12-13, following the release; as built at 41a289f2a). The release's `Animation.finish` resumes its mobject's updating whoever suspended it (`animation.py:225-227`), so a holder the author suspended with `SuspendUpdating` and a play then animates is live again from that play's finish, with no `ResumeUpdating`: golden case "the holder animated while suspended" (`tests/parity/goldens/updater_calls.json`, "suspend and resume a two-level holder"). Under the option, `_timed` places a resume event at the start of each root child whose suspending animations resume a family at their finish (`calls.finish_resumed`), placed as an add is. *Why it is written here:* the code has it and the release needs it; a later head that treats an author's suspension as lasting to its `ResumeUpdating` would drop the finish's calls and diverge from the release on that case.
  - **The production-path test is a strict expected failure until C2 lifts the option's refusal.** A real compile of a golden case runs the admission, and head 1's refusal of every updater under `frame_clock="manim"` stops each case before the guard that runs after the updater plan, so the guard's twin test cannot pass yet; it stays strict so that lifting the refusal makes it fail loudly until it is turned into a passing test.
  - A `dt` updater on a suspended object still makes a wait non-static, because Manim's test ignores suspension (the plan's §7).
  - **Bound on main at 9e5139177:** the frame-clock plan's §5, "`SuspendUpdating` and `ResumeUpdating`", and §7's row for it (`mobject.py:1166-1186`, `:1192-1215`, `:933`). The evidence is `suspend_first.out:9-11`.
  - `AddUpdater(..., call_updater=True)` mid-scene: one call of `fn` at the item's instant, `fn(m, 0)` if it takes `dt` and `fn(m)` if not, before the next child's calls. Whether the next wait is static is Manim's test of the scene's time-based updaters; the call changes nothing there, so after an updater without `dt` at a static boundary the wait stays static and that one write holds through it (the golden's "call_updater=True between plays").

Order: C0 → C1 → C2 → {C3, C4, C5, C6 in any order} → C7. C6 needs only C0 and can land first. C3b follows C3 and C4. C3c follows C3 and lands with V3's compile half.

**Moved out (C3's ruling): a named follow-up head, later, with its own architectural read.**
- **Re-entry:** lift head 1's return refusal. State holds while the object is off and resumes on return (cases 36–37). A `dt` holder declares two spans.
- **The forked-number build:** a number on an object or on `self` that a copying play forks becomes per-copy state. That means k clones over the play, with the original holding and the clones dropped at its end. It lifts head 1's "Keep <name> in a ValueTracker" refusal.

**As built, and what is deferred (head 2 at c3441564d, on `c3/v5-calls`; statements revised against the code):**
- **Deferred by C3's ruling (2026-12-13): C2–C6,** the traced emitter's step-clip forms under the option, behind the stepped bake's path under the option (which reaches every scene the admission refuses, on this head's `frame_calls`). They resume unless main, on evidence, drops them: `V10`'s count of core scenes under the option whose updaters all pass the admission; build time traced against baked; the render difference at 8 shutter steps between the traced and the baked forms, measured against `StepClip`'s contract (`package.fbs`, above `table StepClip`: a numeric property mixes v[i] and v[i+1] at u as a Tween mixes it, and only a discrete property, Visible or Choice, holds v[i]; the floor's `hold_frame` slots hold by design), so both step-clip forms blur alike and a gap is expected only where a traced form is a closed form, linear against exact within one frame; any updater that must follow a runtime input. Until then A2, A3, A5's forms and A8 wait, and `_refuse_frame_clock`, B8's `frozen_frame` refusal and `WAITING["beside"]` stay; A4, A6 and A7 hold at the schedule level through the golden.
- **C3's ruling (2026-12-17), after the lift was built and read: no traced updater call is served under the option.** Serving at a boundary needs the release's boundary sequence executed, and the forms built here (the producer's calls folded into step clips, then a dependency check at each boundary) left boundary reads unproved: a zero-length child's edit, an enclosing group's time mapping at progress 0, live bindings. Every traced run under the option is refused by name (`manimsteps.refuse`), marked `clock_only`, its remedy `updaters.exact_remedy`, so V3's play form falls back to the default clock. The producer stays: it finds every call Manim makes, so each is refused with its run or by itself (`_refuse_uncovered`), and the next unit, which executes the boundary sequence, builds on its records. The built forms are in git history (`c3/v5-manim-clock-updaters` at 4fd81fb85). `tests/parity/goldens/manim_clock_reads.json` holds the release's frames for that unit's acceptance.
- **The golden has 44 cases,** not 43.
- **The stop backstop** (§10 under the option): lists stand at a stop, a span open there runs to a removal item or the scene's end, and a handle never on the lists before the stop whose run passes it is refused by name; its remedy is to build without the option, applied by a test.
- **Calls before the first play** fall at frame 0, side "before", with phases `CALL_UPDATER` and `BODY_RESUME`, in the script's order across handles (`_Event.n`). On the default clock `call_updater=True` is made at the line where `_call_now` can make it; where it raises a read refusal it is rolled back and the stepped bake makes it at frame 0 (V5's ruling; stage 1 builds it).
- **The production-path test's guard half is a strict expected failure** until C2 lifts the option's refusal (C7, above).
- **The live-copy table** carries rows for `Write`'s outline and `FadeTransform`'s group members (`COPY_KINDS` "outline" and "ending").
- **The solve route's seam is not on this base;** the producer counts frames per root child from part 1's `Compiler.frames` and `Compiler.static`.
- **`ChangeSpeed.add_updater`** stays refused; its text no longer claims there are no step forms, and its remedy, a plain `mobject.add_updater(update_function)`, is built by a test (d1b3be317).
- **The producer reads V3's public seam** (`listpresence.initial_lists`, `SceneList.start_run(None, guard=True)`, `SceneList.apply_event`), with no private writes; a raise of `Compiler.model_reached` propagates and refuses (c3441564d).

## 4. Golden coverage

| Cut | Pinned by | Gaps (nothing pins them) |
|---|---|---|
| C1 | `v10_composed.json` counts (main); `clock.out:158,164`; `tests/parity/goldens/updater_calls.json`: "dt-off-scene", "control", "dt-faded-out" | — |
| C2 | `v10_composed.json` pictures; V1's three engine fixtures; suspension 16–20, 30, 31 across plays | — |
| C3 | suspension 37 (a counter without `dt`, across plays); `tests/parity/goldens/updater_calls.json`: "boundary counts", "body op" (remove, clear and add, with and without a keeper, before a wait and a play), "follower" | — |
| C4 | every suspension case's frame 0 (form 2); V1's first-child fixtures; `tests/parity/goldens/updater_calls.json`: "attach" (before the first play; between plays, then a play, a non-static and a static wait; `set_x` where the ending play shifts x) | — |
| C5 | `live_copies.json` (95 cases, `is_sq`); suspension 18–20, 26, 27, 29; `tests/parity/goldens/updater_calls.json`: "resume_counts" (two and three levels, `AnimationGroup` over a parent and its child, a `Succession` hand-off, `suspend_mobject_updating=False`) | calls across a short member wait for part 2 (G2) |
| C6 | none possible: Palladion's meaning under the default clock | tests only (B8) |
| C7 | `tests/parity/goldens/updater_calls.json`: "suspend and resume a two-level holder" (four cases, the holder animated while suspended among them), "call_updater=True between plays" (four cases) | — |
| Follow-up head | 36, 37, 38 (re-entry); `tests/parity/goldens/updater_calls.json`: "forked number" (under `FadeOut` and under `.animate.shift`) | — |

## 5. Binding check

**Every statement in head 2 orders work already bound** by B1–B8, the forms and rows of the frame-clock plan's §5, its §10, and V5's plan lines 108–131. That includes:
- C3's removal order: Manim's own, which the boundary rows imply;
- C4's form (2) under a suspending first play (item 3 of revision 1): bound by the frame-clock plan's §5 and §7 on main at 9e5139177;
- C6: B8's ruling;
- C7: V5's plan names the items and "`call_updater=True` is built or refused by name". The suspension and resumption calls (item 4 of revision 1) are bound by the frame-clock plan's §5 and §7 on main at 9e5139177.

**Statements that bind something new:** none in head 2. Re-entry and the forked-number build moved to the follow-up head, which gets its own architectural read. So head 2 needs no architectural read.

## 6. Render time (owner's rule, 6dcc775b9)

- **C3, a stateful updater without `dt` over a static wait.** A clip over the whole wait would vary over its whole window (`scene_impl.h:109-118`) and keep the node off the static path. C3 approved the lift, which is now part of C3: the clip covers only the wait's last frame interval, so the node is static for the rest of the wait. The picture and the samples are the same, and no engine work is needed.
- **C6, `frozen_frame=True`.** Holding the clips over the wait puts the node on the static path for the wait. It is a speed gain, not a cost.
- **C2.** A `dt` updater gets no clip over a static wait. That is no cost.
- **C5, C4 form (3), and C2's piece splitting** cost build time only: the k-fold composition and the doubled `fn` run in the step stage. Render reads one sample per frame either way.
- **No cut sends an author to a slower form.** Re-entry and the forked number, in the follow-up head, each lift a refusal whose remedy (a ValueTracker, a split attachment) adds nodes. Building them removes those nodes.

## Appendix: P4's interim refusal (carried by part 1, removed by head 2's C0)

Part 1 carries this under V5's written leave: the lines below in `python/palladion/animation/updaters.py` and one test in `python/palladion/animation/tests/test_updater_emit.py`, nothing else in V5's files.

- **Hook.** In `updaters.plan` (d87d13dc, `updaters.py:1785`), right after the early return for a scene with no updaters and before `clock = _Clock(compiler)`:

  ```python
  if compiler.frame_clock == "manim":
      _refuse_frame_clock(items, handles)
  ```

  `_refuse_frame_clock` names the first updater in Manim's update order: an `add` event on a handle (`_events`, `:400`), else the first `AddUpdater` item's `update_function`. So a scene whose handles only log removals is not refused.
- **Text** (`UpdaterRefused`): "`{_updater_name(fn)} on {handle!r} would run under Manim's frame clock (frame_clock='manim'), whose zero steps, boundary calls and first-frame call this build does not write for updaters yet. Build the scene without frame_clock='manim'.`" It states facts, gives one remedy, and contains no " or ".
- **Test.** `Scene(fps=FPS, frame_clock="manim")` with one `d.add_updater(mover())` and `Sequential(Wait(0.5))` is refused with exactly "the updater move on <Dot key='d'> would run under Manim's frame clock (frame_clock='manim'), whose zero steps, boundary calls and first-frame call this build does not write for updaters yet. Build the scene without frame_clock='manim'.". The same scene without the option builds.

## Reads during a play (found while backing C3b; for the `Transform` cut)

Runs: `docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/` (`start_reads`, `pinned_unbuildable`: the pinned release through a real `Scene`; `sdk_*`: the SDK at ba755e329 through `timeline.tests.wiremodel.Model`; `fade_transform_target`: C3's).

**`FadeTransform`, against C3's `fade_transform_target.out`.** The SDK side is `sdk_fade_transform_source.py` and `.out`: the same scene built with `to_wire` and evaluated by `timeline.tests.wiremodel.Model`.

| frame | Manim: centre, fill, stroke | SDK: centre, node opacity, fill, stroke |
|---|---|---|
| 0 | (−3, 0, 0), 1.0, 1.0 | (−3, 0, 0), 1.0, 1.0, 1.0 |
| 1 | (−2.0746, 0, 0), 0.846, 0.846 | (−2.0746, 0, 0), 0.846, 1.0, 1.0 |
| 2 | (2.0746, 0, 0), 0.154, 0.154 | (2.0746, 0, 0), 0.154, 1.0, 1.0 |
| end | (−3, 0, 0), 1.0, 1.0 | (−3, 0, 0), 1.0, 1.0, 1.0 |

- **The centre agrees on every frame,** including the restoring end.
- **The opacity does not.** Manim fades the source's fill and stroke opacity. The SDK fades the node's `opacity`, its tracks being translation, scale and opacity. A read of `get_fill_opacity()` or `get_stroke_opacity()` is a live read of the paint's `FillOpacity` or `StrokeOpacity` (`mobject/style.py:376`, `:396`), which no fade writes. So an updater reading the source's opacity reads 1.0 on every frame where Manim reads 0.846 and then 0.154.
- **This is not `FadeTransform`'s alone.** `FadeIn` writes only the node's `Opacity` (`sdk_fade_in_reads.out`). A fill-opacity read there gives 1.0 on frames 0–3, where Manim reads 0, 0.154, 0.846, 1.0 (`start_reads.out:2`). `FadeOut` (`fading.py:85`) and the morphs' pair opacity are built the same way.

**The morphs** (`sdk_transform_reads.py` and `.out`; Manim side `start_reads.out:31-36`, `:46-47`):
- **`ReplacementTransform`, `ClockwiseTransform`, `CounterclockwiseTransform`.** Manim morphs the source in place: its centre goes −3 → −2.075 → 2.075 → 3 (on the arc for the turning ones) and its fill 1.0 → 0.923 → 0.577 → 0.5. The SDK draws a morph node in the source's place, and the source's own node has only a `Visible` track. So a read of the source agrees at frame 0 and then holds (−3, 1.0) for the whole play.
- **`TransformFromCopy`.** Manim animates the target in place: at frame 0 it reads the source's shape, centre −3, fill 1.0, white, then morphs to its own. The SDK's target node has only a `Visible` track, so the read holds (3, 0.5, red). This differs at progress 0 too, which makes `TransformFromCopy` a C3b case. It belongs in list 2: its start (the source's shape) sits on the morph node, not on the node the read names.

**What the `Transform` cut must hold** (my recommendation): an updater's read of a handle that an animation draws through another node gives that node's value, not the handle's own. That covers the morph's source and `TransformFromCopy`'s target. A read of paint opacity under a fade gives the paint opacity times the node opacity the fade writes. Until then, each is a named difference stated where the author meets it, or a refusal for a stateful step. Owner: C3 and V5.

**Owed by the `Transform` cut: head 1's plain refusal** (C3's stop rule, 2026-12-12). Head 1 refuses, with no comparison, every stateful read of a morph's source, or of a `TransformFromCopy`'s target, during the play; the replaced source read after its play is refused whether stateful or not. A proof that such a read does not change through the play was built and removed after it failed two reads at high (it admitted a half-faded source's fill, and a source whose centre the alignment moves). The refusal is lifted here, by making the drawn pair readable (`V3`'s `lens.during`) so the read gives what the release's does, and it is lifted deliberately: the cut's acceptance names each of the refusal's cases as built, with its golden. The proof is not rebuilt. Under `frame_clock="manim"` head 1 refuses every updater until this plan's cuts land, so the plain refusal costs the owner's scenes nothing before then; `V10`'s counting pass gives how many of their plays hold such a read.

**After a `ReplacementTransform`** (`after_replacement_reads.out`). The pinned release leaves the source, off the scene, at the target's place and style for the rest of the scene; here the source keeps its own. Head 1 already refuses an updater on that source after the play; a read of it is the new part, and its faithful remedy exists: read the target.

**`TransformMatchingShapes`** (`tms_reads.out`, `sdk_tms_reads.out`). Manim's matched source moves through the play and is restored at its end; the SDK's holds. Both leave the target's members untouched. The unmatched source's centre agrees on every frame; its paint opacity does not, as under any fade.

**Where these go** (C3, 2026-12-12).
- Head 1's Limits name them: a morph's source, `TransformFromCopy`'s target, and paint opacity under a fade, as a docstring commit at its final trunk merge. Whether head 1 also refuses the stateful cases by name is decided on `V10`'s count of the owner's updaters that reach such a mobject, by class.
- The cure for the first two is a use of `V3`'s lens during a play: `lens.during(item, h)`, the node that draws `h` over an item's window, the seventh use in the lens head; the emitter then binds the read piecewise, that node's track inside the window and the handle's own outside it.
- Paint opacity is a head of `V3`'s after the lens: inside a compile, a read of fill or stroke opacity is the paint's times the node opacity of the node and of every ancestor, with the node `during` returns under a morph. The ancestors belong in it because Manim fades a group by writing each member's own opacity.

## C3b's classes, entry by entry

"SDK" means the line claims only what the SDK writes. "Run" means it also claims what Manim reads at progress 0, backed by the named line of `start_reads.out`. Each run line gives the read just before the play and the read at frame 0 (`dt` 0).

| Entry (landed C3b) | Backing |
|---|---|
| `FadeIn`, with `shift`, `scale`, `target_position` | run `:2` (fill 1 → 0 at frame 0), `:3` (centre 0 → −1); `scale` and `target_position` SDK only. See the opacity note in section 2. |
| `Create`, `Uncreate` | run `:5` (width 2 → 0); `:6` (frame 0 is the whole path, the value in force where the trim in force is whole) |
| `DrawBorderThenFill`, `Write`, `Unwrite` | run `:7`, `:8` (width 0, fill 0 at frame 0); `:39` (`Unwrite`: frame 0 whole, as `Uncreate`) |
| `SpiralIn` | run `:9` (member's centre (0,0,0) → (−12,0,0), opacity 0) |
| `ShowIncreasingSubsets`, `ShowSubmobjectsOneByOne` | run `:10`, `:40` (member 1's opacity 1 → 0) |
| `GrowFromPoint`, `GrowFromCenter`, `GrowFromEdge`, `GrowArrow` | run `:12`, `:11`, `:13`, `:14` (width 0, centre at the point, edge or tail) |
| `SpinInFromNothing` | run `:15` |
| `MoveAlongPath` | run `:16` (centre at the path's start) |
| `ShowPassingFlash` | run `:17` (width 0 at frame 0) |
| `Blink` | run `:18` (fill 0.3 → 1.0 at frame 0) |
| `Flash`, `ShowPassingFlashWithThinningStrokeWidth`, `Circumscribe`, `Broadcast` (own nodes) | SDK |
| `FadeOut` | run `:4` (frame 0 is the value in force) |
| `.animate`, with the layout pose sentence | run `:19`; layout sentence SDK |
| `Rotate`, `Rotating` | run `:20`, `:41` |
| `Indicate` | run `:21` |
| `Wiggle` | run `:22` |
| `FocusOn` | SDK (its own dot) |
| `FadeToColor`, `ScaleInPlace`, `ShrinkToCenter` | run `:23` (colour at frame 0 is the value in force), `:24`, `:25` |
| `ApplyPointwiseFunctionToCenter` | run `pinned_unbuildable.out:5` (the pinned constructor raises `TypeError`), reworded below |
| `CyclicReplace`, `Swap` | run `:42`, `:26` |
| `ApplyPointwiseFunction`, `ApplyComplexFunction`, `ApplyMatrix` | run `:27`, `:43`, `:28` (points unmoved at frame 0) |
| `MatrixTransform` | run `pinned_unbuildable.out:3` (no pinned class), reworded below |
| `PhaseFlow` | run `:44` |
| `ApplyWave` | run `:29` (points unmoved at frame 0), reworded below |
| `ReplacementTransform`, `ClockwiseTransform`, `CounterclockwiseTransform` | run `:31-32`, `:35-36`, `:46-47`, reworded below |
| `TransformFromCopy` | run `:33-34`: **the landed claim is wrong**; moved to list 2 below |
| `SpringTo` | run `pinned_unbuildable.out:2` (no pinned class), reworded below |
| `Add` | SDK |
| `ChangeSpeed` | run `:48` (held `FadeIn`'s start at frame 0) |
| `AnimationGroup`, `LaggedStart`, `LaggedStartMap`; `Succession` | run `:49`, `:37`, `:50` (member 1 at its start at frame 0); `:38` (`Succession`'s member 1 at the value in force at frame 0, at its start when reached) |
| "What it reads": a `Succession`'s later member is begun later; every lagged member is at its start | run `:38`; `:37`, `:49`, `:50` |
| List 2, `Homotopy`, `ComplexHomotopy` | run `:30`, `:45` (a homotopy not the identity at t = 0 reads its start at frame 0) |
| List 2, `SmoothedVectorizedHomotopy` | run `pinned_unbuildable.out:4` (the pinned play raises `NameError` before its first frame) |
