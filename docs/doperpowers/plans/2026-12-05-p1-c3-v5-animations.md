# C3.V5 — Animation vocabulary: execution (2026-12-05)

> **Cites:** `docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md`, child `V5`. That section, with `AD5`, `AD7` and `AD8` there, is the design and the acceptance; this file is their execution and is kept current by `V5`'s executor. The composite has one writer, the `C3` design session. A clause that does not fit the code or the pinned Manim source is a finding to bring to that session, not a seam to build around.

## Purpose

When `V5` is on trunk an agent that knows Manim writes `Create`, `Write`, `FadeIn`, `Indicate`, `Rotate`, `ReplacementTransform` and the rest as it always has, as values on a timeline, and gets Manim's motion: the same points and style at every frame of a whole-frame run, the run time and lag Manim's constructor would have computed for that subject. Nothing runs per frame in Python. Each class is a compile from Manim's arithmetic to what the engine evaluates: a clip that is an expression of progress and of the state at its start (`AD7`), a trim, a warp or a morph (`AD8`).

## Progress

- [ ] M1 — animations of properties: fading, growing, rotation, movement along a path, the tween-shaped transforms, indication.
- [ ] M2 — reveals: `Create`, `Write`, `DrawBorderThenFill` and their kin, passing flashes, the letter and word animations.
- [ ] M3 — morphs: `ReplacementTransform` and its family, Manim's family alignment, `TransformMatchingShapes`.
- [ ] M4 — warps: the homotopies and the pointwise functions.
- [ ] M5 — time and what is left: `ChangeSpeed`, the registered cases of `Succession`, a property as a function of progress, a spring on a collection; whole-branch review at `high`.

## Plan of Work

### Before M1: the harness, and one class of each kind

- **Goal and observable result:** a golden harness in `V3`'s format (`Z5`) that runs a Manim animation on a composed subject for a whole-frame run and records, at every frame, the subject's control points and style from Manim's own `interpolate`; and a comparison that builds the Palladion scene to a package, evaluates it at the same frames and compares what the engine would draw (the evaluated geometry and paint of each node, in scene coordinates) within 1e-9. One class of each kind passes it before the rest is written: a property animation with a pivot (`Rotate` about a point), a reveal (`Create`), a morph (`ReplacementTransform` of a square into a circle), a warp (`Homotopy`).
- **Why first:** every class after it is the same compile with different arithmetic, and the comparison is in evaluation of the built package, not of what Python intended to emit. A kind whose pilot cannot pass is an engine finding for the design session before sixty classes are built on it.
- **Defaults are Manim's as executed** (`AD5`): the harness records run time, rate function and lag ratio from the constructed Manim animation, a short and a long `Write` among the cases, and the counterpart computes the same from its subject.

### M1 — animations of properties

- **Rows:** `FadeIn`, `FadeOut` (shift, scale, target position); `GrowFromPoint`, `GrowFromCenter`, `GrowFromEdge`, `GrowArrow`, `SpinInFromNothing`; `Rotate`, `Rotating`; `MoveAlongPath`; `FadeToColor`, `ScaleInPlace`, `ShrinkToCenter`, `CyclicReplace`, `Swap`; `FocusOn`, `Indicate`, `Flash`, `Wiggle`, `Circumscribe`, `Blink`, `Broadcast`; `Add`. The `.animate` methods of the table's 57 that `V3`'s builder does not already give.
- **Goal and observable result:** each is the state-at-start clip of `AD7`, per node and property: its end an expression of the value current at its start and of what it captured then (the pivot a group turns or scales about after its members have moved). A subject that is a collection animates its members with Manim's one about-point. A turn about a point keeps its distance from the point at every frame, where Manim's `.animate.rotate` cuts the chord (the table names that difference; `Rotate` is the same in both).
- **Interfaces it consumes:** `Z4`; `V3`'s timeline (the animation base class, groups, presence and paint slots); `V1`'s state-at-start clip and captures.
- **A combination the engine's transform cannot hold** (a shear by `.animate.apply_matrix`, a stretch about an edge of a turned object) raises a diagnostic naming the warp or morph form. It never approximates.

### M2 — reveals

