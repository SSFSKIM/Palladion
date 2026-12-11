# C12.N1 — Frame Values: resident scene, frame description, keys (execution plan)

> **Cites:** `docs/doperpowers/specs/2026-12-11-below-package-design.md`, child `N1`, `parent-pin: ce5994686796f0650dd3e16bf5765aec64fa976c (sha256:406bf8e3ddbabf14903f9ecfa91fe16b0fcb730ae763dbff73544d37dc940347)`. That section (purpose, acceptance, edges, contracts, inheritance) and what it names (4.2 to 4.4, 4.10, `B1`, `B2`, `B3`, `B13`, `NX1`, `NX2`, `NX9`, `NA3`) are the design and the acceptance. This file is their execution: what the section leaves open, settled against the code, and the milestones. The composite has one writer, `C12`'s session; a contract question, a change to acceptance, or anything that touches another child's paths goes there before it lands, and the binding sentence stands until that writer rules. The last section lists what this plan still asks of the writers above it.

## Purpose

When `N1` is on trunk, C++ code holding a built package can open it once and ask any worker thread for any frame's description: the frame's draws in resolved paint order with their section hashes, at a cost that follows what changed since that worker's previous frame. Nothing renders through it yet (`N3` and `N4` consume it). It is seen working by one command, which compares every frame's description with the present evaluator's snapshot, byte for byte, and the two key partitions, in ten modes:

    build/release/bin/pld-scene verify <package>.pldn --all-modes

## Progress

- [x] (2026-12-11) Stage 1: the residue settled against trunk (Grounding); this plan written, self-reviewed, and read once for buildability by `doperpowers:adversarial-reviewer`. Its seven findings are folded: the read rule per channel in `D5` (its critical one: a box read and a read in a frame were followed too narrowly), the resident scene never written after it is shared, memo hits checked under the self-check, resident slots that can be emptied, the opened scene owning its bytes, the wider watch list with a tripwire, and `--all-modes` covering the item's six cells.
- [x] (2026-12-11) The plan read and accepted by `C12`'s writer (the composite at `ce5994686`, which applies eleven of this plan's entries); stage 2 started, on the branch `c12/n1-frame-values`, by `doperpowers:plan-executor`, with its report in `2026-12-11-p1-c12-n1-frame-values.report.md` beside this file.
- [ ] `M1` — the description's form, its hashes, the snapshot bridge.
- [ ] `M2` — the frame program on one thread.
- [ ] `M3` — generators, workers on many threads, opening.
- [ ] `M4` — the gate job, the timed rows, the report.

## Grounding

- Read against `origin/main` at `6f5543544`, whose last code commit is `ef0911590` (the twentieth landing); `cpp/eval/` last changed at `2c928e269` (the nineteenth). The composite is read at the pin above: `N1`'s section there carries this plan's decisions on how it is built, on opening, on the corpus and on the bridge, and `NX2` carries the math-library rule that `D12` answers.
- Pending on trunk when this was written, each read at the commit named:
  - the step clip, pull request #284, `c3/v1-step-clip` at `49a8a1a15`, schema version 27;
  - `K5.d`'s float64 inline form, the local branch `c3/v7-inline-f64-fix` at `67a7d738c`, not pushed;
  - the twenty-first landing, pull request #285: nothing under `cpp/eval/src/` or `cpp/ir/`;
  - `C3`'s spring whose values read another node, after #284: build-time switches in `cpp/eval/src/scene.cpp` only (`D11`).
- Evidence, advisory as the section grades it: spike C's findings and its code (`spikes/framevalues/src/` on the local branch `spike/frame-values` at `406a2fc50`, read with `git show`, never pushed). That code was written against `69f15f36`, before `LatticeLines`, `PaintRank` and #260 reached trunk: it is a model to read, and no file of it is copied unread.

## Decisions (the residue, settled)

Each is binding inside `N1` unless marked advisory. A decision an executor finds false on contact with the code goes back to this plan's author, who takes it to the composite's writer when it touches a contract.

