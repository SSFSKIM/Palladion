# C3: amendment of AD13 — the Python stepped bake (in force by the owner's ruling of 2026-12-12)

Written by `V5` for C3 after two architectural reads, and landed by C3 as a proposal on 2026-12-12. **In force since the owner's ruling of the same day** ("Approve both (Recommended)", on the two root exceptions it asks; the Phase 1 spec's Decision Record, 36ce78e2c): root `I1`'s escape rule and root `I2`'s step (6b) carry the exceptions, and the C3 composite's `AD13` and `AD3` carry this page's text. The page is kept as it was put to the owner, so where it says "proposed", "asked" or "would", read it as ruled, except what the table at the top of section (g) marks "at M2". What holds from when: M1 may be built now, and keeps `TIME_VARYING_READ`; the exception to `I1` and to `AD3`'s guard takes effect with M2; X or Y is decided at M2 by section (g)'s rule, and if the rule lands on Y, that form of `I2`'s step and the two items of root `I5` go to the owner then. The parent plan is `docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md` (`AD13`); the runs and counts it cites are in `docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/`.

<!-- V5's proposed amendment of AD13 for C3 (2026-12-11): the Python stepped bake, the fallback for updaters the tracer refuses.
     In force by the owner's ruling of 2026-12-12; Manim facts are from the pinned 0.20.1 through a real Scene. -->

## (a) AD13: the Python stepped bake (replaces the bullet at :338 and the "Not taken" clause of :340)

This section holds what X and Y share. Where they differ, the text says "under X" or "under Y"; section (g) sets them side by side and states the rule that chooses between them at M2.

