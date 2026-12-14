# Orders from the build's solve

Plan page for a head of `V3` (child of `docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md`; design: its `AD17`). Owner: `V3`. Consumers: `V5` (`Compiler.on_lists`, `Compiler.model_reached`, `Compiler.suspension_spans`), part 1 of the frame clock (the declaration pass). Main ruled on 2026-12-12 that the compile may consult the build's solve, under three conditions this page binds (B3, B4, B8). It replaces the anchored-windows page, which was never landed; `V3` keeps it as the record of why.

## Why

The scene-list model orders the events of a `Parallel` before the solve, by windows it proves from the tree (`scenelist._windows`, `Par.timed`). Three reads in a row found a false order in such a proof, each a consequence of the solve's objective that a proof made outside the solve did not see:
- a group held by a later pin;
- a `Succession` that holds;
- an empty group's wait.

The stopgap on `c3/v3-par-hold` closes the instances found so far by refusing timing wherever a hold may come, which costs reach. Meanwhile the cost of not ordering is large: 24 of the 71 tagged compiles stop on an order, which is `AD17` point 4's own condition for reopening. One example is `foundation_seams`, which stops on a cue-only order.

Asking the solve turns orders into facts:
- every anchored scene with a bound lock decides;
- no claim about an objective we do not own is needed;
- no proof cost caps the scene.

## What must be true (binding)

**B1. The compile's order on the default clock.** The compile runs these steps in order:
1. `item(root)`;
2. `pins()`;
3. the solve of the timing table as it stands;
4. `owners.table` and `owners.refuse`;
5. the declaration pass;
6. `_plan` and the rest unchanged.

This order holds where the solve answers (`Compiler.order_route` is "solved"). Where no solve is read, either because no `Parallel` asked an order ("none") or because no solver was found ("windows"), the compile keeps trunk's order: `owners.table` and `owners.refuse` before `item(root)`. A compile that reads no solve then refuses exactly as trunk does, which the 779 recorded cases show byte for byte. The route is decided before step 1, by structure: the scene is not on Manim's clock, its tree needs an order, and a solver is found. On the solved route some refused scenes meet a different refusal first, since `item(root)` now runs before `owners.refuse` and the solve decides orders the windows left open; the head's census names each such scene with both refusals.

Under Manim's frame clock nothing moves: the declaration pass stays before `item(root)`, and the model asks no solve, since F2 leaves every length fixed and every time is arithmetic on the grid. A Parallel there is timed as today.

*Reason:* the model needs the solved frames before its first order question. The frame-clock plan put the declarations before intervals only because a static wait's length depends on them, and that dependence exists under the option alone (B2).

The sentence for the frame-clock plan's B3 "When":

> "All declarations exist before the compile makes its first interval under Manim's frame clock. Under the default clock the declaration pass runs after `pins()` and the solve, since no default-clock length depends on a declaration (the solve page's B2). `Compiler.on_lists` and `Compiler.model_reached` answer from the declaration pass on, under either clock."

**B2. Declarations never change default-clock timing.** No length, hold, pin or cue the compile writes on the default clock reads a declaration. The test compiles one scene twice on the default clock, once with a `dt` updater whose declared span covers a wait and once with none, and asserts identical authored timing (the intervals, constraints, cues and weights the compile writes up to `pins()`, byte for byte). The comparison is taken before any derived span is written: a `dt` updater that steps adds the emitter's own spans to the final table, which is expected and is not a declaration changing timing.

*Reason:* B1's order is sound only while this holds. V5's later meaning for `Wait(frozen_frame=…)` under the default clock changes stepping, not length.

