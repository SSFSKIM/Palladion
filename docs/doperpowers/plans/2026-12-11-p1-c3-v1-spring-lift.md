# C3 V1 — the spring lift: plan

Designed and ruled 2026-12-11; not started. Built when a native scene needs a spring that reads.

> **Cites:** `docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md`, child `V1`, the Bakes bullet (`:491`); and section 8 of `docs/doperpowers/plans/2026-12-11-p1-c3-v1-step-clip.md`, which made this a head of its own. Read against `c3/v1-step-clip` at 49a8a1a1; every `file:line` is that commit's. Nothing was built or run for this plan, so every cost is still to be measured. **Binding** marks a contract; **Advisory** marks a mechanism the executor may replace with evidence. C3's answers, C1's rulings and the schema owner's are folded in (section 7); every `file:line` is rechecked against trunk when the head starts.

## Goal

A spring may follow what another node does. Today the build refuses any spring on a track whose values read another node, so a spring's target is a constant or a function of time, and an author who wants a node to spring toward a moving node writes the motion another way. When this head is on trunk:

- a spring's target, and the value it starts from, may read the scene;
- a spring whose inputs reach another spring's output is baked after it, or refused naming the chain (the composite's Bakes bullet);
- every spring that reads nothing keeps its bytes, every step clip keeps its bytes, and no package that could be built before changes.

It is for the authoring agents and for V5, which can then drop one of the three workarounds its `SpringTo` carries (section 6).

## What must be true first

- **PR #284 (the step clip) is on trunk.** This head branches from the step clip's head and edits its `step_bake.cpp`.
- **The two fixes of 2.9 may already be on trunk.** The lift is parked, and they ship with the next head that changes `step_bake.cpp`, with properties 14 and 15 as written. If that head is not this one, this head carries the rest.
- **The base's bytes are recorded before any edit:** the spring hashes already in `trunk_bake_hashes()` (`bake_test.cpp:332`), and a table of every StepClip bake's hash, taken at the base (property 3).
- **C1's leaves** for `bake.cpp`, `bake.h`, `build.cpp` and `build.h` are granted (section 6). **No schema version** is taken (the schema owner's ruling, Q7).

## 0. Decisions on one screen

1. **Two kinds of spring.** A *plain* spring (nothing its bake evaluates holds a Read leaf) stays on `TrackBaker`. A *reading* spring is baked by a new pass on the scene evaluator.
2. **One integrator.** The RK4 loop becomes one function that both paths call. That refactor is the head's first commit and changes no byte.
3. **Rule R.** A reading spring's reads are taken at the RK4 stage instants, in integer Flicks, a half rounding up. The Time leaf keeps today's double.
4. **Order by node.** Reading springs bake in levels, each on an evaluator of the package with the earlier levels written. All levels sit before the step stage.
5. **Refusals.** A true cycle stays `EXPR_READ_CYCLE`. Springs that wait for one another by node are `BAKE_INPUT_UNAVAILABLE` naming the chain and one action. Refusals 5 and 6 of the step clip head and the two morph twins stand.
6. **Three guards C1 added:** `TrackBaker` refuses to evaluate a program that reads; a reading spring whose reads are constant gives the plain spring's bytes; no runtime input reaches a baked value, through a read or not.
7. **Two fixes ride** in `step_bake.cpp`: the reset clears only the reads taken, and the loop stops after the refused order group.
8. **Every question is answered** (section 7). The lift is parked until a native scene needs a spring that reads.

## Where the earlier text and the landed code disagree

