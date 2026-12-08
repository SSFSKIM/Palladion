# C3.V1 — Engine values: execution (2026-12-05)

> **Cites:** `docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md`, child `V1`. That section, with `AD6` and `AD7` there and the bake rule of `AD8`, is the design and the acceptance; this file is their execution and is kept current by `V1`'s executor. The composite has one writer, the `C3` design session. `V1` owns contract `Z2`. A clause that does not fit the code is a finding to bring to that session, not a seam to build around.

## Purpose

When `V1` is on trunk, the engine evaluates what Manim scripts do with updaters, `always_redraw`, `.animate` and groups, with no Python at render: an expression reads another node's evaluated state; a tracker is a node; a path's points are expressions; a clip's value is an expression of its progress, of the value current when it starts and of what it captured then. Every other child of `C3` emits these, and `K8`'s kernels take a read as a leaf.

## Progress

- [x] M1 — the schema change, the whole of `Z2` and `Z3` in one diff, read by the schema owner before it lands (#40; approved, landing after `K9`'s clip with the renumbering).
- [ ] M2 — reads, trackers, binding times, the cycle check, keys; the kernels' third leaf class and its cost. Evaluation runs as ordered steps (built; tests in progress).
- [ ] M2b — `K1.e`, the evaluator's static path, on top of M2's steps (`C1`'s, given to this lane; ledger c215528).
- [ ] M3 — state-at-start clips: captures before activation, one end-value rule.
- [ ] M4 — expression paths, stroke join, cap and miter limit, the inherited stroke scale, bake order for springs; whole-branch review at `high`.

## Plan of Work

### M1 — the schema change

- **Goal and observable result:** one diff to `cpp/ir/schema/` that carries every member `AD6`–`AD9` need, so `V2` never bumps the version for them: the read leaf with its channels (a property component, a world-transform element, the anchor box and the all-points box) and its captured mark; the tracker's `Value` property; the state-at-start clip content; the expression path source; path fields for join, cap, miter limit, trim range and mode, dash pattern and offset; the warp clip on geometry; the morph path source with its baked arrays; the glyph node kind with its key (source range, ordinal) and the typeset result's items; the inherited stroke scale. With it: the version bump by `version.toml`'s rule, the regenerated `python/palladion/ir/schema_fb.py`, the core node classes and emitter cases that write each member, round-trip and hash-sensitivity tests on every new field, and the validator refusing by name every member the engine does not implement yet, so a package that uses one never renders wrong.
- **Seams for `V2`.** You are the one editor, among `C3`'s children, of `scene.cpp`, `frame_snapshot.cpp`, `validate.cpp`, `bake.cpp`, their headers and the core emitter (`C1`'s rule `FD2`: no two children edit one file), so what `V2` needs in them you carry. `V2`'s executor sends you the declarations of the functions the evaluator and the bake call for its members (path operations on a node's realized control points; binding typeset items to glyph nodes; the morph stage) and the place each is called. This milestone puts those calls in and ships the functions, in `V2`'s files, as stubs that refuse; `V2` fills them without touching your files.
- **Binding for this milestone:** the exact diff, with a reason per member, goes to the design session before anything lands; it passes it to the schema owner, and `V2`'s executor reads the members of `Z3` in it. `C1` reads it too, as the owner of the files. Land only on the schema owner's go.
- **The version number is whatever is next.** Two changes are queued on version 5, this one and `K9.b`'s field that places a narration clip; whichever reaches trunk second takes the next number and regenerates the fingerprint. Write no literal 6 in code or tests.
- **Scope boundary:** no evaluation of the new members. The layout span of `AD11` is `V8`'s later diff, and the narration field is `K9.b`'s.

### M2 — reads and trackers

