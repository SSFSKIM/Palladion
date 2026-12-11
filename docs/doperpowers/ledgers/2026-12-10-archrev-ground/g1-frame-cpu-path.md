# G1 — The CPU frame path below the closed `ScenePackage` (as of `main` 22eb45f9, 2026-12-10)

Read-only map. Every fact cites `path:line` (repo-relative to the repository root unless absolute). **[inferred]** marks what I concluded rather than read. Doc shorthands: `Root` = `docs/doperpowers/specs/2026-12-05-palladion-design.md`, `Fnd` = `docs/doperpowers/plans/2026-12-05-p1-c1-foundation.md`, `Ldg` = `docs/doperpowers/plans/phase1-interface-ledger.md`, `P1` = `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`, `SP` = `perf/workloads/static_paths/README.md`, `GT` = `perf/workloads/glyph_tiling/README.md`, `K1f` = `docs/doperpowers/ledgers/2026-12-05-p1-c1-k1f-report.md`, `K9r` = `docs/doperpowers/ledgers/2026-12-05-p1-c1-k9-report.md`.

## 0. The headline facts for a "realize once, move only what varies" design

1. **Nothing is reused across frames on the CPU path today.** Every frame runs every evaluation step of every node (`cpp/eval/src/scene.cpp:1508-1511`), realizes a fresh object tree, packs it to a FlatBuffer, validates it, verifies it again and canonically encodes + BLAKE3-hashes all three sections (`cpp/eval/src/frame_snapshot.cpp:538-549,713-759`; `cpp/ir/src/keys.cpp:58-72`). `K1.e`'s "static path" reuses only *within one frame's shutter steps* (`cpp/eval/src/static_path.cpp:1-9`), and every built-in preset has `shutter_steps = 1` (`cpp/rhi/src/preset.cpp:84`), so in production it reuses nothing ("At one step the static path reuses nothing", `SP:46`).
2. **Static frames still pay full price.** The delegate computes snapshot + frame key for *every* frame, because the key is how reuse is detected (`cpp/render/delegate/src/delegate.cpp:319-327`). Only the GPU render is skipped for a run of equal keys.
3. **The "once" pieces that exist** are inside the evaluator: constant `Value`s and time-independent expressions folded at creation (`scene.cpp:316-346`); a non-varying `ParametricCurve`'s samplings cached per tolerance exponent (`scene_impl.h:170-186`, `scene.cpp` run_geometry `else` branch); a read-driven curve's last sampling slot (`scene_impl.h:188-210`); a non-per-instant `ExprPath` realized once (`scene_impl.h:211-213`); fixed warps realized once (`scene_impl.h:59-62,91-93`); clip start/end/capture memos computed once per evaluator (`scene.h:13-19,275-290`). Tier 1 caches meshes by hash and Slug card data by path hash across frames (`cpp/render/tier1/include/palladion/render/tier1/tier1.h:266-270`; `tier1.cpp:587-588`). Tier 0 rebuilds display lists and strips from scratch every rendered frame (`cpp/render/frame/src/frame.cpp:634-655`).
4. **The span-variance analysis you would need already exists**, but is wired only to shutter steps: `varying_steps(t0, t1)` decides, from binding-time facts and each track's sorted clip bounds/moving spans, which evaluation steps change over an interval (`static_path.cpp:61-111,180-188`). It is interval-generic, not shutter-specific. It is switched off wholesale for any package containing a morph (`static_path.cpp:149-153`). **[inferred]** It could classify "steps that vary between frame f and f+1" unchanged.
5. **Measured on the shipped examples** (section 5): between consecutive frames 9-11% of overlay draws change in the math scenes, 35% in `circle_area`, 84% under a 2D camera move; no consecutive pair changed inline-path *topology*; most changes are opacity, transform or inline point positions.
6. **Changing the key's composition is assigned to `C11`** (`Fnd:174`, `P1:439`), and reopens the frame cache, chunk addressing, `C6`'s committed render-key pins, static-interval detection, and the `X4` freeze (section 7).

## 1. The path, stage by stage

