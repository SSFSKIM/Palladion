# C12.N3 — The Frame Graph and the Execution Plan: execution plan (2026-12-11)

> **Cites:** `docs/doperpowers/specs/2026-12-11-below-package-design.md`, child `N3`, `parent-pin: b1bf396b6e613a4267b2560c3a0f87d9b857d5b6 (sha256:3d43ae61a188bad3584b1396e978905ce16a02459692656c91cdca7c166377a5)`. That section (purpose, acceptance, edges, contracts, inheritance) and what it names (4.4, 4.11 to 4.13; `B1`, `B9`, `B10`, `B11`, `B19`; `NX2`, `NX4`, `NX6`, `NX8`) are the design and the acceptance. This file is their execution: what the section leaves open, settled against the code and against the plans of `N1` and `N2`, and the milestones. It restates none of the design. The composite has one writer, `C12`'s session; a contract question, a change to acceptance, or anything that touches another child's paths goes there before it lands, and the binding sentence stands until that writer rules. The last section lists what this plan asks of the writers above it.

## Purpose

When `N3` is on trunk, a frame below the package is two values and a rule between them. The first is a graph of typed products built from `N1`'s frame description, whose hash is the frame key. The second is an execution plan lowered from that graph, which is the same value whatever is cached, whatever frames are produced beside it and in whatever order. Every engine pass, and every pass a later child or a package adds, is a node of the first with implementations registered for the second. `N4` ports the present passes as such implementations, `N5` the 2D function, `N6` package kernels; none of them writes frame-loop code to place a pass.

Nothing of production renders through it yet. It is seen working on graphs of its own, with test kernels this child owns, by one gate job that runs every property on every executor:

    tools/gate run graph-check --host mac,l4,linux

and, on a machine with no GPU, by `ctest --preset release -R '^pld_graph_'`, which proves the types, the key, the preset and the plan with no device.

Terms. A **node kind** is an operation with a meaning (the 3D view, a composite, a filter). A **node** is a kind with parameter values and inputs. A **product** is what a node's output port holds; its **type** is what it means (4.12's four parts) and its **form** is how it is stored. An **implementation** is code registered for a node kind that turns a node into passes. A **plan** is the lowering's output before sizes and cache state; an **instance** is a plan made into pass graphs for one frame (`NX4`). A **root** is an output a job asked for.

## Progress

- [x] (2026-12-11) `NX4`'s form and the device classes read twice in `N2`'s plan (the draft and the final form), seven real cases lowered against them by hand; the composite's writer ruled on both reads (the design's `NX4` row at the pin).
- [x] (2026-12-11) Stage 1: the residue settled against trunk and against the plans of `N1` and `N2`; this plan written and self-reviewed.
- [x] (2026-12-11) One buildability read by `doperpowers:adversarial-reviewer`. Its eight findings are folded: what a retry carries and when a segment is rejected (its first: a frame-private overflow had no cutoff); what the members of an identity group must share, and the specialised package form as a fused form; a kernel's texture fields as ports or resources, never hashed as handles; a producer unit's ancestors and its admission; `T10` made transitive, and a read outside the scene's frames; `frame_size` on the composite, for blank frames; two proofs moved or made able to fail; three flow-back entries added.
- [x] (2026-12-11) The plan read and accepted by `C12`'s writer at `ffaf3452e`; its sixteen entries applied in the design at the pin above, publish-or-keep (entry 13) and the seed from the node's hash (entry 15) among them; `N2` took request 5 whole. `N1` took request 4 whole.
- [x] (2026-12-11) `M1` — the node's logical half, the key, the preset: built and reviewed on the branch `c12/n3-frame-graph`, not landed. The branch is `origin/main` with the two reviewed heads merged that wait for the twenty-second landing (`N1`'s at `1e06c73b3`, `N2`'s at `399af8a2f`); `M1`'s range starts at `27d6e5377`. Its commits, in order and with no fix-ups: the schema hunk of request 1 alone, for the schema owner's read; the library and its tests; the build line of request 2; the report. The hashes are in the report beside this file. Release and sanitize, 9 of 9 each, on `palladion-cpu` at `5eba2e5e7` (the four `pld_graph_` tests, `pld_ir_test`, `pld_rhi_preset_test` and the three `pld_scene` tests). `doperpowers:review-code` at `high`, three rounds: the first incorrect on one finding (nothing held the roots to the picture node), fixed by the `roots` check; the second and third correct, their nits fixed; every fix folded into the library's commit. What the review and the build changed in `NX6`'s text is in this file: `T6`, `T12`, `roots`, `Data` ports, `wiring`, and a list port's encoding. Accepted as closed on the branch by `C12`'s writer. The branch is pushed for the schema owner's read of the schema commit. Its pull request opens when the twenty-second landing is on `main` and `main` is merged into the branch, so that it shows this child's range alone; the branch follows `main` by merge from then on.
- [ ] `M2` — the plan and its instances, proved on the CPU. Started 2026-12-12 on `C12`'s writer's word, on the same branch and terms as `M1`: CPU only, no device, nothing pushed beyond `M1`'s range until its close and that writer's word. The key's edit cases link once `N1`'s pull request #288 is on trunk; else they join `M4`.
  - (2026-12-12) The lowering, the test implementations, the stand-ins for today's kinds and `pld-graph` build at the unreviewed head `1d8ec0f6d`; the proofs, the sanitize build and the review are to come. **The planning cost, untimed** (`palladion-cpu`, one thread, 1920 by 1080, one-minute load 13.2, median of 15 batches, class `vulkan_core`; `apple_tile` within 3%). What `N3` costs a frame whose plan is in the memo (the shape, the memo's answer, the instance): 10 µs for today's 2D-only frame (3 nodes, 5 passes), 112 µs for today's 3D frame at 8 shutter steps with every product kept (11 nodes, 76 passes, 135 slots) and 41 µs with every product read, 282 µs for a test graph of 200 nodes. Lowering cold: 1.4, 11.5 and 113 µs. The layer's `validate` and derivation on the instance add 1.9, 63 and 71 µs. The whole table goes into the report with `M2`'s close.
  - Costs found under the rule that a rule costing speed is questioned: the canonical shape was built on every frame, as dear as lowering cold (99 µs at 200 nodes), and `M2` puts a key taken in build order in front of the memo so that the walk runs on a miss only (`L1` unchanged; the figures before and after come with the close); `L3` as first written kept the 2D section's product from ever being fused, which is 4.7's first lever (entry 19, ruled below); an ancestor a producer's unit shares with its host frame is produced twice (`L4`), which no kind of today's graph meets.
  - (2026-12-12) **Entry 19 ruled by `C12`'s writer as proposed** (the design at the pin, 4.12): a chain may be fused across a product of a `shared` kind that this instance keeps. `L1`, `L2`, `L3`, the fused forms' first condition, `M2`'s "Fusion's conditions" proof and `M3`'s reuse arm are restated here, and `M2` builds them before its close. The review of `M2` stays at `high`.
  - (2026-12-12) Two sentences `M2`'s tests found wrong are restated: the `apple_tile` order preference never interleaves two judged nodes (`L4`; the tuning sweep met an instance `L5` refused), and a frame grows before its retry is recorded (`L7`; entry 20). The release build passes 12 of 12 on `palladion-cpu` (the seven `pld_graph_` tests and `M1`'s other five); sanitize, the report and the review are to come.
- [ ] `M3` — fusion, reuse and insertion on the GPUs.
- [ ] `M4` — GPU-sized work, the output stage, the gate job, the rows, the report.

## Constraints (binding on the executor)