- **Goal and observable result:** `V1`'s Reads and Keys acceptance, and the Kernels bullet: a tracker tweened on a timeline drives a second node's translation through a read, with the package replaying without Python; both taints carried transitively and a baked sink refused through a read; `EXPR_READ_CYCLE` naming the nodes; world-transform and box reads including an ancestor's layout origin; the key behaviour under whole-frame shifts.
- **Early in this milestone:** inline paths keep their verbs in the snapshot (today's producer writes every curve as lines). `V2`'s trim and dash reach the snapshot through it. If Tier 0 does not take curves in an inline path, report that before building on it.
- **Decide first, and report before building further:** what a third leaf class (a read, supplied per shutter step) costs in the snapshot producer and in `K8`'s tape and kernels, on both machines (`C1` asked for the cost on both). Send the files touched and the measurement to the design session; it goes to `C1`.
- **Interfaces it exposes:** the read graph (what reads what, ordered) that `V2`'s morph stage and the bake order of M4 stand on.

### M2b — the evaluator's static path (`K1.e`)

- **Goal:** a step whose own inputs are all constant keeps its evaluated value; each shutter step runs only what changes (inheritance for a node whose own values hold). Answers `V2`'s measurement of about 2.4 µs per node per shutter step whether or not the node moves.
- **Binding (`C1`'s terms, ledger c215528):** a pull request of its own after M2, so the byte-equality comparison is reviewed alone. The profile of where the 2.4 µs goes on the 10⁴-glyph scene goes to `C1` (through the design session) before the design is fixed; if most of it is not own-value evaluation, the design follows the profile. Properties: (1) the same bytes at 1 and 8 shutter steps on every supported scene and a generated set (static steps under moving ancestors, a step reading a moving node, constant expressions, runtime inputs with two input sets); (2) staticness from the package only, through `facts_through_reads`; (3) before and after on the L4 under the measurement lock on `W-math`, `W-illus` and `V2`'s tilings, the remaining per-frame time split into inheritance, snapshot serialization and keys, rows in `perf/` with the load beside them. Review at `high`; `C1` reads the diff.
- **Scope boundary:** no reuse across time for a node that moves at some time, no incremental snapshot, no change to how the frame key is composed; what remains goes to `C11` with the profile.

### M3 — state-at-start clips

- **Goal and observable result:** `V1`'s Clips acceptance: relative clips composing (2 then 3 from 1 ends at 6), conflicts and ties kept; a turn about a point; a group scaling about the centre it has at the clip's start, with the capture taken before activation; steps that capture one another refused; a shard starting inside a clip late in a chain of captured clips giving the frames and keys of a render from frame 0, with its first frame's cost reported; end values agreeing between evaluation, render preparation and a spring that starts from one.

### M4 — expression paths, stroke fields, bake order

- **Goal and observable result:** an expression path's points are evaluated per frame into the inline path of M2, realized once when its leaves are constant; join, cap and miter limit reach the snapshot from an SDK property; the camera content's inherited stroke scale multiplies effective stroke width; a spring whose inputs reach another spring's output is baked after it or refused by `BAKE_INPUT_UNAVAILABLE`, naming the chain.

## Notes and pitfalls (advisory, provisional)

- **Whose files.** The schema, `cpp/eval/` and `cpp/render/expr/` are `C1`'s (`K1`, `K8`), and `python/palladion/core/` and `ir/` too. You may edit: `cpp/ir/schema/*.fbs` and `version.toml`; in `cpp/eval`, `scene.cpp`, `scene_impl.h`, `frame_snapshot.cpp`, `validate.cpp`, `tracks.cpp`, `bake.cpp`, `expr_program.cpp`, `expr_graph.cpp` and their headers; `cpp/render/expr/src/lowering.cpp` and what it needs for the leaf; `python/palladion/ir/schema_fb.py` (regenerated), and in `python/palladion/core/` the node classes, properties and emitter cases of the new members. Keep each edit small and put new behaviour in new files. New files are registered in the interface ledger before they are written: `cpp/eval/{include/palladion/eval,src}/reads.{h,cpp}` (the read graph, ordering, taints), `captures.{h,cpp}`, `expr_path.{h,cpp}` are asked for; ask the design session for any other name first. `K1` expected the key code to stay closed: if you need to change it, say why first.
- **Diagnostics** go in `cpp/ir/diagnostics/c3.toml` (new; `V3` adds its own codes to the same file, so merge, do not replace): `EXPR_READ_CYCLE`, `BAKE_INPUT_UNAVAILABLE`.
- **Facts read from the code on 2026-12-07, to check before building on them:** a tween is `from + (to − from) · rate(r)` and rotation is a shorter-arc interpolation; additive clips are applied after the absolute layer; a zero-length clip is a step; `from_current()` is the one latest absolute writer that ends at or before the clip's start, else the base; kernel leaves enumerate time and runtime inputs only (`scene.cpp`, `frame_snapshot.cpp`, `cpp/render/expr/src/lowering.cpp`); the build runs solve, resolve, layout, bake (`cpp/ir/include/palladion/ir/build.h`); `bake.h` states that tracks bake independently.
- **Captures at any shard start.** A frame is a pure function of package, time and settings (root `I2`): a capture may be memoised but never depend on which frame was evaluated first.
- **`V2` waits on your landings**: its members are refused until your first milestone is on trunk, and a call site it needs changed is yours to change. Land each milestone as its own pull request as soon as it is review-clean, and answer `V2`'s executor directly (the design session gives you its id); what changes the composite or the ledger goes to the design session.
- **Machines.** Build and run CPU tests on the L4 (`tools/on l4`); the kernel measurements need both backends, through the gate's hosts as repo-facts describes. A timed run takes the machine's measurement lock and records the load average.

## Acceptance & Verification

`V1`'s section of the composite. Each milestone is reviewed, then lands as its own pull request through `tools/land`, its slot asked by the design session; the branch ends with `doperpowers:review-code` at `high` over `V1`'s base to its head, limited to the files above.

## Outcomes & Retrospective

Pending.