- **Rows:** `Create`, `Uncreate`, `DrawBorderThenFill`, `Write`, `Unwrite`, `SpiralIn`, `ShowIncreasingSubsets`, `ShowSubmobjectsOneByOne`, `ShowPassingFlash`, `ShowPassingFlashWithThinningStrokeWidth`, `AddTextLetterByLetter`, `RemoveTextLetterByLetter`, `AddTextWordByWord` (by word: the table's `better` row), `TypeWithCursor`, `UntypeWithCursor`.
- **Goal and observable result:** a reveal is the trim range of `V2` (Manim's proportion of curves in the default theme) with Manim's lag over the subject's drawn members, the stroke-then-fill of `DrawBorderThenFill` and `Write` as Manim times them.
- **Drawn members come from the family** (`Z4`): a reveal asks its subject for its members with points and animates each. A typeset node that has declared no glyph nodes is one member and is drawn as one path. `V6` makes an equation declare glyph nodes when a per-glyph animation uses it (`AD10`); until then test per-glyph timing on collections of shapes and on `V2`'s stand-in for bound glyphs.
- **Decide and report:** `Create` on a `DashedVMobject`. Manim reveals dash after dash; `V2`'s trim measures along the whole undashed path, so the gaps take time. Either a named difference on the row or a trim mode by dash, which is `V2`'s to add: bring the two side by side to the design session.

### M3 — morphs

- **Rows:** `ReplacementTransform`, `TransformFromCopy`, `ClockwiseTransform`, `CounterclockwiseTransform`, `FadeTransform`, `FadeTransformPieces`, `TransformMatchingShapes`. The general rows that are not built (`Transform`, `MoveToTarget`, `ApplyMethod`, `ApplyFunction`, `Restore`, `TransformAnimations`) raise through `V3`'s idiom table; what they name must exist: `mob.animate.<...>`, and `mob.state()` with `mob.animate.restore(state)`.
- **Goal and observable result:** which leaf morphs into which is decided here, in Python, by Manim's family alignment (the port of how `Transform` aligns two families, null and repeated members included); the point alignment of each pair is the build's (`V2`'s morph source, Manim's rule by default, the topology-aware rule opt-in). Presence passes from source to target and the target takes the source's paint slot (`V3`). In-betweens equal Manim's goldens at every frame for the registered pairs, path arc included. `TransformMatchingShapes` pairs by Manim's key of the base state (`AD8`), from the points Python holds for a shape and from the producer for a glyph, on registered pairs of shapes and equations that no clip has turned or warped.
- **Refused, by its code:** a runtime input in anything a morph bakes; an endpoint that is itself a morph (`AD8`).

### M4 — warps

- **Rows:** `Homotopy`, `ComplexHomotopy`, `SmoothedVectorizedHomotopy` (the table's `better` row: the pinned class raises), `ApplyWave`, `PhaseFlow`; `ApplyPointwiseFunction`, `ApplyPointwiseFunctionToCenter`, `ApplyComplexFunction`, `ApplyMatrix` (also as `MatrixTransform`).
- **Goal and observable result:** the function is traced once into the warp's map (`AD8`). The homotopies apply their function at each progress. The pointwise functions build a target once in Manim and interpolate to it: here that is the warp whose map is Manim's path between a point and its image, straight or along the arc (`ApplyComplexFunction` takes its arc from the function's value at 1); with the engine's carried handles it equals Manim's interpolation of each handle. A function that cannot be traced is refused with the reason and the bake it could use; it is not sampled silently.
- **`PhaseFlow`.** Manim advances the object by one Euler step per frame, so its result depends on the frame rate. The table promises the same steps at the scene's frame rate, taken once: it is a stepped bake of the points (`AD13`, M5's form), unless a bounded loop in the map turns out simpler; say which before building it.
- **Also here:** a control-point edit on a typeset node before the timeline (`make_smooth`, `apply_function` in the base state), which `V3` refuses as not yet available, is a warp at the scene's start.

### M5 — time, and what is left

- `ChangeSpeed`: a time remap of the animations it holds, computed at build.
- The cases of `Succession` and of group rate functions that Manim leaves to its sampling (`AD5`: a group rate function that decreases or stops short of a member; a `Succession` with a lag ratio other than 1): register what you build for each, with Manim's frames beside it.
- A property as a traced function of progress and of elapsed seconds (`AD13`): the form `UpdateFromAlphaFunc`'s diagnostic names, and the one a `dt` updater that is a closed form of elapsed time is written in (a clock tracker, a steady turn). Its name is Palladion's own: propose it to the design session with two scenes written in it.
- A traced step (`AD13`'s step clip): the form for an updater that keeps state and whose step traces, whatever it reads; the engine iterates it at build. The emitter's obligations are in `AD13` and bind this form: stepped tracks in Manim's updater order; two updaters on one property composed or refused; a step clip split around an animation on the same object, since the pinned Manim suspends that object's updaters for it (`Animation(suspend_mobject_updating=True)`); the state-at-start clip's parameters plus the frame period. Goldens are taken within one `play`, counting that Manim's first frame there has a zero step (`Scene.update_to_time`), and the two named differences of `AD13` are stated in the diagnostics' text where an author would meet them. Under `Scene(frame_clock="manim")` (`AD5`; the owner's ruling for translations) this form takes a zero step, and elapsed time does not advance, on the first frame of each child of the root `Sequential`: build it with what exists (a step clip per item whose last step is zero, or elapsed time less a counter stepped at each boundary), and bring the design session a reason before asking for a member. Each stepped form declares its span to the compile (`V3`'s hook), which is how a wait it covers gets Manim's stepped frame count. Goldens across plays are taken with the option on. `V1` builds the engine side and the Python handle; this form waits for it.
- A stepped bake (`AD13`): a Python step function that cannot be traced and reads base values only, run at build once per frame, from the base state, played back as sampled functions of elapsed time. It is how an updater that steps a state (the author's own class with a `step(dt)` method, a state machine, an integral of another value) is written. Goldens: its playback at every frame equals what Manim's updater gives run frame by frame on the same function. Settle and state: the length of a bake on an elastic clip (its stated bound), what a seeded and an unseeded random step function mean for a reproducible build, what is recorded when the function edits a handle (which properties; control points when the verbs do not change), and the refusals `AD13` names. The name is Palladion's own: same proposal.
- `SpringTo` on a collection: one displacement shared by every member, so the collection's centre arrives at the target (`V3` refuses it until this).
- `MaintainPositionRelativeTo`, `UpdateFromFunc`: their diagnostics name `always` and the expression form, which are `V3`'s; check that the forms they name build.

## Notes and pitfalls (advisory, provisional)

- **Whose files.** `python/palladion/animation/` and `morph/` are yours (`animation/fading.py` and `spring.py` came from `V3`'s first pull request with `AD12`'s constructors, which do not change). The animation base class, the groups and the compile are `V3`'s in `timeline/`; the engine's clips, trim, warp and morph are `V1`'s and `V2`'s. What you need changed there, ask its executor; what changes the design comes to the design session. Shared list files are edited by appending only.
- **Not yours:** `ChangingDecimal`, `ChangeDecimalToValue` and `TransformMatchingTex` are `V6`'s, with the numbers and the syntax trees they stand on.
- **A constructor does not resolve its subjects.** It checks only that each is a handle; families are walked at compile (`V3` states the rule in the `Animation` base). A lazy selection of an external equation handed to an animation must not meet the cold cache before the hand-over's batch runs.
- **A clip on a property that follows an expression** suspends the expression for the clip and lets it resume after (`AD7`: the clip is absolute with `Clip.release`, written by `V3`'s compile, which also freezes a followed property the animation does not write; the classes the pinned release constructs with `suspend_mobject_updating=False`, `ChangingDecimal`, `UpdateFromFunc`, `MoveAlongPath`, `PhaseFlow` and the letter-by-letter text animations, turn it off here too); a stateful updater is a step clip split around the animation and resumed from its end (`AD13`).
- **Equations with declared glyphs** (`V6`): paint does not inherit in the evaluator, so a paint clip on such an equation is written on its glyph nodes; a per-glyph animation calls `eq.declare_glyphs()` and takes the glyphs in the typesetter's order, a following number's slot counting once; the transform family takes a part as a source directly, since a copy of a part cannot be added to the scene (the `TransformFromCopy` idiom meets this).
- **Paint order** is `AD5`'s: placements in tree order, with a rank stepped at a re-placement. An animation that introduces places its subject; one that removes does not.
- **An instant has three states** (`AD7`): read which one a start, a capture and an end value read before writing a class whose end depends on something else that moves.
- **Two members of a lagged group on one object** compose per property here and by last whole-object write in Manim (`AD5`): goldens for groups use members on different objects, and the named difference has its own registered case.
- **Frame parity holds where run times are whole frames:** frame `k` of `n` has progress `k / n`, and the next leaf's first frame shows the end state. Register cases at 30 fps with whole-frame run times.
- **Cost.** A group animation on a collection is one clip per member and property. `V1` measured the first frame of a shard late in a chain of captured clips at 1.5 ms for 200 clips on a node; report the clip count and build time of a 200-glyph `Write` and `Indicate`.
- **Fan-out.** After the pilot the rows split by Manim module among workers, each with the pilot as its example; review what returns before it enters the branch.

## Acceptance & Verification

`V5`'s section of the composite. Each milestone is reviewed, then lands as its own pull request through `tools/land`, its slot asked by the design session; the branch ends with `doperpowers:review-code` at `high` over `V5`'s base to its head, limited to `V5`'s paths.

## Outcomes & Retrospective

Pending.