- **`[binding]` A Python stepped bake: the fallback for an updater the tracer refuses** (`V5`'s, on `V3`'s timeline).
  - **Scope.** It carries:
    - every updater the emitter (`V5` head 1) refuses as untraceable, whatever the cause: a branch on a value; a conversion of one (`float`, `int`, `math.*`); state kept in Python and changed in place (an array, a list, a dict); a loop whose count is state; a numpy call with no IR form; a random draw; a `become`; an edit of control points;
    - every traced updater whose captured state a `Do` writes (section (d)): a traced updater holds what it captured as constants, so a `Do` would change nothing it does. It goes to the bake, never to a silent no-op.

    The traced step clip stays the form for every other updater that traces.
    *Reach:* by `V5`'s static scan of the owner's set, head 1 cannot trace the updaters of 1,346 of 5,130 scenes, in 438 files across 218 of 333 videos (the scan over-approximates what varies, misses updaters attached other than by `add_updater`, and does not model which refusal comes first; `docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/untraceable-totals.txt`). This is the route for most of the owner's updaters that do not trace, not a corner.
    *Why:* root `I1`'s Coverage sentence makes updaters "traced expressions or build-time bakes".
    *What stays refused for an updater, being Python or not:* a read that follows a runtime input (refusal 1); a step that makes or removes a mobject (refusal 4); a `Do` that edits a handle's base; and under X the third-kind reads, the split, and a moved span (refusals 2, 3 and 5). An updater is not refused for being Python alone.
  - **What it is: one more materialized input of the build** (C3's ruling 5; root `I2`'s clause below). A builder run compiles and builds the scene without its bakes, runs the author's own step functions unchanged on the author's own objects, once per call Manim makes on the frames the schedule below gives, writes what they wrote as a resource under a key, and ends. The build with the samples is a fresh run of the script. What the steps write is recorded:
    - each drawn property they change;
    - each number kept in Python that a traced expression elsewhere reads (an export: `gas.momentum` behind an `always_redraw` readout, which becomes a baked tracker).

    All bakes of one scene run in one loop. *Why:* updaters share Python state (a gas and the gauge that reads its momentum); stepped apart, shared state would advance twice or not at all.
  - **`[binding]` No Python state the bake touched is read by any later IR build.** *Why:* the bake runs the author's code on the author's objects, and a later read of them (a second compile's trace, an export's base, a helper that cached `self.last_wall_x = wall.get_x()`) would carry the bake's end state, or a time-varying value laundered into a constant, into the package. Process separation makes this hold whatever a walk of the state would miss; copying or restoring state in one process cannot (section (h)).
  - **`[binding]` Playback is a step clip** (C3's ruling on `V1`'s sizing). Under X, the build with the samples writes each recorded property as a `StepClip` whose step is `sampled(table, frame)` and ignores the previous value. The table is a constant the step reads, which `baked_sink` allows. Its `order` is the bake's place in Manim's update order. The step stage re-bakes the table by lookup, and render plays it through `sample_step` like any step clip, a discrete property holding within a frame. Under Y the stage records the writes as the clip's samples directly.
    - *Why not a `Sampled` clip over elapsed time:* that is no step clip, so the read rule ignores it. A traced step clip of lower order that reads the bake's output would take it at frame k in the second build, where Manim gives that reader frame k−1.
    - No schema member is needed.
  - **`[binding]` The schedule is one table, in one module, that both the emitter's tracer and the bake's loop read** (C3's ruling). With one copy it cannot drift. The emitter's plan (`updaters.py`'s `_Plan`, `_Planned` and `_Piece` on `c3/v5-updaters`) moves into that module as the table. It settles every rule a step clip obeys:
    - the frames a step runs on: frames f0+1..f1 of each solved span;
    - the zero step and Manim's dt under `frame_clock="manim"`;
    - the calls at a boundary between plays, **each marked before or after the body's statements** (C3's ruling 3; the facts are below);
    - the cut to the scene's lists (membership rules A-C);
    - the splits around a play that suspends or freezes;
    - the number of calls per frame under live copies, and what each call is bound to (below);
    - the `order` of each `Updater` in Manim's update order.

    The update order is what `V3`'s compile hands the emitter's hooks: `reachable` over the scene's handles in `scene.mobjects` order, each before its members (`timeline/compile.py:1272-1285` on `c3/v3-suspenders`). That order is static: it does not follow the list model's reordering when an object is added again. The step clips share that limit; it is a named difference of both forms, and it holds past a model stop.
    - **`order`:** one per bake, from the same numbering the emitter gives traced step clips. That numbering is Manim's update order: objects in scene order, then each updater by `Updater` key or by creation. A bake is one updater, so every property it writes, on any object, shares its one `order`, and those writes are a tie. Traced and baked updaters interleave in one sequence, and the read rule orders them as Manim does, with no special case. **The first build reserves the bakes' places in that numbering** (orders are dense per scene, step-clip plan :72), so a read tied with a bake takes the right side of it (C3's ruling 7).
    - **Never re-implemented in Python: the read side.** Whether a read at frame k takes k or k−1 is returned by `V1`'s read call, given the bake's `order` (section (c)). The loop iterates frames ascending and its bakes in `order`, as the table gives them.
    - *Advisory:* one parity test, in which an updater that traces is run once as a step clip and once forced through the bake. It should give bit-equal samples on head 2's frame-clock fixtures. It checks the loop's iteration against the stage's.
    - **Under Y** the stage iterates the same table, written into the clips.
  - **`[binding]` A boundary's calls, before and after the body.** From the pinned release (`manim/scene/scene.py`, `manim/animation/animation.py`, `manim/mobject/mobject.py`, `manim/renderer/cairo_renderer.py`), at a boundary between a play that ends and the next `play` or `wait`:
    - *Before the body's statements* (inside the ending `self.play`, before it returns):
      1. `animation.finish()` for each animation of the ending play (`scene.py:1376-1378`). `Animation.finish` calls `self.mobject.resume_updating()` where the animation suspended updating (`animation.py:225-227`), which calls `update(dt=0, recursive)` on that object and its family (`mobject.py:1211-1215`). Only the ending play's animated objects; a `Wait` overrides `finish` with nothing (`animation.py:628`).
      2. `self.update_mobjects(0)` on every entry of `scene.mobjects` (`scene.py:1379-1380`), unless the renderer skips animations (`skip_animations`, as `-n` and cached plays set it).
    - *After the body's statements* (inside the next `self.play` or `self.wait`):
      3. For a `Wait` alone that is not static: `self.update_mobjects(dt=0)` in `compile_animation_data` (`scene.py:1316-1318`). A static wait calls nothing and freezes the frame (`scene.py:1321-1323`; `cairo_renderer.py:114-118`).
      4. The first frame of `play_internal`, `update_to_time(0)` with dt = 0 (`scene.py:1364-1369`, `1687-1697`): each animation's `update_mobjects(0)` on its own other mobjects (the starting copy, the target: `animation.py:289-298`; a `Wait`'s is a no-op, `:634`), then `self.update_mobjects(0)` on the scene (`scene.py:1695`), meshes and scene updaters.
    - `Animation.begin` calls no updater (`animation.py:197-214`: it suspends updating and interpolates at 0).
    - So an object the ending play did not animate takes one call before the body and one after at a play-to-play boundary (two), and one before and two after before a non-static wait (three); an object the ending play animated with suspension takes one more before. These are the counts the step-clip plan's table gives ("2 at an ordinary one, 3 before a wait"), now split. A `Do` runs between the two groups. A counter or a toggle that a `Do` resets is right only with the split.
    - **Confirmed in the pinned release's full loop** (`V10`'s `boundary_toy.py`, in `docs/doperpowers/ledgers/2026-12-11-p1-c3-v10-census-runs/` with its output): one step `m.shift(RIGHT * st["v"] * dt)`, a body statement setting `st["v"]` after each play. Play 0 (`.animate`, 0.1 s): 9 frame calls on the copies (3 copies × 3 frames, the dot suspended), then on the dot one `resume` call and one after-loop call, both at dt 0, reading the old state. Play 1 (`Wait`, 0.1 s): one wait-entry call at dt 0, 3 frame calls, one after-loop call at dt 0, all reading the new state. Play 2 (`FadeIn` of another object): 3 frame calls and one after-loop call at dt 0, reading the newest state. Every call at the end of a play (finish, resume, after-loop) comes before the body's statements; the next play's calls, the wait's entry call included, come after. The first of each play's frame calls is item 4's, at t = 0 and dt = 0 (`np.arange(0, run_time, 1/fps)`, `scene.py:1087-1088`).
  - **`[binding]` Under a play that copies the object: what each call is bound to** (C3's ruling 2; the path rule, V5 plan line 109). Manim's copy of an animated object deep-copies its updaters, and `copy._deepcopy_method` rebinds a bound method's `__self__`, so during such a play each call is bound to the play's copy: the copy of the argument, and of what is reached through it or through a bound `self`, made at the play's start and dropped at its end. Closure cells and globals are shared with the original. The bake reproduces this as Manim does it: at a play's start the loop makes each live copy with Manim's own deep copy, calls the updater on it the table's number of times per frame, and drops the copy at the play's end. A deep copy here is parity, not a workaround. So state on the argument or on a bound `self` (a gas helper's velocities, when the helper's method is the updater) steps once per copy and is dropped with it, while closure and global state steps once per call, as in the published video. Which of a copy's writes reach the package follows the path rule: through the argument or a bound `self`, a write in the animated object's family is live, and anything else is a clone whose changes drop at the play's end. `V10` counts the population (FadeIn and FadeOut are 416 of the 452 time-step leaves on live copies, AD13 :335).
  - **`[binding]` What a step reads, and from where.** The step runs on running-value views: head 1's views (`mobject/animate.py`, and the trace views of `animation/updaters.py`) holding concrete doubles instead of traced expressions. They are the same objects, with the same recording of edits, so the bake and the tracer agree on which property a verb writes. A handle read inside a step is one of three kinds:
    1. **Served from the loop's running values.**
       - A direct property that a bake of the scene writes, its own or another bake's. The loop runs its bakes in `order` on shared Python state: a read of a property written by an earlier bake takes that bake's write of this frame; one written by a later bake takes that bake's write of the previous frame; within one bake, a read takes its own write so far in the call, as Manim's sequential code sees it. `m.get_x()` after `m.shift(v*dt)` returns the shifted value.
       - A box or a world position, **only where every transform component of the node and every ancestor of it, over the window, is bake-written or constant in the first package**; it is then the running transform applied to the constant local box (or computed from the bake's own points). A collection's box qualifies where every member's does.
       - The handle routing sends every read of a bake-written property to the loop's state, never to the engine. The builder passes the read call the set of every property any bake of the scene writes, and the call refuses a read whose reach meets that set (refusal 2), the backstop for a route the handles miss.

       A verb that needs a box to place something (`move_to`, `next_to`, `align_to`) takes it from these.
    2. **Served from the package.** Anything no bake of the scene writes and no clip of the scene animates into a box the bake also moves: a tracker, another object's transform, box or style, the scene's time. It is taken by the step clip's read rule (state 3 at the frame being stepped; the previous frame where the value can depend on a step clip of a higher `order`; the left limit at the end).
       - **Under X:** from the package built without the bakes (section (c)).
       - **Under Y:** from the stage's own state at that point of the order.
    3. **The third kind: refused under X, served under Y.** A value that depends both on what a bake writes and on something no bake writes:
       - a box or world position whose node has a transform component or an ancestor the timeline animates over the window (a `GrowFromCenter` or an `.animate.rotate` on a baked ball; a baked node whose parent the timeline moves);
       - a container's box whose members the bake moves while the timeline moves others;
       - a traced follower (an `always_redraw`, a live expression) of a baked object;
       - a layout pose over a baked node.

       Under X this is refusal 2. Under Y the stage has the bake's samples up to the previous frame, so it serves the value as it serves a step clip's. In M1, a read of this kind is a time-varying read and raises `TIME_VARYING_READ`, as `AD3` has it today.
  - **`[binding]` The split rule.** A property that a clip other than the bake writes **within or between** a bake's windows (an animation of the object between two windows of one updater; a play that freezes the bake's object, after which the piece "resumes from the play's end value"):
    - The piece after that clip starts from the engine's state 2 at the boundary: the bake's end value with the animation applied when the animation is relative. Under X neither source the loop has gives it: the package without the bakes holds base plus the animation, and the loop holds the bake's end without it. So **under X it is refused** (refusal 5), except where the step, at its first call after the clip that writes the object, sets every component of the property outright, and only the boundary's dt = 0 calls come between: X then takes the bake's own value, with the boundary frame a named difference (the narrowed split rule and its runs, section (g)).
    - **Under Y** the stage holds that state 2 itself (the bake's samples are its own up to the boundary, the animation's clip applied), and serves it as the piece's start, as it does for a split step clip.
    - A clip that writes the property before the bake's first window only is not a split: the window's start value is read from the package (state 2 at the window's start, by the read call) and set on the running views before the first step, as a step clip takes its s_0.
  - **`[binding]` Determinism** (C3's ruling 4). *Why:* the render-key cache keys frames by value, a build on another host must give the same package, and the build with the samples is a fresh run that must find the first run's request unchanged.
    - The builder runs the script under a fixed `PYTHONHASHSEED`, so iteration over a `set`, or a `dict` keyed by strings, is the same in every run (the project has met this before: `tex/matching.py:36`, `morph/matching.py:109`).
    - The global generators (`random`, `numpy.random`) are seeded from the scene's key when the builder starts, before the script runs. An author's own seeding then stands (a module-level `np.random.seed(7)` that draws initial positions before the timeline keeps the published video's draws), and an unseeded script draws the same values in every run.
    - Iteration that follows memory addresses (a `set` of objects with the default hash) is not fixed by either. The gate check below finds it.
    - **A gate check** builds each registered bake scene twice, in fresh processes, and compares the packages' bytes.
    - **Named difference, the first frame:** a bake's s_0 is the property's state 2, not a step's result (`step_bake.h:6-7` on `c3/v1-step-clip`), so a write at dt = 0 that does not depend on dt (a recolour, a toggle) cannot show on the window's first frame. The traced form has the same difference; the untraceable population is the one that does this most.
  - **`[binding]` The consistency property** (C3's ruling 1, under X; under Y it holds by construction). Every value a step takes from a handle that is not the step's own Python state, **the loop-served derived values (boxes, world positions) included**, equals bit for bit what the package with the bakes gives for the same read at the same frame, on the read rule's side. After the build with the samples, the builder reads each such value again and compares. A bake-written sample compares trivially; the real comparisons are the package-served reads and the boxes and world positions. The first difference fails the build with a new code, `BAKE_READ_CHANGED`: "<updater> read <value> at frame <k> as <a>, and the package with the bakes gives <b> (<what changed it>). Compute <value> in the step from the bake's own state." Refusal 2's reach analysis stays as the early refusal, with a precise message; the re-read is what makes the claim true, because reach cannot see a dependence baked at build (a layout pose, a captured read of an `.animate` that starts after the bake moved its object, a solve the samples move, a value that follows a bake's output through a traced follower, where reach stops at the follower's step). Refusal 3 (a moved solved span) is the check's first case: the spans are compared before any value.
  - **Refused, each with one remedy.**
    1. *A read that can depend on a runtime input* (`RUNTIME_INPUT_IN_BAKED_SINK`, root `I2`), under X and Y: "<updater> at <line> reads <value>, which follows the runtime input <slot>; a bake is fixed at build. Read in the step a value that does not follow <slot>." *Why:* the samples are constants in the package.
    2. *A read of the third kind* (a new code, `BAKE_READS_ITS_OUTPUT`), under X only: "<updater> at <line> reads <value>, which follows <property> of <node> that this scene's bakes write and <what else moves it> (<chain>); the package the bake reads holds <property> at its base. Compute <value> in the step from the bake's own state." *Why:* the package without the bakes cannot show what the bakes will write.
    3. *A bake whose playback moves a solved span* (`BAKE_MOVES_SOLVE`), under X only, as the consistency check's first case: "<updater>'s recorded <property> changes the solved span of <item> from <a> to <b> (<what reads it>). Give <item> a fixed length." *Why:* the samples were taken over the first build's spans.
    4. *A step, or a `Do`, that makes or removes a mobject*, under X and Y, until pools are designed (an amendment of their own; at most 126 of the core's 425 step scenes would use them, section (g)): "<updater> at <line> makes a <class> while it steps; a package has a fixed set of nodes. Make <n> <class> objects before the timeline and show or hide them in the step." *Why:* a package's nodes are fixed at build. (The owner's `add_molecule`, one of `Do`'s motivating cases, makes a mobject: `apchem-u3c03-ideal-gas-kmt-real-gases/source/style.py:222-232` builds a glyph, places it and adds it to `self.mobs`, and `remove_indices` beside it removes them; six of the owner's helpers define it. As a `Do` it is this refusal.)
    5. *A split* (a new code, `BAKE_SPLIT_BY_CLIP`), under X only, as the narrowed split rule has it (section (g)): "<property> of <node>, which <updater> steps, is also written by <item> at <line> within or between its windows, and <updater> does not set all of it outright at its next call; the bake cannot take the value <item> leaves. Set <property> in <updater> outright from the step's own state at every call with a positive dt." *Why:* the piece's start is neither the package's nor the loop's value (the split rule above).

    The step clip's `BAKE_INPUT_UNAVAILABLE` cases (a spring target, a morph's endpoint reading a stepped value) apply to the bake as to a step clip.
  - *Advisory, provisional:*
    - Record what is drawn, not the hidden state: positions, not velocities.
    - A path the step rewrites is recorded as control points where its verbs do not change, and otherwise refused by refusal 4's rule.
    - The build's cost is the step's own (measured at 0.1-50 s per scene for the owner's gas helpers) plus, under X, the reads, a second build and a re-read per scene with a bake. **The X cost is not measured.**

**AD3's guard, the exception (one sentence, after its table):** Inside the step or the `Do` callable of `AD13`'s Python stepped bake, a concrete read of a time-varying value (`TIME_VARYING_READ`) does not raise: it returns the value `AD13`'s bake bullet serves for the frame being stepped, and what the step computes from it reaches the package only as that bake's samples or exports.

**Root `I1`'s escape rule, the exception it would carry (appended to :59; the reader's wording):** "…except inside the step or a `Do` of `AD13`'s Python stepped bake of an updater the tracer refuses, where a `Time`-varying read returns its value at the frame being stepped, as the finished package evaluates it (verified at build). Its result enters the IR only as that bake's samples or exports, and no Python state the bake touched is read by any later IR build; a `RuntimeInput`-varying read stays refused there."

**Root `I2`'s order (the clause it needs, in item 5's shape: one more materialized input, not Python after the solve):**
- **Under X**, after step 6: "(6b) Python stepped bakes, materialized as speech is: a builder run reads the package of steps 5-6 built without them and writes their samples as a resource under a key; a fresh builder run builds the IR once more with the samples, and fails by name if its own request differs (`BAKE_REQUEST_DRIFT`), or unless the solve and every value read are unchanged (`BAKE_READ_CHANGED`). No Python state of the first run is read by the second, and no other Python runs after step 5."
- **Under Y**, at step 6: "(6) fixed-step simulation bakes, among them steps a builder run makes at the stage's request, whose reads the stage serves; the package holds their samples, and no Python state of that run is read by any later IR build."

Trunk's order runs Python only at the IR builds of steps 1 and 3, and step 6's bakes are the engine's. Under X the clause adds a third builder run whose input is the package of steps 5-6, a loop back through the solve that the build's checks close; under Y it adds a builder run inside step 6. Either is a materialized input of the kind speech already is, not Python reading the solve inside one build.

Two lines elsewhere repeat the old limit and change with it:
- AD13's `Sampled` bullet (:323, "The samples are constants that Python computes from base values … a time-varying read in them is `AD3`'s guard raising in the script") becomes, in the reader's wording: "A stepped bake's playback table holds the values its step wrote; every other table is computed from base values."
- The V5 plan's stepped-bake bullet (:136, "reads base values only") points at AD13.

## (b) How the bake learns its reads

- **`[binding]` Found by running the step; no declaration.** A read of the second kind goes through the handle (a tracker's `get_value()`, `get_center()`, a box), which in the bake resolves to a (node, property) of the package. *Why:* an author cannot be relied on to list what a step reads. Of 10 updaters that syntax had found reading nothing the scene moves, 7 did, through helpers and state the body sets (`AD13`'s reading of the census). A declaration that misses a read gives a wrong frame, not an error.
- **Under X, a read first met at frame k.** The builder pauses the loop at frame k and checks the read against refusals 1 and 2, which depend on the package only, so they are decided before any value is used. It asks `V1`'s read for that (node, property) over the bake's **whole** span in one call, then continues at frame k with the value at k. Nothing restarts, and that rests on one thing: the package the reads came from is the one the frames show. The consistency property in (a) is what checks it: a value served at frame k that the finished package does not give fails the build, so a restart is never needed. The cost is one call per distinct read per scene, never one per frame.
- **Under Y, a read first met at frame k:** the stage serves it at frame k from its own state, so there is no fetch and no check.
- *Advisory:* the fetch covers the whole span because a read met only at frame k may sit in a branch the earlier frames did not take.

## (c) What V1 provides, and where Python gets the solved spans

- **`pld-ir evaluate` on trunk is the right evaluator but not the batch read.**
  - It evaluates a built package with `SceneEvaluator::evaluate` at the start of each frame (`cpp/ir/tools/pld_ir.cpp:337-375`): state 3 only, every node and every property, as one JSON line per frame with hex-float strings.
  - It cannot give the left limit at the span's end, which the library already has (`SceneEvaluator::evaluate_in(t, InstantState::LeftLimit, ...)`, `cpp/eval/include/palladion/eval/scene.h:266`), nor select a set of properties, nor take the read rule's previous-frame side.
  - Python calls it only from tests (`animation/tests/golden.py:194`, `mobject/tests/test_closure_reads.py:133`, `timeline/tests/test_camera_view.py:234` and others). The builder's production path builds through the daemon's `build` job (`python/palladion/runner/__init__.py:390-397`, `cpp/daemon/jobs/src/jobs.cpp:1293`).
- **The solved spans.** The Python compile does not solve ("the solve stays the build's", `timeline/compile.py:5-6`; its `intervals` map an item to a core interval, not to frames, `:157`, `:357`). The build's reply carries only the scene's length and frame rate (`cpp/daemon/jobs/schema/jobs.fbs:53-65`). **Ruled (C3, on `V1`'s sizing):** `V1` adds a `spans` reply giving each interval's solved [start, end), in Flicks and in frames, from the evaluator's grid and clip bounds: about 40 lines on the same daemon door, a **second interface-ledger line**. Under `frame_clock="manim"`, `compiler.frames` (B2) already gives each root child's frames, so `spans` is needed only for an elastic solve under the default clock.
  - *Fact for `V1` and C3 to weigh:* the built package already carries every solved interval in `Baked.solved`, "parallel to `Timing.intervals`" (`cpp/ir/schema/package.fbs:1086-1087`). A builder that reads the file the reply names, with an item-to-index map from the wire writer, might do without the reply field.
- **M1 and the solve.** A bake reading base values only does not depend on where its span starts, but the frame-clock boundaries and a `Do`'s instant inside it do. M1 therefore always builds once without the bakes and takes the spans from that build, in the first builder run (section (h)).
  - *(2026-12-12, C3, for M1's plan to settle.)* Since this page was written the solve head's entry exists (`docs/doperpowers/plans/2026-12-12-p1-c3-v3-solve-orders.md`, B9: `pld-ir solve` and the daemon's `solve` job, on the compile's wire): it returns each interval's solved start and end in frames, parallel to `Timing.intervals`, from the build's own solver, with no package built. M1's plan says whether the bake's spans come from it, in which case the `spans` reply below is not built and one interface-ledger line falls away.
- **What `V1` provides under X: `read(package, bake_order, node, property, component, [f0, f1])`.**
  - At each frame k it returns the state-3 value at k's start when every step clip advancing at k that the read can depend on has a lower order than `bake_order`, and the value at k−1 otherwise. At f1 it returns the left limit. `bake_order` is required, and names a place the first build reserved.
  - It runs the step stage's own machinery for one read (`StateScene` with `walk_of`/`steps_reached`), at a cost of frames × plan.
  - For a (node, property) the package has no Read of, the evaluator synthesises the read entry (`read_groups` by node, channel and frame; C1's tables).
  - Refusal 1 comes from `facts_through_reads` (`cpp/eval/include/palladion/eval/reads.h:93`). Refusal 2 is the reach by evaluator step that `steps_reached` already walks, filtered by the set of the scene's bake-written properties; it is exact up to a traced step clip, where reach stops, which the re-read covers.
  - Size, by `V1`'s estimate: 200-300 lines of C++ in `cpp/eval`, plus its door: a daemon job beside `build` (with `pld-ir evaluate --read` for tests), whose reply format is an interface-ledger line, main's.
  - The consistency re-read uses the same call on the package with the samples, and computes the derived values (boxes, world positions) the loop served from the same evaluation.
- **What `V1` provides under Y:** section (g).

## (d) A body edit between plays

- **The native form first.** A flag or a scalar target that a step reads is a `ValueTracker`, set on the timeline by the instant form of its `.animate` (`t.animate.set_value(v)` at a point of the root `Sequential`, as `BASE_EDIT_AFTER_TIMELINE`'s remedy names for a base edit). A step reads it as a package read, so `gas.running = False` needs no `Do` when `running` is a tracker.
- **`[binding]` The item `Do(fn, *args, **kwargs)`** (`animation/`, on `Add`'s base), for what the native form does not carry (`row.hold()`, an in-place array target, a helper method that edits several arrays at once): zero length, a direct child of the root `Sequential` only (the updater items' rule and wording: "Put Do(<fn>) between two children of the scene's root Sequential."), with no clip and no presence change of its own. **It is scoped to Python state a bake reads.**
- **What it does:** the bake's loop calls `fn(*args, **kwargs)` at the item's solved instant, between the boundary calls that come before the body's statements and those that come after (section (a)). Reads of a handle inside `fn` are served as a step's reads are.
- **`[binding]` A `Do` and the traced updaters** (C3's ruling 3). A `Do` that writes a place a traced updater captured (`_Capture.places`, head 1) moves that updater to the bake (section (a)'s scope), never a silent no-op. *Advisory mechanism:* the first builder run compares, across each `Do` call, the values of every place a traced updater of the scene captured; an updater whose place changed is recorded in the request as moved, and the run starts again with it in the bake. Moves only add, so the runs end; how often more than one is needed is for `V10`'s count.
- **Refused:**
  - a `Do` that changes nothing any updater of the scene reads at build: "Do(<fn>) at <line> changes nothing any updater of this scene reads at build. Write the change as the scene's state before the timeline.";
  - inside `fn`, an edit of a handle's base (`BASE_EDIT_AFTER_TIMELINE`, its existing message: the remedy is the instant form on the timeline);
  - inside `fn`, a call that adds to the timeline;
  - inside `fn`, making or removing a mobject (refusal 4).
- *Advisory:* the name is Palladion's own (Manim has no item for it); `Do` reads as the plain statement it replaces. A translation puts one `Do` per run of body statements between two plays that no tracker carries.

## (e) Milestones

- **M1: the bake on base values only.** It is asked for now, and both designs use it.
  - **What either M2 uses unchanged (the core):**
    - the running-value views;
    - the shared schedule with its boundary split;
    - the live-copy binding;
    - `Do` and the native tracker form;
    - refusal 4;
    - determinism and its gate check;
    - the parity test against a traced step.

    The core is built behind the interface Y's callout needs: one call per order group and frame, given the due steps, their dt and call count, and their reads' values, returning the writes. Reads come from a source the caller supplies.
  - **What Y replaces:**
    - **the driver:** the first builder run's loop, the build without the bakes and its spans (the bullet "M1 and the solve" above), and the request, its key and the drift check (section (h), steps 1-3);
    - **the playback's form:** a `sampled(table, frame)` step over a table constant, where Y has marker clips that the stage fills;
    - **export emission**, which changes the same way;
    - **the mechanism of `Do`'s move** ("the run starts again"), where Y has its rebuild path.

    *Estimate, not measured:* about a third or more of M1. "Asked now" is therefore the core plus that X-shaped remainder. X keeps the remainder; Y discards it.
  - **Acceptance, besides the goldens:**
    - A test injects a read source whose values differ from the author's Python objects. It shows that every read of a bake-written property goes through the source.
    - The one exception is stated: a read, within one call, of a property that call has already written takes that write.

    The test is what makes `V1`'s binding for Y (section (g)) checkable before Y exists: in M1 the source and the objects otherwise agree, so a read that bypassed the source would pass every other test.

  A step's read of a time-varying value raises `TIME_VARYING_READ`, as `AD3` has it today. `AD13` authorises the loop and its playback. **`Do`, exports and the process structure are new and need this amendment** (AD13's bake records properties only, :338).

  Goldens: playback at every frame equals Manim's updater run frame by frame on the same function, for the gas helpers whose walls do not move.
- **M2: the reads.** X or Y, decided by section (g)'s rule.
  - **Under X:** `V1`'s read job and `spans` reply (two interface-ledger lines), the guard's exception, refusals 1-3 and 5, and the consistency re-read.
  - **Under Y:** the stage's external step and its session, the per-call timeout, the replaced parts of M1, the rebuild path, and the guard's exception.

  M2 starts after main has answered this amendment and the rule has decided. The rule needs the decisive pass and, if it lands on Y, `C1`'s answers and the owner's word (section (g)). Goldens: the piston and moving-wall scenes.

## (g) X or Y, and the rule that decides at M2

**What this amendment changes, and when.**

| Standing text | The change | Asked | Under |
|---|---|---|---|
| `AD13`'s bake bullet (C3 plan :338-340) | section (a): the Python stepped bake as the fallback; `Do`, exports, the process structure | now | both |
| `AD13`'s `Sampled` line (C3 plan :323) and the V5 plan's :136 | point at the stepped bake (section (a), "Two lines elsewhere") | now | both |
| Root `I2`'s order (design spec :72) | clause (6b), X's form: M1's first builder run builds without the bakes, takes the spans, then runs the steps, so M1 needs it | now, for M1 | X's form; Y's form (6) replaces it if the rule lands on Y |
| Root `I1`'s escape rule (:59) and `AD3`'s guard (C3 plan :96) | the exception for a time-varying read inside a bake's step or `Do` | now, taking effect with M2 (M1 keeps `TIME_VARYING_READ`) | both |
| Root `I5` items 1 and 2 | item 1: the builder answers the daemon's calls during a build it submitted; item 2: a per-call timeout that fails one job is a job failure, not daemon recovery | at M2 | Y only |

**Ruled (2026-12-12).** The owner approved both root exceptions, and the Phase 1 coordinator landed them at 36ce78e2c: root `I1`'s exception in this page's wording, and root `I2`'s step (6b) in X's form, with one clause added, that Y's form of the step and `I5` go to the owner if the rule at M2 chooses Y. Every row marked "now" is in force; the last row waits for the rule.

M1 cannot run its steps before the solve: the frame-clock boundaries and a `Do`'s instant are on the solved spans. So `I2`'s clause is asked now.

**Asked now:**
- the fallback: section (a)'s scope, the binding that no later IR build reads Python state the bake touched (section (h)), playback as a step clip, and one schedule table;
- M1 at its true size (section (e)).

**Decided at M2, by the rule below:** X or Y.

**Asked of the owner only if the rule lands on Y:** root `I5` item 1, and a reading of item 2 (see "If Y" below).

**The two designs.**

- **X: the builder reads ahead.**
  - *How it works:* the builder reads ahead from a package built without the bakes. It fetches each read over its whole span through `V1`'s stateless job, `read(package, bake_order, node, property, component, [f0, f1])`, and gets the solved spans in a `spans` reply. It then builds again with the samples and re-reads every served value (`BAKE_READ_CHANGED`).
  - *Refusals:* 1-5, and the step clip's `BAKE_INPUT_UNAVAILABLE` cases.
  - *Size (estimate):*
    - `V5`: large;
    - `V1`: 250-350 lines (the read job, `spans`, the reserved order places, the playback step);
    - `V3`: the `Do` placement and the item-to-interval index;
    - `C1` (K9): the runner's two runs.
  - *Build cost per bake scene:* two builder runs, the read calls and a re-read.

- **Y: the engine's step stage drives.**
  - *How it works:*
    - The emitter writes each Python updater's properties as step clips with an external step, a wire marker owned by the schema owner, from the same plan as any step clip.
    - At each frame, for each order group that holds external steps, the stage sends the builder the due steps, their dt and call count, and their reads' values, taken from its own state. It records the returned writes as samples, exactly as it records a traced step's.
    - One build.
  - *Refusals:* 1, 4, and the `BAKE_INPUT_UNAVAILABLE` cases, plus `pld-ir build`'s refusal of a wire with external steps unless it is given the recorded writes. Outside that daemon-free path, Y's refusals are a subset of X's.
  - *Size (estimate):*
    - `V1`: 310-500 lines;
    - `C1`: 400-700 lines, plus the parked session below;
    - `V5`: medium, plus the rebuild path;
    - `V3`: the `Do` placement;
    - `C1` (K9): the runner's session.
  - *Build cost per bake scene:* one build, plus a rebuild where the steps discover something.

**The rule.** Choose X if the decisive pass finds X's refusals, under the narrowed split rule below, in fewer than about 5% of the scenes with a bake (about 28 of the core's 557). Choose Y otherwise. The rule is subject to four conditions and a third input:
1. **`V1`'s two answers.** Neither condition fires as stated (below).
2. **`C1`'s answers** to the questions under "If Y". If `C1` rules that a session may neither hold the serial worker nor park, Y is out.
3. **Rebuilds under Y.** A `Do`'s move of a traced updater, an export and a pool are each learned only by running the steps. The proxies, over the core's 557 bake scenes, are upper bounds:
   - 40 have a traced author updater whose state the body edits between plays (a `Do` move);
   - 93 have one whose kept state another updater or a play changes (an export);
   - 98 have either (18%); the sample has 17 of its 294.

   Rebuilds terminate, because moves only add. "Routine" is measured against X, which builds twice in every bake scene: the condition fires only if scenes needing two or more rebuild rounds exceed about 5%.

   Y's emitter could avoid rebuilds by moving ahead of time every traced updater whose captured places a `Do` or a bake can reach, and treating each such place as an export. That costs Python steps, and slower builds, for updaters that would trace; it is not taken unless this condition fires.
4. **No wrong frame ships.**
   - In traced-only scenes, every pre-frame check stays before frame 1. `V1` says it does.
   - With external steps, a check may fire late (`V1`: refusal 7 is decided per read, on first meeting), but it fails the build before any sample is committed.

- **The third input, build time:** X's per-scene overhead (a second run, the read calls, the re-read) is **not measured**. M1's driver is X's, so timing M1's two runs on the goldens and three gas scenes, with the read calls modelled on V1's job, measures X's overhead. Y's is the stage's callouts times the per-call round trip, measured on the same scenes once the session exists.

**Why about 5%.**
- *On X's side:* a refused scene has a remedy. Each of X's refusals names one, and an agent rewrites the scene; where the remedy changes what is drawn, parity is lost in that scene.
- *On Y's side,* paid once:
  - the session;
  - a daemon-side timeout;
  - an amended root clause and a reading of another;
  - `C1`'s rulings;
  - checks that can fire after author code has run;
  - a rebuild path.
- *The line:* below about 5% of the bake's scenes, X's refusals are a handful per series, remedied once. Above it they are an authoring cost that recurs with each new scene and outlives Y's one-time costs. The figure is a judgment, stated so it can be argued.

**The narrowed split rule** (section (a)'s split bullet and refusal 5).
- *The refusal:* X refuses a split where the animation and the step write the same SDK property.
- *The exception:* X does not refuse when, at the step's first call after the animation that writes the object, every component of that property is set outright, and between the animation's end and that call there are only the boundary's dt = 0 calls. X then takes the bake's own value, with one named difference: on the boundary frame Manim draws the animation's end.
- *Backing runs,* of the pinned release through a real `Scene`, filed with the amendment:
  - **Outright position under an animation of position** (`docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/split_rule_same.out`, B1 and B2). The step's `dot.move_to(pos)` runs under `.animate.shift(UP)` and under `MoveAlongPath`. Manim draws the step's value on every frame of the play, because scene updaters run after the interpolation. The animation's end, (0.2, 1.0) and (0.2, 2.0), shows on the boundary frame only, and then the step's value returns.
  - **Outright colour under `Indicate`** (B3): the same, with one boundary frame.
  - **A step paused across the play** (B4): the animation's end shows on every paused frame, so X refuses.
  - **A relative step**, `shift(v*dt)`, within the window or between windows (`docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/split_rule.out`, A3 and A4): it carries the animation's end from then on, so X refuses.
  - **Different SDK properties** (A1 and A2). `Indicate` and `.animate.set_opacity` beside a position writer are not SDK splits. Manim's snap back on the boundary frame there is a named difference under both designs.
- *During the play,* the bake and the animation both write the property. The bake takes the order of head 1's rule for an updater beside an animation, which is V3's compile; Manim's order is "the step wins".

**`V10`'s count.**
- *Source and populations.* The source is the steps pass: the pinned release's full loop over 960 units, with V10's record and V5's `bake_reach.py` and `.out` in `docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/`. A bake is an updater V5's `untraceable.json` names, or a step V5 does not name. The populations:
  - core: 557 scenes with a bake (425 with a step);
  - sample: 294 (87);
  - control: 1 (1).
- *What both designs share,* over the core's 425 step scenes:
  - a step adds or removes a mobject, **at most** refusal 4 (the flag includes a `become`'s throwaway): 126;
  - the body edits a step's helper between plays: 160;
  - a step reads a value something else changes: 286;
  - a step reads another updater's write: 113;
  - a step runs on a play's copy, with state through its argument or `self`: 58.
- *Idle stepped object-frames:* 26.9%, median scene 1.9%, 56 scenes idle throughout. This is render-time item 1's lower-bound proxy.
- *What X may refuse and Y builds,* among the 431 bake scenes not flagged:
  - **At most 233 (54%); at most 138 without the scenes whose only shared writer is a fade.** The bound is 73 with a non-fade animation or a box read over another bake, 52 more reading an updater that is not baked, and 108 more with only a fade. A fade writes node `Opacity` in the SDK, and `Translation` or `Scale` only with `shift`, `scale` or `target_position`, or on a material node's opacity.
  - **198 have none of the record's classes.** This is not a count of scenes both build: the record does not hold mixed containers, a moved span, a layout pose, or refusal 1.
  - The sample: at most 206 of 284.
- *The decisive pass (asked here; run 2026-12-12, its outcome is the next bullet):* it will give X's refusals under the narrowed rule's exact condition, over the 557, 294 and 1 scenes with a bake: the figure the rule compares with about 5%. Its fields are `docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/decisive-fields.md`. It is piloted on the MacBook; the host run needs main's word.
- *The count's outcome (2026-12-12): the rule's count chooses Y.* Over the decisive record (852 units; `docs/doperpowers/ledgers/2026-12-12-p1-c3-v10-decisive-runs/`, with `figures.md` and the classifier there), X refuses at least 87 of the core's 557 bake scenes (15.6%; 37 of 95 videos) and at most 152 (27.3%) when every entry the record cannot decide is counted as refused; the line is about 28. It is a run of each item, read through the SDK mapping table in `figures.md`. By clause, in the 87 (a scene can have several): a split under the narrowed rule 34, a box read over the bake's own output under an animation 28, a traced follower of a bake 46. The outcome holds with the split clause left out (67), with traced followers absorbed into the bake as M1 does (56), and without the scenes refusal 4 refuses under both designs (50). The sample gives 58 to 93 of 294. The 32-object snapshot cap leaves 6 core scenes undecided, and the outcome is the same with them refused or built, so no rerun was made. `figures.md` also carries a "mapped" estimate of 133, which counts a step verb the table does not know as writing every property and so over-counts; it is not a bound. Condition 2 is answered below; condition 3 and the build-time input are open, and the X-shaped driver of M1 is built last because of this outcome (`docs/doperpowers/plans/2026-12-12-p1-c3-v5-m1-stepped-bake.md`, section 1a).

**`V1`'s answers** (`docs/doperpowers/ledgers/2026-12-11-p1-c3-frame-clock-runs/v1-bake-y-q1.md` and `v1-bake-y-q2.md`).
- **The step stage: yes.** An external kind enters at the order group (`step_bake.cpp` :275-363). A traced-only scene pays one always-false test per group per frame, which `StepBake.CostIsFramesTimesThePlan` and the `step_clip` workload check. A read with no `Read` in the package needs a synthesised entry in a side structure that only external clips use, 250-400 lines.
  - **`[binding]` if Y:** the builder serves every read of a bake-written property from the stage's values, never from its own Python objects. Otherwise two external steps see each other's writes out of order, a silent wrong frame. M1's injected-source test and Y's parity case (two external steps in order and one at equal order) hold it.
- **The daemon job: yes, with a named cost.** The route is the peer route, about 400-700 lines in `C1`'s files. The daemon has one serial worker (`job_queue.h:1-16`) and no daemon-side timeout: a hung step would stall every session's builds. So **a per-call timeout is part of Y.**

**If Y, the questions for `C1`, with V5's proposal for each.**
1. **Must a session hold the serial worker?** V5's proposal: it parks.
   - The job runs its stages through `layout` on the worker. `bake` and the tail (`blob`, `entity`, `finish`) then run on a session thread, with the blob-digest memo and the process counters under a lock, so the job never queues again behind another. Y8 then holds for both clients (`job_queue.h:12-16`).
   - It needs `bake_stage` and its own threads (`cpp/ir/src/build.cpp:422`) to share no mutable state with another job. A grep of the bake path finds no mutable statics; `V1` is to confirm.
2. **The per-call timeout.** V5's proposal: 30 s by default, set per build, about 750 times the slowest frame measured; it fails the job, not the daemon.
3. **Replay for a session job.** V5's proposal: `Replay::No`; the client resubmits.

**Answered (2026-12-12) by the platform design session, through the Phase 1 coordinator.** `C1` is closed and the daemon's jobs are `C12`'s. Y is not out. The rule the answers come from, binding, and the one `N4` keeps: a job never waits on its client while it holds anything another job needs (today the serial worker; under `N4` a device, a frame-production worker, a budget another job waits on, or a lock).
1. **It parks.** The job runs on the worker until its first call to its client, then gives up the worker role for good. The queue admits the next job and knows nothing about stages. Conditions:
   - a session is a property of the job's registration (a job that may call its client), with the call handed to the job's function as a handle, never a special case on the name `build`; one call in flight per session, answered in order, each numbered, so a late or repeated answer is refused by name;
   - a parked session touches no device, renderer or frame state, and runs on none of frame production's threads;
   - shared state: the blob-digest memo is already under its mutex (`build.cpp:524-525`, `:549`); anything a reply or a test reports as its own count (`g_typeset_calls`, `g_blob_hashes`, `build.cpp:37`, `:488`) is counted per job; `cpp/eval/src/step_bake.cpp:25` `groups_reversed` is confirmed by `V1` to be a test switch no build sets, or is made per build;
   - a closed connection ends the session at once and frees its build; that, not the timeout, is how a dead builder is detected;
   - the client's deadline rule (`client.py:749-752` reads any byte after Started as the result beginning) changes: the deadline clock runs only while the daemon holds the turn, from Started or the client's last answer to the first byte of the daemon's next frame, and the builder's own step time is not on it. The platform session restates Y8 in the spec.
2. **The timeout** is daemon-side, per call, set per build, 30 s by default, monotonic, from the call's last byte to the answer's last byte. It fails the job, not the daemon. With parking it guards only one session's memory and thread, so it may be generous and is never tightened for throughput.
3. **Replay:** `Replay::No` under its own job name, not a per-request exception on `build`. Binding: once a builder process has answered its first call, it never submits that build again, to any daemon. Recovery is a fresh run of the script, and each rebuild round is a new process and a new session.

*Ownership.* C3 builds the session on leave: `cpp/daemon/jobs/` (the build job's part) on the platform session's leave under the conditions above; `cpp/daemon/core`, the ipc wire, `cpp/daemon/cli` and `python/palladion/client` on the coordinator's leave to the lane that builds Y's session, under the same conditions, each edit named in its slot request, with a read at high on the daemon and client parts. Until `N4`'s budgets exist the stage's thread count is the request's and nothing caps the number of sessions; Y's pull request states that limit. *Weighed and not taken by the platform session:* the step stage in the builder's own process (a native module), which removes the session but puts a second engine image in the builder. The coordinator is putting root `I5` item 1 and the reading of item 2 to the owner, conditional on condition 3 and the build-time input not overturning Y.

**Ruled by the owner (2026-12-12; landed by the coordinator at ec8c8eba0): root `I5` is approved for Y.** Item 1: the builder also answers the daemon's calls for its stepped bakes during a build it submitted. Item 2: a per-call timeout that fails one job is job failure. Root `I2`'s (6b) now states Y's form, with X named as what returns if condition 3 or the build-time input overturns it; `I5`'s change is withdrawn too if that happens. The interface ledger's Y8 row carries the session rules above as the contract, in force from the landing that adds the session. The X-only driver is not built unless a measurement overturns Y, and condition 3 and the build time are measured as early in M1 as they can be.

*`V1`'s confirmation on shared state (2026-12-12, from trunk's code, read and searched, not run).* `groups_reversed` (`cpp/eval/src/step_bake.cpp:25`) is a test switch no build sets: its one setter is called only from `cpp/eval/tests/step_bake_test.cpp`. Making it per build is an option on the stage's entry threaded to its one read (`:259`), needed only if a test wants two concurrent stages in different orders. No build-reachable process-wide mutable state affects values: `cpp/eval`, `cpp/ir`, `cpp/curve` and `cpp/scene` hold no non-const function-local static, and the process-wide globals are four test switches that no build sets (`groups_reversed`, `g_clip_reuse`, `g_static_path`, `g_curve_reuse`), two diagnostic counters that sum across jobs (`g_clip_entries`, `g_curve_samplings`, so a test that asserts a count does not run beside another job), and one cached read of an environment variable (`g_self_check`). Everything else mutable is per evaluator or per call. **The condition Y states:** two jobs in the stage at once each have their own `SceneEvaluator` and package. Y's head pins it with a test that runs two step stages concurrently on two packages and compares each with its serial run.

*The two measurements that can reverse Y, as they stand (2026-12-12; `docs/doperpowers/ledgers/2026-12-12-p1-c3-v10-decisive-runs/y-measurements.md`, with `rounds`, `callouts` and `rtt` beside it).* **Condition 3:** a bound from the decisive record's read edges (a run): 7 of the core's 557 bake scenes need a second rebuild round (1.3%, against a line of about 28), 162 need one and 388 none; the sample has 3 of 294. The record follows drawn objects only, so the bound does not see one updater reading another's Python state, pool growth, or a move that depends on a value a bake computes. **Build time:** a Unix-socket round trip measured on `palladion-cpu` with Python at both ends is 6.5 to 8.4 µs (a run, an upper bound on the transport); with the baked calls per core scene from the record (median 1,602, p90 4,863, maximum 32,204) the transport is about 11 ms, 40 ms and 0.27 s a scene (a model); X's second builder run is not measured. The coordinator's reading: both are far enough from reversing Y that Y's session is built now. The exact rounds count covers translated scenes, of which none with a bake exists on trunk yet, and the record's bound covers the corpus. A Manim-side run that would close the bound's first gap was proposed and is not made: condition 3 already names what Y does if it fires (moving the reachable updaters ahead of time), so the run would not change what is built now. Y's build reports its rounds per scene, so the corpus is counted as scenes are translated.

**Ruled by the owner (2026-12-13, about 10:10Z): "Keep Y with the table."** The question was how the bake's reads are served: the stage page's closed table of read versions, X, or the coordinator's fallback (the builder computes Manim's animation values itself, so no value crosses between the builder and the stage), set side by side by `V5` for C3 and the coordinator (sha256 eb0e8258fb2ab41a; the page is not in the repository). Its figures, over the core's 557 bake scenes and beyond the gates all three share (the surface the SDK does not yet run inside a step, and refusal 4): the table refuses 103 by the census's own admissions, and 111 (19.9%) under the frozen stage page's admitted cells, 113 (20.3%) counting also the reads made by methods the SDK refuses today as if they were built, each counted from a run of every scene (`V10`'s recount over run 6, `frozen_page_price.py`, output sha256 d373ba09390393ac); X refuses 87 to 152 (the decisive record, above), and its remedies rewrite scenes, some with a picture other than the release's; the fallback refuses fewer than the table only once four animation classes (`.animate`, `FadeIn`, `FadeOut`, `Create`) are implemented to the release's values, which leaves 85, and refuses none only with all fourteen, while a value it gets wrong is a wrong picture that nothing refuses. **The read table's refusal price no longer returns to X; (6b)'s named reversal stands.** The figures the owner ruled on gave T2, rule 2's lift as `V1` reads the code (about 80 lines and 60 of tests, an estimate), at most the 47 scenes rule 2 alone refuses, leaving at best 64. **Restated the same day** from `V10`'s rule-2 path run (69 scenes, 269 read keys, a run; the animation's change survives in 183 keys and is dropped in none): at best 64 now needs two lifts, not T2 alone. A lift ahead of T2 (the schedule's per-frame write rule, rule 2 narrowed to a write that is the frame's last, and one sentence in F3, together; the stage page, section 8) returns 20 of the 47, and T2 at most 25, 17 to 19 by `V1`'s tally. These are tallies of the run's per-key flags under `V1`'s and `V5`'s readings, not counts, until `V10`'s per-key tags make them counts. The ceiling, 47, is unchanged, which is why the ruling stands. The fallback's classes come only as lifts after these, each admitted against `V10`'s generated oracle.

**If Y, for the owner:**
- *Root `I5` item 1* becomes: the builder is short-lived; during a build it submitted, it also answers the daemon's calls with its steps' writes.
- *A reading of item 2* ("a fault or a timeout ends every job then running"): a per-call timeout that fails one job is ordinary job failure, because the fault is in the client's process. It is not daemon recovery, so crash-only stays the daemon's one recovery mechanism.
- *Under X,* item 1's "only output" is read as including the samples, a resource the IR references.

**Pools** (refusal 4 holds for at most 126 of the core's 425 step scenes) are an amendment of their own after this one is judged.
- Under X, the first builder run sizes a pool.
- Under Y, a provisional build fails the stage by name on overflow, and rebuilds until it fits, growing the bound.
- Both carry what a made member looks like into the second package as recorded data.

**Not built under either: stepping against the render engine at render time.** Frames stay a function of the package alone (root `I3`).

## (h) The process structure (C3's ruling 5)

- **`[binding]`** No Python state the bake touched is read by any later IR build (section (a)). Copying the state into the bake (it misses class attributes, other modules' globals, the generators' state, what a helper reaches only when called, `is` relations to handles) and restoring it afterwards (the same walk's blind spots, and a missed restore is silent) are both not taken.
- *Advisory mechanism:* the bake is a step of the build's materialization, as speech is (root `I2` steps 1-3; `SPEECH_REQUEST_DRIFT`, `python/palladion_materializer/src/palladion_materializer/formats/drift.py`, driven by `orchestrate.run`).
  1. A builder run of the script, under the fixed `PYTHONHASHSEED` and seeded generators, compiles the scene, builds it without the bakes, runs the loop on the author's own objects, and writes the samples as a resource under a key: the state hash at the timeline's assignment, the frame rate, the clock option, the solved spans, and the digest of the served reads. It writes the request (the key and the moved traced updaters) first, as a build writes `requests.json` first, and ends.
  2. The build with the samples is a fresh run of the script. It computes its own request, finds the samples by that key, and fails by name if its request differs (`BAKE_REQUEST_DRIFT`: "the bake of <updater> was recorded for <key part> = <a>, and this run gives <b>. Make the script give the same state when the timeline is assigned."; the script is not required to be deterministic, and this is where a script that is not fails). The spans and the served reads in the key are a function of the package without the bakes, so the second run checks them by the re-read rather than by rebuilding without the bakes.
  3. The samples are a build product under the cache root (`$PALLADION_CACHE_DIR`, `bakes/<key>`), not a lock entry: nothing is spent, and the package carries the tables as constants.
- **`_to_wire` in one process** (the tests compile one scene object twice) takes the samples as given (`_to_wire(samples=…)`, the tests' form) or refuses with "the scene <stem> has Python stepped bakes, which need two builder runs. Build it through palladion.run." (a new code, `BAKE_NEEDS_RUNNER`). A second compile in one process never runs a bake.
- **Files it touches:**
  - `python/palladion/runner/__init__.py` (K9's, `C1`): the re-run of the script under the fixed hash seed and seeded generators (a bootstrap that sets both before the script's first line, since `PYTHONHASHSEED` is fixed when the interpreter starts), the two runs, the request file and its drift check, and the exit status between them. **An ask of `C1`, not an edit.** `C6`'s driver needs no change if the runner makes the two runs itself; each build `orchestrate.run` starts is then one such pair.
  - `python/palladion/timeline/scene.py` and `python/palladion/core/scene.py` (`to_wire`, `V3`'s and `C1`'s): the samples parameter and `BAKE_NEEDS_RUNNER`. An ask of each owner.
  - `python/palladion/animation/` (`V5`'s): the loop, the request and its key, the samples' resource, `Do`.
  - `cpp/ir/diagnostics/c3.toml` (C3's): `BAKE_READ_CHANGED`, `BAKE_READS_ITS_OUTPUT`, `BAKE_MOVES_SOLVE`, `BAKE_SPLIT_BY_CLIP`, `BAKE_REQUEST_DRIFT`, `BAKE_NEEDS_RUNNER`.
  - The interface ledger (main's): the request format beside `palladion.requests/1`, if `C6`'s driver is to see it.

## (f) What the bake costs at render, against a traced step (owner's rule of 6dcc775b9: a constraint that caps rendering speed is measured)

Facts from `cpp/eval` on `c3/v1-step-clip` (49a8a1a1, PR #284) and trunk:

- **Both forms render from samples, in any order and in parallel.** A step clip's recurrence, read rule and order groups run only in the build's step stage (`cpp/ir/src/build.cpp:397-455` on V1's branch, `step_bakes` after the springs and before the morphs; `cpp/eval/include/palladion/eval/step_bake.h:1-30`). At render a step clip is `sample_step` (`cpp/eval/src/bake.cpp:276-296`): one sample read by frame index, and for a shutter step inside a frame a tween between two samples (`scene.cpp:1416-1420`). The bake plays back as a step clip over its recorded table, through the same `sample_step`. Per property per shutter step the two are the same work; no frame depends on another in either.
- **The static path: no difference.** `ClipEval::holds` (`cpp/eval/src/scene_impl.h:109-118` on V1's branch) is what the static path (K1.e) asks of a clip. A step clip of a discrete property holds within a frame (`scene.cpp:1142`, `ce.holds = info->discrete`); a continuous one varies. The bake plays back as a step clip, so the bake and a traced step behave identically here. A `Sampled` clip over elapsed seconds would have varied for a discrete property (`progress_clip_varies`, `cpp/eval/src/reads.cpp:287`; used at `scene.cpp:1091` on trunk), which is one more reason for the step-clip playback.
- **Package bytes.** Per drawn property both store one double per component per frame: a step clip's `BakedTrackData` (`bake.cpp:270`, values without derivatives); the bake also keeps the table its step reads, about the same size again until `V1` lets the re-bake share it. 60 dots × 3 components × 1,231 samples × 8 B ≈ 1.8 MB either way. The traced form adds every piece of hidden state as a stepped value of its own (a velocity is a `Tracker` with its own step clip under head 1's remedies): another ≈ 1.8 MB for 60 velocities, plus the step expressions. The bake records only what is drawn or read by a traced expression. *Estimate from the sample size; not measured on a built package.*
- **Evaluation of hidden state at render.** `SceneEvaluator::evaluate` returns every node of the package (`scene.h:252`; `EvaluatedScene` parallel to the package's nodes, `cpp/ir/tools/pld_ir.cpp:375-377`). A traced velocity is a `Tracker` node with a varying step clip, so it is evaluated at every shutter step though nothing draws it; the bake leaves no such node. *Not checked:* whether the renderer's prepass evaluates only what a draw reaches; if it does, this cost is nil.
- **Build time** is where the forms differ: the step stage's cost is frames × the steps its reads wait for (`step_bake.h:21-23`); the bake's is the Python step's own (measured 1-40 ms a frame for the owner's gas helpers, 0.1-50 s a scene) plus one read call per distinct read.

## Render-time costs of current rules

Each a rule of head 1 (`c3/v5-updaters`, 2bff0bab) or of the plan, what it costs at render, and what lifting it buys.

1. **Every write is a step clip, a constant one included.** The emitter makes each edited property one step clip (`updaters.py` module docstring, "each edited property of each node becomes one step clip"). A continuous step clip varies over its whole window (`scene_impl.h:109-118`), so a write whose step is constant (an updater that sets a colour or an opacity each frame) or one whose samples stop changing (a follower whose target stands still through a wait; a gas paused by `running = False`) keeps its node off the static path for the window, evaluated at every shutter step. *Lift:* (a) the emitter writes a step that reads neither `s.value`, the frame period, time, nor a live read as a constant clip that holds (V5, no engine work); (b) the static path decides `holds` per frame from the baked samples, true where samples i and i+1 are equal (V1; applies to step clips and bakes alike). (b) is the larger: it makes every stepped node static wherever its updater is idle. *A lower-bound proxy* (V10's steps pass, section (g)): 26.9% of the core's stepped object-frames are idle while attached (189,410 of 703,955), skewed by scene: median 1.9%, p75 47.2%, 56 of 425 scenes idle throughout. It counts per updater and attached family and leaves followers out, so the true share is likely higher. Lift (b) is worth proposing to V1 on that figure, after this amendment is judged; (a) covers only the constant writes inside it.
2. **Hidden state as trackers.** The refusals for in-place arrays ("one ValueTracker per component") and for a number on a forked object ("Keep <name> in a ValueTracker…") send the author to `Tracker` nodes with step clips, evaluated at render though not drawn (above). For 60 particles that is 180-360 extra varying tracks. *Lift:* the bake (this amendment), which keeps hidden state in Python at build; or, for state that stays traced, an engine pass that drops from render evaluation a stepped value nothing drawn reads (V1; it is in the package for the bake only).
3. **Followers over the whole window (membership rule B).** A follower is emitted over its whole attachment, whether its object is on or not, so its step clip is evaluated on frames where its object is off. Cost: one sample read per frame per property while off; negligible unless the prepass evaluates undrawn nodes (not checked). *Lift:* cut a follower to the on-lists spans where the model gives them; costs nothing in parity (an off object is not drawn). Not worth a head on its own.
4. **Linear mixing between samples.** Both forms mix linearly between frame samples at shutter steps, which the closed form (a `ProgressClip` of elapsed seconds, for a constant-rate `shift(v*dt)`) would evaluate exactly. This is a correctness-of-blur point, not a speed cost: the mix is cheaper than an expression. No lift proposed.
5. **The plan's `frame_clock="manim"` k-fold steps and splits around plays** cost build time only (`step_bake.h:21-23`): the composed expression runs in the step stage; render reads one sample either way.

No rule of head 1 sends an author to a form that is slower at render than the form it refuses, except item 2, which the bake removes.