**B3. The same solver, a pure function, checked at the end** (main's condition 1).
- The compile asks the same solver build the package's solve uses (B9's entry), on the timing table alone, and reads each interval's solved start and end in frames.
- After presence and every other writer, the compile solves the final table again. It asserts that every interval it read in step 3 has the same frames.
- Requirements written after step 3 are the suspension `during` (one per span of a suspension cluster), the placement and presence steps, and the updater emitter's step spans (V5). Each of them has a cost the same in every placement (weight 0, or a fixed length: a presence or placement step is a step of fixed length whose start one equality holds to an earlier interval's edge), adds no wait or hold, and is satisfied by the solved placement of step 3. Not every one is feasible in every placement: a step span between two runs the tree does not order holds only while those runs keep their solved order. Satisfied at the solved placement is enough, since adding a constraint the optimum already satisfies, at zero cost, leaves that optimum feasible and still the earliest one.
- *The argument needs a unique optimum, and the solve's is unique* (main asked this be stated). `eval::solve_timing` returns the earliest optimal placement: the optimum each of whose times is as early as any optimum allows. It exists and is unique because the problem's optimal set is closed under taking the earlier of two optima time by time (L-natural-convex), and it does not depend on input order or ids (cpp/eval/include/palladion/eval/timing.h:58–65; `optimize`, :156). So the solver never picks among tied optima by its internals. An added row of zero cost that the earliest optimum satisfies leaves every optimum of the new table an optimum of the old one on the old times. Each of those is then no earlier, time by time, than the old earliest optimum, which is still feasible, so it stays the answer. The re-solve cannot refuse a scene through a tie. The census still counts, as its own figure, every compile whose end re-solve differs from the pre-pass frames. It is a hard check, and nothing rests on that argument: the end-of-compile re-solve asserts the frames are unchanged.
- The base warps' scene `Parallel` (`par(start, root)`) is not among them: it is written before `pins()` today, and it stays before the first solve. It is not a zero-cost extension: with a root of zero preferred length, the solve's tie names `start` and charges the wrapper's elapsed length as a hold (cpp/eval/src/timing.cpp), so writing it after the solve could move a play.
- *Measured on the prototype* (an extra compile cut at `pins()` against the final package's solve, run 7): of 8,865 decided suite compiles, 8,759 read the same frames at the end and none differ; the other 106 have no final build to compare, the build refusing their clips for reasons outside timing (101 SCHEMA_MEMBER_UNIMPLEMENTED, 4 PACKAGE_INVALID, 1 DUPLICATE_NODE_KEY). All 587 decided native compiles read the same frames.
- On a failure the compile raises an internal error naming the play and both frames: "Internal error: the solve placed `<class>` at `<site>` on frames `<a>`–`<b>` before the compile's later requirements and on `<c>`–`<d>` after them; the scene-list model ordered it by the first."

**B4. Nothing presence decides reaches timing** (main's condition 2). One test compiles each of three scenes on the model's arm twice, comparing the core's timing table (intervals, groups, constraints, cues and weights, as the wire carries them) between the two compiles. The test passes when the two tables are byte-identical, root, grid and cues included, after removing exactly the variables B3 names. Before a derived row is removed, the test checks its shape: it is tied only to the anchor B3 allows for its kind (a placement or presence step by one equality from an earlier interval's edge to its start; a suspension span by its start equal to its run's first leaf's start and its end at least each other leaf's end), and its length costs nothing (weight 0, or a fixed length). The check is of attachment and cost, not of feasibility in every placement. B4's scenes carry no updater, so none of V5's step spans is in their tables: a step span ties two existing points by two equalities, which does order them, and a forced verdict changes the `on_lists` answers those spans are built from. So V5's step spans do read what presence decides, and for them condition 2 rests on B3, not on this test. Condition 2 as main restated it (2026-12-12): "Nothing presence decides moves a solved frame. The rows presence does place (an updater's step spans) are zero-cost and satisfied at the solved placement, and the re-solve at the end of every compile holds them to that; every other route from a verdict to the table is shown closed by the leak test." A row that fails the check is compared, not removed, so a verdict cannot hide a constraint it induces between two old intervals behind a removed row.
- The scenes: one the model decides; one with an order only the solve settles; and one with a `Remove` the model reaches.
- The two compiles of each scene: once as the model answers it, and once with its verdict forced by a test hook on `listpresence.verdicts`. The forced verdict is a stop where the model decides, and decided where it stops.
- A negative control: a test hook that makes a verdict add one slack constraint between two old intervals (one the optimum already satisfies, so no frame moves) must fail B4.

*Reason:* if a verdict ever wrote a length, hold, pin or cue, the forced compile's table would differ. B3's end-of-compile check catches a verdict that moves a play in every build; B4 also catches one that writes timing without moving a play yet, which a later retiming could expose.

**B5. The R3 count cycle is cut.** With the alignment port, a defaulted `Write`/`Unwrite` reads its family count from the model before any interval is made. It does so only where the count is the same under every order the tree allows for the plays before it. That needs two things. First, every play before it that can change that family, directly or through a replacement into a member list, is ordered before it by the tree's structure (a `Sequential` chain, or a play's own order). Second, the count the model reads is the same in every order of those predecessors that the tree leaves unordered among themselves; two parallel edits whose order decides where a later replacement writes (AD14's example) fail this. Where either is not established, today's stated refusal stands, and it is given before the solve.

*Reason:* a count read from an order the solve decides would feed a length back into the solve that decides it, and a count that differs between admissible orders is such a read even when the reader itself is ordered. B3's re-solve cannot catch a table built with a wrong count, so the rule is structural and comes first.

*Where it binds:* on trunk no count reads the model (a defaulted `Write` counts its subject's authored members, `creation._drawn_count`), so no cycle exists yet and this head has nothing to cut. B5 binds the alignment port: that head carries the structural rule and its test.

**B6. What stays pure Python.** The structural model stays pure Python and asks no solve. That covers:
- untimed questions;
- `Sequential` chains;
- the plays and their lists;
- every scene whose order check needs no relation between two branches of a `Parallel` (`_Order.concurrent` false).

The solve is asked only when a `Parallel`'s branches must be related.

A `Parallel` is ordered by the solve where every event under it has a frame. That means a play's begin is its first leaf's solved start, its end is the latest solved end among its leaves, and a `Succession` member's set-up is the member's own solved start (or Manim's frame window from its play's begin where the member has no interval). One rule binds the order, the emission and the edges V5 receives (`on_lists`, `model_reached`). The model merges leaves into one play only where their solved boundaries coincide; leaves with unequal solved ends are separate events. The edge an edit is reported at is the frame where the edit ran. A merged clean-up is reported on the parent `Parallel` (`_together`) only where the parent's solved end is that frame, never where the parent is held past its leaves' ends (a pinned sibling, an `.until`). A source is an event at the `Parallel`'s first frame. Events on one solved frame are ordered as today's rule for one frame for certain: authored order, as far as the tree's edges allow.

*As built (V3, 2026-12-12): a solved order that contradicts a play's own.* On a solved build, a `Parallel` whose solved events contradict a play's own order (two Successions in one group whose finishes Manim observes on one frame but whose clocks round to different frames) takes the tree's order instead: the scene-list model stops by name (the play, the event and its frames), presence comes from the tree, the owners table decides as the windows route does, and `order_route` still reads "solved"; a test holds that scene's whole outcome equal to its windows-route outcome, and the corpus has no such stop.

A group's end, for these readers, is its solved interval's end, not its `length`. `length` is the authored nominal duration, and it is early for a group with an anchored child: `Parallel(AnimationGroup(rt), Wait(1).at(2))` ends at 3 s, while its `length` reports 1 (a fact of today's compile, older than this page, found by V5's reviewer and logged on V5's side). The model never reads that length today, because a tree with an anchor is not allowed (`_allowed`) and so is untimed. Under this page the model reads the solve, so the early end cannot reach an order. A caller outside the model that takes a group's end from `length` keeps the early end until it reads the solve's intervals; this page does not change those callers.

**What else the solved frames decide: suspension clusters.** The freeze and `suspension_spans` cluster suspending leaves the tree does not order against one another (`_clusters`, `_gap`). Where the tree proves a cluster's starts equal, the cluster has one span, from that start to the latest end. Where it does not, the cluster has no span, and each reader then goes wrong in its own way today:
- `suspension_spans` returns no span. V5's emitter then steps through a stretch Manim holds, for example `Parallel(AnimationGroup(Wait(2), group=e), Sequential(Wait(0.5), AnimationGroup(Wait(1), group=e)))` with an updater on `e`. C3 has ruled a refusal in V5's file until this page lands: a suspender that no returned span covers.
- The freeze (`freeze_unwritten` through `_gaps`) skips that cluster without a word (read from code; no scene was built for it; logged once, on trunk and older than V5's emitter). A followed property there keeps following its expression where Manim's suspension holds it. This is the same hole, older than V5's emitter, and nothing refuses it today.

On the default clock the solved frames close both readers' holes with one read. A cluster's spans are the union of its leaves' solved intervals: one span for each run of leaves that overlap or touch in time (a leaf that starts on the frame where the run so far ends joins it), from the run's first solved start to its latest end. In the example that is one span, from 0 to 2 s. Manim resumes `e` at 1.5 s, where the short group finishes as the last member of its branch (a `Sequential` branch stands for a `Succession`; the suspension runs' run 3): the default clock holds an object while any holder holds it, a named difference the composite lists ("What the timeline froze"); the release's first-resume rule is the option's (frame-clock plan, part 2). *(Added 2026-12-13 with the suspension runs, `docs/doperpowers/ledgers/2026-12-12-p1-c3-v3-suspension-runs/`.)* Leaves the tree leaves unordered can still lie apart in time; those get separate spans, and the updater steps in the gap between them, which is what each leaf's own suspension interval (`suspenders`) says. Each span stays an interval of its own on the core, its start set equal to its run's earliest leaf start and its end at least each leaf's end (weight 0). These are among the requirements B3 names as written after step 3, so B3's end check covers them. At V5's seam: `suspension_spans` returns `(leaves, interval)` pairs, the runs in solved chronological order (not by `_before`, which cannot order runs split across unordered branches). Each span's solved frames are read with `Compiler.solved_frame(interval, at)`, which takes a span's interval as well as an item, and those frames are the endpoints V5's emitter compares, not its items' times. V5's step spans, written around these runs, join B3's list (above). V5 accepted this binding in writing (through C3, 2026-12-12).

The emitter also compares a span's solved frames with the endpoints of the window it writes in: the attachment's root-child edge, the removal, and the edges `on_lists` gives (a play's begin or end, a member's set-up). Those points come from the tree, and comparing a solved frame with a tree point is sound only where the tree orders the two; inside an unordered `Parallel` it does not. So the compile gives one more read, and the page binds it: `Compiler.solved_frame(item, at)` returns the solved frame of `item`'s `"start"` or `"end"` for any item with an interval on the core. The emitter reads it for every point it compares, an `on_lists` `Edge` included (a begin or a set-up at its item's start, an end at its item's end). It is available from step 3 on, on the default clock. `OnLists` and `Edge` keep their landed types; they gain no frames. Under Manim's frame clock no solve is asked, and the read answers from the frame clock's arithmetic times, as the frame-clock plan gives them. Under Manim's frame clock every start is arithmetic on the grid, so the same union can be computed without a solve; adopting it there is the frame-clock plan's call.

**B7. Tests that need the solver.**
- Where the job requires the tool (`PALLADION_REQUIRE_PLD_IR=1`, C3's job), an order test that needs the solver fails without it; it does not skip.
- On a bare checkout without a built solver, those tests skip, and every structural test runs.
- *Observed while measuring:* the Mac's built `pld-ir`s moved to another schema within one evening, which left no solver of this head's schema on it.
- *Reason this is acceptable:* the gate's job is where an order is certified. A bare checkout still checks everything the structure decides. A solver of another schema is refused by the tool and fails the test, so it is never silently skipped.

*B7 addendum: the solverless fallback* (`C3`, 2026-12-12).
- A compile with no solver to ask answers as trunk's model does: windows proved from the tree, par-hold's `_pinned`, and the one-frame check on those windows. It is for a compile nobody builds from, such as a bare `to_wire()` in a test.
- One source then gives two packages depending on whether a solver was found, so two conditions keep the fallback from failing open in a real build:
  1. A compile whose wire goes to a build must have been answered by the solver. The runner's build path compiles with `to_wire(for_build=True)` (one line of `python/palladion/runner/__init__.py`, edited under main's leave). Where no solver answered, the compile refuses with: "No timing solver answered this build. Looked for: the daemon's `solve` job (<what happened>); `pld-ir` named by PALLADION_PLD_IR (<what happened>). A build needs one of them to answer." Each slot states what was found. A `pld-ir` of another schema shows as "<path> refused the wire: <code>", not as missing. Tests assert the text with the solver hidden and with a wrong-schema `pld-ir`.
  2. The compile records which route answered, as a public read `Compiler.order_route`: "solved", "windows" (no solver found), "refused", or "none" (no `Parallel` asked an order). "refused" means the build's own solver refused the timing table, whatever the diagnostic's code and whichever stage of the solver gave it (`TIMING_CONFLICT`, `GRID_INFEASIBLE`, any `PACKAGE_INVALID` but the one below): the compile raises that refusal as the solve gave it, takes no order from the tree in its place, and is never read as "windows". Only a solver that cannot read the wire, which is one that refuses the container's or the schema's version, is not a refusal of the table: under a build it is "no timing solver answered". The entry's diagnostic carries no stage, so the compile tells the version refusal by its message; both arms refuse the build, so a drift of that text costs a sentence and never a build, and a test drives the real `pld-ir` on a version-skewed wire. Under `PALLADION_REQUIRE_PLD_IR=1`, an order test whose route is "windows" fails; "none" passes. *(Amended 2026-12-12 with the route head: "refused" was read as "windows" before it.)*
- On the windows route, `Compiler.solved_frame` answers the frame the tree proves wherever today's windows prove exactly one. That frame equals the solved frame there: a binding test compiles the same scenes with and without the solver and compares every point the windows route answers. Elsewhere it raises `WindowsRouteUnanswered`, a `SolverMissing` subclass that the needs-solver fixture names and nothing catches (`V5` agreed to this read for its emitter, 2026-12-12).
- Tests: a runner-path compile with the solver hidden fails with the refusal above; a bare compile with the solver hidden reports "windows", and its wire equals trunk's byte for byte.

**B8. Paint ranks may follow solved times** (main's condition 3, stated so no reader takes it for a regression). On the default clock, a narration retiming can now reorder paint ranks and list edits between events the tree leaves unordered. That is the intended meaning, and it is Manim's: its add order is its execution order, which is time.

*As built (V3, 2026-12-12): two hand-offs in different branches.* Between two `Succession` hand-offs in different branches of a `Parallel`, the lists order the set-ups by solved time, where the pinned release takes both on one frame in the order the play lists them. Separately, `Succession.clock` puts a run on whole frames, so Palladion can draw a hand-off one frame before the release, on trunk as on this head. The runs: `docs/doperpowers/ledgers/2026-12-12-p1-c3-v3-solve-proto-runs/two-branch-hand-offs.out` (y drawn from frame 15, x from 16; the solved route decides y then x; the windows route and trunk stop on the scene by name) and `two-branch-hand-offs-release.out` beside it (V10, Manim CE 0.20.1 through a real `Scene`: both on frame 16, in the listed order, both orders run). Default clock only; the order across branches belongs to `AD18`'s stage 1.

**B9. The solver's entry** (routed by main, 2026-12-12: `pld-ir solve` and the daemon job are both built in this head's lane, the subcommand under main's leave for `cpp/ir`'s tool and the job under `C12`'s leave for `cpp/daemon/jobs`).
- **In:** the wire container the compile already writes, with no new table and no new version. Both forms read only its `Timing` (frame rate, root, intervals, groups, constraints, weights) and its cues.
- **What each form verifies of the input:** exactly what the build's first step does (`PackageBuild::from_wire`): the container's structure, the IR buffer's FlatBuffers verification, `check_structure` and the node ids. Then they run `eval::solve_timing`, and no other stage: no validation, no resolve, no bake.
  - So the 270 typeset compiles solve: the build refuses them at its validation stage (SCHEMA_MEMBER_UNIMPLEMENTED), which the entry does not run.
  - A wire the build refuses at its first step stays refused with the same code. The 4 PACKAGE_INVALID compiles are camera and typeset scenes whose typeset results are absent from a bare wire. The prototype's timing-only fallback met the same code on them; the head's census reports which of them solve.
- **Out:** each interval's solved start and end in frames, parallel to `Timing.intervals`, plus the scene's length in frames; or the solve's own diagnostics (`TIMING_CONFLICT`, `GRID_INFEASIBLE`, `PACKAGE_INVALID`), each as `ir::Diagnostic::to_json` writes it. The build's `solve_stage` also checks narration overlap after the solve; that check stays the build's and is not part of the entry.
- **The two forms:**
  - `pld-ir solve <wire>` (`cpp/ir/tools/pld_ir.cpp`): prints one JSON line `{"intervals": [[start, end], ...], "frames": n}` and the diagnostics as `build` prints them; exit 1 on a diagnostic.
  - The daemon job `solve`: the wire as resource 0, as `build` takes it. It is a file of its own, `cpp/daemon/jobs/src/solve.cpp`, with its test, and it registers itself with `PALLADION_DAEMON_JOBS` as `jobs.h` prescribes for job libraries, so no line of `jobs.cpp` changes. It is `Replay::Yes`, since it writes nothing. Its request and reply are tables of `jobs.fbs` (below).
- **The job's contract** (the conditions `C12`'s design session set with its leave, binding, so that the port of the frame path never meets the job):
  - It touches no device, no renderer and no frame state.
  - It runs on the daemon's job thread like every job, between jobs; it starts no thread, uses none of the render path's worker threads, and takes no lock a frame takes.
  - It lives in its own file beside the registry, with no edit to the render job's code or to `build.cpp`.
  - Its result is the solve's own, with parity to `eval::solve_timing` shown in its test.
- **What holds the job's contract, each for what it shows:**
  - *The link proof:* `solve.cpp` is its own object library, `pld_daemon_solve_job`, archived into `pld_daemon_jobs` so that `palladiond`'s whole-archive link carries its registration. Its test links that library alone with the IR build and the daemon core, so a reference that needs the renderer, the RHI or the render-frame libraries, which the test does not link, fails that link. Keeping the handler off other frame APIs, such as `pld_eval`'s evaluator (which the test does link), is part of the contract held by reading it.
  - *A tripwire:* `solve.cpp`'s `#include`s are the exact list its test names, read with comments stripped, so a new include means editing that list where a reviewer sees it.
  - *The contract:* the job runs `eval::solve_timing` after the first-step verification and no other stage, and starts no thread. That is held by reading the handler, not by a test.
- **Parity:** both forms equal the build's `solve_stage` intervals on the same wire at two frame rates (24 and 60 fps) and with a cue, in `cpp/ir`'s tests for the subcommand and in `solve.cpp`'s test for the job.
- **The SDK's seam:** the compile asks one function for the solved frames. It is served by `pld-ir solve` first and by the daemon job once that lands, switched in that one place. A solve diagnostic at compile is the scene's refusal, with the code the build would give.
- *What the timing-only form buys over the whole build the prototype used:* it solves scenes the build refuses after the solve (the 270 typeset compiles, and the corpus's PROPERTY_CONFLICT scenes), and it pays no bake.

The job's tables, appended to `cpp/daemon/jobs/schema/jobs.fbs` as read by the schema owner and by `C12`'s design session (2026-12-12); the header's job list gains "solve", `python/palladion/runner/jobs_fb.py` is regenerated, and `jobs_schema` changes with the file as for any edit of it:

```
// solve: the timing solve alone of the wire container (resource 0), as `pld-ir solve` gives
// it: the wire verified as the build's first step verifies it, then eval::solve_timing on its
// Timing and cues; no other stage runs. Replay::Yes: it writes nothing.
table SolveRequest {
  jobs_schema: string;
}
// One timing interval's solved bounds, [start, end) in frames on the scene's grid.
struct SolvedFrames {
  start: long;
  end: long;
}
table SolveReply {
  outcome: Outcome;            // the solve's own diagnostics when not ok
  intervals: [SolvedFrames];   // parallel to the wire's Timing.intervals
  frames: long;                // the root interval's end
  rate_num: long;              // the frame rate solved on, num/den
  rate_den: long;
}
```

**The cost, measured as an upper bound.** The prototype paid one extra compile, cut at `pins()`, plus one whole `pld-ir build` (spawn, read, solve, bake) per compile. On palladion-cpu under a load of 11–21 (run 7), that was median 6 ms, mean 7.6 ms, max 618 ms a compile over the suite's 10,174 solved compiles, and median 5 ms, mean 6.4 ms, max 134 ms over the 736 native compiles. The entry pays for neither the extra compile nor the bake.

## What happens to the positional-stops page

- P2's `U` and P4's frames read "timed" as "ordered by the solve" (B6). Their arguments rest on proved orders, which the solve gives exactly.
- P4's check of one proven frame becomes a check of one solved frame.
- P3, P5 and P6 do not change.
- The page's head shrinks only by the text that explained windows; its mechanism stays.
- The stopgap's `_pinned` and `_windows` remain for Manim's frame clock and for scenes with no solve to read. Under the default clock they are no longer consulted where the solve answered.

## The prototype (answering C3's question)

- **Built** on today's `pld-ir build` as scratch branch `c3/v3-solve-proto` (a8bca4599, never a slot). It compiles once with the model off, builds the wire, and reads the solved intervals back by index. Its own tests pass on the Mac.
- **Host census** (palladion-cpu, scratch head 254515469, run 7, the whole suite, the natives, the corpus and the examples; its script, the accounting and its output are in `docs/doperpowers/ledgers/2026-12-12-p1-c3-v3-solve-proto-runs/`, with the host's temporary and checkout directories shortened in the lists). This head runs the one-frame check (P4's guard: a begin the canonical order takes before another play's clean-up on the same frame) on solved frames wherever the order uses them. An earlier run (ba9652faf and 2d33a62e9) ran it only on windows proved today and reported 214 and 678 decided; those were upper bounds, and these figures replace them.
  - Suite, 249 order stops today: 121 decide; 127 reach a later stop (95 one-frame, 26 padding, 4 the play breaks a group apart, 2 Manim cannot find a mobject in the scene); 1 is unmeasured (a tracker read of a node not in the scene, refused before the timing table is complete).
  - Natives, 734 order stops: 587 decide; 147 reach a later stop (101 one-frame, 19 padding, 10 breaks a group apart, 17 cannot find a mobject).
  - No order stop stays an order stop. No decided compile becomes a stop. No compile decided both ways changes its model wire.
  - Condition 1 (B3), its own figure, over every decided compile: suite 8,759 of 8,865 "same", **0 differ**; 106 have no final build to compare (101 SCHEMA_MEMBER_UNIMPLEMENTED, 4 PACKAGE_INVALID, 1 DUPLICATE_NODE_KEY, each the build's refusal of the clips, which the pre-pass wire cut at `pins()` does not carry). Natives: 587 of 587 "same".
  - The 24 tagged order stops: 21 decide (foundation_seams's tagged compile among them); 3 reach a one-frame stop (`test_repeated_introductions_in_a_sequence_cost_work_linear_in_their_number` twice and `test_the_engine_paints_in_the_order_of_latest_placement[tree]`, each a `Show` begin on the frame another play ends). The fixture's two compiles add two tagged order stops: one decides, and one reaches its one-frame stop by design.
  - Recorded corpus, 14 order stops: 6 decide (gen0079, own0120, own0348, own0577, own0863, own0890); 7 reach a one-frame stop, all of them a member's set-up (gen0362, gen0398, gen0562, own0549, own0601, own0607, own0789); gen0204 reaches padding. Supported examples: foundation_seams decides, and its end re-solve is "same"; camera_pixels has no frames from a bare build (PACKAGE_INVALID: its typeset results are absent), and it is decided today with no `Parallel` to order.
  - **The 196 one-frame stops** (95 suite, 101 native; 88 recorded cases and 7 scenes written in tests, each compile named in `docs/doperpowers/ledgers/2026-12-12-p1-c3-v3-solve-proto-runs/one-frame-stops.tsv`) fall into two halves:
    - 95 are a play's begin on the frame another play ends, in branches the tree leaves unordered (an `Add` of no length ending at a sibling's begin, a `Show`, a transform's begin at a fade's end). These are the one-frame rule doing what it does today for a timed `Parallel`; the solve only puts more events on one frame.
    - 101 are a `Succession` or group member's set-up on the frame another play ends. Today's windows give a set-up Manim's frame for it, give or take one frame, so a set-up is never on one frame with anything; the prototype gives a set-up its own interval's solved start exactly. A set-up given a window around that start would be unordered against the end instead, an order stop. So both readings stop these scenes.
    - What would take both halves: ordering one solved frame's events as Manim's plays do (clean-ups before set-ups), not by authored order. Ordering that way would decide these scenes, where today the model stops. That is a design change to the canonical order, not a binding of this page. `C3` ruled (2026-12-12) that it gets a page of its own after this head: `V10` records the one-frame cases under the pinned Manim first, and the page is written on those records. It can only turn a stop into a verdict, so it does not hold this head.
  - **The other later stops**:
    - padding (45: 26 suite, 19 native; `Unported("padding")`: a list edit through a member list Manim's alignment may have padded). The alignment port takes these; its page names the padding stop as the one verdict it moves.
    - "the play breaks a group apart" (14: 4 suite, 10 native; `TransformMatchingShapes` leaves Manim's internal groups of shape matching on the scene, which the model does not port). No follow-up on the board takes these; they remain a named limit. What would take them: `TransformMatchingShapes`' internal groups on the model's table (its shape matching ported, so the groups it leaves are known lists).
    - "Could not find … in scene" (19: 2 suite, 17 native; `ManimRaises`: Manim's own `Scene.replace` raises there). These are faithful: the release raises, so a stop is the right answer, and no follow-up should lift it.
    - The positional-stops page, shrunk, gives every later stop its answers up to the stop.
  - 954 suite compiles have no frames: 557 without a timeline, 270 SCHEMA_MEMBER_UNIMPLEMENTED (typeset members a bake does not evaluate yet, which the tests themselves allow), 118 refused before the timing table is complete, 5 TIMING_CONFLICT, 4 PACKAGE_INVALID. None of them is an order stop. The first census's 334 compiles with no solve read (the host's `pld-ir` was older than the head) are inside this measured set since the rerun with a `pld-ir` built at the head. The 270 stay out of the prototype's figures because the whole build refuses them after the solve; B9's timing-only entry solves them.
- **How it under-reports:** the prototype needs the whole build, so a scene the build refuses for another reason has no frames. B9's entry solves the timing table alone.

## Size

- Code: about 150–200 lines: the solve call and the reorder in `compile`, the solved order in `scenelist._Order`, the end check, the R3 cut, and the suspension clusters' spans from solved frames (`_gap`).
- Tests: about 250 lines: B2, B3's failure text, B4, the solved orders, the suspension example above for both `suspension_spans` and the freeze, and the prototype's cases kept as tests.
- The entry (B9), in this head's lane: the `pld-ir solve` subcommand with its parity tests, and the daemon job (one file and its test, the tables above, no line of the registry).

## Acceptance

- The census at the head, run with the entry, reports:
  - how many of the 24 tagged order stops decide, each tagged compile named;
  - every decided compile whose model wire changes against today's windows, each one named and explained;
  - the supported examples' verdicts, foundation_seams first;
  - the solve's added time per compile.
- The one-frame stops the solved frames newly reach are counted on their own, each named.
- No decided compile becomes a stop.
- B2, B3 and B4 each have their test, B4 with its negative control.
- B5, on trunk: the defaulted `Write`'s count reads the subject's authored members in every order the tree allows for the edits before it (a test with two parallel edits that decide where a later replacement writes), and that scene is refused on the solved route (`OwnerRefused`, `AD14`'s order-independent refusal) and never builds. The structural rule's own test comes with the alignment port, the first change that makes a count read the model.
- B6: a test with a merged play whose parent is held past its leaves' ends reads `on_lists`' off edge at the leaves' end.
- The entry: parity at two frame rates and with a cue.
- `Compiler.solved_frame`: a test of an `on_lists` edge inside an unordered `Parallel` reads the edge's solved frame.
- The suspension seam: two disjoint pinned suspenders written in reverse authored order give two spans in solved time order, each its leaf's own interval (0 to 30 and 60 to 90 at 30 fps), and the freeze holds each followed property over each span alone, so it follows its expression between them. The updater's steps between the spans are tested with `V5`'s emitter, in its head 2 (trunk has no emitter).
- The freeze: a test with the suspension example on a followed property of `e` shows the freeze holding through the run, 0 to 2 s.
- The suspension example gives one span, 0 to 2 s, from `suspension_spans`, and none on the windows route. The test with an updater on `e`, and the retirement of V5's interim refusal, are `V5`'s emitter's, in its head 2 (trunk has no emitter and no interim refusal).

## Wording for the composite (landed with this page, each marked as decided and not on trunk yet)

- In place of "ranks never follow solved times": "On the default clock, ranks between edits the tree leaves unordered follow the build's solved times (the solve page's B8): a retiming can reorder them, as Manim's add order is its execution order."
- In place of "the solve stays the build's": "The solve is the build's. The compile consults the same solver on its timing table, a pure function, and asserts at its end that the later requirements moved no play (the solve page's B3)."

*(Amended 2026-12-12 as built on `c3/v3-solve`: B3's and B4's "weight 0" reads "a cost the same in every placement", since presence and placement steps are fixed-length steps held by one equality; touching runs of suspended leaves are one span; `suspension_spans` returns pairs whose frames are read through `Compiler.solved_frame`; and the two tests that need an updater emitter are `V5`'s, in its head 2, by `V5`'s written agreement. No property this page binds moved.)*
