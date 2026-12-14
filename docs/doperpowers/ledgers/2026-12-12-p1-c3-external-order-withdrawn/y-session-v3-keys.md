# C3: the Python stepped bake's session under Y — the step stage calls the builder

Plan page for the second milestone of `AD13`'s Python stepped bake (child of `docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md`, `AD13`). In this page, "the amendment" is `docs/doperpowers/plans/2026-12-12-p1-c3-python-bake-amendment.md`; "M1's page" is `docs/doperpowers/plans/2026-12-12-p1-c3-v5-m1-stepped-bake.md`; "head 2's page" is `docs/doperpowers/plans/2026-12-12-p1-c3-v5-emitter-head2.md`; "`AD18`" is `docs/doperpowers/plans/2026-12-12-p1-c3-play-lifecycle.md`; and "`Y8`" is the interface ledger's row (`docs/doperpowers/plans/phase1-interface-ledger.md`) as amended at e292bb84c, after `C12`'s ruling on the query turn (6e76f73b3, `docs/doperpowers/specs/2026-12-11-below-package-design.md`). Section (g) of the amendment chose Y; the owner approved root `I5` for Y, and root `I2`'s step (6b) states Y's form (both at ec8c8eba0). M1's page, section 1a, makes this milestone M1's stage 2. Where this page and the amendment, root (6b), `I5`, `Y8` or `AD18` differ, those documents decide.

**Status.** Version 3, 2026-12-12. It follows the first architectural read (a66eeb3f7628b64bc; all six findings taken) and C3's final form after the runs design was withdrawn (section 9). It goes to one more architectural read, of section 2 (the keys the compile owns, and the component rule), which C3 dispatches before M1 stage 2's code; it lands after that read. Section 4 is `V1`'s, taken in as written. Nothing is built.

**What it is for.** About a sixth of the core's 557 bake scenes build with M1's stage 1 alone (M1's page, "What M1 is for"). Under X the rest would be refused: 87 to 152 of the 557 by the decisive count, against a line of about 28 (the amendment's section (g), "The count's outcome"). Under Y the engine's step stage calls the builder once a frame for every due external call, serves the reads of what the package varies from its own state, and records the writes, so the third-kind reads, the split and a moved span need no refusal.

## 1. What must be true first (binding)

Each item states its reason. Every other part of the page is advisory.

