# C3: the Python stepped bake's session under Y — the step stage calls the builder

Plan page for the second milestone of `AD13`'s Python stepped bake (child of `docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md`, `AD13`). In this page, "the amendment" is `docs/doperpowers/plans/2026-12-12-p1-c3-python-bake-amendment.md`; "M1's page" is `docs/doperpowers/plans/2026-12-12-p1-c3-v5-m1-stepped-bake.md`; "head 2's page" is `docs/doperpowers/plans/2026-12-12-p1-c3-v5-emitter-head2.md`; "`AD18`" is `docs/doperpowers/plans/2026-12-12-p1-c3-play-lifecycle.md`; and "`Y8`" is the interface ledger's row (`docs/doperpowers/plans/phase1-interface-ledger.md`) as amended at e292bb84c, after `C12`'s ruling on the query turn (6e76f73b3, `docs/doperpowers/specs/2026-12-11-below-package-design.md`). Section (g) of the amendment chose Y; the owner approved root `I5` for Y, and root `I2`'s step (6b) states Y's form (both at ec8c8eba0). M1's page, section 1a, makes this milestone M1's stage 2. Where this page and the amendment, root (6b), `I5`, `Y8` or `AD18` differ, those documents decide.

**Status.** Version 4, 2026-12-12: the all-external form. The third architectural read (a771766c15cd859a1) found version 3's keys design unsound, and C3 and main cut to this floor (section 9). Sections 1 and 2 as rewritten get their own architectural read, which C3 dispatches, before any of stage 2's code. Section 4 is `V1`'s, taken in as written. Nothing is built.

**What it is for.** About a sixth of the core's 557 bake scenes build with M1's stage 1 alone (M1's page, "What M1 is for"). Under X the rest would be refused: 87 to 152 of the 557 by the decisive count, against a line of about 28 (the amendment's section (g), "The count's outcome"). Under Y the engine's step stage calls the builder, which runs every updater of a bake scene in the release's order over working values the stage seeds, so the third-kind reads, the split and a moved span need no refusal, and no order inside a frame enters the package.

## 1. What must be true first (binding)

Each item states its reason. Every other part of the page is advisory.

