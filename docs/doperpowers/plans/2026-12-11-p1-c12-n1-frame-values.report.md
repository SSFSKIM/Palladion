# C12.N1 — Frame Values: execution report

The report of `docs/doperpowers/plans/2026-12-11-p1-c12-n1-frame-values.md`, one section per milestone, written by the milestone's executor. Hosts are aliases; nothing here was timed.

## M1 — The description's form, its hashes, the snapshot bridge

Grounded on `origin/main` at `d64f3a718` (the branch at `161e7554b`, docs only above it). `K5.d` and the step clip are not on trunk; `M1` does not depend on them.

### What was built

- `cpp/scene/` in the build: the line `cpp/scene  # N1 (C12)` in `PALLADION_DIRECTORIES` of the top-level `CMakeLists.txt`, after `cpp/ir cpp/eval` (`D13`). The evaluator's private header is reached by an include directory added PRIVATE to `N1`'s own targets only (`pld_scene_private_eval` in `cpp/scene/CMakeLists.txt`); no `M1` file includes it, and `pld_scene` links only `pld_ir` until `M2` needs `pld_eval`.
- `pld_scene` (namespace `palladion::scene`):
  - `description.h`: the records of the Contracts section, field for field (`Path32`, `GeometryRef`, `Draw2`, `Draw3` with `Kernel` and `Material`, `CardContent` and `Card`, `View` with `CameraStep`, `Scene3` with `Light`, `OverlayStep`, `FrameDescription`), each record and section with its hash, entity ids beside the records; `sections()` (every section's kind and hash, in order) and `sections_digest()`; `DescriptionBuilder` for descriptions written by hand (it computes every hash from the values, and stores what it is given without collapsing); `validate_description`.
  - `hashes.h`: one function per row of the hash table (`path32_hash`, `draw2_leaf`, `draw3_leaf`, `card_content_hash`, `card_leaf`, `view_hash`, `scene3_hash`, `overlay_step_hash`, `sections_digest`), BLAKE3-256 with the domain strings as written, each able to hand back its preimage for the golden test.
  - `bridge.h`: `describe_snapshot` (snapshot bytes to a description, every draw a record the description holds, an inline path a generated `Path32`, a path resource by its hash; no package, no evaluator) and `to_snapshot` (packed as the evaluator packs: the object tree, defaults forced).
- `pld_scene_key_contract`: the key's contract as a library of cases taking the key as `std::function<Hash(const FrameDescription&)>`; `register_key_contract(suite, key)` registers each case as a GoogleTest test of the consumer's suite. Five cases now (the field walk; paint order; section boundaries, across steps and between a card's content and the overlay; geometry by content and kind; grouping and pins never in the key). `M2`'s package-based cases join the same list (`key_contract_cases()`), and `N3` links the library with its graph's hash exactly as `pld_scene_key_contract_test` links it with `sections_digest`.
- Tests: `pld_scene_test` (hashes and goldens, the bridge, validation) and `pld_scene_key_contract_test`.

### Proofs

| Proof | Command | Result |
|---|---|---|
| Reference fixtures: every fixture of `pld_closedform_s3` and `pld_closedform_k6` goes snapshot to description to snapshot with the same bytes, and the description validates at the preset's shutter steps | `ctest --preset release -R pld_scene` on `palladion-cpu` (`SceneBridge.EveryClosedFormFixtureRoundTripsByteForByteAndValidates`) | passed; both registries present (the test fails if either links none) |
| How the fixtures were reached | the test links the two OBJECT libraries (`pld_closedform_s3` from `tests/reference/`, `pld_closedform_k6` from `cpp/render/frame/`) as a renderer's runner does, and iterates `closedform::fixtures()`; nothing under `tests/reference/` is edited | — |
| The bridge is faithful field by field: the rich snapshot and each of its variants with one stored bit flipped, at every stored byte the binary schema reaches, round-trip byte for byte | `SceneBridge.EveryStoredByteOfEveryFieldRoundTrips` | passed |
| Keys (part): over a snapshot holding every field and every union member, every stored byte of every non-`non_semantic` field changes the digest, an entity id's never does; the test walks the reflection schema and fails for any field reachable from `FrameSnapshot` the snapshot does not hold, so a field added to `snapshot.fbs` fails it until the record holds it | `pld_scene_key_contract_test` (`SectionsDigest.EverySemanticSnapshotFieldChangesTheKeyAndEntityIdsDoNot`) | passed; over 1,000 semantic bytes and 36 entity-id bytes (nine ids). A mutation run with `opacity` dropped from the `Draw2` leaf failed it, naming each opacity byte |
| Golden bytes: one record of each kind (`Path32`; `Draw2` by resource and generated; `Draw3` mesh and kernel; card content; card; view; 3D; overlay step; sections), each preimage compared with a longhand restatement of the table written in the test and with the committed preimage, and its hash with the committed hash | `SceneHashes.*` with `cpp/scene/tests/data/golden_leaves.txt` | passed |
| Validation: the one-encoding rules as `validate_snapshot` states them, and stale or misnamed hashes | `SceneValidate.*` | passed |
| Sanitize build | `ctest --test-dir build/sanitize -R pld_scene` on `palladion-cpu` | both tests passed (address and undefined-behaviour sanitizers, which abort on a finding); the description outliving its freed buffer is among them |
| Full release suite | `cmake --build --preset release`, then `ctest --preset release -LE gpu` on `palladion-cpu` (the gate excludes `gpu` on `linux` the same way) | build clean, no warning from `cpp/scene/`; 61 of 61 passed. Run without `-LE gpu`, the two GPU tests `pld_render_tier0_gpu_test` and `pld_render_delegate_gpu_test` fail there for want of a Vulkan driver ("Found no drivers"), on a host with no GPU; nothing of `M1` reaches them |

### Decisions the plan did not settle

- **`validate_description` restates no rule.** It checks what only a description has (every stored hash is its values' hash; a generated geometry is named by its `Path32`'s hash; a resource holds no path), then runs `validate_snapshot(to_snapshot(d), n, Full)`, so its one-encoding rules and messages are the snapshot's by construction and follow trunk with no mirror to keep. The cost is one pack per call; the self-check of `D4` packs anyway.
- **The bridge is faithful, not judging.** `describe_snapshot` carries every value as stored (an enum outside its list, a per-step vector of equal entries) and leaves judgment to `validate_description`; it refuses only a buffer that is not a `FrameSnapshot`, a required value a record has no absence for, and a union member a record does not know. That is what lets the field walk flip any bit and still get a description to key.
- **Physical shape** (the plan leaves it to the executor): an overlay step holds `const Draw2*` into record blocks it holds by `shared_ptr`, so `M2` can point a frame at resident blocks without copying records; a card's content is a shared `CardContent`; the description holds its sections and a `pins` list (`D7`'s pin). The paint kind is `Paint2D`'s union tag less one and `GeometryRef`'s kind is `Geometry2D`'s tag less one, as the table numbers them.
- **The key-contract library carries the rich snapshot and the schema walk**, so `N3` runs the field walk with its own key, and `N1`'s bridge test reuses them.
- **`CLAUDE.md`'s layout line**: not edited on this branch (settled by the plan's author after `136a8aa90`).