| # | Stage | Code | Data structure | Frequency |
|---|---|---|---|---|
| 1 | Package load | `PackageFrames::open` → `ir::parse_container(bytes, Verify::Full)` (`cpp/render/delegate/src/delegate.cpp:126-136`) | `ir::Container` over the `.pldn` bytes | **Once per daemon job**: each render/sheet/keys/frame/encode/pick job re-opens and re-verifies the package (`cpp/daemon/jobs/src/jobs.cpp:413-416`); no package or evaluator cache found in `cpp/daemon` **[inferred from grep]** |
| 2 | Evaluator creation | `SceneEvaluator::create` (`cpp/eval/include/palladion/eval/scene.h:230-238`); `Preparer` in `scene.cpp` | `SceneEvaluator::Impl` (`cpp/eval/src/scene_impl.h:287-430`): `NodePrep` per node (`:136-285`), `TrackEval`/`ClipEval` per track (`:77-121`), `order` (the read graph's step list, `:341`), `StaticPlan` (`:385-394`), compiled `Program`s, derived kernels (`:305`) | Once per job |
| 2a | Constant folding | `Preparer::value` (`scene.cpp:316-346`): a `Constant` is copied; an `ExprRef` that neither has time nor reads (`varies`, `scene.cpp:269-273`) is evaluated once at creation; otherwise its `Program` is kept | `ValueSource {values, program, reads, time}` (`scene_impl.h:39-44`) | Once |
| 2b | Step order | `read_graph` (`cpp/eval/src/reads.cpp:503-520`): **per node, one Property step per property id (`kProps`), plus Transform, Paint, Geometry** (`reads.cpp:22`); `Preparer` drops only properties no node in the package sets/animates/reads — every schema-v5 property (ids < `Value`, i.e. 23) is always active (`scene.cpp:402-415,577`) | `std::vector<EvalStep>` (`reads.h:141-148`) | Once |
| 2c | Static plan | `plan_static_path` (`static_path.cpp:148-178`) at the end of creation (`scene.cpp:633`) | `StaticPlan.maybe` (steps that may ever vary), per-track `bounds`/`moving` | Once |
| 3 | Evaluation | `Impl::evaluate(t)` = `blank_scene(t)` then `run_step` for **every** step in `order` (`scene.cpp:1497-1511,1523-1580`) | `EvaluatedScene {time, nodes[], reads[], has_read[], in_frame}` (`scene.h:162-174`); `EvaluatedNode` = world, local, 31×4 double properties, visible, opacity, stroke_scale, embedding, domain, `NodeGeometry`, bounds, local_bounds (`scene.h:135-160`). **[inferred]** ≈1.4 KB per node, copied from `blank` per frame | Per frame (and per shutter step, see §4) |
| 4 | Realization | `Realizer` (`frame_snapshot.cpp:126-521`): `run()` builds `tier1()`, `view()`, `overlay()` (`:151-157`) | FlatBuffers object API tree `S::FrameSnapshotT` (heap `unique_ptr`s per draw) | Per frame |
| 5 | Serialization | `realize()` → `FlatBufferBuilder(4096)`, `ForceDefaults(true)`, `FrameSnapshot::Pack` (`frame_snapshot.cpp:538-549`) | `std::vector<uint8_t>` (root `FrameSnapshot`, `cpp/ir/schema/snapshot.fbs:235-239`) | Per frame |
| 6 | Producer check | `validate_snapshot(bytes, n, producer_snapshot_checks())` (`frame_snapshot.cpp:752`; `cpp/ir/include/palladion/ir/snapshot.h:33-57`) — `Producer` skips the per-step canonical comparison and the FlatBuffers verifier below 4 MB; `Full` under self-check | diagnostics | Per frame |
| 6a | Self-check (debug/sanitize/`PALLADION_SELF_CHECK=1`/release ctest) | realizes the frame again through the reference path and aborts on any byte difference (`frame_snapshot.cpp:731-738`; `kReferenceEvery = 1`, `:529`) | — | Per frame, only under self-check |
| 7 | Frame key | `ir::frame_key(span)`: FlatBuffers `Verifier` again, then `section_hashes` = `canonical_hash` of view, tier1, overlay, then `H("palladion.frame-key.v1", view, tier1, overlay)` (`cpp/ir/src/keys.cpp:58-72`) | 3 × `Hash` + 1 | Per frame |
| 7a | Canonical encoding | plan-driven encoder compiled once from the binary schema; reflective encoder is the definition (`cpp/ir/include/palladion/ir/hash.h:27-52`; `cpp/ir/src/encode_plan.cpp`) | byte stream streamed into BLAKE3 | Per frame |
| 8 | Render key | `H("palladion.render-key.v1", frame key, preset key, render epoch)` (`keys.cpp:89-91`); epoch = build id, shader pack, colour config, device fingerprint (`keys.cpp:80-87`) | `Hash` | Per frame |
| 9 | Reuse / cache lookup | `render_frames` (`delegate.cpp:319-350`): equal to previous frame key → `Reused`; optional non-adjacent `repeat` map (`:316-317,330-332`); else frame-cache `load(render key)` (`:335`); else `delegate.submit` (`:342`) | `FrameCache` file per render key (`cpp/render/delegate/include/palladion/render/delegate/frame_cache.h:1-10`) | Per frame |
| 10 | Renderer entry | `FrameRenderer::submit`: **`validate_snapshot(..., Full)` again** (`cpp/render/frame/src/frame.cpp:608`), Tier 1 `prepare` (`:617-628`), Tier 0 `overlay_lists` + strip build per overlay step (`:634-655`) | Tier 0 display lists, Tier 1 `Prepared` | Per rendered frame |

So a rendered frame's bytes are verified/checked up to three times (producer check, `frame_key`'s Verifier, renderer `Full`), and a reused frame still pays stages 3-9.