| | Earlier text | Landed code | This plan |
|---|---|---|---|
| D1 | Step clip plan, section 8: the integrator reads at substeps of 1/240 s divided by up to 256, and 2,940,000 / 256 is not whole. | It reads at RK4 stages: each substep's start, middle and end (`bake.cpp:192-197`), at multiples of H / 2n, with H = 2,940,000 = 2⁵ · 91,875 Flicks (`time.h:17`). Those are whole when n ≤ 16. | Rule R (section 2.3). Only n ≥ 32 rounds. |
| D2 | `refuse_spring_reads` guards the target, the start and predecessor ends. | It is track-wide, and it is the second of two guards (section 1). | Both are lifted for springs. A spring's inputs are defined by spring, not by track. |
| D3 | Step clip plan, section 8: "`TrackBaker` rewritten over the evaluator". | `TrackBaker` is the code whose bytes are recorded (`bake_test.cpp:406`). | Not rewritten. Plain springs stay on it; reading springs get a pass of their own. |
| D4 | The composite: springs that cannot be ordered are `BAKE_INPUT_UNAVAILABLE` (`:491`). | A spring target's reads are edges of the read-cycle check (`reads.cpp:120-121`), which runs before any spring check (`validate.cpp:1653-1654`). A true cycle is `EXPR_READ_CYCLE` already. | Both codes (Q4). C3 amends the Bakes bullet when this plan lands. |
| D5 | Step clip plan, section 8: refusal 6 "can relax if a spring level may follow the step stage". | `build.h:111-112`: the springs that read are placed before the step stage and "must change no StepClip's baked bytes". | Before only (Q5). |
| D6 | "A spring's start is baked: it may not depend on a runtime input" (`tracks.cpp:600`). | The check takes facts without reads (`tracks.cpp:603-604`); a step clip's takes them through reads (`:609-628`). Sound today only because a spring's reads are refused. | Section 2.7. |

## 1. What is lifted, and what stands

**Lifted, for springs only.** Two guards in `validate_expressions`, both `SCHEMA_MEMBER_UNIMPLEMENTED`:

- The baked-sink walk (`validate.cpp:1725-1733`). `Spring.target` is a `baked_sink` (`package.fbs:723`), so a target that reaches a Read leaf is refused there first. `StepClip.step` is exempt by name; `Spring.target` joins it. The test stays for every other sink (the layout sinks are V8's).
- `refuse_spring_reads` (`validate.cpp:261-304`, called at `:1737`). For each track that holds a Spring it refuses any Read leaf, live or captured, in any Spring's target, any Tween's `from`, `to` or rate, any ExprClip's or ProgressClip's value (`:278-291`), or the base value (`:292-295`). It is deleted.

**What `TrackBaker` gets wrong without them,** which section 2 answers point by point:

- It evaluates every program with no read values (`bake.cpp:60`, `:178`). A Read leaf then indexes an empty span (`expr_program.cpp:351`): undefined behaviour, not a wrong number.
- It ignores a failed compile: `evaluate` dereferences the result (`bake.cpp:58-60`), and the target falls back to an empty constant (`:171-176`) that the loop then indexes.
- Tracks bake in parallel with no order between them (`bake.cpp:331-341`; `bake.h:20-21`).
- A predecessor's end is one evaluation at the end's time (`bake.cpp:89-134`), without the evaluator's rule for an end that reads (`scene.h:46-59`).

**Stands, unchanged.** Refusal 5, `check_springs_before_steps` (`step_bake.cpp:438-547`, run at `build.cpp:344`). Refusal 6, `springs_from_steps` (`tracks.cpp:549-569`, run at `:605`). The morph twins, `check_springs_before_morphs` (`morph_bake.cpp:865`, run at `build.cpp:343`) and `no_spring_on_morph_paint` (`:159`). After the lift they are the outer boundary: a spring reads nothing that is baked after the springs. Refusal 5 and its morph twin stay track-wide (Q9).

## 2. Binding contracts

### 2.1 Two kinds of spring

- **A spring's inputs.** In(S) is what its bake evaluates: its target; and its start, which is its resolved predecessor's end, so that clip's expressions and, where that clip starts from the current value, its predecessor's, down to the base value.
- **Plain and reading.** S is plain when no expression of In(S) reaches a Read leaf and no spring in its chain is a reading one. Otherwise it is reading. The split is by spring, not by track.
- **Plain springs are not touched.** `bake_stateful` bakes them as now: same arithmetic, same parallelism. *Reason:* every existing spring then keeps its bytes by construction, which is the property C1 holds this head to.
- **`TrackBaker` guards itself** (C1's addition 1).
  - It bakes only the springs it is handed. Today `run()` bakes every Spring on its track (`bake.cpp:41-44`).
  - Any program it is about to evaluate that holds a Read leaf, or that fails to compile, is `BUILD_INTERNAL` naming the track and the clip. It is never evaluated.
  - *Reason:* the split above is the only thing between a reading program and an out-of-bounds read. A mistake in it must be a named defect.

### 2.2 One integrator (Q2)

- One function integrates a spring; both paths call it with a target callback. The callback is a template parameter, not a `std::function` in the inner loop.
- The substep count, the too-stiff refusal and the finite check (`bake.cpp:144-152`, `:212-218`) move into that function. It is the one site that reports a spring's failure (Q8).
- **The refactor is a commit of its own, before any other edit of `bake.cpp`, and changes no byte.** `Bake.SpringBakesKeepTheirTrunkBytes`, `SpringSamplingUnchanged` and `BitIdenticalAcrossRunsAndThreadCounts` stay unedited and pass at that commit.
- The recorded hashes pass on both architectures before the head is offered: x86-64 on `palladion-cpu`, arm64 through the gate's unit job on main's word.
- *Reason:* two copies of the loop drift, and a reading spring must be a plain spring's arithmetic (2.5).

### 2.3 The substep rule: R (Q1). `bake.h` states it as one rule

- **The integrator owns both instants of a stage.** Neither path computes an instant anywhere else.
  - *The Time leaf* gets today's double by today's expression: `base_seconds + hs·j`, `+ hs·0.5`, `+ hs`, clamped to the end's seconds (`bake.cpp:192-197`, `:178`). Unchanged.
  - *The reads* get the integer Flick `t0 + s·H + (i·H + n) / (2n)` for stage i of 2n in sample step s, by integer division, so a half rounds up.
- **One evaluation per distinct instant.** A substep's end is the next one's start (today's `swap(ta, tc)`, `bake.cpp:206`).
- **At or after the clip's end,** reads are taken in the left limit of the end, while the Time leaf holds the end's seconds, as now.
- **Option X (a cap on evaluations for n ≥ 32) is not built.** A reading spring with n ≥ 32 in a registered scene goes to C1 with the count.
- *Reasons.* It is the plain spring's meaning: the target at a stage's time is its expression at that time. The instants are whole Flicks for every n ≤ 16, that is every rate up to 3,840 s⁻¹; above that the time is off by at most half a Flick (7 · 10⁻¹⁰ s). Keeping the Time leaf's double keeps a constant-read spring on the plain spring's arithmetic (2.5). The rule is in `bake.h`, not the schema: a player reads a bake and never reproduces it.

### 2.4 Order and stage

- **Order by node (Q3).** A reading spring S waits for S′ when S′ is in its chain, or when the node of S′ is a target of a read in In(S) (a box read: the target's subtree) or is reached from one (`NodeReach`, `reads.h:233`). Levels are the topological order; ties run in (track, clip) order.
  - *Reason:* it is the reach the deferred evaluator masks by (`scene.cpp:573`), so the plan and the evaluator cannot disagree about what is available.
  - It over-refuses: a spring that reads `B.opacity` waits for a spring on `B.scale`. Ordering by evaluation step waits for a named case. The knot refusal is counted once the head exists, over what holds spring clips: the suite, the examples, and translated scenes once they exist.
- **Stage order in `ir::bake_stage`:** plain springs; reading springs by level; step clips; morphs. No spring pass follows the step stage (Q5).
  - *Reason:* `build.h:111-112` already promises it, and the step stage refuses a step clip that reaches a spring not yet baked (`step_bake.cpp:402-431`).
- **A package with no reading spring does no new work,** not even `closed_so_far()`, as the step stage does none without a StepClip (`build.cpp:398`).
- **Rows.** `baked.tracks` is sorted by (track, clip) after the pass, as the step stage leaves it (`build.cpp:414-415`).
- **Threads.** The reading pass is sequential in this head. The bytes do not depend on `threads`.

### 2.5 What a reading spring's bake is

- **Start:** the evaluator's value for a clip that starts from the current value there (state 2 at the spring's start, `scene.h:56-57`). At rest, as now.
- **Target at a stage:** its expression, with the Time leaf and the reads as 2.3 gives them, each read in the state a frame shows.
- **Storage and playback:** a `BakedTrackData` every 1/240 s with derivatives, as now (`bake.cpp:220-228`). Nothing downstream changes.
- **Every value read is the finished package's.** The bake reads no value of a spring, step clip or morph not yet baked. Reaching one is `BUILD_INTERNAL` naming the spring and the instant, never a NaN that surfaces as "not finite".
- **A reading spring whose reads are constant gives the plain spring's bytes, start included** (C1's addition 2).
  - The two paths get a start differently: `TrackBaker` by its own recursion over predecessors (`bake.cpp:82-134`), the reading pass from the evaluator's state.
  - If the bytes differ, that is a difference on trunk between the two, brought to C3 for C1. The test is never tuned to pass.

### 2.6 Refusals

| Case | Code | Where | Message |
|---|---|---|---|
| A true cycle: a spring's inputs read a value that waits for the spring's own property | `EXPR_READ_CYCLE` | validation, landed (`validate.cpp:1653-1654`) | the landed message, naming the nodes |
| Springs that wait for one another by node | `BAKE_INPUT_UNAVAILABLE` | the plan, before any reading spring is baked; one per knot | `track T, clip C: the Spring on <A>'s <property> cannot be ordered: it reads <B>[, which depends on <X>], which holds the Spring at f:l (track T′, clip C′), which reads … <A>. Springs are baked in the order of the nodes they read, and a node's every value waits for each spring on it. Put what <reader> reads of <N> on a tracker, and have <N> and <reader> read the tracker.` |
| A stepped value, a step clip's end, a morph | `BAKE_INPUT_UNAVAILABLE` | refusals 5 and 6 and the morph twins | unchanged |
| A runtime input reaches the target | `RUNTIME_INPUT_IN_BAKED_SINK` | the walk, already through reads (`validate.cpp:1700-1722`) | unchanged |
| A runtime input reaches the start | `RUNTIME_INPUT_IN_BAKED_SINK` | `resolve_tracks`, now through reads (2.7) | the landed shape (`tracks.cpp:540-545`) |
| A captured read in a target | `PACKAGE_INVALID` | validation, landed (`validate.cpp:1682-1690`) | unchanged (named, not built: Q6) |
| Not finite; too stiff | `PACKAGE_INVALID` | the integrator's one site (2.2) | the landed texts (`bake.cpp:149-151`, `:215-216`) |
| A program that reads, or fails to compile, handed to `TrackBaker`; a read of a spring not yet baked | `BUILD_INTERNAL` (`k1.toml:77`) | 2.1, 2.5 | names the track, the clip and, for a read, the instant |

**The knot's one action** (binding; confirmed by C3, Q11). A refusal names one action, and its test applies that action as worded and then builds.

- The action moves a value that is read, not a spring. `<reader>` is the spring's target, or the node before `<N>` on the named chain.
- `<N>` is the last node of the chain that the spring's inputs wait for by evaluation step (`reads.h:5-28`), so the tracker holds a value that does not wait for the other spring. The diagnostic is reported at a spring of the knot that has such a link, the lowest (track, clip) among them.
- One always exists: a knot whose every link is a wait between steps is a cycle between steps, refused as `EXPR_READ_CYCLE` before the plan runs.
- Moving the spring to a tracker that the nodes read does not untie it. A's spring reads `B.opacity`; B's spring, on `B.scale`, reads `A.y`. With A's spring on a tracker that A reads, the tracker's spring still reads B, which holds a spring, and B's spring reads A, which now reaches the tracker. V5's collection form builds for another reason: its tracker's spring has a constant target, so it is plain and in no order.
- Limit: the tracker keeps the reads its value had. Where one of them reaches the knot by node, the next build names that chain and the same action on it. This ends, because the waits between steps have no cycle.

### 2.7 No runtime input reaches a baked value, through a read or not (C1's addition 3)

- This is root `I1`'s transitive sink check. For a spring's target the walk already holds it through reads (`validate.cpp:1700-1722`). For a spring's start it does not: `resolve_tracks` takes the spring's facts without reads (`tracks.cpp:603-604`).
- The spring's start takes its facts through reads, as the step clip's does (`tracks.cpp:609-628`). It has a test of its own (property 9).

### 2.8 No version, and no existing package changes

- **No schema version** (ruled by the schema owner, Q7; `version.toml:2-4`). No binary member changes; the Spring comment in `package.fbs` gains one sentence for the newly admitted case. The fingerprint does not move with a comment: the binary schema is built without them (`cpp/ir/CMakeLists.txt:24`).
- **No package without a reading spring changes.** The evidence is the package hash itself (property 12).
- **A mixed-version failure is recognisable** (property 13): creating an evaluator validates as the build does (`scene.cpp:422`), so an older daemon refuses a package with a reading spring, loudly.

### 2.9 The two fixes in `step_bake.cpp`

**(a) The reset clears only the reads taken.**

- Today `StateScene::reset` clears every read entry's value and mark (`step_bake.cpp:96-97`), on up to three resets a frame (`:274`, `:312`, `:317`), whatever was taken.
- Binding: a reset costs in proportion to what its state took, and leaves both arrays bit-equal to a blank scene's (`scene.cpp:1621-1630`).
- `Lease::give` does the same full clear once per memo (`captures.cpp:539-540`). It is trunk's and is not changed here.

**(b) The loop stops after the refused order group.**

- Today a refusal ends the loop at the end of its frame (`step_bake.cpp:360-363`), so a later order group still runs there, and a clip that read the refused value gets a diagnostic of its own.
- Binding: the loop stops after the order group in which a clip was refused. Clips of that group keep their own diagnostics: they read each other at the frame before, so each failure is its own.
- `step_bake.h:69-70` says it in C1's words: "a later order group's own failure at that frame is reported by the next build" (Q10).

**Neither may change** any StepClip's baked bytes (property 3) or the five supported examples (property 12).

## 3. Advisory mechanisms

- **Where the pass lives.** In `step_bake.cpp` beside the step loop: it shares `StateScene` (`step_bake.cpp:81-104`), the walk cache by interval between clip bounds (`:182-192`, `:222-249`) and the defect seam. A read inside a frame takes that frame's walk, since clips change only at frame starts.
- **One evaluator per level** on `closed_so_far()` with `defer_missing_bakes`, as `morph_bakes` makes them (`build.cpp:421-445`). The level's own springs are not masked and take their start on first need, as a StepClip does under `step_stage` (`scene.h:228-232`); a read of one records the defect. An unbaked spring of a later level stays deferred and masked as today (`scene.cpp:1120-1129`).
- **The integrator's home.** A template needs a header. An internal one beside `bake.cpp` keeps `bake.h` to the rule; C1 reads it with the hunks.
- **Where the knot's message points.** The plan finds `<N>` from the read graph's waits between steps, the graph validation built. It is used only to choose the link; the order stays by node.
- **A spring target's reads stay value roots** (`reads.cpp:120-121`), which is what makes a true cycle a landed refusal.
- **Fix (a), at the source.** `take_reads` is the only place a mark is set (`scene.cpp:1571`, `:1617`), for the read and for its whole group; steps take reads too, inside `run_step`. Recording there misses nothing. Deriving the set from the steps that ran fails silently if it misses one.
- **Sharing one scene per instant** among a level's springs would cut the cost to instants × the union of plans. Not needed for a first head.

## 4. Acceptance

Suites run on `palladion-cpu` through `tools/on`. arm64 and anything timed run only as gate jobs on main's word.

**The criteria are fixed here and are not reworded after results.** Property 6 (i) is 10⁻¹⁰ under rule R, and (ii) is the landed bounds. Properties 1, 12 and 13 are the evidence the no-version ruling asks the head to carry.

| # | Property | Test | Criterion | Runs |
|---|---|---|---|---|
| 1 | Every plain spring is bit-identical | The landed `Bake.SpringBakesKeepTheirTrunkBytes` (`bake_test.cpp:406`), `SpringSamplingUnchanged` (`:432`) and `BitIdenticalAcrossRunsAndThreadCounts` (`:134`), unedited; one new fixture, a plain spring on a track that also holds a reading clip | Every recorded hash equal. The new fixture's spring is byte-identical to the same spring alone | `palladion-cpu` (x86-64); arm64 through the gate's unit job |
| 2 | The integrator refactor changes no byte | The same three tests at the refactor's own commit, the first of the head | Pass, unedited, on both architectures | as 1 |
| 3 | No StepClip's baked bytes change (`build.h:111-112`) | `StepBake.StepBakesKeepTheirBytes`: the BLAKE3 of every StepClip's bake over the step fixtures, with one where a step reads a plain spring, recorded at the base before any edit | Every hash equal | `palladion-cpu` |
| 4 | A reading spring is what evaluation gives | `SpringLift.BakeEqualsEvaluation`: the integrator's loop kept verbatim in the test, its reads taken from the public evaluator on the finished package at 2.3's instants (`evaluate`, and `evaluate_in(end, LeftLimit)` at or after the end). `SpringLift.StartIsTheCurrentValue`: sample 0 against the start of a ProgressClip in the spring's place | Bytes equal; sample 0 bit-equal | `palladion-cpu` |
| 5 | Constant reads give the plain spring's bytes, start included | `SpringLift.ConstantReadsGiveThePlainBytes`: a spring that starts from the current value after a tween, its target a read of a tracker holding a constant, against the same spring with that constant as its target | Bytes equal. A difference goes to C3 for C1; the test is not tuned | `palladion-cpu` |
| 6 | A reading spring matches independent references | (i) a tracker that follows a polynomial of clip time, read by a spring, against the plain spring whose target is that polynomial of time; (ii) a critically damped spring toward a linearly tweened tracker against its closed form | (i) every value and derivative within 10⁻¹⁰; (ii) within 10⁻⁷ and 10⁻⁶, the landed bounds (`bake_test.cpp:69-70`) | `palladion-cpu` |
| 7 | The rounding, at n = 32, the first n that rounds | `SpringLift.AHalfFlickRoundsUp`: a spring with a rate in (3,840, 7,680] reading a tracker whose value differs between adjacent Flicks, against property 4's reference | Bytes equal with the half rounded up, and not equal with it rounded down | `palladion-cpu` |
| 8 | Order and refusals | `SpringLift.ASpringAfterTheSpringItReads` (two levels; a three-spring chain; a node sprung alone after a collection's spring moved it, `animation/spring.py:26-30`); `ATrueCycleIsAReadCycle`; `AKnotByNodeNamesItsChain`; `TheKnotsActionBuilds`: the refused scene with the message's action applied as worded and nothing else changed; a reading spring that reaches a stepped value or a morph | Builds, or the code and message of 2.6; nothing baked on a refusal. With the action applied the scene builds and the reading spring bakes | `palladion-cpu` |
| 9 | No runtime input reaches a baked value | `SpringLift.ARuntimeInputReachesNoStart`: a runtime input reaching a spring's start through a read; beside it, one reaching the target through a read | `RUNTIME_INPUT_IN_BAKED_SINK` for both, nothing baked | `palladion-cpu` |
| 10 | `TrackBaker` guards itself | `Bake.AReadingProgramIsADefect`: a switch hands `TrackBaker` a reading spring; a second case, a program that fails to compile | `BUILD_INTERNAL` naming the track and the clip; nothing evaluated, nothing written | `palladion-cpu` |
| 11 | Bytes independent of threads; a defect is a defect | `Build.SpringLiftThreads` at 1 and 8; `SpringLift.AnUnbakedReadIsADefect` through a switch that puts one spring a level early | Byte-equal files; `BUILD_INTERNAL` naming the spring and the instant, nothing written | `palladion-cpu` |
| 12 | No package without a reading spring changes | The five scenes of `examples/SUPPORTED` built at trunk and at the head | Each package hash equal to trunk's: the package's own hash, not only its frames' keys. The replay moves 0 frames | the gate (`examples`, `replay`) |
| 13 | A mixed-version failure can be recognised | The PR body names the refusal a build before this head gives to a package that holds a reading spring | Both forms, code and words. A target that reads: `SCHEMA_MEMBER_UNIMPLEMENTED`, "Spring.target is baked at build, and its value (…) reads another node, which a bake does not evaluate yet (C3 V1, M4)" (`validate.cpp:1725-1733`, reached first). Only the start's chain reads: `SCHEMA_MEMBER_UNIMPLEMENTED`, "track T: a spring on a track whose values read another node is not baked yet (C3 V1, M4)" (`:299-301`) | the PR body, read by the reviewer |
| 14 | Fix (a) | `StepBake.AResetClearsOnlyWhatWasTaken`: with a switch on the evaluator, every reset compares both arrays with a blank scene's; a counter of entries cleared | Equal after every reset; the counter the same with 10 and with 10⁴ unrelated read entries | `palladion-cpu` |
| 15 | Fix (b) | `StepBake.ADivergenceEndsTheLoopAtItsOrderGroup`: A at order 0 diverges at a frame, B at order 1 reads A; a second case, a tie-mate of A that diverges on its own. The landed `ADivergenceEndsTheLoopAtItsFrame` (`step_bake_test.cpp:893`), unedited | Exactly one `STEP_NOT_FINITE`, naming A; the tie-mate keeps its own; the landed test passes | `palladion-cpu` |
| 16 | Cost | A counter of scene evaluations and steps for a reading spring, with one n = 256 spring among the cases; `perf/workloads/step_clip` gains a reading-spring arm, and its 10⁴-unrelated-nodes arm runs again after fix (a) | The counter is distinct instants × plan: 2n a sample step, 512 at n = 256, the same with 10 and 10⁴ unrelated nodes. Timed rows are recorded with the load; no pass or fail number | counter on `palladion-cpu`; timed on main's word |

**Tests whose expectation the lift changes** (edited, each named in the PR body): `validate_test.cpp:1382-1383` pins the walk's refusal of a reading `Spring.target`; `step_bake_test.cpp:729-757` expects `SCHEMA_MEMBER_UNIMPLEMENTED` beside refusal 5, and its unstepped arms now build. `layout_avoid_test.cpp:2294` pins the walk for a layout sink and is not touched.

**Across hosts** the statement is the step stage's (`step_bake.h:25-30`): arithmetic-only reads give bit-identical bakes, since the integrator uses only correctly rounded operations with contraction off (`cmake/Palladion.cmake:28-29`). The hashes of an arithmetic-only reading fixture are recorded and checked on both architectures with property 1's.

## 5. Order of work (the first step binds; the rest is advisory)

1. **Binding:** the integrator as one function, a commit of its own, no byte changed (2.2).
2. The base's StepClip hashes (property 3), then fixes (a) and (b) with their tests.
3. `TrackBaker` on handed springs only, with its guard; the plan, the levels and the reading pass; validation and `resolve_tracks`.
4. Review at `high`. C1 reads the hunks of `bake.cpp`, `bake.h`, `build.cpp` and `build.h` after it, before the head is offered.

## 6. Files and leaves

| File | Owner | Change | Leave |
|---|---|---|---|
| `cpp/eval/src/bake.cpp`, `include/palladion/eval/bake.h` | C1 | The integrator as one function; `TrackBaker` on plain springs only, guarding itself; the header's rule (2.3) | **Granted by C1** |
| `cpp/ir/src/build.cpp`, `include/palladion/ir/build.h` | C1 | The levels inside `spring_bakes` (`build.cpp:374-393`); no `closed_so_far()` without a reading spring; item 1 of the stage comment reworded (`build.h:105-107`) | **Granted by C1** |
| `cpp/eval/src/step_bake.cpp`, `step_bake.h` | V1 | The plan and the reading pass; fixes (a) and (b) | none |
| `cpp/eval/src/validate.cpp` | C1, V1 may edit | `refuse_spring_reads` deleted; `Spring.target` exempt at `:1725` | none |
| `cpp/eval/src/tracks.cpp` | C1, V1 may edit | 2.7 | none |
| `cpp/eval/src/scene.cpp`, `scene_impl.h`, `scene.h`, `captures.{h,cpp}` | C1, V1 may edit | A spring being baked: its start taken on first need, not masked, and a read of it a defect. These are build-time switches in the evaluator and change nothing a frame evaluates. The reset's record, if it is taken at the source | none |
| `cpp/ir/schema/package.fbs` | the schema owner | One sentence in the Spring comment (`:720-721`); the schema owner words it. No version | **Ruled: no version** |
| `cpp/ir/diagnostics/c3.toml` | shared | `SCHEMA_MEMBER_UNIMPLEMENTED`'s summary drops "and spring tracks" (`:40`) | none |
| `cpp/eval/tests/`: `bake_test`, `step_bake_test`, `validate_test`, `captures_test` (`:714`, a comment) | V1 | Section 4 | none |
| `python/palladion/core/nodes.py` | C1, V1 may edit | `spring`'s docstring | none |
| `morph_bake.cpp` (V2), `range.cpp`, `layout_avoid.cpp` (V8), `animation/spring.py` and `animation/tests/test_spring.py` (V5) | theirs | Not edited. When the lift lands V5 may drop exactly one of its three workarounds: the refusal of a node sprung alone after a collection's spring moved it (`spring.py:26-30`, "cannot also be sprung alone"; its test's note at `test_spring.py:176`). The other two, a member's own target and a target in its owner's coordinates, wait for Q6 | none |

## 7. Questions and where each stands

| # | For | Question | Answer and standing |
|---|---|---|---|
| Q1 | C1 | The substep rule. | R, as 2.3 states it, with the n = 32 test and the n = 256 count; X not built. **Ruled by C1** |
| Q2 | C1 | One integrator function, or a copy? | One function, a template callback, its own first commit, both architectures. **Ruled by C1** |
| Q3 | C1 | Order by node, or by evaluation step? | By node, over-refusals and all; the knot refusal is counted once the head exists. **Ruled by C1** |
| Q4 | C3 | Two codes for a cycle? | Yes: `EXPR_READ_CYCLE` for a true cycle, `BAKE_INPUT_UNAVAILABLE` for a knot by node. C3 amends the composite's Bakes bullet when this plan lands. **Answered by C3** |
| Q5 | C3, C1 | Is any spring pass built after the step stage? | No. No Manim script calls a spring animation: the spring clip is our own form, so a translation writes one only where the translator chooses `SpringTo`. The springs the owner's scripts simulate with a time step are stateful updaters, which become step clips. So no registered scene has a spring clip toward a stepped value, and the later pass is built only on a named case. **Answered by C3, agreed by C1** |
| Q6 | C3, schema owner | A captured read in `Spring.target`, taken at the spring's start. | Named, not built. It has its own consumer, two of V5's three workarounds, and becomes the next head if V5 confirms it removes the tracker indirection. The schema owner expects it probably takes a version, since it changes what `Read.captured` means (`package.fbs:111-116`); it comes as its own question then. **Answered by C3: deferred** |
| Q7 | schema owner | Does the lift take a schema version? | No. No binary member changes. No package that could be built before changes its bytes or meaning: a reading spring target was refused, so no existing package holds one. An older daemon refuses a package with one as it does today, so it fails loudly and is never misread. The sentence added to the Spring comment describes a newly admitted case, not a change to what existing bytes mean. **Ruled by the schema owner** |
| Q8 | C1 | The spring's non-finite code. | This head keeps `PACKAGE_INVALID`, reported from the integrator's one site. C1's change of the code is a later edit of its own; this head does not wait for it. **Ruled by C1** |
| Q9 | C1, C3 | Narrow refusal 5 and its morph twin to the spring's inputs? | No: both stay track-wide; no case asks for the narrowing. **Answered by C3, agreed by C1** |
| Q10 | C1 | Fix (b) reports an unrelated later-order failure only on the next build. | Accepted, in the words 2.9 quotes. **Ruled by C1** |
| Q11 | C3 | The knot's action: move the value that is read to a tracker, or the spring? | The value, as 2.6 words it, with its limit; `TheKnotsActionBuilds` applies it as worded and nothing else. C3 withdrew its own reading (the spring on a tracker), which leaves the knot tied by node. **Confirmed by C3** |

Smaller points the executor settles unless told otherwise: the integrator's header (section 3); the names of the tests; the sentence proposed for the Spring comment, "The target may read another node: the bake takes its reads at the integrator's stage instants (bake.h), with every spring those reads reach baked before it", which the schema owner words.

## Named, not built

- A captured read in `Spring.target` (Q6).
- A spring pass after the step stage, for a spring toward a stepped value (Q5).
- Ordering by evaluation step, and the narrowing of refusal 5 and its morph twin (Q3, Q9).
- A cap on evaluations for n ≥ 32 (option X, Q1).
- The spring's own non-finite code (Q8).
