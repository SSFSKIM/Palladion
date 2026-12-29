# C12.N1 — Frame Values: resident scene, frame description, keys

> **Cites:** `docs/doperpowers/specs/2026-12-11-below-package-design.md`, child `N1`, `parent-pin: 18bb7b684b2d7989c3be1f0b7a106167aa0f0d5d (sha256:12c73afd7f7b3f5f43588f1310533067b2a2a0f87c1634e5dff63067ebc4901a)`. That section and what it names (4.2 to 4.4, 4.10, `B1`, `B2`, `B3`, `B13`, `NX1`, `NX2`, `NX9`, `NA3`) are the design and the acceptance. This file holds what binds whoever edits `cpp/scene/`, or a region of `cpp/eval/` that `cpp/scene/` mirrors: each decision with its reason, the contracts, and what is left open. A change to a contract or to acceptance goes to the composite's writer before it lands.
>
> `N1` is closed. The full record (the milestones' plans, the dated log, the superseded forms) is this file in git history before the commit that cut it: `git show 8df703a88:docs/doperpowers/plans/2026-12-11-p1-c12-n1-frame-values.md`. The figures are in the [report](2026-12-11-p1-c12-n1-frame-values.report.md).

## Purpose

C++ code holding a built package opens it once and asks any worker thread for any frame's description: the frame's draws in resolved paint order with their section hashes, at a cost that follows what changed since that worker's previous frame. `N3` and `N4` consume it; no user-facing render takes it before `N7`'s cut-over. It is seen working by one command, which compares every frame's description with the present evaluator's snapshot, and the two key partitions, in ten modes:

    build/release/bin/pld-scene verify <package>.pldn --all-modes

"Production" below is the present evaluator, `SceneEvaluator` with `snapshot` and `ir::frame_key`. `G` is the package's view group, the node the SDK's 2D camera moves.

## Progress

- [x] (2026-12-11) Plan accepted by `C12`'s writer; one buildability read folded.
- [x] `M1`, the description's form, its hashes, the snapshot bridge: #288, twenty-second landing (`a7b712cf7`).
- [x] `M2`, the frame program on one thread: #288, twenty-second landing (`a7b712cf7`).
- [x] `M3`, generators, workers on many threads, opening, the two-level list hash: #334, twenty-fifth landing (`6cd1b090f`).
- [x] `M3b`, the 2D camera carried once, four records to a leaf, `K5.d`'s re-based form: #350, twenty-eighth landing (`82928bee9`).
- [x] The scene corpus reduced under the hosted runner's sanitizer: #381, twenty-ninth landing (`700b824ff`).
- [x] `M3c`, a camera move leaves the nodes under the view group resident: #421, thirty-second landing (`dbe15449a`).
- [x] `M3d`, one scene across a frame's shutter steps: #462, thirty-third landing (`446633fed`).
- [x] `M4`, the gate jobs, the tripwire, the timed rows: #523, thirty-fourth landing (`f06983c5b`).
- [x] One pin per description, no write to a line shared between workers: #524, thirty-fourth landing.
- [x] A path held under an identity `WarpClip` is its start path: #496, thirty-fourth landing; the sparse fixture as four `ctest` shards: #525, the same.
- [x] The snapshot's builder kept per evaluator between frames: #537, thirty-fifth landing (`60a36a37b`).
- [x] The `Encoder` never allocates: #564; a warp that starts on a near-singular frame comes back bounded: #581; both thirty-seventh landing (`347e50be3`).
- [x] (2026-12-21) `M4`'s rows on the `mini`, in the report's `M4` section.
- [x] (2026-12-22) Closed by `C12`'s writer.
- [x] A frame describes only what is present at it: #745, forty-fifth landing (`d0a75893a`).
- [x] (2026-12-22) `orderfile.sh check` passed on the `mini` (hold `20261222-154826-hold-c12-n1-presence-71682`): `links 6 layouts 6 warnings 6 keys same rc 0`. Six seeds put the hot functions at six layouts, none of them the release link's, and every link gives the release link's keys. `mini_links` stays `release` until a timed row on the `mini` wants the spread.
- [ ] `pld-scene verify` prints a split with its count and does not fail on it: #751, for the forty-sixth.
- [x] A frame's records in one block, and what a frame writes hashed side by side (`D20`): forty-eighth landing.
- [x] 3D objects in runs that frames share (`D21`), and values played from tables (`D22`): #870, for the forty-ninth.
- [x] (2026-12-24) What a frame costs to describe in new authors' shots (below), and the time's ramps, comparisons and choices (`D22`): #914, for the forty-ninth.
- [x] (2026-12-24) What a card shows is one object while it stands (`D24`), and the first frames of a video outline each stroke once between them: for the fiftieth.
- [x] (2026-12-25) A curve that moves is cut once for eight frames (`D25`): for the fifty-first.
- [x] (2026-12-26) A formula's arithmetic in binary32, the same to the bit on the processor and in a kernel (`D26`): for the fifty-second. The first step of moving curves by a kernel.
- [ ] Curves of one formula evaluated and outlined by a kernel ("Next: moving curves by a kernel", below). First its arithmetic, by itself.
  - [x] (2026-12-29) Strokes' smooth sides cut by the front passes (`D27`): #1104, fifty-fifth landing (`e72493de2f`). On the M2 Pro the kernels gave the CPU executor's bytes in 362 frames.
- [x] (2026-12-29) A still frame whose shaders' numbers change is found once (`D28`): #1150, fifty-fifth landing.
- Paused on the owner's word (2026-12-28). Not begun: the kernel that evaluates a formula's curves ("Next", below), a film's frame whose paint changes, and scenes whose groups move (both under "Candidate").

## Decisions

Each binds an edit to `cpp/scene/`. Code and tests cite them by id, and a withdrawn id is not reused: `D13` (which files `N1` writes; the composite's section 15 has the paths) and `D16` (what `N1` leaves to `N3` and `N4`; the composite's sections for them) are history.

### D1: `N1` runs the present evaluator's steps and is no second evaluator

`pld_scene` links `pld_eval` and reaches the prepared evaluator through `impl_of` and the private header `cpp/eval/src/scene_impl.h`. Why: a change to evaluation on `main` reaches `N1` by linking and cannot be carried wrong; a second evaluator would mirror four files that still move.

- The private header is reached by an include directory granted to `N1`'s own targets, never a public one, so a rename there fails `N1`'s compile and nobody else's.
- An edit under `cpp/eval/` or `cpp/curve/` gets the read of its owner (`C3`).
- `N1` creates evaluators with default `EvaluatorOptions` only, and no entry point takes an evaluator or options from a caller. With `defer_missing_bakes` set, const methods write into the evaluator, so reading it from many threads would race.

### D2: three things of `cpp/eval/` are mirrored by hand, each under a tripwire

- (a) The snapshot writer, `Realizer` in `frame_snapshot.cpp`: `writer.cpp`.
- (b) What varies, `static_path.cpp`, with what a read's value depends on in `reads.cpp`: `varies.cpp`.
- (c) What a geometry step reads and writes, `run_geometry` and the geometry case of `run_step` in `scene.cpp`, and `warp` in `captures.cpp`: the geometry memo's key and value in `worker.cpp`.

`D19`'s readers' table is a fourth mirror, with a census of its own. Nothing else is mirrored.

The tripwire (`Mirrors.*`, `cpp/scene/tests/data/mirrors.txt`) holds a digest per mirrored region, runs in `unit` and in `scene-values`, and fails while a region differs from the record. A change to a mirrored region is carried into `N1` with a fixture that fails without it. The lane that changed the region edits the digest, in the same landing, and only after a read for `N1`'s side that `C12`'s writer organises. Why: a stale mirror gives a wrong value under a right key. A region is the narrowest thing mirrored, so an edit beside it trips nothing.

### D3: unknown means sound

In the analysis of what varies, a clip kind without a class is moving while it runs, a read channel without a rule makes its reader vary at every instant, and a geometry source without an input list is made at every instant and never memoized. A kind of record without a list of what it reads is written in every frame (Tier 1 draws and a card's content today). Why: a stale value under a right key is the one failure nothing downstream sees (`B2`).

The record writer has no such net of its own: a geometry kind it does not know writes no draw and refuses nothing. The tripwire on the evaluator's writer and the self-check are what catch one, so a new kind in `cpp/eval/` brings its case in `writer.cpp` with it.

`N1` never reads `ClipEval::holds`: it is true of a discrete step clip, which changes at every frame's start.

### D4: the oracle and the self-check

The oracle is production's snapshot and `ir::frame_key`, and two checks use it. They are distinct:

- **`verify`** parses the package's bytes a second time into a second evaluator, so nothing `N1` does to its own evaluator's caches reaches the oracle. It compares every frame, and both key partitions, both ways.
- **The self-check**, `ir::self_check()` (release `ctest` and the gate set it), runs inside every describe and sees one description at a time, so it compares no partition. Its production side is the opened scene's own evaluator.

Under the self-check:

- every description is turned back into snapshot bytes and compared with that evaluator's `snapshot`, its refusal and messages too;
- every description is also compared with the full evaluation written by the same writer with nothing kept, by its digest and entity for entity;
- every scene a worker advanced is compared with `Impl::evaluate` at its instant, every node and value by its bits;
- every memo hit, kept scene map, incremental hash and value made on demand is made again from nothing and compared.

A difference aborts, naming the frame and the node or source. For a package with a view group both checks compare with production after composing (`D18`), and `verify` too makes the full rewrite with nothing kept, since only that holds a draw in view byte for byte.

### D5: what varies

The frame program holds, per evaluation step, whether its value can differ between two instants, however far apart and in either order. It is `static_path.cpp`'s pass with five differences:

1. **A read is followed, not flagged.** A step varies when its own inputs vary, when a structural input varies as `static_path.cpp` has it, or when a live read varies. A read varies by its channel, and the rule is what its value is computed from in `scene.cpp`, not only the steps `read_graph` orders it after:
   - a property: that property's step (and a morph style's `MorphProgress`);
   - a world transform in the world's frame: the node's transform step;
   - a world transform in a frame: for the node and each ancestor below the frame, its transform properties' steps, layout pose and travel, which no step holds;
   - a box in the world's frame: the geometry and transform steps of every node of the subtree, since a geometry step does not vary when only its transform moves;
   - a box in a frame: the subtree's geometry steps, with what the rule above takes for every node of the subtree but the frame and each ancestor below it, and for a curve or a warped node what `point_frames` gives;
   - any other channel: at every instant (`D3`).

   A value's own time is its expression's own Time leaf, a read counting as a leaf.
2. **A clip's class is `N1`'s.** Constant over its run: a `ProgressClip` for which `progress_clip_varies` is false on those facts. Stepped: a `StepClip` of a discrete property, which changes at a frame's start and holds inside a frame. Moving: every other clip.
3. Over all time it gives the resident set: a node none of whose steps can vary is resident.
4. Between a worker's previous instant and the next it gives the steps to run again.
5. A value that reads the time through tables, clamps, comparisons and choices changes where it moves (`D22`); there it changes at every instant.

Soundness: with every step treated as varying, the descriptions are the same bytes on every fixture.

### D6: a worker's state follows what can vary; the resident scene is shared and read-only

A worker's state and work follow the nodes that can vary in what a draw writes or in what something reads, never the scene's size. Why: state binds before time. A scene copied per step cost 1.26 GB a worker at 7,143 glyph copies and 8 steps, and nodes owned only because a camera moved cost 110 GB at 64 workers.

- A worker holds one evaluated scene, which owns the nodes with a step that can vary and reads every other node from the resident scene through `StepScene` (entry 15). It moves through the frame's shutter instants in order. Per shutter step it keeps only records and the list over them.
- **The same scene address then denotes another instant,** so nothing read at one instant may answer at the next. Before a nonempty list of steps runs again at a new instant, `has_read` and `in_frame` are cleared, as `evaluate_steps` does; the header's range result, kept by scene address, is cleared at every shutter step.
- So anything read from the scene is read while the scene is at that step. State kept from one step to the next holds shared ownership of what it points into: a freed path's address can come back as another path's.
- The published resident scene is never passed by non-const reference. `relative`, `take_reads` and `run_step` write into the scene they are given, so a scene map a resident record needs is made at open.
- A write to a node a scene does not own aborts in every build.
- **A changing rank.** A mover is a node whose `ZIndex` or `PaintRank` step can vary. The walk and the state follow the movers and the draws they pass, and outside a rank step's active interval no mover is placed; the advance's list of steps to run again is the interval test. Deciding this once per package made one animated rank cost every frame about 200 times more.
- **The list hash under a reorder** stays by position in resolved paint order. Hashed again are the groups that hold a record written again, and the groups over the stretch of the order that changed. That stretch leaves out the common suffix of the two orders only when the lists have equal lengths; otherwise it runs from the common prefix to the end, a shortened last group included, because every later record has moved to another position. Refused: movers in a list of their own, since a key is a function of the frame and never of what the analysis says can vary; declaration order with a permutation, since it changes what the key means. Leaf boundaries set by content are the candidate if a workload comes to reorder long lists on most frames. A mover that crosses 100,004 draws costs 2.2 ms on that frame on `palladion-cpu` and 5.9 on the `mini`.

### D7: generators, memos, resident slots and the pin

- **Memos are per worker:** geometry steps, the narrowing to float32, a clipped curve's cut, a lattice's lines. Each is bounded by entries and bytes, keyed by the bits of what the generator reads and never by a pointer or a frame index, counted, and off at a cap of 0. Two workers may make the same output once each: that is the price of no shared table. A memo that is ever persisted takes the math library's identity into its key (`D12`).
- **The geometry memo** holds a step's whole effect on the scene but the world bounds, keyed by everything `run_geometry` reads. For a curve the key holds the sampling tolerance's exponent and not the world, so `curve_exponent` stays bit-identical to `run_geometry`'s computation: the same operations in the same order, under the build's `-ffp-contract=off`. It admits a curve not under a box read in a frame (there `run_geometry` can take the stretch from the locals, which the key does not mirror), a per-instant `ExprPath`, a morph, a trim or dash, none warped (`open.cpp` has the whole condition); any other source runs as it is. Each listed input has a fixture in which only it changes. The memo is asked before the step runs, because the evaluator's own last sampling sits behind a mutex that workers at different instants would contend for.
- **A redraw slot (a `PathChoice` node) is not admitted.** Whoever admits it lands the admission together with the stepped class and change list of the redraw carry (Outcomes), with a fixture whose only change between two instants is the slot's `Choice`.
- **Resident slots** (records, constant geometry, runs of records) are made at first use by whichever worker gets there first, published by compare-and-swap, immutable while held, read without a lock, and emptied by a control that replaces their generation.
- **The pin (`NX1`).** A description holds shared ownership of the opened scene, of the generation it was made from, of its frame's block (`D20`) and of every kept record and memo's output it references. Holding the description is the pin; eviction drops only the cache's own reference.
- **A later-frame describe performs no atomic read-modify-write on a line shared between workers and copies no `shared_ptr` per shutter step.** Each worker makes its own hold on a generation, and the description's one pin is a reference to it. The shared count cost 2.6 times a frame per lane at 16 threads and 5.2 at 64. A generation is not kept alive by workers that are not describing.

### D8: opening

- An opened scene owns its file's bytes. It is cached by package hash and `every_step_varies`, the one open option that changes the scene and is in the key. The lookup comes after the bytes are known to hash to the key. Callers that race on a cold key create one scene, and an opening that throws wakes its waiters with the exception. Only a built package is cached (a wire container has no package hash to key it by). `D19`'s two test-only switches, `carry_off` and `unknown_read`, are not in the key, so an open with either bypasses both lookup and insertion.
- A geometry is named by its content hash (a resource by its package hash, a generated output by its own), so the descriptions of a rebuilt package name the same hashes for what the edit left alone.
- `SceneEvaluator::create`, the resident evaluation and the full verification are whole-package work, once per distinct package. No incremental creation was asked of `cpp/eval/`: every example opens in under 5 ms.
- **Three counts gate it:** a twelve-frame contact sheet realizes exactly the resident records and geometry those descriptions reference; a second open of the same package in the same mode creates no evaluator and realizes nothing; and for each edit pair of the key cases, the geometry hashes new to the edited package are exactly those of the draws the edit changed.

### D9: the corpus

- Packages: `examples/SUPPORTED`; `perf/workloads/static_paths` at 10⁴ paths; the `W-math`-sized scene of `cpp/ir/tests/py/bench_builder.py`; glyph tiling at 715 and 7,143 copies; `perf/workloads/read_leaf`'s two.
- The sparse fixture and its variants (`sparse_test.cpp`): one glyph moving; one animated rank, windowed, many, and at the root; `vpan` and `vzoom`, the view group's pan and zoom as the SDK emits them. `pan` moves a plain group and `zoom` holds the stroke scale constant, so neither is a camera.
- `corpus_test.cpp`: a named fixture for each branch of the mirrors, built with `cpp/eval/tests/`'s kit, which is included from where it is and never edited. A new branch in a mirror brings its fixture.

### D10: hand-built snapshots enter by the bridge

`describe_snapshot` turns snapshot bytes into a description with no evaluator and no package. It is faithful, not judging: it keeps every value a record can hold as stored, normalizing nothing, and refuses only what a record could not give back (a required value absent, an unknown union member, a bool byte above 1). The one-encoding rules are `validate_description`'s, which is what lets the field walk flip any bit and still get a description to key. `to_snapshot` gives the same bytes back only for a snapshot packed as the evaluator packs one, from the object tree with every default forced. `K4`'s closed-form fixtures stay hand-built `FrameSnapshot`s in `tests/reference/`, and a renderer on the new path attaches to `closedform::run` through the bridge. The harness links nothing of `cpp/scene/`.

### D11: what `N1` carries from the evaluator

- **`K5.d`'s re-based form.** The writer calls trunk's `decide_rebase` and applies no rule of its own (`D18`). A cut's bounds come out of `drawn_path` with the cut and are kept in its memo, so a still camera pays for neither again.
- **The two maps of a clipped curve's draw.** `RebaseInput::to_scene` is passed on every call, whether or not the cut was reused: the view map in binary64, composed from the locals below `G` and never derived from a world, because the seams' decisions and the re-based scene map read it. The cut and its weld read the stroker's map, that one narrowed once.
- **What a cut reads.** Every reuse of a clipped curve's cut holds `drawn_path`'s whole read set by its bits: the path, the world, the local bounds, the box's half extents and the draw's scene map. The cut's seams are kept wherever the cut is, and never in a resident record. On a memo hit they are copied into the frame's cut, which owns them, since the memo can evict its entry; the decision only borrows them. An input `cpp/eval` adds joins the memo's key.
- **The step clip.** Playback is inherited by linking; `N1` carries its class (`D5`), with the evaluator's own sample index, `clamp(t − start, 0, end − start) / F`.
- **A traced trail** (`StepTrail`) varies over a span exactly when the span overlaps a clip of its track. It is written as the plain resource when whole with no head, and through `materialise_trail` as a generated path otherwise. The switch takes the node's whole local bounds.
- **A range of a constant resource as a draw's geometry** is not built, by ruling, with one way back (Outcomes, "Ranged geometry"). If it is built, the form is the composite's 4.4: a third kind of geometry reference under its own tag, so no existing record moves; the resource's hash, a first and a last segment in the resource's own verb order, and an optional explicit piece at either end, never a parameter on a segment. `trail_range` gives a trail's (segment j joins point j − 1 to point j, inclusive; a head piece only, a line narrowed by `narrowed_point`), and its returning nothing is the whole rule for an omitted draw. The proof is the comparison with production after expanding the range through `materialise_trail`.

### D12: the math library

A math function whose bits any conforming library gives (`sqrt`, `floor`, `fma`, `frexp` and the like) needs nothing. For one the library defines (`sin`, `exp`, `pow`, `hypot` and the like) **the library's identity enters the render epoch**: whoever assembles the epoch hashes in `math_library_identity()`. Pinning a static implementation is not `N1`'s to choose, since the calls are inside `cpp/eval/`. The two lists are in `math_identity.h`, and the census test fails, naming the symbol, when the new path imports one that is in neither.

### D14: the gate jobs

`N1`'s tests carry no `gpu` label, so `unit` and `unit-sanitize` run them. `scene-values`, in `premerge`, runs `verify --all-modes` and `sheet` under the self-check on the packages `replay` kept and on `D9`'s workloads: everything on `cross`, and on `mac` the supported scenes in full with each workload's first frames, since what `mac` alone proves is byte equality on arm64 under Apple's toolchain. `scene-values-timed` is on the `mini`, in no group. Placement and reasons are in `ci/jobs.d/n1.toml`.

### D15: refusals

A frame or a package production refuses, `N1` refuses, with the same code and messages. A frame refused by one side only is a failure.

### D17: a worker keeps its records between frames

A record is written again only when a step it reads ran in an advance since it was written, whatever instants the scene passed through on the way. What a record reads that is no step of its own is part of mirror (a):

- for a draw in view, the locals, stroke scales, layout poses and travels on its chain below `G`, and `Visible` and `Opacity` at `G` or above; never `G`'s transform or stroke scale;
- for a lattice and an own draw, `G`'s transform;
- `K5.d`'s predicate, and a clipped curve's cut inputs;
- whether the frame draws a resource under path operations by its hash, which holds only when every shutter step draws it so. The writer guesses that set, and writes the frame again when it finds another: the guess decides only the work.

A record in a frame's block is kept only from that frame's successor in the worker, which moves it out (`D20`).

A rank's step writes no record. A step may take the record of the step before it (adoption) when that record passes the same test at this step. Its plain form comes with it, and like a rewrite this invalidates its stretch's maximum (`D19`).

### D18: the 2D camera is carried once

A move above many draws would rewrite every record under it (155 ms a step for a zoom at 100,002 draws). The composite's 4.3 has the ruling and its properties; the forms are in `description.h` and `compose.h`.

- **The record's place** is chosen by structure and the frame's values, never by what varies:
  - `Direct`, its `transform`: a draw outside the view group, or a card's;
  - `InView`, its `placement` in `G`'s coordinates in binary64, with a stroke's width without `G`'s factor;
  - `Own`, its `transform` and `scene_map` as production has them: a lattice, a draw past `K5.d`'s switch, a clipped plot whose weld would be placed apart from where its guard tested it, a draw with a scene map through the bridge, and a draw in view at exceptional values. The last is one with a factor outside the exponent range in which the comparison's bound is derived (`compare.h`). It is tested on the header once a step and on a record's own factors when it is written.

  A consumer handles every `Own` draw alike.
- **`K5.d`'s switch** is decided per shutter step from the node's composed world, as production does, with the transform passed as an argument. The header times the placement can differ from the world in the last place and choose the other form. The writer keeps production's unresolved-plot gate before it, since an incomplete path answers "plain".
- **The header** (`G`'s world and inherited stroke scale) sits on the overlay step, present exactly when the step holds a draw in view. It is not in the view section, which would change on every 2D camera move and hide a still 3D view. A camera with nothing in view would otherwise re-key pictures that did not change. If the camera comes to write another inherited property, it goes the same way: a header field, the draw's value without `G`'s factor, and the composition in the one function.
- **The composing functions** (`compose.h`) are the only definition of a composed transform, a composed width and whether a stroke shows. They compose in binary64 and narrow to float32 once. The writer, `to_snapshot`, the oracle and every consumer call them, and every consumer skips a stroke that fails `composed_shows`: the list can hold one, since a record in view is written without `G`'s factor. The map from stored points to scene units is the placement alone and never reads the header, so no zoom changes how a subpath is joined or capped.
- **The comparison with production** is byte for byte but for each composed transform and width, which are held to the derived bound in `compare.h` (the composite's section 13, row 1). Against `ir::frame_key` a split is allowed only for a camera move below a float32 step of every draw in view (`split_view`), and a merge always fails.
- **Four records to a leaf.** A `Draw2` list has no hash per draw. A hash per draw, batched or not, loses a full rewrite, and 512 records to one hash loses on NEON wherever change is scattered. Leaves are made in batches by BLAKE3's many-input routine, which is internal to the pinned library: `N1` owns its prototype, a known-answer test that fails when the pin moves, and the fall-back to the public hasher, which defines the value. Records are staged 512 at a time, since staging a whole list cost 1.13 to 1.45 times more.

### D19: a camera move leaves the nodes under the view group resident

**The rule.** The header carries `G`'s world transform and inherited stroke scale. A step under `G` is *carried* over a span when it would run again only because of what the header carries. A carried step runs, and its node is owned, only for a *read node*: a node under `G` that a static row of the table names, or an ancestor of one below `G`. So on a camera frame nothing else under `G` runs, is listed to run or is held, and no record is written. `Visible` and `Opacity` at `G` or above are not carried, because a draw in view writes them; a package that animates one owns the nodes under `G` as before.

**What stays exact.** A node that is under `G` and is no read node has a stale world, world bounds and stroke scale in a worker's scene. A reader that is decided per frame gets them on demand: the evaluator's own `below` and stroke-scale product folded from `G` down the chain, equal bit for bit to the full evaluation.

*The readers of a node's world transform, world bounds and inherited stroke scale (binding; the census is edited only with this table).*

| | Reader | Under `G`, how it stays exact |
|---|---|---|
| E1 | a transform step: its parent's world | Runs only where a local on its chain below `G` really varies, or for a read node. A stale world reaches only nodes that are no read nodes, because read nodes are closed upward below `G`. |
| E2 | a paint step: its parent's `visible`, `opacity`, `stroke_scale` | The first two stay exact everywhere. A stale stroke scale has E1's closure. |
| E3 | a parametric curve's sampling tolerance, and the geometry memo's key for it | Static: every parametric curve is a read node. |
| E4 | the world bounds a geometry step, or a memo's hit, writes | Written. Only E5 reads them, and E5 does not exist under `G`. |
| E5 | a declared `World`, `AnchorBox` or `PointsBox` read in the world's frame | None of `G` or a node under it: validation refuses one that is not framed at `G` or below, and `carry.cpp` checks it again at open, with box reads of `G`'s ancestors. What a Copies of 2D nodes draws counts in such a box, each copy from the Copies' own world (`read_box`). |
| E6 | a warp's capture | Reads locals under `G`, no world. |
| W1 | `K5.d`'s cheap test (`keeps_plain`) | The switch's bound (below); the exact world only where the bound does not decide. |
| W2 | a draw past the switch (`decide_rebase`, `rebased_affine`, `stroke_reach`) | On demand. |
| W3 | a draw in view written own (out of range, or a weld placed apart), and a Copies of 2D nodes whose map is out of range (`Writer::shape`) | On demand. |
| W4 | a clipped curve's cut, its memos' keys, the weld's test | Static: every clipped curve is a read node. |
| W5 | a lattice: its anchor, its lines, its memo's key | Static: every lattice is a read node. |
| W6 | the unresolved gate: the stroke width of a path that is not complete | On demand, at each step such a node would be drawn, whether or not it has a record. |
| W7 | the width of a direct or own stroke, a copied node's among them | On W2's and W3's paths only. |
| W8 | the header | `G` and the nodes above it are evaluated and owned whenever they vary. |
| W9 | the camera, a Tier 1 surface, a card's root, a light | Never under `G`. |
| W10 | the self-check's comparisons with the full evaluation | Exempt: exactly the three fields of a node that is no read node. |
| W11 | tools that evaluate in full (`view-forms`, the oracle) | Not affected. |

The table covers `cpp/eval` and `cpp/scene`, the only code that can reach a worker's scene. A consumer elsewhere reads the description and composes through `compose.h`.

- **The per-frame readers (W1, W2, W3, W6) are decided per node, not per record.** A node whose plain form narrows to nothing has no record, and past the switch production still draws it re-based.
- **The switch's bound certifies the plain form and nothing else** (`certifies_plain`, derived in `compare.h`). Each eligible node (the switch applies to it, and it is not decided from its exact world at every step) keeps `q`, four numbers made with its plain form, even when that form wrote no draw. One comparison on the entry-wise largest `q` of a stretch of up to 512 nodes certifies them all, so the maximum must bound every eligible node's current `q`: a rewrite or an adoption replaces the node's plain form and invalidates it. It is made again at most once an advance, and until then a node is decided on its own bound, which keeps the work linear while a whole stretch is rewritten. A stretch it does not certify is decided node by node, then by production's own test. A NaN or an infinity never certifies.
- **A node whose geometry step reads no world is no read node** (a resource chosen per frame): selection alone does not make a slot one. Whether a worker owns it is fixed at open, by whether a step of it can vary at any time. Today its geometry step runs again at every clip edge and every sample of a stepped clip, equal keys included. Running it only where the selected key changes is the deferred redraw carry (Outcomes).

**The traps.**

- **A node a worker does not own reads as the resident scene's, evaluated at the first frame, with no error.** So the three fields, and the `cpp/eval` functions that take them, go through `readers.h`, one accessor per field that names its reader. A request for a value that is not exact aborts in every build.
- **NaN is no guard.** `keeps_plain` and `decide_rebase` answer plain on NaN, and `stroke_shows(NaN)` is false. A value that is not exact must be unreachable.
- **The census** (`ReadersCensus.*`, `readers_census.txt`) counts, per file of `cpp/eval/src` and `cpp/scene/src`, the tokens through which the three fields are read, and fails by file name when a count changes. It is cleared by an edit of the table, or by finding that the table needs none.
- **What validation promises is checked at open.** Any of these turns the decision off for the package: over the live reads, a channel without a rule, any box read of an ancestor of `G` (its subtree holds the stale nodes), or a world or box read of `G` or a node under it that is not framed at `G` or below; and a node under `G` of a kind or embedding outside validation's list. The package then runs with every varying node exact (`D3`), and `pld-scene open` and `cost` print why.
- **The mode with every step varying is this decision off.** It is the oracle, so it shares none of these paths.
- **A node's plain piece and its exact piece have different identities** in the kept list. With one identity, a node that goes from exact to plain at equal size would reuse a stale group hash.
- **The walk for a scene with no inexact node is written apart** (`overlay_step_exact`), so such a scene pays nothing for this decision. One templated walk moved the inlined body out of line and gave the gain back. `Kept::Node`'s size is held by a `static_assert`, since every walk strides it.

### D20: a frame's records live in one block

What a frame writes for each shape (its changed records, their generated paths, the gradient or picture that paints each, the overlay steps' orders) goes into one block, bumped from front to back, which the description pins and which goes back whole to the worker that made it when the last holder lets go (`frame_block.h`). Why: a frame of 950 changing shapes made about 10 small allocations a shape on one thread and freed them on another. On `raindrop` that was 40% of a described frame's CPU time, most of it the cold memory each piece came back as and not the allocator's own work.

- **Nothing kept holds a frame's block.** The first later frame that keeps a record moves it, with its generated path, to memory of its own, where it stays for as long as it is kept. The worker holds its last frame's block until its next frame is written, since the move reads it, but not one without a 2D record. A record says whose memory it is in by that frame's serial, and one in an older block (its node was hidden since) counts as not written. A memo's outputs, the generation's, a stop list and a blurred picture are never in a block: what shares one holds it, and is destroyed when the block is let go.
- **A pointer into a block holds nothing** (`holds_nothing`, `description.h`). So a consumer that wants a record's path or paint past its description copies what it points at (`Path32`, whose copy owns its arrays, `Gradient`, `PictureUse`): a copy of the `Draw2` alone is not enough.
- **What a frame makes once, or once a step, stays on the heap:** its view, its 3D section with the light, a step's groups. Those are a few allocations whatever the frame shows. The 3D draws a frame writes for itself are in the block (`D21`).
- **The bound.** Blocks held by frames and blocks kept for reuse are counted apart (`WorkerCounts::blocks`). A worker keeps 8 spare blocks and 64 MB at most, the last let go first, and a block four times too large for its last two frames is made again smaller. Blocks belong to the worker and not to the scene, so taking one writes no line another worker writes (`D7`).
- **A step's paths are hashed together** (`path_hasher.h`): a path in the block, and a draw that names it, has no hash until the step's walk ends. Then all of them are made side by side, before the leaves, which hold them. BLAKE3's many-input routine takes every block of a path but the last. Nothing reads a hash in between: what a step keeps or takes from the step before was finished then.
- **The address sanitizer** sees what no frame has taken as out of bounds, so the corpus under `unit-sanitize` finds a read past a frame's life.
- **Refused:** a pool of records, each reused with its arrays (it keeps a count and a visit per record when a frame is let go, and scatters a frame's records over memory); a block that kept records pin (one record that holds still would hold every other record of its frame).

### D21: 3D objects stand in runs that frames share

A `Draw3` held its matrix relative to the camera's place, so a moving camera changed the record of every object that stands still, and each frame wrote and hashed all of them again: 11 ms of a thread for 16,000 still objects. Now **a draw holds its place in the world** (the matrix without its translation in binary32, the translation in binary64: `Pose`) **and the scene holds the camera's position once** (`Scene3::origin`), **and still objects stand in runs that every frame shares** (`Run3`). `seen_from` is the only definition of the view-relative matrix, and gives production's floats bit for bit.

- **What a run is follows from the package alone** (`Parts3`): the 3D objects in node order are cut into parts once, at open, and every frame has the same borders, which is what lets frames share. A run is what shows of a part.
  - At least 4 objects in a row of which nothing ever varies are a part, of any length.
  - All others go together in order, at most 32 to a part. A frame in which one of them moves writes its whole part, and still and moving objects that alternate do not make a run an object. Timed on 16,000 objects: parts of 4, 8, 16 and 32 describe the same fields alike, so the longest is taken, which leaves readers the fewest runs; 8 or 16 still objects as the shortest stretch cost a field in which one in ten moves 2 to 3 times more.
- **No hash of a frame tells the borders.** They follow from what varies anywhere in the package, and a frame's key may not (the root spec's frame key rule: a late animation re-keys no earlier frame). So the 3D section hashes its draws as one flat list, `C` below, whose cuts follow from the draws' own hashes. A run keeps its draws' hashes and, of a shared one, the pieces of the list that lie whole in it, so 16,000 still objects cost a frame about 125 hashes to read and not 16,000. A key case holds it: an object that begins to move late, and one that shows late, among 90.
- **When a part can change** is found once, at open, by following every step its objects' records read to that step's own changes (`presence.cpp`, step 5; changes, not epochs, since an epoch also ends where something else begins to move). Over a stretch of time in which nothing of it changes, every frame has the same run. So an object that has come to rest costs what a still one does.
  - Where the changes are too many to follow, or presence is off, the frame writes the part itself. That costs time and changes nothing else.
- **Who holds a run.** The generation keeps each part's last stretch (`Shared3`): the first worker that needs it makes it and the others wait. A worker keeps the last it had of each part behind a count of its own, so a frame that has the same stretch as the worker's last one writes no line another worker writes (`D7`). A frame's own run is in its block.
  - A worker that jumps between two stretches of a part makes the run again each time, at the price of a frame's own; one stretch a part is what is kept.
- **What the moving camera decides stays out of a shared run.** A thing that shuts a space in (`Surface.closed`) is drawn from both sides while the camera is in it. A frame asks that of the shared run's closed draws once its steps are taken, by the boxes round them, and only where one holds the camera shows a copy of the run with those draws changed (`Writer::seen_run3`). The generation and each worker keep the last copy, so a film inside a ball round everything makes one.
- **`Run3` says what a reader would otherwise walk the draws for** (its counts, meshes, whether one casts, is lit, is display-referred, is a formula, is coloured by value, its steps, its reach). `reach` lets the frame's check for finite matrices pass a whole run by one comparison.
- **A frame's own draws are hashed side by side** (`path_hasher.h`), as its paths are: a draw's preimage is whole 64-byte blocks, so the many-input routine takes all of it.
- **Refused:** a moving object as a run of its own (16,000 runs of one draw where still and moving ones alternate, each with a hash, an owner and a place in the reader's loop); the runs' hashes in the frame's hash, though simpler (an edit that moves a border would re-key every frame that shows its objects); `L2` over the draws, whose groups are by position (all 16,000 hashes read in every frame, or kept from the frame before).
- **Kept possible:** a node that is a field of copies (columns of places) is one more kind of run.

### D22: a value that reads the time changes only where it moves

The rule took any value with a Time leaf as changing at every instant. Authors write their timing as such values: a table over the scene's time (`X.sampled(table, X.time())`), a clamped ramp of it (`X.minimum(X.maximum((t - a) / rise, 0), 1)`), a comparison with it (`X.where(t < a, 0, 1)`). Most of the time each of these stands still. In `saddle`, a shot by an author new to the library, 494 of 4,500 objects a frame stood in shared runs, though three of the land's four quarters move for 10 s of 58 and the fourth never does. In `reading_room` 6% of the parts did, and 6,170 steps ran a frame.

- **The rule** (`time_changes.h`) gives, for an expression, the stretches of time over which its value holds, bit for bit, by the evaluator's own arithmetic:
  - **A table** holds where its samples are equal: `v + f * 0`. The way from one sample to the next is a change, since a read interpolates.
  - **The lesser or larger of the time and a number** holds where the time is strictly beyond the number.
  - **A comparison** holds on either side of one instant.
  - **A choice** holds, within a stretch of its condition, where the branch it takes there holds.
  - **Anything else** holds where all its operands do, and the time itself never does.
- **A reader's clock is its own.** For a table, a clamp or a comparison, the time may come through sums, differences, products and quotients with constants, and through other clamps. Each rounds monotonely, so the end of a stretch is found by a search that runs the reader's own arithmetic, to the Flick. One table with several clocks has an answer for each.
- **Zeros of either sign are one sample inside a table's domain,** where the value is 0, and not at its two ends, where a sample is given as it is. Tables have them: a depth times 0 is -0.
- **A stretch counts from 4 frames on,** and a value keeps its 256 longest, so one that differs in every frame costs one interval.
- **Not for a formula's surface whose record holds the time.** The GPU puts that time into the formula in binary32. A run that frames share would hold one frame's time, and a clamp or a comparison turns there at another instant than in binary64. What a formula reads of a table at one place for the whole surface is a value worked out here (`KernelInfo::values`, #906), and a surface that takes the time only so follows the rule. The others need a record of what the formula takes of the time in place of the time, as `Program::split` (`c3/curves`) gives for curves.
- **Not followed:** `X.mod` and `X.floor` of the time (they count as changing at every instant), a product with a factor of 0 (`fade * flicker`, whose sign of zero may change), and a ramp or comparison of a tracker's value, which holds only where the tracker does. The last is the form 2D authors use most. What it would take is a step whose dependents rerun only if its value came out different; its gain is unmeasured.
- A visibility of these forms is still taken as shown at all times where presence asks (`#745`): its objects are looked at, and their records are not made again. `c3/curves` finds an expression of the time by halving (04a92b63e), for what a 2D frame reads.

### D23: when what some nodes draw stays as it is

A picture of a card, or of a run of overlay draws that stand still, serves many frames if it is made once, and is a waste if it is made for one. Who chooses must know how long the content stands, for a list of nodes and the node in whose space they are drawn, and the choice must be the frame's own function.

- **Followed, not compared** (`still.h`). The content's changes are those of every step its draws are computed from, found by `Varies`' rules followed downwards, once for a content. A frame's answer is then a search in a short list.
- **The space's own place is no change,** nor is what is above it: a card that flies holds its content. What the content takes from the scene does count: a read of a place there, and a curve's scale, by which it is sampled.
- **An answer looks a fixed number of frames to either side.** An edit farther off changes no word of a frame's key. All frames of a still stretch are told more than `reach` frames, or none is, so a choice by that length does not change within a stretch, and frames that were equal stay so.

### D24: what a card shows is one object for as long as it stands

A card's draws are in the card's own space, so a card that flies or turns shows the same ones, and one that stands does so in every frame. Each frame wrote, hashed and checked them again: 7.0 ms of a thread for 1,024 standing cards of 14 glyphs and a panel, of which all but 0.47 were that.

- **The content is made once a stretch and shared,** by the same means as a run of 3D objects (`Writer::shared`, `D21`): the generation keeps each card's last stretch, the first worker that needs it makes it while the others wait, and a worker keeps the last it had. A frame points to the object, whose hash is in it. Whoever reads a frame's cards can keep what it makes of one by the object, and by its `hash` across generations.
- **A frame reads a card at one instant,** as its shutter opens (`Writer::tier1_opening`), so it takes the shared content where that instant lies in a stretch, also where the content begins to change before the shutter closes.
- **When a content can change** comes from `D23`'s finder, once a card at open (`card_times`), and kept layers read the same list. The card's plane is not part of it, nor is what is above the card. Past a number of steps and of changes the finder gives up and calls a content changing at every instant, as `D21`'s search does.
- **The finder's answer is all that a shared content rests on.** Whatever the evaluator newly computes a 2D draw from must be followed in `StillFinder::follow`; a gap there is a card that shows an earlier frame. Three were found when the fiftieth came together: the place of a picture used as paint, a skew above a curve, a switch between curves. `SceneStill.RandomCardsHoldOverTheirStretches` holds random cards to the oracle, and a new input belongs in it.
- **Not shared:** a content that has an unresolved curve or a number that is not finite. The frame then writes it itself and refuses as before.
- **What a frame still does for a card that stands:** its plane relative to the camera's place, and its leaf hash: 0.43 µs a card. A card that held its place in the world and stood in a run (`D21`'s form) would lose that too. It is at most 0.45 ms at 1,024 cards and changes the record that every reader of cards takes, so it waits until a scene shows it.

### D25: a curve that moves is cut once for eight frames

A plotted curve is drawn as cubics whose ends are chosen by intervals, so that each cubic is shown to be within the tolerance of the curve. For a curve that moves they were asked anew at every instant: 0.035 to 0.07 ms a curve, against 0.012 to 0.02 for its points. Yet from one frame to the next the ends hardly move.

- **The cuts are made for a box of values** (`cut_curve`): for all that the curve's expressions read between the two ends of a run of frames. Each chord and each cubic is within the tolerance at every value in the box. A frame then evaluates points and slopes at the same parameters (`draw_cuts`), each apart from the others.
- **The box is what the reads are at the run's two ends.** Nothing says that a value stays between them, so each instant looks whether its own do. One that lies outside is cut for itself, as before.
- **A run says nothing of a frame but what follows from the clips in force at it** (`ReadsAhead`). It is counted from when those became the ones they are, ends before the first of them does, and is evaluated with them alone at both ends. A layout's pose counts as a clip that is held, and its travel as one that runs. Two things rest on it: a frame compiled alone, whose package has no other clip, has the film's frame key; and frames keep their keys when what comes before them grows by some frames, so an edited film encodes only what changed. Runs counted from the film's first frame gave neither (`C3`'s read: 4 of 5 chunks encoded again after an edit of the first play, against 1).
- **A rest is cut for itself.** An instant that reads the bits of either end is one where the curve may have stood before the run or may stand after it. So a curve has one path for as long as it rests, wherever the rest begins, and what is kept by content (`D23`, a kept layer, an outline) stays kept. What a choice does not take says nothing of that, here as in `D22`: a curve that a comparison of the time holds stands, though the way it is not on yet changes in every frame.
- **A path is then a function of the values** that the curve reads and of the box, and both are in the memo's key. Any worker makes the same cuts. The scene keeps them for all: of each curve the runs used last, as many as there are workers and eight more, since the workers of a plan are each in a run of their own. Curves with the same reads take them at a run's ends once between them.
- **Runs of time, and not cells of values.** A path that follows from the values alone would be simpler to keep. But a grid needs a cell size for each read of each formula, and a curve with several reads crosses its cells at different times, so it would be cut anew about as often as it has moving reads in eight frames. The two ends of a run give the size as it is needed.
- **Eight frames.** A longer run has a wider box and so more cubics, and each costs about 0.65 µs in every frame that draws it: 3 to 6% more at 8 frames, 5 to 11% at 16, 16 to 25% at 32. At 8 a frame's share of the cuts is under 0.01 ms a curve.
- **Not cut so:** a curve drawn as lines (under a warp, or dashed), one that reads a box of another node, how a layer is seen, or a value baked later, one with a pole, a jump, a corner or a root's end that moves or with a stretch that does not resolve, one with a power whose exponent moves, and one whose box takes more than 1.5 times the pieces that a value in it does. Nor is an instant at which the curve goes on through a jump that other values in the box have. Each is cut at every instant, as before.
- **A curve whose formula takes the scene's time itself** has no clip to count from. `time_changes.h` (`D22`), which the evaluator now holds, says when what the formula makes of the time goes on and when it holds, and its runs are counted from there as well. So one that starts at a moment (`max(time - start, 0)`) is cut as it was when that moment comes later. A formula of `time - start` with no such clamp or comparison, or one that reads a property which takes the time itself, is counted from the film's first frame, and an edit that moves it by a number of frames not divisible by eight can give its moving frames other keys.
- **The two moments of a blurred frame** (`moments.h`) go together point by point only where the outline has the same pieces at both, and a curve cut anew at each seldom had. Both now lie in one run, since runs begin with a frame. So a frame of moving curves whose blur is asked for by an angle (or is the film's own, in a shot with 3D) is described twice, where it was described twice and then eight times. A fixed number of steps (`--shutter-steps 8`) is described at each step, as before.

Milliseconds a frame on one thread of a busy Linux build host, 1080p (`perf/workloads/counts/scenes.py curves:N`, at 39c1667a4), the blur by an angle:

| Moving curves | describing, before | now | with an angle's blur, before | now | outlining and laying out |
|---|---:|---:|---:|---:|---:|
| 16 | 1.9 | 1.0 | 16.7 | 2.6 | 0.9 |
| 64 | 4.6 | 2.8 | 43 | 7.3 | 2.4 |
| 256 | 15.3 | 10.2 | 144 | 29.5 | 9.2 |

On `palladion-l4`, at ec6976fa4 against its base (2026-12-25, `ladder.py`, two turns each, the clock not held; the blur here is eight fixed steps):

| Moving curves, steps | whole video, before | now | describing, one thread, before | now | GPU |
|---|---:|---:|---:|---:|---:|
| 16, 1 | 2.74 | 2.44 | 2.7 | 1.0 | 0.4 |
| 64, 1 | 2.87 | 2.72 | 6.6 | 3.0 | 0.6 |
| 256, 1 | 9.2 | 7.9 | 21.7 | 11.9 | 1.2 |
| 16, 8 | 9.0 | 6.4 | 21.3 | 8.0 | 2.6 |
| 64, 8 | 13.5 | 9.5 | 54 | 23.7 | 4.9 |
| 256, 8 | 58.7 | 40.7 | 175 | 94 | 10.2 |

At 256 the processors hold the rate, sharp and blurred. The video lies above the frame loop's own 4.7 and 23.4 ms at 256. By the code that is no second description: the draw takes the one that the plan made (`plan_ahead.h`). But a thread plans 24 frames one after another, so 120 frames keep 5 threads busy, and no chunk is ready before 24 descriptions. A longer video tells whether that is all of it.

A curve at rest costs about 0.1 µs a frame more, to learn that it rests: some 3% of describing `orbits`, whose 240 curves are played from tables.

### D26: a formula's arithmetic in binary32 is one text

A curve that a kernel makes must have the points that the processor would give it: blurs, cards and lint read them there, and the 2D function has an executor on each side. Metal has no binary64, and each driver's `sin` ends in its own bits.

- **One text is compiled as C++ and as Slang** (`shaders/formula/palladion/formula/f32.h`; `steps.h` has each operation's value and slope by the table's rules). It rests on what every GPU rounds as IEEE says: `+ - *`, comparisons, whole numbers and bits. A quotient and a root are the device's own, put right by an integer remainder. `LineProgram::knots_f32` is the processor's side.
- **A number of at most 2^-126 in size is 0** wherever an operation may leave one, since some GPUs make 0 of a denormal and some keep it. That is the flush that the table's bound counts with. A first form made 0 of everything below 2^-100, and a quotient of two bells was then no number far out, where the bound was small.
- **It lies within the operation table's own bound** on an evaluation in binary32 (`f32_bound`) wherever there is one, or within 2^-100 of that: at 2.7 million points of 4,000 random graphs, in value and in slope. So one criterion says which curves a kernel may take, the bound at their points, and no function has a range of its own to look after. An operation that the text doesn't have refuses its line (`f32_has_step`), and `atan2` of a -0 and a negative number has a bound that no curve passes, since a zero has no sign here.
- **A library of such kernels is `AS_WRITTEN`,** a new option of the shader tool. `NO_CONTRACT` sets its marks after Slang's optimizer has merged constants: `(1 - (1 - x)) - x` was 0 by then, on every device alike. The option keeps the optimizer to the source as well.

**It costs no picture.** Every moving curve of five shots and two sheets of curves, in every frame, against binary64 (the farthest point, in units of the scene; a unit is 270 pixels at 4K):

| Shot | curves × frames | off by at most | across the curve | rounding a point to binary32, as today |
|---|---:|---:|---:|---:|
| `fourier` | 30,051 | 7.5e-6 | 3.0e-6 | 5.3e-7 |
| `ivt` | 30,949 | 2.4e-6 | 1.4e-6 | 2.6e-7 |
| `orbits` | 38,713 | 5.9e-6 | 1.1e-6 | 9.5e-7 |
| `rotation`, `vector_spaces` | 5,788 | 3.5e-6 | 1.3e-6 | 4.9e-7 |
| 256 and 64 curves of one formula | 230,080 | 2.0e-6 | 2.0e-6 | 2.6e-7 |

That is 0.002 of a pixel at 4K at most.

**It costs no time that counts.** Picoseconds for one evaluation, where the GPU has many to make (`Formula.Cost`, others beside it):

| | product | quotient | root | sine and cosine | `exp` | `log` | `pow` | `atan2` | `mod` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| L4 | 0.4 | 10 | 10 | 4 | 3 | 3 | 18 | 15 | 10–23 |
| M2 Pro | 0 | 39 | 36 | 18 | 13 | 13 | 91 | 61 | 45 |

A curve of 100 points whose formula has four sines and a quotient is 3 ns on an L4, so 10,000 of them are 0.03 ms.

**Compared word for word** (`pld_formula_gpu_test`, the job `formula-words`): every function at every float on the M2 Pro, one float in 251 on an L4 and on Mesa's software driver, and on all three the functions of two, every step and the read of a table at two million random operands.

### D27: the smooth sides of a stroke are cut by the front passes

Outlining was 8.3 of the 10.3 ms that laying out 256 moving curves cost a thread. An outline now says of each smooth side which cubic it lies beside, half the width and in how many equal steps to cut it (`curve::Stroker::sides`); the kernels make the chords, and the CPU executor makes the same ones from the same text (`coverage2d/stroke_sides.h`). The rule itself is in the 2D function's spec, *Strokes*.

- **No pass of its own and no outline in GPU memory.** The front passes cut curves into chords already, so a side is one more kind of verb there. A formula's kernel then has cubics to write, and nothing of strokes.
- **The inner ends are made after the draw's last map.** Made before it, they are rounded where the zoom magnifies them: an edge is off by 0.06 px at a zoom of 300 and 0.2 px at 1,000, for a tolerance of 0.025. Made after it, from the curve's points and what rounding those left out, they lie within 0.007 px of the path's own curve at zooms up to 10,000. The words have those rests only far from the origin or far into a zoom, and a piece longer than 2^19 tolerances is halved, so that a bit of a very large curve is as exact as a small one. Taking the parts of a whole cubic after the map was tried in their place: exact for small curves, off by tenths of a px on large ones.
- **What the ends were rounded by is in every bound.** The first and the last end of a side are finished points of the outline, so a zoom moves them off the side by more than the tolerance.
- **The number of steps is found on the host,** in the outline's own space, and holds at any map the outline is kept for. So the kernels take no root for it, and the bounds know it exactly.
- **What has no smooth side stays with the stroker:** joins, caps, cusps, bends about as tight as half the width, and strokes whose width varies.
- **The oracle has its own copy of the formula** (`tests/stroke_lists.h`), so that one mistake in the shared text shows.
- **On Metal** the front passes draw too (the 54th). Their bytes are the CPU executor's on the M2 Pro (the fifty-fifth's round, 362 frames): `pld_coverage2d_bin_gpu_test` (`Front.Fixtures`) and `pld-n5-compose` (`*EveryPixel*`, `*TheFrontPasses*`, `*ListsDrawnInParts*`, `*WhatCannotBeSeen*`, `*ChunksOfAnyLength*`), under Metal's API checks. Under its shader checks Metal refuses two of the pipelines, so the first of the battery's two passes fails there and says nothing of the bytes.
- **Two prices on a Mac were too low for sides.** Timed on the M2 Pro (2026-12-30, 25 laps, 1080p and 4K: 16, 64 and 256 moving curves, 1,024 shapes, 64 labels), `BinCurves` is priced at 4.5 times its median and more, `BinCount` and `BinPlace` at 2.6 and more while everything is drawn. With what is hidden left out, 256 curves had them at 1.5 and 1.2 times: a chord costs more there, up to 1.34 and 1.84 ns. #1282, a draft for a landing after the pause, raises their figures by 0.8 and 1.6 ns a chord, so that every frame measured lies at 2.05 times or more. The longest of them took 0.54 ms, so nothing was near a limit. The knot of 15,000 points was refused by the front passes on another kernel's price (39 ms for `FineAny`) and tells nothing of these three.
  - `FineOne`, not of `N1`, is under twice its median too: 1.10 to 1.86 times in nine of the twenty (256 curves at 4K: 23.7 ms in six dispatches priced 43.9). That is for `N5`'s refit of the table; the front passes' own limit stays at 25 ms a dispatch until then.

One thread of a Linux build host, 1080p, ms a frame:

| | laying out, before | now | the CPU executor's whole frame, before | now |
|---|---:|---:|---:|---:|
| 16 moving curves | 1.05 | 0.28 | 17.7 | 13.0 |
| 256 moving curves | 11.5 | 2.4 | 153 | 106 |
| `fourier` | 0.19 | 0.15 | 1.6 | 1.3 |
| `illustration` | 0.69 | 0.70 | 32.3 | 32.2 |

Where the walk leaves out what is hidden (`seen.h`), it makes the chords too, so it gains less: 26.1 to 17.7 ms at 256 curves, and `illustration` went from 4.1 to 4.5.

### D28: a thing's place and its paint change apart

A shader takes its numbers at each instant of the shutter, so a frame in which nothing goes anywhere can still look different at every step. `Run3::steps` counts what is different at all; `Run3::places` counts places and shapes alone, and `placing_steps` is that of the whole frame, the camera with it. What is found of a surface goes by the second: records kept on the card, and in plain steps the surfaces of a view, which every step then shares. What light arrives at them is shared too where the light holds. Each step still shades with its own numbers, so an overlay meets each instant's colour and never their mean. Neither number is in a hash.

A relief of 980,000 triangles and 60 rocks under one sun with shadows, all of it in one material whose number follows time (GPU ms a frame, median of four runs on an L4 that had other work beside it in part; the pictures are the same bytes):

| | before | after |
|---|---:|---:|
| 8 plain steps, 1080p | 47.4 | 16.8 |
| the same with light from all round | 95.2 | 57.2 |
| 8 plain steps, 4K | 135 | 58.6 |
| the number held | 8.8 | 8.5 |
| a film's two views | 14.4 | 14.5 |

A frame's memory at 4K goes from 3.6 to 2.4 GB. With light from all round most of the rest is what surfaces mirror, which reads what the shaders made.

The scene is `perf/workloads/still_paint/scene.py`, timed by `pld-frame-stages rate`. On the fifty-fifth (`c57196f986`, 2026-12-29, an L4 shared with other jobs) with the change and without it: 8 plain steps at 1080p 50.4 to 18.8 ms, two runs of each within 0.2, and the same bytes in six cases.

**A number can take a thing away.** What is found once holds only while nothing but paint follows the numbers. A copy is not drawn where a number that its shader needs is infinite or missing. Its own numbers are read once a frame, so it is there at every step or at none. Once they are read at every step (`Copied::numbers`, `visual/copy-time`) they count into `places`, unless the shader may be told anything: every row can be there and a formula still divide by zero at one step, which only the device knows.

## Contracts (`NX1`, `NX2`, `NX9`)

Read by `N3`, `N4`, `N5`, `C2`, `C4` and `C5`. A change to one is an epoch change and goes through the composite's writer.

**Records (`NX1`).** The records (`Path32`, `GeometryRef`, `Draw2`, `Draw3`, `Run3`, `Card`, `View`, `Scene3`, `OverlayStep`, `FrameDescription`) and their fields are in `description.h`. A description is a `FrameSnapshot` field for field, with five differences: a draw's geometry is a reference by content hash; every section carries its hash, a run of 3D draws its own and its draws', and a `Draw2` stores none; entity ids sit beside the records and enter no hash; a draw in view factors its transform and stroke width into the step's header and its own `placement` and `width_in_view`, which only `compose.h` puts back together (`D18`); and a 3D draw holds its place in the world, in a run, and `seen_from` gives its matrix as the camera has it (`D21`). The snapshot's one-encoding rules hold of it: a per-step vector has one entry or the preset's count, a value a frame cannot show holds its one value, and a draw that cannot show is absent, but for a stroke in view that fails `composed_shows`, which every consumer skips.

**Sections.** The view; the 3D scene; one content section per in-world card; one overlay section per shutter step. A boundary is semantic, never a grouping the engine chose. Overlay steps collapse to one exactly when their hashes are all equal. A `C2` isolated group enters as a leaf of its own kind in the list that holds it, under a new domain string, and a later record kind the same way.

**An overlay step's order is not its own.** `OverlayStep::draws` is a span over an order that the step's blocks or the frame's block hold; steps that differ only by the camera share one, and a resident overlay's is shared with every frame. Hold the `FrameDescription` until its frame completes, and read sections, spans and draw pointers only while it is held: the resident records a step points into, and those written for the frame, are pinned by the description alone (its generation, its block: `D20`), so keeping a step, a record or a path, even by `shared_ptr`, does not keep them alive. A step copied out of a description owns nothing, and a cache over steps is keyed by hash value and never by address.

**The cards.** `Card::content` is shared by every frame of a stretch over which it stands (`D24`): it is never written once a frame has it, it lives as long as whoever points to it, and its `hash` names it.

**The 3D draws.** `Scene3::runs` in order, each with its first draw's number; `each_draw` for whoever wants them all. A number is a frame's own, since a draw that does not show is in no run; what must hold from frame to frame names a draw by its run and its place there. What a reader makes of a run's look is kept by its `hash`, and what it makes of the entity ids by its `serial`, never by its address. A shared run lives as long as whoever points to it, and a frame's own (`serial` 0) as long as its description.

**Hashes (`NX2`).** BLAKE3-256. `H(domain, parts…)` hashes the domain string behind its length as 8 little-endian bytes, then the parts in order: `u8`; `u32` and `u64` little-endian; `f32` and `f64` by their bytes, nothing normalised; an enum or a bool as `u8`; a hash as its 32 bytes; `opt(x)` a presence byte and then `x`; `vec(x)` a `u64` count and then the elements. The encoder is public (`encoder.h`), so nobody writes a second one. **A domain string never changes meaning: a hash whose form changes takes a new string.** Goldens fix each one.

- `L2(domain, leaves)`, for a list that grows with the scene, is `H(domain, u64 leaf count, vec(group hash))`. The leaves are cut into groups of 512 by position, and a group's hash is `H("palladion.scene.leaf-group.v1", vec(leaf))`. It is a function of the list alone: what can vary, what is resident and which worker made it never enter, or an edit that makes a constant node vary would re-key every frame.
- `C(domain, leaves)`, for a list put together from stretches that are made apart, is `H(domain, u64 leaf count, vec(piece hash))`. The list is cut after every leaf whose first byte's low seven bits are zero, one in 128 by chance, and a piece's hash is `H("palladion.scene.leaf-piece.v1", its leaves one after another)`. It is a function of the list alone, as `L2` is, and a stretch can keep the pieces that lie whole in it.
- `Q(records)`, for a `Draw2` list, takes the records four at a time by position. A leaf is BLAKE3's keyed hash, under the key `BLAKE3("palladion.scene.draw2-leaf4.v1")`, of a `u32` record count, then per record a `u32` byte length and its encoding, then zeros to whole 64-byte blocks. A consumer that hashes a set of records of its own uses the same framing.

| Name | Definition (`hashes.h` and `leaf4.h` give each record's parts in order) |
|---|---|
| a `Path32` | `H("palladion.scene.path32.v1", verbs, points)` |
| one `Draw2` | `H("palladion.scene.draw2.v2", its encoding)`: a function a consumer may call, stored nowhere |
| a `Draw3` | `H("palladion.scene.draw3.v2", …)`, zeros to whole 64-byte blocks; a mesh contributes its hash alone |
| a run of 3D draws | `H("palladion.scene.run3.v1", vec(Draw3 hash))`: for whoever keeps what it makes of one; no section holds it |
| a card's content | `L2("palladion.scene.card-content.v3", Q(its records in paint order))` |
| a `Card` | `H("palladion.scene.card.v1", planes, domain, content)`, and `u8 1` after them where it is told still (kept layers) |
| the view section | `H("palladion.scene.view.v1", …)` |
| the 3D section | `H("palladion.scene.scene3.v3", lights, environment, origin, C("palladion.scene.draw3-list.v2", Draw3 hashes), L2("palladion.scene.card-list.v1", Card hashes))` |
| an overlay step | `H("palladion.scene.overlay-step.v3", opt(header), list)`, `list = L2("palladion.scene.draw2-list.v1", Q(its records in paint order))`; both are exposed, so shutter steps that differ only by the camera have equal `list` |
| `sections_digest` | `H("palladion.scene.sections.v1", view, 3D, vec(overlay step))` |

Retired and never reused: `draw2.v1`, `draw3.v1`, `draw3-list.v1`, `card-content.v1` and `.v2`, `scene3.v1` and `.v2`, `overlay-step.v1` and `.v2`.

**What `N3` gets.** `N1` defines no function called a frame key. It exposes every section's kind and hash and `sections_digest`, which is injective on the section list; `N3`'s frame key is its graph's Merkle hash over those. `pld_scene_key_contract` is a library of key cases that take the key as a function from a description to a hash, and `N3`'s tests link it with theirs. `scene3_steps` selects the 3D side's shutter steps and is no count of distinct values: 1 when every per-step vector of the view and the 3D section holds one step, otherwise the preset's count. Each such vector (the camera's steps, each model, each card's plane, each kernel's `params` in slices of `leaf_count`) collapses on its own, by bits, to one entry only when all its entries are equal. A partly repeated sequence is never deduplicated, since a consumer indexes it by shutter step.

**Interfaces other children read.** An opened scene is safe to share between any number of workers and is immutable but for the once-realized slots of `D7`. A worker is used by one thread. `describe(frame, shutter steps)` is a pure function of the opened scene and its two arguments, whatever any worker did before. A description is immutable. The opened scene answers whether nothing can vary between two frames, so a run of identical frames is found without describing them. An evaluated scene at an instant is a query on the opened scene's evaluator and never a worker's scene. Every cache has a bound, a control that empties it, and counters.

**Residency (`NX9`, `N4`'s).** `N1`'s half is that a description names every geometry by its content hash and pins what it references until it is released (`D7`, `D8`). The map from a hash to a place on the GPU, the upload and the eviction are `N4`'s.

## Architectural Notes / Pitfalls (advisory)

- The view, the lamps and the cards are relative to the camera's position at step 0, so a 3D camera's translation changes all of them; a 3D draw's record holds none of it (`D21`).
- Link layout alone moves these paths by up to 30% between links of one source. Compare two heads by the report's `M4` protocol.
- On arm64 a sum of per-step clock pairs is no time: the tick is 41.67 ns. Take a clock pair around the whole loop.

## Acceptance & Verification

After a change to `cpp/scene/` or to a mirrored region:

- `ctest --preset release -R pld_scene`, with the self-check on, passes; the tripwire and the census are in it.
- `pld-scene verify <package> --all-modes` on `D9`'s packages exits 0 with `differing 0, refused_one_side 0, split 0, merged 0`; `pld-scene sheet <package>` exits 0, `D8`'s first two counts being right. `scene-values` runs both.
- `pld-ir keys` at 1 and 8 steps gives the same digests as before, when the change touches `cpp/eval/` and is meant to move no key.
- `doperpowers:review-code` at `high` over the range, briefed with this file: a wrong key serves a stale frame with no error.

`--all-modes` is ten runs. Six on one worker: 1 and 8 shutter steps, each in order, shuffled and at random access. Four variants: 8 steps at random access on 4 threads with every memo capped at one entry; 1 step with every step treated as varying on 3 threads; 1 step with the repeat-frame shortcut off; 8 steps in order with the memos off.

The proofs that tests cite by milestone:

- **`M1`:** every closed-form fixture goes through the bridge and back byte for byte; a walk of the snapshot's schema shows that each semantic byte changes the digest and no entity id does, so a field added to `snapshot.fbs` fails it until a record holds it.
- **`M2`, Keys:** base and edited packages (a hold, a shifted beat, a frame inserted and deleted, a solve change, a colour, a position, a late animation, ranks renumbered without reordering, a plot made to read a late tracker). The frames with a new key are the same under `sections_digest` as under `ir::frame_key`.
- **`M2`, Reads:** a reader's step is in the list to run again in every frame where its source's is, and in no other.
- **`M3`, Generators:** each memoized source's one-input fixture; the same bytes from any number of workers in any order, with the memos capped, off, or emptied between frames.
- **`M3`, Opening:** `D8`'s three counts.
- **`M3c`, Proves:** the switch at exactly 2^10 and one unit above it, each row of `D19`'s table by a fixture, and the traps.

## Known shortfalls (shipped with, logged once)

- **An in-view clipped curve can be drawn off production's position in one extreme regime:** translations near 2^31 under a view group scaled by 2^32. Production composes root to leaf, `N1` the placement first; the cut is made about production's position, and the two round apart by more than the bound. The self-check reports it, and ordinary authoring does not reach it. A clipped draw that kept a seam is already written own there. `N7`'s cut-over uses `N1`'s own composed transform for clipped in-view draws, with this case a named test; if it keeps production's transform instead, the same own-write rule for every clipped in-view draw becomes a row then.
- `Writer::refusal()` reads an unresolved curve's refusal from the step's scene and not from the kept record. It can choose only the diagnostic's code and text, never a frame.
- A moving view group that holds only curves has an all-zero mask of inexact nodes. The writer takes the walk without tests there; the worker's geometry-key path still tests each node (speed only).
- The walk with no inexact node reads the header through the tested accessor, one cold test per overlay step (speed only).

The report's "Residue" has what the comparison and the test corpus leave.

## Outcomes & Retrospective

**Closed 2026-12-22, its last row in the forty-fifth** (`C12`'s writer). Every item of `N1`'s acceptance in the below-package design (section 14) is checked below, with its evidence or a named gap and its home. Nothing remains open.

### Acceptance, as checked

| Item | Evidence | State |
|---|---|---|
| Same draws | `M2` and `M1` in the twenty-second landing (#288, `a7b712cf`); `M3` in the twenty-fifth (#334, `6cd1b090f`); `scene-values` in `premerge` since the thirty-fourth (#523, `f06983c5b`): `verify --all-modes` and `sheet` under the self-check on every SUPPORTED scene and D9's workloads, 23 of 23 passing when rehearsed in full | met |
| Keys (`NA3`) | `pld_scene_key_contract`'s cases, `M1` and `M2` (#288) | met |
| The list hash when paint order changes | `M3` (#334); four records to a leaf, `M3b` (#350, `82928bee9`), with its arm64 figures in the report's "M3b on Apple Silicon" | met |
| Opening | D8's three counts through `pld-scene sheet` and the edit-pairs case (`M3`); the opening table in `M2`'s report: every example opens in under 5 ms, so no request for incremental creation was made | met |
| Generators | `M3` (#334): the threaded and capped runs, the one-input fixtures | met |
| Reads | the cases of `c3/v1-read-varies` ported (`M2`); no copy of the scene per step, `M3d` (#462, `446633fed`) | met |
| Worker state follows what can vary | `M3`'s sparse-fixture figures, accepted by the design's writer; one scene across shutter steps, `M3d` (#462) | met |
| A described frame costs what the frame shows | #745, forty-fifth landing. On the C11 film of eleven shots (20,271 frames), one thread on `palladion-eng1`, the middle 200 frames of each shot: 0.127 ms a frame in the film against 1.102 before, and 0.080 for the same shots alone. After a worker's first frame the film costs what its shots cost. That first frame copies the scene's owned nodes, 7.4 ms in the film against 0.7 alone; `C12`'s writer accepted it. Random access over the film: 2.25 to 0.134 ms. `verify` clean in order, at random, at 8 threads and in self-check slices across the shot cuts | met |
| Reference fixtures | the bridge's round trip over both fixture libraries, `M1` (#288) | met |
| Carried from trunk | `K5.d`'s float64 inline form, `M3b` (#350); the step clip's sample read (D11), `M3` | met |
| Timed on `palladion-cpu` | `M4` (#523): slices A and B on 12 shuffled links (2026-12-16), the threads block in laps, the resident pin's curve (#524); the report's `M4` sections | met |
| Timed on the `mini` | `M4`'s `scene-values-timed` batch, gate run `20261221-213120-e4-n1-timed-3cea7ff-83795` (Progress, 2026-12-21); `M3b`'s and `M3c`'s lines before it | met. The three seeds of that run are run noise, not layouts; `orderfile.sh check` has since passed (Progress, 2026-12-22), so a later row there can take seeded links |
| Ranged geometry (4.4, `D11`) | measured instead (below): partial trims cost under 5% of describe on every package | **not built**, by `C12`'s writer's ruling |
| Redrawn geometry arrives as pool entries | correctness on today's path: `SceneRedrawSlot.AnAnimatedChoiceEqualsProductionWithTheMemosOnAndOff` (cpp/scene/tests, with `C3`'s #543), a slot through A, B, A, none, C, C, A, B and held, at 1 and 8 steps, memos on and off, every `--all-modes` mode, every frame equal to production | **deferred, gated on an emitter** (below) |

### Ranged geometry: not built

Ruled by `C12`'s writer, 2026-12-22, on an untimed count on `palladion-eng1`. No scene makes a `StepTrail`: nothing outside the SDK's tests calls `plot.trail`, and `TracedPath` is not exported. The growing strokes the videos draw are partial trims of one resource. The count covered the 21 SUPPORTED and `M4` packages and the C11 shots linearity, recap, projectile and illustration (native forms included), with `pld-scene cost --steps 1` and the writer's `geometry()` timed for trimmed nodes. On every package, partial trims cost under 5% of the describe time: linearity 3.8%, recap 2.1%, projectile 0.9 to 1.4%, illustration none, the corpus at most 4.9% (odd_sum). That is about 2 to 4 µs a frame that draws a trim.

Segments of a single-open-subpath trim equal bit for bit to the same node's previous frame are 92% on linearity, 76% on recap, 70 to 72% on projectile, and 50 to 85% in the corpus. Those are the strips a range would let `N5` keep.

One way back, with the record agreed with light-transport first: the first scene that calls `plot.trail` or an exported `TracedPath`. `N5`'s CPU executor keeping tiles and per-draw geometry between frames is not a reason: light-transport counted it (2026-12-22, 1080p), and with both kept, all strokes that grow or are trimmed cost 0.01 to 0.02 ms a frame on linearity, projectile and recap.

### The redraw carry: a gated gap

Ruled by `C12`'s writer, 2026-12-20, on `N1`'s finding. No emitter writes the carry's inputs: the SDK writes no `PathChoice` and writes every `StepClip` with `SampleMode.Mix`. `C3`'s redraw-floor plan, which asked for the carry, was superseded by the native contract on the same day. Today's `varies.cpp` is conservative and correct on such packages (the test above), so the carry buys speed only, on an input no scene produces.

- **Trigger:** the first emitter of a `PathChoice` slot or a `SampleMode::Hold` clip. `C3` flags it when it gets there.
- **Home:** `C12`, that is, whoever owns `cpp/scene` then. Also logged on the tech-debt tracker (#2).
- **Acceptance**, the design's bullet as it stood before the composite's cut (2026-12-21), verbatim:

> **Redrawn geometry arrives as pool entries (binding with `C3`; agreed 2026-12-16 between `N1`'s author, `C3` and the Phase 1 writer; `C3`'s redraw-floor plan, section 2, carries it in full).** The floor under an animation that redraws a shape on every frame is a pool of baked paths in the package, and three properties make it cheap here. A node's geometry on a frame is one pool entry, selected by that frame's instant alone (integer time to entry) in the node's local coordinates, and the selection reads no evaluated world; what a redraw's closure reads is served in the builder or refused there, so no slot is a read node. Each entry is addressed by content, so the sections digest and the frame key hash the selected entry's key, and frames that select equal entries are equal by key without reading bytes. The entry changes only on the scene's frame grid; inside a frame the shutter's steps select by the same rule, each by its own instant, and `N1` owns the node exactly on the steps where the selected key changes, with no step of it on a camera-only frame. The package guarantees deduplicated alternates (a change of index is a change of key), no track whose samples all equal its base, no empty path for a member with no points, and a path operation or a warp on a slot refused at validation. The description, the hashes and the sections digest need nothing new. What this child writes is the carry: three changes in the analysis of what varies (the stepped class taken from the clip's hold fact; a change list by key, built once and only searched by a query; the choice as a transform input for a glyph alone, so that a slot's change of entry does not mark its transform as varying), accepted on its own cases: every written property held at every shutter instant; geometry invalidated by exact key comparison at the two queried instants, clip edges and no entry included, where today every clip edge answers true; no step of the node on a camera-only frame; and a priced row of 1,000 slots changing every frame at 1 and 8 steps, with the state per node measured on it. It needs #462's per-step rule and `C3`'s hold marker on `main` first, `C3` reviews its diff against the evaluator side, and a `C3` row that edits a region the tripwire records lands with the re-recorded digests in the same landing. The second form of a redrawn plot, and the preset that picks between them, are item 7 of 4.14.

- **Residue (advisory, for whoever picks it up; settled with `C12`'s writer):**
  - *The hold fact:* read the evaluator's own `ClipEval::copies` (`scene_impl.h`, set from `step_copies`: a `Hold` sample mode, or a discrete property) in place of `varies.cpp`'s restated `StepClip && discrete` test, so the stepped class follows the evaluator by construction.
  - *The change list by key:* built once in the `Varies` constructor, per stepped clip. One walk over its samples gives each run of bit-equal samples a key id, with equal keys sharing an id across runs (alternates are deduplicated, so an index change is a key change). The base before and after the clip is a run. `clips_vary` compares the ids in force at `t0` and `t1`, clip edges and "none" included, so a seek from A to A across B answers false; a query is one binary search. Open question for `C3`: whether `N1` may read a stepped clip's samples through `step_samples`, the clip's `store` and its bake (what `step_value` reads), or calls a public sampler in `bake.h`.
  - *`Choice`:* a transform input for a Glyph that chooses only; a slot's `Choice` is a geometry input alone (`kGeometryProps`).
  - *D7:* admitting `PathChoice` to the geometry memo (`open.cpp`'s list) lands in the same commit as the change list. `geometry_key` already hashes `Choice` for a node that chooses (`worker.cpp`). `C3`'s `SceneRedrawSlot` test, run with the memos on and the self-check off, is the guard: a wrong memo hit shows as a differing frame.
  - *Tests first:* the cases A, A, B, none, A; an unchanged edge; a seek from A to A across B. Also: records made equal to key changes, with adoption counted per case and fewer under a moving parent; no step of the node on a camera-only frame; every written property held at every shutter instant. The priced row of 1,000 slots at 1 and 8 steps is timed on `palladion-cpu`.

### Deferred, with an owner

- **The carry**, above (`C12`).
- **The ranged geometry**, not built, with its one way back (above).
- **The empty-stroke drop** (4.4's "still to add"): one predicate in `cpp/eval` that production and `N1`'s writer take in one landing, because the self-check compares their bytes. Trigger: the next change to the evaluator's draw list, after `C3`'s half. Home: `C3` with `C12`.
- **A cold contact sheet** is slower than production's on 18 of 24 packages (the report's "Opening and a cold twelve-frame sheet"). A finding with no row. Trigger: an edit loop whose first sheet waits on `N1`'s opening. Home: `C12`.
- **A worker's first frame** copies every owned node of the scene. Accepted (above). Trigger: a trace where a frame someone waits for waits on a worker's first describe. Home: `C12`.
- **Describing scenes whose groups move**, a candidate (below).
- **The `kSanitized` line** (`c12/n1-tsan-sanitized`, kept on `origin`): the scene tests' sanitizer constant. It is held by `C12`'s writer. The TSan false positives it met, from the uninstrumented typeset pool, went to the Phase 1 writer's sequential-typeset row (#547, in the thirty-sixth).
- Entry 16 of "For the composite's writer" (`cpp/ir`'s verifier) was fixed in `cpp/ir` (`kVerifierMaxTables`, the report's `M4` section). The known shortfalls above stand as logged.

### What a frame costs to describe in new authors' shots

Ten shots by authors new to the library (`perf/c11/unseen/1`), profiled one by one on the forty-eighth (2026-12-24). Processor time a frame, one worker, `palladion-eng1`; `reading_room` on `palladion-l4-spot2`; `orbits` and `fourier` over their heaviest stretches, by `c3/curves`' own rows. What an ordinary script pays for, and what became of it:

| What a script does | Shot | Before, ms | Now, ms | By |
|---|---|---:|---:|---|
| Plays values from tables over the time | `saddle` | 2.19 | 0.34 | `D21`, `D22` |
| The same, with 200 formula surfaces among thousands of reads, every one of which each surface converted | `container_port` | 1.55 | 0.42 | `D22`, a surface's own reads (#914) |
| Writes moves as ramps and appearances as comparisons with the time | `reading_room` | 1.66 | 0.93 | `D22` (#914) |
| Plays a curve's ends from tables under a zoom that never rests: 94% of the samplings gave the path of the frame before | `orbits` | 3.7 | 0.48 | the curve's values as its key (`c3/curves`) |
| Draws curves that change in every frame | `fourier` | 11.7 | 0.65 | cubics (`c3/curves`) |

A daemon's first video of a shot waits for the plan, which describes every frame before the first is drawn, so there it shows. A later video of `saddle` was no faster for a quarter of its describing: the GPU limits it. What is left:

- **Asking every step whether it varies.** A worker asks it of all steps an epoch needs, in each frame: 0.30 of 0.93 ms in `reading_room`. An index by time of when each step changes next would leave only those that do.
- **The bounds of a formula's surface**, by interval evaluation in each frame where it moves: 56% of what `container_port` still costs (a profile). No frame is drawn from them today; the self-check compares them, and a box read of the node takes them. The light from all round (`c12/n4-many-objects`) will take those of a surface that moves, so then they can be left out only in a scene without such a light.
- **Steps after a tracker's ramp or comparison** (`D22`, not followed).

### Next: moving curves by a kernel

A hundred to three hundred curves of one formula is an ordinary picture: a flow, a family of solutions, a sum that forms term by term. With `D25`, 256 that move cost a thread about 20 ms a frame. Half of these describe the curves, most of it the formula at the pieces' ends, and half outline the strokes and lay them out for the 2D passes. All of it is the same arithmetic for each curve and each piece. The owner's rule is that more things of one kind should hardly cost the processors more, so this is the next step and waits for no trigger.

**The form,** settled with the 2D nodes' lead (2026-12-24, from reading the code; nothing of it is measured):

- **The arithmetic is there, by itself (`D26`),** and costs neither picture nor time. Any reader can ask the processor for the `Path32` of a plan and its inputs. The kernel runs a `LineProgram`'s operations: a flat list, with the constants of each curve beside it. Curves are put together by their list, not by their formula: terms that are 0 at the instant are not in it, and tables are added up only where the sum can be used, so one formula has 55 operations at one read and 640 at another (`TermsThatAreZeroAtTheInstantCostNothing`). A table's first sample and length change with the reads too.
- **At a table's corner the slope is asked 2^-12 of the cubic inside it,** and not at `CurveCuts::Corner::t`, whose 2^-32 vanishes in binary32: the slope then came from the wrong side 44% of the time, and the curve lay up to 97 pixels off at 4K. So asked, it lies as near as binary64's (`C3`'s read, 82 curves with 4,031 corners, tables of 24 to 192 cells). With thousands of cells, 2^-12 of a cubic comes near the parameter's own last bit, and the side must be told to `f32_table` instead.
- **The criterion is the bound on the points, not that on the slopes.** Of 2,118 random curves drawn from binary32 knots, all 1,565 whose bound at the knots was at most a quarter of the tolerance came within .94 of it. The slope bound of a table's read allows for the segments beside it everywhere and would refuse nearly every cubic through a table.
- **A cubic's length is the difference of the cuts in binary64:** neighbouring cuts often round to the same parameter.
- **A sum over tables comes to the kernel folded.** Where a formula adds many table reads times numbers of the instant, those numbers make one table for each curve and instant, and that is the kernel's input, whoever folds it. `C3` measured an author's shot of 11 curves of 84 reads each: folded, an instant costs a curve 84 × 290 multiply-adds.
- **The plan of a curve stands for a run of 8 frames (`D25`):** the parameters of its pieces, where runs start, how each piece is reached, and for each eight pieces their box, the bound on the second difference with its sum, most and sum of roots, and the largest and least control difference along each axis, as `PathWords::Groups` has them. All come from the intervals that make the cuts. A frame brings the formula's inputs, the map and the paint.
- **A pass before the 2D passes writes the paths** into a slot of their own, in the words that those passes read; a bit in `Draw::path` says which slot. Strokes, morphs and text along a curve can share this way in. Numbers of verbs and points are known before any dispatch, so there is no counting on the GPU.
- **The bounds are promises,** and one found above its promise is a defect: they must hold for the kernel's rounded numbers. The curve's whole box costs the most when it is loose, since every tile in it takes 24 bytes and an entry whether or not the curve touches it. A tile takes 512 entries before the step is refused, so 300 curves over one plot fit and 600 do not, whoever makes them.
- **A stroke is written as its cubics,** which the front passes cut on both sides (`D27`). A corner needs a join, and a bend about as tight as half the width needs the stroker: those curves stay with the processor at first.
- **A path made so is named by its key,** the plan's hash and its inputs' bits, with its number of points beside it, as a kind of its own in `GeometryRef`. A curve at rest keeps its key across runs (`D25` has that).

`D25` keeps this possible: the cuts are flat arrays that no instant changes, points and slopes are asked at each parameter apart from the others, and everything the intervals say is said when the cuts are made. The arrays are private to `cpp/eval/`, so the groups' bounds are added when the kernel needs them.

### Candidate for the 55th: a film's still frame whose paint changes

A film looks its shutter up in two views. Where only shaders' numbers change (`D28`) the second view finds the same surfaces again: of 15.0 ms on an L4 (1080p, the scene of `D28`), about 4.2 are second surfaces, the layer under them, motion and later shadows (`visual-quality-advisor`, 2026-12-27). Two ways:

- **Two shadings of one view** and no lookup: up to those 4.2 ms, at the film's present quality.
- **All eight shadings of one view:** 16.8 ms under the sun alone, about what two views cost, and it shows every instant, where two views miss what pulses between theirs. With light from all round it is dearer (57 against about 35 ms) until mirrors are shared where the numbers leave gloss and brightness alone.

The same holds for the still tiles of a frame in which something else moves, which is the common case: of 59 films and examples that were built for it (66,392 frames, 2026-12-27; 14 more did not build there) none has a frame that is still but for its paint, and only `open_sea` moves paint at all under a still camera. So the next step is to share what is found by tile, with what incremental animation shares between steps, and not a path for still frames alone.

### Candidate: describing scenes whose groups move

On illustration every draw is a still shape under one of 14 moving groups (parallax planes, a butterfly, petals). A record holds its world position, so a changed frame reruns about 1,890 steps and rewrites about 1,490 of 2,217 records: 0.5 ms warm on `palladion-eng1`, 4.35 on a loaded L4 host. The count costs, not the state's size (the art replicated, every plane moving, `palladion-eng1`):

| State a worker | 1.8 MB | 5.4 MB | 22 MB | 87 MB |
|---|---|---|---|---|
| ns a draw | 147 | 171 | 235 | 290–370 |

- **Option 1, first:** carry a moving group's transform as `D19` carries the camera's, keeping the records under it: 5 to 10 times faster on illustration. It changes the description's contract, every 2D frame key and `N5`'s front.
- **Option 2:** re-base a record whose ancestors alone moved, in `cpp/scene`, hashes unchanged: about 1.5 to 2 times.

**Trigger:** a film whose rate follows its CPU time. None does today: on `palladion-l4`, illustration at 1080p runs at 962 fps on 9.4 ms of CPU a frame, and cutting `N5`'s part to 7.0 ms gave 974.

### Retrospective

- **What worked.**
  - Running the present evaluator's steps and mirroring by hand only three things, watched by a tripwire of region digests. Every evaluator change on trunk reached `N1` by linking, and the tripwire named the few that needed a read (#496, #506, #543).
  - Production's snapshot as the oracle under a self-check in every mode. It caught every wrong memo hit as a differing frame, not as a timing anomaly.
  - Counting work untimed before timing it: page faults, shared reference writes by a hardware breakpoint, and records written against adopted. That located the resident pin's contention and #506's page zeroing, so their timed rows confirmed a cause instead of searching for one.
- **What cost the most.**
  - Link layout. It moved these paths by up to 30% across links of one source, which exceeded most changes being judged. `M3c` and `M3d` were retimed several times before the 12-seed shuffled-link protocol made verdicts stable.
  - Shared hosts. Syncs from the wrong checkout, builds outside the shared lock, a broken shared compiler cache, and a reboot that lost detached runs each cost a rerun.
- **Lessons for the rows still running.**
  - Measure the layout spread before judging any CPU delta under about 5%, and judge on per-seed ratios.
  - Call a figure recurring only with a one-frame run beside the many-frame one.
  - For a numeric rule, state the domain of inputs that can be drawn before review. A review then stops at the domain's edge, not one magnitude further out each round.
  - Run `tools/on` only from the row's own worktree.
  - Stop a locked job by its child, not by its `flock` parent: the lock goes with the parent and the child runs on unlocked.

## For the composite's writer

Entries 1 to 13 are applied in the composite and the interface ledger, and entry 14 is closed (`scene/` is in `CLAUDE.md`'s layout). Two are cited by code and other documents:

15. **A scene that owns a subset of nodes.** `StepScene`, in `cpp/eval/src/scene_impl.h`, is the private view that the evaluator's step functions take: a read-only base every scene shares, the owned nodes, and an index from a node to its owned place, checked once at open. What binds a later edit: the public `EvaluatedScene` does not change; a write outside the subset aborts in every build; a whole scene keeps its meaning and its bytes for every other caller; and the view is built once per `evaluate`, and passed by reference, or production pays for it (built on every step, the change cost 5.4% more instructions a frame).
16. **The snapshot's verifier admitted a million tables,** so production refused a frame past about 333,000 draw-steps after doing its work. Fixed in `cpp/ir` (`kVerifierMaxTables`); the bridge verifies with `ir::verifier_options()`.
