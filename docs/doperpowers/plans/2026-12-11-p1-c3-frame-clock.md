# C3 — `Scene(frame_clock="manim")`: Manim's frame clock for translations (AD5, AD13)

Execution plan for two heads of `V3` (the timeline half). Part 1's head also carries `V1`'s engine fixture and the contract `V5`'s emitter builds on.

**How to read the citations.**
- The plan was read against trunk d20d444e. Every `file:line` is trunk's unless it says otherwise. A `compile.py` or `presence.py` line is given with its function, so the citation survives the twenty-first landing.
- A bare `scene.py`, `animation.py`, `mobject.py`, `cairo_renderer.py` or `rate_functions.py` citation is Manim's: the pinned 0.20.1 that the parity harness uses (`tests/parity/README.md:19-20`).
- The runs are in `docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/`, as pairs `<run>.py` and `<run>.out`, cited below by file name. Each goes through the release's real scene loop (`CairoRenderer`, `dry_run`, frames recorded at `add_frame`), except `counts.py`, which evaluates the two formulas. The runs are evidence, not tests: the goldens and fixtures of section 8 hold what must stay true.

**Markings.** **Binding** marks a contract. **Advisory** marks a mechanism the executor may replace with evidence, reporting the replacement. V3's and V5's answers are quoted as given, under their names (section 11).

## 0. Decisions on one screen

1. **The option is the compile's alone.** `Scene(frame_clock="exact" | "manim")`, default `"exact"`. No engine code and no schema member, in either half. The engine half is fixtures in `V1`'s files.
2. **Root children are Manim's plays and waits.** Each child of positive length of the scene's root `Sequential` takes a fixed length of Manim's count, N_i frames:
   - `len(np.arange(0, R, 1/fps))` for a play, and for a wait that a declared step span covers;
   - `int(d / (1/fps))` for a wait that none covers.

   A child of zero length is no play and no boundary.
3. **Steps are declared before intervals.** The attach surface records each attachment; the compile reads the declarations in a pass of its own before any interval is made. `compiler.frames(child)` gives N_i for every child of positive length, from `_plan` on.
4. **Every leaf's clip spans its root child.** Its rate function takes the unclamped alpha `where(eq(p, 1), 1, p · N_i·T / R_leaf)`, where p is the progress over the child and T = 1/fps. A `Succession`'s members compose from its alpha, as a lagged group's do.
5. **A time-based updater's `dt` is Manim's own** under the option: `j·T − (j−1)·T`, with `j = floor(s.elapsed/s.dt + 0.5)`. It is bit for bit Manim's doubles, not within a bound (Q8).
6. **The compile's freeze stands for Manim's frozen kind only:** an object rebuilt by `always_redraw`, or written through a captured name. An updater that writes its argument is `V5`'s step clip, live under these animations (B7).
7. **Part 1 refuses one set of cases (the guard, section 4).** These are items that end before their root child where what is drawn before the child's end would differ from Manim's. Part 1 builds every other short item. Part 2 removes the guard.
8. **The cut:**
   - **Part 1, beside the lens:** the option, F2, F3 with the declaration pass and `frames`, `static(wait)` from attachment spans, F1, the guard, and `V1`'s fixtures.
   - **Part 2, after the lens:** F4 (freeze and suspension span to the child's end), presence's clean-up at the child's end, and the scene-list model's one play per root child.
   - **In neither part:** membership in the scene's list for `static`. The declared spans carry it (`V5`'s emitter head 1, `V3`'s `Compiler.on_lists`), with no lens (Q7).

## 1. Goal, and what must be true first

**Goal.** A translation of the owner's scenes matches the frames the owner approved in Manim, including where Manim's frame loop departs from true time:
- the zero `dt` on the first frame of each play and wait;
- frame counts that round in floating point;
- a shorter animation held to its play's end;
- static waits.

The engine's own meaning stays true time (the owner's ruling, 2026-12-08; composite `:159`, `:335`). This plan realizes the composite's four bullets at `:160-163`, which PR #76's residue named F1–F4:

| | Content (PR #76's residue, as V3 gave it) | Part |
|---|---|---|
| F1 | Every leaf of a root child plays on Manim's alpha min(1, k/(fps·R)), finishing at the child's end | 1 (alpha as B4) |
| F2 | Elastic lengths, `.at`, `.until` and narration are refused under the option | 1 |
| F3 | Wait counts come through a hook by which an attachment declares that it steps with time | 1 |
| F4 | Released clips and freezes last to the root child's end under the option, and to the animation's own interval under exact | 2 |

**First:**
- PR #284 (the step clip, `V1`) is on trunk, for part 1's fixtures and for `V5`'s forms.
- The lens head (`docs/doperpowers/plans/2026-12-11-p1-c3-v3-lens.md`) is on trunk, for part 2.
- Part 1 rides beside the lens and does not wait for it.
- **For `V5`'s stepped forms (not for part 1):** `compiler.stepped(node, prop)`, `V3`'s, by which the emitter marks a stepped property before `freeze_unwritten` runs, so the freeze skips it and the split around the suspender spans is the freeze (V3's answer to Q9). It is a prerequisite of form (2) in section 5, and the default clock needs it as much as the option does. C3's choice: it rides on branch `c3/v3-suspenders`, as one more commit of `V3`'s, with its own read.

## 2. Binding contracts

- **B1. Nothing changes without the option, and no member is added.** Every scene that does not name the option builds to the bytes it built to before. No schema member comes from either half.
  - *Reason:* the option exists for translations only (composite `:159`: "The option is the compile's alone: no engine or schema member").
  - The engine half needs nothing new. A step clip's progress is exactly 1 at sample N and below 1 before it (step-clip plan `:179`). The frame period is parameter n+2 (step-clip plan `:8`). Each root child's length is a build constant under F2. Adjacent clips chain, because a clip's s_0 is the clip before's v[N].
- **B2. Root children and their counts.**
  - **Children and R.** The children are the root `Sequential`'s children; a root that is not a `Sequential` is one child.
    - A `Sequential` reached only through `Sequential`s from the root is plays in sequence: it is flattened into root children. Flattening never takes a `Succession`, which is an `AnimationGroup` and never a `Sequential` (`python/palladion/timeline/composition.py:319`; V3 checked).
    - A play's R is Manim's: the largest run time among its direct animations (`scene.py:1143`), raised to one frame where shorter (`scene.py:1100-1126`).
    - A wait's R is its duration, raised to one frame where shorter in the same way: `Scene.wait` passes its duration through `validate_run_time` (`scene.py:1236`). So whether a child has positive length never depends on a span.
  - **Counts.** N_i = `len(np.arange(0, R, 1/fps))` for a play and for a covered wait (`scene.py:1088`). N_i = `int(d / (1/fps))` for an uncovered wait (`cairo_renderer.py:199-211`). Both use `fps` as the float Manim's config would hold.
  - **Length.** A child of positive length takes N_i whole frames. A child of zero length takes no frame, is not a boundary, and gets no count.
  - *Reason:* a translation's frame indices are then Manim's, so a registered frame (registration ledger `:61`) is the same frame in both. Manim raises on a play of zero run time, and `add` makes no boundary (`instant.out:9-12`).
- **B3. Declarations exist before intervals; what a span means; `frames`.**
  - **What a span is.** A `declare_steps(node, span)` span runs while the holder is in the scene's family: the interval of `Compiler.on_lists(handle)` that the author's attachment window meets, cut to that window. The window runs between the timeline positions the attach surface records for the attachment and for the removal, or the scene's end; a window that meets no interval declares nothing, and one that meets two is refused (the holder returns). The cut is made inside the declaration pass, from `on_lists` asked there (below, **When**). Where the model stopped, an interval open at the stop runs to the removal or the scene's end, and a handle not yet on the lists at the stop is the emitter's refusal (section 10, "Membership past a stop"). An endpoint at a child of zero length moves to the next or the previous child of positive length (Q4). Suspension inside a span, by an animation or by `suspend_updating()`, neither ends nor splits it. Only an updater with a parameter named `dt` declares a span.
  - **Where an attachment sits on the timeline** (C3's ruling on `V5`'s fork; names as in `docs/doperpowers/plans/2026-12-05-p1-c3-v5-animations.md`):
    - A handle call (`mob.add_updater(fn)` and the other four) is the state at the scene's start, as every handle method is.
    - An attachment or removal during the scene is a zero-length timeline item in `V5`'s `animation/`, named mechanically from Manim's method: `AddUpdater(mob, fn)`, `RemoveUpdater(mob, fn)`, `ClearUpdaters(mob)`, and later `SuspendUpdating` and `ResumeUpdating`.
    - In these heads such an item stands only as a direct child of the scene's root `Sequential`, between two plays. Elsewhere it is refused with one remedy.
    - So a span starts at the scene's start or at an `AddUpdater` item, and ends at a removal item or at the scene's end. V3's Q4 answer on zero-length root children covers exactly these items.
  - **When.** All declarations exist before the compile makes its first interval. `Compiler.on_lists` and `Compiler.model_reached` answer from the declaration pass on: the scene-list model reads the timeline tree, the authored handles and flags (the lens's contract 6) and the scene's frame, never an interval. `compiler.items` and `places` exist from the compiler's construction. The model's one read of the intervals, `listpresence._together`'s test that a `Parallel` parent has one, is replaced by the tree test it stands for, and both reads' guards move from "after the intervals" to "from the declaration pass on". The model's verdicts cannot depend on the declarations: a timed `Par`'s windows already take a length that is not whole frames as both its frames (`scenelist._frames`), and a static wait differs from a non-static one by at most one frame. `_check_on_lists` keeps comparing every early answer with presence's later run.
  - **The span's form** (settled 2026-12-12 between part 1's executor, `V5` as the caller and `V3` as the owner of `on_lists`). `declare_steps(node, (start, end))`: each end is a root child, as B2 flattens the root, and both ends are covered; `end=None` is the scene's end.
    - Q4's move is applied inside `declare_steps` and nowhere else: a start on a child of zero length moves to the next child of positive length, an end to the previous one. The caller passes the root child `on_lists` gives it and moves nothing.
    - A span that is empty after the move declares nothing and does not raise (an `AddUpdater` and a `RemoveUpdater` with no child of positive length between them: Manim calls such an updater at boundaries alone).
    - One span has one form: a span to the scene's end written with `None` and the same span written with the last child compare equal.
    - *The caller's mapping from an `on_lists` edge* (`V3`'s rule): an end maps to `Edge.child`, covered, read by time and not by the edge's `at`, which belongs to an item that is often nested. The two exceptions are an `on` at the child's end time, which starts at the next child, and an `off` at the child's begin time, which ends at the previous one. An `off` of `STOPPED` is `end=None`. An edge strictly inside a child covers that child: exact for `static`, since a wait has no edge inside it, and for a step only while G2 refuses a declared step on a node that a short item suspends or writes, which part 2 settles.
    - *`Compiler.child_bound(edge) -> "begin" | "end" | None`* (`V3`'s contract, 2026-12-12; built by part 1, whose `root_child` and `frames` are its inputs; the caller's mapping reads it and nothing else). It says whether the edge's instant is its root child's start or its end in every solve; `None` is inside the child or not decidable before the solve, and the span then covers the child. It reads the tree, fixed lengths and the frame rate, never the solve, so it answers from the declaration pass on. Only an `on` at "end" and an `off` at "begin" move a span off `Edge.child`, so `None` costs at most one extra child.
      - At both clocks: the root's own begin edge is "begin"; the begin or end of a play that is the whole child (a leaf, a group, a `Succession`, or a `Parallel` child that `_together` returns) is "begin" or "end"; a play on a `Parallel` branch below the child, with no `.at` or `.until` on it or on its path, is "begin" at its begin; a `Succession` member's set-up is "begin" for member 0 and `None` for every later member; a root child of zero length is "begin", and Q4's move places it.
      - Under the option every branch is a fixed length beginning at the child's start (F2's refusals), so a branch play's end is "end" exactly when the branch's frames equal the child's, and inside the child otherwise. Under the default clock a branch's end that is not the whole child is `None`: the solve can stretch or pin it.
      - It follows the scene-list model as part 1 leaves it, where a `Parallel`'s leaves of different lengths are plays of their own; part 2's one play per root child changes the model and this read with it.
  - **Counts.** `compiler.frames(child) -> int` answers N_i for every root child of positive length, from `_plan` on.
  - **Root children and their frames.** `Compiler.root_child(item) -> Item` gives the root child, as B2 flattens the root, that holds `item` (as played): it walks `places` upward until the parent is the root or a `Sequential` reached only through `Sequential`s from it. `on_lists`' `Edge.child` is this child, changed in the same commit from today's `_root_child` (the root `Sequential`'s direct child), so one child has one identity in every `Edge`. `Compiler.first_frame(child) -> int` is the sum of `frames(c)` over the root children before `child` (a child of zero length takes none). It answers under the option alone, where F2 makes every child a fixed length; under the default clock the solve places the children, and it raises by name. `Compiler.frame_clock` returns the scene's option, `"exact"` or `"manim"` (decision 1), for `V5`'s forms.
  - **Static.** `static(wait)` returns the wait's `frozen_frame` where that is not None (Manim's argument with Manim's meaning, `animation.py:620`; `clock.out:165`), and otherwise is true iff no declared span covers the wait. `frames(child)` follows from it.
    - `frozen_frame` on a wait that is not a root child (one played beside other animations) is accepted and has no effect, as in the pinned release: there the play takes the same frames and calls the same updaters with `True`, `False` or nothing (`frozen_in_group.out`). It is not refused (C3's ruling, 2026-12-12): the option is Manim's clock, a play Manim draws must build to the same frames, and no frame differs. `Wait`'s docstring says where the argument takes effect.
    - Its inputs are the time-based updaters' declared spans, scene-level updaters and `frozen_frame`. It needs nothing from the lens: membership in the scene's family is in the spans (Q7).
    - `always_redraw` never bears on `static`. Its updater has no `dt` (Manim's `animation/updaters/mobject_update_utils.py:105`, `mob.add_updater(lambda _: mob.become(func()))`), so it bears only on B7's freeze kinds.
  - *Reason:* a wait's length depends on the declarations and is fixed when `beat` makes its interval (`compile.py:361-374`, `beat`, called from `item(root)` at `:290` in `compile`), so `_hooks("_plan")` (`:302`, `compile`) is too late. Manim's static test reads the updater list, which suspension leaves intact (`scene.py:407-434`, `mobject.py:966-982`; `clock.out:159`). It counts only `dt`-named updaters (`clock.out:161`). V3's Q2 answer and V3's and V5's Q3 answers agree. The mechanism (a pass modelled on `_settle_forms`) is advisory.
- **B4. F1's alpha, the end value, and a `Succession`.**
  - **The clip.** A play's own leaf's clip, and a lagged group's member's, spans its root child. On the child's frames its rate function is evaluated at `alpha = where(eq(p, 1), 1, p · N_i·T / R_leaf)`, unclamped. p is the clip's progress over the child; N_i·T is the child's length in seconds, not the play's authored R.
  - **The end value is Manim's `finish()`.** That is `Change.finish` where a class has one (`python/palladion/timeline/animation.py:242-245`, "the clip ends on it"), and the value at alpha 1 otherwise. The `eq(p, 1)` term is on a leaf's alpha only, never on a group's alpha. Manim's `AnimationGroup.finish` finishes each member at its own end, whatever the group's rate function (Manim's `animation/composition.py:102-108`), and the default clock already carries that as `Change.finish`.
  - **Groups.** A lagged group's members compose on the group's clock as today (`Clock`, `compile.py:60-97`). A `Succession` composes the same way, from its own alpha so computed:
    - its time is `tau = rate(alpha) · total`;
    - member m is active from the first child frame where tau reaches the end of the member before it, and is finished from then on;
    - the active member's alpha is `(tau − start_m) / R_m`.

    The `Succession`'s own whole-frame clock (`succession`, `compile.py:392`) is not used under the option. `succession()` builds the member windows with `g.clock(f)` and `beat(a, length=frames)` (`compile.py:411`, `succession`). Under the option their bounds come from F1's alpha over N_i (V3 checked).
  - **A `Succession` member's interval and clip** are its composed window on the child's frames, from its hand-off frame to the next. Manim's `Succession.next_animation` finishes the active member and begins the next at the hand-off (Manim's `animation/composition.py:264-284`, `update_active_animation` and `next_animation`). So a member captures its start there, and its object resumes there.
    - That window is the member's own interval for G1–G3.
    - Members that are not last are outside F4.
  - *Reason, the clamp:* Manim evaluates a short leaf at alpha > 1 (`scene.py:1693-1694`). Its library rate functions clamp there (`rate_functions.py:124-147`). `palladion.rate` ports the decorators with Manim's semantics (V3's Q1 answer). An author's undecorated function overshoots in Manim and does here.
  - *Reason, the end:* Manim's `finish()` interpolates at alpha 1 after the loop (`scene.py:1376-1378`). So the next play's first frame shows f(1), which the `eq(p, 1)` term gives as the clip's end value (AD7).
  - *Reason, the length:* with the authored R in place of N_i·T, the frames are wrong wherever R is not whole frames (`snap.out:4`, `:8`).
  - *Reason, the `Succession`:* Manim's `Succession` is an `AnimationGroup` with lag ratio 1 inside one play, so its members' alphas derive from the group's. In a play of 0.25 s (8 frames), the composition reproduces every frame under a linear and a smooth group rate function. Composing on the group's own 8 whole frames misses by up to 0.15 (`succession.out:4`, `:6`, `:10`, `:12`).
  - It is the step clip's own `eq(progress, 1)` device. No mechanism is added.