- **Paths.** This child writes `cpp/graph/**` except `cpp/graph/kernel/` (which is `N6`'s), `shaders/graph/**` (request 6), `ci/jobs.d/n3.toml`, its report `docs/doperpowers/plans/2026-12-11-p1-c12-n3-report.md`, and this file. Every other file it needs changed is a request in "What this child needs from others"; it edits none of them without the leave that request asks for. It edits nothing under `cpp/rhi/`, `cpp/render/`, `cpp/ir/`, `cpp/scene/` or `cpp/gpu/`.
- **Beside, not on top.** Nothing under `cpp/graph/src` or `cpp/graph/include` includes or links `cpp/rhi/` or `cpp/render/`. One test may link `pld_rhi` read-only, as the oracle for the built-in presets' settings (`D12`).
- **Where GPU programs run.** Never on the MacBook, in any milestone. Metal and the Vulkan-on-Metal pre-flight run on the `mini` and only through the gate (`tools/gate run <job> --host mac`, or `tools/gate hold mac -- '<command>'` for one case). The L4 is reached by `tools/gate run <job> --host l4`, inside a hold sized to the run with a small margin and released when the run ends. Builds and every CPU test run on `palladion-cpu` through `tools/on palladion-cpu`, one run per checkout. On the MacBook a build uses at most 4 jobs, inside `tools/env`, and only `cpp/graph/`'s own targets. `l40s` is not used. Each gate run and each use of the `mini` or the L4 is asked of the composite's writer first, naming the run, the host, whether it is timed and for how long; a host is clear only on that writer's word, which lapses if not used within two minutes.
- **No mutated device.** This child never makes a device with one of `NX3`'s mutations, and the harness it links (`pld_gpu_testkit`) makes none. Its kernels may loop on counts the GPU wrote (the pool test does), which is safe only under derived synchronisation; the layer's own battery owns every control that drops a dependency.
- **The repository is public.** Nothing committed, logged, posted or left in an artifact names a host beyond `mini`, `palladion-l4`, `l40s` and `palladion-cpu`, a token, an account or instance id, a tailnet name, or a path naming the local user. Every target under `cpp/graph` takes `-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=`.
- **Zero errors.** Every GPU job runs under the backend's validation and fails on a non-zero backend error count. Timed runs turn validation off and say so in their rows.
- **Rules that cost speed are questioned, with a figure.** The repository's rule binds here (`CLAUDE.md`, Core Invariants): "**Question constraints that cap performance.** You over-attach to written requirements and rulings, whether you wrote them or not. When any constraint or bar — even a spec invariant, such as byte-identity with prior renders or making a GPU pass match a CPU algorithm — caps the rendering speed ceiling, do not treat it as fixed: actively challenge it, measure what lifting or narrowing it buys, and propose lifting it (escalating to the owner when it is a standing invariant or ruling)." The rules of this plan a cost can come from are the plan rule (`L1`: planning sees shape only), fusion's conditions (equal bits fused and unfused), "nothing is composed at run time", rounding in the kernel, the 80-byte parameter block, and a `shared` kind's product being materialised whenever it is read or published (`L3`, narrowed by the ruling on entry 19). Where `M2` to `M4` meet such a cost (a product materialised only because the equal-bits condition forbids eliding it; a plan that cannot use a faster form because a value is not shape), the executor records the figure and what lifting or narrowing the rule would buy, and sends it to this plan's author with a proposal. That author sends it to `C12`'s writer, who rules what is the composite's and takes a standing invariant to the owner. Until a ruling, the rule stands and the work goes on.
- **Processes and files.** A process is stopped only by its pid; a file is deleted only under a path that names this child's own checkout or directory; no `git stash`.
- **Landing.** Nothing is pushed before a milestone's close and its review verdict, and then only on `C12`'s writer's word. A pull request is opened when the branch's base is on `main` and `main` is merged into the branch, so that it shows this child's range alone; nobody of `N3` merges it. This plan's author sends `C12`'s writer the branch, the commit, what the range contains and the gate results, and that writer requests the landing. Nobody of `N3` runs `tools/land`. While the heads the branch is stacked on wait for their landing, the branch follows them and `main` by merge, never by rebase.

## Grounding

Read against `origin/main` at `92d667a33` for the design (which carries the owner's ruling on 2D's identities: the integer function, a CPU and a GPU executor with the same bytes, no strip record; and this plan's sixteen entries, applied), and again at `b1bf396b6` for what moved since in what this plan cites (fusion's first condition as ruled on entry 19; `NX2`'s section hash in two levels; an overlay step's hash taken over its header, which holds the 2D camera, and its list's hash, so the overlay node that takes the step's hash is re-keyed by a 2D camera move, as its picture is), `N1`'s plan at `0b06505f2` and `N2`'s at `993195596`; `N1`'s code at `1e06c73b3` and `N2`'s at `399af8a2f`, on their branches. Code facts this plan rests on, each read on trunk:

- A frame today is one fixed sequence in one function (`cpp/render/frame/src/frame.cpp:566-590`), and a pass's variant is one string looked up there (`frame.cpp:299`).
- A grown transparency pool and a doubled band count stay grown for later frames (`cpp/render/tier1/src/tier1.cpp:1546-1558`).
- The canonical encoding writes every field a table's schema has and does not skip, an absent scalar as its default (`cpp/ir/src/hash.cpp:130-161`). So a field added to `ResolvedPreset` moves every preset key of the present path, set or not. Fields under a `non_semantic` field are skipped, and `Tuning` is reached only through such fields (`cpp/ir/schema/preset.fbs:45`, `:59`).
- `canonical_hash` is called on no preset table but `ResolvedPreset` (`cpp/ir/src/keys.cpp:74`, `cpp/rhi/src/preset.cpp:202`). A job names a built-in preset by a string (`cpp/daemon/jobs/schema/jobs.fbs:29`).
- The snapshot's one-encoding rules give an empty 3D section one form, with a sentinel camera and zero exposure in the view (`cpp/ir/schema/snapshot.fbs:21-27`), and collapse every per-step vector on its own (`snapshot.fbs:9-19`). `N1`'s description keeps both.
- A Slang interface with an associated parameter type, called from an engine entry point that is concrete at build time, compiles on the pinned Slang for both targets, as a separate kernel and specialised inside the engine's pass, with equal bits (spike B, `spikes/gpulayer/frame/shaders/paint.slang`, `paint_kernel.slang`, `tests/package.slang` at `c516caa7f`; read with `git show`, never pushed).

**What `M1` consumes, and from where.** Nothing else of either sibling is needed before `M2`.

| From | Names, as their plans spell them | Used for |
|---|---|---|
| `N1`'s `M1` (`cpp/scene/`, `pld_scene`) | the records `FrameDescription`, `View`, `Scene3`, `OverlayStep`, `Draw3`, `Card`; each section's kind and hash on the description; `sections_digest`; `validate_description`; `describe_snapshot`; the library `pld_scene_key_contract`, with the field walk as a case; `palladion::scene::scene3_steps(const FrameDescription&)` in `palladion/scene/description.h`; the part encoder `palladion::scene::Encoder` in the public header `palladion/scene/encoder.h` (BLAKE3 is a public dependency of `pld_scene`) | building today's graph from a description; the key tests; one encoder for hashes |
| `N2`'s `M1` (`cpp/gpu/`, target `pld_gpu`) | `DeviceClass` and `DeviceFacts` in namespace `palladion::gpu`, from the header `palladion/gpu/device_class.h`, which includes nothing else of the layer. `DeviceFacts` is a plain value a test fills by hand; the ids are 1 `apple_tile` and 2 `vulkan_core`. The spellings of its fields are fixed when `N2`'s `M1` lands, so this plan names facts in prose only | resolving a preset by class |
| the schema owner | request 1 (`ClassPreset`, `ClassPreference`, `Tuning.entries`) | the resolved preset and its key |

`M2` adds `pass_graph.h` whole (`PassGraph`, `validate`, `shapeOf`), `gpu.h`'s reservation, bindings and recording types with the `noContract` mark on a module, and the trace backend (the library `pld_gpu_trace`, header `palladion/gpu/trace.h`), all of `N2`'s `M1`. `M3` and `M4` name the later milestones of `N2` they wait for.

## NX6 — the node

This section is the contract `N4`, `N5`, `N6`, `C2`, `C4` and `C5` build on. Its rules bind. Its spellings do not: names are the ones `M1` and `M2` start from, a milestone's review may change a name and no rule, and the header text under `cpp/graph/include/palladion/graph/` is the interface document once it lands. It has two halves. The logical half is what a node *is*: it fixes types and the key, and is frozen with `X4` and `X5`. The executable half is how a node is *run*: it can change with the engine build and never reaches a key.

### What a node kind declares (the logical half)

A kind is registered by an explicit call (no static initialisers: a static library drops them), by the child that owns it.

| Declared | Rule |
|---|---|
| **Id** | A stable string (`engine.view3d`, `t.blur`), never reused for another meaning. A package kernel's kind is its extension point's id, with the hash of its Slang source as a parameter. |
| **Stage** | 1, 2, 3, 5, 6 or 7 of 4.12's table. It fixes which product types the kind may read and write (`T5` below). |
| **Inputs** | Ordered ports. A port holds one product or an ordered list of them, of a declared type, and may be optional. A port may read **another frame's** product: it then states an integer offset in frames, which may come from a parameter (a window of `k`), and never zero for the node's own output (`B19`). A frame outside the scene's own frame range has no product: the port is then absent, and the kind says what it computes without it. The range is the package's, never the job's, so a frame's bytes do not depend on which frames were asked for. |
| **Outputs** | A `main` port with its type as a function of the input types and the parameters, and optionally an `ids` port (the entity rule below). |
| **Parameters** | Named fields of scalar or small fixed-array type. Each is a **value** (it reaches kernels as data) or a **shape parameter** (it may change which passes exist: a count, a flag, a format). Both enter the hash; only shape parameters reach the plan. |
| **Identity** | A predicate over the parameters. When it holds the node is absent and its consumer reads the stated input, whose type must equal the output's. A kind with no identity declares none. |
| **Reach** | How far the node moves or spreads pixels, in pixels of its output raster, as an upper bound computed on the CPU from the parameters. Zero means pointwise. |
| **Entity rule** | `keep` or `remap` (below). Required when the reach is not zero. |
| **Reuse** | `frame` (the default: nodes of equal hash in one frame are one node) or `shared` (its product may also be read by other frames, 4.6's shared-derived class). |
| **Stochastic** | Whether its kernels draw random numbers. If so they are seeded from the node's hash and a sample index. No node is given a frame index: the interface has no accessor for one, and time reaches a node only as a parameter a track drives. |

### Product types and forms

A **type** has 4.12's four parts, and the graph is checked on types alone:

| Part | Values in code |
|---|---|
| Domain | `Data`, `SceneLinear`, `DisplayLinear`, `SrgbEncoded`, `BackdropTriple` |
| Structure | `PerSample` (which allows the resolved-plus-sparse layout: one value where a pixel's samples agree, all of them where they differ), `PerPixelPerStep`, `PerPixel` |
| Coverage | `None`, `SampleOA`, `TripleW`, `Overlay` (`ô`, `a`, `b_s`) |
| Raster | a view id; a grid, which is the frame's grid at a rational scale or an explicit extent the description gives; a sample pattern, named by the view it belongs to |

The frame's own extent is the preset's, so a raster names "the frame's grid" and not a size. Type checking therefore does not depend on the preset, and a graph that fails it fails for every preset.

A **form** is how a product is stored: an ordered list of components, each a texture format or a byte record layout, registered by id (`y10.v1`: `ow` and `s` as `RGBA16Float`, `edge` as `R32Uint`, `depth` as `R32Float`, and the sample store as 64-byte records, which is `FD10`'s layout carried over). Forms belong to the executable half: the implementation that produces a product names its form, a consumer's implementation names the forms it reads, and a plan in which they do not meet fails when the preset is resolved, by name. Two rules bind every form:

- **Rounding is the kernel's, never the store's.** A kernel that writes a component stores only values the format holds exactly, rounding with the form's own function (for binary16, the cast `shaders/tier1/half16.slang` has). The device's conversion on store is then exact on every device, and a fused kernel applies the same function where it elides the product (fusion's second condition). Spike B's paint did this (`pglRoundHalf`) and got equal bits on both GPUs.
- **Any product a package kernel reads or writes has a texture form** (`NX4`'s rule 9 forces it), and every output of a package kernel is a texture.

### The type checks

A graph that breaks one does not build, and the error names the node, the port and the rule. These are root `I4`'s list. Each has one test that builds a graph breaking it and expects that rule's name.

| # | Check |
|---|---|
| `T1` | An edge's producer type equals its consumer's port type in all four parts. Nothing converts implicitly. |
| `T2` | A domain changes only across one of the engine's conversion kinds: ingest of a tagged source; the view transform, which exists only inside `engine.composite`; sRGB encode and decode, only inside the overlay composite; the output encode; render-to-texture. No other kind declares an output domain that differs from its input's. |
| `T3` | Structure is reduced (samples to a pixel, steps to a pixel) only by the 3D view's own resolve and by the composite, and colour is averaged over samples and steps only in `DisplayLinear`. |
| `T4` | Coverage travels: a kind whose input carries coverage either outputs the same coverage or is a compositing kind that consumes it. |
| `T5` | A kind reads and writes the product types of its stage (4.12's table). At stage 3 only three kinds exist: a spreading kind (weights only), a radiance kind (a pointwise map on `S/W`), and their sum. |
| `T6` | All image inputs of a node share its raster. A rendered image reaches another raster only through a render-to-texture kind, whose product is `Data`, read on a port declared resampled; a resampled port is a `Data` port fed by such a kind, and a `Data` port not declared resampled does not read a render-to-texture product at another raster. Other `Data` (a field, a table) is read by coordinates at any raster. |
| `T7` | An overlay product's sample pattern is the pattern of the 3D view it is composited with. |
| `T8` | A root that leaves the engine encoded has exactly one output-encode node, and nothing follows it. |
| `T9` | No node at its identity is present. |
| `T10` | No node is reached from itself by following input ports, whatever their offsets and however many nodes lie between; a node of another frame counts as the same node when it comes from the same place in the scene. (N reading M at −1, M reading P, P reading N at −1 is refused as N reading itself is: either would make a frame depend on the whole scene before it.) |
| `T11` | A node with non-zero reach declares an entity rule. |
| `T12` | A parameter is finite, a bool holds 0 or 1, and an enum parameter holds a listed value. |

Three things stand beside the twelve:

- **`roots`.** Once `T1` to `T12` hold, and on the built graph after equal nodes are merged, every root hangs off the picture: the picture is display-linear per pixel, an output root's encode reads the picture, a cache write is of the picture, and an ids root is on a node with an `ids` port. This is what makes the frame key, which is the picture's hash, cover every byte a root carries; without it a graph could put an output-affecting node between the picture and the encode, outside the key.
- **A `Data` port is read as data,** by coordinates the kernel chooses, and is no colour whose domain, structure or coverage could change: it is outside `T2` to `T5` and `T7`, and `T6` holds it only as that row says. Without this a stage 6 kind could not read a stage 1 field.
- **`wiring`.** A graph that is not well formed (an unknown kind, parameters or ports that do not match the declaration, a read of a later node) is refused under this name before any check runs.

`DISPLAY_BEHIND_TRANSMISSIVE` and the checks on package shaders (4.11) are above the package or `N6`'s, and are not repeated here.

### The hash, and the frame key (`NX2`)

BLAKE3-256, with `N1`'s part encoding (`H(domain, parts…)`, its `NX2` section), so the two children have one encoder.

| Name | Definition |
|---|---|
| a node's hash | `H("palladion.graph.node.v1", text kind, vec(parameter), vec(input))`. `text` is a string behind its length as 8 little-endian bytes, as `N1` encodes a domain. A parameter is its fields in declared order as parts; a field that names a package resource (a texture, a kernel's source) enters as that resource's content hash, and a table index or a handle is never hashed. An input is `opt(hash)` for a port and `vec(opt(hash))` for a list port, each element with its presence byte, since a list may hold an absent element (a shutter step with no 3D, or with no overlay draw); for a port that reads other frames, per element, the `i32 offset` then `opt(hash)` of that frame's node, absent outside the scene's frames. |
| the frame key | `H("palladion.frame-key.v2", hash of the picture node)`. The picture node is the last node before the output encode: the composite today, a stage 6 node when one is present. |
| a product's key | `H("palladion.graph.product.v1", node hash, u8 port, preset key, render epoch, hash of the stored layout, opt(u64 first sample, u64 sample count))`: what a shared product is stored and looked up by. The stored layout is the form's id and how its components are split into slots, which follows from tuning (`slot_bytes_limit`) and is in no other key. The sample range is absent in Phase 1; it is there so that Phase 2's partial frame (4.13) needs no new key. |
| the render epoch | `H("palladion.render-epoch.v2", engine build id, shader pack hash, colour configuration hash, device fingerprint hash, math library identity)`: today's `ir::render_epoch` with `N1`'s `math_library_identity()` added (`N1`'s `D12`). Its inputs are parameters, as today; whoever renders supplies them. |
| the render key | `ir::render_key(frame key, preset key, render epoch)`, unchanged. |

- Types and forms are not hashed: a type follows from kinds and parameters, and a form from the preset.
- Roots are not in the frame key. The output encode, a cache write, the sink's kind and the `ids` port hang off the picture node and name no part of the picture, so a frame keeps its key whatever was asked of it. The `roots` check above is what holds them there.
- Nodes of equal hash in one frame are one node. That is how equal shutter steps collapse, with no rule of their own.

**Today's graph**, which `N3` builds from a description so that the key can be tested before any pass is ported:

| Kind | Present when | Parameters and inputs |
|---|---|---|
| `engine.overlay2d` | an overlay step has draws | the step's section hash; the view's `frame_size`, by value. One node per distinct step hash. |
| `engine.view3d` | the 3D section is not empty | the view section's hash, the 3D section's hash, and a step selector: 0 when `scene3_steps` is 1, else the step's index. `scene3_steps` counts every per-step vector of the 3D picture: the view's steps, each `Draw3`'s models, each card's planes, and each kernel's `params` in slices of `leaf_count`, so a kernel surface that reads time has the preset's count of distinct 3D steps under a still camera. |
| `engine.composite` | always | the background and the view's `frame_size`, by value; per shutter step, in order, the 3D view's node and the overlay's node, each optional. A list of one holds for every step. |
| roots | as asked | `engine.encode` (the sink's kind as a parameter), the cache write, the `ids` port |

- The selector gives the 3D view today's all-or-nothing rule (one 3D pass when nothing 3D varies inside the shutter, one per step otherwise). Two steps of a varying view that happen to be equal are not found; nothing is wrong, and `N1` would have to hash per step for it.
- The overlay node takes `frame_size` by value, and not the view's hash, so that an overlay under a moving 3D camera keeps its hash and its product.
- The composite takes `frame_size` too, although it computes nothing from it. A frame with no overlay draw and no 3D content would otherwise lose it, and two blank frames under a 2D camera zoom, which production keys apart, would share a key (`snapshot.fbs` gives an empty 3D section's camera one form and leaves `frame_size` as it is).
- **No kind of today's graph has an identity condition.** The description already leaves out what cannot show and gives an empty section one form. So on today's content the equal-key classes match production's in both directions with no relaxation, and the relaxation the design allows is shown on this child's test kinds (a blur at radius 0).
- `N4` and `N5` may refine these kinds when they port (a kernel surface as a stage 1 node, a card's content as a render-to-texture node). A change to the builder moves frame keys and nothing else, and costs nothing before `N7`.

### Roots, and the entity buffer

A job asks for outputs: the picture into a sink of some kind, a cache write, the entity buffer. Each is a root, and the set of roots is part of the graph's shape (4.12). The property that binds every implementation: **one root's bytes never depend on which other roots were asked for.**

The entity buffer is the `ids` port of the nodes that have one, composited by the same nodes that composite the picture.

- **Ids never enter a hash and are never shared.** An entity id indexes the package's entity table, which renumbers when a node is added, so an `ids` product stored under a node's hash could be read back with another package's numbering. An `ids` port's product is frame-local.
- **A node whose `ids` port is demanded is produced in that frame and not read from the store,** and its `main` product is frame-local in that frame too. The picture's bytes are the same either way, by the reuse property. A frame that does not ask pays nothing, and a frame that asks pays a render, which is what picking and review tools can afford.
- **What a node with reach does to ids** (the design's delegated unknown): it declares `keep` or `remap`. `keep`: ids pass through unchanged, read where the geometry is. A blur, a glow and a shadow are `keep`: they spread light, not objects, so a pixel in a halo carries the id of what is under it. `remap`: the node supplies the inverse of its coordinate map and the engine fetches the nearest id through it; a warp, a displacement and a placed nested view are `remap`. A pointwise node needs neither.
- A package kernel may be `keep` only. `remap` is for engine kinds until `N6` gives a package filter a signature for its inverse map.

### Implementations (the executable half)

A node kind has one or more implementations, registered per device class by the child that writes the passes. An implementation declares:

| Declared | Rule |
|---|---|
| **Kind, id, classes** | Ids are stable strings. |
| **Needs** | A predicate over `DeviceFacts` beyond its class's guarantees (a subgroup of 32, 4x multisampling). Unmet, the preset fails to resolve, by name. Nothing falls through (`NX8`). |
| **Identity group** | Implementations of one kind in one group, and the modes of one implementation, give the same bytes for every input. An implementation that names no group is a group of one under its own id. Every member declares the same form on every port and the same stored layout for a product it publishes, so that what one member stored another reads; what differs between members is inside the node (its passes, its scratch, its CPU work). The group's id is what a preset's line names and what the preset key holds. The scheduler may choose among a group's members at run time; between groups only the preset chooses. A group of more than one member is registered with its **compare arm**: a test that runs every member on the same inputs and compares bytes, which `graph-check` runs. |
| **Forms** | Per port, the form it writes or the forms it reads. |
| **Plan fragment** | A pure function of the node's shape (kind, shape parameters, types, which output ports are demanded) and the resolved preset. It gives the node's passes as templates with their repetition axes (per step, per band, per tile), its scratch, which products it materialises, where it is judged, and whether it is CPU work. |
| **Sizes** | At instantiation: each slot's size, or its capacity where the GPU fills it, from the extents, the stream data's sizes, the capacity table and the split sizes. A capacity the CPU can count exactly from the frame is counted. |
| **Record** | Per pass, the calls against `NX3` that fill it (pushed blocks, draws, dispatches). It decides nothing: which passes exist, their order and their uses were fixed by the instance. |
| **Judge** | Per judged point, a function from the words its kernels left in a `Readback` slot to "fits", or to "overflowed" with the capacity's id and the demand. Pure, non-blocking, no allocation: it runs on the layer's completion thread. |
| **CPU work** | For an implementation that computes on the CPU: the function a worker runs before recording, which writes stream or resident memory. |
| **Pointwise function** | Optional. The Slang function and the output form's rounding, which make the implementation usable inside a fused form. |

**Rules every implementation keeps.** Each is checked by a test or a sweep arm named in "Acceptance".

1. **Planning sees shape only.** A plan fragment is not handed parameter values, a device, the product store or anything of another frame. This is by construction of the interface, not by care.
2. **Bytes do not depend on how the work was arranged:** capacities, split sizes, the cut into lists, segments and graphs, which roots were asked for, whether an input was produced here or read, whether a kept product was fused across, which member of its identity group ran.
3. **A shared product's producer reads only** the node's own inputs, resident data, and stream data that is a function of the node. It reads nothing of the frame that happens to host it, so it computes the same bytes wherever it runs, and in a unit of its own.
4. **GPU-sized work is deterministic** (`B8`), never writes past a capacity, and leaves the demand: the layer's bump helper keeps a 64-bit refused count, so a demand is exact and never wraps.
5. **Every write says whether it is whole or a part** (`k` of `n`) of its slot. The lowering checks that every read follows one whole write or a complete set of parts (`NX4`).
6. **A kernel reads what its node declared:** its inputs, its parameters, resident data named by its parameters. Nothing else.

**Fused forms.** A fused form is an implementation registered for a *chain* of kinds, not for one. It names the chain, the classes, and one kernel that computes the chain's last product. The daemon composes no kernel at run time: it links no compiler (4.11), so a fused form is compiled when the engine is built, or, for a package, when the package is built. **A pointwise package kernel's specialised form is a fused form**, over the engine's kind and the package's kind, and it elides the kernel's product as any fused form does; the separate form is its unfused oracle. `N6` registers a package's fused forms when the package opens, and only those whose blob was built against the running engine build, so which forms exist is a fact of the engine build and the opened package, and of nothing that happens at run time. A package module gets its `noContract` mark from the same pinned tool path, in `N6`'s builder step; until `N6` does that no package module is marked, and the registry refuses every package's fused form, which lowers each package kernel in its separate form. The lowering uses a fused form for a chain only when all of these hold, and they are fusion's four conditions made checkable:

- every product the form elides has one consumer, is no root, is read by no other frame, and belongs to a node whose reuse is `frame` or is kept in this instance (the resolver's answer for it is "produce and keep"). The first three are facts of the shape; the last is the instance's (`L3`);
- every elided product's form has a rounding function, and the fused kernel applies it;
- the tuning field `unfused` is off (with it on, every chain lowers unfused, and that is the standing oracle);
- every shader module of the fused form and of the implementations it replaces carries the layer's `noContract` mark; the registry refuses a fused form otherwise. The mark says the shader tool built the module with contraction pinned off, over the operations the tool states it covers. It is a condition for trying a fused form and no proof of equal bits: the unfused oracle is the proof. A module from any other builder has no mark.

Where several fused forms match, the longest wins, then the lexically first id. The plan holds the matches in that order, each with the `shared` products it elides, beside the unfused lowering; the instance takes the first match whose `shared` products are all kept. So the choice is a function of the shape and of the resolver's answers, and of nothing else.

**Private derived stores.** An implementation may keep derived data of its own between frames (kept 2D coverage) when it is used only through members of one identity group. The 2D section is the case the design rules (4.7): its group is the GPU executor, the CPU executor with the GPU composite, and the composite from kept records, each with or without writing records. Which member runs, by device and by frame, is the scheduler's choice within that group, and the compare arm is what makes it legal (4.12's plan rule). Such data is a shared-derived product or resident memory to the layer like any other; it is simply not a product of the logical graph.

### Package kernels: the signature per extension point

Properties that bind `N6`, `C2`, `C4` and `C5`:

1. **The author writes a type; the entry point is the engine's.** The author's type implements the extension point's Slang interface. The engine's wrapper entry point is generic over it, stores the result with the output form's rounding, and is what a pipeline is made from. The author never names an output.
2. **`Params` is plain data and engine handle types, and at most 80 bytes.** A draw or dispatch has one pushed block of 128 bytes (`NX3`), of which the wrapper keeps 48: the output's handles, the region it covers (origin and extent, so that the lowering can split a product), a seed, and one input handle. `Params` holds scalars, vectors, matrices and the engine's `Tex2D` and `Sampler` handle types (8 bytes each), and no pointer. Its layout is the same on both targets (the toolchain's existing refusal). A larger set of values rides in a texture: a package resource, or values the engine writes per frame into a stream slot and copies to a texture slot. The specialised form has no such cap, since the engine's pass reads its data by address, but an author writes one type for both forms, so the cap holds for it too.
3. **Textures are declared by being fields of `Params`, and the scene binds each to one of two things:** a package resource, which enters the node's hash by its content hash and is reached through a pin; or another node's output, which is then an input port of this node, enters the hash by that node's hash, and is a declared use in the pass graph. The wrapper writes the 8-byte handle into the pushed block when the pass is recorded. A handle is never hashed, since a table index lives only as long as its entry (`NX3`), and no handle reaches a kernel but through a pin or a declared use. Those bindings, the parameter values and the source's hash are everything the node's hash covers, which is why the builder's scan (4.11, part 2) must refuse a kernel that reaches anything else.
4. **Identity and reach are `ExprIR` expressions over `Params`' scalar fields,** carried with the kernel's resource and evaluated by the daemon when it builds the graph. They cannot be Slang: the daemon runs no Slang on the CPU. A kernel with no identity expression is always present.
5. **A pointwise point has two forms with equal bits** (4.11): separate, a `Compute` pass flagged `kPassNoAddress` that writes a texture; and specialised, the engine's own pass compiled over the author's type. The specialised form is a fused form (above), chosen by the plan when its blob matches the engine build, with the separate form as its unfused oracle. It is not a member of an identity group: nothing chooses between the two at run time.
6. **A stochastic kernel takes the wrapper's seed** and has no other source of variation.

| Point | Stage | Interface (starting spelling) | The author's function receives | Returns | Forms |
|---|---|---|---|---|---|
| data texel | 1 | `IDataTexel` | `Params`; the texel `uint2 xy`; the product's `uint2 extent` | one texel in the product's declared format | separate |
| frame effect | 6 | `IFrameEffect` | `Params`; the pixel centre `float2 pos`; the pixel's display-linear `float4 colour` | `float4` | separate and specialised |
| frame filter | 6 | `IFrameFilter` | `Params`; `float2 pos`; a `FrameIn` that loads the frame within the declared reach | `float4` | separate |

- **Instance data is a data texel product read as a table**: `count` records of `k` texels each, with `count` a function of the parameters and never decided on the GPU. An engine consumer that needs bytes copies the texture to a byte slot.
- Stage 7 takes engine kinds only.
- **Named, and fixed by their owners under properties 1 to 6:** the 2D paint and the layer filter (`C2`, stage 5), the pointwise look hook inside the composite (`C4`), the material (`C5`, stage 2, with `B14`'s surface-point record as what its function receives).

### The verdict handed to `N4`

The layer cannot see an overflow, and the hook that judges a segment is the frame loop's. So an instance carries, per judged segment, what `N4` needs to judge it without knowing any node:

- `judge(instance, segment, readback) → Verdict`, composed from the implementations' judges. `N4` calls it inside `recording.onSegment`, where `NX4` makes the segment's own `Readback` slot readable. It is pure and non-blocking.
- A `Verdict` is `accept`, or `retry` with the new capacities and one bit, `reject`. The bit is set exactly when the recording publishes a product whose last write lies in the judged segment or in a later one. A producer's unit publishes its product in its last segment, so any overflow in a producer's unit is rejected, and the layer then fails the product whichever segment was judged. `N4` calls the layer's `reject` for that segment. For an overflow in a recording that publishes nothing the bit is clear: `N4` does not give the surface, and retries.
- `retry(instance, outcomes) → instance`: `N4` passes each segment's outcome as the layer reported it, with its verdict, and gets the frame's next instance. `N3` decides what it carries. The **cutoff** is the first segment that failed, was rejected, was invalidated, or was judged to have overflowed, rejected or not. A kept slot whose last write lies in a segment before the cutoff comes back `carried`; a slot written at or after it is produced again, kept or not, because an overflow that nobody rejected still leaves its segment's results, and every later segment's, wrong. A product whose read was invalidated is asked of the resolver again.

### What each child gets, and what `N3` needs from each

| Child | Builds on | `N3` needs from it |
|---|---|---|
| `N4` | The registry (it registers `engine.view3d`, `engine.composite` and `engine.encode` with their implementations and may refine today's kinds); an instance's pass graphs, reservation, CPU work, record callbacks and verdicts. It **implements three interfaces `N3` defines**: the *resolver* (for a product key: read it, produce it here and publish it, or produce it here and keep it; with single flight, the store's budget and eviction), the *chooser* (which member of an identity group runs; the default is the first registered), and the lifetime of the *capacity table*. `N3` ships a single-threaded resolver for its own tests and tool. | Its plan author reads this section when `M2` lands and reports what the frame loop needs that an instance does not give. Nothing before `N3` closes. |
| `N5` | The 2D section as one kind, `engine.overlay2d`, whose forms (the GPU executor; the CPU executor with the GPU composite; the composite from kept records) are one identity group with a compare arm, registered for both classes, with the chooser's policy per class (`vulkan_core` may give frames to both executors; `apple_tile` runs the CPU executor with the GPU composite and does not mix). The Mac's fallback, a builder fixed by the preset, is a second group that only a preset's line selects. The fused forms for overlay, composite and encode; the `ids` port; the private derived store rule for kept coverage. | The cost of the entity rule on its fused output, stated before `C2` builds on it. |
| `N6` | The three signatures above, the 80-byte cap, textures as outputs, identity and reach as `ExprIR`, texture fields bound to resources or ports, the specialised form as a fused form it registers when a package opens, and the `noContract` mark its builder step gives a package module through the pinned tool. It owns `cpp/graph/kernel/` (load, specialisation, the wrappers' build) and the published Slang module the signatures live in. | Its plan author compiles the signatures' final spelling on both targets; a spelling that must change comes back before `N6` lands code. |
| `C2`, `C4`, `C5` | Kinds at stages 5, the look hook and stage 2, registered under this section; the type checks; reach and the entity rule. | Each fixes its own signature under properties 1 to 6. |

## NX8 — the resolved preset and the registry

**The registry** is new code in `cpp/graph/` (`palladion/graph/preset.h`), beside `cpp/rhi/include/palladion/rhi/preset.h`, which this child does not edit and which stays as it is for the present path until `N7` removes it with its directory. A literal move would break its six includers outside `cpp/rhi/` while `C1` owns them, and the two registries differ in what they key by, so nothing is shared but the tables.

- It holds node kinds, their implementations and fused forms, and the built-in presets' lines. A child registers in one function the engine calls when it builds its registry.
- **A preset's line is per node kind and device class**: an ordered list of identity-group ids. This is `FD8`'s shape with "pass" read as node kind, "backend" as class and "variant" as a group of implementations that cannot differ in a byte.
- **Resolution** takes a preset, the registry, a device's class and its facts. For each kind registered for the class it takes the first group of the kind's line that has a member registered for that class, which is "first within the class's guarantees". It then checks the members' needs against the facts: the group resolves when at least one member's needs hold (the chooser later picks among those), and otherwise resolution fails, naming the kind, each member and its unmet need. It fails likewise when a kind has no line for the class or a line names something the registry does not hold. It never looks at a later entry of the line after an unmet need.
- **Tuning** is resolved in the same call: each tuning field takes the preset's value, or else the default the device's facts give (where a frame target lives, the upload route's threshold, split sizes from the limits).

**The resolved preset** is a new table, `ClassPreset` (request 1):

    table ClassPreset {
      name:string (id: 0, non_semantic);
      settings:PresetSettings (id: 1);
      device_class:ushort (id: 2);          // N2's enumeration: 1 apple_tile, 2 vulkan_core
      implementations:[ResolvedImplementation] (id: 3);  // sorted by node, unique
      tuning:Tuning (id: 4, non_semantic);
    }
    table ResolvedImplementation {
      node:string (id: 0);    // a node kind's id
      group:string (id: 1);   // the identity group resolved for it
    }

`ResolvedImplementation` is a table of its own, with fields named for what they hold, and not the present path's `ResolvedVariant`, whose fields are named `pass` and `variant` (ruled by `C12`'s writer at `M1`'s close, before the schema's owner read the commit and while nothing depended on the key).

- **The preset key is `canonical_hash(ClassPreset)`**, so the device class enters the render key through the preset key. Resolution is by class, so the resolved table names the class as today's names the backend; and the key then covers every class-dependent choice of the lowering, one whose author forgot to register an implementation included. The render epoch keeps the device fingerprint.
- It is a new table and not a field on `ResolvedPreset` because the canonical encoding writes every field (Grounding): a field there would move every preset key of the present path at the landing that adds it. `ResolvedPreset` is left untouched and goes with `cpp/rhi/`.
- `implementations` holds only choices that can change a bit: one identity group per kind. A fused form is not in it (fused equals unfused), and neither is which member of a group runs.

**Tuning fields** stay outside the key, and the rule that keeps that honest binds: **a field is tuning only if the registry holds a sweep for it** (the values to run and the graphs to run them on), and `graph-check` shows equal bytes over each. Resolution refuses a tuning name it does not know. So that later children add fields without a schema change each, `Tuning` gains one vector of named values (request 1) beside its three present fields. The fields this child registers:

| Field | Meaning | Default |
|---|---|---|
| `unfused` | every chain lowers unfused (the oracle) | off |
| `no_reuse` | every product is produced, none read from the store | off |
| `timed` | timestamp passes around each node's passes | off |
| `lists_per_frame` | how many recording lists a frame's graph is cut into | 1 |
| `slot_bytes_limit`, `dispatch_limit` | where a product, a pool or a dispatch is split | from the device's limits |
| `target_memory` | a frame target in device memory with a copy out, or in readback memory | from whether memory is unified |
| `capacities` | whether learned capacities are used, or each frame starts from the implementation's first size | on |

`frames_in_flight`, `copy_queue` and `worker_threads` keep their meaning. Frames per submission, the upload threshold and the executor policy are `N4`'s to register by the same rule.

**Built-in presets** keep their four names and their settings. A test links the present registry and fails when a built-in's settings differ between the two (`D12`); a new built-in or a changed setting lands in both in one pull request until `N7`.

## The lowering

What is bound here is what other children and the layer rely on. How the lowering is coded is the executor's.

**`L1` — The plan is a function of three things:** the graph's shape, the resolved preset (tuning included) and the device class. The shape is the nodes' kinds and shape parameters, the wiring, the types and the roots. The lowering is not handed parameter values, the resolver, the capacity table or any other frame, so it cannot read them. The plan is a value: it compares, hashes and prints, and it is memoised by the shape's hash, the preset key, the tuning's hash and a hash of the registry's content (which an opened package's fused forms extend). For a kind whose resolved group has several members the plan holds each member's fragment, and the instance takes the one the chooser picks; so the chooser's pick is no input of the plan. In the same way, for a chain that crosses a product of a `shared` kind the plan holds both lowerings, the fused and the unfused, and the resolver's answer picks in the instance (`L3`).

**`L2` — An instance is a function of the plan and of what the plan must not see:** extents and stream sizes; the resolver's answer per product of a `shared` kind, which is one of three (read it; produce it here and publish it; produce it here and keep it, unpublished); the capacity table; the chooser's pick per identity group. An instance is one or more pass graphs in `NX4`'s form with their bindings, a reservation, the CPU work, the record callbacks and the verdicts. A hit, a miss that publishes and a miss that keeps are one plan and three instances; the third is the only one that may take a fused lowering across that product. Whether to publish is the scheduler's choice (4.12's plan rule): the plan cannot know whether a later frame will want a product.

**`L3` — Materialisation is fixed by the plan and the resolver's answers** (fusion's first condition, as ruled on entry 19). A product of a `shared` kind is materialised whenever the resolver's answer is to read it or to produce and publish it. Where the answer is to produce and keep it, it is elided if a fused form covers it under the conditions above, and materialised otherwise. A hit then cuts a chain that a kept miss fuses, and the two give the same bytes because the fused chain equals the unfused one on each device: the rounding applied, contraction pinned, and the unfused oracle as the proof. That equality is what root `I3` rests on here, so **every fused form across a product of a `shared` kind is in `graph-check`'s reuse arm on every device class that has it** (binding, from the ruling). `no_reuse` makes the resolver answer "produce and keep" every time. A product of a `frame` kind is elided exactly when a fused form covers it. Every other product is a frame-local slot, and so is a `shared` kind's product that the resolver says to keep or whose frame asks for its ids: it is written by the host frame's own recording, in the same form, is never a hit for another frame, and is read by its consumers exactly as a published one is.

**`L4` — Units and their order.**
- A frame's own work is one recording, or several in sequence where a stopping rule reads the samples (`B12`).
- **Each product that this instance produces and publishes has a recording of its own**, on a frame of its own, with its scratch. The unit holds the publishing node and every ancestor of it whose product is neither published nor resident, since a frame-local slot of the host frame cannot be bound into another frame's recording. An ancestor the host frame needs as well is then produced in both, with the same bytes; a kind for which that costs too much declares itself `shared`. A unit's reservation is known from the plan and the sizes before anything is admitted, and **a producer's unit is admitted before any frame that reads its product** (`N4`'s rule to keep, entry 16), so no admitted frame waits for memory behind a producer that cannot get any. So the layer's rule that a failed or rejected segment invalidates every later segment of the same recording never takes another product, or the host frame's kept slots, with it; and a product two frames read from each other never needs one frame's graph to go whole before the other's.
- Within a recording, a segment that can be judged to have overflowed comes after the segments whose kept slots a retry wants.
- The order of passes is a deterministic topological order, with one per-class preference (on `apple_tile`, passes of one encoder kind are kept adjacent, since a change of encoder is what costs there; `N2`'s `M6` reports the cost). The preference never interleaves two judged nodes: once a judged node has started, its judged readbacks are written before a pass of another judged node is taken, so each judged segment's readbacks lie in that segment (`L5`). `M2`'s tuning sweep met the case (today's 3D frame at 2 steps cut into 7 bands, on `apple_tile`).
- Cuts into lists follow `lists_per_frame`. Cuts into segments follow the judged points and the time budget a preset gives a long frame.

**`L5` — Checks the lowering makes on every instance** before it hands a graph over (memoised by the graph's shape):
- every read of a slot follows one whole write or a complete set of parts (`NX4`);
- the first writer of a render target declares `Write` and clears or discards; a later pass that draws into part of it declares `ReadWrite` and loads;
- each judged segment has a `Readback` slot of its own, written by that segment only. The layer's `submit` refuses a segment that writes a carried `Readback` slot before the hook of the segment holding that slot's last earlier write has returned (`NX4`), and a lowering that keeps this check never meets that refusal;
- a stream slot's key is the plan's, so the CPU can write the frame's region before the graph exists;
- each unit's reservation is at least the sum of its slots, and a frame's covers its later graphs where their count is known (a retry's never is: `L7`);
- the graph passes the layer's `validate`.

**`L6` — Capacities.** A capacity comes, in order of preference, from a count the CPU makes from the frame, from the capacity table (what earlier frames needed, kept per capacity id and preset key), or from the implementation's first size. The table changes speed only: the `capacities` sweep runs each graph with the table empty, warm, forced too small and forced too large, and compares bytes.

**`L7` — Retry.** An instance that overflowed is instantiated again with the demand as the new capacity, or more parts where a split size is reached. What the retry carries follows `NX4`'s per-slot rule ("The verdict", above). Before a retry's graph is recorded its frame grows (the layer's `Frame::grow`) by what the retry's reservation needs beyond what the frame has free, which the instance gives (`growth`): the layer binds the retry's slots while the frame still holds every slot the previous recording kept, carried or not. So a frame that retries holds up to about twice its reservation while the retry is recorded; releasing the kept slots a retry does not carry before it binds would be the layer's change, and it is not asked while overflow is rare (the capacity table, `L6`). A retry that is refused memory, or a capacity past what one slot may hold with the smallest part, fails the frame by name.

## Residue settled

Each row is a decision `N3`'s section leaves open. None reopens what the composite binds; those that change a sentence of the design are in the last section.

| # | Decision | Reason |
|---|---|---|
| `D1` | A node has a logical half (kind, types, parameters, identity, reach, entity rule, reuse) and an executable half (implementations, forms, fused forms). Only the first reaches a key or a freeze item | the key must not move when a pass is rewritten; `X4` and `X5` freeze meanings, and the engine build is in the epoch |
| `D2` | Types are checked with the frame's raster symbolic, before any preset is known | a graph that is wrong is wrong for every preset, and the check then runs where the graph is built |
| `D3` | The frame key is the hash of the picture node; roots and ids are outside it | the same picture asked for through another sink, with a cache write or with ids is the same frame (`B1`) |
| `D4` | The 3D view is one node per frame, or one per step by a selector, from `N1`'s section hashes as they are | `N1` hashes the 3D section once with its per-step vectors inside; a per-step hash would be a leaf, and leaves are `N1`'s |
| `D5` | Today's kinds have no identity condition | the description is already canonical where a node could be at its identity, so the both-directions test holds unrelaxed on today's content |
| `D6` | An `ids` product is frame-local and never read from the store; a node asked for ids is produced in that frame | entity ids renumber with the package, so a stored one could be read under another numbering |
| `D7` | `keep` or `remap` for a node with reach; a package kernel is `keep` only | a spread adds light and not objects; a warp moves objects; a package's inverse map has no signature yet |
| `D8` | Fusion is a choice among kernels built beforehand, matched by a deterministic rule; nothing is composed at run time | the daemon links no compiler front end (4.11, root `I5`), and a pipeline is cached by content hash |
| `D9` | Forms round in the kernel | the Vulkan specification leaves a half-float store's rounding to the device (root `I6`); a fused kernel can copy a function and cannot copy a device's store |
| `D10` | Each product an instance produces and publishes is a unit of its own, with its unpublished ancestors, admitted before its readers | the layer invalidates every later segment of a recording after a failed one (`N2`'s `NX3`), and two frames may read each other's products |
| `D11` | The resolved preset is a new table, `ClassPreset`; the registry is new code beside the frozen one | a field on `ResolvedPreset` moves every present-path preset key (`hash.cpp:130-161`); a move of `preset.h` breaks its six includers outside `cpp/rhi/`, which `C1` owns |
| `D12` | The built-in presets' settings are checked equal against the present registry by a test that links it | two registries until `N7`; a drift would compare the new path with the old under different settings |
| `D13` | Tuning fields are named values with a registered sweep each | `FD8` lets a field out of the key only with a standing identity test; `N4`, `N5` and `C11` will add fields, and a schema change each time rebuilds every package |
| `D14` | The resolver, the chooser and the capacity table are interfaces `N3` defines and `N4` implements; `N3` ships a single-threaded resolver for its tests | single flight and budgets are scheduling (the design gives them to `N4`); the plan must not be able to reach them (`L1`) |
| `D15` | A package kernel's `Params` is at most 80 bytes, handles included, and textures are declared as its fields | 128 bytes pushed (`NX3`) less the wrapper's 48; one rule the builder checks with `sizeof` |
| `D16` | A package kernel's identity and reach are `ExprIR` over its parameters | the daemon evaluates them per frame on the CPU and runs no Slang there |
| `D17` | The product disk cache is not built; a product's key is defined so that it can be | the design defers it (its section 19); the key is the only part another child could not add later |
| `D18` | Stages 2, 3 and 5 get no kind from `N3` | their owners fix them (`C5`, Phase 2, `C2`); `N3` gives the rules they register under and proves stages 1, 6 and 7 |
| `D20` | The members of an identity group share their forms and stored layout; the plan holds every member's fragment; a product's key carries its stored layout | what one member stored another must read; the chooser's pick may not be an input of the plan (`L1`); a split size is tuning and is in no other key |
| `D21` | A kernel's texture field is a package resource or an input port, and a handle is never hashed | a table index lives only as long as its entry (`NX3`, `B6`), so a hashed handle would re-key a frame on a reload and could give two frames one key |
| `D22` | A retry's cutoff is the first segment that failed, was rejected, was invalidated or was judged overflowed; an overflow is rejected whenever its recording publishes a product at or after it | a frame-private overflow is not rejected (`NX4`), so the layer's outcomes alone name no cutoff; a product settles at the hook of its last write |
| `D23` | The resolver answers one of three: read, produce and publish, produce and keep; a kept product is a frame-local slot of the host's recording | the plan cannot know whether a later frame wants a product, and publishing costs shared memory and a unit of its own; a kept product is materialised, or elided where a fused form covers it, which gives the same bytes (`L3`) |
| `D19` | Libraries `pld_graph` (namespace `palladion::graph`), the tool `pld-graph`, tests `pld_graph_*`; test kinds and their kernels under `cpp/graph/tests/` and `shaders/graph/test/`, in no production library | the test kernels are this child's proof and must not ship as engine passes |

## What this child needs from others

Requests go through the composite's writer.

1. **The schema owner (`cpp/ir/schema/preset.fbs`, through `C1` while it is live; before `M1` lands).** Three additions, with the schema version's bump, and no change to an existing table's fields but one appended vector each on `Preset` and `Tuning`:
   - `table ClassPreset` and `table ResolvedImplementation` as given under `NX8`;
   - `table ClassPreference { node:string; device_class:ushort; implementations:[string]; }` and `class_preferences:[ClassPreference]` appended to `Preset`;
   - `table TuningEntry { name:string; value:ulong; }` and `entries:[TuningEntry]` appended to `Tuning`.
   The form is accepted by the schema's owner, the Phase 1 writer (2026-12-11), subject to that writer's read of the commit that carries it, with its test that no preset key moves, in `M1`'s pull request. **The version takes the next free number when it lands** (pull request #284 holds 27), so the number is written in the one line of `cpp/ir/schema/version.toml` and nowhere else, and is renumbered at the landing. The `fingerprint` line beside it is the hash of the binary schema and is set again then too, since #284 changes the schema as well; the generated `python/palladion/ir/schema_fb.py` carries no version and is regenerated with it. A bump moves every wire, and `C3`'s wire pins (pull request #280) are being made blind to the version by `C3`; `N3` edits none of `C3`'s test files, and if that change has not landed when `M1` is ready, `M1`'s landing waits for it. The pull request lists every pin the bump is seen to break.
   Every existing preset key stays as it is: `ResolvedPreset` is not touched, `Tuning` is reached only through `non_semantic` fields, and `Preset` is hashed nowhere. The present path ignores all three. If the schema owner prefers typed tuning fields to a vector, the fields are the table under `NX8`.
2. **`C1` (the top-level build; leave given, on the terms of `N1`'s and `N2`'s).** One line, `cpp/graph`, in `PALLADION_DIRECTORIES` of the top-level `CMakeLists.txt`, after `cpp/scene` and `cpp/gpu`, with the comment `# N3 (C12)`, in `M1`'s pull request; and `shaders/graph` in `M3`'s. `C1` reads each hunk. `CLAUDE.md`'s layout line is the composite's writer's.
3. **`C1` (leave given, no edit).** For `cpp/graph/` to hold a new `preset.h` while `cpp/rhi/include/palladion/rhi/preset.h` stays frozen, and for one test of `cpp/graph/` to link `pld_rhi` read-only. That test is the tripwire between the two registries: it fails, naming the preset and the setting, when a built-in preset's settings differ between them.
4. **`N1`** (taken whole; on its branch at `1e06c73b3`).
   - (a) The field-walking key test (changing any one field the schema reaches changes the key; an entity id does not) is a case of `pld_scene_key_contract`, taking the key as a function like the other cases.
   - (b) `palladion::scene::scene3_steps(const FrameDescription&)`, in `palladion/scene/description.h`: the number of distinct 3D steps.
   - (c) `palladion::scene::Encoder`, in the public header `palladion/scene/encoder.h`: `N1`'s part encoder, which `N3` uses for every hash, so there is one encoder.
5. **`N2`** (taken whole; its plan's section "What this child gives other children's tests").
   - (a) The trace backend: the library `pld_gpu_trace` (header `palladion/gpu/trace.h`), from its `M1`, linked by tests only, with every state machine of `NX3` behind it and nothing run. A test gives it a class, facts and budgets, completes submissions itself in order with an outcome it chooses, and writes the bytes a `Readback` slot holds before the completion that makes them readable. A pipeline is made from a module value with no code. It has test surfaces. It cannot see what a kernel does.
   - (b) The contraction mark: the field `noContract` on the module value and on the pipeline, in `gpu.h` from its `M1` (a test sets it by hand), set by the shader tool from its `M2` only for a library built with `NO_CONTRACT`.
   - (c) The battery's harness: the library `pld_gpu_testkit` (header `palladion/gpu/testkit.h`), from its `M2`: a device per executor the host has, under validation with the error count checked after every case, a case run under derived and oracle synchronisation and compared, the poison mode's two runs, and the script that runs a test binary over the executor matrix under the battery's watchdog. The CPU driver's row comes with its `M4`. It makes no mutated device.
   - (d) A test surface: `testing::surfaces(device, format, extent, count)`, from its `M5`, on every executor. `M4` here needs `N2`'s `M5` for the bump helper and indirect work in any case, so an earlier landing of this one would bring nothing forward.
6. **The composite's writer (the path table).** `shaders/graph/` to `N3` (the test kernels, and the forms' rounding functions that fused kernels share); `ci/jobs.d/n3.toml`; this plan and its report.
7. **The interface ledger's writer and `C1` (gate jobs; `C1`'s leave given for the file).** `ci/jobs.d/n3.toml` gets `C1`'s reading and an independent review besides, as every file that gates landings does. Its jobs: `graph-check` (hosts `mac` and `l4`; `linux` only where the `cpu-vulkan` extra of the install is present, and failing by name where the install's manifest lacks it; proposed for `premerge` when `M3` has landed); on demand `graph-fuzz` (random graphs beyond the fixed seeds); and `graph-rows`, timed, outside every group, on the L4. A job that joins `premerge` runs once untimed on each host it names first. The CPU tests need no job: they are `ctest` tests without the `gpu` label and run in `unit` and `unit-sanitize`.

## Plan of Work

Four milestones, because the forms of `M1` and `M2` are cross-child contracts that are read before anything is built on them, and because `M3` and `M4` wait for different milestones of `N2`. Each is reviewed by `doperpowers:review-code` at `high` over its range, briefed with this plan and the composite's section. Test kinds (`t.*`) and their kernels are this child's own; a milestone's "starts from" names evidence to read, never code to copy.

### M1 — The node's logical half, the key, the preset

- **Goal and observable result.** `cpp/graph` builds on every host as `pld_graph`, and `ctest --preset release -R '^pld_graph_'` passes with no device, in `unit` and `unit-sanitize` on `mac` and `linux`:
  - **Types.** Each of `T1` to `T12` refuses a graph built to break it, naming the rule; a graph with a test kind inserted at each of stages 1, 6 and 7 is accepted.
  - **Today's graph and the key.** Descriptions come from snapshots through `N1`'s `describe_snapshot`: every fixture of `pld_closedform_s3` and `pld_closedform_k6`, hand-built snapshots that hold every member of every union, and blank frames (no overlay draw, an empty 3D section) that differ in `frame_size` or in the background. Over them the frame key's equal classes match `ir::frame_key`'s in both directions; changing any one field the schema reaches changes the key and changing an entity id does not (`pld_scene_key_contract`'s field-walk case, run with the graph's hash); adding a root changes no key. Golden bytes for one node hash of each kind and one frame key are committed with the test, computed over fixed, made-up section hashes: they pin this child's encoding and do not move when `N1`'s section hash changes form (two levels by position, with `N1`'s `M3`). Every expected value over a real description is derived from `N1`'s library when the test runs.
  - **Identity.** A test blur at radius 0 is absent from the graph; two frames that differ only in it share a key; animating it late in a run of frames changes no earlier frame's key.
  - **Other frames.** A test kind that reads its input at offsets −1 and +1 has a hash that changes when a neighbour's product hash changes and at no other time; a kind wired to read its own output, and a chain of three kinds that reaches its first through two offsets, are refused (`T10`); a read before the scene's first frame is an absent input with one encoding, whatever range a job asks for.
  - **The preset.** Resolution for both classes over made-up facts: the first group with a member registered for the class wins; a group none of whose members' needs hold fails naming the kind, each member and its need, and a later entry of the line is not taken; a group with one member whose needs hold resolves; a tuning name with no registered sweep is refused. The preset key changes with any setting, with the class and with any resolved group id, and not with the name or any tuning value. Every built-in preset's settings equal the present registry's, by a test that names the preset and the setting when they differ. The render epoch changes with the math library's identity.
- **Interfaces it exposes.** The logical half of `NX6` (kinds, types, checks, the hash), `NX2`'s frame key, product key and render epoch, and `NX8`'s registry and `ClassPreset`, fixed in their rules from the commit that lands. A later change to a rule goes to the composite's writer first.
- **Scope boundary.** No plan, no pass graph, no device, no Slang.
- **Needs.** Requests 1, 2 and 3; `N1`'s `M1` and `N2`'s `M1`, for the names in Grounding and no others.
- **Order of commits.** The `preset.fbs` hunk of request 1, with the schema version's bump and its test, is the branch's first commit and stands alone. The test hashes every built-in preset, resolved for each backend, before the hunk and after it, and compares them all (the schema owner's requirement: every key, not an assertion on one). It stands alone so that it is the only commit to change if the schema owner prefers typed tuning fields. The build line of request 2 is a commit of its own too.
- **Proves (of `N3`'s acceptance).** Types; Key, but for the edit cases, which need packages and join in `M2`; Preset and variants; the keying half of "a node that reads another frame's product".
- **Starts from.** `cpp/rhi/src/preset.cpp` and `cpp/rhi/tests/preset_test.cpp` for resolution's cases as `K2.c` left them; `cpp/ir/tests/keys_test.cpp` for the key tests' form; `N1`'s contract section for the encoder.

### M2 — The plan and its instances, proved on the CPU

- **Goal and observable result.** The executable half exists: implementations, fused forms, the lowering (`L1` to `L7`), instances with their reservation, CPU work, verdicts and retry, the single-threaded resolver, and `pld-graph plan`, which prints a graph, its plan and an instance. Test implementations record against `N2`'s trace backend. `ctest -R '^pld_graph_'` passes with no device:
  - **The plan is the same cold and warm.** Each arm lowers afresh, with the memo bypassed, so equality is not the memo answering twice. A seeded test implementation whose fragment reads the capacity table through a test hook makes the arm fail, which shows it can. For every test graph the plan value is equal with the resolver answering "read", "produce and publish" and "produce and keep" for everything and in a mix, with the capacity table empty and warm, under every pick of the chooser (over a group whose members have different passes and scratch), and with the nodes inserted in shuffled order. The instances differ, and only as `L2` says: an instance with a product read is the instance with it published, less the producer's unit; an instance with it kept has no unit, and the producer's passes are in the host's recording, writing a frame-local slot.
  - **Every instance is a valid pass graph.** Over a sweep of every registered tuning field, each instance passes the layer's `validate` and runs through the trace backend (record, submit, complete) with no refusal.
  - **`L5`'s checks refuse.** One seeded bad implementation per check: a missing part; a read before the last part; a second band of a render target declared `Write`; a judged segment that shares its readback slot; a reservation below the sum.
  - **Fusion's conditions.** A chain fuses. Across a product of a `shared` kind it fuses when the resolver's answer for that product is "produce and keep" and does not when the answer is "read" or "produce and publish"; the plan value is the same under all three and holds both lowerings; and with two `shared` products in one chain the instance takes the longest match whose `shared` products are all kept. A chain does not fuse when an elided product has two consumers, is a root, is read by another frame, or has no rounding function, when a module lacks the contraction mark, or when `unfused` is on. Of several matches the longest wins, then the lexically first.
  - **Roots.** Adding the ids root or the cache root leaves the set of passes that reach the picture's slot unchanged; a node asked for ids is produced and frame-local.
  - **Verdict and retry.** Over the trace backend, a table of cases gives the verdict "The verdict" states, and the retry carries exactly the slots before the cutoff; the layer accepts every `carried` declaration. The cases: an overflow private to the frame, with a kept slot written before it, in it and after it (only the first is carried, and an accumulator is not added twice); an overflow in a producer's unit judged in a segment before the product's last write (rejected, the product failed, never published); a host segment invalidated because its producer was rejected (its slots are produced again, and the resolver is asked again); a failure in each segment of a three-segment recording.
  - **The 3D view's form.** `y10.v1` is registered, and its components equal Tier 1's `Y10` as `cpp/render/tier1/include/palladion/render/tier1/tier1.h` states it (formats, the 64-byte record), read from that header's text by the test's author, with no link to `cpp/render/`.
  - **Stage 7, in structure.** A test encode kind writes the picture into one of the trace backend's test surfaces and ends with a `HandOff`; a frame judged to have overflowed is not given, and its retry binds the same surface again, written first.
  - **Units.** Two frames whose nodes read each other's products at offsets +1 and −1 give segments the layer accepts in the order the instances state.
  - **The key's edit cases.** `pld_scene_key_contract`'s cases, linked with the graph's hash, once `N1`'s `M2` is on trunk; else they join `M4`.
- **Sent as soon as it exists, untimed, from `palladion-cpu`, with the machine's load at the time:** the cost of planning a frame, cold and from the memo, of instantiating it, and of the layer's `validate` and derivation on the result, for three shapes: today's 2D-only frame, today's 3D frame at 8 shutter steps (its real kinds with stand-in implementations of the present passes' shape), and a test graph of 200 nodes.
- **Interfaces it exposes.** The executable half of `NX6` (what an implementation declares, the resolver, the chooser, the capacity table, the verdict), fixed in its rules from the commit that lands. `N4`'s, `N5`'s and `N6`'s plan authors read it from trunk.
- **Scope boundary.** No GPU; no Slang is built (a test implementation's record callback names a pipeline by id and pushes bytes, which is all the trace backend takes).
- **Needs.** `N2`'s `M1` whole (`pass_graph.h`, `gpu.h`, `pld_gpu_trace`).
- **Proves.** Plan; the structural half of fusion, reuse, insertion and the entity buffer; the untimed half of the planning cost.
- **Starts from.** `N2`'s NX4 table of cases, each of which has a test graph here; the hand lowerings of the two reads (`N2`'s plan, Progress); the present frame's passes as surveyed in the first read, for the stand-in shapes.

### M3 — Fusion, reuse and insertion on the GPUs

- **Goal and observable result.** `tools/gate run graph-check --host mac,l4` passes with zero backend errors: Metal 4 and the pre-flight on the `mini`, Vulkan on the L4, each under validation; and on `linux` once `N2`'s `M4` has put the CPU driver there. Every arm runs test kinds with real kernels, and every integer kernel is also checked against values computed on the CPU:
  - **Fused equals unfused, bit for bit, per executor.** Chains of two and three pointwise kernels whose arithmetic contraction would change (`a*b+c`, `c+(1−a)*b`, an interpolation), with the elided products in a binary16 and an 8-bit form, over fixed seeds of chains and parameters, with contraction pinned. A control built through a test-only path without the pin differs from the unfused chain on at least one input on each GPU, which shows the arm can see what it guards. It is no synchronisation control: it runs on an unmutated device under derived synchronisation, and its kernels are straight-line arithmetic with no loop and no index taken from data, so nothing in it can hang a GPU.
  - **Reuse equals rendering again.** A product of a `shared` kind gives its reader the same bytes when it is read in each of the layer's three states (produced in this frame's submission; produced by an earlier submission still in flight; complete), when it is kept unpublished in the reader's own frame, with `no_reuse`, and after the store was emptied by force. A kept product is never a hit: a second frame with the same node produces it again. **For every fused form across a product of a `shared` kind, on every device class that has it, the arm compares a reader's bytes with the product read, published, kept and fused, and kept and unfused** (binding, from the ruling on entry 19; this child's test kinds here, and `N5`'s fused 2D output and `N4`'s forms as instances in their own jobs). Each arm records what it produced against what it read: the cold arm shows no read, each reuse arm at least one (`NA2`'s form).
  - **Insertion.** A package-style kernel (a `Compute` pass flagged `kPassNoAddress`, written against the signatures of `NX6`) is inserted at stage 1 as a data texel and at stage 6 as a frame effect and as a frame filter, into graphs that rendered without it. The pointwise one runs separate and specialised, with equal bits.
  - **Other frames.** A run of frames with the temporal test kind, rendered in order, shuffled, and as two shards split at every boundary, each shard producing the neighbours it needs: equal bytes, and equal keys.
  - **Identity groups.** A test kind with a CPU executor and a GPU executor: the compare arm shows equal bytes, and a frame's bytes are equal under every pick of the chooser.
  - **Roots.** The picture's bytes are equal with and without the ids root and the cache root.
  - **The entity rule.** Ids through a `keep` blur equal the input's ids; ids through a `remap` warp equal the CPU's nearest fetch through the inverse map.
  - **Tuning.** Every registered field's sweep, among them the splits (a product, a band and a dispatch split at several sizes) and the cuts (1 to 4 lists recorded on as many threads): equal bytes.
  - One pass of the whole job under the layer's oracle mode and one under its poison mode, per executor, as cross-checks: equal bytes.
- **Interfaces it exposes.** The Slang signatures of `NX6` in their final spelling, compiled on both targets; the forms' rounding functions (`shaders/graph/palladion/graph/forms.slang`), which `N4`'s and `N5`'s fused kernels share.
- **Scope boundary.** No slot the GPU sizes, no surface, no retry on a GPU: `M4`. No production pass, ever.
- **Needs.** `N2`'s `M2` (both backends, `pld_gpu_shader_library` with `NO_CONTRACT`, `pld_gpu_testkit`) and `M3` (products and kept slots across graphs on a GPU, the budget); requests 2 (`shaders/graph`) and 7.
- **Proves.** Fusion, reuse and insertion on graphs of its own, but for stage 7; the entity buffer.
- **Starts from.** Spike B's `pgl_contract_test` for inputs where one rounding and two differ, and its paint in two forms (`paint.slang`, `paint_kernel.slang`) for the specialised arm.

### M4 — GPU-sized work, the output stage, the gate job, the rows, the report

- **Goal and observable result.** `graph-check` gains, on the same executors:
  - **A pool that overflows.** A test kind that bump-allocates into a pool by bands, with a consumer sorted by a total key, as a shared product's producer and as frame-private work. The capacity sweep (the table empty, warm, forced too small, forced too large) gives equal bytes. Frame-private, too small: the verdict is a retry without rejection, the surface is not given, and the retry carries the kept slots and writes the same target. In the shared producer, too small: the segment is rejected, its readers are invalidated, the product is produced again at the demand, and a slot kept by an earlier segment of the host frame is carried. Every arm equals the run that fitted the first time.
  - **Stage 7.** A test encode kind writes the picture into a `Readback` root on every executor, and into a free surface from `testing::surfaces` with a `HandOff`; a frame judged to have overflowed is not given and is written into the same surface again.
  - **A frame over several graphs (`B12`).** A test kind that accumulates over `k` graphs with kept and carried slots, stopped by a rule over a readback value, equals the same work in one graph, for several `k`.
- `graph-check` is proposed for `premerge`, after one untimed run on each host it names; `graph-fuzz` exists on demand.
- **The rows.** `tools/gate run graph-rows --host l4`, timed, on the L4's CPU: the three shapes of `M2`'s table, cold and from the memo, with the layer's `validate` and derivation beside them. Reported, never a bar (`P1-D8`).
- **The report** (`…-n3-report.md`): what was built against each acceptance item, the rows, every cost a rule of this plan was seen to cause with its figure and the proposal sent for it, what the headers say where this plan's spelling changed, what `N4`, `N5` and `N6` should read first, and what remains.
- **Scope boundary.** The real sinks, the real passes and the production resolver are `N4`'s.
- **Needs.** `N2`'s `M5` (the bump helper, indirect work, `testing::surfaces`); a timed window on each host, asked of the composite's writer.
- **Proves.** Stage 7; the retry half of reuse; the planning cost, timed; and closes the list.

## Acceptance & Verification

| `N3`'s acceptance item | Proved in | By |
|---|---|---|
| Types | `M1`, `M2` | `ctest --preset release -R '^pld_graph_types'`: one refusing test per check `T1`–`T12`; in `M2`, the 3D pass's buffers are the product of `engine.view3d` in form `y10.v1` |
| Key | `M1`, `M2` | the classes against `ir::frame_key` in both directions; the field walk; `pld_scene_key_contract` linked with the graph's hash; the identity case on the test blur |
| Plan | `M2` | plan values equal cold, warm and mixed; every instance passes the layer's `validate`; `pld-graph plan <graph>` prints the same plan in each case |
| Preset and variants | `M1` | resolution's cases; the key's cases; the built-ins against the present registry |
| Fusion, reuse and insertion, on graphs of its own | `M2` (structure), `M3`, `M4` | `tools/gate run graph-check --host mac,l4,linux` exits 0 with zero backend errors and, per arm, `differing 0` |
| Real instances | not here | `N4`, `N5` and `C2`, each as "`N3`'s property holds on this instance" |
| Entity buffer | `M2`, `M3` | the roots arm; the `keep` and `remap` arms; ids never read from the store |
| The cost of planning | `M2` (untimed), `M4` (timed) | `tools/gate run graph-rows --host l4`; the report's table |

**The standing sweeps and compare arms** that the design's plan rule asks for, each an arm of `graph-check` that fails on a differing byte: the executor within an identity group (the compare arm and the chooser sweep); capacities learned from earlier frames (`L6`'s four states); every registered tuning field; the roots; hit, miss and in-flight; a kept product fused across and not. The coverage reference is `N5`'s arm, under the same rule.

**Verification of this plan:** its author's self-review, then one buildability read by `doperpowers:adversarial-reviewer` (the composite's section 17). **Of the branch:** `doperpowers:review-code` at `high` on each landed range; the lander's `premerge`.

## Hosts and runs

Sizes are estimates for asking, not limits. No milestone uses the MacBook's GPU. No L4 window is fixed here: a hold is sized to its run as that run was first measured untimed, plus a small margin, and the runs of one milestone are grouped into one boot where they follow each other.

| Milestone | `palladion-cpu` | The `mini` (through the gate) | The L4 (held around each run) |
|---|---|---|---|
| `M1` | builds and CPU tests, untimed: a cold release and sanitize build once, then minutes a run | `tools/gate run build unit --host mac`, once | none |
| `M2` | builds, CPU tests, the untimed cost table | `build unit --host mac`, once | none |
| `M3` | builds; the CPU-driver arm of `graph-check`, about 10 min a run, once `N2`'s `M4` has landed | `graph-check --host mac`, about 10 min a run, some 12 runs | `graph-check --host l4`, some 8 runs |
| `M4` | builds | about 6 runs of 10 min | `graph-check --host l4`, some 6 runs; `graph-rows` timed, twice, one token per run |

The MacBook compiles `cpp/graph/`'s own targets at four jobs inside `tools/env` and runs its CPU tests; nothing else.

## Notes and pitfalls (advisory, provisional)

- **The plan's memo is keyed by tuning too.** Tuning is outside the preset key and still changes the plan, so a memo keyed by shape and preset key alone would hand one sweep arm another arm's plan.
- **A capacity's id is the kind, the implementation and the slot's role, with the preset key**, not the node: a capacity learned on one frame has to serve the next, whose node has another hash, and must not serve another output size.
- **A plan fragment gets a copy of the node's shape, not a reference to the node.** A reference would let it read values, and `L1` then holds by care only.
- **Fused forms multiply.** Register a chain only where a measurement shows it pays (the 2D output is the one known case); unfused is always correct, and every form registered is a kernel to compile, cache and compare.
- **On Metal, Slang gives every entry point all of its module's parameter blocks** (the interface ledger's rule for `K6`): one module per kernel, the fused ones included.
- **The pre-flight driver replays a fragment per sample after a device atomic.** The pool test kind is compute only, so that it means the same on all three Vulkan executors.
- **The trace backend cannot see a wrong load action or a read of unwritten bytes**; the layer's poison mode on a GPU can (a discard becomes a clear to the pattern on every class), which is why `M3` runs once under it.
- **A hash domain string is never reused for another meaning**, as `N1` holds of its own; a changed node encoding takes `…node.v2`.
- **The time budget that cuts a long frame into segments** is Phase 2's; the form here (segments at judged points, graphs in sequence) is what it will set a size on.
- **Spike B's code is evidence.** It was written against another interface; no file of it is copied unread.

## Deferred

- **A 3D view node per distinct step.** The step selector of `engine.view3d` is all-or-nothing (`D4`): with several shutter steps and a 3D picture that varies in only some of them, every step is rendered. It costs nothing today, since no built-in preset has more than one step. Lifting it needs one thing from `N1`: a hash of the 3D picture per shutter step (the view's step and each per-step vector's entry at that step), of the same shape as the per-step list hashes its `M3` exposes for the overlay. It changes frame keys and no bytes. It is measured, and asked of `N1`'s author through `C12`'s writer, when a preset with several shutter steps exists.

## Outcomes & Retrospective

Pending.

## For the composite's writer

**Sentences of the design this plan's residue changes.** Entries 1 to 16 and entry 19 are applied in the design at the pin above; each is kept here with what it replaced and its evidence. **Entry 20 is open.** Entries 17 and 18 are the Phase 1 writer's and the ledger writer's to write. The numbers are not reused; a new entry takes 21.

1. **`N3`'s section, acceptance, "Preset and variants":** "…are defined here and moved out of `cpp/rhi/` (`NX8`) with `C1`'s leave while `C1` is live…". *Proposed:* "…are defined here, in a registry written new under `cpp/graph/` beside the present one, which stays frozen in `cpp/rhi/` for the present path until `N7` removes it…". *Evidence:* six files outside `cpp/rhi/` include `rhi/preset.h` and are `C1`'s; the two registries key by different things (pass and backend; node kind and class).
2. **`NA6`:** "…are removed, after the preset and variant registry has moved out of `cpp/rhi/` (`NX8`)." *Proposed:* "…are removed, once every caller resolves its preset through `cpp/graph/`'s registry (`NX8`); the registry in `cpp/rhi/` and the `ResolvedPreset` table go with the directory." The same for `N7`'s "Removal" item ("the preset and variant registry is out of `cpp/rhi/` before the directory goes").
3. **Section 15, the path table, `N3`'s row:** *Proposed:* "`cpp/graph/` (new; `N6` under `kernel/`); `shaders/graph/` for its test kernels and the forms' rounding functions; `ci/jobs.d/n3.toml`; its plan and report. The preset and variant registry is written new here, beside `cpp/rhi/include/palladion/rhi/preset.h`, which `N3` does not edit" and the jobs "`graph-check` (hosts `mac`, `l4`, `linux`); on demand `graph-fuzz`, `graph-rows`".
4. **`NX8`'s row.** In "What it replaces": "…which moves out of `cpp/rhi/`, with `C1`'s leave while `C1` is live, before `N7` removes that directory" becomes "…which a registry in `cpp/graph/` replaces and `N7` removes with that directory". *Add:* "The resolved preset on the new path is a new table, `ClassPreset`, whose canonical hash is the preset key and which names the device class; a preset's line is per node kind and device class. A tuning field is a named value with a registered sweep." *Evidence:* `cpp/ir/src/hash.cpp:130-161` writes every field, an absent scalar as its default, so `device_class` as a field of `ResolvedPreset` would move every present-path preset key whether set or not. The request this corrects is the one the writer carried as "`device_class` on `ResolvedPreset` and `PassPreference` … with existing preset keys unchanged while unset": the second half cannot hold for a field, and holds for a new table.
5. **`NX2`'s row:** "…the frame key, which is the graph's Merkle hash over those section hashes, and the render key and render epoch built from it…". *Add:* "The frame key is the hash of the picture node; the output encode, a cache write, the sink's kind and entity ids are roots outside it. The render epoch takes the math library's identity as a fifth input under a new domain string." *Evidence:* `B1` (the key is the picture's); `N1`'s `D12`.
6. **`N3`'s section, acceptance, "Key":** after "…and it is stated per node kind", *add:* "None of today's node kinds has an identity condition, so on today's content the test holds in both directions; the relaxation is shown on `N3`'s test kinds." *Evidence:* `snapshot.fbs:21-27` and `N1`'s one-encoding rules already give an empty section and an unshowable value one form.
7. **`NX6`'s row:** *Proposed:* "A node: its declared types, parameters, identity condition, reach, its rule for the entity buffer and its reuse; its implementations and what each declares to the plan (needs, identity group, forms, the judge); fused forms; the per-segment verdict handed to `N4`; and for a package kernel its Slang signature per extension point and the cap on its parameter block (80 bytes, handles included). The 3D pass's buffers for the composite are a product under this contract, in the form `y10.v1`."
8. **4.12, "Reach and ids":** "What such a node does to the entity-id buffer (`X4`) is not yet defined. It is defined in the node interface before any package node may move or spread pixels…". *Proposed:* "Such a node declares `keep` (ids pass through unchanged, read where the geometry is: a blur, a glow, a shadow) or `remap` (it supplies the inverse of its coordinate map and the engine fetches the nearest id: a warp, a displacement, a placed view). A package kernel is `keep` only until `N6` gives a filter a signature for its inverse map. An ids product is frame-local and never read from the store, since entity ids renumber with the package, and a node asked for ids is produced in that frame." The row of section 13's delegated unknowns ("What a node that moves or spreads pixels does to the entity-id buffer") is answered by this.
9. **4.12, "Fuse, with four conditions":** "The plan may compile a chain into one kernel or dispatch." *Proposed:* "The plan may lower a chain to one kernel, chosen among fused forms built when the engine is built (or, for a pointwise package kernel's specialised form, when the package is built); the daemon composes none at run time." *Evidence:* 4.11, "the daemon links no compiler front end".
10. **4.11, "One source type, three origins" and "Appearance only":** *add:* "A package kernel's parameter block is at most 80 bytes with its texture and sampler handles, which are declared by being its fields and are each bound to a package resource or to another node's output; its identity condition and its reach are `ExprIR` expressions over its parameters, evaluated by the daemon; instance data is a data texture read as a table, with a count its parameters give." *Evidence:* the 128-byte pushed block of `N2`'s `NX3`; the daemon runs no Slang on the CPU.
11. **4.12, "Memoise":** *add:* "The 3D view is one node across a frame's steps when nothing 3D varies inside the shutter and one per step otherwise, as today; two equal steps of a varying view are not found, since `N1` hashes the 3D section once." *Evidence:* `N1`'s contract section (one hash for the 3D section, per-step vectors inside).
12. **4.12, "Product types":** *add after the table:* "A product also has a form, which is how it is stored. Forms are the execution plan's and enter no key; a kernel rounds with its form's own function before it stores, so that a store is exact on every device and a fused kernel can apply the same function." *Evidence:* root `I6` (a half-float store's rounding is the device's); spike B's `pglRoundHalf`.
13. **4.12, the plan rule,** names a fourth thing outside it: whether the frame that produces a product of a reusable kind publishes it to the store or keeps it to itself, which is the scheduler's choice; an unpublished product is frame-local and is never a hit. `N3` builds all three answers of `L2`, and `graph-check`'s reuse arm compares a reader's bytes with the product read, published, kept and fused, and kept and unfused. *Evidence:* the plan cannot know whether a later frame will want a product, so without this every frame's 3D view is allocated from the shared budget (127 MiB resolved at 4K, up to 506 MiB more with every pixel's samples; root `I4`) and produced in a unit of its own, for nothing under a moving camera. It changes no byte: a product that is read or published is materialised, and one that is kept may be elided where a fused form covers the chain across it, which equals the unfused chain under fusion's other three conditions (`L3`; restated with entry 19).
14. **4.12, "Other frames": "…products get a disk cache keyed by node hash and epoch…"; 4.13: "…cached under the node's hash and the sample range".** *Proposed:* "…keyed by the product's key: the node's hash, its port, the preset key, the epoch, the stored layout and, for a partial frame, the sample range." *Evidence:* a product's bytes depend on the preset (its form, the output size) and on how tuning split it, which the node's hash and the epoch do not hold.
15. **`B19`, and 4.12, "Randomness": "a stochastic node's seed is a function of its input hashes".** *Proposed:* "…of the node's hash (its kind, its parameter values and its input hashes)". *Evidence:* two nodes of one kind over the same input with different parameters would otherwise draw the same numbers, and the design's own "grain that should move takes time as a declared input" already makes a parameter change the seed.
16. **`N4`'s section** (for its dispatch): it implements the resolver, the chooser and the capacity table that `N3` defines; it calls `N3`'s `judge` inside `onSegment` and its `retry` after; each product a frame produces and publishes is a recording of its own on a frame of its own; and it admits a producer's unit before any frame that reads its product. **`N5`'s:** the 2D section's forms register as one identity group with a compare arm, all with the same forms on every port. **`N6`'s:** its resource kind carries the identity and reach expressions and each texture field's binding; its builder checks the 80-byte cap; it registers a package's specialised forms as fused forms when the package opens, only where the blob matches the engine build; the published Slang module holds `NX6`'s signatures.
19. **Ruled as proposed (`C12`'s writer, 2026-12-12; the design at `b1bf396b6`, 4.12, with the reuse arm's comparison made binding on every device class that has such a fused form). `B10`'s first condition (4.12, "Fuse, with four conditions"), as it read:** "(1) Materialisation points are fixed by the plan, and a product that can be memoised is never fused across; otherwise a cache hit would cut a chain that a miss fuses, and cached and uncached bits would differ…". *Proposed:* "(1) Where a chain crosses a product of a reusable kind, the plan fixes both of its lowerings, the fused and the unfused. That product is materialised whenever the resolver's answer is to read it or to produce and publish it. Where the answer is to produce and keep it, the instance takes the fused lowering. A hit then cuts a chain that a kept miss fuses, and the two give the same bits because conditions (2) to (4) make the fused chain equal the unfused one, which the oracle holds per device."
    - *What it changes here.* `L3`'s first sentence becomes "a product of a `shared` kind is materialised when it is read or published; kept, it is elided where a fused form covers it". The fused forms' first condition, "belongs to a node whose reuse is `frame`", gains "or is kept in this instance". The plan stays a function of the shape alone: it holds both lowerings as it holds every member's fragment of an identity group (`L1`), and the resolver's answer picks between them in the instance (`L2`). Entry 13's last sentence ("the product is materialised either way") is restated with it.
    - *Evidence.* 4.7's first lever is the 2D frame resolved straight to the output "where no cache write is wanted", which is the answer "keep". The 2D section's kind is reusable (an overlay under a moving 3D camera keeps its product), so under the condition as written no frame fuses across it, and the lever cannot be reached through the graph: every frame writes the 16-byte record (133 MB a step at 4K) and reads it back. Spike B measured what that costs, the fused output at half the frame's GPU time (mini 0.53 to 0.25 ms at 1080p and 2.12 to 0.96 at 4K; L4 0.58 to 0.32 and 2.51 to 1.26).
    - *Why bytes stay equal.* A hit's reader runs the unfused consumer over the stored product, which is the unfused chain. So "a hit equals a fused miss" is "unfused equals fused", the equality condition (3) already holds and a render with `unfused` on already relies on. It adds no new class of difference, and root `I3` holds as before.
    - *What it costs.* A plan holds two lowerings of such a chain. `graph-check`'s reuse arm compares a reader's bytes with the product read, published, kept fused and kept unfused. Publish-or-keep, already the scheduler's, now also decides whether the chain fuses, so `N4`'s policy matters for speed; in a batch the node hashes of the frames ahead are known, so it can publish exactly when another frame holds the same hash.
    - *The alternatives that leave `B10` as it is.* The 2D section's kind declares `frame`, which gives up a still overlay's reuse under moving 3D. Or the builder gives the 2D section a reusable kind only in a frame that has a 3D view, which keeps both for a 2D-only frame and gives up the fused composite in a mixed frame whose overlay changes.
    - The ruling came before `M2`'s close, so `M2` builds it: the chain matcher and the "Fusion's conditions" proof change in place.
20. **Open. `N4`'s section** (for its dispatch, beside entry 16): before it records a retry, `N4` grows the frame by what the instance gives as `growth` (the retry's reservation less what the frame has free). *Evidence:* the layer binds a retry's slots while the frame still holds every slot the previous recording kept, carried or not, so a retry of the same size is refused memory in a frame that did not grow (`M2`, on the trace backend). A frame that retries then holds up to about twice its reservation while the retry is recorded, which `N4`'s admission should know. Narrowing that is `N2`'s (release, before a retry binds, the kept slots it does not carry); not proposed now, since it pays only on a frame that overflows.


**For the Phase 1 spec's writer and the interface ledger's writer** (theirs to write):

17. **The ledger's row "Render preset and variant registry":** its `C12` sentence ("…`changed <commit>` when it moves out of `cpp/rhi/include/palladion/rhi/preset.h` into `cpp/graph/`…") becomes "…`C12`: replaced on the new path by the registry in `cpp/graph/` (`N3`): per node kind and device class, resolved into `ClassPreset`; this row's registry stays for the present path until `N7`". The shared-files row's "`preset.h` moves to `cpp/graph/` (`N3`, `NX8`) with `C1`'s leave while `C1` is live" becomes "`cpp/rhi/`'s `preset.h` is not edited by `C12`; `cpp/graph/` holds the new registry".
18. **The gate jobs** of request 7, and `cpp/graph/` and `shaders/graph/` in the ledger's table of new directories.

**Requests to other owners,** which the writer carries; each is stated in full under "What this child needs from others":

| # | Owner | What | Needed by |
|---|---|---|---|
| 1 | the schema owner (form accepted; reads the commit) | `ClassPreset` with `ResolvedImplementation`, `ClassPreference` with `Preset.class_preferences`, `TuningEntry` with `Tuning.entries`, in `preset.fbs`; no existing key moves | `M1` |
| 2 | `C1` (leave given) | `cpp/graph` and `shaders/graph` in the top-level build | `M1`, `M3` |
| 3 | `C1` (leave given) | a second `preset.h`, and one test linking `pld_rhi` as the tripwire between the registries | `M1` |
| 4 | `N1` (taken) | the field walk as a case of `pld_scene_key_contract`; `scene3_steps`; `Encoder` public | `M1` |
| 5 | `N2` (taken) | `pld_gpu_trace`; `noContract` on a module; `pld_gpu_testkit`; `testing::surfaces` | `M2`, `M2`, `M3`, `M4` |
| 6 | the composite's writer | `shaders/graph/`, `ci/jobs.d/n3.toml` and the report in the path table | `M1` |
| 7 | the ledger's writer; `C1` (leave given for the file) | `graph-check`, `graph-fuzz`, `graph-rows` (timed, on the L4, in no group) | `M3`, `M4` |