## 2. Binding time in practice

- **Spec:** `Root:61` `[binding]`: "Every IR node carries one of three binding times (`Constant < RuntimeInput < Time`), enforced by transitive `{has_runtime_input, has_time}` checks."
- **Not stored in the package.** `cpp/ir/schema/expr.fbs:4-5`: "Binding-time flags (has_time, has_runtime_input) are computed by the validator, never stored." Reads take the binding time of what they read, transitively, also never stored (`expr.fbs:19-24`). Only `baked_sink` (a schema attribute on fields baked at build) is in the schema (`cpp/ir/schema/common.fbs:25-31`).
- **Run-time representation:** `NodeFacts {has_time, has_runtime_input, has_read, ...}` per ExprGraph node (`cpp/eval/include/palladion/eval/expr_graph.h:62-69`); `facts_through_reads` carries time/input through `Read` leaves (`reads.h:93-95`). The evaluator reduces this per value to `ValueSource.time`/`.reads`/`.program` (`scene_impl.h:39-44`), per clip to `ClipEval.holds` (`:104-108`), per node to `curve_time`, `surface_time`, `expr_path_time`, `curve_varies`, `surface_varies` (`:174-218`).
- **Binding time of a property is not just its expression.** A property with a track is time-varying piecewise: the static plan treats it as varying over a span only if a clip starts/ends inside it or a "moving" clip runs over it (`static_path.cpp:58-67,154-174`). RuntimeInputs are fixed per evaluator (`scene.h:233-234`), so at run time they behave as constants.
- **K1.e (what it built).** `cpp/eval/src/static_path.cpp` (carried by C3 `V1`, PR #96, `Fnd:174`, `Ldg` row 116). Within one frame's shutter interval, later steps start from a copy of step 0's scene and rerun only `varying_steps(t0, t1)` (`static_path.cpp:190-210`). Decided "from the package ... and the frame's interval, never from values" (`:7-9`). Off for any package with a morph (`:149-153`). Also replaced the overlay's per-step canonical-encoding comparison with field-by-field bit comparison (`frame_snapshot.cpp:85-124`). Scope boundary (binding at the lane): "Reuse across time for a node between two of its clips, an incremental snapshot and any change to the frame key's composition are left to `C11`" (`Fnd:174`). There is no K1.e report file; results are in `SP:31-44` and `GT:112-121`.
- **K1.f (what it built).** `K1f`, PR #48 (`622d6bc`) + #53: a canonical encoder driven by a plan compiled once from the binary schema (the 17 tables a snapshot reaches), byte-identical to the reflective encoder, "No key changed" (`Fnd:175`; `K1f:15-21`); self-check comparing both (`K1f:22-24`); `SnapshotChecks::Producer` vs `Full` (`K1f:25-30`); load-time enum/union walk (`K1f:111-120`).
- **The request's phrase "evaluating once the nodes whose inputs are all constant"** matches `Fnd:174`'s "A step whose inputs never change is to be evaluated once" — but what was built evaluates it once *per frame* (at step 0) rather than once per evaluator. A constant step still runs every frame: `run_step` re-copies its folded value (`scene.cpp:1528-1540`), recomposes its local/world matrix (`:1544-1554`), and re-derives paint (`:1556-1563`) and geometry (`:1565-1567`).

## 3. The frame key

- **Bytes hashed.** `canonical_encoding` of each section: tables tagged by type name, fields by id in id order, `non_semantic` fields skipped, scalars as exact little-endian bits (absent = default), strings/vectors length-prefixed, a presence byte before every sub-table/struct/union (`hash.h:27-39`). `canonical_hash` = BLAKE3("palladion.canonical.v1" ‖ encoding) (`hash.h:50-52`). It is independent of FlatBuffer layout, so it is **not** a hash of the snapshot bytes.
- **Composition.** Three section hashes (view, tier1, overlay), then `frame key = H("palladion.frame-key.v1", view, tier1, overlay)` (`keys.h:4-5`; `keys.cpp:58-64`). It is **not per draw**. Entity ids are `non_semantic`, so outside the key (`snapshot.fbs:48-54`).
- **"Values, not timestamps."** `Root:85`; binding form `Fnd:166`: absolute time enters only through an explicit `Time` leaf, and clips evaluate at clip-local integer Flicks. In code: `scene.h:21-29` and `keys.h:13-15`. The snapshot holds no time or frame index. Kernel `Time` leaves are written as their value in seconds (`frame_snapshot.cpp:394`), so an `ExprIR` surface reading absolute time has a time-dependent key by value.
- **One encoding per frame** (`Fnd:169` `[binding]`; `snapshot.fbs:9-19`): every per-step vector is length 1 iff all entries are bit-identical, else n; "were the collapse optional, the same pixels could carry two frame keys."
- **Uses of equal keys, and where they live:**

| Use | Keyed on | Where |
|---|---|---|
| Static interval reuse (adjacent equal frame key → reuse the previous frame's pixels) | frame key | `delegate.cpp:327-329`; doc `Fnd:173` |
| Non-adjacent repeat (`RenderOptions::repeat`) | frame key | `delegate.cpp:316-317,330-332` |
| Frame cache (`palladion.frame-cache/1`) | render key, under `frames/<epoch16>/<hh>/` | `frame_cache.h:1-10`; `delegate.cpp:335`; `jobs.cpp:419-424`; hold upload in encode `jobs.cpp:821-824` |
| Chunk keys | render keys of frames + encode preset | **doc only** (`Root:85`, `P1:372`, C7); no code found (grep for "chunk key" in `cpp`/`python`) |
| Conditioning staleness fast path (C6-D10) | render key, pinned in committed lockfiles | `python/palladion_materializer/src/palladion_materializer/conditioning.py:1-10,114-118,140-145`; `engine.py:183-258` (via `palladion keys`) |
| `palladion keys` job / `pld-ir keys` | frame + render keys; `pld-ir` also prints section hashes | `jobs.cpp:1022-1088`; `cpp/ir/tools/pld_ir.cpp:305-316` |
| C5 static-view reuse on view+tier1 hashes | section hashes | doc only (`keys.h:29-30`, `Fnd:168`); `section_hashes` has no non-tool caller (`keys.cpp`, `pld_ir.cpp:310`) |
| Review artifacts | — | `Root:85` lists review-artifact reuse; the sheet job goes through `render_frames` and so the frame cache (`jobs.cpp:638`); lint and dump do not key on anything (`jobs.cpp:1090-1125`) |

## 4. Shutter steps

- **Step times:** step s of n at `frame_start + floor(s·len/n)` (`scene.h:292-295`).
- **Evaluation:** `evaluate_steps` evaluates step 0 in full; if `varying_steps(t_first, t_last)` is empty, the frame is that one scene; otherwise each later step copies step 0's `EvaluatedScene` and reruns only the varying steps (`static_path.cpp:190-210`). The plan off (morph) means every step is evaluated in full (`:192-195`). Reference path (self-check) evaluates every step (`frame_snapshot.cpp:131-134`).
- **Per step vs not.** Per step: camera steps, Tier-1 `model`, card `plane`, overlay steps, kernel params. Everything else is read at step 0 (`frame_snapshot.cpp:11-12`; `snapshot.fbs:56-59`), including materials, lights, which draws/cards exist, and card draws (`frame_snapshot.cpp:333-454`).
- **Collapse:** matrices by `memcmp` (`frame_snapshot.cpp:67-72`); camera steps by bits (`:487-497`); kernel params per slice (`:390-403`); overlay: realize every step's draws, then `same_step` (field-by-field bits, `:92-124`) or, on the reference path, canonical encodings (`:306-318`). Held → `steps.resize(1)` (`:319`).
- **Within-frame memo:** a clipped curve is cut once per frame while its inputs hold bit-identical across steps (`drawn_once`, `frame_snapshot.cpp:194-207`), never kept past the frame (`:518-520`).
- **Renderer side:** Tier 0 rasterizes 1 or n overlay steps (`frame.cpp:646-651`); Tier 1 runs its 3D pass once when every per-step vector of view + Tier-1 has length 1, else once per step (`frame.h:12-17`).
- **In production n = 1** for every built-in preset (`cpp/rhi/src/preset.cpp:84`).

## 5. What kinds of per-frame change exist

### 5a. From the IR (`cpp/ir/schema/package.fbs:32-74`; `static_path.cpp:37-46,73-111,116-144`)

| Varying property / source | Snapshot effect | Class |
|---|---|---|
| Translation, Rotation, Angle, Scale; layout travel/pose (`static_path.cpp:83-100`) | `Draw2D.transform` (and `scene_map` under the view group), `Tier1Draw.model`, card `plane`, camera `view_from_world` | transform only. Exception: a `ParametricCurve` resamples when its world stretch crosses a power-of-two tolerance (`scene.cpp` run_geometry; `static_path.cpp:134-141`), and a view-clipped curve is re-cut to the view box (`frame_snapshot.cpp:194-207`; `curve_clip.h`) → positions **and topology** **[inferred]** |
| A 2D camera move (view group) | every overlay draw under it changes transform + `scene_map`; StrokeScale changes stroke width (`snapshot.fbs:202-206`; measured in `camera_pixels` below) | transform / paint |
| Opacity, Visible (crossing 0), FillOpacity/StrokeOpacity/StrokeWidth crossing 0 | draw added or removed (`frame_snapshot.cpp:28-29,236-240`) | **draw-list topology** |
| Opacity, FillColor, StrokeColor, FillOpacity, StrokeOpacity, StrokeWidth, StrokeScale | `opacity`, `paint.color`, `stroke.width` | paint only |
| ZIndex | paint order of siblings (`frame_snapshot.cpp:182-192`) | draw-list order |
| TrimStart/TrimEnd, DashOffset | resource draw switches from `PathGeometry` (hash) to `InlinePath` (`frame_snapshot.cpp:19-23,139-146`); a partial trim/dash changes the verb list **[inferred]** | geometry topology |
| MorphProgress | inline path per frame; morph also writes style (fill/stroke) at its geometry step (`static_path.cpp:149-151`) | positions (topology per bake **[inferred]**) + paint |
| WarpClip (Geometry track) | inline path per frame, unless the map is fixed (`scene_impl.h:59-62,91-93`) | positions **[inferred]** |
| Time-varying `ParametricCurve` / read-driven curve | adaptive resample per instant (`scene.cpp` run_geometry) | positions and topology |
| `ExprPath` with `per_instant` | inline path per instant (`scene_impl.h:211-213`) | positions **[inferred: count fixed by structure]** |
| Choice (Glyph alternates, C3 AD9) — the only time-varying *typeset* content; text is typeset at build (FD3, `Fnd:134-139`) | `PathGeometry` hash swaps to another pre-built outline, or the draw vanishes at the empty choice (`scene_impl.h:234-267`) | resource swap |
| `ParametricSurface` reading Time/reads | `KernelGeometry.params` only (`frame_snapshot.cpp:385-404`); grid fixed by u/v samples | GPU-evaluated positions |
| BaseColor/Metalness/Roughness/Emission; lights; camera FOV/ortho/near/far/exposure | `Material`, lights, view | paint / view |

### 5b. Measured on the examples (`pld-ir`, CPU only, no build)

Tool: `pld-ir keys <pkg>` prints per-frame `frame_key` + per-section hashes + snapshot BLAKE3 (`cpp/ir/tools/pld_ir.cpp:22-28,305-316`); `pld-ir snapshot <pkg> --frame f` dumps one snapshot as JSON with exact float bits (`:29-30,284-298`). The `main` release `pld-ir` here (`build/release/cpp/ir/pld-ir`, built 12-07) reads schema 7 and refuses current packages (schema 24). I used `.claude/worktrees/c3-v3-camera-relative/build/release/cpp/ir/pld-ir` (built 2026-12-10 15:26, branch commit `86579d01`, not on main). Packages came from today's gate run, `~/.local/share/palladion-gate/runs/20261211-043437-c1-twelfth-lander-25f1423-80526/mac/examples/artifacts/` (`camera_pixels` is from that run's lane; it is not in `main`'s `examples/SUPPORTED`). Shutter steps were 1. Scripts are in `~/.local/share/palladion-archrev/ground/tmp-g1/` (`an.py`, `dump.sh`, `cls.py`).

Section-level, consecutive pairs (`an.py`):

| Scene | Frames | Distinct frame keys | Pairs with no change | Pairs: overlay only | tier1(+overlay) | view changed |
|---|---|---|---|---|---|---|
| foundation_seams | 1696 | 343 | 1353 | 297 | 45 | 1 |
| expr_surface | 540 | 540 | 0 | 0 | 539 (96 also overlay) | 0 |
| vertex_form | 522 | 486 | 35 | 486 | 0 | 0 |
| circle_area | 331 | 91 | 240 | 90 | 0 | 0 |
| camera_pixels | 180 | 151 | 29 | 150 | 0 | 0 |

Gate `frames.json` for the same run agrees on distinct keys (343/540/486/91/151).

Draw-level, over the consecutive pairs that changed (`cls.py`; draws matched by entity, fill/stroke and occurrence):

| Scene | Overlay draws/frame (by hash / inline) | Inline points/frame | Draws changed / unchanged | Change kinds (draw-pair counts) |
|---|---|---|---|---|
| foundation_seams | 24.1 (22.5 / 1.7) | 707 | 892 / 8649 (9%) | opacity 862, transform 30, draws added 14; Tier 1: cards 45, material 44; view 1 |
| expr_surface | 2.8 (2.8 / 0) | 0 | 141 / 1377 | opacity 141; Tier 1: **kernel params only** 539 |
| vertex_form | 26.2 (24.3 / 2.0) | 365 | 1355 / 11256 (11%) | **inline positions only** 594, opacity 503, transform 259, added 13 |
| circle_area | 4.3 (4.3 / 0) | 0 | 145 / 270 (35%) | opacity 145, added 5 |
| camera_pixels | 5.0 (3.8 / 1.2) | 56 | 628 / 120 (84%) | transform 599, stroke width 180, scene_map 45, inline positions 29, added 2, removed 2 |

No consecutive pair in these five scenes changed an inline path's verb list, swapped a resource hash or switched hash↔inline. Snapshot sizes at mid-scene: 12.3 KB, 1.0 KB, 6.4 KB, 1.0 KB and 1.5 KB respectively, against packages of 20-192 KB.

## 6. Consumers of `FrameSnapshot` and `EvaluatedScene`

| Consumer | Reads | Cite |
|---|---|---|
| `FrameRenderer::submit` (K6 frame entry) | whole snapshot, `Full` validation; `Tier1Pass::has_content`, `reads_view_transform`; `background` (`background_linear`) | `frame.cpp:599-690`; `frame.h:1-19` |
| Tier 0 `overlay_lists` | `view.frame_size`; `overlay.steps[].draws[]`: geometry (PathData by hash, or inline), transform, fill_rule, stroke, paint, opacity; `entity` only for the entity buffer | `cpp/render/tier0/include/palladion/render/tier0/overlay.h:1-60`; `frame.h:18-19` |
| Tier 1 `prepare` | tier1 draws (mesh/kernel by hash, model, material, translucent, domain, double_sided), cards (plane, draws, domain), lights, environment, view camera steps and exposure; caches meshes and Slug data by hash | `tier1.h:259-282`; `tier1.cpp:587-588` |
| Render delegate | snapshot bytes → `frame_key`, `render_key`; whole bytes compared when `entity` | `delegate.cpp:319-350` |
| Daemon jobs `render`, `sheet`, `encode`, `frame`, `pick` | via `render_frames` | `jobs.cpp:494,638,808,975,1163` |
| Daemon `keys` job | snapshot → frame key, render key, plus `clips_within` | `jobs.cpp:1022-1088` |
| Lint `OFF_FRAME` | **EvaluatedScene of every frame**: `embedding`, `visible`, `opacity`, `geometry.kind`, `bounds` | `cpp/daemon/lint/src/lint.cpp:22-33,79-86` |
| Layout dump (`dump` job) | EvaluatedScene at listed frames: `bounds`, `embedding`, `Visible` and `ZIndex` properties, `visible`, `opacity` | `lint.cpp:88-135`; `jobs.cpp:1108-1125` |
| Overlay → PDL (K4 exact reference) | snapshot overlay + view (refuses Tier-1 content or >1 overlay step) | `cpp/daemon/lint/include/palladion/daemon/lint/overlay_pdl.h:1-24`; `cpp/daemon/lint/tools/pld_overlay_pdl.cpp:114` |
| `pld-ir keys/snapshot/evaluate` | snapshot sections; EvaluatedScene world/visible/opacity/properties/geometry | `pld_ir.cpp:22-46,305-316,333-372` |
| Build-time: validate, morph bake, range evaluator (V8), layout stages | `SceneEvaluator::evaluate`, `evaluate_in`, `clip_memo` (`defer_missing_bakes`) | `cpp/eval/src/validate.cpp:1558-1561`; `morph_bake.cpp:1291-1335`; `range.cpp:1226-1285` |
| Captures / clip memos (inside eval) | partial scenes, S1/S2 states | `scene_impl.h:348-377`; `captures.h` |
| Hand-built snapshots: closed-form reference fixtures (K4), `pld-w3d` perf tool | build `FrameSnapshotT` directly; `validate_snapshot` | `tests/reference/closedform/src/closedform.cpp:253`; `perf/tools/w3d/tools/pld_w3d.cpp:378` |
| `perf/tools/cache/pld_cache_cost.cpp` | snapshot → frame key | `:245-246` |
| C6 materializer | render key via `palladion keys`; pixels via `palladion render` | `engine.py:183-258`; `conditioning.py:110-145` |
| C4/C5 (Y10 capture) | do not read the snapshot; read the 3D pass buffers per step through `FrameInput::capture` | `frame.h:32-49`; `Fnd:504` |

## 7. Contracts and dependants (what a change reopens)

| Contract | Binds | Cite | Built on by |
|---|---|---|---|
| I2 binding times | 3 binding times, transitive checks | `Root:61` [binding] | FD3/FD4, K1.b validator, K1.e |
| I3 purity | frame = f(package, t, settings) | `Root:79` [binding] | FD6, K9 delegate, FD15 same-host rows |
| I3 render-key caching | 4 uses; values not timestamps; chunks by render keys | `Root:85` (advisory; property gated by G6) | C7, C6, K9.c |
| I5 staleness never spends | unchanged conditioning render keys → reuse | `Root:121` [binding] | C6-D10 |
| X4 freeze | EvaluatedScene, FrameSnapshot, frame/render key, epoch, entity buffer frozen at P1 close | `Root:223` | P2-P5 |
| FD6 delegate purity | delegate reads only snapshot, preset, hashed resources, device | `Fnd:165` [binding] | K6, K9, K7 |
| FD6 beat shift keeps keys | Time only via Time leaf; clip-local Flicks | `Fnd:166` [binding] | K1.c/d, C3 AD6, G6 |
| FD6 EvaluatedScene | view-independent float64 per node | `Fnd:167` (advisory) | lint, layout dump (C8), pld-ir |
| FD6 FrameSnapshot sections | 3 sections, frame key = H(section hashes) | `Fnd:168` | C5 static-view reuse, K5, K6, K8 |
| FD6 one encoding | 1-or-n per-step vectors; required fields; sentinel camera | `Fnd:169` [binding] | K4 fixtures, K5, K6 run detection, K8 |
| FD6 key composition | render key = H(frame, preset, epoch) | `Fnd:170` [binding] | K9.a, C6, C7 |
| FD6 static intervals | runs of equal frame keys rendered once | `Fnd:173` | K9.c, C7 |
| FD6 K1.e / K1.f | static path byte-identical on/off; plan encoder same bytes; cross-time reuse, incremental snapshot, **key composition → C11** | `Fnd:174-175`; `Ldg` row 116 | C3 V1, C11 |
| FD6/FD14 frame cache | one file per render key, `palladion.frame-cache/1` | `Fnd:176,275`; `Ldg` row 77 | C7 eviction |
| FD14 `palladion keys` | `{render_epoch, preset_key, frames[{frame, frame_key, render_key}]}` | `Fnd:278`; `Ldg` row 76 | C6 M4, C3 V3 |
| Y3 | FrameSnapshot, keys, delegate purity; owner K1, consumers K4-K9 | `Fnd:497` | all render children |
| Ledger row 33 | EvaluatedScene + FrameSnapshot (X4), keys, entity ids outside key | `Ldg` row 33 | C2, C4, C5, C7, C11 |
| C6-D7 / C6-D10 | lockfile `conditioning[i].key` = render key (committed); staleness by render key | `docs/doperpowers/plans/2026-12-05-p1-c6-materializer.md:193-204,289-302` | C6 |
| C3 AD6 "Keys", V7 curve clip, V10 beat-shift | key soundness by value; clip cut at snapshot write | C3 plans (`p1-c3-authoring-math-charts.md:161-171`; `p1-c3-v7-plots.md:46,83`; `p1-c3-v10-parity.md:62`) | C3 |

**What changing the snapshot or key contract would reopen** (assembled from the above):
- the schema version bump and the owner's ruling (`Fnd:124`; `Ldg` rows 11, 62);
- the one-encoding rule and everything keyed on it: `validate_snapshot`, K4's hand-built fixtures, K5/K6 run detection, K8 collapse;
- `C11`'s ownership of key composition (`Fnd:174`, `P1:439`);
- K1.f's plan-vs-reflective self-check (`Fnd:175`);
- every frame-cache entry and chunk — misses, not errors. The epoch already turns over on every engine rebuild (`Fnd:170`);
- C6's committed render-key pins: every pin falls to the perceptual-compare path, which re-renders but never spends (`Root:121`);
- A2/A4/G6/FD15 acceptance rows (beat shift keeps keys; cached equals `--no-cache`; shuffled order bit-identical);
- C5 static-view reuse on section hashes;
- the X4 freeze;
- delegate purity: any new render input must enter the snapshot, the preset, a resource or the epoch.

## 8. Measured costs

| Figure | Unit | Machine | Cite |
|---|---|---|---|
| ~2.4 µs per node per shutter step at 10⁴ nodes (25.6 ms/frame), 3.4 µs at 10⁵ — whether or not the node moves | evaluator per node per step | L4 | `Fnd:174`; `P1:439` |
| 10⁴ static paths, 1 step, after K1.e: eval 4.9, realize 5.2, serialize 2.8, keys 3.9, check 0.2 (≈17 ms/frame) | ms per frame by stage | L4, load 1.2-2.1 | `SP:65` |
| W-math (2,337 paths), 8 steps after: eval 1.0, inheritance 1.9, realize 4.5, serialize 2.4, keys 3.2, check 0.1 | ms per frame | L4 | `SP:63` |
| 10⁴ static paths: 1 step 16.98, 8 steps 16.43 (from 143.87); W-math 1.84 / 13.11 (from 22.69) | ms per frame | L4 | `SP:41-44` |
| K1.f: 10⁴ paths 1 step 31.0 → 17.4 (key 13.0 → 4.2, check 5.1 → 0.21); W-math 2.92 → 1.86 | ms per frame | L4, quiet | `K1f:73-83` |
| Canonical bytes straight from the producer would save ≤2.3 ms of 17.4; BLAKE3 ~1.9 ms; ~310 bytes per 2D draw, mostly type names | per frame / per draw | L4 | `K1f:89-92` |
| Evaluator + snapshot ≈2.8 ms/frame on a W-math-sized scene at 1 step (10.2 at 2) | per frame | L4 | `docs/doperpowers/ledgers/2026-12-05-p1-c1-k1-report.md:27` |
| Plot resampled per frame: 6.2 ms (t·sin t), 0.49 ms (tan) | per frame | "mac release" | same file `:27` |
| Curve reuse slot, held frames: sin(6t) 0.19 → 0.004 ms (1 step) | per frame | L4 | `SP` ("V1's curve reuse") |
| Glyph tiling snapshot: 715 whole 1.2, 715 glyph 17-19, 7143 glyph 220-237 ms/frame; evaluator creation 94-129 ms / 1.4-1.5 s | per frame / per package | L4 | `GT:56-61` |
| Mini, 715 eqs: evaluator creation 69-70 ms (glyph); snapshot 5.4-5.5 ms (glyph), 0.4 ms (whole) | | mini | `GT:71-78` |
| Frame cache warm hit ≈1.0-1.3 ms/frame; cold write 2.6-5.1 ms/frame (master-1080p) | per frame | mini / L4 | `K9r:198-215` |
| Tier-0 CPU strips, W-math: 0.79/1.16 ms (L4, 1080p/4K), 0.51/1.29 ms (mini) | per frame | L4 / mini | `Fnd:317` |
| **This session**: `pld-ir keys` whole process (open + create + every frame's snapshot + section hashes + frame key + bytes BLAKE3), best of 5 ÷ frames: foundation_seams 78 µs, expr_surface 21 µs, vertex_form 102 µs, circle_area 25 µs, camera_pixels 48 µs | per frame, an upper bound (it includes startup) | MacBook (M1 Max per `P1:87`), shared, load ~10-12, worktree build `86579d01` | `an.py` above |

Not found in any record: BLAKE3 throughput alone; a MacBook figure for evaluator or snapshot stages; a per-node realize cost separate from the stage table.

## 9. Code and documents that disagree (trust the code)

- `Fnd:168` puts "shutter" in the view section. `ViewSection` holds `background`, `frame_size`, `exposure_ev100` and `steps` only (`snapshot.fbs:84-96`); n is the preset's.
- `snapshot.fbs:124-126` says `leaf_count` counts "Time and RuntimeInput nodes". The same table's `params` comment (`:117-118`) and the code (`scene_impl.h:127-129`, `frame_snapshot.cpp:393-396`) include Read leaves too.
- `Fnd:174`'s "A step whose inputs never change is to be evaluated once" was built as once per frame across shutter steps, not once per evaluator (`static_path.cpp:1-9`; `SP:46`).
- `Root:85` and `keys.h:29-30` describe chunk keys and C5's section-hash reuse; neither has code on `main`.