- **B5. The guard of part 1** is section 4. Each refusal states the facts and one thing to do, with a test that applies it as worded and builds. Part 2 removes each one, and part 2's acceptance shows the refused scenes building to Manim's frames.
- **B6. The engine guarantee that `V5` writes against** (pinned by `V1`'s fixtures, part 1). Over adjacent whole-frame step clips:
  - `eq(s.progress, 1)` holds at sample N and at no earlier sample;
  - each clip starts from the one before's v[N];
  - the frame period `s.dt` is the correctly rounded 1/fps (FrameGrid::seconds of the Flick period, 23520000.0/705600000.0 at 30 fps, the same double as Python's `1.0/30`), and the build's arithmetic has contraction off (`cmake/Palladion.cmake`: `-ffp-contract=off -fno-fast-math`, root I3), so `j·T − (j−1)·T` evaluates in the bake to the same double as numpy's `np.arange` difference. Pinned on every host the gate builds for by `StepBake.ManimFrameClockBitIdenticalOverALongRun`, whose digests change, and the test fails by name, under a fused multiply-add or a different rounding of `elapsed/T` or of `j·T`. The linux (x86-64) half is run by the gate's unit job with part 1's head.

  The forms in section 5 are `V5`'s to write.
- **B7. What the compile's freeze stands for.** An expression follow stands for Manim's frozen kind: an object rebuilt by `always_redraw`, or written through a captured name. F4 is bound to that kind. An updater that writes its argument is `V5`'s step clip, live under these animations, and F4 freezes nothing of it.
  - *Reason:* in Manim, an updater that writes its argument follows its tracker at every frame of the play, during the short leaf and after it. A captured-name writer and `always_redraw` stay at their start value through every frame of the play, and jump to the followed value on the first frame after it (`kinds.out:1-9`, for `Indicate`, `Rotate` and `.animate.set_opacity`). This is AD7's and AD13's own distinction between the frozen and the live kinds.
  - Under `Rotate` the live kind also carries the animation's own arc between two live copies (`kinds.out:4`), as AD7's live case says.
  - A live-kind follower written as an expression follow is section 10's.

- **B8. `frozen_frame` is never accepted and ignored** (binding). Under either clock the argument means something or is refused; there is no silent case. *C3's ruling, Q11.*
  - **Under the option:** it feeds `static(wait)`, and so the wait's count and its boundary call counts (B3, section 5).
  - **Under the default clock, in part 1:** the compile refuses `Wait(frozen_frame=True|False)`, beside F2's refusals, where the option is known. A `Wait` does not know its scene's clock, so the refusal cannot sit in `Wait.__init__`.
    - Message: "`Wait(frozen_frame=...)` takes effect only under Manim's frame clock; this scene uses the default clock."
    - Remedy: "Set `Scene(frame_clock=\"manim\")`."
    - A test applies the remedy and builds (V3's half of Q11).
  - **Then `V5`'s first emitter head after part 1** gives the argument its meaning under the default clock and removes that refusal in the same head, with `V3` reading the hunk. `V5`'s interim emitter refusal is not built: part 1's fires first, in one place.
    - `True` means no updater steps through the wait: every step clip over it holds its value from the wait's first frame to its last. `False` and `None` mean the default clock's own stepping (V5's half of Q11).
    - That head reads `frozen_frame` from part 1's `Wait`, so it always lands second.
  - *Reason for one refusal in the compile:* one refusal, in one place, covers every scene, including one with no updater, which would otherwise accept the argument with nothing to show for it.

## 3. V3's leave limits (in V3's words)

> "(a) Any output of the default clock: every scene without the option stays byte-identical, by test_supported_bytes, the 779 base outcomes, stage A's census verdicts and the whole suite.
> (b) The option is the compile's alone: no schema member from the timeline half (the engine half's own, if any, go through the schema owner as usual).
> (c) The public reads' signatures and meanings under exact (`before`, `writers`, `held`, `clock`, `suspenders`, `Clock`); under the option a changed meaning is written into the docstring.
> (d) The scene-list model (scenelist.py, owners.py, listpresence.py) and stage A's verdicts are not touched unless the case is brought to V3 first.
> (e) The lens's contracts, once they land: hook order (authored preorder), and no new raw family read inside a compile (its lasting check names one).
> (f) Each F2 refusal states the facts and one thing to do, with a test that applies it as worded and builds.
> (g) No new private read of core (test_core_privates)."

Where this plan strains them:
- **(d).** Part 2's one play per root child changes `from_timeline` (`scenelist.py:2184-2205`), which today splits a `Parallel`'s leaves of different lengths into plays of their own. Under the option the model's clean-up must follow F4, and stage A's presence (`listpresence.py`) with it. The case goes to V3 before any hunk.
- **(e), the declaration pass.** It walks the reachable handles before `item(root)`, with no item in context. Under the lens's contract 7, every such family read goes through `authoring(handle, use)`, whose list of uses is closed at five. The pass is a sixth use: `declare`, the frame clock's step declarations, before intervals. Whichever of the lens head and part 1 lands second adds it to the lens's list and to its lasting check's allow-list.

## 4. The guard (part 1)

**What part 1 hands `released`, binding for part 1.** Once F1 makes a leaf's clip span its root child, part 1 still hands `released(node, prop, interval)` (`compile.py:707`, `released`) the leaf's **own** interval. Part 1 does not touch `released`, `freeze_unwritten` (`:795`, `freeze_unwritten`) or the suspending list (`:1491`, `emit_leaves`). *Reason:* G1 refuses every case in which the choice would change a frame. (c) keeps the read's meaning under exact. F4 moves all three together in part 2.

**Which items it applies to.** Under the option, an item of a root child whose own interval, as the compile holds it, ends before the child's end is refused **only** where one of the following holds. That covers a leaf, a lagged group that is not the whole child, and a member whose freeze or clean-up is its own. Every other short item builds, so F1's clamp is accepted in part 1 by `ShortMemberInAPlay`.

| # | Refused where | Why the picture would differ from Manim's between the item's end and the child's end | Coarse sufficient test (allowed: nothing builds under the option today) |
|---|---|---|---|
| G1 | A node the item suspends, or whose followed property it writes, has a followed property that the compile freezes or releases for that item | Manim keeps an object rebuilt by `always_redraw`, or written through a captured name, frozen until the play ends (Manim's `scene.py:1376-1378`, `animation.py:216-226`; `kinds.out:2-3`), the kind an expression follow stands for (B7). Here a released clip on the child's span would hold the written properties, while `freeze_unwritten` lets the unwritten ones follow again at the item's end: a half-frozen object that neither clock draws | Any node in `compiler.suspended(item)` (`compile.py:693`, `suspended`), or written by the item, with `_followed(n)` non-empty (`compile.py:1661`, `_followed`; `z_index` aside, as the freeze does) |
| G2 | Any declared step on a node the item suspends or writes, or on that node's family: a `declare_steps` span over the child, or a property declared through `Compiler.stepped` | Manim's frozen object resumes at the play's end; a live copy's updater runs to the play's end (`membership.out:1`: 46 calls in a 15-frame play under `FadeOut`, 3 a frame and 1 at the end). `V5`'s split and k-fold read the suspension's clustered spans (`Compiler.suspension_spans(node, prop=None)`, made by the freeze's own clustering, and `Compiler.live`, on `c3/v3-suspenders`), which are the item's own in part 1 | Any declared span over the child, or any `stepped` property, on a node of `suspended(item)`, on a node the item writes, or below either |
| G3 | A clean-up that can change a frame before the child's end: the item removes, introduces at its end, or places at its end, a node that draws something at the item's end | Presence acts at the item's own end (`presence.py:96-125`, `_walk_presence`, `cleanup or iv`), and Manim at the play's (`scene.py:1376-1378`). A remover still visible at its end vanishes early, and an end introduction changes paint order early | Non-empty `introduces_at_end` or `places_at_end`, or non-empty `removes` (`python/palladion/timeline/animation.py:335-364`) where `_ends_invisible()` is False. See the exemption below |

**G3's exemption: `Animation._ends_invisible(self) -> bool`.**
- The default is False, beside `removes` and `introduces_at_end` in `python/palladion/timeline/animation.py`: a few lines, `V3`'s.
- It is True only where the class draws nothing at its end by construction **and** this instance's rate function ends there: `rate_func(1) == 1` evaluated as a number, and not under `reverse_rate_function`.
- Part 1's head sets the override on the fade-out classes in `python/palladion/animation/fading.py` (`V5`'s file) whose end state is invisible by construction (opacity 0), by `V5`'s written leave. The hunk is that override alone and keeps the condition above. `V5` reads it before the slot request.
- A plain class mark would be unsound. `FadeOut(x, rate_func=there_and_back)` ends where it began, fully visible, and would vanish early.
- Without an override, G3 refuses as written.

**The message.** Each refusal states the facts:
- what differs, as in the table;
- `<animation>` lasts `<R_leaf>` s and its play `<R>` s (`<N_i>` frames);
- Manim keeps `<object>`, rebuilt by `always_redraw` or written through a captured name, frozen until the play ends (G1), or runs its updater to the play's end (G2), or keeps it on screen to the play's end (G3);
- taking the remedy changes the animation's length, so its frames move.

Then the one thing to do: "Give `<animation>` its play's run time, `run_time=<R>`." There is no second remedy. The test applies the remedy as worded to the refused scene and builds it.

*Advisory, G2's timing:* G2 reads `stepped`, which is open from `_plan` until the freeze is planned, and a late call raises. So G2 runs once declarations are closed: at the freeze's plan or after it, not at `_plan`'s start.

*Advisory:* the exact tests may exempt a lagged group's member whose freeze and clean-up already run to its group's end where the group spans the child (`_spans`, `compile.py:776`). The coarse test may refuse it.

## 5. The engine half, the forms, and the boundary rows

**`V1`'s fixtures (part 1, `V1`'s files).** They are in `cpp/eval/tests/step_bake_test.cpp` (1e96da8b, efda982d, 10ace8af on `c3/v1-clock-fixture`): they pass, and stay unpushed until part 1's head.
- **`StepBake.ProgressIsOneAtTheLastSampleOnly`.** Progress is bit-equal to 1 at sample N and below 1 before it. It covers lengths from 1 to 108,001 frames, at 24, 30 and 60 fps, with clips that start off frame 0.
- **`StepBake.ManimFrameClockAcrossPlayWaitPlay`.** Three adjacent 15-frame children at 30 fps, stepped by `v + dt_m` (the form below). The bake is bit-identical to Manim's own doubles at all 45 frames (`clock_hex.out`; efda982d, where the constant period differs at 22 of them, which the test asserts).
- **`StepBake.ManimFrameClockBitIdenticalOverALongRun`** (10ace8af on `c3/v1-clock-fixture`, unpushed). This is drift.py's scene: 18,026 frames in children of 15, 15, 15, 6000, 3002 and 8979.
  - Each frame's dt and the accumulated sum equal Manim 0.20.1's doubles bit for bit: SHA-256 of each sequence against `drift_hex.out`, with 15 spot values.
  - A timer counting whole seconds crossed fires on Manim's frame at all 600 seconds under the form. Under a constant period it fires on another frame at exactly 313, which the test asserts as the reason the form exists.
  - On a mismatch it names the first differing frame with both hex values, located by the `np.arange` rule (t_q = fl(q·T)). The digest, not the rule, is the reference.

**The forms**, `V5`'s, advisory. T = 1/fps, and there is one clip per root child of positive length.
- **Manim's dt, zero at the last step:** `dt_m = where(eq(s.progress, 1), 0, j·T − (j − 1)·T)`, with `T = s.dt` and `j = floor(s.elapsed / s.dt + 0.5)`.
  - The clip's last sample is the next child's first frame, where Manim's `dt` is 0 (`scene.py:1310`, `:1688`).
  - Every other step is Manim's own `t_j − t_{j−1}` over `np.arange`'s times (`scene.py:1088`, `:1688`), bit for bit.
  - A constant `s.dt` would drift from Manim's sum by a few ulp, and a whole-second threshold would then fire a frame apart at 313 of 600 seconds (`drift.out:11`).
- **Time since attach:** `off_i + s.elapsed − where(eq(s.progress, 1), s.dt, 0)`, with off_i = Σ over earlier covered children of (N_j − 1)·T. Exact as the engine's elapsed time.
- **Closed form of elapsed time:** `current + rate · min(elapsed, L_i − T)`. L_i − T is computed as `(N_i − 1)·F / 705600000` from integer Flicks, the same double the engine computes (`cpp/eval/include/palladion/eval/time.h:44`, used at `cpp/eval/src/scene.cpp:1338`). It holds flat over the last frame interval.
- **Which form reproduces an accumulator.** "Time since attach" and the closed form are exact as the engine's elapsed time. Against an updater that accumulates Manim's dt they agree only within the bound in section 10's record line. So an emitter reproducing an accumulator writes the stepped form above, not these.
- **The scene clock is not zero-stepped.** Manim's `renderer.time` at frame k is k/30 (`clock.out:50-58`, third column), so `expr.time()` stays true time under the option.

**Boundary rows.** The static-wait row lands in the step-clip plan's table at `:191` in the same commit.

| Case | Form on the timeline | Manim |
|---|---|---|
| The first child of a span (the scene's first play, or the first play after attachment); `V5`'s emitter head 2's, under the option | Core: the value in force at the span's first frame carries `fn` applied once, with no schema member (B1 stands). A `StepClip` has no authored start (`cpp/ir/schema/package.fbs:786-789`); v[0] is the value in force (`step_bake.cpp`, `run.prev = start_of`). `V5`'s forms: **(1) Mid-scene:** the span's first clip starts one frame early, at f0 − 1. Its sample 1, at f0, is `fn` applied once with `dt` = 0; f0 − 1 shows the unstepped value (Manim's `(5, 1, 0)`). **(2) At t = 0:** the property's base is `fn` traced once over its authored value, with `dt` = 0; where `fn` reads other nodes, the reads stay live in the base expression. The engine supports this: a clip with no predecessor starts from the base value at its start, with the base's live reads taken in state 2 there (`captures.cpp:293-299`, `ClipGraph::plan` Start; `:912-922`, `make_start`), and nothing refuses a reading base under a step clip (`tracks.cpp:607-628`). It needs `compiler.stepped` first (section 1; V3's Q9 answer). **(3) Fallback, only where (1) meets `PROPERTY_CONFLICT`** (another clip writes the property on frame f0 − 1): the span's first step applies `fn` twice, the first time with `dt` = 0, traced as `where(lt(s.elapsed, 1.5 · s.dt), fn(fn(v, 0), dt), fn(v, dt))`. Frame f0 then shows the value before the first call: a one-frame named difference (section 10), stated where the author meets it. `V5` takes this over a refusal, because the conflict case (a play animating the property and ending at f0) is ordinary | One call with `dt` = 0 before the first frame is written. V5's probe, `attach_first_frame.out:1-2`: `(0, 1, 1)` at the scene's start, and mid-scene `(5, 1, 0)` then `(6, 1, 1)`. Also `boundary.out:1`'s `(0, 1, 1)` |
| A play, or a non-static wait, after a play | A time-based updater: the zero last step. A stateful updater without `dt`: its last step applies `fn` k times, 2 at an ordinary boundary and 3 before a non-static wait | `dt` = 0 on the first frame (`scene.py:1310`, `:1688`), plus `update_mobjects(0)` at each play's end (`:1379-1380`) and at a non-static wait's start (`:1316-1318`): `clock.out:154`; `boundary.out:2`, `(6, 1, 3)` and `(12, 1, 2)` |
| A static wait | A time-based (`dt`) updater takes no step there: the gap holds `v[N]`, and the next clip starts from it. A stateful updater without `dt` keeps its two boundary calls, split by the wait. The clip before the wait ends with `fn` applied once, visible through the wait. A clip over the wait, whose other steps are identity, ends with `fn` applied once, visible on the next item's first frame | No time-based updater runs (`Scene.should_update_mobjects` counts only `dt` updaters, `scene.py:407-434`): no clip for it. A stateful updater without `dt` is still called once at the play's end and once on the next item's first frame, and not between (`boundary.out:1`) |

**Why the clip over the static wait exists.** v[0] is a clip's start value, and no step can show on a clip's own first frame. So a call seen on the next item's first frame must be the last step of a clip that ends there.

**Form (2) where the first play suspends the object** (C3's ruling, 2026-12-12, on `V5`'s plan for its head 2). Form (2) does not fold the first call into the base of an object that the scene's first play suspends. The pinned release calls no updater of a suspended object during the play, frame 0 included: only its copies' updaters run (three a frame under `.animate`), and the object's own first calls are the two with `dt` = 0 at the play's end (`suspend_first.out:1-8`). So that object's base stays its authored value, and its first calls are the play's end's, as the boundary rows give them.

**`SuspendUpdating` and `ResumeUpdating`** (C3's ruling, same date; `V5`'s head 2 builds them once `V10` has registered the case). Each item does at its instant what the release's method does. After `suspend_updating()` the object's updaters are not called, through plays and waits alike, so its step clip holds its value from the item on; a `dt` updater on it still makes a wait non-static, since Manim's test ignores suspension (section 7). `resume_updating()` calls the object's updaters once with `dt` = 0 at the item's instant, before the next child's own calls (`suspend_first.out:9-11`). Neither item ends or splits a declared span (B3).

## 6. Items, by part

| Item | Part | Owner |
|---|---|---|
| `Scene(frame_clock=...)` in `Scene.__init__` (`python/palladion/timeline/scene.py:53`); `"exact"` default; any other value refused | 1 | `V3` |
| F2: elastic lengths, `.at`, `.until`, narration clips and speech assets refused under the option, naming it. A length from a sound mark's handle is a build constant and passes (composite `:163`) | 1 | `V3` |
| F2's fifth refusal: a `Sequential` below a `Parallel` or a group, since its later items begin after the child does and F1's alpha has no meaning there. A `Sequential` reached only through `Sequential`s from the root is flattened into root children (B2), not refused. Remedy, one: "Write it as `Succession(<items>)`." *Reason:* a `Sequential` inside a play is Manim's `Succession` there, and lifting its items to the root would take them out of the play they run beside. It rests on B4's `Succession` rule (`succession.out`). The test applies the remedy to the refused scene and builds. A `Parallel` nested inside a root child is **not** refused: its leaves all begin at the child's start, as a Manim play's animations do, and anything in it that would not (`.at`, a hold) is F2's already | 1 | `V3` |
| B2's counts, and the fixed length of each root child | 1 | `V3` |
| B3: the declaration pass before `item(root)` (the lens's sixth use, `declare`), `declare_steps`, `frames`, `static` | 1 | `V3` (the pass and the reads); `V5` (the attach surface's records, `_declare_steps`) |
| B3's reads for `V5`'s forms and k-fold: `Compiler.root_child(item)`, `Compiler.first_frame(child)` (raising by name under the default clock), `Compiler.frame_clock`; `on_lists`' `Edge.child` moved to the flattened root child; `on_lists` and `model_reached` served from the declaration pass on, with `_together`'s interval test replaced by its tree test | 1 | `V3` |
| B4: F1's alpha in the leaf's clips (`item`, `leaf`, `beat`, `succession`, `lagged_with_branches`, the progress map in `change` and `tween`) | 1 | `V3` |
| The guard G1–G3 and its tests; `Animation._ends_invisible` and its override on the fade-out classes (G3) | 1 | `V3`; the override in `V5`'s `fading.py`, by `V5`'s written leave |
| `Wait(run_time=1.0, *, frozen_frame: bool \| None = None, key=None)`: Manim's argument with Manim's meaning; `static(wait)` returns it where it is not None and the span test otherwise, and `frames(child)` follows (V3's Q10 items 1, 2 and 4). Under the default clock, the compile's refusal of B8 (C3's ruling, Q11) | 1 | `V3` |
| The raise rows for `wait_until`, `pause` and `stop_condition` (the last sits in the `Wait` row's text, `compat/table.py:462`) name what a translation writes under the option, in place of the elastic `Hold()` F2 refuses there. Each row's text says the form applies under the option, with one remedy per row. **R in closed form, with no read-back:** a measured non-static run of F frames (`wait_until`, or a wait with a `stop_condition`, which Manim forces non-static) writes `Wait((F − 0.5) / fps, frozen_frame=False)`. `pause` is not measured: `pause(d)` is `wait(d, frozen_frame=True)` with the author's d, so its row writes `Wait(d, frozen_frame=True)`, whose count is Manim's by construction. (F + 0.5)/fps applies only if a static translation of a measured length is ever needed. R = F/fps is not enough: at 30 fps it misses F in 8,831 of F ≤ 108,000 forced non-static (`lengths.out`). Within V3's leave: only these three rows, regenerated with `python/palladion/compat/regen.py`, `table.py`'s diff limited to them; `V3` reads the hunks before the slot | 1 | part 1's executor, by `V3`'s leave |
| `V1`'s engine fixtures | 1 | `V1` |
| F4: freeze and suspension to the child's end, for the frozen kind (B7) and for a play's own leaves and lagged members, not a `Succession`'s members that are not last (`released`, `freeze_unwritten`, the suspension span; `Compiler.suspenders` on `c3/v3-suspenders` documents the animation's own interval under exact) | 2 | `V3` |
| Presence's clean-up at the child's end (`_walk_presence`'s `cleanup`) | 2 | `V3` |
| The scene-list model: one play per root child under the option, with stage A's presence (constraint (d): the case to V3 before any hunk) | 2 | `V3` |
| Membership in the scene's list for `static`: carried by the declared spans (`V5`'s emitter, `V3`'s `on_lists`; Q7) | neither | `V5`'s emitter head 1; `V3`'s read |
| The guard removed | 2 | `V3` |

*V3's fact, for G3 and presence:* a `Succession`'s remover member leaves at the `Succession`'s clean-up, the play's end, not at the hand-off.

## 7. Manim behaviours relied on

Each run file is in `docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/`.

| Behaviour | Source (0.20.1) | Evidence |
|---|---|---|
| `dt` = 0 on the first frame of each play and non-static wait; 1/30 afterwards | `scene.py:1310`, `:1688-1689`, `:1368-1369` | `clock.out:5`, `:8`, `:50`, `:53-57`, `:103` |
| Extra `dt` = 0 calls: at each play's end, and at a non-static wait's start | `scene.py:1379-1380`; `:1316-1318` | `clock.out:154` (3 before the wait, 2 after) |
| Accumulated `dt` = (k − i)/30 up to the drift of section 10; scene clock = k/30 | `scene.py:1688`; `cairo_renderer.py:196` | `clock.out:152-153`; `:50-58`; `drift.out` |
| `dt` is t − last_t over `np.arange`'s times, not a constant: 15 distinct nonzero values in an 18,026-frame scene; reproduced bit for bit by the form (`drift_hex.out`; the test of section 5) | `scene.py:1088`, `:1688` | `drift.out:2`; `drift_hex.out:1-23`; `clock_hex.out` |
| Static iff no `dt`-named updater on the scene's family (suspension ignored), no scene updater, no stop condition, `always_update_mobjects` off; `frozen_frame` overrides; the result is cached on the `Wait` | `scene.py:407-434`; `mobject.py:935`, `:966-982`; `animation.py:620` | `clock.out:157-165` |
| A static wait calls no updater and writes `int(d/(1/fps))` frames at once | `cairo_renderer.py:114-118`, `:199-211`; `scene.py:1320-1323` | `clock.out:157`, `:173`, `:175`; `counts.out` |
| Play and non-static wait frames = `len(np.arange(0,R,1/fps))` | `scene.py:1088` | `clock.out:168-178`; `counts.out` |
| Updaters run only on objects in the scene; copies multiply calls (3 a frame under `FadeOut`) | `scene.py:380-381` | `membership.out:1-3` |
| A stated length that gives N frames: (N − 1/2)/fps forced non-static, (N + 1/2)/fps frozen, with no miss for N ≤ 108,000 at 24, 25, 30, 50 and 60 fps; N/fps misses | `scene.py:1088`; `cairo_renderer.py:207-211` | `lengths.out` |
| An updater attached before the first play is called once before frame 0; one attached between plays, once before the next play's first frame | `scene.py:1310`, `:1688` | `attach_first_frame.out:1-2` |
| A play that suspends its object calls only the object's copies during the play, frame 0 included; the object itself is called twice with `dt` = 0 at the play's end | `animation.py:206`, `:226-227`; `mobject.py:933`; `scene.py:1376-1380` | `suspend_first.out:1-8` |
| `suspend_updating()` stops every call on the object, through a non-static wait too; `resume_updating()` makes one call with `dt` = 0 at once | `mobject.py:1166-1186`, `:1192-1215`, `:933` | `suspend_first.out:9-11` |
| A play of zero run time raises; `add` is no boundary | `scene.py:1100-1107`, `:1143-1144` | `instant.out:9-12` |
| A leaf's alpha past 1 is clamped only by the rate function's decorator | `scene.py:1693-1694`; `rate_functions.py:124-147` | `shortleaf.out:1-3` |
| `finish()` snaps a leaf to alpha 1 after the play; the factor is the child's length N_i·T, not R | `scene.py:1376-1378`; `animation.py:216-226` | `snap.out:1-8` |
| A `Succession`'s members derive from the group's alpha on the play's frames; the active member is finished and the next begun at the hand-off | Manim's `animation/composition.py:198`, `:246-249`, `:264-294` | `succession.out:1-12` |
| An updater that writes its argument follows its tracker through a play that animates its object; a captured-name writer and `always_redraw` stay at their start value to the play's end, then jump | `animation.py:216-226`, `:289-311`; `scene.py:1376-1380` | `kinds.out:1-9` |

## 8. Acceptance

**Part 1:**
- **Byte identity.** Every scene without the option builds to trunk's bytes:
  - `test_supported_bytes`;
  - the 779 base outcomes (`python/palladion/timeline/tests/test_base_outcomes.py`);
  - stage A's census verdicts, unchanged;
  - the whole c3 suite.
- **Counts.** `compiler.frames` gives the counts `tests/parity/goldens/v10_composed.json` registers (registration ledger `:136-138`; read back by `tests/parity/test_measure.py:229`):
  - `FractionalPlayAndWaits`: 16, 15, 16, 42, 7;
  - `ShortMemberInAPlay`: 39, 15;
  - `TimeStepAcrossPlays`: 15, 30, 16, 12, 30.

  It also gives 24, 32 and 47 for plays of 23/30, 31/30 and 46/30 s, and 122 and 123 for a 4.1 s wait uncovered and covered (`clock.out:168-176`).
- **Pictures.** `ShortMemberInAPlay` is compared under the option, in evaluation, by `V10`'s rule (golden recorded by `V10`, on trunk).
- **Two new goldens**, each registered and recorded by `V10` through its scene-loop runner, and compared by `V3`'s test:
  - `snap.py`'s scene: an undecorated rate function under a shorter leaf in a play that is not whole frames, showing the in-play overshoot and f(1) on the next play's first frame;
  - `succession.py`'s scene: a `Succession` in such a play, under a linear and a smooth group rate function.
- **Three further cases**, recorded by `V10` and compared by `V3`'s tests:
  - a play and a wait shorter than one frame, and a zero-length child;
  - a lagged group in a play that is not whole frames;
  - two `Succession` members on one object.
- **`frozen_frame`.** A test per value: `True` gives a covered wait `int(d / (1/fps))` frames and no step; `False` gives an uncovered one the `np.arange` count and a step a frame (V3's Q10 item 4). Under the default clock, B8's refusal with its remedy test (C3's ruling, Q11).
- **The raise rows.** For each of `wait_until`, `pause` and `stop_condition`, a test that builds the named form under the option and asserts that `compiler.frames(child)` equals the run's frames. The tests pin F at 1, at 15, and at an F where F/30 alone gives F + 1 (F = 23: `clock.out:168`; `lengths.out`).
- **Refusals.** F2's five refusals and G1–G3, each message with its facts and one remedy, and a test that applies the remedy as worded and builds.
- **`succession()`'s refusals, reworded under the option** (V3's addition). Today they name a remedy that does not build under the option: "write the members in a Sequential", for the elastic run_time, the anchored member, the folded finish, the nested group that is not own, and the non-groupable `TypeError` (`compile.py:404-457`, `succession`).
  - Below a `Parallel` or a group, that remedy leads straight into the fifth refusal. At the root it turns one play into several, so frames move.
  - Under the option, F1's alpha makes most windows fractional, so `own` is rarely true and more scenes reach these refusals.
  - Part 1 rewords each under the option to a remedy that builds there, with a test applying it as worded (limit (f)).
  - One with no remedy under the option names the option as the cause, with the remedy "use the default clock".
- **Engine.** `V1`'s three fixtures (section 5): against Manim's recorded doubles, bit identity at every frame of both runs; against the engine's own bake, bit identity. Run on arm64 locally and on x86-64 by the gate's unit job.
- **Engine, the first child of a span** (`V1`'s file, `cpp/eval/tests/step_bake_test.cpp`):
  - a base with live reads plus a step clip from t = 0, whose v[0] equals `fn` over the read at t = 0 (form 2);
  - a test of form (3): frame f0 shows the unstepped value, and from frame f0 + 1 on the values equal Manim's.
- **Review.** `doperpowers:review-code` at `high` over the head, limited to its paths.

**After part 1, with `V5`'s emitter:**
- the pictures of `FractionalPlayAndWaits` and `TimeStepAcrossPlays` under the option (goldens recorded by `V10`, on trunk);
- with `V3`'s `on_lists`: a wait whose only time-based updater sits on an object off the scene's list (`clock.py`'s `dt-off-scene` and `dt-faded-out`) is static, at a length that is not whole frames.

**Part 2:**
- `kinds.py`'s scene: the frozen kind (`cap`, `redraw`) holds to the play's end and jumps on the next frame, under `Indicate`, `Rotate` and `.animate.set_opacity` (`V10` records it).
- The scenes G1–G3 refused build, and match Manim's frames: `V10`'s suspension goldens under the option, as `V5`'s plan `:120` names them.
- A `ReplacementTransform` and a visible remover shorter than their play keep Manim's paint order and presence to the play's end. `V10` adds these cases.
- The guard's tests are removed, and the scenes they refused are added to the compared set.

## 9. Files and whose they are

| File | Owner | Part |
|---|---|---|
| `python/palladion/timeline/scene.py` (`__init__`) | `V3` | 1 |
| `python/palladion/timeline/compile.py`: `item`, `leaf`, `beat`, `succession`, `lagged_with_branches`, `narration`, `pins`, `Clock`, `change`/`tween`; the declaration pass, `declare_steps`, `frames`, `static`, the guard; `root_child`, `first_frame`, `frame_clock`; `on_lists`' and `model_reached`'s guards and `Edge.child` (`_root_child`) | `V3` | 1 |
| `python/palladion/timeline/listpresence.py`: `_together`'s interval test | `V3` | 1 |
| `python/palladion/timeline/animation.py`: `_ends_invisible` (default); `Wait(..., frozen_frame=...)` | `V3` | 1 |
| `python/palladion/animation/fading.py`: `_ends_invisible` on the fade-out classes. Terms: the hunk is that override alone, it keeps V3's condition (the instance's rate function ends at 1 and it is not reversed), and `V5` reads it before the slot request | `V5`'s file; written by part 1's executor, by `V5`'s written leave | 1 |
| `python/palladion/compat/table.py`: the `wait_until` and `pause` rows and the `Wait` row's `stop_condition` text (`:462`) only, regenerated with `compat/regen.py`, the diff limited to them | `V3`'s; written by part 1's executor by `V3`'s leave, and `V3` reads the hunks before the slot; C3 reads the text | 1 |
| `compile.py`: `succession()`'s refusals reworded under the option (section 8); B8's refusal beside F2's | `V3` | 1 |
| `compile.py`: `released`, `freeze_unwritten`, the suspension span; `presence.py`: `_walk_presence` | `V3` | 2 |
| `scenelist.py` (`from_timeline`) and `listpresence.py`: **constraint (d)**, the case to `V3` before any hunk | `V3` | 2 |
| `python/palladion/timeline/tests/` | `V3` | 1, 2 |
| The attach surface's records and `_declare_steps` on the handle; the emitter's forms (`python/palladion/animation/`, one module, `V5`'s plan `:121`) | `V5` (handle methods by `V5`'s leave on `V3`'s handle) | `V5`'s emitter heads |
| `cpp/eval/tests/step_bake_test.cpp` (the three fixtures of section 5, at 1e96da8b, efda982d and 10ace8af; the first-child fixtures of section 8), on #284 | `V1` | 1 |
| `compile.py`: `stepped(node, prop)`, read by `freeze_unwritten`; `suspension_spans(node, prop=None)` (the suspension's clustered spans for a node, made by the freeze's own clustering: what `V5` splits around) and `live` | `V3`, on branch `c3/v3-suspenders` (one more commit, with its own read) | prerequisite of form (2), not part 1 |
| `Compiler.on_lists(handle)`: the intervals over which Manim's lists hold the handle in its family, each end a point (root child as B2 flattens it, item, edge) from the scene-list model's own lists, with where the model stops; asked from the declaration pass on | `V3` | the read `V5`'s emitter head 1 declares spans from (Q7) |
| `python/palladion/timeline/lens.py`: the `authoring(handle, use)` use list, and its lasting check's allow-list, gain the sixth use, `declare` | `V3` | whichever of the lens head and part 1 lands second |
| `tests/parity`: the two new goldens, the suspension goldens under the option | `V10` | 1, 2 |
| `docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/` (the runs) | C3 design session | this plan's commit |
| The composite's AD5 (`:162`, F1's alpha as B4) and the step-clip plan's `:191` row | C3 design session | this plan's commit |
| Schema | none | — |

## 10. Named differences, and one refusal on V5's side

**Not a difference: Manim's `dt`.** Manim's `dt` is not a constant period, and a constant would drift from Manim's sum by up to u·T·K(K+2) (1.2e-9 at 18,020 steps), deciding the frame of a whole-second threshold at 313 of 600 seconds (`drift.out:11`). Under the option the form in section 5 reproduces it bit for bit instead (Q8), so nothing differs.

**A live-kind follower written as an expression follow (standing, both clocks; the composite's Deferred question on a native follower under an animation, not this plan's).** An object that follows an expression is frozen here while an animation plays on it: for the leaf under the default clock, and to the play's end under the option (F4). Manim's follows at every frame when its updater writes its argument (`kinds.out:1`, `:4`, `:7`). A translation writes such an updater as `V5`'s step clip, which is live (B7). Only a follower written natively as an expression follow meets this.

**Membership past a stop of the scene-list model (standing until the model's table covers the stop; Q7).** `static` reads membership from the declared spans, which `on_lists` bounds. Where the model stops, its knowledge ends:
- **A handle not yet on the lists at the stop** is a refusal, not a difference. `V5`'s emitter refuses it, with the `AddUpdater` remedy.
- **A span still open at the stop** runs to a removal item or the scene's end. Past the stop no exit is seen. Once `V3`'s positional-stops head lands, "the stop" is the place in the timeline the model stops at, not the timeline's start: spans before it carry real entries and exits. An object that left the scene there still makes a wait non-static here, while Manim's wait is static (`clock.out:158`, `:164`). The wait is one frame longer where its length is not whole frames (0.52 s: 16 against 15, `clock.out:177-178`), and a stateful updater without `dt` steps through it.
- Today a mid-timeline `Add` item stops the model, and the SDK has no `Remove` item. Both are rows of a later head of `V3`'s, so on translated scenes many spans will be open at a stop until those rows land.

`static`'s other inputs have no case in the owner's set: no script sets `always_update_mobjects`, and no Scene-level updater is attached. Nothing is named for them.

**Of part 1, removed by part 2:**
- **The guard's refusals** are refusals, not differences.
- **Co-written objects (page v5, part 1 at `c3/frame-clock-p1`; C3's rulings of 2026-12-12; runs in this plan's runs directory).** Part 1 lands at the floor. It answers only for what the option itself creates (C3's criterion, 2026-12-12): each play's frame count, progress on Manim's frame grid, what a short item does between its own end and its play's end, and two leaves of one play that share a family. Under the option the compile draws no object one leaf of a play writes while another writes or reads it, and refuses every such play by name. A difference from the release outside that ground, which the default clock's build shows identically, belongs to trunk and is listed under "Known differences" below, with no code in part 1. The owner ruled `AD18`'s section 10 (choice A; `AD5` widened on main at e5fed22fd): on the default clock two animations of one object keep each one's own change, and under the option Manim's rule holds, so the build draws what the release drew or refuses the play. Part 1's refusals are the interim until `AD18`'s stage 4, which retires them pair by pair as the run's rows are pinned. Each refusal names the animations with their sites, the object and the play, states the fact, and gives no remedy, since no single rewrite both builds and keeps the release's frames.
  - **The gate.** The pass is `_f1_cowrites` in `compile.py`, which `AD18` deletes whole. It runs when `frame_clock == "manim"`, over every root play's tree read from the play itself, not through `_f1_items` (`f1_items_path.out:2`), before any clip is written: when it refuses, the compile's author map is empty and no planning step after it is reached (`test_writers_never_names_a_refused_writer`). The default clock does not run it, and its bytes are unchanged (`test_supported_bytes`, `test_base_outcomes`).
  - **Writes and reads** (`Compiler._footprint`, `Compiler._reads`). A leaf other than a Wait writes the family of the handle its class names as its receiver (`_grouped_mobjects`: the release's `mobject`, so `TransformFromCopy`'s target and not its source), of each handle it puts on or takes off screen or replaces, and the nodes its changes name. A morph's or fade-transform's target counts as written: this build reads it at the end, where the release copies it at the start. A leaf reads, while it plays, every other handle it holds: a source it copies, `next_to`'s argument, a `MoveAlongPath`'s path, a fade's `target_position`, `GrowFromPoint`'s point, `FocusOn`'s object. Two leaves conflict where they share a family and at least one writes it; two readers build. `tfc_writers.out`: `TransformFromCopy(a, b)` beside `b.animate` is refused, beside `TransformFromCopy(a, c)` it builds, every frame the run's. `readers.out`: `MoveAlongPath(a)` beside `TransformFromCopy(a, c)` (the release begins the move before it copies a, so c starts at −1) and a `MoveAlongPath` beside a `Create` of its path are refused.
  - **The ratchet** (`test_every_exported_animation_writes_and_reads_exactly_what_its_class_declares`). It builds every animation class the SDK exports on its own fixture under the option (`Add(a, b)`, `GrowArrow` on an Arrow, a path and a second object where a class takes them) and checks the writes and reads the pass reads against a declared table, `_RECEIVERS`, exactly: the declared objects' families and no others (and nodes of its own only where the table says it makes them). Every class must be declared, so a new one fails until it is, whatever objects it takes, directly or in a group. The table, by hand from the release's source: `TransformFromCopy` writes its target and reads its source; `ReplacementTransform`, `ClockwiseTransform`, `CounterclockwiseTransform`, `FadeTransform`, `FadeTransformPieces` and `TransformMatchingShapes` write both (the release's clockwise pair only copies its target, which this build puts on at the end); `Add`, `CyclicReplace` and `Swap` write every object; `FadeIn` and `FadeOut` (`target_position`), `GrowFromPoint` (its point), `MoveAlongPath` (its path) and a builder (`next_to`'s argument) write their first object and read the second; `FocusOn` writes its Dot and reads its object; `Flash`, `Circumscribe`, `Broadcast` and `ShowPassingFlashWithThinningStrokeWidth` write objects they make and read their object only when made; `GrowArrow` writes its Arrow; Wait and Hold nothing; every other class writes its first object.
  - **The refusal.** Two leaves of one play that share a family (the same node, or one above the other), at least one writing it, are refused, whatever properties each writes and however they are scheduled. In the release each leaf of a play writes its whole object on every frame, from its begin copy toward its target, so the last one listed is what is drawn (`writers_partition.out`, `writers_edge.out`, `writers_adversarial.out`); a lagged member's window opens on the copy taken when the group begins (`writers_adversarial.out` F2a, `writers_partition.out` R6); a builder's target is made when the builder is (F5a, 5e); a later member puts its object on the scene from the play's start (`absent_writer.out`). Texts, by where the two sit:
    - Both at the play's level, or one there: "{A} at {site} and {B} at {site} both write {object} in the play at {site}: under Manim's frame clock (Scene(frame_clock="manim")) this build does not draw an object two animations of one play write on one frame." For one family it reads "{A} at {site} writes {object} and {B} at {site} its ancestor|descendant {other} …".
    - Members of one group, a Succession or Circumscribe included, in turn or not: "…, members of the {group} at {site} in the play at {site}: … this build does not draw an object two members of one group write."
    - On two branches of a play (two Successions of a `Parallel`, even far apart in time): "… in the play at {site}, on two of its branches: … this build has no order between animations on two branches of a play, so it does not draw an object both write."
    - Where one only reads: "{A} at {site} writes|reads {object} and {B} at {site} reads|writes it …", each text ending "… one animation of a play writes and another reads.", "… one member of a group writes and another reads." or "… one writes and the other reads."
  - **The Succession turns table is withdrawn** (C3's ruling, 2026-12-12). Its five pairs (Create → FadeOut in a Circumscribe, FadeIn → FadeOut, MoveAlongPath → FadeOut, FadeIn → MoveAlongPath, builder → FadeOut) matched this build frame for frame only at the play's own level with the FadeOut ending on the play's last frame; inside a LaggedStart the release keeps the object at opacity 0 from the first FadeOut's end where this build draws it again (issue #2's remover restore). Every block of `succession_turns.out` stays as a run file and is now a refusal test; its zero-length member is a fixture of its own (one writer), whose finish alone moves the dot. `group_turns.out` stays as a run file too.
  - **The first to come back: Circumscribe as one writer.** A Circumscribe animates a frame it makes itself, which no author can reach, so its Create and FadeOut write nothing else. The refusal covers the forms of Circumscribe and Blink with more than one writer (`Circumscribe(a, fade_out=True)`, a Blink with blinks); the default `Circumscribe(a)` (one ShowPassingFlash) and `Blink(a, blinks=0)` (one member) build. Admitted as a unit, pinned by its run (`succession_turns.out`, "Create->FadeOut, Circumscribe alone", which matched this build frame for frame with the frame's box within 2e-3) and finishing on the play's last frame, it brings back 86 plays (19 videos). It comes back as a small head after part 1 or in `AD18`'s stage 3, whichever comes first.
  - **Two `.animate` builders of one receiver** in one play are refused in any placement, by that text: "AnimationBuilder at {site} and AnimationBuilder at {site} are two .animate builders of {object} in the play at {site}: … this build does not draw them (in the release the builders of one object share one target)." (`builders_order.out:1-66`; `writers_partition.out:906`, `:924`). Section 8's third further case, two `Succession` members on one object, is refused under the option; it builds on the default clock.
  - **A short item that lags its parts** (G4, in `_guard`). A short item's leaf, or a member of a short group at any depth (a group gives no exemption), that lags more than one part (its handles' family members with points) is admitted only under a lag above 0 and a rate function, as authored (not what a lowering installs), in `Compiler._PROVED_RATES` (the library's rates that hold their ends outside [0, 1] and rise within it, matched by identity, checked by a test). The release applies it past its end at each part's own progress, and only that pair keeps every part at its end; `_ends_invisible` alone does not admit a lagged remover. Otherwise it is refused with the guard's text and remedy: "{X} at {site} lags its {n} parts (lag_ratio {r}) under the rate function {f}, and each part would hold from {A}'s end what it shows there. …; Manim applies {X} past its end on each frame to the play's end, each part at its own progress, and only a positive lag under a rate function that holds its ends keeps every part at its end." `short_lagged.out`: an AnimationGroup or Succession holding FadeOut(a, b, 0.5 s) at lag −0.5 or −1 under t(2 − t) beside Wait(1) keeps a at 0.25 or 1 on frames 5–9 (refused); the same at lag 0.5 under smooth builds, every frame the run's.
  - **The gap: built, pinned for one pair, and withdrawn** (C3's ruling, 2026-12-12). The shape is a top-level leaf shorter than its play, listed before a Succession member that writes the same object from frame S. For one pair (a `.shift` builder, then a Rotate about a point) the compile drew the leaf from f0 to S at its raw alpha and the member from S on, pinned by `gap_edges.out:35-64` (G2, G2c). It is withdrawn: the shape is refused as any co-written object. `gap_edges.py`/`.out` stay as run files and become AD18's named cases, with `writers_partition.out:686`-`:722` and `:541` (R3).
  - **What it costs** (a shape match over V10's writers record, which holds the plays with two writers of one family by the release's `mobject`; `family_count.py`/`.out`, given the record's directory, which is not in the repository). Under the option every one of them is refused: 227 plays in 69 videos (147 scenes, 89 files), all of V10's 78 plays among them. By where the two sit, counting a play under each reason it has: members of one Succession or Circumscribe 121 plays (27 videos), both at the play's level 100 (44 videos), members of another group 4 (4 videos), on two branches 3 (1 video). They are refused until `AD18` decides them by running, the 86 Circumscribe plays first. The record cannot count three further kinds: a writer beside a reader (it records no reads: paths, copied sources, arguments), a target a morph puts on beside another writer of it, and G4's short lagged items (it records no lag). It holds no play without a writing pair, so what those add is not counted.
  - **ChangeSpeed.** Every ChangeSpeed is refused under the option, wherever it sits in the play's tree, wrappers included, with no claim about the release's picture: "ChangeSpeed at {site} under Manim's frame clock (Scene(frame_clock="manim")): this build does not draw a ChangeSpeed under Manim's frame clock; the release's frames for one depend on its speed profile's float rounding and on the return type of its held animation's rate function." (`writers_edge.out:913-1160`, C1–C8; `changespeed_short.out`.)
  - **A short later remover applied past its end.** The release applies it at progress 1 and past it on each frame to the play's end, each part at its own progress under a lag. Where the rate function's value there is not 1 its subject is left in another state than its end's: t(2 − t) draws it again (`gap_edges.out:67-82`, R1; `lag_subalpha.out`), and t ↦ t takes its opacity below 0, drawn as nothing (`past_end.out`). Part 1 at dff0de59a stopped drawing it at its end (`gap_edges_p1.out:2`). It is refused as G3's "returns" form, with G3's remedy: "{object} would leave the screen at {A}'s end, where its rate function, at progress 1 and past it, gives a value other than 1. …; Manim applies {A} at its progress past 1 on each frame to the play's end and keeps {object} in the scene until then." The library's `linear` holds 1 past 1 and builds, every frame the run's.
  - **Not detected (residual).** Writes between objects of different families, through a read or an updater, are not this pass's to decide.


**Known differences (the option's and the default clock's alike; C3's criterion, 2026-12-12).** Each is a difference from the release outside the option's own ground that the default clock's build shows identically on the same scene. It belongs to trunk, part 1 has no code for it, and the Scene docstring points here.
- **The never-added object of a play's one writer.** The release adds a non-introducer's object to the scene when its play begins, a Succession's later member included: `Succession(Wait(0.5), FadeOut(a))` and `Succession(Wait(0.5), Indicate(a))` with a never added draw a at full opacity from frame 0. This build draws nothing of a in the first and refuses the second ("Indicate acts on Square, which is never on screen"). Run: `absent_writer.out`. The same on the default clock: `known_build.out`, both scenes built on both clocks. Owner: `V3`'s refusal head.
- **The remover restored at a Succession hand-off.** A remover member's end restore is placed at its own end, its removal at the Succession's clean-up, so the build draws it restored in between where the release keeps its end state: `Succession(FadeOut(a, 0.5 s), Wait(0.5))` holds a at opacity 0 on frames 5–9 in the release (`handoff_restore.out`) and draws it at 1 here. Runs: `handoff_restore.out`, `nonown_members.out`; the strict xfail `test_a_succession_remover_whose_window_is_not_its_own_draws_the_releases_frames` (issue #2). The same on the default clock: `known_build.out`, frames 5–9 at opacity 1 on both clocks. Its lagged form goes with the next item. Owner: `AD18`.
- **Lagged parts against the release.** The lowering's `Animation.alpha` lags parts as the release's `get_sub_alpha` does only in the plain case. Three measured forms: an unproved rate fed a progress outside [0, 1] (the release extrapolates, the build holds); a negative lag (the release's parts do not arrive, the build ends on the target: `TransformFromCopy(VGroup(a, b), VGroup(c, d), lag −0.5, t(2 − t))` leaves d at x 0.5 where the build puts it at 2); a part count unlike the release's (two dashed lines of 8 dashes lag 16 parts in the release, 2 here; an AnimationGroup of two lagged FadeOuts draws d at 0.9 on frame 0 where the build holds 0.4). The release's opacities above 1 are stored values, not pixels. Runs: `lag_both_clocks.out` (the release) and `lag_both_clocks_build.out` (this build on both clocks, alike in all four cases); `lag_subalpha.out` and `lag_parts.out` are this item's record. Owner: `V3` (the lowering's `Animation.alpha` in `timeline/animation.py`), with `V5` for `animation/_base.py`'s reversed path and a golden from `V10`; a follow-up head outside part 1, held on C3's list.

**Updaters' first calls at t = 0 (standing; in `V5`'s words):** at t = 0 every updater's first call is folded into its own v[0], so a read of another stepped value at frame 0 sees that value after its first call, even where Manim's update order calls the reader first. That is AD13's "drawn a frame behind" difference at frame 0, and only there.

**Form (3)'s one frame (standing, where form (3) is used):** frame f0 shows the value before the first call. It shows only where the value in force at the attachment differs from the function's first write.

**Not built:** a stop condition the translator cannot turn into a length stays refused. `wait_until` has 57 uses in 28 files of the owner's scripts (`usage.json`); where the run's length is known, its row's form (section 6) builds.

**Standing:** AD13's two (composite `:335`); the zero step reads the boundary's left limit (step-clip plan `:212`), and form (2)'s base read at t = 0 is that same read: the engine takes it before a clip that starts at 0 is active, where Manim's first call reads the animation at progress 0. The two differ only where an animation starting there has an authored start of its own that `fn` reads at `dt` = 0 (`StepBake.ManimFrameClockFirstChildAtTheStartReadsLive` pins both cases). Whether the emitter narrows it is one question for every boundary alike, in `V5`'s head 2; a path whose points follow an expression is not frozen (composite `:152`).

**A refusal on `V5`'s side, not a difference.** Whichever of `V5`'s emitter head 1 and this plan's part 1 lands second, `V5`'s emitter refuses an updater in a scene under the option until `V5`'s emitter head 2. The refusal states the facts with one remedy, and its test applies the remedy. Part 1 needs no change for it.

**`frozen_frame` under the default clock** (B8; C3's ruling, Q11) is a refusal, not a difference: part 1's compile refuses it, with the remedy "Set `Scene(frame_clock=\"manim\")`.", and `V5`'s first emitter head after part 1 gives it its meaning and removes the refusal in the same head.

**`V5`'s emitter head 1 (default clock), not this plan's:** an attached updater steps whether or not its object is in the scene (V5's Q3 answer).

## 11. Questions and answers

**Q1 (V3).** Do the SDK's ported rate functions clamp outside [0, 1] as `@unit_interval` and `@zero` do? *C3's steer:* match Manim's run past 1 only if it falls out of passing the unclamped alpha to clamping library functions; if it needs a mechanism, it is a named difference.
> **V3** (citing 796e15bd): "Yes. `palladion.rate` ports Manim's two decorators with Manim's semantics, for a number and for a traced expression alike (rate/__init__.py:67–93). Under `unit_interval` a function is 0 below 0 and 1 above 1. Under `zero` it is 0 outside [0, 1]. Every library rate function carries the decorator Manim gives it. So under the option, the compile passes the leaf's unclamped alpha, its progress over the root child times R_child/R_leaf, to the leaf's rate function, and a library function then gives Manim's `min(1, …)` with nothing built. An author's undecorated function also gets Manim's in-play overshoot for nothing (1.33 in the run). What Manim does that this would not is the snap at the play's end: `finish()` interpolates at alpha 1, so after the play the held value is f(1), where the clip's end value, the expression at progress 1 (AD7), would be f(R_child/R_leaf). Writing the alpha as `where(eq(p, 1), 1, p · R_child/R_leaf)` makes the end value f(1). That is the device the step clip's zero last step already uses (`eq(progress, 1)`), not a new mechanism. If the plan does not take it, the end value of an undecorated rate function under a shorter leaf is a named difference."
>
> *Taken as B4,* with R_child read as the child's length N_i·T (`snap.out:4`, `:8`). V3 agreed.

**Q2 (V3).** Where are steps declared, so that wait lengths are known before `item(root)`? Can the hook return N_i for plays too?
> **V3** (citing 796e15bd): "At attach time, and read by the compile in a pass of its own before any interval is made. The attach surface (`add_updater` and the rest, on the handle, by V5's leave) records what is attached and over which part of the timeline. The compile then asks each handle the scene reaches to declare its spans, `h._declare_steps(compiler)` → `compiler.declare_steps(node, span)`, in a pass that runs in `compile()` before `self.item(root)`. It is modelled on `_settle_forms` (compile.py:1042), which asks each reachable handle a hook in `reachable` order. `_hooks("_plan")` is too late, as you say: wait lengths are fixed when the intervals are made. The hook returns nothing. The counts come back by a read once the intervals exist, `compiler.frames(child) -> int`. It gives Manim's count N_i for every root child of positive length, plays included: `len(np.arange(0, R, 1/fps))` for a play, and for a wait a declared span covers; `int(d / (1/fps))` for a wait none covers. It answers from `_plan` on. A play's count does not depend on the declarations. Only a wait's does. The mechanism is advisory. The binding part is that declarations exist before the intervals do."
>
> (`_settle_forms` is the function meant: `compile.py:1010` on trunk d20d444e.)

**Q3 (V3 and V5).** Does a `declare_steps` span mean "attached, suspension included"? Who intersects it with scene-list membership?
> **V3:** "A span means attached, suspension included, as Manim's static test reads it. `Scene.should_update_mobjects` asks `has_time_based_updater()` of the scene's family members. That reads the updaters list, which suspension does not empty, so an object whose time-based updater is suspended still makes a wait non-static. A span runs from the attachment to its removal. A suspension inside it neither ends nor splits it. Only an updater that takes the step (`dt`) declares a span. An updater without one, and a value that follows an expression, leave a wait plain, as in Manim. Membership in the scene's list (Manim reads `get_mobject_family_members()`) is out of part 1, as a named difference: it is a presence read through the lens's `at(item, h)` and comes after the lens. An updater on an object never added, or faded out, makes a wait non-static here and not in Manim."
>
> **V5:** "Yes. For the emitter, a `declare_steps(node, span)` span is the time the updater is attached: from its `add_updater` to its `remove_updater` or `clear_updaters`, or to the scene's end. Suspension is included, whether by an animation or by the author's `suspend_updating()`. Manim's static test reads `mob.updaters` through `has_time_based_updater()`, and suspension leaves that list intact. The emitter declares a span only for a time-based updater, one whose parameters include one named `dt` (Manim's `get_parameters` test). An updater without `dt` declares nothing and never makes a wait non-static.
>
> Membership: emitter head 1 (default clock) does not need it. Head 1 steps an attached updater on every frame of its span, whether or not its object is in the scene. That is a named difference, stated in the emitter's docstring and in the diagnostics' text. Manim calls no updater of an object outside the scene's family: one never added, or one removed by a `FadeOut` or `remove`. It also leaves that object out of the static test. The difference is visible only where the stepped state is seen again: the object comes back, or its updater writes another object while it is off the scene. Membership is a presence read (`at(item, h)` through the lens), so it is taken in head 2, together with the static test that needs it, once the lens is on trunk."
>
> (V5's "head 1" and "head 2" are V5's emitter heads, not this plan's parts.)

> *Their membership sentences (membership through the lens's `at(item, h)`, after the lens) are superseded by C3's ruling under Q7: the declared spans carry it, from `on_lists`.*

**Q4 (V3).** Should the hook skip zero-length root children? *C3's steer:* a root child of zero length is no Manim play and no boundary.
> **V3** (citing 796e15bd): "Yes, the hook skips them. A root child of zero length (a translated mid-scene `self.add`, an `Add`) has no frames and is not a Manim play or a play boundary: no step is taken there, no count is given (`frames` answers only for positive length), and a span that starts or ends at it starts or ends at the next or previous child of positive length. Manim raises on a play of zero run time, and the engine refuses a zero-length step clip, so nothing is lost by skipping."

**Q5 (V5).** Do you agree on the static-wait edge call for a stateful updater without `dt`?
> **V5:** "Agreed. The emitter writes the static-wait boundary as your row has it. For a stateful updater without `dt`, the step clip before the wait ends with fn applied once, visible from the wait's first frame through the wait. That is the call at the play's end: boundary.out's (6, 6, 1). A clip over the wait follows: its steps are identity except the last, which applies fn once, visible on exactly the next item's first frame. That is (12, 1, 1), whose next play's clip then starts from that value and steps from its second frame. The run's counter, written per frame, is 1–6, then 7 held over frames 6–11, then 8, then 9–13.
>
> A time-based updater takes no step in a static wait: its gap holds v[N]. That case arises only where the updater's object is outside the scene's family, or under `frame_clock="manim"`'s static test as head 2 reads it, since an attached `dt` updater in the scene makes the wait non-static.
>
> The non-static case is the table's other row: 3 calls before the wait's first frame, one a frame through it, and 2 at the next play's first frame (boundary.out's (6, 1, 3) and (12, 1, 2)). Head 2 writes it with the same two clips, k = 3 and k = 2 at the boundary steps."

**Q6 (C3), ruled.** Part 1 refuses, narrowly (section 4).

**Q7 (V10), answered: common.** Membership in the scene's list is not rare: `static` must carry it before any frame-exact claim under `frame_clock="manim"` on translated scenes. It is carried by the declared spans, with no lens (the ruling below).

V10's count, over the owner's set: 48,809 lone waits in 4,505 scenes, with Manim's own verdict taken under the skipping play. The 407 scenes whose play counts differ are left out.
- Manim calls 38,893 of these waits static and 9,916 non-static. 198 waits pass `frozen_frame` themselves at run time.
- 1,792 waits are a literal on their call line. The other 47,017 are computed from the renderer's clock.
- At 975 waits, a holder of a `dt` updater is off the scene's family. 320 of those are non-static for another reason. That leaves **655 waits in 246 scenes (121 files, 84 videos) that are static in Manim only because the holder is off the list.** Part 1's `static`, which ignores membership, calls them non-static.
- Of the 655, the static and non-static frame counts differ at 605 at 30 fps (229 scenes, all with computed lengths) and at 639 at 15 fps. So in about a quarter of the videos, some scene has a wait whose frame count part 1 would put off by one under the option.
- No wait is non-static only because of a suspended time-based updater, and no `dt` updater's holder ever returns to the scene.
- Over all waits, the two counts differ at 44,284 at 30 fps, since a computed length is almost never a whole number of frames. That figure is approximate for computed waits.

Where the 655 sit (V10's split, from the existing records, matched by count within a scene, none over-matched). The second figure in each line is how many of the 605 have differing frame counts at 30 fps:
- after the holder left for good: 352 waits in 124 scenes (337);
- before its first entry: 225 waits in 136 scenes (190);
- never on the scene: 59 waits in 5 scenes (59). This is the remainder, so it also takes a holder whose updater set changed while it was off;
- mixed, left for good and never on: 18 waits in 2 scenes (18);
- mixed, before entry and left for good: 1 wait (1).

`static`'s other inputs have no case in the owner's set: no script sets `always_update_mobjects`, and no Scene-level updater is attached (0 of 257 `self.add_updater` sites; all are inside Mobject subclasses).

**What removes the difference (C3's ruling).** The declared spans carry membership, with no lens.
- **The read.** `V3`'s read is `Compiler.on_lists(handle)`: the intervals over which Manim's lists hold the handle in its family. Each end is a point (root child, item, edge), taken from the scene-list model's own lists. It is exact on the same terms as the model, which is checked against the pinned release at every play's start and end.
- **The span.** `V5`'s emitter declares as its span the interval the author's attachment window meets, cut to that window (none: nothing declared; two: refused by name). So for a time-based updater, membership lives in `V5`'s emitter head 1 and `V3`'s read, in neither part. All 655 close where the model reaches the holder's entry and exit.
- **The caveat: the model's knowledge ends where it stops, and the read says where.**
  - A handle not yet on the lists when the model stops: the emitter refuses it, with the `AddUpdater` remedy.
  - A span still open at the stop: not refused. It runs to a removal item or the scene's end, as today. Past a stop no exit is seen, and that is what remains of the named difference.
  - A holder that left before a stop and might return after it: the first span is taken. Returns of a `dt` holder are 0 in the population.
  - Today a mid-timeline `Add` item stops the model, and the SDK has no `Remove` item at all. Both are rows of a later head of `V3`'s, so on translated scenes many spans will be open at a stop until those rows land.
- **So:** where the model stops first, the before-entry case is refused with a remedy, and the after-leaving case stays a named difference (section 10) until the model's table covers the stop.

**Q8 (C3), answered: yes.** The engine's bake of the form equals Manim's recorded doubles bit for bit at all 18,026 frames of `drift_hex.out`, for each dt and the accumulated sum (`StepBake.ManimFrameClockBitIdenticalOverALongRun`, 10ace8af; play/wait/play bit-equal at 45 of 45, efda982d). It fires a whole-second timer on Manim's frame at all 600 seconds. C3 takes the form, and the named difference is deleted. It is `V5`'s form under the option, built from existing operations, not a mechanism.

**Q9 (V3).** Is a base traced from `fn` with live reads (form 2) a followed property, and does a step clip from t = 0 meet AD7's freeze or release?
> **V3:** "Followed, and meeting AD7, as trunk stands. The fix is a few lines on the compile's side, so V5 needs no fallback.
>
> 1. Is it followed? It is iff the traced base reads live state or a runtime input (`_follows`, compile.py, through `composition._reads_live`). That means a read of another node not captured at a clip's start, or the scene's time. So fn's base, with its reads of other nodes kept live, is a followed property. A fn of the property's own value alone, traced at dt = 0, gives a base with no live read, and that is not followed.
>
> 2. Does the step clip meet AD7? `released` does not: it is asked only for an animation's own change of the property (`change`), and an animation that writes a stepped property is AD13's refusal, the emitter's, so it never reaches `released` in a scene that builds. `freeze_unwritten` does, for a followed base. For each suspending leaf on the node, it plans a released hold of the property over the leaf's interval: one interval, or the union of unordered leaves that start together, and nothing where they don't provably start together or where an author's clip is unordered against the leaf. It knows writers only from `leaf_writers`, the leaves' clips, so it does not see the step clip. The hold then either overlaps the step clip, which is two clips on one property, or, where the emitter splits at `suspenders`' per-leaf spans, it can disagree with the split. The disagreement leaves a gap that shows the dt = 0 base, or an overlap.
>
> 3. What the compile does about it. The step clip is the property's writer for AD7. The emitter marks each stepped property to the compile, `compiler.stepped(node, prop)`, before `freeze_unwritten` runs, and `freeze_unwritten` skips a stepped property. The freeze is then the split itself. A piece's end value is held until the next piece starts (AD7: a clip's end value is held), which is Manim's object with its updaters suspended. The emitter splits around the union of the suspender spans that overlap on the node (`Compiler.suspenders(node)`). Under the default clock these are the leaves' own intervals; under the option they are part 2's F4 spans. `stepped` is V3's, in compile.py, a few lines and a test. The default clock needs it as much as the option does, so it does not wait for part 1. It rides with `Compiler.suspenders` on `c3/v3-suspenders` if C3 agrees, or else in V5's emitter head under V3's leave, with V3 reading the hunk.
>
> 4. G1. Its coarse test (a node the item suspends or writes, with `_followed(n)` non-empty) refuses a short leaf on an object whose stepped base is followed. Where the base is not followed, G2 refuses it (a declared span on a node of `suspended(item)`). So part 1 refuses every short leaf on a stepped object, and a leaf as long as its child builds, with the split. G1 stays coarse, and `stepped` changes nothing in it."
>
> *Form (2) stands, and form (3) remains only for the `PROPERTY_CONFLICT` case.*

**Q10 (V3).** Is `Wait(..., frozen_frame=True|False)` overriding `static`, with `wait_until` translated to a wait of the length the run took and forced non-static, small enough for part 1 (section 10, "Named, not built")?
> **V3:** "Yes. It is small enough for part 1, and it takes four things, all in V3's files:
> 1. `Wait(run_time=1.0, *, frozen_frame: bool | None = None, key=None)`. This is Manim's argument with Manim's meaning (timeline/animation.py, `Wait`; today it takes only `run_time` and `key`). None means Manim's default, decided by the static test. True and False override it.
> 2. `static(wait)` returns `wait.frozen_frame` where that is not None, and otherwise the span test (B3). `frames(child)` follows from that, as Manim's renderer does (`CairoRenderer.freeze_current_frame` for a static wait, the `np.arange` count otherwise). It is one branch in each.
> 3. Under the default clock `frozen_frame` changes nothing the compile writes. The engine's one step a frame has no static wait. A wait whose `frozen_frame` is set builds to the bytes it builds to without it. The value is still recorded, because the emitter's call counts read `static` under either clock. So no scene without the option moves.
> 4. A test per value: True gives a covered wait `int(d / (1/fps))` frames and no step; False gives an uncovered one the `np.arange` count and a step a frame. Plus one test that `frozen_frame` moves no byte under exact.
>
> What it does not take: the coverage rows. `wait_until`, `pause` and `stop_condition` stay raise rows, and their form text is C3's classification. A translated `wait_until` writes `Wait(<the run's length>, frozen_frame=False)`. That is the translator's form, and naming it in the row's text is C3's edit if C3 wants it. Part 1 builds the argument and the branch; the rows are not this plan's."
>
> *C3 takes it into part 1 (section 6), with two conditions: B8 (never accepted and ignored), and the raise rows naming the form (section 6).*

**Q11 (V3 and V5).** Does `frozen_frame` have a meaning under the default clock, or does part 1 refuse it there?
> **V5:** "My emitter gives `frozen_frame` a meaning under the default clock, so part 1 does not refuse it there. `Wait(..., frozen_frame=True)` means that no updater steps through that wait: every step clip over it holds its value from the wait's first frame to its last, and the next child continues from that held value. That is Manim's picture of a static wait. `False` and `None` mean the default clock's own behaviour, where an attached updater steps every frame through the wait, so neither is accepted and ignored. Under the option the same word feeds `static(wait)` and its boundary call counts (B3, section 5).
>
> It is built in the first of my emitter heads to land after part 1. It reads `frozen_frame` from the `Wait` that part 1 builds, so it cannot come earlier.
>
> Until it is built, whichever of part 1 and that head lands second, my emitter refuses an updater whose span covers a `Wait(frozen_frame=True)`. The refusal states the facts and ends with one remedy: 'Put RemoveUpdater(<h>, <upd>) before the Wait at <line> and AddUpdater(<h>, <upd>) after it.' That is Manim's picture written in the items: the updater does not run through the wait, and its closure state carries across. A test applies the remedy and the scene builds.
>
> A scene with no updater builds as written under either value, because nothing steps."
>
> **V3:** "The refusal is mine and part 1's. It goes in the compile, beside F2's refusals, where the option is known, not in `Wait.__init__`: a Wait does not know its scene's clock. Message: "`Wait(frozen_frame=...)` takes effect only under Manim's frame clock; this scene uses the default clock." Remedy: "Set `Scene(frame_clock=\"manim\")`." It comes with a test that applies the remedy and builds. I withdraw my Q10 point 3, "recorded, and the emitter's call counts read static under either clock". I cannot vouch for a meaning in V5's heads. V5 names the head that gives `frozen_frame` a meaning under the default clock, if any (a covered wait with frozen_frame=True would have to hold its step clip over the wait). Whichever of that head and part 1 lands second removes the refusal."
>
> **C3's ruling.** Part 1 refuses `Wait(frozen_frame=True|False)` in a scene without the option, in the compile beside F2's refusals, in V3's words with V3's one remedy, and with its test. `V5`'s first emitter head after part 1 gives the argument its meaning under the default clock (True: no updater steps through the wait, each step clip over it holds; False and None: the default clock's own stepping), and removes that refusal in the same head, with `V3` reading the hunk. `V5`'s interim emitter refusal is not built: part 1's fires first, in one place, and covers a scene with no updater too. C3's reason: "the condition I set was that the argument is never accepted with nothing behind it, and between part 1 and V5's head only a refusal in the compile satisfies that for every scene; V5's meaning is the right one and is where it ends up."
