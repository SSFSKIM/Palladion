# Step runs: the step stage follows the release's executed order inside an instant (C3 V1), v2

Status: v2, staged for its second and last architectural read (C3's ruling of 2026-12-12). It replaces v1 entirely. v1's read is in `read-1.md` beside this page, and its twelve findings are taken in section 9.
Owner: V1 (the stage, and the schema, which goes through C3 to main). V5 owns the schedule and the emitter (section 5).
Builds on: the step stage (`C3 AD13`; `cpp/eval/src/step_bake.cpp`, `cpp/eval/include/palladion/eval/step_bake.h`) and `StepClip` (`cpp/ir/schema/package.fbs`, version 28).
Feeds: `V5`'s emitter head 2; the bake's Y session (the external kind, the call at j = 0 and the read query, in that order, as later stages of this page); AD18's stages 3 and 4.

**Requirement (binds whatever the mechanism):** each updater call sees the values the release's executed order gives it, and each frame shows the values the release shows after that frame's last call. Where this page's wire cannot express a case, the case is refused by name. It is never built differently.

## 1. The model

The binding items in section 3 follow from five statements.

1. **An instant is an ordered list of events.** The events are the schedule's: clip ends (a finishing animation's `interpolate(1)`), updater calls, body edits (zero-length writes), and clip starts and captures (a beginning animation's copies). Their order is the release's executed order, which is the order of AD18's page, section 3.1, steps 0 to 5 (`docs/doperpowers/plans/2026-12-12-p1-c3-play-lifecycle.md`). There is one account of an instant. The schedule (V5) computes it. The emitter cuts it into runs. The stage evaluates the runs. AD18's stages 3 and 4 read the same account.
2. **A run reads an immutable snapshot** of everything committed before its event in the instant. A run is one call, or, for an external group, consecutive calls with nothing between them (section 3, B3).
3. **A group's outputs publish together** at the end of its run, into the snapshot the next event reads.
4. **Only the value after the frame's last run is a sample.** Nothing provisional reaches a clip's end, a start, a capture or the package.
5. **What the wire's names cannot place, the emitter resolves or refuses by name.** The emitter resolves it by carrying a value, or by giving the call its own run. It refuses only where neither can express the case.

**Ordinary frames are untouched.** A frame the table does not list is one implicit pass: each due group once, in ascending order, its steps in index order, on today's sides. The only change on ordinary frames is the read rule (B6), which is the model's statement 2 applied to that pass.

## 2. How the wire places events it does not list

The wire lists runs, not ends, starts or body edits. Every other event at a listed frame k falls at a fixed **seal point**:

| Seal point | Where in frame k | What is sealed there | The release's step (AD18 §3.1) |
|---|---|---|---|
| **E** | before the frame's first run | the ends at k of clips that are not step clips: their end values and every memo they make | 3, a finish's `interpolate(1)`, which reads inputs as the previous frame's last call left them |
| **S** | after the last `left` run, before the first run that is not `left` | zero-length writes at k (body edits), then the starts and captures at k of clips that are not step clips | 5, then 0 and 1: body, construction, begin |
| **F** | after the frame's last run | the samples at k; the end of a step clip ending at k; the start (s_0) of a step clip starting at k | the frame's render |

`left` runs read the snapshot with E applied and nothing that starts at k. Runs that are not `left` read it with S applied. Each also sees every earlier run's published outputs.

Where an event's true position differs from its seal point, and a value it reads or writes is changed by a run between the two positions, the emitter refuses by name. It holds the schedule, so it can tell. Three examples:
- A clip ending at k reads a group whose resume run (an earlier item's finish) precedes this clip's own finish.
- A body call (`ResumeUpdating`, `call_updater=True`) sits between two body edits that touch what it reads.
- A start reads a group that has a run between S and the start's true position.

The stage itself refuses what it can see (B2).

## 3. Binding

Each item carries its reason.

**B1. The table.** `Composition` gains `step_runs: [StepRuns]`, an appended field. Absent and empty mean the same.
- `table StepRuns { first: long; last: long; runs: [StepRun]; }` gives a pattern repeated on every frame of [first, last].
- `struct StepRun { order: uint; step: uint; left: bool; zero_dt: bool; }` is one call:
  - `order` names the group;
  - `step` names which of the group's steps (B3);
  - `left` reads before S;
  - `zero_dt` forces the call's dt to 0.
- A range whose `runs` is empty lists frames on which no group runs. Every due clip holds its previous sample, which is the release's frame where every due updater is suspended.

*Reason:* data only where the release does not make one call per group in ascending order. A boundary is a range of one frame, and live copies are a range over the play. An empty pattern is distinct from absence, and needs no group to name it.

**B2. Admission and refusals by name.** All are refused before any step runs.
- `STEP_RUNS_INVALID`, naming the range and the rule broken:
  - ranges are unsorted, overlap, or have `last < first`;
  - a run names an order that no StepClip has, or a `step` index that its group lacks;
  - in a pattern, a `left` run follows a run that is not `left`;
  - a run names a group none of whose clips is due on some frame of the range (due: f0 < k <= f1; stage 2 widens this to f0 <= k).
- `STEP_RUNS_UNSUPPORTED`, naming the frame and the clips: a zero-length write at a listed frame k on a property whose group has both `left` and non-`left` runs at k. The body edit falls between that group's own calls, and a step's previous value is its own sample, not the edit. The emitter can give the edit to the step as its value instead.

*Reason:* a malformed table is refused at admission and never interpreted (main's (c)). The one case the stage can see but not represent is refused rather than baked.

**B3. Groups, steps and one call.** A group is the set of StepClips of one `order`. Every property a group writes has one track, which is one absolute StepClip per piece.
- **The group is keyed by what is written.** Updaters that write one property, on any handle, are one group (I4). Interleaving with another group is expressed by listing the frame. Nothing is absorbed by contiguity.
- A clip's steps are `step` (index 0) plus `more_steps: [ExprRef]` (indices 1 and up, an appended field). Each is one call of one updater: n outputs, with a component it does not write passed through from its Params.
- A run evaluates step `step` of each of its group's due clips once, with these parameters:
  - Param 0: progress j/N;
  - Params 1..n: the property's value in the run's snapshot;
  - Param n+1: time since the clip's start;
  - Param n+2: the frame period, as today;
  - Param n+3 (new): 1 for a `zero_dt` run, else 0.
- The step computes Manim's dt itself, in V5's proved `dt_m` form over the play-local rounded times, and returns 0 where Param n+3 is 1. The stage supplies no dt value.
- An external run (stage 3) is the one exception to one call per run. It is a maximal stretch of one external group's consecutive calls with the same `left` and `zero_dt` and no event between them. A run never spans an event or a change of run data. Batching beyond that is advisory.

*Reason:* two updaters writing one property must share its running value (the golden's `P plain` and `P dt` both write `shift_x`), and one track carries it. Manim's dt is not the period (`drift.out`). The `dt_m` form is exact, and the bit only forces the zero step.

**B4. The sample and the frame's checks.** A clip's sample at frame k is its value at F. A group no run names at a listed frame keeps sample k − 1. Refusal 2 (`STEP_NOT_FINITE`) is two checks:
- every value a run publishes is finite;
- each committed sample's difference from the previous committed sample does not overflow, for a property that is mixed.

*Reason:* playback reads frames. Intermediate values must be finite to be read, and neighbouring samples are what playback mixes (I8).

**B5. Seams.** At a listed frame where a group's clip A ends and its clip B starts, every run at that frame steps A. B's s_0 is A's value at F. B's first step is at the next frame.

*Reason:* one piece per frame per group, so a run is never ambiguous between two pieces. The release shows, at that frame, the value after its last call, and that is A's value at F, which is B's s_0.

**B6. The read rule, on every frame.** A read taken by a run sees the snapshot of statement 2:
- every clip that is not a step clip, at k, in the run's side: before S for `left` runs, after it otherwise;
- every step clip at its group's latest published value at k, or its sample k − 1 before the group's first run at k.

The snapshot is immutable during a run, and all of a run's outputs publish together, so a group that runs twice reads its own first run's outputs on its second.
- Captured reads are unchanged: they are taken at the clip's start, at S.
- On an ordinary frame this is: lower orders at k, its own and higher orders at k − 1, traced values at k. It replaces `StepClip`'s schema comment and the stage's reach rule, W(r, k), under which a read that could reach any clip of equal or later order was taken whole at k − 1.

*What is static:* which version each read sees follows from the package alone, so a player reproduces the choice. The intermediate values themselves are not in the package. A player reproduces them only by replaying the runs, and nothing after the stage needs them.

*Reason:* it is the release's rule. The old rule diverged wherever one read combined a traced value with a later order's write (section 7 lists what moves).

**B7. Identity within the new schema version** (main's (b), restated). Any version step changes a package's bytes and `package_hash`, because the version is hashed and `hash.cpp` encodes the new fields' ids. So identity is bound where it can hold: within the new version, for a package with no runs and no B6 mixed read, the baked sample resources (`BakedTrackData`) and the render keys equal those baked before the change. Absent and empty `step_runs` give byte-equal packages.

*Reason:* the exact-table fixtures and head 1's clips keep their samples and frames. The comparison is made on resources and keys, not across versions (I6).

**B8. Hash and keys.** `step_runs` and `more_steps` are in the `Composition`, so they are in `package_hash`. Render keys are values.

**B9. Cost, measured** (main's (a)):
- A listed frame costs runs × plan in evaluation steps, plus each reset's clearing of the reads it took, never of all the composition's reads.
- An ordinary frame costs what it costs today, plus one lookup of the frame in the table.
- `StepBake.CostIsFramesTimesThePlan` holds unchanged.
- The time is measured, not argued: the `step_clip` workload's arms, run before and after under the measurement lock as a gate job on main's word, beside the stage's current figure, with one arm adding 10^4 unrelated reads. The figure comes with the code. There is no pass or fail number.

*Reason:* C1's property 3 (frames × plan, not the scene), extended to runs, with total work as well as the step count (N1).

## 4. Advisory: the mechanism (provisional)

- **The frame's view.** In step-stage mode the evaluator reads a step clip's value at the frame being stepped from the stage's slots, never from its End memo. A step clip's End and Start memos are made only after the stage. The slot j of every due clip is pre-filled with sample k − 1, and each run's published outputs overwrite it.
- **Seals.** At E the stage forces the End memos at k of non-step clips that can reach a group running at k. At S it forces the zero-length writes', starts' and captures' memos at k likewise. Each is `call_once`, so a memo made at its seal is final and nothing provisional reaches it.
  - Nothing can demand them earlier: frame k − 1 reads no instant k; `left` runs leave starts at k out; ends at k are first demanded after E.
- **Snapshot per run.** After a run publishes, the stage resets the frame scene's steps that reached a published track (`StateScene::reset`, clearing only the reads it took). The walk cache is structural and stays.
- **What leaves the stage:** the reach test W(r, k) with `steps_reached` in the loop, `taken_now`, the `prev` state scene and the `step_misread` hook. The BUILD_INTERNAL "read before written" defect becomes an assertion that a read of a step clip at k was served from its slot.

## 5. The schedule's and the emitter's side (V5's v2 section, as written; headings one level down)


*Contract, not mechanism. V5 owns the schedule (`python/palladion/animation/schedule.py`, head 2's C0b and its producer) and the emitter; V1 owns the stage and the wire. Names are advisory unless marked `[binding]`. Each item is tagged with the stage of this page that needs it: **[s1]** the table and the snapshot model for traced groups; **[ext]** the external kind; **[j0]** the call at j = 0. It assumes the page's model at its top: an instant is an ordered list of events, a run reads an immutable snapshot of what was committed before its event, a group's outputs publish together, and only the value after a frame's last run is a sample.*

#### 4.1 What the schedule exposes

- **`[binding]` [s1] An instant as an ordered list of events, positioned by the lifecycle's own steps.** For each frame the schedule gives the events of that instant in the order the pinned release applies them. An event is one of:
  - a **call** `(updater, object, dt_kind)`: one attachment on the original or on a named copy of a named play's member; `dt_kind` is `frame` (Manim's own step for that call) or `zero`;
  - a **value event**: an item's progress-0 write at its begin, an interpolation, a finish's `interpolate(1)`, a clean-up's call on its copies, a body item's write (`Do`, a set, a tracker's `set_value`);
  - a **list event**: an add, a remove, a suspend or a resume, which changes who the next calls reach.

  Each event's **position** is its step in the play lifecycle's section 3.1 (`2026-12-12-p1-c3-play-lifecycle.md`): the step (0 construction, 1 add pass and begins, 2 the frame's pass, 3 finish and clean-up, 4 the after-loop call, 5 the body), the top-level item's index in list order, and within an item its sub-phase (copies' updaters, then interpolation; finish, then the resume's recursion level by level, then clean-up). *Why:* one account of an instant. The position is what the lifecycle run executes, so the schedule's producer and AD18's stage 5 give the same positions, and "before or after the body" is the special case of step 5.
- **`[binding]` [s1] Updater granularity.** One `handle.update` is several calls: its updaters in the list order in force, then its subtree's, in the release's recursion order. *Evidence:* the golden's `handle` column is the updater and `role` the object; "resume_counts: a non-dt updater listed before a dt updater on one mobject P (no child)" alternates `P plain` and `P dt` per object. **V10 adds one case:** two updaters on a holder and one on its child, across a play's finish, pinning the per-updater order inside `resume_updating`'s recursion.
- **`[binding]` [s1] Spans and the three kinds of frame.** The schedule gives the frame ranges over which an instant's event list is one pattern (same events, same positions, same `dt_kind`), so the wire carries a pattern per span. Three kinds are distinct:
  - **absent** (the implicit ordinary frame): each live updater called once on its original, in list order, `dt_kind = frame`, no other event between calls;
  - **listed**: any other pattern;
  - **listed empty, hold-all**: a frame whose due updaters are all suspended (the golden's two-level holder between waits, frames 4–5). The schedule produces it; absence would run the updater.
- **`[binding]` [s1] `dt` is Manim's, not the period.** A `frame` call's `dt` is the difference of adjacent rounded play-local times, with the root play's origin (not a span's start, a split clip's or a `Succession` member's). The golden's control case has 0.03333333333333334 at frame 3 and 0.033333333333333326 at frame 5; `drift.out` shows the period would change 313 of 600 whole-second trigger decisions. The schedule supplies the origin; the step computes `dt`.

#### 4.2 Groups: keyed by what is written

- **`[binding]` [s1] Co-writers of one property are one group, lowered to one track.** The emitter's group map joins every updater that writes a property any other member writes (transitively), traced or not. A group's runs share one running value per property: each run reads the committed value the previous run of the group (or any group) published, by the snapshot model. *Why:* two absolute clips on one property conflict (`tracks.cpp:338-360`), and separate clips' own previous samples do not carry the sibling's write. The golden's two-updater case is exactly this: `P plain` and `P dt` both write `shift_x`, and the starting copy reaches 1/64 then 2/64.
- **`[binding]` Co-writers that are not contiguous in the walk** (two handles' updaters writing one property, with other calls between them) are **one group with several runs a frame**, cut where other events intervene (4.3). Each run of the group starts from the snapshot before it: the property's value as the group's own last run at this frame published it (or, for the frame's first run of the group, the value committed before its event), never the frame's previous sample. That is what makes it exact, so nothing is refused for this cause. *Advisory:* head 1 already composes same-handle co-writers into one track; the group generalises it to any position.
- **`[binding]` [ext] A group with an external member is external.** A traced co-writer of a baked property moves into the external group. Where the baked write set is known at compile (the trace failed on that updater), the closure is computed then and costs no round. Where a baked write is first met in a session, it ends the round with a rebuild answer and the fresh run's manifest names it (the Y page's coverage rule); the closure is applied in that run. The Y page's "an order group is one updater's writes" is replaced by this.

#### 4.3 Runs: cut at what a call can see

- **`[binding]` [s1] A run is a stretch of one group's consecutive calls in one instant's event list, and it is cut at every event of another group, every value event, every list event, and every change of run data (`dt_kind`, the state it reads, 4.4).** A traced step is one call's step, so each traced call is its own run. *Example the cut must make:* an external updater's last call of a play and its first call of the next wait, with a `Do` between them, are two runs. *Advisory:* within those cuts, batch consecutive calls of one external group into one run, one callout.
- **`[binding]` [ext] Coverage.** Every call of an external group's updaters is in some run, a call that writes no known clip included; the stage issues it and the reply may write nothing. A traced call is left out only where its trace shows it writes nothing that lands and keeps no state.

#### 4.4 What a run reads, and what the emitter does where the wire cannot name it

- **`[binding]` [s1] Each call reads the state the release's order gives it at its position**: every event before it in the instant applied, none after. The wire names some of these states: the left limit of the instant (before every event of it), the frame's own state (after every value event of it), and, if V1 adds it, "after body event i". The emitter **lowers** each run's read:
  - where the state at the run's position equals one the wire names, for every property the run reads (no event between the two writes a property it reads), the run reads that one;
  - where it does not, and the differing value is known at compile (a body `Do` setting a tracker to a constant, a begin's authored start), the emitter **carries** the value into the run's inputs;
  - otherwise the build is **refused by name**: the updater, the frame and position, the property, and the event it would have to see; one remedy (move the body item that writes it to its own instant with `Wait`, or keep the value in the updater's own state). The exact text follows the refusal rule and is fixed with the test.
- *Cases the lowering must get right:* a tracker set 1 → 2 by a `Do`, then `ResumeUpdating` of a follower that adds it to a counter, then an item whose authored start is 3: the follower adds 2 (neither the left limit, 1, nor the frame state, 3); a finish's resume of item i that reads a property item i + 1's finish has not yet written: it reads item i + 1's pre-finish value, not the frame state.
- **Seams [j0]:** which piece a run at a seam steps (the ending one or the starting one), the first call's seed, and the visible sample there are the page's B-section's, bound with the j = 0 extension.

#### 4.5 Head 2's cuts as runs

Each line says what the golden or a recorded run shows now, and what is only expected until the cut is built.

- **C3, boundary calls [s1].** The boundary's events in executed order, each call its own traced run; the composition into the last step and the symbolic cross-handle interleave go. *Shown:* the call order, by the golden's 43 cases, the three "follower" cases included. *Expected:* C3's remaining work is detection, C3b's substitution on one run's step, and the lowering of 4.4.
- **C5 case 2, calls under live copies [s1].** The copies' calls are runs in the pattern over the play's span; a change in their number is a new span, and "the piece splits where the number changes" goes. *Shown:* the copies called each frame by role, in the golden's play cases. *Expected:* which clips a copy's run writes needs only C5's table.
- **C7, the attach surface [s1].** `ResumeUpdating` at depth k is k + 1 runs at the item's instant, each at its recursion position; `call_updater=True` is one run. *Shown:* "suspend and resume a two-level holder" and "call_updater=True". The empty hold-all pattern covers the suspended frames between them.
- **C4's three forms as "the calls at f0" [j0, a later stage].** Depends on the j = 0 extension, since the current range f0 < k excludes frame-0 calls and the golden's "attach set_x where the ending play shifts x" has two calls at f0. Until then C4 is built in head 2's own forms. *Expected after it:* form (2) is the f0 call at `dt` 0; form (1)'s anchor at f0 − 1 goes; form (3) is two runs at f0, and the `PROPERTY_CONFLICT` it existed for goes; form (2) under a suspending first play is whatever the schedule gives at f0. *Test:* the suspension cases 1–9 and 16–17 and `suspend_first.out`.
- **C2** keeps its proved `dt_m` form; the run's `zero_dt` bit only forces 0. **C1, C6** and head 2's §6 render-time claims are unchanged. **Head 1 as built** makes no zero-step calls and one call a frame, which is the absent pattern; only the page's read rule moves its expectations, named in V1's head.

#### 4.6 Tests this section owes

- [s1] The schedule's events equal the golden call for call, per updater, per object and per position, for all 43 cases plus V10's new case; the empty hold-all frames of the two-level holder are listed empty.
- [s1] A stateful read across phases, through the real stage: the `Do` / `ResumeUpdating` / authored-start case above gives 2; a finish's resume reading the next item's pre-finish value; each also with the lowering forced to refuse, checking the named refusal and that its remedy builds.
- [s1] Co-writers: the golden's two-updater case on one track gives 1/64 then 2/64 on the starting copy. Non-contiguous co-writers: two handles' stateful updaters writing one property (each adds to it), with a third updater's call between them that reads it, against the release: the second co-writer starts from the first's write at this frame, and the third reads that write.
- [s1] A cut: one updater's last call of a play and first of the next wait with a `Do` between them are two runs and read the `Do`'s write.
- [s1] Unaffected scenes: a scene with no listed span keeps its baked sample resources and value-based render keys within the new schema (not cross-version `.pldn` bytes or package hashes, which the schema bump changes); every supported scene and head 1's tests.
- [ext] A traced and a baked co-writer of one property: one external group, its values equal the release's.

## 6. Stages

Each stage can be read, built and landed on its own.
1. **Runs for traced groups** (this page's B1 to B9, with `left` and non-`left` where equivalent, and everything else refused by the emitter or by B2). It includes the B6 read-rule change, as its own commit with its list of what moves (section 7). It delivers head 2's boundaries, live copies, resumes and two-updater co-writes for traced updaters, and the golden's follower cases end to end.
2. **The call at j = 0** (the Y session's ruling). Due becomes f0 <= k for a group's first piece, s_0 is that call's output, and frame f0 shows it. It also covers a seam whose ending piece has no predecessor in the group. It delivers V5's C4 forms as "the calls at f0".
3. **The external kind.**
   - An external group is declared by its order with zero or more clips. Its runs are issued whether or not a clip of it is due (coverage).
   - A callout names its run by frame and ordinal. The builder runs the calls its own schedule gives that run, and the agreement check covers the run's content.
   - Replies are written per clip, and a run may write nothing.
4. **The read query** (Y8's row at e292bb84c): a query reads the run's snapshot, statement 2, so the bytes depend neither on declared against queried reads nor on the order of queries. A repeated query for one (node, property) within one run is refused by name.

## 7. What moves with B6 (its own commit in stage 1)

- `cpp/eval/tests/step_bake_test.cpp`:
  - `SamplesEqualEvaluation`'s `u = early + late` and `where(never, late, early)`: under B6, `early` is read at k and `late` at k − 1. The test's oracle (its previous-frame boolean, around line 235) is replaced by a reference replay of the frame's runs.
  - `UncommittedReadIsDefect` and the `step_misread` hook are retired with the reach test, and replaced by the slot-served assertion's test.
  - `ATieGroupReadsEachOthersOldValues` is unchanged.
  - Every other StepBake test whose step reads both a traced value and a later order is listed in the commit with its old and new expectation.
- Head 1's (`V5` M1) step-clip tests, which land before this: each mixed read is listed likewise.
- The SDK's low-level step-clip surface and its tests (`python/palladion/core/nodes.py`, emitted at `core/scene.py:1162`; `core/tests/test_step_built.py`, `core/tests/test_core.py`): every expectation that moves is listed. Checked at origin/main 1935d3c7d: no authored scene and no example in `examples/SUPPORTED` has a step clip (main's (e)).

## 8. Acceptance (by named test, stage 1)

- `StepBake.RunsInterleaveTwoGroups`: two traced groups interleaved at one listed frame, bit-equal to a reference replay of the calls.
- `StepBake.ResumeRunsChildParentChild`: C, P, C.
- `StepBake.TwoUpdatersOneProperty`: two steps of one group on `shift_x`, alternating per object as the golden's two-updater case does.
- `StepBake.LeftRunsAndSeals`: at a boundary, `left` runs see E's ends and not S's starts; runs that are not `left` see the body edits and the starts; a capture at k reads the value after the last `left` run.
- `StepBake.NothingProvisionalIsMemoized`: v1's counterexample (`reader1, X++, reader2` with X ending at k) gives reader2 the published value, and the next clip starts from the value at F.
- `StepBake.AGroupRunTwiceReadsItsOwnFirstRun`.
- `StepBake.SeamStepsTheEndingPiece`.
- `StepBake.AnEmptyPatternHoldsAll`.
- `StepBake.ZeroDtBitForcesZero`: Param n+3 is set on `zero_dt` runs, and a `dt_m` step gives 0 there and Manim's dt elsewhere.
- `StepBake.IntermediateAndCommittedFiniteness`: both checks of B4, including the −1.5e308 → 0 → +1.5e308 case.
- `StepBake.StepRunsRefusals`: each B2 refusal by name.
- `StepBake.NoRunsKeepsSamplesAndKeys` (B7): the exact-table fixtures and a head 1 package, absent against empty table.
- `StepBake.RunsCostRunsTimesThePlan`, with `CostIsFramesTimesThePlan` unchanged, plus the unrelated-reads arm (B9).
- End to end: V10's updater-calls golden cases that interleave handles (its "follower" group) and the two-updater case, built as runs, give values equal to the golden's. A stateful read across a finish, the after-loop call and a body edit (V5's C2 test) gives the release's value or the emitter's named refusal.

## 9. The first read's findings, as taken

| # | Finding | Where v2 takes it |
|---|---|---|
| C1 | provisional values memoized | statement 4, seals E/S/F, B6, §4 |
| C2 | two sides cannot name every call's state | statements 1 and 5, §2, V5's C2 edit |
| C3 | dt is not the period | B3 (Param n+3 forces 0; the step keeps `dt_m`) |
| I1 | frame-0 calls; seams | B5, stage 2, B2's second refusal |
| I2 | empty schedule | B1's empty pattern |
| I3 | batching across events | B3's last paragraph |
| I4 | co-writers of one property | B3's grouping, `more_steps` |
| I5 | a group run twice | B6's snapshot and publication |
| I6 | identity across versions | B7 |
| I7 | moves not listed | §7 |
| I8 | numeric checks | B4 |
| N1 | reset cost | B9, §4 |

## 10. Size, honestly

Stage 1:
- schema about 30 lines (two appended fields, one table, one struct);
- admission about 90;
- the stage loop by runs with seals, snapshot and the split refusal about 280;
- step-stage slot reads in the evaluator about 50;
- the read-rule change, which removes the reach test, `taken_now`, `prev` and the hook (about −120) and adds the order rule (about +60).

That is about **450 to 500 non-test lines**, with tests about 550. v1's estimate of 250 was for a simpler thing than the problem. This is past moderate.

Stages 2 to 4 add about 60 (j = 0), 250 (the external kind) and 200 (the read query).

Proved invariants this touches:
- the reach-based read rule, which is replaced;
- "a read reaches only samples already written", which becomes "a read sees only the committed snapshot", and its defect check becomes the slot assertion;
- refusal 2, which is split in two;
- the memo's `call_once`, which is kept, with seal points added so that its first call is at the right instant.

These stand unchanged:
- `CostIsFramesTimesThePlan`;
- frame-wise playback;
- the clips' order inside a group, which no value depends on;
- the walk cache.
