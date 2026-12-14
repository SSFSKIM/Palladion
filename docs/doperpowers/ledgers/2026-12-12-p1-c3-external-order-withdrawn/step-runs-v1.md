# Step runs: the step stage follows the release's executed order inside a frame (C3 V1)

Status: staged for one architectural read (C3's ruling of 2026-12-12, "S"); not landed. Owner: V1 (the stage, the schema through C3 to main). Builds on: the step stage (`C3 AD13`, `cpp/eval/src/step_bake.cpp`, `cpp/eval/include/palladion/eval/step_bake.h`) and `StepClip` (`cpp/ir/schema/package.fbs`). Feeds: the bake's Y session (the external kind, the call at j = 0, the read query build on it in the Y page's order) and `V5`'s emitter head 2.

## 1. Why

The release calls updaters in passes over the scene's list. On an ordinary frame there is one pass, and every updater is called once in list order. Some frames have several passes, and some ranges of frames repeat a pattern of several calls on each frame:
- a play's end: `finish()`'s resume, the after-loop `update_mobjects(0)`, a non-static wait's entry call;
- a first frame;
- a `resume_updating` or `call_updater` instant;
- every frame of a play under live copies: each copy, then the scene's own pass.

So two updaters' calls interleave. `V10`'s updater-calls golden (`tests/parity/goldens/updater_calls.json`) records these sequences, and `follower_boundary.out` shows a follower that accumulates across a boundary going wrong when one updater's calls all run before the other's.

The stage today calls each order group once per frame, in ascending order. An emitter can mimic several calls only by composing them into one step (`V5`'s k-fold forms). That composition cannot interleave two updaters, and absorbing them into one group costs a rebuild round in about a fifth of the bake scenes (C3, 2026-12-12).

The fix: the wire lists, for the frames that need it, the runs in the release's executed order, and the stage evaluates them in that order. Runs are the one form. A traced-only scene writes its boundaries as runs too, and the emitter composes nothing k-fold.

## 2. Binding

Each item below carries its reason.

**B1. The table.** `Composition` gains `step_runs: [StepRuns]`. Absent means empty.
- `table StepRuns { first: long; last: long; runs: [StepRun]; }` is a range of frames [first, last] whose frames all run the same pattern.
- `struct StepRun { order: uint; left: bool; zero_dt: bool; }` is one call of the order group `order`:
  - `left`: the run reads in the left limit of the frame's instant (the ended play's state), else in the frame's own state;
  - `zero_dt`: the run's dt is 0, else the frame period.

How the schedule's call maps onto a run (section 4):
- V5's `side` (before or after the body at a boundary) is `left`. The calls before the body read the ended play's state, which is the left limit of the frame's instant, since the body's items are instant writes at that frame. The calls after it read the frame's own state, which includes those writes.
- V5's `object` (the original or a named copy) is not a wire field. The emitter's group map assigns each (updater, object) to a group, so a copy's calls are their own order and write their own clips.
- V5's constant dt is only ever 0 in the release, which is `zero_dt`.

A frame no range covers is *ordinary*: each due group runs once, in ascending order, with today's sides (a clip at its last sample reads in the left limit) and the frame period as dt.

*Reason:* data only where the release makes more than one call. A boundary is a range of one frame. Live copies are a range spanning the play. Ordinary frames carry nothing, so a package without the field is today's package.

**B2. Validation.** Every refusal is `STEP_RUNS_INVALID`, located at the range, and its message names which rule failed:
- ranges are not sorted by `first`, overlap, or have `last < first`;
- a range has no runs;
- a run names an order that no `StepClip` has;
- a run names an order none of whose clips is due on some frame of its range (due: f0 < k <= f1);
- within a pattern, a `left` run follows a run that is not `left`.

A group due at a listed frame and named by no run of its pattern is not refused: it holds (B4). *Reason:* the release's own order puts the ended play's calls before the next play's begin. A suspended updater is not called, and holding is its meaning.

**B3. One call's step.** A run evaluates its group's due clips once. Each clip's `step` is evaluated with:
- Param 0: progress j/N;
- Params 1..n: the property's value as it stands when the run starts (after this frame's earlier runs of its group, else sample j − 1);
- Param n+1: the time since the clip's start;
- Param n+2: the frame period;
- Param n+3, new: this run's dt, 0 for a `zero_dt` run, else the frame period.

*Reason:* what differs between runs is the run's data, not a branch in the step. Existing steps ignore Param n+3, so head 1's clips and the exact-table fixtures read the same parameters.

**B4. The sample.** A clip's sample at frame k is its value after its group's last run at k. A group named by no run at a listed frame keeps sample k − 1. The package keeps one sample per frame, and runs between them exist only in the bake. *Reason:* playback and every reader after the stage see frames, not calls.

**B5. The read rule, on every frame (Manim's).** A read taken by a run at frame k sees:
- every traced (non-step) value at k, or at the left limit of k for a left run;
- every step clip's value as it stands at that point of the frame's runs: after its group's latest run so far at k, else its sample at k − 1.

A run's own group, and any group not yet run at k, therefore read at k − 1.
- Captured reads stay as they are: taken at the clip's start.
- On an ordinary frame this means lower orders at k, and equal and higher orders at k − 1.
- It replaces the reach-based rule in `StepClip`'s schema comment, under which a read that could reach any clip of equal or later order was taken whole at k − 1, its traced values included.

It is static: a player reproduces it without evaluating anything. *Reason:* it is the release's rule. The old rule diverged wherever one read combined a traced value with a later-order updater's write. Its change is its own commit in this head, with its own test and its list of what moves (section 5).

**B6. Identity.** A package with no `step_runs` and none of B5's mixed reads bakes byte-identical samples to today's. Its package bytes are unchanged, since the field is absent. *Reason:* the exact-table fixtures, head 1's step clips and every package already built keep their bytes and keys.

**B7. Hash and keys.** `step_runs` is part of the `Composition`, so it is in `package_hash`. Render keys are values, so a frame whose samples do not move keeps its key. *Reason:* the runs decide the samples.

**B8. Cost.**
- A listed frame costs runs × plan: the steps a run's reads wait for, once per run.
- An ordinary frame costs today's frames × plan. The exception is a frame where a read reaches a group not yet run at that frame (B5's mixed case); there it is at most groups × plan.
- `StepBake.CostIsFramesTimesThePlan` holds unchanged.

*Reason:* C1's property 3 (the cost is frames × plan, not the scene) extended to runs.

## 3. Advisory: the mechanism (provisional; the executor may find a plainer one)

- **Pre-fill.** At each frame, before any run, every due clip's slot j holds its sample k − 1. A run overwrites its clips' slot j. Reads in the frame's state then see B5 by construction, and no read can reach an unwritten sample.
- **Reset per run.** A state scene memoizes the steps it ran (`done[s]`). After a run writes, the state the next run reads (the `left` scene or `cur`) is reset when any step it ran reached a track the run just wrote. `StateScene::reset` costs only the steps that ran.
  - On an ordinary frame whose reads reach only lower orders, nothing a later group reads was reached before, so there is no reset and the cost is today's.
  - The `prev` state (frame k − 1 whole) is no longer read.
- **The `take` path** keeps its walk cache (structural). `taken_now` and the reach test in the loop are dropped with the old rule.
- **The BUILD_INTERNAL "read before written" defect** (row 10) can no longer occur through the loop. It stays as an assertion that slot j was pre-filled.

## 4. The schedule's and the emitter's side (V5's section, as written)

*Its headings below are one level down.*

*Contract, not mechanism. V5 owns the schedule (`python/palladion/animation/schedule.py`, head 2's C0b and its producer) and the emitter; V1 owns the stage and the wire. Names below are advisory unless marked `[binding]`.*

#### 1. What the schedule exposes

- **`[binding]` A frame's executed order, across all runs, at updater granularity.** For any frame, the schedule gives every call the pinned release makes at that frame, in the order it makes them, as `Call(updater, object, phase, side, dt)`:
  - `updater`: one attachment (its key and site), not a handle. One `handle.update` is several calls: its updaters in the list order in force at that frame, then its subtree's, in the release's recursion order (`Mobject.update`, and `resume_updating`'s children-first recursion, so an updater at depth k is called k + 1 times at a finish).
  - `object`: the original or a named copy of a named play's member (starting copy, target, target's copy, or a member of one of these), as M1's §3.1 already names it.
  - `phase`: the release's call site (a frame's `update_to_time`, a finish's resume, the after-loop call in `play_internal`, a wait's entry call in `compile_animation_data`, a body item's `resume_updating` or `add_updater(call_updater=True)`).
  - `side`: at a boundary frame, before or after the body's items (`Do`, `AddUpdater`, `RemoveUpdater`, `ClearUpdaters`, `SuspendUpdating`, `ResumeUpdating`).
  - `dt`: Manim's value for that call (0 at every zero step).

  *Why:* the stage follows this order; any account of it other than the release's executed one is a second account (head 2's C0b binding: the order executed, not a count). M1 §3.1's `Schedule.calls(run, frame)` is per run and is replaced or joined by this scene-wide form.
- **`[binding]` The spans over which the order repeats.** The schedule gives the frame ranges over which the frame's order is one pattern (the same sequence of `(updater, object, phase, side)`, with `dt` either the frame's own step or a stated constant), so the wire carries a pattern per span and never a list per frame. A play under live copies is one span; a boundary frame is a span of one frame.
- **The ordinary frame is defined, not listed.** On a frame where each live updater is called once, on its original, in list order, at the frame's own `dt`, with no body, the pattern is the implicit one. Only spans whose pattern differs are listed. *Why:* a package with no listed span stays byte-identical to today's (V1's condition), so a scene with no boundary call, copy call or first-frame call keeps its bytes.
- **Evidence the golden already pins this granularity.** `tests/parity/goldens/updater_calls.json`'s `handle` column is the updater, and its `role` column the object. Its case "resume_counts: a non-dt updater listed before a dt updater on one mobject P (no child)" puts two updaters on one handle; the release calls them alternately per object (`P plain`, `P dt` on the starting copy, then on the target, then on the target's copy, then on the original at the finish), which is what a handle-granular order would lose. **The case the golden lacks:** two updaters on a holder and one on its child, across a play's finish, which pins the per-updater order inside `resume_updating`'s recursion. V10 adds it as one case.