### For the plan's author (contract reading)

- Settled by the plan's author as built (the Contracts row now says so). Plan line 131 (`Draw3`'s leaf): "u8 kind, then the mesh's hash, or the kernel's hash, vec(u32 output), …, f32×4 domain; vec(f32×16 model), …" is built as: a mesh contributes its hash alone; a kernel its hash and then `outputs`, `leaf_count`, `params`, `u_samples`, `v_samples`, `domain`; then the common fields. The other reading (every draw hashing empty kernel fields after a mesh's hash) is equally injective; this one is recommended because the kind byte already separates the two and a mesh then has no fields it cannot hold. The goldens fix it; a ruling the other way changes `draw3-mesh` only.
- No field of `snapshot.fbs` lacks a record field, and no ordering was left open: the hash orders are the table's (`leaf_count` precedes `params` in the record though its schema id is 6).

### Not verified

- The macOS build of `cpp/scene/`'s targets: the MacBook's load was about 90 when it would have run, so it was not built there; the gate's `unit` on `mac` builds and runs these tests.
- Nothing on `mini` or `palladion-l4`; no gate job.

### After review (`doperpowers:review-code`, high)

- Finding fixed: `describe_snapshot` read `Tier1Draw.translucent` and `double_sided` through FlatBuffers' accessors, which take any non-zero byte as true, so a stored 2 came back as 1 and `validate_description` passed a frame `validate_snapshot` refuses. The bridge now reads the stored byte and refuses one above 1 with `SNAPSHOT_INVALID`, naming the field (`tier1.draws[0].translucent: stored as 2; a bool is stored as 0 or 1`). These are the snapshot's only bool fields. Test: `SceneBridge.RefusesABoolStoredAsAnythingBut0Or1` sets each of the four bool bytes of the rich snapshot to 2 and checks that `validate_snapshot` and the bridge both refuse it.
- Re-run on `palladion-cpu`: `ctest --preset release -R pld_scene` and `ctest --test-dir build/sanitize -R pld_scene`, 2 of 2 passed in each, build without warnings.

## M2 — The frame program on one thread

Grounded on `d64f3a718` for every mirrored file. `origin/main` was merged at `82e6d4d07`: docs only, and `git diff d64f3a718..origin/main` over `D2`'s file list is empty. Neither carried item has reached trunk yet. The step clip (#284) is open. `K5.d` (`c3/v7-inline-f64-fix` at `67a7d738c`) is a local branch only. Hosts are aliases, and nothing here was timed: every millisecond figure comes from a steady clock on `palladion-cpu` while other lanes were loading it (a one-minute load of 12 to 29 on 32 cores).

### Not met at M2

- **`D6` as ruled is not met.** A worker still copies the whole resident scene once per shutter step it needs (1,464 bytes per node, so 157 MB per step at 107,146 nodes), and keeps each copy. Worker state proportional to what varies waits on entry 15, the change to `cpp/eval/` that belongs to its owner. M2 only prepared for it: every read of a worker scene's nodes outside `run_step` goes through one accessor.
- **`D17` (`M3`) is not met.** No record is kept between frames: every varying node's records are written again in every frame, even when its steps held since the previous one. Only the nodes none of whose steps can ever vary have records made once, at open.

### What was built

All of it is in `cpp/scene/`; nothing under `cpp/eval/` was edited.

- **Opening** (`frame_program.h`, `src/open.cpp`): `OpenedScene::open` and `open_file`. An opened scene owns its bytes and opens them in stages:
  - `parse_container(Verify::Full)`;
  - `SceneEvaluator::create` with default options (`D11`);
  - the analysis of what varies (`D5`);
  - the resident evaluation (`Impl::evaluate` at frame 0's instant, with `in_frame` emptied);
  - the paint order, made once when no `ZIndex` or `PaintRank` step can vary;
  - the records of every Screen 2D node none of whose steps can vary. A lattice also needs a view group that cannot move.
  - When every such node is resident and the order is static, the whole overlay step is made once.

  Stages and counts are on `stages()` and `counts()`. `holds_between(a, b, steps)` says whether nothing can vary between two frames.
- **The analysis of what varies** (`src/varies.cpp`, mirror `D2`b): `static_path.cpp`'s pass with `D5`'s four differences.
  - A read is followed by its channel. `read_steps` comes from `ClipGraph::steps()`, mapped through `order_of`. A world-frame box adds every subtree node's transform step. A read in a frame adds the layout pose and travel of each node whose local is folded in, which no step holds. A channel N1 has no rule for varies always.
  - A value's own time is its expression's own Time leaf, from `validate(graph)` with a read as a leaf.
  - A clip's class: a `ProgressClip` is constant when `progress_clip_varies` is false on those facts; every other clip moves (`D3`). `ClipEval::holds` is never read.
  - Queries are symmetric spans `(t0, t1]` over the steps that can ever vary, with a per-worker scratch.
- **The worker** (`src/worker.cpp`, `D6` as built):
  - It holds one `EvaluatedScene` per shutter step it has needed, copied from the resident scene at first need and kept.
  - It advances each scene by the steps that can vary between that scene's previous instant and the new one, clearing `has_read` and `in_frame` as `evaluate_steps` does.
  - A frame that holds uses one scene. A package in which nothing varies uses the resident scene uncopied, and the writer aborts on any write to it once the scene is published.
  - Every read of a worker scene's nodes outside `run_step` goes through one accessor in the worker and one in the writer, as `D6`'s rewrite asks of `M3`.
  - Refusals are `D15`'s, with the snapshot's own messages.
  - The self-check of `D4` runs under `ir::self_check()`. Every scene the worker ran steps in is compared with `Impl::evaluate` at its instant, every value by its bits. Every description is compared, through `to_snapshot`, with the opened scene's own evaluator's `snapshot`, and its refusal and messages are compared too. A difference aborts, naming the frame and the node.
- **The record writer** (`src/writer.{h,cpp}`, mirror `D2`a): `Realizer` restated for records, function by function (draws, lattice, cards, Tier-1 draws, lights, view, the collapse rules, the curves read unresolved, `drawn_once`'s cut reuse). Resident nodes' records are referenced from the shared resident block. `K5.d`'s form is not compiled in. Its entry point is marked in `draws`, after the unresolved check and before the plain geometry, where trunk's `Realizer::draws` takes `rebased_draws`. Every argument that function takes (the fill's and stroke's alphas when they show, the width, the opacity, the overlay scene) is already computed there.
- **The comparison** (`verify.h`, `src/verify.cpp`):
  - `verify(package, mode, first, last, …, inputs)` describes every frame with one worker. It compares the description's `to_snapshot` bytes, its refusal and its messages with a second `SceneEvaluator` created from the bytes parsed a second time.
  - It compares the partitions both ways: frames grouped by `sections_digest` against frames grouped by `ir::frame_key`, counted as `split` and `merged`.
  - `all_modes()` is the ten runs of the Acceptance section. The repeat-frame shortcut reuses the previous description when `holds_between` says so.
  - Before `M3`, the threaded and memo variants run on one worker with no memo, and `pld-scene` says so in its output.
- **`pld-scene`** (`build/release/bin/pld-scene`):
  - `verify <pkg> [--all-modes | --steps n --order … --every-step --no-shortcut] [--frames a:b]`;
  - `keys <pkg>`, the digest and production's key per frame;
  - `edit <base> <edited>`, the frames with a new key under each, with exit 0 when they are the same set;
  - `open <pkg>`, the opening table and one worker's state at 1 and 8 steps;
  - `cost <pkg> --steps n`, production beside N1 on the same frames.
- **For `N3`**, asked by the plan's author: `scene3_steps(const FrameDescription&)` in `description.h` gives the number of distinct 3D steps: the largest count among the view's camera `steps`, every Draw3's `model`, every kernel Draw3's `params` in slices of `leaf_count`, and every Card's `plane` (the encoding collapses each to one entry when its steps are equal). `palladion::scene::Encoder` is moved to the public header `palladion/scene/encoder.h` with the same bytes (the goldens are unchanged). BLAKE3 is now a PUBLIC dependency of `pld_scene`, because the header holds the hasher.
- **Tests:**
  - `pld_scene_corpus_test` holds the kit corpus, the ported reads and the copy counter.
  - The key contract gains ten cases built from packages (`testing/package_cases.cpp`, `package_key_cases()`), appended to `key_contract_cases()`, so `N3`'s run of the library gets them.
  - `SceneSteps` is added to `pld_scene_test`.

### The early tables (sent to the dispatching session when they existed)

**Opening, stage by stage.** Production's columns are read, verify (`parse_container` Full) and `SceneEvaluator::create`. N1's columns are the same three, then the analysis, the resident evaluation and the records. The worker columns give one worker's state after describing every frame in order (glyph tiling has frame 0 only), with scene copies at 1/8 steps.

| Package | Nodes | Production, ms | N1, ms | N1 total | Varying nodes | Resident draws | Worker, 1 step | Worker, 8 steps | Copies |
|---|---|---|---|---|---|---|---|---|---|
| glyph tiling 7,143, glyphs | 107,146 | 137.6 / 234.4 / 755.6 | 109.9 / 234.3 / 714.5 / 66.8 / 80.0 / 43.5 | 1,249 | 0 | 100,002 | 0 B | 0 B | 0 / 0 |
| glyph tiling 7,143, whole | 7,144 | 6.3 / 20.1 / 63.6 | 6.3 / 17.7 / 60.4 / 3.0 / 4.4 / 2.5 | 94 | 0 | 7,143 | 0 B | 0 B | 0 / 0 |
| `static_paths` 10⁴ | 10,101 | 6.0 / 16.1 / 60.6 | 4.9 / 22.2 / 47.7 / 4.1 / 4.9 / 6.3 | 90 | 0 | 20,000 | 0 B | 0 B | 0 / 0 |
| `W-math` | 2,385 | 17.1 / 14.2 / 18.2 | 30.2 / 16.4 / 17.6 / 0.8 / 1.9 / 0.1 | 67 | 2,384 | 0 | 3.51 MB | 27.96 MB | 1 / 8 |
| glyph tiling 715, glyphs | 10,726 | 15.4 / 34.7 / 87.5 | 8.7 / 25.1 / 82.7 / 4.6 / 6.7 / 5.5 | 133 | 0 | 10,010 | 0 B | 0 B | 0 / 0 |
| glyph tiling 715, whole | 716 | 1.4 / 3.3 / 9.1 | 0.6 / 1.7 / 5.5 / 0.2 / 0.2 / 0.3 | 8 | 0 | 715 | 0 B | 0 B | 0 / 0 |
| `vertex_form` | 36 | 0.4 / 1.1 / 3.3 | 0.3 / 0.9 / 3.0 / 0.2 / 0.0 / 0.0 | 4 | 19 | 16 | 59 KB | 473 KB | 1 / 8 |
| `foundation_seams` | 40 | 0.3 / 0.4 / 0.5 | 0.2 / 0.2 / 0.4 / 0.0 / 0.3 / 0.0 | 1 | 21 | 16 | 59 KB | 470 KB | 1 / 8 |
| `expr_surface` | 8 | 0.3 / 0.3 / 0.4 | 0.3 / 0.1 / 0.3 / 0.0 / 0.0 / 0.0 | 1 | 4 | 0 | 12 KB | 95 KB | 1 / 8 |
| `circle_area` | 5 | 0.1 / 0.3 / 0.2 | 0.1 / 0.1 / 0.1 / 0.0 / 0.0 / 0.0 | 0 | 3 | 1 | 7.5 KB | 60 KB | 1 / 8 |
| `camera_pixels` | 11 | 0.1 / 0.4 / 0.6 | 0.1 / 0.1 / 0.4 / 0.0 / 0.1 / 0.0 | 1 | 10 | 0 | 18 KB | 141 KB | 1 / 8 |
| `read_leaf` time | 204 | 0.2 / 0.6 / 2.3 | 0.1 / 0.6 / 3.4 / 0.1 / 0.2 / 0.0 | 4 | 201 | 0 | 301 KB | 2.39 MB | 1 / 8 |
| `read_leaf` read | 204 | 0.4 / 0.9 / 5.4 | 0.2 / 0.4 / 3.1 / 0.1 / 0.2 / 0.0 | 4 | 201 | 0 | 301 KB | 2.39 MB | 1 / 8 |

- The resident scene costs 1,464 bytes per node: 157 MB at 107,146 nodes and 14.8 MB for `static_paths`. A worker copies it once per shutter step it needs, so a 7,143-glyph scene with one moving node would cost a worker 157 MB at 1 step and 1.25 GB at 8. This is the evidence behind `D6`'s ruling and entry 15.
- **Opening as measured.** Opening first passes 100 ms between about 7,000 and 11,000 nodes:
  - `static_paths` (10,101 nodes): 90 to 93 ms over two runs;
  - glyph tiling 7,143 whole (7,144 nodes): 94 to 127 ms;
  - glyph tiling 715 glyphs (10,726 nodes): 133 ms.

  `SceneEvaluator::create` is 60 to 80% of it. N1's own three stages cost about 1.3 to 1.7 µs per node, and every example opens in under 5 ms. These figures came from two runs on a loaded host and are good to about ±30%.
- **Production beside N1 on `W-math`** (`pld-scene cost`): one run per step count, all 2,820 frames in order, one thread, each side on its own evaluator, load 16.

| Steps | `snapshot`, ms/frame | `snapshot` + `ir::frame_key`, ms/frame | N1 `describe`, ms/frame | N1 steps run per frame | N1 records made per frame |
|---|---|---|---|---|---|
| 1 | 1.62 | 1.90 | 0.72 | 518 | 2,336 |
| 8 | 17.53 | 19.97 | 6.06 | 4,146 | 18,695 |

  N1 still writes every one of the 2,337 path records in every frame. That is `D17`, and it belongs to `M3`.

### Proofs

| Proof | Command (on `palladion-cpu`) | Result |
|---|---|---|
| Same draws, kit corpus: 17 fixtures and the 9 read packages, each in all ten modes over every frame and two past the end (corpus below) | `ctest --preset release -R pld_scene` (self-check on) | 3 of 3 passed (`pld_scene_corpus_test` 26 of 26 in 7.2 s, `pld_scene_test`, `pld_scene_key_contract_test`); no warning from `cpp/scene/` |
| Same draws, `D9` packages at 1 and 8 steps in order, self-check on | `PALLADION_SELF_CHECK=1 pld-scene verify <pkg> --steps {1,8}` | every package, including `W-math` at 1 step: differing 0, refused one side 0, split 0, merged 0 |
| Same draws, `W-math` at 8 steps under the self-check, every frame (run by the dispatching session, binary built at `8be880098`, `palladion-cpu`, 2026-12-11 22:18:25Z to 22:23:04Z, 279 s) | `PALLADION_SELF_CHECK=1 pld-scene verify w_math.pldn --steps 8` | all 2,820 frames: differing 0, refused one side 0, split 0, merged 0, refused by both 0; scene copies 8; steps run 11,691,672; worker state 27,955,280 bytes; exit 0 |
| Same draws, `--all-modes` over every `D9` package | `PALLADION_SELF_CHECK=1 pld-scene verify <pkg> --all-modes` on the 12 packages other than `W-math`; on `W-math`, all 2,820 frames with the self-check off (the comparison is the oracle) and frames 0 to 239 with it on | 140 of 140 runs (14 package runs × 10 modes): differing 0, refused one side 0, split 0, merged 0; every run exited 0. The packages are both glyph tilings at both sizes, `static_paths` 10⁴, `W-math`, both `read_leaf` packages and the five examples |
| Keys: the five snapshot cases and ten built from packages (a hold; a beat shifted by whole frames; a frame inserted and deleted; a solve change through a cue; a colour; a position; a late animation on a constant node; ranks renumbered without reordering; a constant plot made to read a tracker that moves late; one digest resident and with every step varying), each judged at 1 and 8 steps: the frames with a key new to the base are the same under `sections_digest` as under `ir::frame_key`, and equal digests are equal production keys both ways | `pld_scene_key_contract_test` | 15 of 15 passed |
| Reads: (a) to (f) ported, (g) and (h) added, each in both directions within frames at 2 and 8 steps and between consecutive frames; each package also in all ten modes | `pld_scene_corpus_test`, `SceneReads.*` | passed |
| The copy counter: over a run of frames with one varying step, a worker's copies equal the shutter steps it needs (1, 2, 8) | `SceneReads.AWorkerCopiesTheSceneOncePerShutterStep` | passed |
| The tests can fail: with reads not followed in `varies.cpp`, the self-check aborts on the first stale scene ("frame 41 … node 2: property 0") and `verify` counts 21 to 47 differing frames per mode. With the layout pose and travel of a read in a frame not followed, (h) counts 47 differing frames per mode. Both mutations were reverted | the corpus test's `SceneReads` cases, by hand | caught |
| Sanitize build | `ctest --test-dir build/sanitize -R pld_scene` | 3 of 3 passed (the corpus in 49 s) (address and undefined-behaviour sanitizers, which abort on a finding; the self-check is always on there). The only warnings in the build are `cpp/eval/src/bake.cpp`'s `-Wmissing-field-initializers`, which predate this work |
| `N3`'s two additions | `SceneSteps.*` (camera, model, card plane, and a kernel's params at one and two slices); the golden test over the moved encoder | passed |

**The corpus** (`tests/corpus_test.cpp`, `tests/reads_test.cpp`, built with `cpp/eval/tests/`'s kit and included from where it is):
- fill and stroke, a fill and a stroke that stop showing;
- a resource trimmed from the identity, so that frame 10 is drawn inline at every shutter step, and a dashed resource;
- a glyph with two alternates whose Choice steps past its choices, read by a box;
- the view-group content of `view_group_scene.h` (a moving path, a trimmed and dashed path, a curve cut to the view, a moving warp, a morph with its style, glyphs, a box read in the group's frame) under a zooming, panning view group, with a lattice;
- the same content under a still view group, whose records are made at open;
- a fixed warp under a moving parent;
- curves: one constant, one reading time, one reading a tracker that moves late, and one long curve cut to the view under a moving parent; and an `ExprPath` reading time;
- an in-world card that moves while its content holds;
- a mesh, a kernel surface with time, read and runtime-input leaves, a directional and an environment light, an unlit mesh, and a moving perspective camera and a moving orthographic one, the first also at a non-default input;
- layout key poses and a travel;
- animated `ZIndex` and `PaintRank`, with a NaN in each;
- visibility, blinking and inherited, and inherited opacity;
- a spring, two zero-length steps at one instant, and a released clip;
- runtime inputs at their defaults and set;
- frames refused for an unresolved plot and for a non-finite scale;
- a constant plot that never resolves, its records resident (flagged at open and refused at every frame with the snapshot's message at each shutter step's time), alone, beside a moving node, and on an in-world card (where a Tier-1 draw names the frame's first instant, not the resident scene's time; a writer passing the scene's time there fails this variant).

### Carried from trunk

Not yet. #284 is open and `K5.d` is on its local branch only, so neither fixture set exists, and `N1` cannot close before both land (`D11`). `K5.d`'s entry point is marked in `writer.cpp`, shaped after `git show c3/v7-inline-f64-fix:cpp/eval/src/frame_snapshot.cpp`. Nothing is compiled against names that exist only there.

### Decisions the plan did not settle

- **A package in which nothing varies** (both glyph tilings, `static_paths`) gives a worker no scene at all. The resident scene serves every instant, and its overlay step is made once at open. The writer's one write into a scene, a framed product for a scene map, goes through one function that aborts if it ever reaches the published resident scene. The self-check ignores only the scene's `time` field there.
- **Resident records** are made at open for a Screen 2D node none of whose steps can vary. Everything such a record reads is the node's own steps or is reached through them: its transform and scene map through its parent chain's transform steps, its stroke scale and opacity through its paint step, a cut route through its trim's step, and a clipped curve's cut through its world transform. The one exception is a lattice, which also reads the view group's zoom: it is resident only when the view group's transform cannot vary. `D17` (`M3`) widens this to records kept between frames.
- **The repeat-frame shortcut** lives in `verify`, not in the worker. It reuses the previous description when `holds_between` says nothing can vary from the earlier frame's first shutter step to the later frame's last. `describe` stays a pure function of the frame.
- **`--all-modes` before `M3`**: the four threaded and memo variants run on one worker with no memo. Each is still a distinct run, and two of them (every step varying, shortcut off) already exercise distinct code.
- **The record writer reuses a clipped curve's cut** within a frame as `Realizer` does by default. It does not follow `set_clip_reuse(false)`, because that switch is the evaluator's test aid and gives the same bytes either way.

### Not verified

- macOS: nothing was built there (no build directory on this MacBook, and no run on the mini by instruction).
- `W-math` in all ten modes under the self-check over every frame: verified in all ten modes with the self-check off (the comparison with a second evaluator still runs on every frame), in all ten over frames 0 to 239 with it on, and at 8 steps in order over every frame with it on (the dispatching session's run, in Proofs). My own earlier run of that last command was stopped by its pid after about 20 minutes, under a load from other lanes, because it held up the sync to `palladion-cpu`; why it took so much longer than the dispatcher's 279 s is not known. At 279 s the full self-checked run suits a gate job, not a ctest, so it belongs with `scene-values` (`M4`); on demand it is `PALLADION_SELF_CHECK=1 build/release/bin/pld-scene verify <w_math>.pldn --steps 8` (or `--all-modes` for the ten runs).
- Nothing on `mini` or `palladion-l4`; no gate job.

### After review (the dispatching session's read of `bd37f1f7a..8be880098`)

- `scene3_steps` ignored a kernel's per-step `params`: a kernel surface whose model held and whose params differed per step counted 1. It now counts `params.size() / leaf_count`, and `SceneSteps` has the case at one and two slices.
- `Writer::card` gave a Tier-1 draw the scene's `time`, which for the resident scene is frame 0's: it now gives the frame's first instant, as `Realizer` gives `scenes_[0]`'s. The constant-unresolved-plot fixture gained an in-world card variant; with the old line restored, that variant fails the comparison with the oracle (`verify` reports differences in its modes), and it passes with the fix.
- Rerun on `palladion-cpu` after the fixes: `ctest --preset release -R pld_scene` 3 of 3 (corpus 7.2 s); sanitize `ctest --test-dir build/sanitize -R pld_scene` 3 of 3 (corpus 49 s); no new warning.
