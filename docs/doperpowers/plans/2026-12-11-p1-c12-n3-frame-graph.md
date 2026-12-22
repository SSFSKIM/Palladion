# C12.N3 — The Frame Graph and the Execution Plan: execution plan (2026-12-11)

> **Cites:** `docs/doperpowers/specs/2026-12-11-below-package-design.md`, child `N3`, `parent-pin: b06162ca77866b459a6779b81a96cef308c78850 (sha256:d74d48ae83d07dab065ccb34bd67ae70981b507dac3520339a3a4338276d0217)`. That section and what it names (4.4, 4.11 to 4.13; `B1`, `B9`, `B10`, `B11`, `B19`; `NX2`, `NX4`, `NX6`, `NX8`) are the design and the acceptance; this file is their execution and restates neither. The composite has one writer, `C12`'s session. A contract question, a change to acceptance, or anything that touches another child's paths goes to that writer before it lands, and the binding sentence stands until that writer rules.

## Purpose

When `N3` is done, a frame below the package is two values and a rule between them. The first is a graph of typed products built from `N1`'s frame description, whose hash is the frame key. The second is an execution plan lowered from that graph, which is the same value whatever is cached, whatever frames are produced beside it and in whatever order. Every engine pass, and every pass a later child or a package adds, is a node of the first with implementations registered for the second. `N4` ports the present passes as such implementations, `N5` the 2D function, `N6` package kernels; none of them writes frame-loop code to place a pass.

It is seen working on graphs of its own, with test kernels this child owns: on the GPUs by `tools/gate run graph-check --host mac,l4`, and with no device by `ctest --preset release -R '^pld_graph_'`, which proves the types, the key, the preset, the plan and its instances.

**What this file holds.** The headers under `cpp/graph/include/palladion/graph/` are the interface document: names, fields, limits and refusals are there, and a rule stated there is only named here. This file holds the contracts other children build on with their reasons, and the work not yet built. Text marked *not on `main`* names the branch that has it.

Terms. A **node kind** is an operation with a meaning (the 3D view, a composite, a filter). A **node** is a kind with parameter values and inputs. A **product** is what a node's output port holds; its **type** is what it means (4.12's four parts) and its **form** is how it is stored. An **implementation** is code registered for a node kind that turns a node into passes. A **plan** is the lowering's output before sizes and cache state; an **instance** is a plan made into pass graphs for one frame (`NX4`); a **unit** is one of its pass graphs, with a recording of its own. A **root** is an output a job asked for.

## Progress

Landed:

- [x] The plan approved by `C12`'s writer after one buildability read, on 2026-12-11.
- [x] `M1`, the node's logical half, the key and the preset, with the proofs the tests cite as "Types", "Today's graph and the key", "Identity", "Other frames" and "The preset": #307.
- [x] `M2`, the plan and its instances, proved on the CPU: #313.
- [x] `M3` part 1, fusion, insertion, identity groups, roots, the entity rule and tuning on the GPUs, and `graph-check`: #346. Its cost follow-up, `graph-cost`: #373.
- [x] Streamed composition, by the advisor session: singleton fusion, ordered reductions, scratch reuse: #351.
- [x] `RecordContext::pin` #377; which elements' ids a node reads #378; runs of regional nodes (`L8`) #387.
- [x] In the thirty-second landing: `InputShape::first_same` #396, `Records` #397, the output kinds #398, `ChainLink::steps` #399, a retry's CPU work skipped where its regions are written #401, `InstanceContext::demands` #403, list cuts on `apple_tile` #405, sizing after the resolver's answer #406, part writes #413 and #418, what a retry carries #414, the bound on one dispatch #415, lifetime-local scratch #416, recycled views #417.
- [x] Calibration: the keep-awake form, typed prices, zero-chunk cuts #528; the over-bound chunk and the hard ceiling #538; demands seen by `sizes`, and a stray judge index as terminal #540; the Apple filter row #541; candidate fits #545; the quiet guard's scan #552.
- [x] Carry per step on a retry #546; the row quantum #580; in landing #657, `graph-check` waiting out a refusal #624 and the Readback-root rule #633.
- [x] In landing #736 (the forty-third and forty-fourth): the reader's region grant ("What is needed of a view" in `L4`) #672; `N5`'s `A`, a fused form that needs an input absent #676; its `C`, an executable that says whether it fits a frame #688; a form that names its member, and the preset's evaluator picking the expression group #695; views recycled several at a time #699. The last lets the 8-view fold be the default above one step.

Built, not on `main`:

- [ ] A component defined only where another says so ("Smaller open rows"): #743, in the forty-fifth landing.

Open, in this order:

- [ ] Timed samples are never re-taken (`c12/n3-no-retakes`; the harness-wait ledger). For the forty-seventh landing, on the forty-sixth's tree. Measured on the L4 alone, where no sample waited for room; the first timed run on the mini shows whether one does there.
- [ ] `M3` part 2: the reuse and other-frames arms on the GPUs (#717, in the forty-fifth landing: passed on the L4, its Metal run is in that landing's checks; the comparison is a library, `pld_graph_reuse_check`, that `N4` and `N5` run on their own forms); `graph-check` on `linux` follows as a row of its own ("Smaller open rows"). After `C`, and on `main` before `N5`'s first fused form over a 3D view: with #656 the frame loop decides frame by frame whether a product is read, published or kept, and until these arms exist only whole-video hashes on two scenes check that the choice changes no picture.
- [ ] A unit may write several products: the first part of "Publishing inside the frame's unit", and what `D` builds on.
- [ ] `D`, kept entries ("Kept entries"): its measurement, then the rest. The form is accepted; no code yet. Its second user is the blurred pictures of `C2`'s paint and effects design, so it no longer waits for `N5`'s child `R`.
- [ ] The rest of "Publishing inside the frame's unit", whose tests use part 2's comparison.
- [ ] `N5`'s `B`, when `N5`'s child `O` nears steps (`O.steps`).

Open, each waiting for what it names:

- [ ] `M4`: GPU-sized work, the output stage, the rows and the report. It waits for `N2`'s `M5`.
- [ ] `M5`: the run term, the version-4 artifact, a count's prefix sums, the sittings owed.
- [ ] `M6`: the split rule; `graph::prepare`'s `OnRefusal`, only on its condition.
- [ ] "Smaller open rows": a deep chain, rings, the transient attachment on `vulkan_core`, growth by the frame's own shortfall, the encoder rule.
- [ ] "Design note: declared carry identity": not ruled, no code.

## Constraints (binding on the executor)

- **Paths.** This child writes `cpp/graph/**` except `cpp/graph/kernel/` (which is `N6`'s), `shaders/graph/**`, `ci/jobs.d/n3.toml`, its report and this file. Every other file it needs changed is a request in "What this child needs from others"; it edits none of them without the leave that request asks for, and nothing under `cpp/rhi/`, `cpp/render/`, `cpp/ir/`, `cpp/scene/` or `cpp/gpu/`.
- **Beside, not on top.** Nothing under `cpp/graph/src` or `cpp/graph/include` includes or links `cpp/rhi/` or `cpp/render/`. One test links `pld_rhi_preset` read-only, as the oracle for the built-in presets' settings (`D12`). Of `cpp/gpu` it uses the public headers, `pld_gpu_testkit`, `pld_gpu_trace` and `pld_gpu_shader_library`; only the tool includes the private `derive.h`, read-only.
- **Where GPU programs run.** This child's GPU programs never run on the MacBook, in any milestone; that is stricter than `CLAUDE.md`, which allows it under the load guard. A validated case of this child crashed there five times in six, inside Apple's own validation, and what a run there prints is evidence of nothing here. Metal and the Vulkan-on-Metal pre-flight run on the `mini` only through the gate (`tools/gate run <job> --host mac`, or `tools/gate hold mac -- '<command>'` for one case); the L4 is reached by `tools/gate run <job> --host l4`, held for the run and released when it ends. Linux builds and CPU tests run on `palladion-cpu` or an assigned eng host, one run per checkout. On `palladion-eng1`, `palladion-eng2` and `palladion-eng3` the host's heavy lock (`~/c1/n2-heavy.lock` on eng1, `~/c1/c12-heavy.lock` on eng2) covers builds, at `-j8`, long multi-core tests (the model families, whole sanitizer suites) and tests whose result depends on time; other tests run outside it at `nice -n 10`, at most 4 processes, one such run per host for this child. These hosts can be reclaimed: a line in `~/PREEMPTED` newer than a build tree means a clean rebuild, and an evidence line gives the lock and what that file said. On the MacBook a build is `cpp/graph/`'s own targets and tests, at most 4 jobs, inside `tools/env`. `l40s` is not used. The composite's writer books and runs every GPU run: an executor hands this plan's author the exact command, the commit, the host, whether it is timed and what a pass looks like.
- **A brief quotes this section.** A brief to a worker names this section and copies its sentence on where GPU programs run from the file, not from a summary, because a summary that dropped it is what sent those runs to the MacBook.
- **Validation first.** New GPU code meets validation on an executor before it runs there unvalidated, a timed job's threaded or salted variant included; the composite's section 17 has the rule with its order of runs. Every GPU job runs under the backend's validation and fails on a non-zero backend error count. Timed runs turn validation off and say so in their rows.
- **No mutated device.** This child never makes a device with one of `NX3`'s mutations. Its kernels may loop on counts the GPU wrote (the pool test does), which is safe only under derived synchronisation; the layer's own battery owns every control that drops a dependency.
- **The repository is public.** `CLAUDE.md`'s trap binds; also no token, account or instance id, tailnet name, or path naming the local user, in a commit, a log or an artifact. Every target under `cpp/graph` takes `-fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=`.
- **Rules that cost speed are questioned, with a figure** (`CLAUDE.md`, the last core invariant). The rules of this plan a cost can come from are the plan rule (`L1`: planning sees shape only), fusion's conditions (equal bits fused and unfused), "nothing is composed at run time", rounding in the kernel, the 80-byte parameter block, and a `shared` kind's product being materialised whenever it is read or published (`L3`). An executor who meets such a cost records the figure and what lifting or narrowing the rule would buy, and sends it to this plan's author with a proposal. That author sends it to `C12`'s writer, who rules what is the composite's and takes a standing invariant to the owner. Until a ruling the rule stands and the work goes on.
- **Evidence** is taken at the head merged with its predecessors (the composite's section 17), and an implementation's or a kernel's difference from the CPU model on any executor stops the landing until it is explained: neither is changed merely to pass.
- **Processes and files.** `CLAUDE.md`'s traps on shared machines bind; no `git stash`.
- **Landing.** A branch is pushed when its executor has something to show; its pull request opens against `main` once the head is reviewed and green on Linux with `main` merged in, or with the branch of the landing it follows, which the body then says. This plan's author sends `C12`'s writer the branch, the commit, what the range contains and the gate results, and that writer requests the landing. Nobody of `N3` merges it or lands code with `tools/land`. A branch stacked on others follows them and `main` by merge, never by rebase. A commit that changes the schema stands alone, bumps `cpp/ir/schema/version.toml` and lists every pin the bump moves, for the schema owner's read; so does a hunk of the job file, for its owner's.

## NX6 — the node

This section is the contract `N4`, `N5`, `N6`, `C2`, `C4` and `C5` build on. Its rules bind; spellings are the headers'. It has two halves. The logical half is what a node *is*: it fixes types and the key, and is published with `X4` and `X5` as a first version at Phase 1's close and versioned from then. Across every version nothing already paid for is bought again or marked stale, and an existing scene keeps building, any change to what it renders named and approved by the owner. The executable half is how a node is *run*: it can change with the engine build and never reaches a key.

### What a node kind declares (the logical half)

`kind.h` states every field a kind declares: its stable id, stage, ports, parameters, identity, reach, entity rule, reuse and whether it is stochastic. A kind is registered by an explicit call (no static initialisers: a static library drops them), by the child that owns it. What binds beyond the header:

- **A package kernel's kind** is its extension point's id, with the hash of its Slang source as a parameter.
- **A parameter is a value or a shape parameter.** Both enter the hash; only shape parameters reach the plan.
- **A port may read another frame's product**, at an integer offset in frames, which may come from a parameter (a window of `k`), and never zero for the node's own output (`B19`). **The reading frame's graph holds that frame's node**, built at that frame's values with its own inputs and marked with its offset from the host, so reading another frame is reuse by hash and nothing more: an instance never depends on another frame's instance, and a shard or a one-frame job produces what it reads when nobody has published it. A frame outside the scene's own range has no product: the element is absent, and the kind says what it computes without it. The range is the package's, never the job's, so a frame's bytes do not depend on which frames were asked for.
- **Reach** is an upper bound computed on the CPU from the parameters, in pixels of the output raster.
- **Reuse** is `frame` or `shared`. The plan stores a product as shared when its kind is `shared`, when a port with an offset reaches it, or when its place is read at an offset; every other product is frame-local.
- **No node is given a frame index**: the interface has no accessor for one, and time reaches a node only as a parameter a track drives.

### Product types and forms

A **type** has 4.12's four parts (`types.h`), and the graph is checked on types alone. A raster names "the frame's grid" at a rational scale and not a size, since the frame's extent is the preset's: a graph that fails its checks fails for every preset. `PerSample` allows the resolved-plus-sparse layout. **`Records`** is a structure with no raster: a table of records read whole, to which no raster, grid or reach applies, stored only in forms whose every component is bytes. A node that writes Records is in no run of regional nodes and is not cut by rows, and a regional node reads a Records input whole.

A **form** is how a product is stored: an ordered list of components, each a texture format or a byte record layout, registered by id (`y10.v1`, `ids.v1` in `forms.h`; a changed layout takes a new id). Forms belong to the executable half: the implementation that produces a product names its form, a consumer's names the forms it reads, and a plan in which they do not meet is refused by name. Two rules bind every form:

- **Rounding is the kernel's, never the store's.** A kernel that writes a component stores only values the format holds exactly, rounding with the form's own function, so the device's conversion has nothing left to choose and a fused kernel applies the same function where it elides the product. The functions are in `shaders/graph/palladion/graph/forms.slang`.
  - *What a rounding function must be:* the same function in the fused kernel and in the unfused chain's writing pass, and not one that a device or a compiler may drop or choose. So it is no device cast, no pack-and-unpack pair (both Vulkan drivers fold it to nothing) and not `OpQuantizeToF16` (it fixes no direction). A device's own store to a 16-bit float target rounds toward zero on every executor, compute and fragment alike (issue #326).
  - *Binary16* is `roundHalf`: integer operations on the value's bits, to nearest even, subnormal halves and the sign of zero kept, **clamped to the largest finite half (65504)**, so that no infinity enters a later pass. It costs under 1% of a kernel's GPU time on both classes, so no faster form has a speed case.
  - *8-bit* is the code `floor(c*255 + 0.5)` in binary32, and the value a load gives back built from integers. The code is one above exact round-half-up at 128 values, the binary32 value just below a half-code point; that is invisible and the same on every device. No integer encode is built. Contraction cannot change the code, so what holds it on each executor is the device check at the neighbours of all 255 half-code points (`GraphCheck.Unorm8EncodeEqualsTheModel`), a required case.
  - A form's function has a CPU model of the same integer steps, tested over a sweep and its boundaries before any GPU runs it, and every comparison against the model clamps as the function does.
- **Any product a package kernel reads or writes has a texture form** (`NX4`'s rule 9 forces it), and every output of a package kernel is a texture.

### The type checks

`T1` to `T12` are root `I4`'s list and are stated in `graph.h`. A graph that breaks one does not build, and the error names the node, the port and the rule; each has one test that builds a graph breaking it and expects that rule's name. A new kind is held to all twelve: `T5` allows at stage 3 only a spreading kind (weights only), a radiance kind (a pointwise map on `S/W`) and their sum, and `T10` (no node reached from itself, whatever the offsets) is what keeps a frame from depending on the whole scene before it.

Beside the twelve:

- **`roots`.** On the built graph, every root hangs off the picture: the picture is display-linear per pixel; an output root is on a node of an output kind (`engine.out.rgba8`, `engine.out.nv12`, `engine.out.surface`, each with one fixed form) that reads the picture and nothing else; a cache write is a root on the `engine.out.rgba8` node, the same node a frames output roots; an ids root is on a node with an `ids` port. This is what makes the frame key, which is the picture's hash, cover every byte a root carries: without it a graph could put an output-affecting node between the picture and the encode, outside the key.
- **A `Data` port is read as data,** by coordinates the kernel chooses, and is outside `T2` to `T5` and `T7`; `T6` holds it only as that row says. Without this a stage 6 kind could not read a stage 1 field.
- **`wiring`.** A graph that is not well formed is refused under this name before any check runs.

The checks on package shaders (4.11) are `N6`'s.

### The hash, and the frame key (`NX2`)

BLAKE3-256 with `N1`'s part encoder (`scene::Encoder`), so the two children have one. The definitions are in `key.h` and `graph.h`; what binds beyond them:

- **A node's hash** covers its kind, its parameters in declared order and its inputs' hashes, each list element with a presence byte, each other-frame element behind its offset. A field that names a package resource enters as that resource's content hash; a table index or a handle is never hashed. Types and forms are not hashed: a type follows from kinds and parameters, a form from the preset. A changed encoding takes a new domain string (`…node.v2`); no string is reused.
- **The frame key** is the hash of the picture node: the last node before the output encode, the composite today, a stage 6 node when one is present. Roots are outside it, so a frame keeps its key whatever was asked of it.
- **A product's key** covers the node hash, the port, the preset key, the render epoch and the stored layout (the form's id and `slot_bytes_limit`, which is in no other key). It holds no part count, which follows from capacities: the stored product carries its own split and its reader binds it at that split. Its sample range is absent in Phase 1 and is there so that Phase 2's partial frame needs no new key.
- **The render epoch**'s inputs are parameters; whoever renders supplies them. On the graph path: the engine build id and the colour configuration (`frame::colour_configuration_hash()`) as on the present path; `device_fingerprint_hash(facts)`; `scene::math_library_identity()`; and for the shader pack a tagged constant of the graph path's own, distinct from the present path's, so that two paths whose bytes differ never share a render key (a test shows one frame's render keys differ between them). The pack is not a hash of the warmed snapshot's modules: an opened package's fused forms change no byte and its kernels' sources are already in node hashes, so such a hash would split the frame cache by which packages are open. A pack that ships apart from the image puts its own hash there.
- **Nodes of equal hash in one frame are one node**, the host's and a neighbour's alike. That is how equal shutter steps collapse and how a still scene collapses its window, with no rule of their own.

**Today's graph** is `build_today` (`today.h`). What its form rests on:

- `engine.view3d`'s step selector gives the 3D view today's all-or-nothing rule: one 3D pass when nothing 3D varies inside the shutter (`scene3_steps` is 1), one per step otherwise. Two equal steps of a varying view are not found ("Deferred").
- `engine.overlay2d` takes `frame_size` by value and not the view's hash, so that an overlay under a moving 3D camera keeps its hash and its product.
- `engine.composite` takes `frame_size` although it computes nothing from it: otherwise two blank frames under a 2D camera zoom, which production keys apart, would share a key.
- No kind of today's graph has an identity condition: the description already leaves out what cannot show and gives an empty section one form. So on today's content the frame key's equal classes match production's in both directions, and a new kind with an identity states its relaxation of that test.
- `N4` and `N5` may refine these kinds. A change to the builder moves frame keys and nothing else, and costs nothing before `N7`.

### Roots, and the entity buffer

The set of roots is part of the graph's shape (4.12). The property that binds every implementation: **one root's bytes never depend on which other roots were asked for.** The entity buffer is the `ids` port of the nodes that have one, composited by the same nodes that composite the picture.

- **Ids never enter a hash and are never shared.** An entity id indexes the package's entity table, which renumbers when a node is added, so a stored `ids` product could be read back under another package's numbering. An `ids` product is frame-local.
- **A demand for ids never changes how `main` is lowered,** but where a fused form says it is without ids (`L3`). Ids are made in the host frame's own recording. Where that recording writes the node's `main`, the same production writes its ids, and so does a fused form that declares the ids port. Otherwise the node is produced once more for its ids and that production's `main` goes unused (a shadow production). So a job that asks for ids (the lint, a review tool) judges the picture made by the same passes as the delivered render, by construction; where a form is without ids, it judges the chain's, and the form's byte test against the chain stands in for that. A frame that does not ask pays nothing; one that asks pays up to one more production of each such node, so the scheduler's default there is to keep what is not yet published (on an eight-step 3D frame, 76 passes when everything is kept, as without ids).
- **Which elements' ids a node reads is declared per port** (`PortDecl::ids_reads`: every element, or the first). The walk that marks demanded ids follows only those. `engine.composite` declares the first element of both its ports, since it composites ids at the shutter's first step only. The declaration is a property of the kind and moves no hash or key; it changes the plan's shape only. One that is too narrow cannot read wrong bytes: a fragment that reads an undeclared element's ids is refused when lowered. A kind that needs another set of elements adds a form to `IdsRead`, never a function of parameter values.
- **What a node with reach does to ids.** `keep`: ids pass through unchanged, read where the geometry is (a blur, a glow, a shadow: they spread light, not objects). `remap`: the node supplies the inverse of its coordinate map and the engine fetches the nearest id through it (a warp, a displacement, a placed nested view). A package kernel may be `keep` only, until `N6` gives a package filter a signature for its inverse map.

### Implementations (the executable half)

A kind has one or more implementations, registered per device class by the child that writes the passes. `exec.h` states each callback, when it is called and what it may read. What binds beyond it:

| Declared | Rule |
|---|---|
| **Needs** | A predicate over `DeviceFacts` beyond its class's guarantees. Unmet, the preset fails to resolve, by name. Nothing falls through (`NX8`). |
| **Identity group** | Implementations of one kind in one group give the same bytes for every input, and declare the same form on every port and the same stored layout, so that what one member stored another reads. What differs is inside the node. The group's id is what a preset's line names and what the preset key holds. The scheduler may choose among a group's members at run time; between groups only the preset chooses. A group of more than one member is registered with its **compare arm**: a test that runs every member on the same inputs and compares bytes, which `graph-check` runs. |
| **Plan fragment** | A pure function of the node's shape and the resolved preset. |
| **Output layout**, **Sizes** | `outputs` is cheap and runs before the resolver is asked. `sizes` runs only for a work the instance records, once per such work, after the answers. A capacity the CPU can count exactly from the frame is counted. |
| **Record** | It decides nothing: which passes exist, their order and their uses were fixed by the instance. |
| **Cost** | Per pass, an estimate of one dispatch's GPU time, in femtoseconds per counted unit. The coefficients sit with the code they describe, per device class; they change the plan and no key. A dispatch whose extent the GPU writes is estimated at the maximum its argument writer clamps to. The composite's `N3` section has the rules for what a cost must count and for `Provisional` and `Calibrated`. |
| **Cut axis** | Optional, per pass: an axis its work divides along, rows for a regional implementation (`L8`) or one of its own, with a finest chunk. The lowering cuts the pass into the fewest chunks that each stay within `dispatch_ns`. Chunks never change a byte. An axis whose combine would depend on the number of chunks (a tree of floating-point partials) fixes its chunk grain as a parameter in its key. Phase 2's cut by sample count is this declaration with samples as the axis. |
| **Input region** | Optional (`input_region`): from the same inputs as Sizes, the rectangle of one input's main product that its passes may read, in that product's raster; none, the whole. A promise the reader keeps on every path it may take (`L4`, *What is needed of a view*). |
| **Fits** | Optional: whether it can run this frame within the device's dispatch limits (`C`). |
| **Judge** | Per judged point, from the words its kernels left in `Readback` slots, whether the work fitted or which capacity overflowed and by what demand. |
| **CPU work** | What a worker runs before recording, writing stream memory. |
| **Pointwise function** | Optional: the Slang function and the output form's rounding, which make the implementation usable inside a fused form. |

**Rules every implementation keeps** are the six in `exec.h`'s head, each checked by a test or a sweep arm. The reason for each that a reader is tempted to bend:

- *Planning sees shape only* (1). A fragment is handed a copy of the shape, never a reference to the node, so the rule holds by construction of the interface and not by care.
- *Bytes do not depend on how the work was arranged* (2): capacities, split sizes, the cut into chunks, lists, segments and graphs, which roots were asked for, whether an input was produced here or read, whether a kept product was fused across, which member of its identity group ran.
- *A shared product's producer reads nothing of the frame that happens to host it* (3), so it computes the same bytes wherever it runs. `B8`'s determinism for GPU-sized work (4) and the declared reads of a kernel (6) serve the same end; a part of a write is declared as one (5) so that a read of an incomplete slot is refused.

**Fused forms.** A fused form names the kinds and identity groups it replaces, the device classes, and an executable that computes the last product. It matches either a chain (a same-frame list port of one element at one effective step included) or an explicitly registered ordered reduction over one entire list of a stated arity; the [streamed composition amendment](../specs/2026-12-13-c12-streamed-composition-design.md) has the storage and comparison contracts of the second. The daemon composes no kernel at run time, since it links no compiler (4.11): a fused form is compiled when the engine is built, or, for a package, when the package is built. **A pointwise package kernel's specialised form is a fused form**, and the separate form is its unfused oracle. The lowering uses a fused form only when all of these hold, which are fusion's four conditions made checkable:

- every product the form elides has one read in the graph, is no root, is reached through no port with an offset, and is stored frame-local or is kept in this instance (the resolver's answer is "produce and keep"). The first three are facts of the shape, the last is the instance's (`L3`). In a reduction this holds of every producer, and one ineligible step prevents the whole match;
- every elided product's form has a rounding function, and the fused kernel applies it;
- the tuning field `unfused` is off (with it on every chain lowers unfused, and that is the standing oracle);
- every shader module of the form and of the implementations it replaces carries the layer's `noContract` mark. The mark is a condition for trying a fused form and no proof of equal bits: the unfused oracle is the proof. A module from any other builder has no mark. *An unmarked module is admitted where the form and the member a link names both run it* (`c12/n4-raster-output`, not on `main`): the same code, compared by content, from the same entry points. Vulkan promises equal results across two pipelines only for outputs decorated `Invariant`, so such a form keeps a byte test against the chain, on every device class it runs on, in a gate job. Where a link names a member, only that member is held to the mark;
- every input port a link needs absent (`ChainLink::absent`) has no product on any element.

**A fused form reads every present input of its links from outside the chain.** Where one matches and its fragment names no use of such an input's main product, the lowering refuses it by name, whether or not an instance would take the match: it would draw the frame without that input and report nothing. A form with no use for an input lists its port as absent.

Where several matches compete, the longest wins, then the lexically first id, then the chain whose first node comes first; the instance takes them in that order as the resolver's answers allow. So the choice is a function of the shape and of the answers, and of nothing else.

**The registry a frame uses is an immutable snapshot (binding).** Resolving a preset, building a graph, lowering, the plan memo, warming, instantiating, recording and judging all read one snapshot, and an instance and its retries keep theirs. The reason: lowering reads the registry on many frame workers at once, and a registration that changed it under them would be a race, while one serialised against them would stall the frame's path behind a package's open. When a package opens, `N6` builds a new snapshot from the current one with the package's kinds and fused forms, only those whose blob was built against the running engine build, and warms it against the pipeline set already made; frames already made keep theirs. A package module gets its `noContract` mark from the same pinned tool path in `N6`'s builder step; until that exists the registry refuses every package's fused form, and each package kernel lowers in its separate form.

**Private derived stores.** An implementation may keep derived data of its own between frames (kept 2D coverage) when it is used only through members of one identity group. Such data is a shared-derived product or resident memory to the layer and is not a product of the logical graph; the compare arm is what makes it legal (4.12's plan rule).

### Recording, judging and warming (the layer's threading model)

These bind every implementation and this child's test runners. `exec.h` and `instance.h` state the calls; the reasons are here.

- **An instance is immutable once it is handed to recording,** because its lists are recorded by several threads at once. A record callback writes slot and stream memory and nothing else: no shared counter, no cache filled on first use, no capacity table. What recording learns leaves through a `Readback` slot and the judge.
- **A record callback creates and frees nothing.** Pipelines, resident ranges, table entries and products are made before the frame's path, by an Owner. Recording refuses by name an implementation that was not warmed.
- **A warmed set is an immutable value (binding; `N4` and `N6` build on it).** An instance holds the set it was instantiated against. **Whoever holds an instance keeps it until every recording made from it is done and no list of it is being recorded:** done means `wait` on the recording's last serial has returned or its `onDone` has run; letting go of the `Recording` handle ends nothing, because the layer holds a pipeline by a plain pointer and keeps nothing alive. A further set can be made on any Owner thread while frames against the old one are in flight, shares the pipelines already made, and takes no lock a record callback or `judge` takes: a package's shaders load while frames are in flight and must neither stall nor disturb them.
- **`judge` runs on the delivering thread, inside `onSegment`,** where every later segment of every frame waits behind it: no lock of its own, no throw, no wait, no allocation, and `recording.readback` its one call out. So its storage is fixed, and **what that storage cannot hold is refused by name when the plan is lowered or a unit is built, never dropped in `judge`**: a dropped demand would size the retry at the capacity that overflowed, and it would overflow again without end. Where a real graph meets such a limit the storage is raised in preference to refusing.
- **Taking stream memory is Admitting, writing it is Recording.** CPU work that asks the frame for a stream region may wait for room, so it runs before the lists are recorded, never inside a callback. Growing a frame before a retry is Admitting too, and `retry` is called from the loop's own thread after the hook returned.
- **A capture in a hook may hold the last handle of an instance, a product or a recording,** and is destroyed under no lock; an instance's destructor must not be relied on to run at any particular point.
- **A test runner waits only as an Owner,** and every fixture that can leave a case early drains before its device closes, through `pld_gpu_testkit`'s guard; otherwise the layer's fatal at close hides the test's own failure.

### Package kernels: the signature per extension point

Properties that bind `N6`, `C2`, `C4` and `C5`. The signatures as built are `shaders/graph/palladion/graph/package.slang`; `N6`'s published module takes them over.

1. **The author writes a type; the entry point is the engine's.** The author's type implements the extension point's Slang interface. The engine's wrapper is generic over it, stores the result with the output form's rounding, and is what a pipeline is made from. The author never names an output and never rounds to the form; a data texel's type conforms to `IFormTexel`, through which the wrapper rounds it. The rounding is a value fixed when the kernel is built, which `N6`'s builder passes, and the builder refuses an integer texel declared into a float form.
2. **`Params` is plain data and engine handle types, and at most 80 bytes.** A draw or dispatch has one pushed block of 128 bytes (`NX3`), of which the wrapper keeps 48: the region it covers (origin and extent, so that the lowering can split a product), the product's whole extent, a seed and the declared reach (32 plain bytes), then `Params`, then the output's handle and one input handle. The order is forced: the toolchain puts every handle of a struct after every plain field, so a `Params`' own handles come last within it, and `N6`'s builder refuses a `Params` that orders them otherwise. `Params` holds scalars, vectors, matrices and the engine's `Tex2D` and `Sampler` handle types, and no pointer. A larger set of values rides in a texture: a package resource, or values the engine writes per frame into a stream slot and copies to a texture slot (not built; `N6`'s section of the composite holds two candidates for an animated set, to be settled before `C3`'s SDK fixes the author's rule). The specialised form has no such cap, but an author writes one type for both, so the cap holds for it too. A repeated kernel's wrapper has a block of its own (4.11).
3. **Textures are declared by being fields of `Params`, and the scene binds each to one of two things:** a package resource, which enters the node's hash by its content hash and is reached through a pin; or another node's output, which is then an input port, enters by that node's hash and is a declared use in the pass graph. No handle reaches a kernel but through a pin or a declared use. Those bindings, the parameter values and the source's hash are everything the node's hash covers, which is why the builder's scan (4.11) must refuse a kernel that reaches anything else.
4. **Identity and reach are `ExprIR` expressions over `Params`' scalar fields,** carried with the kernel's resource and evaluated by the daemon, which runs no Slang on the CPU. A kernel with no identity expression is always present.
5. **A pointwise point has two forms with equal bits** (4.11): separate, a `Compute` pass flagged `kPassNoAddress` that writes a texture; and specialised, a fused form. The specialised form is not a member of an identity group: nothing chooses between the two at run time but the match.
6. **A stochastic kernel takes the wrapper's seed** and has no other source of variation. It is the first four bytes of the node's hash, little-endian, the same in both forms and independent of the preset. A repeated kernel varies by its pass index.

| Point | Stage | Interface | The author's function receives | Returns | Forms |
|---|---|---|---|---|---|
| data texel | 1 | `IDataTexel` | `Params`; `uint2 xy`; the product's `uint2 extent`; `uint seed` | one `Texel` of the product's declared type, unrounded | separate |
| frame effect | 6 | `IFrameEffect` | `Params`; the pixel centre `float2 pos`; the display-linear `float4 colour`; `uint seed` | `float4` | separate and specialised |
| frame filter | 6 | `IFrameFilter` | `Params`; `float2 pos`; a `FrameIn` that loads the frame within the declared reach; `uint seed` | `float4` | separate |

- **Instance data is a data texel product read as a table**: `count` records of `k` texels each, with `count` a function of the parameters and never decided on the GPU. An engine consumer that needs bytes copies the texture to a byte slot.
- Stage 7 takes engine kinds only.
- **Named, and fixed by their owners under properties 1 to 6:** the 2D paint and the layer filter (`C2`, stage 5), the pointwise look hook inside the composite (`C4`), the material (`C5`, stage 2, with `B14`'s surface-point record as what its function receives).

### The verdict handed to `N4`

The layer cannot see an overflow, and the hook that judges a segment is the frame loop's. So an instance carries, per judged segment, what `N4` needs to judge it without knowing any node (`judge`, `Verdict`, `cutoff` and `retry` in `instance.h`).

- **`reject` is set exactly when the recording publishes a product whose last write lies in the judged segment or in a later one.** A producer's unit publishes in its last segment, so any overflow in it is rejected, and the layer then fails the product whichever segment was judged. For an overflow in a recording that publishes nothing the bit is clear: `N4` does not give the surface, and retries.
- **The cutoff** is a unit's first segment that failed, was rejected, was invalidated, was not submitted, or was judged to have overflowed, rejected or not, because an overflow that nobody rejected still leaves its segment's results, and every later segment's, wrong.
- **What a retry carries:** whole kept products written before the cutoff, at their original sizes and splits, except those written by a work with a judgment at or beyond the cutoff and by whatever depends on it. A product whose read was invalidated is asked of the resolver again. A retry lays out every product its unit carries before it works out its ids, so the ids it carries are read and not made again.
- **A judge's index outside its fragment's capacities is terminal** (`Verdict::stray`), a `Defect` by name, since no retry can size it. So is a report that a promise was broken (`C`).

### What each child gets, and what `N3` needs from each

| Child | Builds on | `N3` needs from it |
|---|---|---|
| `N4` | The registry; an instance's pass graphs, reservation, CPU work, record callbacks and verdicts. It **implements three interfaces `N3` defines** (`instance.h`): the *resolver*, with single flight, the store's budget and eviction; the *chooser*; and the lifetime of the *capacity table*. It supplies the description of each frame a graph holds nodes of (`frame_at`), and admits a producer's unit before any frame that reads its product. A request says whether a port with an offset reaches the product (`offset_read`), which another frame of the job then wants by construction. | What the loop finds an instance does not give. |
| `N5` | The 2D function as a new identity group of `engine.overlay2d` beside today's, with the members and the order its design states; the fused forms for overlay, composite and output; the `ids` port; the private derived store rule for kept coverage. | The cost of the entity rule on its fused output, stated before `C2` builds on it. |
| `N6` | The three signatures, the 80-byte cap, textures as outputs, identity and reach as `ExprIR`, texture fields bound to resources or ports, the specialised form as a fused form it registers when a package opens, and the `noContract` mark its builder gives a package module through the pinned tool. It owns `cpp/graph/kernel/` and the published Slang module. | Its plan author compiles the signatures' final spelling on both targets; a spelling that must change comes back here before `N6` lands code. |
| `C2`, `C4`, `C5` | Kinds at stage 5, the look hook and stage 2, registered under this section; the type checks; reach and the entity rule. | Each fixes its own signature under properties 1 to 6. |

**What `N3` adds when `N6` is dispatched, not before** (4.11 has the author-facing rules of a repeated kernel):

- a **derived shape value**, set when the graph is built, for a repeated kernel's `k`: part of the shape and so of the plan's memo key, absent from the node's hash, since its expression is there through the kernel resource's content hash. `L1`'s list of what the shape is then gains "and a node's derived shape values";
- one shared function for a node's raster, used where `k` is evaluated and by the instance.

A plan fragment writes the `k` passes out, in own scratch slots (one per distinct extent, two where extents are equal) and one byte slot for the count, so there is one plan per distinct `k` and no fourth repetition axis. A skipped pass leaves its output unwritten, so the product comes from a last pass that always runs, and the lowering checks the declared passes, not which ran. For Phase 2's baked recurrence (4.12), an instance refuses by name any resolver answer but "read" for a chained node, and `T10` refuses today a field bound to the node's own previous step.

## NX8 — the resolved preset and the registry

`registry.h` and `preset.h` state the registry, resolution and admission. What binds:

- **Two registries until `N7`.** The registry is new code beside `cpp/rhi/include/palladion/rhi/preset.h`, which this child does not edit and which serves the present path until `N7` removes it with its directory. The built-in presets keep their four names and settings; a test links the present registry and fails when a setting differs (`D12`), so a new built-in or a changed setting lands in both in one pull request until then.
- **A preset's line is per node kind and device class**: an ordered list of identity-group ids. Resolution takes the first group with a member registered for the class, then checks the members' needs against the facts; the group resolves when at least one member's needs hold. It never looks at a later entry of the line after an unmet need, and every failure is by name.
- **The preset key is `canonical_hash(ClassPreset)`**, so the device class enters the render key through it, and the key covers every class-dependent choice of the lowering, one whose author forgot to register an implementation included. `implementations` holds only choices that can change a bit, one identity group per kind: a fused form is not in it, and neither is which member of a group runs. A `ClassPreset` from outside enters only through `admit_class_preset`.
- **A field is tuning, and outside the key, only if the registry holds a sweep for it** (the values and the graphs to run them on) and `graph-check` shows equal bytes over each. Resolution refuses a name it does not know. A later child adds a named value and its sweep, with no schema change.

The fields this child registers (`register_graph_tuning` has defaults and sweeps):

| Field | Meaning |
|---|---|
| `unfused` | every chain and reduction lowers unfused (the oracle) |
| `stream_steps` | prefer ready unjudged step accumulations within the same precedence class, ahead of the encoder preference; timed attribution still uses program order |
| `no_reuse` | every product is produced, none read from the store |
| `timed` | timestamp passes around each node's passes |
| `lists_per_frame` | how many recording lists a frame's graph is cut into |
| `slot_bytes_limit`, `dispatch_limit` | where a product, a pool or a dispatch is split; from the device's limits |
| `target_memory` | a frame target in device memory with a copy out, or in readback memory |
| `capacities` | whether learned capacities are used |
| `band_bytes` | the bytes one row band of a run touches across the run's products (`L8`); 0 takes no run, the oracle. The defaults, 4 MiB on `apple_tile` and 16 MiB on `vulkan_core`, are provisional |
| `dispatch_ns` | the bound on one dispatch's estimated GPU time; `L5` has the rule |

Frames per submission, the upload threshold and the executor policy are `N4`'s to register by the same rule.

## The lowering

What is bound here is what other children and the layer rely on; `plan.h` and `instance.h` state each rule in full under the same ids.

**`L1` — The plan is a function of three things:** the graph's shape, the resolved preset (tuning included) and the device class. The shape is the nodes' kinds and shape parameters, the wiring, the types, the roots and which ids ports are demanded, and each node's frame as an offset from the host frame. The absolute frame is no part of it, so frames whose windows lie inside the scene and move alike share one plan. The lowering is not handed parameter values, the resolver, the capacity table, or any other frame's values, instance or store, so it cannot read them. The plan is a value: it compares, hashes and prints, and is memoised by the shape's hash, the preset key, the tuning's hash and the registry snapshot's content hash. For a kind whose resolved group has several members the plan holds each member's fragment, and for every match of a fused form both lowerings; so neither the chooser's pick nor the resolver's answers are an input of the plan.

**`L2` — An instance is a function of the plan and of what the plan must not see:** each frame's own data, the resolver's answer per shared product, the capacity table, the chooser's pick, and the device with its warmed pipelines, for what a slot costs as that backend places it (`Device::need`; the device-free `needOf` is a lower bound, for inspection).
- The resolver's answer is one of three: read it; produce it here and publish it; produce it here and keep it, unpublished. A hit, a miss that publishes and a miss that keeps are one plan and three instances. Whether to publish is the scheduler's choice (4.12's plan rule), since the plan cannot know whether a later frame will want the product.
- It is asked only for a product a unit would bind, in the plan's order, and never below a product answered "read": **what lies under a hit is not in the instance** (no question, work, slot, reservation or unit).
- **An instance's units are its own, and it never relies on another frame's instance to publish.** The resolver answers "read" only for a product that is complete, in flight, or in a producer's unit already admitted; otherwise the instance produces it itself, a neighbour's included.
- The extent is the preset's output size, the same for every frame of a preset.

**`L3` — Materialisation is fixed by the plan and the resolver's answers.** A product of a `shared` kind is materialised whenever the answer is to read it or to produce and publish it. Where the answer is to keep it, it is elided if a fused form covers it under the conditions above, and is otherwise a frame-local slot of the host's recording, in the same form, never a hit for another frame. A hit then cuts a chain that a kept miss fuses, and the two give the same bytes because the fused chain equals the unfused one on each device. Root `I3` rests on that equality here, so **every fused form across a product of a `shared` kind is in `graph-check`'s reuse arm on every device class that has it (binding).** That arm is #717 (`M3` part 2). A demand for ids changes no byte of `main`, and it changes how `main` is lowered in one case only: a fused form may say that it is without ids (`FusedForm::without_ids`), and a frame that asks for ids of one of its links then takes the chain (`C12`'s writer, 2026-12-23). The rule was there so that a review judges the picture that is delivered, and the equal bytes of form and chain keep that; ids are asked for by picking and review alone, so a second drawing of the view beside the form buys nothing.

**`L4` — Units and their order.**
- **Each product that this instance produces and publishes has a recording of its own**, on a frame of its own, with its scratch and every ancestor whose product is neither published nor resident, since a frame-local slot of the host frame cannot be bound into another frame's recording. An ancestor the host needs as well is produced in both, with the same bytes; a kind for which that costs too much declares itself `shared`. So a failed or rejected segment, which invalidates every later segment of its recording, never takes another product or the host frame's kept slots with it, and a product two frames read from each other never needs one frame's graph to go whole before the other's. "Publishing inside the frame's unit" relaxes this.
- **A frame's own work is one recording, or several in sequence where a stopping rule reads the samples** (`B12`); the second form is not built (`M4`). A frame's reservation then covers its later graphs where their count is known; a retry's never is (`L7`).
- **A producer's unit is admitted before any frame that reads its product** (`N4`'s rule to keep), so no admitted frame waits for memory behind a producer that cannot get any.
- Within a recording, a segment that can be judged to have overflowed comes after the segments whose kept slots a retry wants.
- The order of passes is a deterministic topological order. On `apple_tile` passes of one encoder kind are kept adjacent, since a change of encoder costs there, and no list starts inside a run of render passes on the same attachments. The preference never interleaves two judged nodes, so each judged segment's readbacks lie in that segment (`L5`).
- **Scratch reuse.** Private, independently initialised GPU scratch with compatible, disjoint lifetimes shares one physical slot, after ordering and before derivation and reservation; `InstanceContext::reuse_scratch = false` is the control. A `ReadWrite` byte slot is excluded, because a bump header's identity lasts the whole recording, unless its fragment declares it `lifetime_local`. Transient attachments are excluded. On the L4 it is a speed gain (two cycled products 1.6 times faster than new ones at 1080p in binary16); on Metal only a footprint gain.
- **Recycled views.** Products declared `recyclable` that one work reads a step at a time share storage from step to step (`Recycling`). Every declared product that is not recycled is named with why. A recycled slot is never kept, so a retry draws the group again.
- **A Readback root's last write lies in its unit's last segment.** No segment ends after it, as none ends after a producer unit's product's last write, and an instance where one would have to (on `apple_tile`, a segment's end moved past a run of render passes) is refused by name. So a Readback root is never kept or carried, and its owner holds its bytes in that segment's hook (`gpu::Recording::holdReadback`, which answers Never on a kept slot); every other root is kept.
  - *Why holds need no reconcile and no query:* an output root reads only the picture, so a retry that changes the picture writes the root again; a held chunk is out of reuse, so that retry writes fresh storage and never the bytes of a hold already taken; and bytes do not depend on the arrangement.
  - *What lost:* the layer holding kept roots, a new backstop at record for less gain; and a copy in the hook, about 8 MB per 1080p frame on the single delivering thread, against the loop's constant-work rule (its `S2`).
- **What is needed of a view.** A work that reads a list of recycled products may state, per element, the rectangle it reads (`Executable::input_region`); the lowering hands that rectangle to the element's producer when it records (`RecordContext::needed`), so a shutter's middle view can skip the work nothing will read.
  - *The reader states it, not the producer.* The same reader may fall back to reading a view whole, and what it reads depends on inputs the view knows nothing of (a changed overlay's tiles). It is not a parameter of the producer's node either: that would change the frame key, and would need the scene's bounds before the cache is asked.
  - *Granted* only for a product still recycled after every check that can decline its group, whose producer writes no ids. Being recycled is the whole condition on the product: it already excludes one that is published, read from the store, carried, a root, read at an offset, by a second reader or by a shadow production, fused, or in a run of several stages. No second list of those conditions is kept.
  - *Decided once*, when a unit's recycling and reuse are settled, and held in the instance; a retry's instance decides again. A granted slot is never kept or carried, since outside the rectangle its texels are not the product's: the lowering refuses one by name (`Defect`), and refuses a rectangle that is not inside the producer's raster.
  - *Visible at record only.* Sizes, output layouts, CPU work, estimates, cuts and dispatch bounds stay those of the whole view: recycling is settled after sizing and a group's views are laid out alike, so a size that followed the grant would decline its own group.
  - *Outside the rectangle* a producer may leave the product unwritten, so what is there is undefined and the reader uses none of it, not even as an index or an address. The declared access stays a whole Write, and no pass or dispatch is dropped. `InstanceContext::lifetime_fill` (graph-check) makes a reader that breaks this visible: it fills every lifetime of a granted product's slots, textures included, with a value that is wrong to look at, and an integer texture with 0, since an integer may be an index (`edge`).
  - *Said, never silent.* For each input of a reader that states what it reads, `Unit::needed` and the instance's print give the rectangle granted, or why the whole is needed. A plan never mentions any of it, and an instance in which no reader states anything prints as before.
  - *Left out:* a list of rectangles for one input, grants for stored or kept products, grants across frames, and sizing from the grant.
  - *`N4`'s part:* the composite's callback, `engine.view3d`'s skip outside the rectangle, the pixel tests and the timing, which reads `Unit::needed` to tell a view never granted from one granted and no faster.
- Cuts into lists follow `lists_per_frame`. Cuts into segments follow the judged points; the time budget that would cut a long frame into segments is Phase 2's.

**`L5` — Checks the lowering makes on every instance** before it hands a graph over, each refused by name (`instance.h` has the list): complete writes before reads, render targets begun with a `Write`, a judged segment's own readbacks, stream keys that are the plan's, reservations, and the layer's `validate`; and before a unit is recorded, that every product it reads from the store is complete or being produced. Two reach past this child:
- A judged segment's `Readback` slot is written by that segment only, so a lowering never meets the layer's refusal of a carried `Readback` slot rewritten before its earlier hook has returned (`NX4`).
- **The bound on one dispatch** (4.6). A pass above `dispatch_ns` at its finest cut lowers as one over-bound chunk per finest unit on every class, counted in `Instance::over_bound_chunks` and named in the instance's reports. A compute dispatch above its class's hard ceiling (`hard_dispatch_ns`) is refused as `DispatchBound`; a render pass is reported and never refused on that ground. `dispatch_ns` is a latency budget and the hard ceiling the safety limit. On `apple_tile` the bound is 8 ms by default and at most 25 ms, and 0 is refused, since it would mean no bound; the hard ceiling is 25 ms, a quarter of the shortest dispatch Metal's watchdog was seen to end (about 0.1 s). All three are provisional. On `vulkan_core` there is no hard ceiling, and the bound defaults to 0, none; a preset may set it, so a test preset can turn it on now. A default that refuses a frame the engine renders today is not acceptable, and neither is an estimate chosen to slip under the bound.

**`L6` — Capacities.** In order of preference: a retry's demand; a count the CPU makes from the frame; what earlier frames needed, kept per kind, implementation, role and preset key; the implementation's first size. The table changes speed only, and the `capacities` sweep shows it: empty, warm, forced too small, forced too large, equal bytes. A prediction never enters `Instance::demands`.

**`L7` — Retry.** An instance that overflowed is instantiated again with the demand as the new capacity, or more parts where a split size is reached. A product published again after a failure is a new product at the retry's split; the store never resizes one in place. Before a retry's graph is recorded its frame grows, because the layer binds the retry's slots while the frame still holds every slot the previous recording kept, carried or not. (The loop may instead release a frame whose retry would carry nothing and admit it fresh.) So a frame that retries holds up to about twice its reservation while the retry is recorded; releasing the kept slots it does not carry before it binds would be the layer's change, and is not asked while overflow is rare. A retry that cannot be sized or given memory fails the frame by name. The loop retires a failed instance's open claims before a fresh one asks (`InstanceContext::demands`), or single flight makes it wait on its predecessor.

**`L8` — Runs of regional nodes.** The contract: *An implementation may declare itself regional: its passes compute any rectangle of its main output, at frame coordinates, reading each input only within that rectangle grown by the node's reach, with no judged point, render pass or repetition axis of its own, and no CPU work but the instance's, which runs once before any pass and writes only stream data its passes read. The lowering may run a chain of consecutive regional nodes rectangle by rectangle, in any order in which everything a rectangle reads is complete when it runs. Whatever the schedule, it writes the same bytes as the whole-extent lowering on every executor, and `graph-check` keeps the whole-extent lowering as its standing oracle.* The line binds no schedule, so a later one (tiles in both directions, rings) is no contract change. Package frame effects and filters are regional by their wrapper. Inside this child:
- **What a run is, and how it is cut, is `plan.h`'s and `instance.h`'s.** The plan holds the run's structure beside the whole-extent lowering; the band height, the lags and the rectangles are the instance's, since a reach is a function of parameter values. A node qualifies only if every member of its resolved group declares itself regional.
- **Each pixel of each persistent product is computed once.** The default schedule is lagged row bands: stage `k` runs behind the band by the summed vertical reaches after the first stage. Recomputing the halo per band is kept, if at all, as a timed arm only.
- **One writer per product component.** A kind whose own passes need a halo between them (a separable blur as one node) cannot be regional; the way to band it is two nodes in a chain. If a multi-pass kind must later stay one node, the route is a reach declared per pass, added with its first user.
- **Only the vertical reach moves a row band.** A kind declares one reach for both directions, so a separable pair lags by the reach twice where once would do. Overstating costs a longer lag and no recomputation. A reach per direction is added only if a measured chain shows the lag matters.
- **A regional fragment may declare a row quantum** (`Fragment::row_quantum`), honoured by band height, the time rule and every lagged stage's band start; a node whose height is not a multiple is refused at sizing. The output stage pads odd extents, so that refusal never fires in production.
- **Band height is chosen on total frame time**, record time on the CPU and the derived barriers included, not on GPU time alone.

## Residue settled

Each row is a decision `N3`'s section leaves open; none reopens what the composite binds.

| # | Decision | Reason, where it is not given above |
|---|---|---|
| `D1` | Only a node's logical half reaches a key or a published contract | the key must not move when a pass is rewritten; the engine build is in the epoch |
| `D2` | Types are checked with the frame's raster symbolic, before any preset is known | a graph that is wrong is wrong for every preset |
| `D3` | The frame key is the hash of the picture node; roots and ids are outside it | `B1` |
| `D4` | The 3D view is one node per frame, or one per step by a selector | `N1` hashes the 3D section once with its per-step vectors inside; a per-step hash would be a leaf, and leaves are `N1`'s |
| `D5` | Today's kinds have no identity condition | |
| `D6` | An `ids` product is frame-local and never read from the store | |
| `D7` | `keep` or `remap` for a node with reach; a package kernel is `keep` only | |
| `D8` | Fusion is a choice among kernels built beforehand, matched by a deterministic rule | |
| `D9` | Forms round in the kernel | the Vulkan specification leaves a half-float store's rounding to the device (root `I6`); a fused kernel can copy a function and cannot copy a device's store |
| `D10` | Each product an instance produces and publishes is a unit of its own, admitted before its readers | `L4`; to be relaxed by *Publishing inside the frame's unit* |
| `D11` | The resolved preset is a new table, `ClassPreset`, beside the frozen one | the canonical encoding writes every field of a table, an absent scalar as its default, so a field on `ResolvedPreset` would move every present-path preset key |
| `D12` | The built-in presets' settings are checked equal against the present registry by a test that links it | a drift would compare the new path with the old under different settings |
| `D13` | Tuning fields are named values with a registered sweep each | a schema change per field would rebuild every package |
| `D14` | The resolver, the chooser and the capacity table are interfaces `N3` defines and `N4` implements | single flight and budgets are scheduling; the plan must not be able to reach them (`L1`) |
| `D15` | A package kernel's `Params` is at most 80 bytes, handles included, and textures are its fields | one rule the builder checks with `sizeof` |
| `D16` | A package kernel's identity and reach are `ExprIR` over its parameters | |
| `D17` | The product disk cache is not built; a product's key is defined so that it can be | the design defers it (its section 19) |
| `D18` | Stages 2, 3 and 5 get no kind from `N3` | their owners fix them (`C5`, Phase 2, `C2`) |
| `D19` | Test kinds and their kernels live under `cpp/graph/tests/`, `cpp/graph/check/` and `shaders/graph/`, in no production library | they are this child's proof and must not ship as engine passes |
| `D20` | An identity group's members share forms and stored layout; the plan holds every member's fragment; a product's key carries its stored layout | |
| `D21` | A kernel's texture field is a package resource or an input port, and a handle is never hashed | a table index lives only as long as its entry, so a hashed handle would re-key a frame on a reload and could give two frames one key |
| `D22` | An overflow is rejected whenever its recording publishes a product at or after it; the cutoff counts one that was not rejected too | the layer's outcomes alone name no cutoff for a frame-private overflow |
| `D23` | The resolver answers one of three: read, produce and publish, produce and keep | publishing costs shared memory and a unit of its own |
| `D24` | Another frame's product is read through that frame's node, held in the reading frame's graph with its ancestors | having the scheduler admit the neighbour's producer would put a second dependency mechanism in `N4` |
| `D25` | A demand for ids never changes how `main` is lowered | |

## What this child needs from others

Requests go through the composite's writer. Requests 1 to 7 are granted and entries 1 to 22 to the composite's writer applied, but for what is listed as open here; their numbers are not reused, and a new entry takes 24.

Standing answers that later work leans on:

- **Request 5 (`N2`):** a test uses the trace backend `pld_gpu_trace`, the `noContract` mark, the harness `pld_gpu_testkit` and `testing::surfaces`. The trace backend runs no kernel, so it cannot see a wrong load action or a read of unwritten bytes; the poison mode on a GPU can.
- **Request 7 (gate jobs):** a hunk of `ci/jobs.d/n3.toml` gets its owner's reading and an independent review at `medium`, as every file that gates landings does. A job's mode is an argument of its `run` line, never an inherited variable. In check mode the script clears every validation, executor and selection override it does not set, and fails by name unless every executor of the host ran and passed every test the binary lists (a skip fails). Its output and kept log carry no absolute path and no environment assignment. The script takes no process lock of its own; a job that must hold a GPU outside the battery holds a lock on a file descriptor for the GPU program's lifetime. A job that joins `premerge` first runs once untimed on each host it names.
- **`N2` guarantees**, stated in its headers: pipelines are made from any thread beside live frames; which passes share an encoder is a function of the pass graph's header; a pushed block's exact size is checked at record; math mode safe and preserved invariance on every Metal module. **It does not guarantee** that a driver contracts unmarked arithmetic, that an explicit `fma` rounds once on Vulkan, the trace device's facts as numbers, or that Apple's offline compiler shows what a device runs.

Open:

- **`N2`: one lock for both runners** (request 7). A job of this child that holds a GPU outside the battery should lock on a primitive `N2`'s battery script shares with it. Until that exists the two do not exclude each other, and a `graph-cost` run is kept apart from a battery by `C12`'s writer's word per run.
- **`N2`: validation shown to be on** (entry 23; in `N2`'s plan). A testkit call that provokes one known-invalid use and counts the error, for any client's check to make once per device; until then "under validation" rests on the script's cleared environment and the device's reported state.
- **`N2`: whether the trace device checks that an unguarded bump header is written whole** (entry 23). No answer is recorded.
- **`N2`: `Recording::readback`'s lock** (entry 23). `judge` takes the device's lock once per readback on the delivering thread. A readback handed to the hook or read without the lock is worth asking for only if the pipelined-rate row's lock waits show it.
- **The loop: its `N3-5`.** An answer's generation token and a unit's list of store reads, built if the loop measures that starting a reader before its producer's whole instance is trusted would save something.

## Plan of Work

Test kinds and their kernels are this child's own. Each milestone and row is reviewed by `doperpowers:review-code`: a milestone, and the branch as a whole, at `high` over its range (the composite's section 17); a row that lands on its own at the level it states, else `medium`.

### M3 — Fusion, reuse and insertion on the GPUs

Part 1 is on `main` (`cpp/graph/check/arms.h` lists its arms). **Part 2 is built (#717) and not on `main`**, and `L3`'s binding rule waits on it. Its scope is the two arms below, over the test class `arms.h` already declares, and no other arm:

- **Reuse equals rendering again.** A product of a `shared` kind gives its reader the same bytes when it is read in each of the layer's three states (produced in this frame's submission; produced by an earlier submission still in flight; complete), when it is kept unpublished in the reader's own frame, with `no_reuse`, and after the store was emptied by force. A kept product is never a hit: a second frame with the same node produces it again. One product stored at two splits gives its reader the same bytes at either. **For every fused form across a product of a `shared` kind, on every device class that has it, the arm compares a reader's bytes with the product read, published, kept and fused, and kept and unfused** (this child's test kinds here; `N5`'s fused 2D output and `N4`'s forms as instances in their own jobs). Each arm records what it produced against what it read: the cold arm shows no read, each reuse arm at least one.
- **Other frames.** A run of frames with a temporal test kind, rendered in order, shuffled, and as two shards split at every boundary, each shard producing the neighbours it needs: equal bytes, and equal keys.
- Both run in the job's oracle pass and its poison pass.

**For any chain added to the fusion arm, three things are kept apart (binding):** (a) the acceptance property, fused equal to unfused bit for bit per executor, on fixed seeds, over arithmetic contraction would change; (b) the control, which must differ from the unfused chain on every executor by construction and not by a driver's choice, with no exemption by an executor's name: one operand moved by one unit in the last place through its bits, on inputs chosen on the CPU to straddle the elided product's rounding, the CPU proving that the difference reaches the stored words; (c) the pin's evidence, the reading of the compiled modules at build time and a printed record per device of what its driver does, which fails nothing. A device where a pinned `a*b+c` is not the twice-rounded word beside a passing (a) goes to `C12`'s writer as a hole in the chains. No kernel of this child calls `fma`; one of `N4`'s or `N6`'s that needs it fused on a device that splits it raises what bit identity the graph owes across devices, which is that writer's.

### M4 — GPU-sized work, the output stage, the gate job, the rows, the report

- **A pool that overflows.** A compute test kind that bump-allocates into a pool by bands, with a consumer sorted by a total key, as a shared product's producer and as frame-private work. The capacity sweep (empty, warm, forced too small, forced too large) gives equal bytes. Frame-private, too small: a retry without rejection, the surface not given, and the retry carries the kept slots and writes the same target. In the shared producer, too small: the segment is rejected, its readers are invalidated, the product is produced again at the demand, and a slot kept by an earlier segment of the host frame is carried. Every arm equals the run that fitted the first time. The recycle arm already retries a private overflow; it does not cover the shared producer.
- **Stage 7.** A test output kind writes the picture into a `Readback` root on every executor, and into a free surface from `testing::surfaces` with a `HandOff`; a frame judged to have overflowed is not given and is written into the same surface again.
- **A frame over several graphs (`B12`)**, the form `L4` states and nothing builds yet. A test kind that accumulates over `k` graphs with kept and carried slots, stopped by a rule over a readback value, equals the same work in one graph, for several `k`.
- **The gate job.** `graph-check` is proposed for `premerge`; `graph-fuzz` (random graphs beyond the fixed seeds) exists on demand.
- **The rows.** `tools/gate run graph-rows --host l4`, timed, on the L4's CPU, in no group: the cost of planning a frame, cold and from the memo, with the layer's `validate` and derivation beside it, for today's 2D-only frame, today's 3D frame at 8 shutter steps and a test graph of 200 nodes. Reported, never a bar (`P1-D8`).
- **The report**: what was built against each acceptance item, the rows, every cost a rule of this plan was seen to cause with its figure and the proposal sent for it, what `N4`, `N5` and `N6` should read first, and what remains.
- **Scope boundary.** The real sinks, the real passes and the production resolver are `N4`'s.
- **Needs.** `N2`'s `M5`; a timed window on each host, asked of the composite's writer.

### M5 — The run term and the derived calibration artifact (v4)

One row, because the run term and the v4 artifact change the fit's columns together. Read at medium.

- **Why.** The Apple filter row's points show an intercept paid once per run and not per dispatch (0.4 to 3.2 µs on the smallest shapes; the estimate over the target is 1.10 at K = 1 and 1.3 to 1.7 at K ≥ 2). Folded into the per-dispatch `fixed` term, it over-charges a K-chunk run by about (K − 1) times itself; the 2D lane's mid shapes are over-charged by 1.4 to 2.3 times. If its real cause is an event that production plans repeat (a pipeline bind, an encoder, re-entry after another kernel), charging it per run by bookkeeping would under-charge interleaved plans, which is the unsafe direction.
- **The run term (binding).** `Cost` gains one term charged once per run, beside `fixed`: a `Cost::Fs`, 0 by default, so that every registered row and plan hash is unchanged until refitted. A Calibrated row with a run term carries its swept range. The over-charge check gains tight points at K > 1. The chain check adds run terms the way the run-cause measurement says they add.
- **What a run is: measured, not assumed.** `graph-run-cause` is a separate timed and guarded job in the keep-awake form. It first meets validation on each executor, then runs on Apple; on an NVIDIA L4 it is a within-host comparison only. It uses the filter's growing shapes at K ∈ {2, 4, 8}, with P as their pass and X as one small dispatch of another pass (its solo time measured as its own point):

  | Arm | Recorded | Isolates |
  |---|---|---|
  | A1 | P×K contiguous in one encoder | the baseline |
  | A2 | P×K/2, then the same pipeline re-bound, then P×K/2 | the bind |
  | A3 | P×K/2, then X behind production's barrier, then P×K/2, in one encoder | re-entry after another kernel |
  | A3b | A3 without X | the barrier |
  | A4 | P×K/2, then the encoder ended and begun again, then P×K/2 | the encoder |
  | A5 | A4 with X in the middle encoder | whether the costs add |

  The differences from A1 are judged against the sitting's preflight band. A run is then the smallest event whose count explains a split's added cost. Where the arms cannot separate two causes, the term is charged at the larger count, so any error over-charges. Each arm is one bracketed site, so commits per measured submission stay under 12.
- **The v4 artifact (binding).**
  - *Sealed: samples and measurement validity only:* the guard's records, the preflight form and its samples (so the band is derivable offline), the commit counts and the validated pass.
  - *Derived by the refit, as a pure function of (artifact, rule version, cost-shape version, lowering):* the between-pass judgement, the fit, the row, the ranges, the over-charge, the plan charge and the chain judgement. That the result depends on code is intended. The timed job still prints the derivation live, so a bad sitting is seen inside its window.
  - *Status* splits into the measurement's state and the derivation's result. The proof token and the writer's verdict record go.
  - *Adoption.* The adoption ctest recomputes the derivation, which records the rule version and the cost-shape version it was computed under. A rule change that flips a committed row fails adoption by name, with the reason, and never re-reads the row silently.
- **v3 artifacts stay usable.** They keep their recorded clause (a) verdict (the between-pass rule), and their fit is re-derived from their points under the run term without a new sitting. Each v3 interval holds exactly one run, so until the run-cause sitting a v3 refit charges the term once per run as bookkeeping defines it (a pass's chunks recorded back to back in one list), and the row is marked so.
- **B and pooling.** Under the run term, B, the bracket constant, reads the empty bracket only, because an empty bracket holds no run; a growing shape's intercept reads B plus that template's run cost. Each row's run term is fitted as its intercept above B, and the intercepts are still printed. A B shared across the rows of one sitting (`CalibrationSpec::bracket_ns`) is that sitting's empty-bracket reading, recorded as given with the rows it was pooled over; v4 recomputes it and refuses a mismatch by name. Unset, the fit is exactly today's.
- **The band in every lane (binding).** Today only `N3`'s sitting passes a preflight spread; every other caller of `judge_sitting` or `calibrate_cost` (the expression lane's refit, the overlay's pooled verdict) defaults it to 0. Under v4 the preflight's work samples are sealed as a typed field; `judge_preflight` derives the spread from them inside the derived-verdict check, so every lane inherits it with no lane code; a v4 judgement without the sealed spread is refused by name; the old path remains only for pre-v4 artifacts, labelled so. Tests: that refusal, and the overlay's and the expression's refits reproducing their sittings' band verdicts from the sealed samples.
- **Known gap closed by v4** (on #2): the offline `graph-calibrate-refit` re-judges clause (a) without the sitting's spread, and exits 0 while printing a refused fit.
- **The export waits whole for v4:** `c12/n3-export` (the public checks header, the caller contract, the registration-taking chain writer, proof tokens), because v4 removes the proof token, the writer's verdict and the status codes. The 2D rows' adoption waits for v4 too.
- **Order.** `graph-run-cause` gets its head and its Apple slot; then the v4 row, the refit with the run column, and the 2D lane's mid shapes measured again before anything more is proposed for them.

**Calibration and cut rules (binding).**

- *A count's prefix sums (to build; the composite's status calls it the per-range charge).* A count may carry `prefix`, a saturating monotone array, so that a chunk is charged the count's sum over its own units and not the worst unit times the chunk: today one heavy tile prices every tile. The partition is then greedy, left to right, in multiples of the finest unit. The array has extent + 1 entries, starts at zero, ends at the declared total and has no increment above the declared worst unit; any breach is a named `Defect`, because an inconsistent prefix underprices a long dispatch. Regional rows, fused forms and plan hashes are unchanged.
- *What comes to the composite's writer before a row is offered:* a term rounded up by more than 5%, and any chunk production emits outside the swept ranges.
- *The chain verdict* (production's run chains at 1440p and 2160p under the row's estimate) is taken only in a timed, guarded job at the head that carries the row. Until it is read the row is "fitted, chain verdict owed". The Apple filter row stands as `Calibrated`.
- *A sweep's own plan* is admitted on a price its design states for itself, never on the row it will fit.
- *A quiet sitting is owed* for the Apple filter row and the expression rows, out to the largest chunks production plans, with one reported pair (N small segments as N submissions against one) that shows whether about 40 µs a submission is real and unpriced.

### M6 — Cross-lane rows

Item 1, the Readback-root rule (`L4`), and item 4, the row quantum (`L8`), are built. Open:

- **The split rule (item 2).** To recover: an overlay-over-3D frame at 4K whose charge is 4.77 GB as a joint run and 1.95 GB split. The edge that joins its run is picture to the regional writer, and picture itself is not recyclable; the recyclable products are the views and overlays that enter the composite on list ports, which a run's links exclude. So a rule written over "an edge whose product is recyclable" tests the wrong edge: the veto in `recycle_groups` keys on the run of the group's reader, not only of its producer.
  - **The rule.** The run builder splits wherever a join would put an otherwise-eligible recycle group's reader, or its producer where that applies, into a multi-stage interleaved run, even when the product crossing the join is unmarked.
  - **One predicate.** Both the split and the veto come from the predicate `recycle_groups` vetoes on, as one function both use, so the two cannot drift.
  - **The default** is the split. Tuning `run_across_recycle` (default false) restores today's joint run, and the plan print names which side won at each join and why.
  - **The trade.** Recycling costs re-emitted overlay writes on a late retry (about +1.06 GB) against about 0.93 GB less scratch and 2.4× less frame charge. Neither default is locked in; both are revisited once retries are counted in production.
  - **The test** uses a regional sizing writer with nonzero `band_bytes`. An own-axis writer, like the loop's output kinds (its `S16`), never joins a run, so it would pass vacuously. Both classes, with the frame's charge as the check: about 1.95 GB on Vulkan and 1.82 GB on Apple by default, and the joint figure with the tuning on.
- **`graph::prepare` carries the waiting choice to its own stream calls** (conditional; the loop's request `R19`). *Not built:* the loop stays on `Wait`, and `N2`'s form 2 is dropped with it (the loop's plan author, 2026-12-22). It comes back only if a job's record on real hardware shows a frame told to end for the layer's stall (`HolderEnds`), or if a second owner of frames on one device is wanted. What it would be: form 2 gives `Device::record` and `Frame::stream` a per-call `OnRefusal { Wait, Yield }`, but `prepare` calls `Frame::stream` itself, so the loop's choice never reaches that call.
  - `prepare` takes an `OnRefusal`, as an argument or an options field, defaulting to `Wait`, and passes it to every `Frame::stream` call it makes. Every other caller keeps the default.
  - The test uses a trace-device refusal: under `Yield` the call answers without starting the frame's wait, and under `Wait` it waits as today.
  - Only the graph side is `N3`'s; the loop's call sites are its author's. It would be built once form 2's API names are fixed on a branch.

### `N5`'s requests of the graph

`N5`'s design (`docs/doperpowers/specs/2026-12-22-c12-n5-2d-function-design.md`) asks five things of the graph. Progress has their order.

- **`A`, a fused form that needs an input absent** (#676; the two rules under "Fused forms"). What a reader of those rules cannot see:
  - The refusal exists because a guard that each author must remember does not prevent a form that silently draws a frame without an input.
  - It holds per list element: a form that reads step 0 of a two-step list is refused, an element counts as read through any element with the same producer, and a use on the Step axis reads only as many elements as the last link has steps, since that is what its pass repeats over. An input's ids alone are no use of it. A port can be listed only where its declaration is optional.
  - The converse is not checked: a kind may leave a present input's ids out on purpose, so a form that writes ids is held to its unfused chain's by its comparison test.
  - `check_declared_costs` runs the same check on every registered form without a graph. A registered form it catches goes to `C12`'s writer.
- **`C`, an executable that says whether it fits a frame** (built, #688). One optional callback on `Executable`, so an implementation and a fused form both have it. It sees the node's values, the frame's data, the raster, the dispatch bound and the hard ceiling, and neither learned capacities nor demands, so its answer is the same in every attempt. It runs before the resolver is asked, on hits too, so it is cheap.
  - It is not only about dispatch limits. An executable may be made for some frames alone and say no to the rest by a figure and limit of its own: the 3D view's all-opaque member, which has no transparency lists, answers with the frame's translucent draws against a limit of 0. Another member of its group then has to take every frame. A yes still promises the dispatch limits as well, so on a device with a hard ceiling such a check asks both questions.
  - Members that do not fit are dropped before the chooser is asked, so before anything is sized. A fused form that does not fit is not taken. There is no separate veto, because it could disagree with the pick.
  - Each executable answers for itself. Where any member of a group a fused form replaces declares the check, the form must declare it too, and the registry refuses it by name otherwise, in either order of registration: a form without one would count as always fitting. One that always fits says so.
  - The check prices with the lowering's own arithmetic: one function gives, from a fragment and the counts promised for it, the worst single dispatch of each pass at its finest chunk, and `cut` uses the same code. Above the hard ceiling a pass does not fit; between the bound and the ceiling it is lowered and reported, as today.
  - Where no member fits, the frame is refused by name as `DispatchBound`, and only when the node has to be produced: a stored product, or a fused form that fits, still serves it. An executable that says it fits and is then refused as `DispatchBound` is a `Defect`, and graph-check looks for one.
  - A retry keeps its instance's picks and takes exactly the matches it took: stream regions are keyed by node and slot, and another member or form could want other bytes under the same key. A product elided by one of those matches is not asked again.
  - A check that answers no records its figure and its limit (`FitContext::within`), so that the refusal can give both. A bare no is a `Defect`.
  - **The limits, per device.** The hard ceiling becomes a function of the class and the device's facts, read from the instance's device. It is no tuning, since a preset must not be able to raise a safety limit; the cut holds the smaller of it and `dispatch_ns`. A measured device is named by its adapter, with the driver recorded; every other Vulkan device keeps none, and an executable that must stay bounded there brings a limit of its own. Both limits hold every kind on the device, and most Vulkan prices are provisional, so an L4 entry lands only after the existing L4 rows, the 4K 3D rows among them, run under it with no frame refused and their GPU time reported against no bound. A bound measured on the L4 is measured with clocks held, because the card drops to 210 MHz of 2,040 on separate small submissions, and it allows for a slower card.
    - *When a Vulkan device is given a ceiling:* `cpp/render/view3d/src/pool_bounds.h` still asks for it by class alone, so the view would miss it. That line goes to the 3D view's owner in the same row.
  - The implementation's answer is conservative, so the GPU never finds a frame inadmissible after it was admitted. Where a judge still sees more than was promised, it says so with `Judgement::exceeded(what, promised, reported)`, apart from any overflow; the judge is handed only readback words, so the kernel writes the promised figure beside the one it found, and the judge compares every pair itself. `what` is a string literal naming the figure, because one work may promise many; the first reported is kept. `Verdict::broken_fit` carries it to the loop, sets `retry` and `reject` as an overflow does, and `retry` refuses the frame as a `Defect` that names the executable, the figure and both values, so it reads as a wrong bound and not as a heavy frame. The value found is a lower bound, and the text says so. It wins over every demand of the frame, `kUnmeetableDemand` included, in whichever unit or segment either was reported, and none of that frame's demands is learned.
  - For the loop's publish-or-keep rule (`F`): `ProductRequest` says whether a match that fits, and that no answer so far rules out, would elide the product if it is kept; and one function gives the keys of every shared product some match of the plan could elide, which the instance's own question uses too.
  - Left out: giving frames to the CPU for throughput, which needs the chooser to see the node and a fused form to respect its pick.
- **`E`, exact stream sizes, needs nothing here.** An implementation may build its data in `sizes`, keep it in the frame's data behind a once-only lock, return exact lengths and copy it out in `cpu`. One frame context can serve attempts that run at once, and `sizes` can run more than once in an attempt, so such a result is built once per node under its own lock, holds nothing of an attempt or a position, calls nothing of the loop while it is built, and reports its bytes. It runs on the loop's pool, where an edit waits behind it, so its longest stretch is measured.
- **`B`, a reduction that ends in an output, is accepted for when `O.steps` nears.** One ordinary link after an exact reduction, with the step count taken from the reduction and not from the output node. First `N5` measures composite to output fused over stored `Y5`s, which needs nothing new and lets the steps share storage.
  - **What `A`'s check means for it.** An output has one step, so a composite-to-output form over several steps whose pass is on the Step axis repeats once: it is refused by name, where it would have drawn step 0 alone. Until `B`, such a form names each step's element itself.
- **`D`, a store for kept coverage,** is "Kept entries" below, one mechanism for it and for blurred pictures. The CPU executor's records can be kept in host memory without it.

### Publishing inside the frame's unit

Agreed with the frame loop's plan author and `C12`'s writer; no code yet. The loop's half is in its plan (Progress, *Products published inside the frame's own unit*).

**The problem.** `L4` gives every published product a unit of its own (`D10`), and units share no scratch. An edit publishes its 3D views, so a frame of 8 shutter steps is 9 units and pays for the views' scratch many times over. A master that keeps its views is one unit already. A separate unit is worth its memory only where another frame needs the product before this frame is done.

**The change.** A product may be written into the store by the frame's own unit and read there; it is *hosted*. The answer stays `Publish`, with one more fact on `Resolution`: whether the product needs its own unit. Keys, the layout check, fusion and what the resolver is asked do not change, and the plan says nothing of it. The layer needs no change: one recording may produce several products, and each settles with the segment that holds its last write.

**Binding, each with its reason:**
- **An instance hosts only if every product it reads from the store is already trusted.** Otherwise all its publishes get their own units. It is decided once, after the walk. A frame that hosts then waits for no other frame's product, so no circular wait can pass through it. "No other frame is waiting for it" is not enough, because products are asked for one at a time. With `q` made from `p`: frame A hosts `p`; frame B, described afterwards, gives `q` a unit of its own, which reads A's `p`; A then reads B's `q`, and each waits for the other. The loop gives the trust state with each `Read` answer.
- **A product that one of the instance's own separate units needs is not hosted.** That unit comes before the frame's, so it would wait for the unit that reads it.
- **A unit that hosts is one segment.** With a segment per view, the first overflow is rejected, the later segments are `Invalidated` and their demands are never read; each retry may then learn one view's demand, and the loop's bound of four retries can fail the job. In one segment one verdict carries every demand.

**What it costs:**
- *A retry* draws the whole frame again, normally once, where separate units redo only what overflowed. A master with recycled views pays the same. A second redraw is possible where one pool's overflow hid another's demand.
- *A reader in another frame* waits for the whole frame, since the loop submits a unit's segments in one call and trusts a product at that submission's end.
- *A stored view* is neither recycled nor granted a region: the store needs it whole.
- *Memory at 4K, 8 views* (arithmetic at cold sizes, not measured): a `y10.v1` view is about 232 MB, so 1.86 GB in the store and about 1.55 GB charged beside it, 3.4 GB in all. The 1.55 GB is a recycled frame's 1.78 GB less one view, on the assumption that the 1.78 includes one recycled view. The L4's store is about 2.8 GB, so it holds the views of one such frame and not of two. Until this is built, the loop keeps in the frame whatever the store cannot hold for one frame, so 4K edits run with fewer views to reuse.

**What it touches here:** a unit's one product becomes a list (`Unit::product`), with the walk's stopping rule, the units' order, the produced slots, the segment rule and the retry's record of what each unit continues.

**Tests:** the bytes and keys of hosted, separate and kept agree; the `p` and `q` case above and the separate unit that needs a hosted product each end with separate units; eight views with rising demands need one retry; a unit hosting 8 views charges the recycled unit's bytes less one view.

### Kept entries (request `D`)

*Accepted by `C12`'s writer on 2026-12-22, and the answers of the advisor and of the frame loop's plan author are folded in. Still to come: render-research on the large entry.*

**What it is for.** Some results on the GPU are worth keeping from one frame to the next, but are smaller or larger than a node's product:
- *Blurred pictures* (`C2`'s paint and effects design, sections 2 and 4): many small ones a frame, their sizes counted exactly on the CPU, each found by its content.
- *`N5`'s kept coverage:* one large one, 18 to 32 MB at 4K, its size known only once the GPU has drawn it. It is useful to a frame whose content differs.

A product does not fit either: it is keyed whole, so one moving shadow would redraw the fifty beside it, and a second frame that wants it waits for the first.

**The form: small entries in write-once pages.** An *entry* is a run of bytes with a content key. A *page* is one `gpu::Product` with one byte component. A frame that lacks entries writes the ones it may keep into one new page a node, and the page never changes afterwards. An index in the store maps each key to a page and an offset. No memory is ever written by one frame while another reads it, so trust, pins, failure and synchronisation are those a product has today.

**One frame's path:**
1. An implementation states, per frame, the entries it can use: key and size, each key once. The statement is a function of the node and the frame's data alone, so the loop can read it from a description before there is an instance, as it does the keys of shared products. The key holds the content, the client's layout version and the render epoch, since one store serves every job of a daemon's life.
2. The instance asks the store for a node's entries in one call, when the walk reaches the node, and so from the picture inward. A node that makes pictures for another is asked only for those its readers still have to draw.
3. Each entry is answered in one of three ways. *Found:* its page is trusted, and the instance holds the page from that moment. *Make and keep:* nobody else is making it, so this attempt is noted as its maker and writes it into its new page. *Make for this frame:* it goes into a frame-local slot. The same passes write both, and a selector in the stream data says which.
4. Every reader finds an entry by page number and offset in stream data. The pages a node reads are ordinary read-only slots, at most 16 a node, the ones that hold the most of its entries first.
5. A node whose entries are all found is not lowered: no pass, no slot, no CPU work.

**Gathering.** Entries that arrive one at a time leave a page each. When a node's entries lie in more than 16 pages, one attempt becomes the maker of every entry outside the 8 fullest pages and makes them again into one page. Remaking only the entries of the 17th page would move them to another page of their own, and every later frame would do it again. An attempt that finds another already gathering reads 16 pages and draws only the rest for itself. The numbers 16 and 8 are tuning.

**Binding, each with its reason:**
- **Where an entry lies never reaches a byte, a key or a capacity.** Page, offset and the found/made answers are in stream data and bindings only. An entry holds no address and no reference to another entry. A reader's product key comes from the entries' content keys.
- **Only trusted pages are found, and nobody waits.** Trusted means that every submission that wrote the page is final and clean, after the frame's last accepted verdict. A key another attempt is making is answered *make for this frame*. No attempt ever waits for a page, so pages add no edge to the loop's wait graph. This holds inside an attempt too: where two of its units need the same missing entry, the second makes its own copy, so a page never orders units.
- **No room is an answer, not a wait.** The loop checks the store's own limit and evicts what is idle. If there is still no room, the entries go to the frame-local slot in the same call, before the frame's reservation is worked out. There is no ticket and nobody is revoked. *While the winner waits for derived room or for the device, no page is asked of the layer at all:* a make the device refuses puts everybody's makes in one queue, and one that succeeds takes the memory the winner waits for.
- **Admission is exact.** The store is a child of the derived budget with a fixed limit, set when the engine is made, so the loop always knows its bound. What a frame makes for itself is in its own reservation: the exact sum of what it was not given. The forecast before the ask takes the sum of all its entries.
- **Pages never count towards ending a job.** An attempt that would be judged too large while it uses pages starts again with none, on the path the capacity margin already has (`Event::flag`, `Effect::lastAsk`). In that round it makes everything for itself, so what it needs is the exact sum. The core also knows which attempts hold pages, or it could end a job by name while a parked attempt still held the memory that would have saved it.
- **An attempt's answers hold for the attempt, retries included.** A retry keeps the found pages, whose entries it was sized without, and makes a new page in place of the one its failed predecessor wrote.
- **A page never fails a frame, and stands or falls with the unit that wrote it.** The verdict's `reject` does not count a page. If its unit is retried, for whatever reason, the page is dropped; a page written by a producer unit that stands is kept when only the frame's unit retries. A page the frame itself reads has an exact size. Only a page that nothing in the frame reads may turn out too small: the frame then stands, the page is dropped, and the demand is learned for the next one.

**The large entry (`N5`).** Three things are added, and the pictures use none of them:
- *A family.* An entry may name a family (the stream, the node's place, the preset) and its position in it. A request that finds no entry by key may take the nearest trusted one of its family. It is a hint that decides speed only: `N5` proves each tile by its own 128-bit key before it uses it, which is its reuse rule 1.
- *A learned size.* The page is sized from a capacity, and the client's judge reports what the page needed, apart from what the frame needed.
- *Few at a time.* A family has one page being made and keeps at most two.

`N5`'s rule that a kept frame copies what it reuses is what lets an old page go; nothing here chains.

**Which store.** The loop's product store, not its resident store; the frame loop's plan author agrees. A page is made by a recording, charged to the derived budget, and lost for good when evicted. The resident store is built on the opposite facts: a range has a loader, so it can be loaded again at any time, a frame's whole set must be there before its instance is made, and an attempt waits for it. So there is no third store.

**Claims: none in the core, and no new state in the model.** The core's claims exist because somebody waits on them. Here the maker of an entry is a field of the engine's index, under the lock `resolve` already holds, and an attempt that dies takes its unfinished entries with it. The core learns four small things: a unit that writes a page asks for its trust as a producer unit does, and only then is the page offered; an attempt holds pages; no page is made while the winner waits; the last ask uses none.

**Which entries are kept** changes speed only, and is the loop's rule for products taken entry by entry. A master job keeps an entry that another described position names, or that an earlier position made; an edit job keeps all. Eviction takes pages and products in one order: first what no described position wants, and among those the one unused the longest. A page goes whole, its live entries with it; nothing copies them out in the first version.

**Waiting for a first copy is not in the first version.** The advisor expects a picture to stay the same either for a whole shot (scenery, rigid objects, the shading on a character's parts) or for one frame (the glow or shadow of a jointed character in motion, cloth, a focus pull). Neither gains from waiting, except at a cut, where every frame in flight makes the new shot's pictures. The record's count of entries made more than once decides whether a later version lets an attempt that is not the winner wait for a page while it holds nothing, as it does for a product. That would need the model.

**Alternative not taken:** one permanent buffer of fixed blocks that frames fill in place. It packs better and allocates nothing while running. But one buffer would be written and read by frames in flight at once, which no declared access describes, so the layer could neither order nor check it, and a block reused too early would be a wrong picture with no error. It is worth another look if making a page costs too much, or if half-dead pages cost hits; both are counted.

**Who builds what:**
- *Here:* the statement of entries on an implementation, the batch call on `Resolver`, the two slots, a port form that hands a node's entries to its readers, the walk's rule for a node that lacks nothing, the retry rule, `LocalResolver`'s version, the checks. It needs from "Publishing inside the frame's unit" only that a unit may write several products; that part is built first and serves both. None of that section's other rules bind a page, since nobody waits for one.
- *The frame loop:* the index, the limit, eviction, the model's worlds, and the figures in the record. One of them counts the entries made more than once while a first copy was in flight. Its half follows the engine that lives as long as the daemon (its plan, `M3`'s third PR).
- *The clients:* keys, kernels, and what the entries hold. Pictures are bytes, not textures: the paint design reads cells by whole numbers and interpolates in the shader, loading a tile's cells once. A cell is 16 bits a channel, with one channel where the content has one colour and four elsewhere. A picture kept in blocks is several entries, each complete with its own border. The key of an outer picture contains the keys of the inner ones it draws.
- *The layer:* nothing.

**Tests.** The bytes agree, through `pld_graph_reuse_check`, with every entry found, none found, a fixed scatter of them found, every page refused, pages evicted by force, and entries placed in another order across other pages. The check-only fills cover a page's unwritten bytes. A frame that lacks nothing records no pass of the node. A page that alone is too small costs no retry, and the next frame's fits. Sixty entries that arrive one a frame end in a bounded number of pages, and no entry is made again on every frame. An entry whose content changes every frame leaves no page in a master job, and the record shows it. In the model: two frames that lack the same entry both finish without waiting; a rejected frame's page is never found; a mutant that offers a page before its trust is red; the winner's product is refused beside a parked attempt's page; no page is made while the winner waits; a frame that fits only with no pages ends well.

**To measure first,** since it could change the form, on the L4:
- *The host time of the batch call* at 350 entries (the 90th percentile of single imported illustrations) and at 1,000 (a scene with several passes; the worst single illustration has 600). The case that matters most is a frame that finds them all, which is every frame of a pan or a push-in. The paint design allows 0.2 ms of host time a frame for everything it adds.
- *The host time of making a page.*
- *A cut to a new scene.* A master has up to 26 frames in flight and none waits, so all of them may make the same 350 pictures. Show the frame times across the cut. If that costs a frame 1 ms, it is about 26 ms a shot, against 200 to 700 ms of rendering for a shot of 3 to 6 seconds.
- *The frame that gathers:* its GPU time beside its neighbours', in a scene that builds up over 60 frames.

### Smaller open rows

Each row names what decides it, or says that it is on `main`. Among themselves the deep chain comes first, then the rings.

- **A fused form names the member it stands in for** (on `main`, #695; `ChainLink::member`). A form built on the 8-view fold needs that fold's memory, and a match looks at the group only. With the name, the loop decides once, through `Chooser`, and the form follows: a named form is taken only where its member is the node's pick, so never where no member fits.
  - *What lost.* A value handed to the fit check per instance: the check's answer would stop being a function of the frame and the device, a refusal for memory would be reported as `DispatchBound`, and the view count would be decided in two places. Asking the resolver or the chooser about each form: a second question that can disagree with the first.
- **Views recycled several at a time** (on `main`, #699). A fold that takes 2, 4 or 8 views a pass recycles them in batches read off the emitted passes, so nothing new is declared. This is not `M6`'s split rule, which concerns a reader joined into a run of several stages. What it asks of others:
  - *What the fold owes.* Every production member states its regions. No pass may read views of a later batch: a first pass that writes one table of every view's handles makes one batch of the whole group, so the table is written a batch at a time.
  - *One batch holding a whole group of several* saves no memory, and a recycled product is never kept for a retry. So it is recycled only where at least one of its products would be granted less than its whole, which lets an 8-view fold skip most of the middle views; under a moving camera the group is declined and a retry carries its views.
  - *A fused form over the fold* keeps the grant only if it states its regions itself, for its first link's inputs. They are never inferred from the member it stands in for, because the promise is about the form's own passes.
  - *What it buys* (an L4 at 4K, 8 steps, opaque draws and a changing overlay): a whole W-3d frame with a moving camera took 78.7 ms with the one-view fold, 40.7 with 4 views a pass and 35.3 with 8, the last two over stored views. With regions, 8 views a pass were the fastest arm in all seven W-3d shots at both sizes.
- **The preset's evaluator picks the expression group** (on `main`, #695). The tape and kernel evaluators of `engine.expr_surface` differ in bytes, so they are two identity groups, and a preset whose line and `expr_evaluator` disagree is refused by name.
  - *A package without expressions* registers an empty `kernel` group, because resolution covers every implemented kind whether or not the graph holds a node of it. The composer shares one such snapshot among all of them. That half is the 2D lane's.
- **A fused form that cannot write the ids a frame asks for** is settled by `FusedForm::without_ids` (`L3`; `c12/n4-raster-output`): a form over much of a frame's work sets it, and one that does not keeps today's way, where the link's own member runs again for the ids alone (a shadow production). A form that sets both `ids` and `without_ids` is refused by name. A form's own ids variant is worth building only where frames that ask for ids are too slow on the chain.
- **A component defined only where another says so** (for `motion.overlay.v2`; approved by `C12`'s writer, 2026-12-22; `c12/n3-defined-by`, #743). On the 4K maths frames 89 to 99% of the overlay's tiles are empty, and writing them and reading them back costs more than the ink. The form v2 holds the pixels and one 16-byte record per 16x16 tile: the value of all its pixels, or a mark, `{0xffffffff, first, 0, 0}`, that says where in the pixels component the tile's own begin.
  - *The change.* `Component` may name the component of its form that says where it is defined. That one is always written whole; the rest of the pixels may stay unwritten, by the form's definition, and no reader uses them, not even as an index. The declared access stays a whole Write. A pass that reads such a component without naming the other is refused when it is lowered, a fused form's too, whose external inputs are held to no list of forms today. Such a component is in no surface form and no Readback memory. `lifetime_fill` covers it, so a reader that skips the test shows.
  - *What the graph does not assume:* where a tile's pixels lie, or that the component holds a whole picture. A producer may place a stored tile anywhere, and a later form may size the component below the raster (`Executable::outputs`). How the one component defines the other is the form's; the graph knows only that it does.
  - *Why it is safe to store, keep and carry:* the component that defines the pixels goes with them. Members of one group agree in the defining component and in the pixels it defines, and a comparison is over those.
  - *What lost.* A form chosen per product by what its readers accept: a group writes one form, and a plan whose reader does not list it is refused by name. The overlay has one production reader, so nothing needs the choice.
  - No hash moves where no form uses it. It is on `main` before v2 is registered in production. The 3D view's product could use it in a form of its own; that opens when a measured 3D frame spends real time on tiles its view does not cover.
- **The check-only fill also covers a frame-local texture's first use** (`c12/n3-texture-fill`, for the forty-sixth landing). `lifetime_fill` fills a slot that reuse gave several lifetimes, one granted in part and one another component defines; the layer's poison fills bytes when they are bound, and no texture. So a pass that left a part of a frame-local texture unwritten was seen by neither: with one picture in every row, a reader that skipped the last part of a stored product passed the poison run. A published texture that no pass can clear, the 3D view's among them, stays uncovered; only comparing pictures holds it.
- **A surface's byte component is never cut into parts** (the same row). #711 lets a surface form hold linear bytes. `layout()` cuts any byte component above `slot_bytes_limit` into parts, and each part of a surface would be bound to the same plane, which only the layer refuses, late, as a size that does not match. So `layout()` refuses it by name where the form is a surface and `parts > 1`, with one test. Today's only such form refuses that size in its own `sizes`.
- **Expression wiring** is built by the lane that draws formula surfaces (`c12/n4-draws`, 2026-12-22), for the forty-sixth landing; `N3` reads its changes to `today.*`. `engine.view3d` gains the list port `surfaces` (Data, Records), one element per kernel draw with a non-empty grid, in draw order, equal surfaces included; it is empty where there are none. `build_today` adds one `engine.expr_surface` node per distinct surface and gives every step's view the same list. The kind, its parameters and its form are a contract of `N4`'s 2D-nodes plan ("The kind's declaration, a cross-lane contract"); `cpp/graph` computes the parameters, names the kind's id and never registers it. A view's step count (`NodeShape::steps`) becomes its number of surfaces, since the lowering takes it from the longest list port, so no pass of a view repeats on `Axis::Step`.
- **A deep chain** of 12 to 20 passes through the real lowering, in `graph-cost`, sweeping `band_bytes` and `dispatch_ns` together. The question: runs of 4 to 6 passes gain nothing in time on the L4 (−5.9% to +6.0%) where a bandwidth-bound chain of 20 passes ran 3.9 times faster in strips at 4K, so if the lowering does not come near that, something in it loses it. It sets the per-class defaults of both fields. One-row bands cost 3 to 8 times the whole frame, the floor a budget stays above.
- **Rings.** An elided intermediate only a run reads need not exist at full size: band-plus-reach rings would need 10 to 19 MiB where full size takes 56 to 380 MiB. No byte changes, one writer per product component, bytes equal to the full-size lowering under the oracle and the poison arm. It changes addressing, so its residue is written here before it is built.
- **A transient attachment on `vulkan_core`** lowered as an ordinary frame-local Write-first texture, so that scratch reuse shares it and a unit keeps one declaration for both classes.
- **Growth by the frame's own shortfall** (written on `c12/n3-growth-forward`, not landed): `graph::growth` forwards to `Frame::shortfall(graph)` and a retry grows by `Frame::grow(graph)`, since placement and not the reservation's total decides what fits.
- **Fewer encoders on Apple** (counted, not built): a segment that starts at the next change of encoder kind, and thread cuts that count the lists segment boundaries already make, would give the eight-step 3D frame 25 compute encoders against 33, at the price that a verdict waits for the next step's clears. The change is `instance.cpp`'s; the loop's plan holds the case for it, and `N2`'s cost of an encoder and the wait decide it.
- **The encoder rule** in `instance.cpp` restates which passes share an encoder; it calls the layer's own function (`pass_graph.h`) instead, so the two cannot drift.
- **`graph-check` on `linux`, on demand** (`c12/n3-lavapipe-unorm`, on top of `M3` part 2's arms). It runs on lavapipe, from the lock's `cpu-vulkan` extra. The script requires the extra only where `$PALLADION_GATE_HOST` is `linux`, takes lavapipe's manifest from the environment `tools/env` gives it, and fails by name where either is absent; it names no system path of its own.
  - *The driver is patched.* The locked lavapipe loads 126 of the 256 8-bit unorm codes one unit in the last place off the correctly rounded code/255, which the CPU model and the fused kernels compute, so 6 of the 24 cases fail on it. A second Mesa patch in `deps.d/n2/mesa` divides where it multiplied by a rounded reciprocal. No kernel changes for it and the driver gets no exemption.
  - *Not in premerge* (`C12`'s writer, 2026-12-22): the hosted runner would install LLVM and build Mesa on each cold run. Instead this lane runs the job on an engineering host before each freeze. A pass there is no GPU evidence.
  - *The lock:* the patch moves its hash, and so every host's install. If that costs a host that does not use the driver more than a few minutes, the change goes in with the next lock change someone else makes.
- **Kernels as compiled libraries on Metal** (4.6's cold start, `N2`'s): this child's part is that `graph-check` keeps the text path as the standing byte oracle on the mini, for the whole class. A warm that makes only what a job's plans use is built if a figure asks for it (28 of 36 pipelines in the one count).

### Design note: declared carry identity

Not ruled, no code; asked for by `C12`'s writer.

**The problem.** A retry decides what to carry in `retry_prefix` (`instance.cpp`), and it has no declared record to read. It rebuilds each product's logical identity, its writers and its readers from emitted template uses, fused links, port wiring, repetitions and the shadow flag, because compaction can put unrelated lifetimes in one physical slot. It infers which judgment governs what from segments and the cutoff. Every carry defect so far was a path that inference had not walked (cross-work and in-place writes, a subset of a shrunken layout, a zero-piece in-place input, a shadow update applied twice). This is also why "replay a shadow only on need" could not be stated safely, and why shadow reuse ships lost (#2).

**What each work would declare.** Lowering emits it once per plan, memoised with the plan:
- **Its write set**, as logical products `(plan product, component, part, shadow)`, each with its access (Write, ReadWrite or in-place accumulate) and the segment it lands in. Physical slots never appear.
- **Its governing judgments.** Each `JudgedPoint` declares the output ports, or capacity roles, whose contents its verdict vouches for, in place of "everything in the segments after the cutoff".
- **Idempotence of each in-place write.** `overwrite` means re-running it from its declared inputs gives the same bytes; `update` means it may run at most once per frame. One flag per ReadWrite use, defaulting to `update` (the safe reading).
- **Its layout per product**: the piece set at the size it was written, so that carry compares a declared set instead of re-deriving `complete_layout` from the form.

**What it would make provable.** A product is carried iff every judgment that governs it passed, every writer in its declared write chain lies in the carried prefix, and its declared layout is complete; everything that reads a dropped product is re-planned. Then:
- **Shadow reuse comes back.** A passed shadow whose `update` writes are already applied, and whose ids are retained, is carried, never re-run.
- **The fail-open class closes by construction.** A product written before its governing judgment cannot be carried past that judgment's failure, whichever work, link or shadow wrote it.
- **Per-step scope needs no interned-id reasoning**, since the judged step's own governance is declared.

**Cost.** One pass over the uses lowering already walks, held in the memo; retry selection gets cheaper. Fragment authors write one `governs` field per `JudgedPoint` and an idempotence flag per ReadWrite use, both printed only where they are not the default, so no plan hash moves for fragments that leave them unset. The one real cost is a wrong declaration: a judged point that under-declares what it governs would carry a stale product, which only graph-check and the view3d suites would catch.

**Verification before it replaces anything.** The declared carry runs beside today's reconstruction as its oracle, in the CPU tests, graph-check and the view3d record and trace suites. The carried sets must be equal everywhere except shadow reuse. Every shape where the two differ is listed and judged. Only then is the reconstruction removed.

## Acceptance & Verification

| `N3`'s acceptance item | Where it stands | By |
|---|---|---|
| Types; Key; Plan; Preset and variants | shown | `ctest --preset release -R '^pld_graph_'`; `pld-graph plan <graph>` prints the same plan whatever is cached |
| Fusion and insertion, on graphs of its own; the entity buffer | shown | `tools/gate run graph-check --host mac,l4` exits 0 with zero backend errors |
| Reuse on the GPUs; a product read from another frame, on the GPUs | `M3` part 2 | the same job |
| Stage 7; a retry of a shared producer | `M4` | the same job |
| The cost of planning | untimed figures in the report; the timed row is `M4`'s | `tools/gate run graph-rows --host l4` |
| Real instances | not here | `N4`, `N5` and `C2`, each as "`N3`'s property holds on this instance" |

**The standing sweeps and compare arms** that the design's plan rule asks for, each an arm of `graph-check` that fails on a differing byte: the executor within an identity group (the compare arm and the chooser sweep); capacities learned from earlier frames (`L6`'s four states, in `M4`); every registered tuning field; the roots; hit, miss and in-flight, and a kept product fused across and not (`M3` part 2). The coverage reference is `N5`'s arm, under the same rule. `graph-check` runs the whole job once under the layer's oracle and twice under its poison mode.

**Of a branch:** `doperpowers:review-code` as "Plan of Work" says; the lander's `premerge`.

## Notes and pitfalls (advisory, provisional)

- **Fused forms multiply.** Register a chain only where a measurement shows it pays (the 2D output is the one known case); unfused is always correct, and every form registered is a kernel to compile, cache and compare.
- **On Metal, Slang gives every entry point all of its module's parameter blocks:** one module per kernel, the fused ones included.
- **The pre-flight driver replays a fragment per sample after a device atomic.** So a pool test kind is compute only, to mean the same on all Vulkan executors.
- **An L4 kernel figure at 1080p can be a cache-resident one** (about 730 GB/s, against 225 to 252 at 1440p and 4K), so a ratio is read at the larger sizes; the mini runs flat at every size.
- **Per-dispatch timestamps on Metal inflate a bracket** (about 6 µs, and 100 to 125 µs more twice in 40 commits), so an envelope is judged on stamp-free runs only. `GraphCost.StampGaps` is the regression check, outside every default listing.
- **A limit accepted by a review is on issue #2**, once, with its reason; it is not found again as new.

**Empirical unknowns.** Why Metal's watchdog ended a dispatch after about 0.1 s, which fixes the ceiling's final value; the longest dispatch an L4 can be relied on to finish, which `N5`'s child `G` measures and gives to this child for `C`'s limits; `kCostMargin` (4, provisional), to be set from estimate over measured on the mini; `band_bytes`' defaults (the deep chain).

## Deferred

- **A carry the retry cannot use.** On a retry, a slot that any unit of the previous instance carried is answered "keep" without asking the resolver. If the resolver changes a product from "publish" to "keep" between attempts, that product's ancestors kept in its old producer unit cannot be bound by the frame's unit, and the frame produces them itself where the resolver might have answered "read". The bytes are the same; the cost is one production, on a retry. Fixed with `N4`'s resolver, with its test (the product switches to "keep" on the retry, and its ancestor is asked again).
- **Ids stored beside a product.** Storing a node's ids beside its `main` product, keyed with the package's entity numbering, would let a frame that asks for ids and reads the product run nothing. It lifts `D6`, so it is the owner's call, asked only if frames with ids turn out to matter for speed.
- **A memo of node hashes by place and frame,** held by `N4`'s worker: the builder hashes a neighbour's node once for every frame whose window holds it, `2k+1` times over a run.
- **A cap on chained windows.** `T10` bounds a closure by the sum of the window radii along the longest chain of reads. A limit, if one is wanted, is a lint of the scene and no rule of the graph.
- **A 3D view node per distinct step** (`D4`). With several shutter steps and a 3D picture that varies in only some of them, every step is rendered. Lifting it needs a hash of the 3D picture per shutter step from `N1`; it changes frame keys and no bytes, and is asked for when a preset with several shutter steps exists.
- **A fold that restarts in place of replaying a suffix.** For a recycled view, the fold restarts from its first step on an overflow; a retained or shared view keeps the replay of the suffix only. Which is the default in production is decided on the paired comparison of `N4`.
- **A storage form chosen by shape.** A kind has one group per class and one fixed form per port, so a kind whose best form depends on a shape parameter (an intermediate's precision chosen per quality) is split into kinds or chosen by class. Shape-selected forms would cost the product key and the type checks, and are raised when such a kind appears.
- **A dispatch count stated per chunk** (written on `c12/n3-stated-count` at a8e6631eb, not landed): a chunk's estimate would charge the dispatches it makes and not the most a chunk can make. Wanted only when a calibrated pass whose count varies from chunk to chunk is held to a bound its estimate misses.

## Outcomes & Retrospective

Pending.
