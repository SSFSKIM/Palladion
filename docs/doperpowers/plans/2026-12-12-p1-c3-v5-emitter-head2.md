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
4. **A4, boundary call counts** for a stateful updater without `dt`:
   - 2 calls at an ordinary boundary;
   - 3 before a non-static wait;
   - at a static wait, one call at the play's end and one on the next item's first frame, and none between.

   A `dt` updater takes no step in a static wait.
5. **A5, the first call.**
   - At the scene's start, and on the first child after an `AddUpdater`, the first drawn frame shows `fn` applied once with `dt` = 0. That is `(0, 1, 1)`, and mid-scene `(5, 1, 0)` then `(6, 1, 1)`.
   - This removes head 1's named difference "the first write appears one frame after attachment".
   - Where form (3) is forced, frame f0 shows the value before the first call. That is the frame-clock plan's §10 named difference, stated where the author meets it.
6. **A6, live copies, k-fold.** Under a play with live copies, state outside the copies is advanced k times a frame. k comes from the table of live copies, summed over the play's animations and taken in the animation phase's order. Suspension cases 18–20, 26, 27 and 29 hold across their plays, not only within one.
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
  - Remove P4's refusal and its test (appendix). Head 2's cuts replace it.
  - **`Edge.child` now names the flattened root child.** Before part 1 it named the root `Sequential`'s direct child. What in head 1 (d87d13dc) leans on the old meaning, and what the merge carries:
    1. **`python/palladion/animation/updaters.py:2034-2035`, `_refuse_return`.** The remedy reads "Put `AddUpdater(h, fn)` after `{_play(last.on.child)}` at `{_where(last.on.child.site)}`, the child of the scene's root Sequential that brings h back on". With a flattened child, this can name an item inside a nested `Sequential`. An `AddUpdater` placed there is refused by `_placed` (`:1868-1883`), which admits updater items only as direct children of the root `Sequential`, and `_timed` (`:1897`) reads only those.
       - **Adjustment:** pass `_Lists.clock` from the call site (`:1981`) and walk `clock.parent` up from `last.on.child` until the parent is `clock.root`. Name that direct child. This keeps head 1's message for every timeline whose returning play is a direct child, and keeps the remedy buildable.
       - **Test:** `Sequential(Wait(0.5), FadeOut(d), Wait(0.5), Sequential(FadeIn(d), Wait(0.5)), Wait(0.5))` with `d.add_updater(f)` is refused, naming the inner `Sequential` and its line. The remedy as worded, `AddUpdater(d, f)` after that `Sequential`, builds.
    2. **`python/palladion/animation/updaters.py:259-266`, the stand-in `Edge`'s docstring** ("inside the root child `child`"). It applies only when V3's types are absent, which they will not be after the merge. Change it to "the root child as B2 flattens it (`Compiler.root_child`)", or delete the stand-in if V3's `listpresence` is certain on trunk. No test.
    3. **`python/palladion/animation/tests/updater_seams.py:74-103`, `on_lists_as_v3`.** This test double gives every `Edge` the direct root child (`kids = root.items`, then `_plays(child, child)`). The `emitting` fixture (`:106-111`) installs it only where `Compiler.on_lists` is absent, so on a trunk with V3's read it never runs. Delete it with the other seams now on trunk. If it must stay, flatten `kids` through `Sequential`s reached only through `Sequential`s, which is `Compiler.root_child`'s rule. Test: item 1's test runs through V3's real read.
    4. **`python/palladion/animation/tests/test_updater_emit.py:868`, `:936`, `:951`, `:1454`.** These tests build an `Edge` by hand with `root.items[0]` as `child`. Each is a `Wait` leaf, so it is its own flattened root child, and `:868`'s `succ` is a `Succession`, which B2 does not flatten. They need no change.

    Nothing else in head 1 reads `Edge.child`. `_edge_pt` (`:2000-2011`) and `_edge_text` (`:2013-2015`) read `Edge.item` and `Edge.at`, and no code maps a child to its interval through `Edge.child`.