1. **Every read whose value in the package is not `Constant` comes from the stage, never from the builder's own Python objects.** It is decided per read, by the compile's own binding time over everything in the read's reach: the property's clips and expressions, an ancestor's transform for a world-frame read (a box with an animated ancestor is the stage's though no clip writes the box), and whatever it follows. Only a `Constant` read may come from the builder's own objects, which hold the same value. A read whose reach holds a runtime input is refused by name (test 9). A read of what the reading call has itself written, inside that call, is the one exception. *Why:* otherwise a step reads a value the package does not hold, a silent wrong frame (`V1`'s condition for Y; the amendment's section (g), "`V1`'s answers").
2. **The package holds no order inside a frame** (`AD18`, section 3.5 and B5): one value per key per frame, single assignment at build. Traced updaters are composed at compile, as head 2's page has it. Every external clip sits in one order, E, and the builder runs the release's order among the external calls of a frame from its schedule. Values that cross E at an inner position are keyed by the compile (section 2). *Why:* `AD18` already chose lowering over sequencing in the package; an order inside the stage would have to persist its versions, be lowered, or refuse (section 9).
3. **One callout per frame wherever an external call is due, zero-output calls included, and every body event.** A write the package has no clip for ends the round with a rebuild answer (section 6, *new writer*). An end-of-run check finds every scheduled external call made. *Why:* the stage plans only what the wire declares, so a call that only changes state, and enables a later write, would otherwise never run and nothing would disagree (finding 1 of the read).
4. **A read first met in a session costs no round when the stage at E already serves its version at the reading call's position** (section 2, g): T below E for final, T above E for prev, or an existing key. Otherwise the call ends the round with a *tracker-declare* or *lag-declare* move, which is counted. *Why:* the owner ruled Y on a rounds figure (7 of 557, y-measurements.md section A) that counts no read rounds; a version the stage does not serve has no key until the compile declares one, and a wrong version would be a silent wrong frame.
5. **No Python state of a session is read by any later IR build** (root `I2` (6b); the amendment's section (h)). A build whose steps discover a new writer or a new key is redone by a fresh builder process. *Why:* (6b) states it.
6. **The first scheduled call of a baked updater starts from the state of a process that never ran it.** The plain restart (section 6) is built first, and stage 2's code does not wait on a lift. *Why:* a trace probe that fails partway has already run author code in that process, and a wrong extra call that repeats every time passes serial parity and fixed seeding (M1's page, section 4, "pristine state"; finding 4).
7. **The session's rules are `Y8`'s,** in force from the landing that adds the session; section 3 restates them as this page builds them. *Why:* that text is the contract with `C12`.
8. **Each job that runs the step stage owns its `SceneEvaluator`, created from its own package.** No `SceneEvaluator`, package, `ClipGraph`, step-sample store or read table is shared between jobs, and a parked session keeps its own across the park. Anything a reply or a test reports as its own count is counted per job. *Why:* this is what makes concurrent stages, and a parked session beside the serial worker, safe.
9. **A scene with no external step gets nothing added by the session:** the same baked samples and render keys within the new schema version, and a frame without an external call costs no more than a constant lookup. Bytes are not promised across the version step. *Why:* nearly every scene is traced-only, and rendering speed comes first.
10. **`pld-ir build` refuses a wire with external steps unless it is given the recorded writes and reads** (root (6b)). With them it builds the bytes the session built. *Why:* the daemon-free path; an external step with no answer has no samples.
11. **The builder's schedule and the stage's due set agree on every frame, or the build fails by name** (section 2, f). *Why:* a difference means the answer belongs to other calls, a wrong frame no later check sees. Under X this was the solved schedule in the request's key (M1's page, section 4).
12. **No sample is committed before every check that can fire late has run** (the amendment's section (g), condition 4). A refusal met at a query or at the agreement check fails the build whole. *Why:* a check met on the first read can fire after author code has run.
13. **One schedule.** The builder's calls come from `python/palladion/animation/schedule.py`, and nothing else computes a frame, a call, a side of the body or an order (M1's page, section 3). The schedule exposes the scene-wide executed order at updater granularity (every call the pinned release makes at a frame, in its order, as updater, object, phase, side of the body and `dt`); that is `V5`'s later cut, after head 2's `C0b`. Its test is `tests/parity/goldens/updater_calls.json`, 44 cases (V10, 378004ede); the per-updater recursion order is pinned by its family case (on the play's frames, per copy: P plain, P dt, then C as a member; at the finish, on the originals at `dt` 0: C, then P plain, P dt, C again, since `resume_updating` resumes and calls the child first; after it: P plain, P dt, C). *Why:* the amendment's section (a), "with one copy it cannot drift".
14. **The bake's unit is the handle's call** (M1's page, section 4, unchanged): when any updater of a handle in force over a segment does not trace, all of that handle's updaters there are baked, as one call at the handle's place.

## 2. E, versions, the keys the compile owns, and the component rule (binding)

*This section is the subject of the next architectural read. Names are advisory; what each key is, who writes and reads it, which version a read takes and what a frame where a key is not due does are binding.*

**E.** One order in the package holds every external clip. Its place among the traced clips is static: one place for the whole scene. On a frame where any external call is due, the stage makes one callout at E; the builder runs, in the release's order from its schedule, every external call due at that frame (each at its `dt` and side of the body), and replies with the value of every clip of E due at that frame.

**What the stage serves at E** (section 4, "No order inside a frame in the package": "a lower order is taken at k, and an equal or higher order at k − 1"). The callout reads a traced clip below E at its frame-k value and a traced clip above E at its frame k − 1 value. A traced clip above E that reads E gets E's frame-k value; one below E gets E's frame k − 1 value. *Why:* this is the stage's one rule, unchanged; everything below is how the compile uses it.

**a. A version at a position.** For a read r of property p across E, made by the call c at frame k, let W be p's writer: the traced clip when it is traced, E when it is external. r's version is the value after W's last call before c in frame k's executed order (the schedule's), one of three:
- *prev:* W has no call before c in frame k, so the value is frame k − 1's;
- *final:* every one of W's frame-k calls precedes c, so the value is frame k's;
- *inner i:* i of W's frame-k calls precede c, but not all.

One read can need different versions on different frames: final on an ordinary frame, inner at a boundary, prev on a frame where W is not called before c.

**b. The form for each (read, frame).**

| Read | final | prev | inner i |
|---|---|---|---|
| E reads traced T | T below E, read directly | T above E, read directly; or a *lag key* below E whose value at k is T's sample k − 1 | a *tracker* below E: T's first i calls composed on T's previous sample |
| traced T reads E's property | T above E, read directly | T below E, read directly; or a lag key below E that reads E's clip (below E, frame k − 1) | an *export* in E, with T above E |

Where a read's form differs across frames, the external clip declares every form it will need among its reads, and the builder takes the right one for each call from its schedule. A traced reader's form is fixed at compile, in its expression.

**c. The placement rule.** *NeedBelow(T):* E reads T's final at some frame. *NeedAbove(T):* T reads E's final or an inner version of E at some frame. A prev read never constrains the side, because a lag key serves it on either side. If both hold, T is in E's component and is absorbed (the component rule below states the same constraint as a graph). If neither holds, T is placed by the schedule's order of its calls relative to E's on the frames where both are due: below E if T is called first, above otherwise, so a later query is served without a round. The compile computes the placement from the trace's reads, the known write set and the schedule. *Why:* E's place is static and the stage's rule is per order, so a traced clip's side decides, on every frame, which of its versions E can read and which of E's it can read.

**d. The keys the compile owns.** Each is an ordinary clip on a hidden node, with spans; no schema construct is added (main's condition: nothing beyond the two queued changes, `StepClip.reads` and the optional step).
- **Tracker** (inner i of a traced T, read by E). *Writes it:* a step clip at an order below E, its step T's first i calls composed over T's previous sample (section 4: T's own clip placed at or above the tracker, so read at k − 1). *Reads it:* E's callout at frame k, as an ordinary read; a query names the tracker's node, so the wire's query is unchanged. *Spans:* exactly the frames where that version is read.
- **Lag key** (prev of T or of E, read across E). *Writes it:* a clip below E whose value at k is its source's sample k − 1 (an expression over T's previous sample, or a read of E's clip, which below E is frame k − 1). *Reads it:* E's callout, or the traced reader, at frame k. *Spans:* the frames where the prev version is read.
- **Export** (inner i of E, read by a traced T above E). *Writes it:* the callout at frame k, as one more clip of E, its value read back from the builder's views after the i-th external call (and on the side of the body where that matters). *Reads it:* T, at frame k (lower order, so k). *Spans:* the frames where that position occurs.
- *A frame where a key is not due:* it is not written (an export value in a reply there is an extra clip, `STEP_REPLY_INVALID`) and it must not be read. A track holds its last sample after its clip ends, so the stage cannot refuse such a read; the compile refuses, by name and failing the build whole, any read of a key outside its spans, declared or traced (section 4, "Spans, not holding"). *Why this answer:* holding the last value would hand a later frame a stale version the release never shows there, silently.

**e. Where the pattern lives.** Which external calls a frame makes, their order, each export's position and the per-frame choice of form are the builder's own knowledge: they come from its schedule and are recomputed in every fresh process. The package carries only clips and their spans; the stage needs the pattern for nothing. No schema ask is open.

**f. The agreement check.** On each callout, the builder derives from its schedule the frame's external calls and the keys due at that frame: E's clips, exports included, each with its call count, and the trackers and lag keys it will read. It compares that with the due set the request carries, which the engine computed from its solved clip bounds. The two halves come from two computations: the builder's schedule, run in the session's process over the script's lists and the solve through `V3`'s seam; and the stage's due test over the package's clip bounds, which the build resolved. A mismatch is `BAKE_CALLS_DIFFER` (name advisory), reporting the frame, the key or call that differs and both sides' values; the builder answers with it as a refusal in its payload, and the build fails whole with nothing published (item 12).

**g. First met.** A read first met in a session costs no round only when the stage at E already serves its version at the reading call's position: T below E for final, T above E for prev, or an existing key for that version and frame. The builder knows which holds at query time, because it holds the schedule and the placement it compiled. If it holds, the builder queries the node and property, or the key's node. If not, the call ends the round with a move: *tracker-declare* for an inner or final version not served, *lag-declare* for a prev version not served. A query whose target sits above E returns k − 1 at E; the builder uses it only where the version is prev, and otherwise it is the round above. A new writer found in a session (E writes a property a traced clip reads) can change that clip's side or make a cycle: the fresh run recomputes the placement and the component, with the edges found in the session (queries, new writers) added.

**h. The component rule: absorption from order.**
- *Nodes:* every clip kind (updater step clips, animation `Change` clips, captures at a clip's start, expressions, trackers, lag keys, exports), with E as one node.
- *Edges:* W → R for every read at final or inner, at any frame. A prev read is not an edge, because a lag key serves it on either side. A key's node takes the edges of what its value depends on: a tracker depends on T's first i calls and everything they read.
- *Absorbed:* the updaters in E's strongly connected component move into E (the handle unit, item 14, takes the whole handle). This is the case where NeedBelow and NeedAbove both hold: a cycle within a frame, the cross-frame conflict from E's static place, and a consumer that feeds a carrier the callout reads. A key in the component goes with the absorption of the updater it served.
- *Refused:* an animation clip, a capture or an expression in the component, by name.
- *Co-writers:* a traced updater that writes a property an external call also writes in the same frame is absorbed, a third cause beside the component and the handle unit. *Why:* one property has one writer per frame, and the external call's write is not composable at compile.
- *Why it is wider than the release's order needs:* E is one node. With a bake B1, a traced T that reads B1's write, and a bake B2 that reads T's, in that order in one frame (B1, T, B2), the release needs no absorption, but T reads E's final and E reads T's final, so T is absorbed.
- *The lift (listed, not built):* split E into ordered external groups, each with its own callout, so B1's group sits below T and B2's above. Section 8's measurement counts the scenes it would change.

**Refused by name** (each a named test, section 8):
- a version of geometry (an inner version of a path's points, which no tracker can carry);
- a single read whose reach mixes kinds and cannot be split (section 4, "A known difference"; a test pins today's behaviour);
- a bake's read of what an animation function writes: the place it writes holds a poison, and the read is refused.

## 3. The callout and the wire

- **`[binding]` The request and reply tables' meaning is the contract between the stage, the daemon and the builder; `V5` owns it.** Their fields and outcomes are below. The wire's encoding and the in-process form (stage 1's interface, the injected source) may differ; **one conformance test drives both forms from one table of cases**, so a field added to one form and not the other fails (finding 6).
- **The unit:** one callout per frame on which any external call is due, at E (section 2).
- **Request:** E, the frame index k, its time and period; the due set of E's clips (exports included), each with its call count j (0 at its first frame), its length n, its seconds since f0 and its previous sample; and each declared read's value, taken at E's position (section 4). Which version a read is, and the frame's calls, are the builder's own (section 2, e).
- **Reply outcomes, a closed set:** *writes* (for each due clip of E, exports included, by position, exactly `dims` values read back from the views, unchanged ones included; a frame with no due clip replies with an empty list); *rebuild* (section 6's moves, as data); *a query* (below). A named refusal (the agreement check's `BAKE_CALLS_DIFFER`) is a value in V5's payload tables, not a new turn. A malformed reply (a missing or extra clip, a wrong value count, an export written outside its spans) is `STEP_REPLY_INVALID` at the clip and frame, and only that; a non-finite value goes through the stage's refusal 2.
- **`[binding]` The query turn (`Y8`; `C12`'s ruling at 6e76f73b3).** Within one call, the builder's turn is the answer or a read query (node, property). The job serves the query and waits again for the same call; turns alternate strictly. A query carries the call's number and its own index, and the value echoes both. A query reads only the stage's state as of the call's step, the value a declared read would have carried, so the bytes depend neither on whether a read was declared or queried nor on the order of queries. A second query for one (node, property) within one call is refused by name, so the builder keeps what it was told (nothing changes within a call). A query the job cannot serve from its own state fails that job only and ends the session. The job reports the queries served per call.
- **`[binding]` What a query reads:** the stage's state at E on frame k, the value a declared read would have carried: a clip below E at k, a clip above E at k − 1, or a declared key. The builder queries only where that is the version it needs, and otherwise ends the round with a move (section 2, g).
- **`[binding]` The clocks (`Y8`).** Each side's clock measures only the other side. The per-call timeout (30 s by default, set per build, monotonic) is the builder's cumulative time across its turns of that call, stopped while the daemon serves a query and not restarted by one; it fails that job, not the daemon. The client's deadline runs only while the daemon holds the turn. The job is `Replay::No` under its own name, and a builder process that has sent its first turn never submits that build again.
- **`[binding]` The rest of `Y8`:** a job never waits on its client while it holds anything another job needs; a job that may call its client says so in its registration, never as a case on the name `build`, and runs on the serial worker until its first call, then gives up the worker for good; one call in flight per session, calls numbered, a late or repeated turn refused by name; a parked session, and the serving of a query, touch no device, renderer or frame state, no frame-production worker and no lock another job waits on; a closed connection ends the session at any turn and frees its build.
- *Advisory:* the ipc layer carries a call and a turn as generic frames (number, payload), the payload a FlatBuffers table beside the build job's schema (`cpp/daemon/jobs/schema/jobs.fbs`), so the daemon's core knows nothing of steps. In `cpp/eval` the callout is an interface injected into `bake_steps` and `run_step_bakes` through `ir::bake_stage`'s options; with no callout and an external clip present the build refuses by name; the recorded-writes replay uses the same interface over a recorded table.
- *Advisory, the builder's side:* a request becomes the running views (seeded from the request's values), the frame's external calls from `schedule.py` in the release's order, the exports read back at their positions, and the writes read back at the end; a read of a stage value not in the request becomes a query.

## 4. The stage (`V1`'s section)

### The step stage's part (V1)

*From a reading of the step stage on origin/main (`cpp/eval/src/step_bake.cpp`, `cpp/eval/include/palladion/eval/step_bake.h`, `cpp/eval/src/captures.cpp`). The schema changes go to main through C3.*

**No order inside a frame in the package** (AD18 §3.5). The stage keeps its rule, one sample per frame per clip: a lower order is taken at k, and an equal or higher order at k − 1. Order inside a frame lives in two places:
- at compile: traced calls composed, versions carried by compile-owned trackers;
- inside the one external callout: Python executes the release's order among the external calls.

The run table considered and withdrawn (`docs/doperpowers/ledgers/2026-12-12-p1-c3-external-order-withdrawn/`) failed at that root. The package holds one value per frame per key, so any version inside a frame that a non-step computation consumes must be persisted, lowered, or refused.

**What the stage keeps and adds**
1. **The external kind, one order E per frame.**
   - Every external updater is in one group of order E. That group is declared by its order, with zero or more clips.
   - The stage issues one callout per frame on every frame where any external call is due, whether or not a clip of E is due (coverage). A call that writes nothing is still made.
   - Request: E, the frame k, each due clip's call count j and its length, the frame period, the clip's previous sample, and the reads' values, taken in the stage's state at E's position (lower orders at k, the rest at k − 1).
   - Reply: each due clip's values, by position. A missing or extra clip (one not due at that frame), or a wrong count, is refused by name (`STEP_REPLY_INVALID`).
   - A value that is not finite goes through refusal 2, as for a traced step.
   - The stage is given the callout as an interface. With external clips present and no callout, the build refuses by name. A replay of recorded writes is the same interface.
2. **The call at j = 0.**
   - Due becomes f0 <= k for a first piece the emitter marks as called at its start.
   - At f0 the call receives j = 0, a zero step, and the previous sample s_start: the resolved predecessor's end, else the base. Its output is sample 0, and frame f0 shows the call's output.
   - Unmarked clips keep today's sample 0, so a package without marks bakes today's samples.
3. **The read query at E's position.**
   - A query reads only the job's stage state as of the call, which is the value a declared read would have carried. So the bytes depend neither on declared against queried reads nor on the order of queries.
   - The stage appends a queried read to a stage-local, append-only read table and records it with the session's writes, so a replay and the next rebuild see it.
   - The checks the declaration would have run (validity, and refusal 7's reach to a bake made after this stage) run at the query and refuse by name.
   - A repeated query for one (node, property) within one call is refused by name.
   - A query costs no round only where the stage at E already serves the version the reading call needs. Otherwise the call ends the round with a move (the page's §1 item 4, §2(g)): *tracker-declare* for an inner or final version that is not served, *lag-declare* for a previous version that is not served. The stage serves what its state at E holds and nothing else; which move applies is the builder's call, since it holds the schedule.

**What the stage drops** (from the withdrawn runs): the run table, seal points, `more_steps`, snapshots per run, and the read-rule change. The stage's ordinary-frame rule stays as it is (below).

**Versions, read across the external order, as forms the stage evaluates.**
- **A traced version read by the bake.** A compile-owned tracker: a hidden node with one StepClip at an order below E. Its step is the composed calls over the traced updater's own clip, read at k − 1 by placing that clip at an order at or above the tracker's. The callout reads the tracker by an ordinary Read. No schema is added.
- **A previous version on the wrong side of E (a lag key).** A compile-owned key below E whose value at k is the writer's sample k − 1.
  - For E's own property: a StepClip below E whose step reads E's clip. Reading a higher order gives k − 1 under today's rule.
  - For a traced step clip T: a StepClip at an order no higher than T's (equal or lower) reads it at k − 1. Equal order gives k − 1 by the rule, so a lag key at the lowest order, 0, below E, serves any T.
  - For an untimed traced value: the expression itself with time shifted back one period, evaluated where it is read, with no clip. This holds only where the expression reads no step clip; one that does is a mixed read, the known difference below.
  The stage needs no new path for any of these.
- **A bake version read by a traced consumer (an export).** An extra clip of E's group writing a compile-owned tracker. Python computes every version inside the callout and writes the one at the consumer's position. The traced consumer sits above E and reads the tracker at k under today's rule ("a lower order is taken at k"). This needs no special path, and no defect check fires.
- **Three findings on exports:**
  - *Non-step consumers are sound.* A clip's end, a capture, or an ExprClip reading an export gets the package's value at playback as well as in the stage, because the export is its own key with one sample per frame. A memo at k made from it is final.
  - *Spans, not holding.* No schema construct carries a span pattern: the compile derives each key's spans from the schedule, an export's clip simply spans those frames, and the builder knows the position. The callout writes the export on each frame where its clip is due. A reply value for an export clip that is not due at that frame is an extra clip: `STEP_REPLY_INVALID`, and the build fails whole. A read of the tracker outside its spans is the compile's to refuse, by name and failing the build whole. The stage cannot do it: by the schema a track holds its last sample after its clip ends, so the stage would serve a held, stale version. The compile knows every consumer's positions and every key's spans.
  - *Agreement.* Two independent sources are compared. One is the due set each request carries, which the stage computes from the package's resolved clip bounds (E's due clips, exports included, with each one's call count j). The other is what the builder derives from its schedule (the script's lists and the solve, through V3's seam). The comparison runs in the builder. A mismatch is a named failure in the reply (`refused` in the payload tables), and it fails the build whole.
  - *Sub-frames.* An export of a property that is not discrete is mixed between samples k − 1 and k at sub-frame times (shutter steps, motion blur), as every step clip already is. The release has no sub-frames, so nothing is there to match, and nothing here is new.

**What has no form: the strongly connected component through E** (C3's rule, which the stage confirms). Take the graph of same-frame reads among clips over all frames, with reads split by version. The updaters in E's strongly connected component are absorbed into Python, and a member that is not an updater is refused by name. The stage holds this by construction:
- A clip's order is static.
- A consumer above E cannot be read at k by anything below E, so neither by a carrier the callout reads nor by the callout itself.
- A cycle that the compile failed to absorb therefore shows up as a read at k − 1 where the release reads at k. The compile's walk must find the cycle; the stage cannot.
- So the compile's dependency walk, not the stage, is what makes the rule exact, and its test is the golden's follower cases built with an external updater.

**A known difference, kept as today's behaviour.** The stage's rule applies per Read, by reach. One Read whose value reaches both a traced untimed value (which the release reads at k) and a step clip of later order (which it reads at k − 1) is taken wholly at k − 1. An example is a World read through a stepped parent. The rule is kept:
- A test pins today's behaviour.
- The compile splits such a read into one Read per source where it can.
- It refuses by name where a carrier would need the mixed version.
- A head of its own only if a count shows scenes that hit it.

Fixing it in the stage would need a state that is traced at k with later steps at k − 1, which reopens the problem of provisional memos for ends and captures at k.

**Size (estimate).**
- The external kind with coverage and the callout interface: about 250 lines.
- The call at j = 0: about 60.
- The read query: about 200.
- Tests: about 450.

Trackers, lag keys and exports are compile-side and add nothing to the stage; the estimate covers none of them because the stage does nothing new for them.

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
| `cpp/eval/` (`step_bake.*`, `validate.cpp`, `captures.cpp`, the read-cycle edges) and tests | the external kind at E, the call at j = 0, the read query at E, the due set in the request, the agreement outcome in the payload, `STEP_REPLY_INVALID`, the no-callout refusal (sized in section 4) | `V1` (C3's directory) |
| `cpp/ir/schema/package.fbs` | `StepClip.reads`, the step optional (no other construct: trackers, lag keys and exports are ordinary clips with spans) | main, through C3 |
| `cpp/ir/diagnostics/c3.toml` | the stage's new codes | C3 |
| `python/palladion/animation/` | the builder's handler and its queries; external clip emission at E; the versions, placement, trackers, lag keys and exports; the component rule; the scene-wide executed order; `Do`; the moves of a rebuild answer | `V5` |
| `python/palladion/runner/__init__.py` | the restart before the session, the rebuild rounds, their counts in the report; the hash seed in each builder process | `V5`, on main's leave, asked by C3 at landing |

*Limit, stated in Y's pull request (`Y8`'s conditions):* until `N4`'s budgets exist, the stage's thread count is the request's, and nothing caps the number of sessions.

## 6. Restarts and rounds

- **`[binding]` A rebuild answer carries its moves as data, from a closed list:**
  - *absorb:* a traced updater, by key and site, becomes external, for one of three causes: it is in E's strongly connected component (section 2, h), it co-writes a property an external call writes in the same frame (section 2, h), or it shares a handle with a baked updater (item 14);
  - *new writer:* an updater writes a (node, property) the package has no clip for (item 3);
  - *tracker-declare:* an inner or final version not served at E gets a tracker below E (section 2, g);
  - *lag-declare:* a prev version not served at E gets a lag key below E (section 2, g);
  - *export:* a bake's non-final version a traced call reads gets an export in E, with its position (section 2);
  - *`Do` move:* a `Do` at an item changes a traced updater's captured state.

  A new kind of move is added only by amending this page; pool overflow (y-measurements.md, section A) joins it when pools exist. *Why:* the next run applies moves it can name; a list open to anything would let a round carry Python state. A read at version k is not a move (item 4). *Advisory:* the encoding.
- **`[binding]` A moved updater, tracker, lag key or export that the fresh run cannot find fails by name,** naming it and its site. *Why:* moves across processes need a stable plan, as X's key needed a stable request.
- **The closure, applied at each move (advisory):** every traced updater that the moved one's trace, or a moved stateful reader's trace, connects it to moves too, so only edges observed while running force a further round (y-measurements.md, section A). The component rule is computed again on each fresh run's graph.
- **The absorption keeps only causes with a reason** (M1's page, section 4, restated by this milestone's patch): shared Python state between updaters, a `Do` move, a new writer, the handle unit, a co-writer of a baked property and E's component. The drawn-write half goes, because the stage serves the read (tests 6 and 9). The stateful-follower half becomes an export where its position has one, and an absorption where E's component holds it.
- **A round:** the builder answers *rebuild*; the job ends with the named outcome "a rebuild was asked", and nothing is committed; the runner starts a fresh builder process and a new session with the moves carried in. Moves only add, so rounds end. Every process starts from the pristine script, under the fixed hash seed in its environment, with the generators seeded before the script's first line (M1's page, section 7a).
- **The restart before the session (finding 4's means; built first, the plain form, fails closed):** a scene in which any trace probe fails is built by a fresh process that is told its bakes as *absorb* moves from the same closed list, and never probes them; a moved updater that it cannot find fails by name, as above. It is not a second mechanism, and it is a second Python pass before any session, not a round. It does not reopen Y against X: X pays the same second Python pass plus a second build on every bake scene (main, through C3).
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
| The first run's loop over the scene without its bakes; the spans from that build | none: one build, and the stage drives; the builder's schedule reads the solve through `V3`'s seam, and the agreement check (section 2, f) checks it against the stage's due set |
| The request, its key and `BAKE_REQUEST_DRIFT` | none for the samples; a round carries its moves as data |
| The pristine-restart driver | the restart before the session and the rounds (section 6) |
| The runner's two runs | the runner's restart and rounds |
| Playback as a `sampled(table, frame)` step over a table constant | not built. Stage 1's loop records its writes in the format the replay reads; its tests check those writes in Python until the external kind exists, then through `pld-ir build` given the recorded writes. M1's page, section 1a, is amended in the same patch; acceptance 18 becomes the call at j = 0 |
| Export emission as a table | an external clip writing the tracker |
| `Do`'s move, "the run starts again" | a `Do` move in a rebuild answer |
| `V1`'s read job, the `spans` reply, refusals 2, 3 and 5, the re-read (`BAKE_READ_CHANGED`, `BAKE_READS_ITS_OUTPUT`, `BAKE_MOVES_SOLVE`, `BAKE_SPLIT_BY_CLIP`) | not built |

The exception in `AD3`'s guard and root `I1` (a time-varying read inside a bake's step returns the frame's value) takes effect with this milestone (the amendment's section (g), first table).

## 8. Acceptance, by named test

Each test is checked on `palladion-cpu` unless it says otherwise. Tests 5 to 12 run through the real session.

1. **`Session.ConcurrentWhileBothWithhold`:** two sessions hold their calls open, unanswered, while a traced-only build on the worker completes; then each finishes and equals its serial run. `StepStage.ConcurrentEqualsSerial` holds at the stage.
2. **`Session.ClosedMidCall`:** one builder's connection closes mid-call; its session ends and its build is freed before its timeout, while the other session continues and finishes.
3. **`Session.DaemonLostAfterAnswer`:** the daemon is lost after a builder's answer; recovery is only from a fresh script and session, the answering process submits nothing again, and nothing is partly published.
4. **`Session.OldTurnCannotAdvance`:** an old answer delivered while the next call is outstanding, a wrong-numbered turn, a turn after the timeout and a second query for one (node, property) within a call are each refused by name and advance nothing.
5. **`Session.TimeoutCountsOnlyTheBuilder`:** a call whose queries the daemon serves slowly does not time out; a builder that outlasts a short per-build timeout fails that job only; `Client.DeadlinePerTurn`: a step longer than the client's deadline builds, and the deadline still fires while the daemon holds the turn.
6. **`Session.InjectedSourceThroughTheSession`:** M1's acceptance 4 with the stage as the read source: every read of a stage value returns the stage's value, not the author object's; the in-call exception is tested too. **`Session.Conformance`:** one table of cases drives the in-process form and the wire.
7. **The executed order, against the pinned release:** the follower case (`docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-m1-runs/follower_boundary.out`), through an export where its position has one and through absorption where E's component holds it; a handle holding a traced and an untraceable updater (the handle unit bakes both); the first frame after a body (`first_call_after_body.out`, M1's acceptance 18), at f0 = 0 and mid-scene.
8. **Coverage:** an external updater whose first write comes late and has no known output at entry is called from its first scheduled frame, its write ends the round with a *new writer* move, and the fresh run builds it; the end-of-run check fails a build that skipped a call.
9. **Reads first met:** a late, branch-only read of a mixed box with an animated ancestor is served with no round; a read that transitively follows a runtime input is refused by name and nothing is published; the piston and moving-wall goldens (the amendment, M2) are restored and pass.
10. **`Bake.PristineEntry`:** a build where a probe failed partway and forced the move equals the same updater baked from the outset, on call counts, helper state and the final package; the amendment's double build (two fresh processes, equal bytes) runs through the real session.
11. **`Session.TracedEqualsExternal`:** an updater that traces, forced external, gives samples bit-equal to its traced clip, including two external updaters in one frame where one reads the other's write, in the release's order.
12. **`PldIr.RefusesExternalWithoutRecordedWrites`:** the refusal; given the recorded writes and reads, the bytes equal the session's.
13. **Nothing added without an external step:** every supported scene with no external step has the same baked samples and render keys within the new schema version (`test_supported_bytes` regenerated once at the version step, its outcomes otherwise unchanged), `StepBake.CostIsFramesTimesThePlan` stays green, and the `step_clip` workload is run before and after as a timed row, asked of main through C3 (no pass number).
14. **The measurements** (y-measurements.md, sections A and B), median of 3 per scene on `palladion-cpu`, load stated, each figure labelled run or model, on M1 stage 1's first translated bake scenes and then the registered ones. A large figure goes to main before code.
    - **rounds:** per scene, from the runner's report, each by its move. The rounds the two "first met" cases cost (a *new writer*, and a version not served at E: *tracker-declare*, *lag-declare* or *export*) are reported apart. More than about 5% of bake scenes needing a round goes to C3 with the ahead-of-time move priced.
    - **the restart:** its share of scenes, and its added time per scene as the Python pass. The section records the restart's added time per scene, its share and the lift chosen (section 6; "none, the restart as built" until then).
    - **the absorbed set, as main bound it:** the scenes that absorb, the updaters absorbed in each, and their build and frame time; split by cause: E's component, with a sub-count of the scenes where the component holds two or more bakes with no path between them inside E (what the lift would change); co-writers of a baked property; and the handle unit (an upper bound of 64 of 557 by shape match, `V10`'s count 1).
    - **the refused:** the scenes refused under section 2's component rule and its three named refusals.
    - **build time:** per scene, Y's build time (callouts, queries, restarts, rounds) against X's modelled time (a second build in a fresh process, `B'`), on the scenes X would build. No threshold is set ahead: the figures go to main with the share of scenes where Y is slower.
15. **The keys and the component (section 2):** a declared tracker read on a frame outside its spans is refused by name by the compile, a query of one there by the builder, and an export written outside its spans is `STEP_REPLY_INVALID`; `BAKE_CALLS_DIFFER` fires when the request's due set differs from the builder's schedule, and nothing is published; the component rule absorbs a cycle within one frame, a cross-frame conflict from E's static place, and a consumer feeding a carrier the callout reads, and refuses an animation clip in the component by name; the B1, T, B2 case absorbs T (the stated width); a traced co-writer of a baked property is absorbed; a prev read on each side served by its lag key with the release's values (E reads T where T is called after the bake; T reads E before the bake's call); a read whose version changes across frames (final on ordinary frames, inner at a boundary), with the release's values; a query whose version is not served at E costs one round by the named move; each of the three named refusals.

## 9. Considered and withdrawn: runs inside the stage

A design that ran the release's order inside the step stage, as several evaluations a frame ("runs"), was written and read twice (`docs/doperpowers/ledgers/2026-12-12-p1-c3-external-order-withdrawn/`: `step-runs-v1.md`, `step-runs-v2.md`, `read-1.md`, `read-2.md`, landing with this page). It is withdrawn because the package holds one value per frame per key: an order inside the stage must persist its versions, be lowered, or refuse, and `AD18`'s section 3.5 had already chosen lowering (B5: no schema construct, single assignment at build). Section 2 is that lowering for the external calls.

**Open:** none. Section 2's form is final for C3 and goes to its architectural read.

## 10. Split, by file

- **`V1`: the stage, in `cpp/eval`** (section 4): the external kind at E with coverage, the call at j = 0, the read query, the recorded-writes replay; the `cpp/ir` plumbing on main's leave. Starts when this page lands.
- **A new session lane (C3 dispatches it when the page stands): the daemon and the client,** section 5's rows for core, ipc, jobs, cli and client. It works against a fake builder that answers numbered calls and queries; tests 1 to 5 need no stage.
- **`V5`: the Python and the contract.** `V5` owns the request and reply tables (section 3), the scene-wide executed order, the versions and placement, the keys and the component rule, the builder's handler, the emission, the moves and the runner. It starts after M1's stage 1 items 1 to 3 (y-measurements.md, section C). Tests 6 to 12 and 15 join the three parts; the measurements come last.