**D1 — `N1` runs the present evaluator's steps; it does not write a second evaluator.** `pld_scene` links `pld_eval` and reaches the prepared evaluator through `impl_of` (`cpp/eval/include/palladion/eval/scene.h`, defined in `scene.cpp`) and the private header `cpp/eval/src/scene_impl.h`, which it reads and never edits. What it calls there: `Impl::order`, `nodes`, `tracks`, `graph`, `clip_graph`, `order_of`, `grid`, `inputs`, `run_step`, `take_reads`, `relative`, `evaluate`, and the free functions `narrowed_path`, `drawn_path`, `drawn_half_extents`, `affine2`, `stroke_width`, `opacity_shows`, `fill_shows`, `stroke_shows`; from the public headers, `read_graph`'s result through `ClipGraph::steps()`, `validate` (the expression graph's facts), `progress_clip_varies`, `lattice_draws`, `clip_curve`, `step_times`, `resource`. Why: the composite reuses `C3`'s arithmetic as it is (its section 6), so every change to evaluation on trunk is inherited by linking and cannot be carried wrong; a second evaluator would have to mirror `scene.cpp`, `captures.cpp`, `tracks.cpp` and `reads.cpp` while they still move. The cost is `D6`'s.

**D2 — `N1` mirrors by hand exactly three things of `cpp/eval/`, and each is a named hazard.** (a) The snapshot writer, `Realizer` in `frame_snapshot.cpp` (file-local): `N1`'s record writer restates its draws, lattice draws, cards, Tier-1 draws, lights, view and collapse rules. (b) The analysis of what varies: `static_path.cpp`, and with it what a read's value depends on, which trunk states in `reads.cpp` (`read_graph`'s dependencies, `facts_through_reads`); `N1`'s is `D5`. (c) What a geometry step reads and what it writes into the scene, `run_geometry` and the geometry case of `run_step` in `scene.cpp` (a warp's sources in `captures.cpp`): the generator memo's key and its value (`D7`). Nothing else in `cpp/eval/` is mirrored.
- A trunk change to one of these after the grounding commit is carried into `N1` with a fixture that fails without it. At the start of each milestone and before each landing the executor merges `main` and reads `git diff <last grounded commit>..origin/main -- cpp/eval/src/{frame_snapshot,static_path,scene,reads,captures,tracks}.cpp cpp/eval/src/scene_impl.h cpp/eval/include/palladion/eval/reads.h cpp/ir/schema/{snapshot,package}.fbs`, and records the new grounded commit in Progress.
- A tripwire outlives `N1`'s own merges: a check in `scene-values` that holds a recorded digest of each mirrored file and fails, naming the file, while one differs from the file on disk. It stands in `premerge` (the Phase 1 writer's ruling, 2026-12-11), so a change to a mirror cannot land unread. The rule: the lane that changes a mirrored file edits the recorded digest, and only after `N1`'s side has read the change, a read `C12`'s writer organises and which stays one bounded read. So the failure message is written for that reader: it names the file, the recorded digest and the found one, which mirror of `N1` restates the file (the record writer, the analysis of what varies, or the memo's key and value), and what to check there before the digest is edited.

**D3 — Unknown means sound.** In the analysis of what varies, anything `N1` does not recognise varies: a clip kind it has no class for is moving while it runs, a read channel it has no rule for makes its reader vary at every instant, a geometry source it has no input list for is generated at every instant and never memoized. In the record writer, a node whose evaluated form it does not recognise refuses the frame with `EVAL_UNSUPPORTED`, naming the node; it never draws a guess. Why: a stale value under a right key is the one failure nothing downstream sees (`B2`), and trunk adds clip kinds and path sources while `N1` is built. `N1` never reads `ClipEval::holds`: that flag is true of a discrete step clip, which changes at every frame's start (`D11`).

**D4 — The oracle, with no edit under `cpp/eval/` or `cpp/curve/`.** The oracle is `SceneEvaluator::snapshot` and `ir::frame_key`. Three uses:
- *Tests and the gate job:* a second `SceneEvaluator`, created from bytes parsed a second time, so nothing `N1` does to its own evaluator's caches can reach it. A test that wants the full evaluation of every shutter step turns the static path off around the call with `set_static_path` (`scene_impl.h`), as `cpp/eval/tests/` do.
- *The standing self-check:* when `ir::self_check()` is on (`cpp/ir/include/palladion/ir/self_check.h`; release `ctest` and the gate set it), every description a worker returns is turned back into snapshot bytes and compared with `snapshot()` of the opened scene's own evaluator, and its refusal compared too; each scene a worker advanced incrementally is compared with `Impl::evaluate` at its instant, every node and every value by its bits (as `scene_difference` in `read_varies_test.cpp` compares), which finds a stale step before it reaches a draw; and every memo hit is made again without the memo and compared. A difference aborts, naming the frame and the node or the source, as `frame_snapshot.cpp` does for its reference path.
- *The comparison itself:* bytes (`to_snapshot(description)` against the oracle's bytes) and partitions (frames grouped by `sections_digest` against frames grouped by `ir::frame_key`), in both directions.

**D5 — What varies (`N1`'s own analysis).** The frame program holds, per evaluation step of `Impl::order`, whether it can vary over a span of Flicks `(t0, t1]`, for any `t0 < t1`, not only inside one frame. It is `static_path.cpp`'s pass with four differences:
1. *A read is followed, not flagged.* A step varies when its own inputs vary, when a structural input varies exactly as `static_path.cpp`'s `varies` has it (a node's own properties, its parent's transform and paint, a morph's progress), or when one of its live reads (`EvalStep::reads`) varies. A read varies by its channel, and the rule per channel is what the read's value is computed from in `scene.cpp` (`take_reads`, `subtree_box`, `relative`, `local_of`), not only the steps `read_graph` orders it after:
   - a property: that property's step (and a morph style's `MorphProgress` step);
   - a world transform in the world frame: the node's transform step;
   - a world transform in a frame: for the node and each ancestor below the frame, its transform properties' steps (a glyph's `Choice` among them) and the transform case of `own_varies` for it (a layout key pose, a travel), since `local_of` folds the layout origin in and no step holds it;
   - a box in the world frame: the geometry step and the transform step of every node of the subtree, since the box carries every point through its node's world transform and a geometry step does not vary when only its transform moves;
   - a box in a frame: the geometry steps of the subtree, and for every node of the subtree but the frame, and each ancestor of the read's node below the frame, what the world-in-a-frame rule takes; a curve or a warped node in the subtree brings what `point_frames` gives it;
   - any other channel: the reader varies at every instant (`D3`).
   The steps come from `read_steps` of `Impl::clip_graph->steps()`, mapped through `Impl::order_of`, with the additions above. (The read graph's `waits` are not used whole: they make every geometry step wait on its transform, and `static_path.cpp` rightly reruns only a curve's.) Trunk is sound for the layout and box cases only through the time flag `facts_through_reads` puts on the reader, which is the flag dropped here: a value's own time is `has_time` of `validate(Impl::graph, …)` on its own outputs, where a read is a leaf, as the replica in `cpp/eval/tests/read_varies_test.cpp` on `c3/v1-read-varies` at `5e7f45f00` computes it.
2. *A clip's class is `N1`'s.* Constant over its run: a `ProgressClip` for which `progress_clip_varies` is false on those own-time facts. Changing at frame starts only: a step clip of a discrete property, once #284 is on trunk. Moving: every other clip, known or not (`D3`).
3. *Over all time* it gives the resident set: a node none of whose steps can ever vary is resident.
4. *Between a worker's previous instant and the next,* however far apart, it gives the steps to run again. A worker's first request runs every step that can vary at some time. (Spike C used the span only for forward moves; the question it answers, whether a step's value is the same at two instants, is symmetric in them.)
Soundness is the property, and it has a test of its own (`M2`): with every step treated as varying the description is the same bytes on every fixture.

**D6 — Worker state is whole scenes, made lazily; the resident scene is shared and read-only.** `Impl::run_step` takes a whole `EvaluatedScene`, so the advisory "per-worker state for varying nodes only" cannot be reached without a change under `cpp/eval/`. A worker holds one `EvaluatedScene` per shutter step that it has needed, copied from the resident scene at first need and kept between frames; a frame whose shutter interval holds uses one scene whatever the preset's step count, and a package in which nothing varies gives a worker no scene at all. The shared resident scene is never passed by non-const reference once the opened scene is published: `relative`, `take_reads` and `run_step` write into the scene they are given (`in_frame`, `reads`, `has_read`), so every such call gets a private scene, and the resident scene's `in_frame` is empty when it is published. No scene is copied per frame or per step after that first need, and a counter shows it (`Reads`). The bytes this costs per worker are reported as soon as a worker exists (`M2`), on the largest packages of `D9` first, and sent to the composite's writer then; that figure is the evidence for or against asking `cpp/eval/`'s owner for a sparse scene.

**D7 — Generators and their memos are per worker; resident realizations are shared, made once, read without a lock.**
- A generator is a pure function from input values to a `Path32` (or, for a lattice, a list of them with their maps). The generators: a geometry step's output for a per-instant source (a curve, an `ExprPath`, a morph, a warp, trimmed or dashed paths); the narrowing to float32, with the cut to the view where the writer cuts (`drawn_path`); a lattice's lines for a view; and `K5.d`'s re-based cut once it is on trunk.
- Each worker owns its memos: bounded by entries and by bytes, keyed by values only (the bits of what the generator reads, never a pointer and never a frame index), with hit, miss and eviction counters and a cap that tests set to one entry. Two workers may each make the same output once; that is the price of no shared table, and `M4` measures it (the delegated unknown).
- The first-level memo holds a geometry step's whole effect on the scene (the float64 path, its local bounds, and what else the step writes; the world bounds are made again from the current world), keyed by everything the step reads. It covers only the sources whose input list `N1` states. Two proofs, in two directions: for each listed input, a fixture in which only it changes between two instants and the output must change (the input is used); and under the self-check every hit is made again without the memo and compared (`D4`), so a missing input fails on every frame of every mode the gate runs. A source without a list is not memoized (`D3`).
- What never varies is realized at first use by whichever worker gets there first, and is immutable while it is held: a slot is an atomically published shared pointer, made by compare-and-swap (two workers may both make it; the function is pure, and the loser's copy is dropped), read without a lock, and emptied by a control. A reader keeps the pointer it loaded, which is its pin. Slots carry the same counters as the caches, and `NA2`'s forced eviction reaches them.
- *The pin (`NX1`).* A description holds shared ownership of the opened scene and of every record block and generated output it references. Holding the description is the pin; a consumer holds it until its frame completes. Eviction from a memo drops only the memo's own reference.

**D8 — Opening: what `N1` makes lazy and content-addressed, and what it cannot.**
- *Kept:* an opened scene owns its file's bytes and its `Container` (`ir::Container` is spans over bytes it does not own, and the evaluator points into them). It is kept in a cache by package hash and the bits of the runtime-input values, and a second open of the same pair returns the same object and creates nothing. Only a built package is cached (a wire container's package hash is zero; it is opened uncached), and the lookup comes after the bytes offered are known to hash to that key: a container already marked `Verify::Full` by whoever hashed it, or `N1`'s own full verification first, whose cost at a second open is reported. A sanitize test frees the first caller's buffer and then describes from the cached scene. The cache has a bound and counters, as every cache of `N1` has.
- *Lazy:* `N1`'s own open stages are the analysis of `D5`, one resident evaluation (`Impl::evaluate` at the scene's first instant), and the slots. Resident records, their leaves, and resident generated geometry (a constant curve's sampling narrowed, a constant cut, a constant lattice) are realized at first use (`D7`).
- *Content-addressed:* every geometry a description names, it names by content hash (a resource by its package hash, a generated output by its own), so the descriptions of a package rebuilt after an edit name the same hashes for everything the edit left alone, and `N4`'s residency uploads only the rest. `N1` keeps no table of generated geometry across opened scenes: finding an output by the hash of its float64 source costs what narrowing it costs.
- *Not incremental, and outside `N1`'s paths:* `SceneEvaluator::create` prepares every node of the package, the resident evaluation runs every step once, and `parse_container(…, Verify::Full)` hashes every resource, each once per distinct package. `N1` reports them beside its own stages on every package, untimed as soon as opening exists (`M2`) and timed in `M4`, and sends the first table to the composite's writer then, who decides on it whether to ask those files' owner for incremental creation.
- *The gate is three counts,* read from `N1`'s counters: a contact sheet of twelve frames realizes exactly the resident records and resident geometry those twelve descriptions reference; a second open of the same package and inputs creates no evaluator and realizes nothing; and for each edit pair of the key cases (`M2`), the geometry hashes the edited package's twelve descriptions name and the base's twelve do not are exactly those of the draws the edit changed (none for a colour or a position).

**D9 — The corpus that "every supported example and every `C1` fixture" names.**
- *Packages the gates build:* the scenes of `examples/SUPPORTED`; `perf/workloads/static_paths` at 10⁴ paths; the `W-math`-sized scene of `cpp/ir/tests/py/bench_builder.py`; glyph tiling at 715 and 7,143 copies (`GlyphTiling.DISABLED_WritePackages` in `pld_eval_paths_test`); `perf/workloads/read_leaf`'s two packages.
- *A corpus of `N1`'s own,* built in its tests with `cpp/eval/tests/`'s kit (`scene_build.h`, `scene_fixture.h`, `view_group_scene.h`, `hand_glyphs.h`, included from where they are and never edited), with a named fixture for each branch of the two mirrors: fill and stroke; a resource under a trim and a dash that are the identity at one shutter step and not at another; a glyph that chooses; a morph with its style; a fixed and a moving warp; a curve that is constant, reads time, reads a tracker, and is cut to the view; a per-instant `ExprPath`; a lattice under a zooming view group; draws with a scene map; an in-world card whose content holds while it moves; a mesh and a kernel surface with time, read and input leaves; lights and environment; a moving perspective and orthographic camera; layout poses and travels; a box read of a subtree in which a node moves and in which a parent moves; a world and a box read in a frame over an item of a flex container across a key pose, and over a travel; an animated `ZIndex` and `PaintRank`, and a NaN in each; visibility and inherited opacity; a spring; zero-length steps at one instant; a released clip; non-default runtime inputs; a frame refused for an unresolved plot and one for a non-finite transform. The executor adds a fixture for any branch the code has and this list lacks.
- *Hand-built snapshots* (`pld_closedform_s3`, `pld_closedform_k6`): the round trip of `D10`.

**D10 — Reference fixtures enter by a bridge, and `K4`'s contract does not change.** A closed-form fixture stays a hand-built `FrameSnapshot` in `K4`'s registry (`tests/reference/` is `C1`'s). `N1` ships `describe_snapshot` (snapshot bytes to a description, every draw a resident record; no evaluator, no package) and `to_snapshot` (its inverse), and a builder for descriptions written by hand, on which the bridge is built. A renderer on the new path attaches to `closedform::run` with a `RenderFn` that calls `describe_snapshot` on `RenderInput.snapshot`. The harness links nothing of `cpp/scene/`.

**D11 — What `N1` carries from trunk, and what it does not.**
- *`K5.d`:* a writer change (`D2`a). `N1`'s record writer takes the re-based form exactly where trunk's writer does (the switch on `overlay_magnitude` against `kRebaseM0`, the cut by `view_cut`, the anchor of `rebase_anchor`, the cull; names as on its branch), and the cut is a generator keyed by the source's value hash, the world's bits, the box's bits and whether it is the fill's or the stroke's cut; its value holds the cut's `refused` count with its output, since a refused fill keeps the whole draw plain. `B3`'s property is `K5.d`'s own criteria on trunk; `N1` inherits it by byte equality on fixtures past the switch, with the oracle's `switched_draws` above zero to show the form was taken. `N1` chooses no anchor of its own (last section).
- *The step clip:* its playback is inherited by linking (`D1`). What `N1` carries is its class in `D5`: a discrete step clip changes at every frame's start and holds inside a frame; any other step clip is moving.
- *Not carried:* the build-time switches of the step stage and of `C3`'s spring lift (`EvaluatorOptions`, `Impl::step_stage` and what follows them). They change nothing a frame evaluates. `N1` creates its evaluator with default `EvaluatorOptions` and mirrors none of them.
- `N1` cannot prove these two items before they are on trunk; it closes after both.

**D12 — The math library (`NX2`'s rule), per function the new path calls.** The functions are those `pld_scene` and what it links of this repository (`pld_eval`, `pld_curve`, `pld_ir`) import, read here from trunk's sources (an older release build's import table agreed; the census test below is the authority); the mirror of the writer adds none (`hypot` for a lattice's zoom and `sqrt` are the evaluator's own).
- *The same bits from any conforming library, so nothing to cover:* `sqrt`, `fabs`, `floor`, `ceil`, `nearbyint`, `fmod`, `fma`, `nextafter`, `frexp`, `ldexp`, `copysign`.
- *Defined by the library:* `sin`, `cos` (and Apple's `__sincos_stret`), `tan`, `asin`, `acos`, `atan`, `atan2`, `sinh`, `cosh`, `tanh`, `exp`, `expm1`, `log`, `pow`, `hypot`. For each: **the library's identity enters the render epoch.** They are called inside `cpp/eval/`, which `N1` must equal bit for bit and does not edit, so a pinned static implementation is not `N1`'s to make.
- `N1` supplies `math_library_identity()` (a hash that changes whenever the bytes of the math library the process runs change) and a test that lists the math symbols imported by `pld_scene` and the libraries of this repository it links and fails, naming the symbol, when one is in neither list above. Whoever assembles the render epoch on the new path hashes the identity in.
- On `N1`'s side of the description the rule is belt and braces: every library-defined result reaches a record or a generated output, and both are hashed by value before anything reads them. `N1`'s memos and caches live in one process and are never written to disk; a memo that is ever persisted takes the identity into its key.

**D13 — Files.** `N1` writes `cpp/scene/` (library `pld_scene`, namespace `palladion::scene`, tool `pld-scene`, tests named `pld_scene_*`), `ci/jobs.d/n1.toml`, this plan and its report beside it (`…-n1-frame-values.report.md`). `ci/jobs.d/n1.toml` is a change under `ci/` and rides `N1`'s pull request with `C1`'s leave, as the build line does. It needs one line in a file it does not own: `cpp/scene` in `PALLADION_DIRECTORIES` of the top-level `CMakeLists.txt`, after the line `cpp/ir cpp/eval`, with the comment `# N1 (C12)`. No dependency, no schema change, no diagnostic code, no preset field, no file under `python/`.

**D14 — The gate jobs (accepted in shape by the Phase 1 writer, 2026-12-11).** `N1`'s tests are `ctest` tests without the `gpu` label, so `unit` and `unit-sanitize` run them on `mac` and `linux` with no new job. `scene-values` is the part that needs real packages: it consumes the packages `replay` keeps (`<scene>/run/scene.pldn`), on `mac` from `replay` on `mac`, and on `cross` from `replay` on `mac` and `l4`, and runs `pld-scene verify --all-modes` and `pld-scene sheet` on each scene of `examples/SUPPORTED` with the self-check on; it builds the workloads of `D9` where it runs (they need `pld-ir` and a test binary, no daemon) and verifies them the same way, glyph tiling over its first frames; and it runs `D2`'s tripwire; in `premerge`. `scene-values-timed` is `M4`'s batch, on `mini` and `l4`, outside every group.

**D15 — Refusals.** A frame the oracle refuses, `N1` refuses, with the same code: a frame outside the grid or zero shutter steps (`SNAPSHOT_INVALID`), an unresolved plot (`PLOT_UNRESOLVED`), a transform that is not finite (`SNAPSHOT_INVALID`). A package the evaluator refuses to create is refused at open with the evaluator's diagnostics. The comparison counts a frame refused by one side only as a failure.

**D16 — Out of `N1`.** The worker pool and the scheduler (`N4`); the map from a content hash to a table index, upload and eviction on the GPU (`NX9`, `N4`); the frame key (`N3`, below); the daemon's jobs and `palladion keys`; any change to `tests/reference/`. `pld-scene` is a tool for the gate and for measurement.

## Contracts (`NX1`, `NX2`): the forms `N1` fixes

Fixed when `M1` lands. After `N4` reads them, a change is an epoch change and goes through the composite's writer.

**Records (`NX1`).** A description is, field for field, a `FrameSnapshot` (`cpp/ir/schema/snapshot.fbs`) with three differences: a draw's geometry is a reference by content hash; every record and section carries its hash; entity ids sit beside the records and enter no hash. All of the snapshot's one-encoding rules hold of it (`snapshot.fbs`'s header): a per-step vector has one entry or the preset's count, a value a frame cannot show holds its one value, a draw that cannot show is absent.

| Record | Fields, in order |
|---|---|
| `Path32` | `verbs` (bytes, `PathVerb`), `points` (float32 pairs, local), `hash` |
| `GeometryRef` | `kind` (0 a `PathData` resource of the package, by its package hash; 1 a generated `Path32`, by its `hash`), `hash`, the `Path32` when generated |
| `Draw2` | `geometry`, `transform` f32×6, `scene_map` f32×6 or absent, `fill_rule`, `stroke` (`width` f32, `join`, `cap`, `miter_limit` f32) or absent, paint kind (0 solid) and `color` f32×4, `opacity` f32; beside it `entity`; `leaf` |
| `Draw3` | geometry (0 a mesh by hash; 1 a kernel: `kernel` hash, `outputs`, `leaf_count`, `params`, `u_samples`, `v_samples`, `domain` f32×4), `model` f32×16 per step, material (`base_color` f32×4, `metalness`, `roughness`, `emission` f32×3), `translucent`, `domain`, `double_sided`; beside it `entity`; `leaf` |
| `Card` | `plane` f32×16 per step, `domain`, its content (a list of `Draw2`, with the content's hash); beside it `entity`; `leaf` |
| `View` | `background` f32×3, `frame_size` f32×2, `exposure_ev100`, camera steps (`view_from_world` f32×16, `projection`, `vertical_fov`, `ortho_height`, `near`, `far`); `hash` |
| `Scene3` | lights (`direction` f32×3, `color` f32×3, `illuminance`), `environment` f32×3, `Draw3` list, `Card` list; `hash` |
| `OverlayStep` | `Draw2` list in resolved paint order; `hash` |
| `FrameDescription` | `view`, `scene3`, overlay steps (one, or the preset's count when their hashes differ), the pins of `D7` |

**Sections.** View; the 3D scene; one content section per in-world card; one overlay section per shutter step. A boundary is semantic, never a grouping the engine chose. No section exists below the overlay until `C2` defines an isolated group; it then enters as a leaf of its own kind in the list that holds it, carrying its own section's hash, under a new domain string. A later record kind (a new delegate's) takes a new domain the same way; an existing domain never changes meaning.

**Hashes (`NX2`).** BLAKE3-256. `H(domain, parts…)` hashes the domain string behind its length as 8 little-endian bytes (as `Hasher::text` in `cpp/ir/src/keys.cpp`), then the parts in order. Parts: `u8`; `u32` and `u64` little-endian; `f32` as its four bytes, nothing normalised; an enum or a bool as `u8`; a hash as its 32 bytes; `opt(x)` a presence byte and then `x`; `vec(x)` a `u64` count and then the elements. `L(domain, leaves)` is `H(domain, vec(leaf))`.

| Name | Definition |
|---|---|
| a `Path32`'s hash | `H("palladion.scene.path32.v1", vec(u8 verb), vec(f32 x, f32 y))` |
| a `Draw2`'s leaf | `H("palladion.scene.draw2.v1", u8 kind, hash, f32×6 transform, opt(f32×6 scene_map), u8 fill_rule, opt(f32 width, u8 join, u8 cap, f32 miter_limit), u8 paint kind, f32×4 color, f32 opacity)` |
| a `Draw3`'s leaf | `H("palladion.scene.draw3.v1", u8 kind, then the mesh's hash, or the kernel's hash, vec(u32 output), u32 leaf_count, vec(f32 param), u32 u_samples, u32 v_samples, f32×4 domain; vec(f32×16 model), f32×4 base_color, f32 metalness, f32 roughness, f32×3 emission, u8 translucent, u8 domain, u8 double_sided)` |
| a card's content | `L("palladion.scene.card-content.v1", its Draw2 leaves in paint order)` |
| a `Card`'s leaf | `H("palladion.scene.card.v1", vec(f32×16 plane), u8 domain, content)` |
| the view section | `H("palladion.scene.view.v1", f32×3 background, f32×2 frame_size, f32 exposure_ev100, vec(f32×16 view_from_world, u8 projection, f32 vertical_fov, f32 ortho_height, f32 near, f32 far))` |
| the 3D section | `H("palladion.scene.scene3.v1", vec(f32×3 direction, f32×3 color, f32 illuminance), f32×3 environment, vec(Draw3 leaf), vec(Card leaf))` |
| an overlay step | `L("palladion.scene.overlay-step.v1", its Draw2 leaves in resolved paint order)` |
| `sections_digest` | `H("palladion.scene.sections.v1", view, 3D, vec(overlay step))` |

Overlay steps collapse to one exactly when all their hashes are equal, and otherwise stay at the preset's count, which is today's rule (a leaf holds everything `same_draw` in `frame_snapshot.cpp` compares and nothing else). Every other per-step vector collapses on its own by its stored bits, as today.

**What `N3` gets, so that it owns the graph's hash and `N1` does not change.** `N1` defines no function called a frame key. It exposes every section's kind and hash on the description, and `sections_digest`, which is injective on the section list. `N3` defines the frame key as its graph's Merkle hash over those section hashes; the render key and the render epoch stay `ir::render_key` and `ir::render_epoch` until `N3` says where the device class enters. `N1`'s key tests are a library, `pld_scene_key_contract`, whose cases take the key as a function from a description to a hash: `N1` instantiates it with `sections_digest`, `N3` links the same library into its own test with its graph's hash.

**Interfaces other children read** (the shape is the executor's; these properties bind): an opened scene is safe to share between any number of workers and is immutable but for the once-realized slots of `D7`; a worker is used by one thread; `describe(frame, shutter steps)` is a pure function of the opened scene and its two arguments, the same bytes whatever that worker or any other did before; a description is immutable; the opened scene answers whether nothing can vary between two frames, so a run of identical frames is found without describing them; `EvaluatedScene(t)` stays a query on the opened scene's evaluator; every cache `N1` builds has a bound, a control that empties it, and counters of what it made, reused and evicted, which `NA2`'s sweep reads.

## Plan of Work

Four milestones, because the forms of `M1` are a cross-child contract that is read before anything is built on them, and because `M4` needs hosts that are arranged. Each is reviewed by `doperpowers:review-code` at `high` over its range; `M3` and `M4` may share a landing. Code reaches `main` only in a numbered landing that the Phase 1 writer composes with `C1`'s lander: when a milestone is reviewed and ready, this plan's author sends `C12`'s writer the branch, the commit, what the range contains and the gate results, and that writer requests the slot. Nobody of `N1` runs `tools/land`. Until `C1` answers otherwise, `D13`'s line rides `M1`'s pull request with `C1`'s leave. Hosts are as the section below says; nothing of `N1` runs a GPU program anywhere.

### M1 — The description's form, its hashes, the snapshot bridge

- **Goal:** `cpp/scene/` is in the build (`D13`'s line reaches trunk first, or with this milestone by `C1`'s leave). The records and hashes above exist as code, with the builder, `validate_description` (the one-encoding rules and finite transforms, as `validate_snapshot` states them), `describe_snapshot`, `to_snapshot`, `sections_digest` and `pld_scene_key_contract`. No evaluator is involved.
- **Proves:** *Reference fixtures*. Every fixture of `pld_closedform_s3` and `pld_closedform_k6` goes snapshot to description to snapshot with the same bytes, and the description validates. Part of *Keys*: over a snapshot that holds every member of every union, changing any one field the binary schema reaches from `FrameSnapshot` and does not mark `non_semantic` changes the digest, and changing an entity id does not (the form of `FrameKeys.EverySemanticSnapshotFieldChangesTheKeyAndEntityIdsDoNot`); the test walks the reflection schema, so a field added to `snapshot.fbs` fails it until the record holds it. Golden bytes for one leaf of each kind are committed with the test.
- **Shared interface:** the contract section above; `N3`'s plan author can read it from trunk.
- **Boundary:** nothing under `tests/reference/`; no package is opened.

### M2 — The frame program on one thread

- **Goal:** open a package (`D8` without the cache and without laziness), the analysis of `D5`, the resident scene, one worker (`D6`) with the record writer (`D2`a) and no memo; `pld-scene verify`, `keys` and `edit`; the self-check of `D4`.
- **Proves:**
  - *Same draws,* on one thread: `pld-scene verify` on every package of `D9` at 1 and 8 shutter steps, in order, shuffled, at random access, and with every step treated as varying; the kit corpus as `ctest` tests. Expected of every run: no differing frame, no frame refused by one side only, no class split, no class merged.
  - *Keys:* the cases of `pld_scene_key_contract`, each built with the kit as a base and an edited package and judged as spike C judged its edits (a frame's key is new when the base's key set lacks it; the frames with a new key are the same set under `sections_digest` as under `ir::frame_key`, so no frame is re-keyed by bookkeeping and no change is missed). The cases: a hold gives equal keys; a beat shifted by whole frames keeps its keys, so every one of its keys is in the base's set; one frame inserted early and deleted again re-keys nothing after it; an edit that makes the solve change later durations re-keys exactly the frames it changes; a colour; a position; an animation added late to a constant node; `ZIndex` and `PaintRank` renumbered without reordering; a constant plot made to read a tracker that moves late. And: the same frame has one digest with its nodes resident and with every step treated as varying.
  - *Reads:* the cases (a) to (f) of `read_varies_test.cpp` at `5e7f45f00`, ported to assert on `N1`'s frame program: the reader's step is in the list to run again in every frame where its source's is, and in no other, at 2 and 8 shutter steps; and two cases the branch's tests lack, in the same two directions: (g) a reader of a box whose subtree's node moves, and whose subtree's parent moves; (h) a reader of a world transform and of a box in a frame, over an item of a flex container across a key pose and over a travel. The worker's counter of whole-scene copies stays at the number of shutter-step scenes it has needed, over a run of frames with one varying step.
  - *Carried from trunk:* for each of `K5.d` and the step clip, once it is on trunk: its fixtures in the corpus (`D11`), byte-equal in every mode; for the step clip, a `Visible` and a `Choice` clip that change at every frame, at 1, 2 and 8 steps, with the step in the list to run again across every frame boundary and in none inside a frame.
- **Sent as soon as they exist, untimed, from `palladion-cpu`, the largest packages of `D9` first** (glyph tiling at 7,143 copies, `static_paths`, the `W-math`-sized scene, then the examples): the opening table, stage by stage beside production's (read and verify, `SceneEvaluator::create`, the analysis, the resident evaluation, the slots and records), and the bytes of one worker's state per package at 1 and 8 shutter steps. They go to the composite's writer at once and are not held for `M4`.
- **Boundary:** one thread; no memo, no cache of opened scenes, no lazy realization (everything resident is made at open here and moved behind the slots in `M3`).

### M3 — Generators, workers on many threads, opening

- **Goal:** the generators and per-worker memos of `D7`; lazy resident realization and the opened-scene cache of `D8`; a thread harness in `pld-scene` and the tests (a fixed set of workers given frames in any order; the production pool is `N4`'s); `pld-scene sheet`; the math identity and its census of `D12`.
- **Proves:**
  - *Generators:* every package of `D9` byte-equal with 1, 4 and every core's worth of workers, frames dealt in order, interleaved and at random, with memo caps of one entry, with memos off, and with the memos emptied between frames; each memoized source's one-input-changes fixture; the same `Path32` bytes for one input from two workers. *Same draws* is re-run in the two threaded modes.
  - *Opening:* the three counts of `D8`, on every example and on `static_paths`.
  - A resident slot emptied by its control while other workers describe, and made again, gives the same bytes, and nothing a held description references is freed (`B13`); under the sanitize build.
  - The threaded tests also run under ThreadSanitizer in a build directory made by hand on `palladion-cpu`, as evidence in the report; it is not a gate job.
- **Boundary:** no GPU memory; a generator writes host memory, and writing straight into mapped memory is `N4`'s to add behind the same function.

### M4 — The gate job, the timed rows, the report

- **Goal:** `ci/jobs.d/n1.toml` (`D14`); the timed batch; the report.
- **Proves:** *Timed.* On the L4 and on the mini, under `tools/measure`, production and `N1` in one batch on one commit (and on the L4 one uptime token), by spike C's protocol so the rows compare (production is `snapshot` and `ir::frame_key`; `N1` is `describe` with its hashes; one thread; a fresh worker per repetition; the best of three):
  - the rows of spike C's verdict at 1 and 8 shutter steps: `vertex_form`, `foundation_seams`, the morph scene, the camera scene, `W-math`, `static_paths` 10⁴, glyph tiling 10⁵; with random access, the floor, and the digest's cost per draw;
  - threads from 1 to every core with workers made before the clock starts, on scenes without generated geometry (`W-math`, the camera scene) and with it (`vertex_form`, the morph scene), with each memo's hits and misses per worker: this answers the composite's delegated unknown;
  - opening, stage by stage, beside production's, and a twelve-frame contact sheet from cold, on every example and workload (the timed retake of `M2`'s table);
  - the frames a read-driven plot runs again on `foundation_seams` with its plot reading a tracker tweened at the end (the composite's row from `C3`).
  Every row is rehearsed untimed on `palladion-cpu` first, so the timed batch runs once per occasion. The morph scene and the camera scene are spike C's (`spikes/framevalues/scenes/` on its branch), written again under `cpp/scene/perf/` for trunk's SDK. A row below its spike figure is explained in the report.
- **Boundary:** no row goes into `perf/`; `NA4` records there with `C11`'s command.

## Acceptance & Verification

| `N1`'s acceptance item | Proved in | By |
|---|---|---|
| Same draws | `M2`, `M3`, `scene-values` | `pld-scene verify <package> --all-modes` exits 0 with `differing 0, refused_one_side 0, split 0, merged 0`; `ctest --preset release -R pld_scene` |
| Keys | `M1`, `M2` | `pld_scene_key_contract`'s cases; `scene-values` under the self-check |
| Opening | `M3`, `M4` | `pld-scene sheet <package>` prints the first two counts of `D8` and exits non-zero when one is off; the third is a `ctest` case over the key cases' edit pairs; the opening table |
| Generators | `M3` | the threaded and capped runs; the one-input fixtures |
| Reads | `M2`, `M4` | the ported cases; the copy counter; the measured row |
| Reference fixtures | `M1` | the round trip over both fixture libraries |
| Carried from trunk | `M2`, after each lands | the fixtures of `D11` |
| Timed | `M4` | `tools/gate run scene-values-timed --host mini,l4`; the report's tables |

`--all-modes` is ten runs. Six on one worker, the cells the item names: 1 and 8 shutter steps, each in order, shuffled and at random access. Four variants: 8 steps at random access on 4 threads with every memo capped at one entry; 1 step with every step treated as varying on 3 threads; 1 step with the repeat-frame shortcut off; 8 steps in order with the memos off. Before `M3` the threaded and memo variants run on what exists.

**Verification of this plan:** its author's self-review, then one buildability read by `doperpowers:adversarial-reviewer` (the composite's section 17). **Of the branch:** `doperpowers:review-code` at `high` on each landed range, briefed with this plan and the composite's section; the lander's `premerge`.

## Hosts

Untimed builds and `ctest` on `palladion-cpu` through `tools/on` go ahead without asking, under `.doperpowers/repo-facts.md` (one run per checkout, the build's load limit, 50 GB free). When `C12`'s writer passes on that a timed window is open there, the running command finishes and nothing new starts until its end is passed on. Everything on `mini` and `palladion-l4`, and everything timed anywhere, is asked of `C12`'s writer first, naming the run, the host and the length.

| Run | Host | Timed | Length (an estimate) |
|---|---|---|---|
| Linux builds and `ctest` of `cpp/scene/`, every rehearsal, the tables `M2` sends | `palladion-cpu` | no | a cold release and sanitize build once, then minutes a run |
| The ThreadSanitizer build of `M3` | `palladion-cpu` | no | 30 minutes, once |
| macOS: `tools/gate run build unit --host mac` | `mini` | no | once a milestone |
| `scene-values` (`replay` runs first on both) | `mini`, `palladion-l4` | no | under 15 minutes a node |
| Before the timed batch: the release build of the batch's targets and its packages | `palladion-l4`, `mini` | no | about 20 minutes each, in a logged-in session, with no hold |
| `scene-values-timed` | `palladion-l4`, under a hold of 30 minutes; `mini`, as a gate job with a 30-minute timeout | yes | about 20 minutes of batch: at `M4`, and again on the landing head only if code changed after |

The batch's size, from its rows: 14 package rows of the verdict (7 packages at 1 and 8 steps), each with production and `N1`, and at one step also random access, the shortcut off and the floor, three repetitions each; 48 thread cells (4 scenes, 2 step counts, 6 thread counts), each with production and `N1`; the opening stages on 12 packages and a cold sheet on each. Spike C's batch of the same rows by the same protocol took 10 minutes on the L4 and its warm-thread run 5. The hold is that plus the ten minutes `.doperpowers/repo-facts.md` asks for; it is released when the batch ends.

The MacBook compiles `cpp/scene/`'s own targets at four jobs inside `tools/env` and runs its CPU tests; nothing else. `l40s` is not used.

## Notes and pitfalls (advisory, provisional)

- The resident scene is read-only once it is shared. `Impl::relative`, `take_reads` and `run_step` write into the scene they are given (`in_frame`, `reads`), so a resident record that needs a scene map is made from a private copy, never by handing the shared scene to them (`D6`).
- Before a worker runs steps again at a new instant it clears `has_read` and `in_frame`, as `evaluate_steps` does.
- Whether a resource under path operations goes out by hash depends on every shutter step of the frame (`Impl::ops_on_resources`), so such a node's records are remade when the frame's count of evaluated scenes changes.
- Tier 1 is view-relative to the camera's position at step 0: a camera translation changes every 3D record.
- A curve that reads a value keeps one last sampling per node behind a mutex inside the evaluator (`NodePrep::LastSampling`); workers at different instants evict each other there. The per-worker memo is consulted before the step runs so that a hit never reaches it.
- `to_snapshot` packs as `realize` does (`ForceDefaults(true)`, `FrameSnapshot::Pack` of the object tree), or the bytes differ where the values do not.
- A test that links an uninstrumented library handing containers to instrumented code follows `.doperpowers/repo-facts.md` on ASan's container overflow.
- The gate gives each node its own `PALLADION_RUNTIME_DIR`; a daemon started by hand to build example packages sets its own and is stopped by pid.
- Example packages for the edit loop: `python3 examples/<dir>/scene.py --build --out <dir>` through a daemon of the checkout, or the packages a gate run of `replay` kept.
- Spike C's suspects for the stop in thread scaling were its shared memo and its copy of the resident scene per worker. If the stop survives `D7`, the next places to look are the allocator under `shared_ptr` churn and the evaluator's own mutexes; the report names what the profile shows.

## Outcomes & Retrospective

Pending.

## For the composite's writer

Nothing is open. Entries 1 to 7 and 9 to 12 of this list are applied in the composite at the pin above. Entry 8 (the ledger's rows for what `N1` carries and reads), entry 13 (the gate jobs, the tripwire in `premerge`) and entry 14 (`CLAUDE.md`'s layout line, through `C1` when `M1` lands) are accepted by the Phase 1 writer (2026-12-11) and are that writer's to write. The numbers are not reused; a new entry takes 15.
