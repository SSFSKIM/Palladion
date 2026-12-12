# Y's two reversing measurements: condition 3 and the build time (V5, 2026-12-12)

The owner approved root `I5` for Y (ec8c8eba0). Two measurements can still reverse it: condition 3 of the amendment's section (g) and the build-time input. This page says what each one measures, how far V10's decisive record bounds it today, and the least M1 must build to measure it exactly. Each figure is labelled **run** (counted over recorded facts of the pinned release's run) or **model** (computed from terms, not observed). The scripts and outputs are in `docs/doperpowers/ledgers/2026-12-12-p1-c3-v10-decisive-runs/` (`rounds.py`, `callouts.py`, `rtt.py` and their `.out`), next to the decisive record.

## A. Condition 3: scenes that need two or more rebuild rounds under Y

**What a round is.** Y builds once. During the build, the steps run in the stage and can discover something the emitter's plan could not know before running them. Each such discovery changes the plan, so it is a new builder process and a new session: one rebuild round. The discoveries are:
- a `Do` that writes a place a traced updater captured, which moves that updater to the bake;
- an export: a number kept in Python whose value a traced expression reads and another updater or a play changes;
- a pool that overflows its bound;
- a traced updater that a bake absorbs because the bake reads its stepped state (observed through the poison) or its drawn write (observed at the running view's read);
- a place that cannot hold a poison.

Moves only add, so rounds end.

A **second** round is needed only when a move made in round 1 exposes a further move that round 1 could not see. Examples:
- updater A is absorbed in round 1, and A, now a bake, reads updater B's drawn write or state;
- a traced follower keeps state and reads A's write, so it moves once A is a bake;
- an export whose reader is itself exported.

**Applying the trace-visible closure at once.** Where the next move is visible in a trace (a traced A's expression reads B), the emitter can apply it at the same rebuild, with no new round. Only chains through edges that are observed while running (poison logs, a computed `getattr`, a read inside a bake's Python) force a second round. M1 should apply that closure, which costs nothing to state: when an updater moves, also move every traced updater that its trace, or a moved stateful reader's trace, connects it to.

**The bound from V10's decisive record (run, over the record's edges).**
- *Method* (`rounds.py`). For each bake scene, the record's updater lines give:
  - the updaters each one reads, from the steps pass's `writers` relation: who last wrote an object this updater read, as observed in the release;
  - whether it keeps state;
  - whether the body edits its state between plays (`body_edits`, a `Do` move);
  - whether another updater or a play changes its kept state (`external_by`, an export).

  Starting from the baked set (`decisive-scenes.json`), the script iterates moves to a fixpoint and counts rounds. A traced updater moves when:
  - a bake reads it;
  - it keeps state and reads a bake;
  - or, in round 1 only, it has a `Do` move or an export.
- *It counts every chain the release shows,* whether or not the trace would show it, so it over-counts with the closure rule in place.
- *Result:*

  | Population | 0 rounds | 1 round | 2 rounds | 3 or more | Share needing 2 or more |
  |---|---|---|---|---|---|
  | Core | 388 | 162 | 7 | 0 | **7 of 557 (1.3%)** |
  | Sample | 238 | 53 | 3 | 0 | 3 of 294 (1.0%) |
  | Control | 1 | 0 | 0 | 0 | 0 of 1 |

  The 7 core scenes are 4 distinct scenes, three of them with their repair copies:
  - `ap2-u9c03` `S11_Isothermal` and `S13_Adiabatic`: `ProcessStage`'s updater, then the scene's lambda;
  - `apchem-u2c04` `S09_SigmaPi`: the scene's lambda, then `Beat.setup`'s;
  - `pilot-holda-u3c01-k1` `S14_Payoff`: the scene's lambda, then `readout`'s `upd`.

  Condition 3's line is about 5%, about 28 scenes, so the bound sits 21 scenes under it.
- *Which side it bounds.* It is an upper bound on the chains the record can see. It is not a bound on three things the record does not hold:
  1. A read of another updater's **Python state** (as opposed to its drawn objects), other than through the `Do` and export flags. The `writers` relation follows drawn objects only, so a bake that reads a traced updater's closure counter is not an edge.
  2. **Pool growth.** Under Y, an overflowing pool rebuilds until it fits. Pools are a separate amendment and are not counted here; refusal 4 covers at most 126 of the core's 425 step scenes.
  3. Moves that depend on **a value the bake computes** (a branch in a bake taken only after an absorption). This is not observable without running Y.

  So the figure is a run for what it counts and silent on those three. With the closure rule, the true count can only fall on what the record sees, and can only rise through 1 to 3.

**The least that must exist to measure it exactly.** Stage 1's test-form loop with:
- the callout interface and the injected read source;
- the running-value views in concrete mode;
- the poison, and the drawn-write detection at the view's read (section 4's three halves);
- `Do` and exports;
- the absorption rule with the closure applied at each move;
- a round counter.