1. **A scene in which any updater does not trace, or in which a `Do` changes a traced updater's captured state, runs every updater the schedule calls as external; decided at the compile, told to the fresh process, no round.** The `Do` cause is detected as M1's page has it: the trace registers each updater's captured places (`_Capture.places`), and when the script's `Do` runs, every such place is compared before and after its call; a place that changed makes the scene a bake scene (M1's page, section 4, "The write half", and acceptance 9; the amendment's section (d)). Either cause costs the restart before the session (section 6, *bake all*), not a round inside one. Forms that follow an expression and that the schedule does not call are not updaters here, and stay as they are. *Why:* with every updater in Python, the release's order among them is executed, not lowered, so no version inside a frame crosses E, and absorbing refuses nothing that builds today (section 2, the schedule-edit refusal).
2. **Every read whose value in the package is not `Constant` comes from the stage, never from the builder's own Python objects.** It is decided per read, by the compile's own binding time over everything in the read's reach: the property's clips and expressions, an ancestor's transform for a world-frame read, and whatever it follows. Only a `Constant` read may come from the builder's own objects. A read whose reach holds a runtime input is refused by name, as a baked sink is (section 4, its part 6). *Why:* otherwise a step reads a value the package does not hold, a silent wrong frame (`V1`'s condition for Y).
3. **The package holds no order inside a frame** (`AD18`, section 3.5 and B5). Every external clip sits in one order, E. Within each callout, the builder runs every due updater call in the release's order from its schedule. *Why:* `AD18` chose lowering over sequencing in the package, and section 9 records the two designs that tried to order inside the stage.
4. **Values written by updaters and by a body `Do` are shared working values in Python:** keyed by object or copy and property, shared across the calls of a callout; a property that has a clip is seeded from the stage at each callout, and a copy's working values persist in the session across callouts (section 2). *Why:* every writer of them runs in the one process, in the release's order, so they are exact by construction; what crosses E is only an updater's read of a value no updater writes, and a non-updater's read of a baked key (section 4, "What the stage keeps").
5. **Every scheduled updater call is made, zero-output calls included, and every body event.** The compile's heartbeat key gives the stage a callout on every frame where any external updater is attached (section 4, its part 4). A write the package has no clip for ends the round with a rebuild answer (*new writer*, section 6). An end-of-run check finds every scheduled call made. *Why:* the stage plans only what the wire declares, so a call that only changes state would otherwise never run and nothing would disagree (finding 1 of the first read).
6. **A read first met in a session costs no round.** A query carries its state (section 2), and the stage serves it as a declared read. *Why:* the owner ruled Y on a rounds figure (7 of 557, y-measurements.md section A) that counts no read rounds.
7. **No Python state of a session is read by any later IR build** (root `I2` (6b); the amendment's section (h)). A build whose steps discover a new writer is redone by a fresh builder process. *Why:* (6b) states it.
8. **The first scheduled call of a baked updater starts from the state of a process that never ran it.** The plain restart (section 6) is built first, and stage 2's code does not wait on a lift. *Why:* a trace probe that fails partway has already run author code in that process (M1's page, section 4, "pristine state"; finding 4).
9. **The session's rules are `Y8`'s,** in force from the landing that adds the session; section 3 restates them. *Why:* that text is the contract with `C12`.
10. **Each job that runs the step stage owns its `SceneEvaluator`, created from its own package.** Nothing on the evaluation path is shared between jobs, and a parked session keeps its own across the park; anything a reply or a test reports as its own count is counted per job. *Why:* this is what makes concurrent stages, and a parked session beside the serial worker, safe.
11. **A scene with no external updater gets nothing added by the session:** the same baked samples and render keys within the new schema version, no heartbeat key, and a frame without a callout costs no more than a constant lookup. Bytes are not promised across the version step. *Why:* nearly every scene is traced-only, and rendering speed comes first.
12. **`pld-ir build` refuses a wire with external steps unless it is given the recorded writes and reads** (root (6b)). With them it builds the bytes the session built.
13. **The agreement check is per key, against the due set** (section 4, its part 5). The request's due set comes from the package's resolved clip bounds; the builder's comes from its schedule, over the script's lists and the solve through `V3`'s seam; the heartbeat covers frames with no other key. A mismatch fails the build whole, by name. *Why:* a difference means the answer belongs to other calls, a wrong frame no later check sees; the heartbeat is a compile-owned key in the package that replays identically and exists only in a scene with an external updater; it indexes and covers but proves nothing about order and multiplicity, which the schedule's tests prove against the updater-calls golden (item 16).
14. **No sample is committed before every check that can fire late has run** (the amendment's section (g), condition 4). *Why:* a check met on the first read can fire after author code has run.
15. **The call at j = 0 for every updater in a bake scene** (section 4, its part 7). Head 2's first-call forms apply only in scenes with no external updater (head 2's page carries this as a scope line). *Why:* M1's acceptance 18 stands on it (`docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-m1-runs/first_call_after_body.out`).
16. **One schedule.** The builder's calls come from `python/palladion/animation/schedule.py`, and nothing else computes a frame, a call, a side of the body or an order (M1's page, section 3). The schedule exposes the scene-wide executed order at updater granularity, and the value events (each item's interpolate, finish, clean-up, begin and construction), each with the clips it touches, so the builder can name each read's state; both are `V5`'s later cut, after head 2's `C0b`. Its test is `tests/parity/goldens/updater_calls.json`, 44 cases (V10, 378004ede); the per-updater recursion order is pinned by its family case (on the play's frames, per copy: P plain, P dt, then C as a member; at the finish, on the originals at `dt` 0: C, then P plain, P dt, C again, since `resume_updating` resumes and calls the child first; after it: P plain, P dt, C). *Why:* the amendment's section (a), "with one copy it cannot drift".
17. **The rounding property** (main, binding). In a bake scene a traceable updater's samples come from Python, not from the stage, so adding a bake may move another updater's samples by rounding where the math functions differ. It is a named property of the scene, not a defect, and one test states it (section 8, test 11).
18. **An animation and an external clip on one property follow head 1's rules for an updater beside an animation's write, unchanged** (section 4, its part 3): the path rule and one writer per property per frame. An incremental write beside an animation's write of the same property is refused by name (section 2). The live rule itself is not built yet: `_live_rule` (`updaters.py` at 64843fa3b) raises `WAITING["live"]` until `V3`'s compile lands, so an external updater under live copies waits on it exactly as a traced one does.

## 2. Callouts, read states and working values (binding)

*Subject of the architectural read with section 1. Names are advisory.*

- **Callouts by piece** (section 4, its part 1). An ordinary frame is one callout. At a cut the stage calls twice: first the ending piece's last sample, for the left-side calls (the finish's calls, the after-loop call, the body's calls, a wait's entry call); then the starting piece's call at j = 0, for the first frame's calls. *Why:* a cut needs two versions of a baked key, what a capture at the next start reads and what the frame shows. These are two samples of two clips, and neither callout then asks for a state that depends on the sample it is computing. This replaces "one callout per frame".
- **Each read carries its state, from a closed set:** the left limit at k; the capture state at k; the shown state at k; the shown state at k − 1 (a copy's call made before its item interpolates, and the finish order). Every declared read and every query names one. The builder names it from the event order, from the schedule's value events (section 1, item 16). The set stays at four (C3): a read through a live play of the reader's own property has no state of its own (the incremental refusal below, and the lift).
- **A read whose reach holds clips in different event states is refused by name** and counted (section 8, test 14). *The lift (listed, not built):* the stage evaluating a choice of state per clip; `V1` prices it at about 300 to 500 lines in the evaluator's core (section 4, its part 1).
- **Seeds** (section 4, its part 2). A key's working value is seeded, at each callout, from the property's composed value in the state of that callout's first call, carried per key in the request; not from the clip's previous sample.
- **A copy's working values persist in the session across callouts; only properties that have a clip are seeded per callout.** *Why:* re-seeding the copies from one composed value would erase their divergence, which is M1's named difference (M1's page, acceptance 1; `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-m1-runs/live_copy_blend.py` and `.out`).
- **Coverage and agreement:** the heartbeat key and the per-key check (section 1, items 5 and 13; section 4, its parts 4 and 5).
- **Refused by name, each failing the build whole:**
  - a clip that ends at a cut and reads a key a left-side call changes;
  - a key written at a single instant only;
  - a body call whose read a later body edit changes, where the builder cannot carry it;
  - a read whose reach mixes states (above);
  - a runtime input that reaches an external step (a baked sink);
  - a bake's read of what an animation function writes: the place it writes holds a poison, and the read is refused;
  - an incremental write of a property an animation writes beside it, as for a traced updater (head 2's page, cut C3c, item 3: "an incremental live write keeps its refusal");
  - a schedule edit inside a step, `BAKE_EDITS_UPDATERS` (M1's page, section 4). A run on palladion-cpu at 64843fa3b (one scene per verb, a traced `dt` updater that also calls the verb on its argument, built with `to_wire()`) found head 1 accepting it: `add_updater`, `clear_updaters` and `suspend_updating` were dropped silently; `remove_updater(other)` left `other` running for the whole scene, where the release removes it after the first call; `resume_updating` raised `RecursionError`. Head 1 refuses a schedule edit inside a traced step by name from its next commit, so absorbing refuses nothing that builds today.
- **What the all-external form costs** (main, binding). Build time, absorbed against traced, is one of the measurements that can bring X back (root `I2` (6b)); test 14 reports it for bake scenes. *The model, not a run* (`V10`'s model, `docs/doperpowers/ledgers/2026-12-12-p1-c3-v10-bake-build-model/bake-build-model.out`, on main at f782f6601): each of the 557 core bake scenes' release updater calls (median 4,920, p90 13,927.8, max 42,742 a scene; line 16), counted at the release's 30 fps, times an assumed per-call cost. Lines 19–21: "at 30 us: median 0.148 s  p90 0.418 s  max 1.28 s  total 109.7 s; scenes above 1 s: 1 of 557 (0.2%)"; "at 50 us: median 0.246 s  p90 0.696 s  max 2.14 s  total 182.8 s; scenes above 1 s: 21 of 557 (3.8%)". Calls scale with the frame rate, so at 60 fps every figure doubles (main's caveat). *The worst case, an estimate at 60 fps:* many traceable updaters and one bake, 100 followers in a 60 s scene at 60 fps, at about 30 µs a call, add about 11 s per build, against well under 1 s traced. **What decides whether the manifest lift becomes planned work:** the per-call cost measured on M1 stage 1's first translated bake scenes, at the frame rate the owner's renders use (test 14). If 50 µs a call at that rate puts more than a few percent of scenes over a second, or a real scene's build time is material to the edit loop, the figure goes to main before the lift is decided.
- **Conditions and lifts, listed and not built:**
  - *The manifest lift:* trace again, in a bake scene, the updaters the builder shows need not be external. Built only after a real scene's build time goes to main (above).
  - *`AD18`'s later updater stage* (`AD18`, section 3.1 and section 7, point 4) lowers a stateless traced updater to a live expression, where head 1 makes every write a step clip; until it lands, "tracing buys only build time" holds for every updater. Two conditions on that stage: in a scene with an external updater, a stateless updater is still external, and one whose reach holds a runtime input is refused by name, never baked with the input frozen; and when it lands, absorbing a stateless updater costs more than build time (the package holds samples where an expression was, and at sub-frame times the value is mixed between two samples), so the all-external rule is weighed again then, against the component lift (section 9).
  - *The per-clip state choice* (above).
  - *`V1`'s read state that leaves out the reader's own clip* (section 4, its part 3): the lift that would build a read through a live play of the reader's own property, for traced and external updaters alike; about 60 lines of `V1`'s.

## 3. The callout and the wire

- **`[binding]` The request and reply tables' meaning is the contract between the stage, the daemon and the builder; `V5` owns it.** Their fields and outcomes are below. The wire's encoding and the in-process form (stage 1's interface, the injected source) may differ; **one conformance test drives both forms from one table of cases**, so a field added to one form and not the other fails (finding 6).
- **The unit:** callouts by piece (section 2): one on an ordinary frame where an external updater is attached, two at a cut.
- **Request** (section 4, its part 1): E, the frame k and the piece (ordinary, ending or starting); each due key with its call count j and length n; each key's seed; and each declared read with its state and value.
- **Reply outcomes, a closed set:** *writes* (each due key's values, by position, read back from the working values; a callout with no due key but the heartbeat replies with the heartbeat alone); *rebuild* (section 6's moves, as data); *a query* (below). A named refusal (the agreement check's mismatch and section 2's refusals) is a value in `V5`'s payload tables, not a new turn. A malformed reply is `STEP_REPLY_INVALID`, and only that; a non-finite value goes through the stage's refusal 2.
- **`[binding]` The query turn (`Y8`; `C12`'s ruling at 6e76f73b3).** Within one call, the builder's turn is the answer or a read query (node, property). The job serves the query and waits again for the same call; turns alternate strictly. A query carries the call's number and its own index, and the value echoes both. A query names its state (section 2) and reads the stage in that state, the value a declared read would have carried, so the bytes depend neither on whether a read was declared or queried nor on the order of queries. A second query for one (node, property) within one call is refused by name, so the builder keeps what it was told (nothing changes within a call). A query the job cannot serve from its own state fails that job only and ends the session. The job reports the queries served per call.
- **`[binding]` The clocks (`Y8`).** Each side's clock measures only the other side. The per-call timeout (30 s by default, set per build, monotonic) is the builder's cumulative time across its turns of that call, stopped while the daemon serves a query and not restarted by one; it fails that job, not the daemon. The client's deadline runs only while the daemon holds the turn. The job is `Replay::No` under its own name, and a builder process that has sent its first turn never submits that build again.
- **`[binding]` The rest of `Y8`:** a job never waits on its client while it holds anything another job needs; a job that may call its client says so in its registration, never as a case on the name `build`, and runs on the serial worker until its first call, then gives up the worker for good; one call in flight per session, calls numbered, a late or repeated turn refused by name; a parked session, and the serving of a query, touch no device, renderer or frame state, no frame-production worker and no lock another job waits on; a closed connection ends the session at any turn and frees its build.
- *Advisory, the builder's side:* a request becomes the working values (seeded per key; copies kept across callouts), the piece's calls from `schedule.py` in the release's order, and the writes read back; a read of a stage value not in the request becomes a query with its state.

## 4. The stage (`V1`'s section)

### The step stage's part (V1)

*This section comes from reading the step stage on origin/main: `cpp/eval/src/step_bake.cpp`, `cpp/eval/include/palladion/eval/step_bake.h` and `cpp/eval/src/captures.cpp`. Its schema changes go to main through C3. It describes the all-external form: in a scene with any external updater, every updater is external. The builder runs them all in the release's order, over working values the stage seeds and the builder shares, within each callout. Nothing in a frame is ordered inside the package (AD18 §3.5).*

**What the stage keeps.** Its rule is unchanged: one sample per frame per clip. A lower order is taken at k, and an equal or higher order at k − 1. There are no trackers, lag keys, exports or placement inside the stage. Only two kinds of value cross E:
- an external call's read of a value that no updater writes;
- a read of a baked key by a reader that is not an updater.

**1. The external kind: one order E, called once per piece.**
- Every external clip is in one group, of order E. That group is declared by its order, with zero or more clips.
- **An ordinary frame gets one callout.**
- **A cut gets two:**
  - (a) the *ending* callout. It computes the ending piece's last sample, at k, for the calls on the left side of the cut: the finish's resumes, the after-loop call, the body's calls and a wait's entry call.
  - (b) the *starting* callout. It is the starting piece's call at j = 0, for the next play's first-frame calls, at dt 0. This piece is always marked j = 0, so frame k shows the call's output.
- *Why two, not one with a state per read:* at a cut a baked key has two versions, the value after the left-side calls and the value frame k shows. These are two samples of two clips. Neither callout asks for a state that depends on the sample it computes.
- **The request** carries:
  - E, k, and the piece (ordinary, ending or starting);
  - each due key, with its call count j and its length n;
  - each key's **seed**: the property's composed value in the state of that callout's first call (below);
  - each declared read with its **state**, from the closed set below.
- **The reply** gives each due key's values, by position. A missing key, an extra key (one not due at that piece), or a wrong count is `STEP_REPLY_INVALID`. A value that is not finite goes through refusal 2, as for a traced step. The stage is given the callout as an interface. With external clips present and no callout, the build refuses by name. A replay of recorded writes uses the same interface.
- **The states, a closed set:**
  - the left limit at k, S1: clips that end at k are in, clips that start at k are out;
  - the capture state at k, S2: ends and zero-length instants are in, positive-length starts are out;
  - the shown state at k, S3;
  - the shown state at k − 1. In the release a copy's call runs before its own item interpolates, and at a finish an item's resume runs before the next item's finish. Those reads see the animation's value of frame k − 1.
- **The stage serves all four as it stands.** S1 and S3 are `take` with its two leaves. S2 is the capture walk's state. The shown state at k − 1 is the `prev` state scene, `take(*prev, k − 1, …)`, which the stage already keeps for reads of equal or higher order. Its cost is the steps the read waits for at frame k − 1, shared through that frame's scene by every read taken there. None of this needs new code beyond choosing the state per read.
- **A read whose reach holds clips in different event states** (one Read whose value depends on clip X at S1 and clip Y at S3) is refused by name by the builder.
  - *The lift's price, not for building:* evaluate one read with a choice of state per clip. The walk and `track_value` would take a per-track activation, and for k − 1, a per-track time. The walk cache would be keyed by the choice vector, and every Read inside an expression would honour its clip's choice. That is about 300 to 500 lines in the evaluator's core, touching the hottest path, so it isn't worth doing until a count asks for it.
- **A query** is served in the state of the call that makes it, as a declared read would be. A repeated query for one (node, property) within one call is refused by name. The stage records each query with the session's writes, so a replay and the next rebuild see it. The checks a declaration would have run (validity, and refusal 7's reach to a bake made after this stage) run at the query and refuse by name.

**2. Seeds.** The builder's working value for a key is seeded, at each callout, from the property's composed value in the state of that callout's first call. That is S1 for the ending callout, S3 for the starting one, and S3 at k − 1 for an ordinary frame. It is not taken from the external clip's previous sample. The value comes from the stage, carried per key in the request.
- On an ordinary frame the composed value at k − 1 includes E's own sample k − 1, which is the running value.
- Only properties that have a clip are seeded per callout. A copy's working values live in the session across callouts (V5): a live copy's state is Python's, carried from one callout to the next.
- At a cut it also includes the animations' values in that state: an animation's finish, a body edit, an animation's begin.

**3. An animation and an external clip on one property.** Head 1's rules apply to an external clip as to a traced step clip: the path rule (`classify`: through a live play, held by a frozen one, dropped with a clone, split around a suspension) and `check_writers`' one writer per property per frame. The stage sees their results only as clips. It sees the pieces of a split, an external clip absent where a frozen play holds the property, and copy keys. As a backstop it sees `PROPERTY_CONFLICT` on two absolute writers of one property on a shared frame.
- **The live rule holds for an external clip as it does for a traced one** (V5's reading of head 1 and M1's page). Under live copies the animation's own change of the property is dropped, and the updater's write steps on from its own previous value, so no call there needs the animation's value at k.
- The one class that would need it keeps its refusal: an incremental write by an updater beside an animation of the same property, on an object the animation does not suspend. Head 2's page binds that refusal for a traced updater (its C3c, item 3), and the external form refuses that write by name in the same way.
- *The lift, not built:* a read state that leaves out the reader's own clip. The capture walk already leaves clips out by activation, so this would be about 60 lines. It would build that case for traced and external updaters alike.

**4. Coverage: the heartbeat key.** In a scene with an external updater, the compile adds one key of E: a compile-owned clip spanning every frame on which any external updater is attached, writing a call counter. The stage issues a callout on every frame of that span, whether or not another key of E is due. A scene without an external updater gains nothing. The cost is one sample per frame of the span. It needs no new schema and no session field, and a replay is identical.

**5. The agreement check, per key.** Each request carries the due set: the keys whose clips are due at that piece, with j, from the package's resolved clip bounds. The builder compares it with what its schedule gives for each key: the script's lists and the solve, through V3's seam. The heartbeat covers frames that have no other key. A mismatch is a named failure in the reply and fails the build whole.

**6. Refusals the stage's form needs, each by name, each failing the build whole:**
- *A clip ending at the cut that reads a key a left-side call changes.* Its end is read held at k, which gives the ending piece's last sample. The release's finish (interpolate(1)) reads the value of frame k − 1's calls. The builder knows, at the session, which keys its left-side calls change.
- *A key written at a single instant only* (an updater attached and removed within one cut): there is no valid clip. It is refused, not folded into the heartbeat.
- *A read whose reach mixes states* (1).
- *Runtime inputs:* a runtime input that reaches a step clip is already refused as a baked sink (`StepClip.step` is `baked_sink`). The external kind refuses the same reads, so it erases no live binding.

**7. The call at j = 0** (needed by 1(b)). Due becomes f0 <= k for a piece the compile marks. At f0 the call receives j = 0, dt 0, and the key's seed. Its output is sample 0. Unmarked clips keep today's sample 0, so a package without marks bakes today's samples.

**What the stage drops** from the earlier forms: the run table, seal points, `more_steps`, per-run snapshots, the read-rule change, and the trackers, lag keys and exports that the keyed form had.

**A known difference, kept as today's behaviour:** one Read whose reach mixes a traced untimed value and a step clip of later order is taken wholly at k − 1. In the all-external form no traced updater exists beside E, so this arises only for an external call's read through a stepped parent. That is the mixed-state refusal in 1.

**Size (estimate):**
- the external kind with pieces, states, seeds, coverage and the callout interface: about 300 lines;
- the call at j = 0: about 60;
- the read query: about 200;
Tests are about 500 lines.

## 5. The session in the daemon and the client, by file

The leaves are the amendment's section (g), "*Ownership*". `cpp/daemon/jobs/` is edited on the platform session's leave; `cpp/daemon/core`, the ipc wire, `cpp/daemon/cli` and `python/palladion/client` on the coordinator's leave to the session lane. Each edit is named in its slot request; the daemon and client parts get a read at high.

| File (on trunk today) | What changes | Owner, leave |
|---|---|---|
| `cpp/daemon/core/include/palladion/daemon/core/jobs.h`, `src/jobs.cpp` | a registration property: the job may call its client; the job receives a call handle | session lane, coordinator's leave |
| `cpp/daemon/core/src/job_queue.h`, `job_queue.cpp` | the park: a job that makes its first call gives up the worker role; the header's `FD14` paragraph restated | session lane, coordinator's leave |
| `cpp/daemon/core/src/server.cpp` | numbered calls and turns on the job's connection; the query turn; late, repeated and repeated-query refusals; the session ended on a closed connection; the cumulative per-call timeout, stopped while a query is served | session lane, coordinator's leave |
| `cpp/daemon/ipc/schema/daemon.fbs`, `src/wire.cpp`, `include/.../wire.h` | the call and turn frames (number, query index, payload) | session lane, coordinator's leave |
| `cpp/daemon/jobs/src/jobs.cpp`, `src/build.cpp`, `schema/jobs.fbs` | the session build under its own name, `Replay::No`; the callout adapter; the request and reply tables (section 3); the named outcome "a rebuild was asked", distinct from a dead builder; queries served per call; counters per job | session lane, platform session's leave |
| `python/palladion/client/client.py`, `protocol.py` | the deadline only while the daemon holds the turn, replacing `_answer_begun`'s "any byte after Started is the Result"; calls dispatched to the runner's handler; answers and queries sent | session lane, coordinator's leave |
| `cpp/daemon/cli/` | the same deadline rule if it ever submits a session job; today it submits no `build`, so likely only the rule's text and a test | session lane, coordinator's leave |
| `cpp/ir/include/palladion/ir/build.h`, `cpp/ir/src/build.cpp`, `cpp/ir/tools/pld_ir.cpp` | the callout carried to `bake_stage`; `pld-ir build` given the recorded writes and reads | no live owner: asked of main by C3 at landing |
| `cpp/eval/` (`step_bake.*`, `validate.cpp`, `captures.cpp`, the read-cycle edges) and tests | the external kind at E with callouts by piece, the read states, seeds, the heartbeat key, the per-key agreement, the call at j = 0, the read query, `STEP_REPLY_INVALID`, the no-callout refusal (sized in section 4) | `V1` (C3's directory) |
| `cpp/ir/schema/package.fbs` | `StepClip.reads`, the step optional (no other construct: the heartbeat key is an ordinary clip) | main, through C3 |
| `cpp/ir/diagnostics/c3.toml` | the stage's new codes | C3 |
| `python/palladion/animation/` | the builder's handler and its queries; the all-external rule; external clip emission at E by piece; the heartbeat key; each read's state; the shared working values; the scene-wide executed order; `Do`; the moves of a rebuild answer | `V5` |
| `python/palladion/runner/__init__.py` | the restart before the session, the rebuild rounds, their counts in the report; the hash seed in each builder process | `V5`, on main's leave, asked by C3 at landing |

*Limit, stated in Y's pull request (`Y8`'s conditions):* until `N4`'s budgets exist, the stage's thread count is the request's, and nothing caps the number of sessions.

## 6. Restarts and rounds

- **`[binding]` A rebuild answer carries its moves as data, from a closed list:**
  - *new writer:* a write first met in a session that no clip carries (section 1, item 5);
  - *bake all:* the scene runs every updater the schedule calls as external (section 1, item 1). It is what the restart tells the fresh process when a trace probe failed at the compile, and what a `Do` that changes a traced updater's captured state, in a scene that had no bake, asks for.

  A new kind of move is added only by amending this page; pool overflow (y-measurements.md, section A) joins it when pools exist. *Why:* the next run applies moves it can name; a list open to anything would let a round carry Python state. A read is not a move (section 1, item 6).
- **`[binding]` A named updater or key that the fresh run cannot find fails by name,** naming it and its site. *Why:* moves across processes need a stable plan.
- **The absorption** (M1's page, section 4, as this milestone's patch restates it): in a bake scene its causes all fall away, leaving one rule, section 1's item 1. The `Do` refusals and refusal 4 stay.
- **A round:** the builder answers *rebuild*; the job ends with the named outcome "a rebuild was asked", and nothing is committed; the runner starts a fresh builder process and a new session with the moves carried in. Moves only add, so rounds end. Every process starts from the pristine script, under the fixed hash seed in its environment, with the generators seeded before the script's first line (M1's page, section 7a).
- **The restart before the session (finding 4's means; built first, the plain form, fails closed):** a scene in which any trace probe fails is built by a fresh process that is told *bake all* (the closed list's move, section 6) and never probes them: every updater the schedule calls runs as external. A named updater the fresh run cannot find fails by name. It is not a second mechanism, and it is a second Python pass before any session, not a round. It does not reopen Y against X: X pays the same second Python pass plus a second build on every bake scene (main, through C3).
  - *Share, expected:* every bake scene. A bake is found by its probe failing, and by then the probe has run part of it. The exceptions are scenes whose every baked updater is refused before any author code runs. In head 1 (`python/palladion/animation/updaters.py` at 64843fa3b), these fire before the call: in `_run`, the interpreter check and the view of the handle (`arg_family.view(handle)`, through `Family._make` and `_Capture.check`), and `_bound`'s capture of the function, its cells, globals and bound `self` (through `_Capture.check`). Both run before the first updater's call only; for a handle's second updater, the first has already run. These fire during or after the call: a view made lazily as the step reaches an attribute (`Family.viewed`, through `_Capture.check`); a draw refused by `_refusing_draws`; an exception the step itself raises; and, after it, `_refuse_reached`, `trace`'s state comparison, `_refuse_state` and `_refuse_followed`. An `AddUpdater` refused at construction (`Updater.__init__`) runs no trace at all.
  - *Cost:* the restart's added time per scene is the Python pass: interpreter start, imports, construction and compile, without the build. It is measured on M1 stage 1's first translated bake scenes, beside the rounds (section 8, test 14). *Run, as a proxy* (V10's proxy timing: trunk's five supported examples on palladion-cpu, none with a bake, median of 3 per part; `docs/doperpowers/ledgers/2026-12-12-p1-c3-v10-builder-pass-timing/timing.out`, 8f297858c), in ms over the scenes:

    | Part | Median | p90 | Max |
    |---|---|---|---|
    | Interpreter start and imports | 182 | 195 | 203 |
    | Construction | 40 | 64 | 78 |
    | The compile | 44 | 47 | 47 |
    | The whole pass | 263 | 281 | 285 |
    | Building the wire through the warm daemon | 2.3 | 5.5 | 7.5 |

    *What the proxy cannot show:* the owner's scenes are larger, so construction and the compile grow with them, while the imports are fixed; a zygote (below) would save the 182.
  - **The lifts, listed and not built in this milestone.** Until the numbers are in, the lift chosen reads "none, the restart as built".

    | Lift | Saves | Risks | Needs |
    |---|---|---|---|
    | Child-process probe | the whole second pass | the daemon connection or the typeset tool reachable from the child; `fork` on macOS | the restart as its fallback when the child fails or hangs |
    | Zygote taken before any author code (main's) | interpreter start and imports, not construction | state held by a preloaded import (numpy's thread pool on macOS, if numpy is preloaded) | a list of imports safe to hold; a clean child forked for the second pass |
    | Capture-isolation showing | the whole second pass | fails open: a touch outside what the capture rebinds ships a wrong frame | a list of what is safe (head 1's rebinds, iterator refusal and named limits are where it starts) |
- **`[binding]` Restarts before the session and rounds after one are counted per scene, separately, in the runner's report;** the gate record of every registered bake scene takes them from the report. The daemon reports only the named outcome. *Why:* condition 3 is measured on the corpus as translated (the amendment's section (g), main's reading); the runner is what counts, and a field in the build's reply would have the daemon repeat a number the builder told it.

## 7. What replaces M1's X-shaped parts

M1's page, section 1a, lists stage 2's X parts; the amendment's section (e) lists what Y replaces.

| X's part | Under Y |
|---|---|
| The first run's loop over the scene without its bakes; the spans from that build | none: one build, and the stage drives; the builder's schedule reads the solve through `V3`'s seam, and the per-key agreement check (section 2) compares it with the stage's due set |
| The request, its key and `BAKE_REQUEST_DRIFT` | none for the samples; a round carries its moves as data |
| The pristine-restart driver | the restart before the session and the rounds (section 6) |
| The runner's two runs | the runner's restart and rounds |
| Playback as a `sampled(table, frame)` step over a table constant | not built. Stage 1's loop records its writes in the format the replay reads; its tests check those writes in Python until the external kind exists, then through `pld-ir build` given the recorded writes. M1's page, section 1a, is amended in the same patch; acceptance 18 becomes the call at j = 0 |
| Export emission as a table | an external clip writing the tracker, its value a working value |
| `Do`'s move, "the run starts again" | in a bake scene, a `Do`'s write is a working value in Python (section 1, item 4); in a scene with no bake, *bake all* |
| `V1`'s read job, the `spans` reply, refusals 2, 3 and 5, the re-read (`BAKE_READ_CHANGED`, `BAKE_READS_ITS_OUTPUT`, `BAKE_MOVES_SOLVE`, `BAKE_SPLIT_BY_CLIP`) | not built |

The exception in `AD3`'s guard and root `I1` (a time-varying read inside a bake's step returns the frame's value) takes effect with this milestone (the amendment's section (g), first table).

## 8. Acceptance, by named test

Each test is checked on `palladion-cpu` unless it says otherwise. Tests 5 to 12 run through the real session.

1. **`Session.ConcurrentWhileBothWithhold`:** two sessions hold their calls open, unanswered, while a traced-only build on the worker completes; then each finishes and equals its serial run. `StepStage.ConcurrentEqualsSerial` holds at the stage.
2. **`Session.ClosedMidCall`:** one builder's connection closes mid-call; its session ends and its build is freed before its timeout, while the other session continues and finishes.
3. **`Session.DaemonLostAfterAnswer`:** the daemon is lost after a builder's answer; recovery is only from a fresh script and session, the answering process submits nothing again, and nothing is partly published.
4. **`Session.OldTurnCannotAdvance`:** an old answer delivered while the next call is outstanding, a wrong-numbered turn, a turn after the timeout and a second query for one (node, property) within a call are each refused by name and advance nothing.
5. **`Session.TimeoutCountsOnlyTheBuilder`:** a call whose queries the daemon serves slowly does not time out; a builder that outlasts a short per-build timeout fails that job only; `Client.DeadlinePerTurn`: a step longer than the client's deadline builds, and the deadline still fires while the daemon holds the turn.
6. **`Session.InjectedSourceThroughTheSession`:** M1's acceptance 4 with the stage as the read source: every read of a stage value returns the stage's value in its named state, not the author object's; the in-call exception is tested too. **`Session.Conformance`:** one table of cases drives the in-process form and the wire.
7. **The executed order, against the pinned release, in bake scenes:** the follower case (`docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-m1-runs/follower_boundary.out`), every updater external; the golden's family case; the first frame after a body (`first_call_after_body.out`, M1's acceptance 18), at f0 = 0 and mid-scene; live copies diverging across callouts (`live_copy_blend.out`).
8. **Coverage:** an external updater whose first write comes late and has no known output at entry is called from its first scheduled frame through the heartbeat, its write ends the round with a *new writer* move, and the fresh run builds it; the end-of-run check fails a build that skipped a call.
9. **Reads and their states:** each of the four states served with the release's value (a left-side read at a cut, a capture at the next start, the shown frame, and a copy's call before its item interpolates); a read whose reach mixes states refused by name; a late, branch-only read of a mixed box with an animated ancestor served with no round; a read that transitively follows a runtime input refused by name with nothing published; the piston and moving-wall goldens (the amendment, M2) restored and passing.
10. **`Bake.PristineEntry`:** a build where a probe failed partway and *bake all* was told equals the same scene baked from the outset, on call counts, helper state and the final package; the amendment's double build (two fresh processes, equal bytes) runs through the real session.
11. **The rounding property:** an updater that traces, forced external, gives samples bit-equal to its traced clip where its step uses only correctly rounded operations; a scene where adding a bake moves another updater's samples by rounding (a step through a math function the stage and Python compute differently) is stated as the named property, with the difference reported.
12. **`PldIr.RefusesExternalWithoutRecordedWrites`:** the refusal; given the recorded writes and reads, the bytes equal the session's.
13. **Nothing added without an external updater:** every supported scene with no external updater has the same baked samples and render keys within the new schema version (`test_supported_bytes` regenerated once at the version step, its outcomes otherwise unchanged) and no heartbeat key; `StepBake.CostIsFramesTimesThePlan` stays green; the `step_clip` workload is run before and after as a timed row, asked of main through C3 (no pass number).
14. **The measurements** (y-measurements.md, sections A and B), median of 3 per scene on `palladion-cpu`, load stated, each figure labelled run or model and each time figure with the frame rate it was taken at (the owner's renders' rate for every build-time figure; calls scale with the rate), on M1 stage 1's first translated bake scenes and then the registered ones. A large figure goes to main before code.
    - **the restart:** its share of scenes, and its added time per scene as the Python pass; the restart's added time per scene, its share and the lift chosen (section 6; "none, the restart as built" until then);
    - **rounds:** per scene, from the runner's report, each by its move (*new writer*, *bake all*);
    - **the absorbed set, as main bound it:** the scenes that absorb, the updaters absorbed in each (traceable updaters made external), and their build and frame time;
    - **build time, absorbed against traced** (root `I2` (6b): one of the measurements that can bring X back), measured at the frame rate the owner's renders use, that rate stated beside each figure: the per-call cost of an external updater call; per bake scene the added build time; the build with every updater external against the build with the traceable ones traced, and Y's build time against X's modelled time (`B'`). No threshold is set ahead: the figures go to main with the share of scenes where Y is slower;
    - **the refused:** the scenes refused by section 2's refusals and the mixed-state reads counted apart.
15. **The form's own checks:** two callouts at a cut, the ending one's sample read by a capture at the next start and the starting one's shown; a per-key agreement mismatch, including a frame with only the heartbeat, fails by name with nothing published; a copy's working values persist across callouts while a property with a clip is reseeded; each of section 2's refusals by name, including `BAKE_EDITS_UPDATERS` on each of the five verbs inside a step in a bake scene.

## 9. Considered and withdrawn

Both designs and their reads are kept at `docs/doperpowers/ledgers/2026-12-12-p1-c3-external-order-withdrawn/` (`step-runs-v1.md`, `step-runs-v2.md`, `read-1.md`, `read-2.md`, `read-3.md`, and `y-session-v3-keys.md`, the frozen copy of this page that the third read cites), landing with this page.

- **Runs inside the stage.** The stage ran the release's order as several evaluations a frame. Withdrawn because the package holds one value per frame per key: an order inside the stage must persist its versions, be lowered, or refuse, and `AD18`'s section 3.5 had already chosen lowering (B5: no schema construct, single assignment at build). Reads 1 and 2.
- **Keys across one external order.** Traced updaters stayed traced beside E; a version that crossed E at an inner position got a compile-owned key (trackers, lag keys, exports), a placement rule put each traced clip above or below E, and a strongly connected component through E was absorbed. Read 3 found it unsound as written. The all-external form keeps one order and drops every key and placement: the release's order among updaters is executed in Python, so nothing inside a frame crosses E. The lift that would return part of it, ordered external groups each with its own callout, is weighed again only with `AD18`'s later updater stage (section 2, "Conditions and lifts").

**Open:** none.

## 10. Split, by file

- **`V1`: the stage, in `cpp/eval`** (section 4): the external kind at E with callouts by piece, the read states, seeds, the heartbeat key, the per-key agreement, the call at j = 0, the read query, the recorded-writes replay; the `cpp/ir` plumbing on main's leave. Starts when this page lands.
- **A new session lane (C3 dispatches it when the page stands): the daemon and the client,** section 5's rows for core, ipc, jobs, cli and client. It works against a fake builder that answers numbered calls and queries; tests 1 to 5 need no stage.
- **`V5`: the Python and the contract.** `V5` owns the request and reply tables (section 3), the all-external rule, the scene-wide executed order and the value events, each read's state, the working values, the builder's handler, the emission, the moves and the runner. It starts after M1's stage 1 items 1 to 3 (y-measurements.md, section C). Tests 6 to 12 and 15 join the three parts; the measurements come last.