#### 2. How the emitter cuts the order into runs

- **The group map is the emitter's.** Each call is assigned to a group: a traced updater's step, or an external group of the bake. The schedule has no notion of groups.
- **`[binding]` A run is a maximal stretch of the frame's order in one group, with one exception: a traced step is one call's step, so each call of a traced updater is its own run.** Consecutive calls of updaters in one external group are one run, so one callout. *Why:* nothing is composed k-fold; the stage evaluates the order as written.
- **`[binding]` Coverage.** Every call of an updater in an external group is in some run, including a call that writes nothing the package knows (the Y page's coverage rule: a writer the stage never calls is never found). A traced call may be left out only where its trace shows it writes nothing that lands and keeps no state (a call on a copy whose writes the play drops, from a stateless updater).
- **The pattern over a span is the cut of the span's order.** Where the cut on the implicit ordinary frame differs from each group once in `Schedule.place` order (two groups' calls alternating within a frame's pass), the emitter lists the span.

#### 3. What a run carries beyond the frame's own call

- **`dt`:** the frame's own step, or a constant (0 at a zero step). **`side`:** before or after the body, at a boundary frame. **`object`:** the original or a named copy; which clips a copy's run evaluates is C5's table.
- **Preference (C3's; V1 and V5 settle):** these are the run's data in the table, and the step stays one call's step `fn(v, dt)`, `dt` an input the stage supplies. A run-index parameter inside the step is the alternative; it would make the step's expression depend on the pattern, so a change of pattern would rewrite steps.
- **`[binding]` The read rule (V1's, Manim's):** a run reads each traced value at frame k and each updater's write as it stands when the run executes, that is, after every earlier run of the frame and, on the `after` side, after the body. The frame's sample is the value after its last run. *Change from today:* the stage takes such a mixed read whole at k − 1 on ordinary frames; head 1's test expectations that move are updated in V1's head and named there.

#### 4. Head 2's cuts as runs

Each line says what the golden or a recorded run already shows, and what is only expected until the cut is built.

- **C3, boundary calls.** The boundary's calls are runs in executed order: each item's finish with its resume, its clean-up, the after-loop call, the body's items as the `side` split, a non-static wait's entry call. "Traced in that order in the boundary's last step" and the symbolic cross-handle interleave go. *Shown:* the order, by the golden's 43 cases, the three "follower" cases included (the interleave across handles is the order itself). *Expected:* that C3's remaining work is detection and C3b's substitution, the substitution applying to one run's step.
- **C5 case 2, calls under live copies.** The calls on copies are runs in the pattern over the play's span; "the piece splits where the number of calls changes inside the play" goes, since a change of number is a new span. *Shown:* the copies called each frame, by role, in the golden's play cases (`starting_mobject`, `target_mobject`, `target_copy`, then the scene's pass). *Expected:* that which clips a copy's run writes needs only C5's table and no piece logic. The forked-number build stays in the follow-up head.
- **C7, the attach surface.** `ResumeUpdating` at depth k is k + 1 runs at the item's instant; `call_updater=True` is one run. *Shown:* the golden's "suspend and resume a two-level holder" and "call_updater=True" cases.
- **C4's three forms, as "the calls at f0".** Form (2), at t = 0, is the f0 call at `dt` 0, the same as V1's call at j = 0 (frame f0 shows the call's output, not the predecessor's end). Form (1), mid-scene, is the calls the schedule gives at the attach frame, and the clip's anchor at f0 − 1 goes. Form (3), `fn(fn(v,0),dt)`, is two runs at f0, and the `PROPERTY_CONFLICT` at f0 − 1 that it existed for goes with the anchor. Form (2) under a suspending first play is whatever the schedule gives at f0 (no call on the suspended object, one each on its copies). *Shown:* frame-0 calls at `dt` 0 in the golden's play cases, and the "attach" cases, where an updater added between items is first called on the next item's first frame (`update_to_time`), with no call at the body. *Expected, not shown:* that the three forms reduce to the schedule's calls with no residue; the suspension cases 1–9 and 16–17 and `suspend_first.out` are its test.
- **Unchanged:** C1 (declarations), C6 (`frozen_frame`), and head 2's §6 render-time claims (render reads one sample a frame; the runs are build-time work in the step stage, where the composition was). **Possibly simpler, not claimed:** C2, if each run's `dt` comes from the schedule, so the emitter stops writing `dt_m` as an expression.
- **Head 1 as built** does not change: it makes no zero-step calls and one call a frame, which is the implicit ordinary frame. Only the read rule above moves its expectations.

#### 5. Tests this section owes

- The schedule's order equals the golden call for call, per updater and per object, for all 43 cases plus the new two-updaters-per-level case.
- A scene where one handle holds a traced and a baked updater: its runs alternate per object as the golden's two-updater case does, and the frame's values equal a run of the release.
- A scene with no listed span builds to today's bytes (every supported scene and head 1's tests).

## 5. What moves with B5 (its own commit)

Every test whose step reads a clip of equal or later order together with a traced value changes value. The executor lists each one, with its old and new expectation, in the commit:
- `cpp/eval/tests/step_bake_test.cpp`: `UncommittedReadIsDefect` rests on the `step_misread` hook flipping the old rule's `now`, so it is rewritten or retired with the hook. `ATieGroupReadsEachOthersOldValues` is unchanged, since equal order is k − 1 under both rules.
- Head 1's (`V5` M1) step-clip tests, which land before this.

No SDK scene with a step clip is on trunk yet, so nothing an author built moves.

## 6. Acceptance (by named test)

- `StepBake.RunsInterleaveTwoGroups`: two traced groups whose runs interleave at one listed frame, bit-equal to a hand-composed reference sequence of calls.
- `StepBake.ResumeRunsChildParentChild`: the C, P, C pattern of a two-level resume.
- `StepBake.LeftRunsReadTheLeftLimit`: left runs read S1 and later runs read S3, at a boundary where a clip ends and the next begins.
- `StepBake.ARangeRepeatsItsPattern`: a live-copy range of many frames, each frame running its pattern.
- `StepBake.AGroupNamedByNoRunHolds`.
- `StepBake.ZeroDtRunsTakeZero`: Param n+3 is 0 on `zero_dt` runs and the period otherwise.
- `StepBake.ReadSeesTracedNowAndLaterUpdaterBefore`: B5's mixed read, the rule's own test.
- `StepBake.StepRunsRefusals`: each B2 rule refused by name.
- `StepBake.RunsCostRunsTimesThePlan`, with `CostIsFramesTimesThePlan` unchanged.
- `StepBake.NoRunsIsByteIdentical`: the exact-table fixtures and a head 1 package bake identical bytes.
- End to end: `V10`'s updater-calls golden cases that interleave handles (its "follower" group), built as runs, give values equal to the golden's.

## 7. Size (estimate)

- Schema about 20 lines.
- Validation about 60.
- The stage's loop by runs, with pre-fill and reset, about 150 to 200 (the old reach rule and `prev` state come out).
- Param n+3 about 15.

Tests about 350.