**What the loop can run.** The test-form loop runs SDK scenes, not the owner's Manim scripts. Today no scene with a bake exists in SDK form on main:
- none of the twelve registered videos is translated yet (`docs/doperpowers/ledgers/2026-12-08-p1-c3-parity-registration.md`; the composite schedules them after `K9`);
- the examples (`examples/SUPPORTED`) and the camera stretch (`tests/parity/camera/s14/`) attach no updater;
- the composed set's Palladion side (`tests/parity/scenes/composed_palladion.py`) holds one updater use, which traces;
- head 1's fixtures and the SDK sides of the frame-clock, suspension and live-copy goldens trace throughout.

So the exact count covers only the scenes M1 translates or constructs: section 5's registered scenes (the three bake scenes, the thirteen window-start scenes and `boundary_toy.py`), section 5's constructed cases, and each of the twelve as it is translated. For each of these, run the loop as fresh processes, with each round's moves carried in as data (the shape of Y's rebuild, needing neither the session nor the X driver), and count the rounds. Pools stay out until their amendment and are counted separately then. Until translations exist, the corpus is covered by the record's bound above, with its three named gaps.

**Main's reading (accepted, 2026-12-12):** the exact rounds count covers translated scenes; the record's bound covers the corpus.

**Proposed, not started: a Manim-side round count that closes the first gap** (one updater reading another's Python state). Add to V10's instrument (`steps3.py`, in the steps loop) an edge for each shared Python place: a closure cell, a module global, or an attribute of an author object or a handle, that one updater writes and another reads.
- *Writes* are already observed: `walk_state` diffs each updater's state labels per call.
- *Reads* are the addition. Two forms:
  - **Cell-identity form, cheaper.** Each updater's reachable places (cells by identity, globals by module and name, attributes by object id and name) are listed once at attach; an edge is a written place that appears in another updater's reachable set. The write is run-backed, and the read is a shape match by reach.
  - **Observed form, exact.** A `sys.monitoring` `INSTRUCTION` watch set only on the author's code objects (`set_local_events`), filtering `LOAD_DEREF`, `LOAD_GLOBAL` and `LOAD_ATTR` on those places.
- `rounds.py` then takes the new edges unchanged.
- *Cost:* roughly 60 to 120 lines in `steps3.py`. The cell-identity form adds little to a pass; the observed form's overhead is not measured, so it is piloted on the decisive pilot's four scenes first and timed against the same scenes without it. The rerun covers only the 852 bake units.
- *It would catch* reads through closure cells, globals, and attributes of author objects and handles, by any route, including a computed `getattr` in the observed form.
- *It would not catch* reads of state inside library objects (a numpy array's elements read through `__getitem__` count as a read of the array's attribute, not of its elements), reads made in C code, pool growth, or moves that depend on values a bake computes (gaps 2 and 3).

## B. The build time, Y against X

**The model (each term labelled).**
- **Y per bake scene** = `B` + `C × r` + `S` + `R × (B + C × r + S)`, where:
  - `B` is one build without steps;
  - `C` is the callouts, one per due order group that holds external steps, per frame;
  - `r` is the per-call round trip;
  - `S` is the Python step time;
  - `R` is the rebuild rounds (section A).
- **X per bake scene** = `B` + `S` + `B'` + `Q`, where:
  - `B'` is the second builder run: a fresh interpreter, the script, the compile and the build with samples;
  - `Q` is the read calls and the re-read.
- `S` is common to both designs: both run every step once. So the comparison is `C × r + R × (…)` against `B' + Q`.

**What is known now.**
- **`r`, run** (`rtt.py` on palladion-cpu, load 6.6, Python 3.10 at both ends; the daemon's end is C++, so this bounds the transport from above). Length-prefixed frames over a Unix socket, median of 3 trials of 5000 round trips each:

  | Payload | Median round trip | p99 |
  |---|---|---|
  | 64 B | 6.5 µs | 9.2 µs |
  | 1 KB | 6.9 µs | 9.3 µs |
  | 16 KB | 8.4 µs | 11.1 µs |
- **`C`, bounded above, run** (`callouts.py`): one callout per baked call the release made, which counts every baked handle as its own group. Fewer, larger callouts would be cheaper still.

  | Population | Median | p90 | Max | Frames with a baked call (median / p90 / max) |
  |---|---|---|---|---|
  | Core | 1,602 | 4,863 | 32,204 | 524 / 861 / 1,812 |
  | Sample | 1,151 | 4,116 | 57,192 | 357 / 725 / 1,497 |

  The true `C` lies between the frames with a call and the calls.
- **`C × r`, model** (from those runs): about 11 ms for the median core scene, about 40 ms at p90 and about 0.27 s at the maximum, at the 16 KB rate.
- **`B'`, not measured.** It includes an interpreter start, the script's imports and construction, the compile and a full build, so it is expected to be seconds, not milliseconds.
- `Q` is V1's read job, modelled per read.
- So unless `R` is large, Y's transport is one to two orders below X's second run. That is a model until `B'` and the per-call stage overhead are measured.

**What stage 1's test-form loop can time before the session exists.**
1. **The per-call cost of a step through the callout interface, in one process:** the stage's call marshalled to bytes and the builder's answer unmarshalled, with the step run through the injected read source. This is `S` plus the marshalling, per callout. Run it on the registered scenes and the three gas scenes.
2. **The callouts per scene, exactly:** count the order groups with external steps per frame, from the schedule (`Schedule.calls`), on the same scenes.
3. **`r`:** measured above. Rerun `rtt.py` with the stage's actual frame sizes once the call format exists.
4. **`B` and `B'`:** time one build without the bakes, and a second build in a fresh process (the runner's two runs are not needed; `python -I` plus `to_wire` plus `pld-ir build` gives `B'`).

Protocol: median of 3 runs per scene on palladion-cpu, with the 1-minute load stated before and after each run, single-threaded and niced. Each figure is labelled run or model.

**What only the session can measure:** the daemon's side of a call (parking, the turn handover, the C++ marshalling) and `R` under the real rebuild path. They are measured on the same scenes when Y's session lands. Until then, Y's figure is the stage 1 timing plus a modelled `r`.

## C. Stage 1's order

1. **The callout interface, and the injected read source** (acceptance 4). This is the seam the session plugs into. It unblocks B.1 and every later part.
2. **The running-value views in concrete mode, the observed reads (poison, drawn-write detection at the view) and the absorption rule with its closure.** These unblock A's exact count and B.1's step timing.
3. **`Do` and exports** (acceptance 9, 11). Together with 2, they complete A's discovery set apart from pools.
4. **The schedule's per-frame calls.** This needs head 2's `C0b` and its rows, and unblocks B.2's exact `C`. Until then, `callouts.py`'s bound stands.
5. **The playback step clip:** the exact table and the first-sample instant (acceptance 2, 18).
6. **Determinism** (the seeds, `BAKE_UNSEEDED_GENERATOR`), **refusal 4** and the other shared refusals; **the live-copy binding**; **the parity test against a traced step.**

A is measurable after items 1 to 3. B's stage-1 timing is measurable after items 1 and 2, with `C` from the bound until item 4.