- **C1, declarations** [part 1's pass; P1 and P2, settled].
  - `_declare_steps` on the handle declares each attachment of an updater with a parameter named `dt`. It declares by signature, not body.
  - The window runs from the scene's start or an `AddUpdater` item to a removal item or the scene's end. `_declare_steps` cuts it against `on_lists`, which answers from the declaration pass on (P1).
  - An endpoint at a zero-length child moves to the neighbouring child of positive length (Q4).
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
  - k = 2 at an ordinary boundary and 3 before a non-static wait, traced in sequence in the boundary's last step.
  - At a static wait, the clip before it ends with `fn` once. A clip over the wait has identity steps and a final `fn`, visible on the next item's first frame.
  - **The removal order**, from V10's `boundary_toy.py` and the pinned `scene.py`:
    - the ending play's calls (`finish` → `resume_updating` → `update(0)` at 1376–1378 and `animation.py:225-227`; then `update_mobjects(0)` at 1379–1380) come before the body's statements;
    - the next child's calls (a non-static wait's entry `update_mobjects(0)` at 1316–1318; the first frame's `update_to_time(0)` at 1364–1369 and 1687–1697) come after.
  - So `RemoveUpdater` and `ClearUpdaters` between two children keep the ending child's end calls and lose the next child's first-frame call. `AddUpdater` gets the next child's first-frame call, and on a non-static wait its entry call too.
  - **Render-time form (approved by C3):** the clip over a static wait covers only the wait's last frame interval. Its v[0] is the held value and its one step lands on the next item's first frame, so the node stays on the static path for the rest of the wait. The picture and the samples are the row's.
  - Proves A4.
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
- **C5, the k-fold under live copies** [C2; the table].
  - The table of live copies is data in `animation/`, derived from `live_copies.json` with `is_sq` (true on scene self-calls and on `TransformFromCopy`'s target calls). k is the copies' calls per frame, summed over the play's animations.
  - Case 2's piece inside the play is `fn` traced k times in the animation phase's order. Cases 1 and 3 are unchanged.
  - The Python stepped bake, when it lands, reads the same table.
  - Proves A6, within part 1's guard.
- **C6, `frozen_frame` under the default clock** [part 1's B8; V3 reads the hunk].
  - `True`: every step clip over the wait holds from the wait's first frame to its last.
  - Removes part 1's refusal in the same head (B8).
  - Proves A8.
- **C7, the attach surface's rest** [C3; V10's golden of suspension between plays, which C3 is requesting].
  - `SuspendUpdating(mob)` and `ResumeUpdating(mob)` items: root-only, zero length, named mechanically. They split nothing that `declare_steps` declares, because suspension leaves Manim's list intact.
  - **C3's ruling, from the pinned 0.20.1:** after `m.suspend_updating()` between plays, `m` gets no call through the next wait. `m.resume_updating()` makes exactly one call, at `dt` 0, at its own instant, before the next child's calls. So the step clip holds from the suspension, and the resumption is one `dt` 0 call at the item's instant.
  - A `dt` updater on a suspended object still makes a wait non-static, because Manim's test ignores suspension (the plan's §7).
  - **Bound on main at 9e5139177:** the frame-clock plan's §5, "`SuspendUpdating` and `ResumeUpdating`", and §7's row for it (`mobject.py:1166-1186`, `:1192-1215`, `:933`). The evidence is `suspend_first.out:9-11`.
  - `AddUpdater(..., call_updater=True)` mid-scene: one more `dt` = 0 call at the item's instant, before the next child's first-frame call.

Order: C0 → C1 → C2 → {C3, C4, C5, C6 in any order} → C7. C6 needs only C0 and can land first.

**Moved out (C3's ruling): a named follow-up head, later, with its own architectural read.**
- **Re-entry:** lift head 1's return refusal. State holds while the object is off and resumes on return (cases 36–37). A `dt` holder declares two spans.
- **The forked-number build:** a number on an object or on `self` that a copying play forks becomes per-copy state. That means k clones over the play, with the original holding and the clones dropped at its end. It lifts head 1's "Keep <name> in a ValueTracker" refusal.

## 4. Golden coverage

| Cut | Pinned by | Gaps (nothing pins them) |
|---|---|---|
| C1 | `v10_composed.json` counts (main); `clock.out:158,164` | `dt-off-scene` and `dt-faded-out` are ledger runs (`2026-12-11-p1-c3-frame-clock-runs/clock.py`), not a registered golden. §8 says they are compared; **V10 to register them** |
| C2 | `v10_composed.json` pictures; V1's three engine fixtures; suspension 16–20, 30, 31 across plays | — |
| C3 | suspension 37 (a counter without `dt`, across plays) | **The k = 2 / 3 counts and the static-wait split rest on `boundary.out`. The removal order rests on V10's `boundary_toy.py`, which lands with its pass, unregistered. V10 to register both, including a `RemoveUpdater`, `ClearUpdaters` and `AddUpdater` at a static and a non-static boundary** |
| C4 | every suspension case's frame 0 (form 2); V1's first-child fixtures | **Form (1) mid-scene and form (3)'s conflict case rest on V5's probe `attach_first_frame.out` alone. V10 to register an `AddUpdater` between plays, and one at a boundary where the ending play animates the property** |
| C5 | `live_copies.json` (95 cases, `is_sq`); suspension 18–20, 26, 27, 29 | k-fold across a short member waits for part 2 (G2) |
| C6 | none possible: Palladion's meaning under the default clock | tests only (B8) |
| C7 | V10's golden of suspension between plays, requested by C3 | **No golden for `call_updater=True` mid-scene. V10 to register before C7** |
| Follow-up head | 36, 37, 38 (re-entry) | **The forked number: no case. V10 to register one, for example `m.n += dt` under a `FadeOut` with 3 copies** |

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
