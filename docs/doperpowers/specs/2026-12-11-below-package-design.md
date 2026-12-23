# Below the package: a clean-sheet design for the highest speed ceiling

> **Parent:** `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`, child `C12`, `parent-pin: 50a607c075381be22f86b3de854693bfef1faae8 (sha256:696b3e98bf6a1deb3a36ff1b4d84111394ca0a72703d23de35c1d3224183e75c)` (the Phase 1 spec's commit that first carries this child's section, and the SHA-256 of that spec's file at that commit).
> **Level name:** the second foundation.
> **Consumes:** `C1`'s landed children (`K0`–`K9`) as the present path, which is the oracle and the baseline; the findings of spikes A to D (`docs/doperpowers/ledgers/2026-12-10-archrev-*-findings.md`).
> Children dispatch per their grain hint, each carrying its section as its spec. Every child artifact (plan, ledger, PR or ticket) opens by citing this document (path, child id, parent pin).

**The question it answers (the owner's, 2026-12-10).** The present GPU interface was shaped like WebGPU and then extended, where the aim had been the highest native ceiling. This design starts from Metal 4 and Vulkan as they are. Its scope is everything below the closed `ScenePackage`. How much existing work is reopened is no reason to hold back, and engineering capacity is assumed unlimited.

**Evidence.** Five maps of the code as it was, with `path:line` citations, are in `docs/doperpowers/ledgers/2026-12-10-archrev-ground/` and are cited below as `g1`–`g5`: the per-frame CPU path, Tier 0, the frame pipeline and jobs, every measured figure, and the limits `C1` recorded. The spikes' code and raw rows stay on local `spike/*` branches, so a path under `spikes/` in their reports names a file there. The performance and quality team's later studies, kept outside `main`, are listed by question and outcome in [their index](../ledgers/2026-12-22-c12-advisor-research-index/README.md); look there before trying an idea in section 4.

**How to read it.** Section 13 says what binds. Everything in section 4 is advisory unless section 13 lists it or the text marks it binding. Section 14 has the children, with what each still has to do; section 20 says where each stands.

## Purpose

Section 12 states it, with the parent-level acceptance.

## Progress

- [x] (2026-12-11) Direction approved by the owner at `c9c3be378`; cut (sections 12 to 20) approved at `c9df13096`; the replacement of 2D's identities ruled on the design at `09639f552` (section 9, item 5).
- [x] (2026-12-11) Spikes A to D reported and applied; three critic rounds and one architectural read of the cut folded.
- [ ] `N1`: on `main` and checked; one check of its symbol-order script on the mini and its closing text remain (section 14).
- [ ] `N2`: the layer, its budget and its memory rows are on `main`; the Mac's encoder surface and the closing milestones remain.
- [ ] `N3`: graph, plan, fusion and calibration are on `main`; requests from the frame loop and `N5`, then its closing milestone, remain.
- [ ] `N4`: four parts in flight. On `main` whole films, 2D and 3D, go from a built package to an encoded file through the loop, in the test programs, and `palladion master` does through the daemon when asked to (`PALLADION_FRAME_PATH=loop`).
- [x] (2026-12-22) `N5`'s design approved by the owner at `79a1afc04`.
- [ ] `N5`: two of its six children in flight.
- [ ] `N6`, `N7`: not dispatched.

---

## 1. What "ceiling" means here

Three clocks matter, and they are bounded by different things:

1. **A finished file**: frames per second from a package to an encoded master. It is the smaller of the render rate and the encode rate.
2. **The edit loop**: seconds from an edit to lint results and a contact sheet. No encoder is involved.
3. **A re-render after an edit**: only the frames whose picture changed are rendered and only the chunks holding them are encoded.

The engine is offline and deterministic: a frame is a pure function of `(ScenePackage, t, settings)`. Nothing requires frames to be produced one at a time, in order, or one per GPU submission. The present design inherits all three habits from interactive renderers. A design for the ceiling treats time as a dimension to work across in parallel.

## 2. What bounds each clock today

The present path's figures, measured before this design, are in the ledgers `g1`, `g3` and `g4`; section 5's "Today" column repeats the ones a result is read against. What they showed:

- **The execution model, not the algorithms, limits 2D on the L4.** Frames are produced one at a time. Only the strip sweep uses the thread pool, and the pool spends more than it saves (1.7 to 5.6 ms a frame on one core, plus 2.5 to 9.1 core-milliseconds in the pool's workers).
- **Real 2D frames are bound by memory traffic, not coverage.** The resolve stores 33 MB a frame at 1080p and 133 MB at 4K, and a composite reads it back, for frames that have nothing to composite. Writing fewer bytes is the main render-side lever.
- **A finished file is bound by its encoder on the mini already** (192 fps at 1080p and 52 at 4K in the knock-out, against render ceilings of 533 to 2,782 and 145 to 845). On the L4 the CPU binds a 2D file at 1080p and the GPU a 3D file at 4K.
- **Mathematics scenes hold still most of the time**: 1,353 of 1,695 consecutive frame pairs of `foundation_seams` are identical, and today each still pays the whole CPU path and an encode.

## 3. What does not change

These are root invariants, and the design keeps each one:

- A frame is a pure function of `(ScenePackage, t, settings)`. On one host its bits do not depend on frame order, on how many frames were produced together, on thread count, on caches, or on shard boundaries. Across hosts the requirement stays "no visible seam".
- The package is closed and Python-free, with two binding times (`Constant < Time`).
- A frame key holds values, not timestamps. An edit re-renders only the frames whose picture can change. A beat shifted by whole frames keeps its keys.
- The resolve, colour and transparency rules of root `I4`, and Tier 0's exactness: no conflation where edges abut, and the overlay's alpha at the 3D sample positions as an exact point test.
- CPU evaluation in binary64 is authoritative for every value on which a decision rests.
- The three rules `S3`'s follow-up made binding in the GPU interface, because they do not depend on its shape: a pass declares what it touches and the backend derives all synchronisation; submission never blocks and completion is per serial; the hand-off to a hardware encoder states who holds a surface when.

Above the package nothing changes: the SDK, the IR and its schema as authored, typesetting, layout, the timing solve, the materializer.

## 4. The design

### 4.1 Five principles

1. **Do each piece of work once.** What does not vary with time is evaluated, realized, uploaded and hashed when the package opens, never per frame.
2. **A frame's input is exactly what varies, and its key is a function of the picture alone.** The renderer reads resident data plus a compact per-frame description. The frame key is defined over the frame's logical content by value, never over how the engine happened to store or partition it (4.4).
3. **Time is parallel.** Frames are produced by as many threads as the machine has, each frame on one core, with as many in flight on the GPU as memory allows, and encoded by as many sessions as the hardware has.
4. **The GPU layer takes its shape from the two native APIs.** Where they agree (and since Metal 4 and Vulkan 1.4 they agree on far more than WebGPU exposes) there is one thin shared layer. Where the fastest algorithm differs by hardware class, a pass is written per backend, and that is the normal case, not an exception.
5. **The present renderer is the oracle.** The new path is built beside the old one and is held to identical frames on the same host wherever the arithmetic is unchanged, and to the registered tolerance wherever a mechanism changes. Nothing is switched over on trust.

### 4.2 Opening a package: the resident scene

When a package opens, the evaluator partitions its nodes by binding time. (Binding times are not stored in the package; they are derived when the evaluator is created, `g1`. That stays.)

- The **constant part** is evaluated once. Its results become *resident resources*: path geometry in local float32 coordinates, glyph outlines (shared between every use of a glyph), meshes, paints, textures, typeset layouts. Each has a content hash. Most are already hash-addressed resources of the package, so their hashes cost nothing.
- **Resident means hash-addressed and reached through the global table (4.6), not "wholly in GPU memory"**. A resident resource is uploaded at most once per stay in memory and is immutable while there. Resident memory has a budget, and a resource no frame pins may be evicted and loaded again without any frame's bits changing. Residency is **lazy** (a resource is realized and uploaded at its first use) and opening is **incremental by content hash**, so that a contact sheet of twelve frames does not pay for the whole package: creating an evaluator already costs 94–129 ms at 10⁴ glyph nodes (`g1`), and the edit loop must not regress. A daemon keeps opened packages by package hash, so a second job on the same package opens nothing. After an edit, the rebuilt package shares most resources with the old one by hash, and only the changed ones are evaluated and uploaded.
- The **varying part** is compiled into a *frame program*: the ordered list of values that can change, each with its evaluator (property tracks, `ExprIR` expressions, binary64 transform chains narrowed per view, visibility and paint order, trim and morph parameters), and the list of *generators* (4.3).

### 4.3 A frame's two inputs

**The frame description.** Evaluating the frame program at time `t` gives the frame's draws in resolved paint order, each a record of a geometry reference and its values. Logically it is today's flat `FrameSnapshot` list, canonical by value as today: a path that is a package resource goes out by its hash only when its path operations are the identity, a draw that cannot show is left out, and so on (`cpp/eval/src/frame_snapshot.cpp`). Physically the engine may store unchanged stretches by reference and reuse them; that storage is private and never enters a key.

**One departure from the flat snapshot: the 2D camera is carried once (binding, `B2`).** Today a draw under the view group carries its world transform, so a camera move rewrites and rehashes every such record (37 ms a shutter step for a pan at 100,002 draws, 155 ms for a zoom). In the description a draw under the view group carries its placement in the group's coordinates, in binary64. The group's transform is carried once per shutter step, in the overlay step's header: outside the draws' leaves, and not in the view section, which would then change with every 2D camera move and stop a still 3D view from being recognised. Whatever else a draw inherits from the view group goes the same way: today the group's stroke scale, into which the SDK's camera writes its zoom. A camera move then changes the header and no leaf, and steps that differ only by the camera share their records. The step's hash is over the header and the list's hash, and the list's hash is exposed beside it.

These properties bind it. The forms are in `cpp/scene/include/palladion/scene/` (`description.h`, `compose.h`).

- **The factoring follows the scene's structure** (the view group) and never what can vary, so an edit that animates a camera re-keys nothing that did not change. A step carries its header exactly when it holds a draw written in view.
- **One composing function, exported by `N1`, defines the composed transform**, a stroke's composed width and whether the stroke shows. Every consumer and the oracle call it, so draws with equal placements get equal transforms (rule 3). Beside it, the map from a draw's stored points to scene units is the placement alone, so no camera's zoom or move changes how a subpath is joined or capped.
- **The oracle is the full evaluation written out in this same form**, and the incremental description equals it byte for byte on every frame. Against production's snapshot the comparison is made after composing, under section 13's row 1, until `N7`.
- **A draw past `K5.d`'s switch is written per shutter step from the node's composed world transform, and is not composed.** Its verbs, its points and whether it exists depend on the camera at that step, so the switch, the cull, the cut and the anchor all read the node's world, never the group's transform times the placement: the two can differ in the last place and choose the other form. A composing function that owns the switch returns only on figures showing that the re-based share bounds a frame.
- **On a camera frame the nodes under the view group stay resident**, except one whose world something reads (the switch, a generator cut to the view, a value reading another node, a card).
- **A draw outside the view group, and a card's content, keep their transforms.** A move of any other group above many draws is not factored; its records are remade.

The rest of the description:

- It keeps the three sections of the present snapshot (view, 3D, overlay) and adds finer ones: a content section per in-world card and an overlay section per shutter step. A 2D layer's section enters with `C2`'s isolated groups, as a leaf of its own kind under `NX1`. Equality by section is how a still 3D view under a moving overlay, an unchanged layer and equal shutter steps are each recognised. A section boundary is always semantic (an isolated group, a filter, a clip, a blend). A grouping kept only to reuse work may have a private hash and never shapes the key.
- Paint order is resolved from both of Manim's sort keys (`ZIndex`, then `PaintRank`). Only the resolved order is part of the description, so renumbering ranks without reordering changes nothing.
- Values are computed on the CPU in binary64, as today, and only for what varies.

**Generated geometry.** Some geometry must be made on the CPU because a decision rests on binary64 or interval arithmetic (root `I2`): a plotted `ExprIR` curve with its breaks found by the interval evaluator, a plane's lines regenerated for a deep zoom, a plotted curve clipped to the view. This is a permanent second input, not a fallback. Five rules make it cheap and safe (rules 2, 3 and 5 are `B3`):

1. A generator's output is remembered by the **values of its inputs** (the source's content hash, the world matrix's bits, the box's bits) in a bounded cache, and uploaded once per distinct value. The input values are a private lookup key only, never a pointer. An entry is pinned when a worker looks it up and released when that frame completes, so eviction cannot recycle memory under a frame that is resolved or recorded but not yet submitted.
2. In the frame key, generated geometry counts by the **hash of its output**, computed once per distinct input. Hashing the inputs would make a frame's key depend on whether a plot's parameter is animated somewhere else in the scene.
3. Generated polylines arrive in **local float32 coordinates** and go through the **same transform implementation** as resident geometry, so shapes that abut meet exactly when one is resident and the other generated. One implementation is necessary and not sufficient: the two shapes must also carry bit-identical transform values and local points for the shared edge, and the edge must be a straight segment on both sides (each violation gave 165 to 476 single-sample errors in 1.47 million pixels in spike A's fixture).
4. Generators run in the frame worker threads and write straight into mapped GPU memory.
5. **Every draw is expressed about a point in view.** Tier 0's points and transforms are float32. At a 1000× zoom about a point 1,000 units out, scale × point and the translation are both near 1.35×10⁸ px, where a float32 step is 8 to 16 px.
   - **(a)** A draw's transform reaches the GPU in anchor form, `px = M·(p − a) + b`, with the anchor `a` a float32 local point in view, `b` computed on the CPU in binary64, and the subtraction done first. This covers a resident shape with small local coordinates placed far out by its transform, with no rewrite of its points.
   - **(b)** A resident path whose own local coordinates are large is drawn directly only while its float32 step times the scale stays inside the precision budget: 0.05 px for zoom × distance up to 10⁹. Beyond that it is regenerated about the anchor from its binary64 source, as generated geometry keyed by value.

   The anchor is a deterministic function of the view and the node's values, so it never enters a key except through the output it produces. It is not snapped today: past the switch a moving camera makes each re-based draw a new generated output every frame. No supported example reaches the switch, so snapping is asked for only if a workload shows the cost.

Large generated sets (expression surfaces of a million samples) stay on the GPU kernel path that exists (`K8`), with the CPU deciding structure only.

**The floor.** A scene in which everything is regenerated every frame behaves like today's architecture without the copies and with frames produced in parallel. The design never does worse than today.

### 4.4 The frame key

The key is defined over the frame's logical content, by value (`B1`):

- **Leaves.** One leaf per active draw is its canonical record: the content hash of its geometry, then its values. A `Draw2` list (an overlay step, a card's content) takes four draws to a leaf, by position in resolved paint order: a hash per draw loses a full rewrite, and 512 records to one hash loses wherever change is scattered. The 3D section's two lists keep a hash per draw until a figure shows a cost. The encodings are in `cpp/scene/include/palladion/scene/hashes.h` and `leaf4.h`.
  - A hash of one draw stays a function a consumer may call, made on demand and kept nowhere. A consumer that keys a product by the draws reaching it (`N5`'s coverage reuse) hashes the exported encodings in a stream of its own.
- **Ranged geometry.** A draw's geometry may be a range of a constant resource that is one open subpath: the resource's hash, a first and a last segment in the resource's own verb order, and an optional explicit piece at either end (a verb and its points, at most one cubic), never a parameter on a segment. So the key covers exactly what is drawn and rests on no split arithmetic, and a traced path's description stays constant in the trail's length. A whole range with no end piece is written as the plain resource. Where the evaluator's own narrowing gives nothing drawable the draw is omitted. The placement switch takes the node's local bounds, and past it the draw is materialised as today. *Not built:* deferred (`N1`'s Status says what brings it back), and a partial trail is materialised until then.
- **Section hash.** The hash of the section's leaves in resolved paint order, in two levels by position (`hashes.h`, `L2`). The grouping is a function of the list alone and never of what can vary, so an edit that makes a constant draw vary re-keys nothing.
- **Frame key.** `N3`'s logical graph's Merkle hash over the section hashes (4.12). The render key adds the preset and the epoch, as today.
- **Entity ids never enter the key**, so two frames that differ only in them share a render. The entity-id buffer (`X4`) is rendered on request from the same description.

What follows from defining it this way:

- Values and not timestamps; frames that would render differently never share a key; an edit changes the keys of only the frames whose picture can change. Whether a node is constant or animated elsewhere, how unchanged draws are grouped, and how generated geometry is remembered do not enter it.
- **One hash function per logical form.** A constant curve held resident and the same curve generated hash the same evaluated path. If a later mechanism moves trim or morph to the GPU, the record's form (source plus parameters, or cut points) is fixed by the preset, never by whether the geometry happens to be resident.
- **It needs a standing check.** The renderer reads by reference while the key hashes content, so a stale reference would give wrong pixels under a right key. The full evaluation path (`EvaluatedScene(t)` and a flat snapshot) is kept permanently as the oracle of a self-check mode.
- **A run of identical frames is found without evaluating them** where the opened scene proves, from the package alone, that nothing it evaluates varies over the interval (`OpenedScene::holds_between`).
- Every existing frame-cache entry and chunk becomes a miss, not an error, and `C6`'s committed conditioning pins fall back to the re-render-and-compare path, which never spends (root `I5`).

**A draw that provably produces no sample is not in the description.** It leaves only from a closed list of exact cases checked on the evaluated value, never by an estimate: a zero-area fill, a draw off screen or a covered draw stays in. Soundness is all a key owes, and an estimate is not a proof.

- *On `main`:* a draw whose fill and stroke alpha are zero, and a stroke whose float32 width is at or under zero.
- *Still to add, low priority:* a stroke whose every drawn subpath's narrowed float32 points are bit-equal and finite and whose cap is not Round. The test is on the points and not on the trim values, because an empty trim range becomes a move and one degenerate curve, which draws a visible disc under a Round cap. The zero-alpha test is then made on the composed product, since colour alpha times opacity can underflow while each factor passes.
- The drop is one predicate in `cpp/eval` or below, used by the present evaluator and by `N1`'s writer in one landing, because the self-check compares their bytes. It is taken the next time the evaluator's draw list is touched, after `C3`'s half. Such a draw is never dropped if it is a clip or mask source, and when gradients arrive their stops' alphas join the composed-alpha test.

**A part of a draw that reaches no sample stays in the description.** Whether a subpath reaches a sample depends on the image's size, the view and the stroke's reach, so a key that dropped it would stop being a function of the scene's values. Where it pays, the work is recovered as a proven reuse between positions: a position takes an earlier position's product when a predicate on the two descriptions proves them equal, and is drawn fresh on any refusal. *Advisory:* about 1% of adjacent changed keys on `C11`'s panel had equal pictures, nearly all of them one kind of shot. It becomes a row only when a count on the device shows that a patch over a kept base avoids every full-frame read and write. Its predicate is then one function both writers use, with a stroke's reach bounding what "outside" means and dash phase carried.

**What the owner's content looks like** (spike C, 99 scenes, about 160,000 frames at 30 fps; it still guides `N4` and `N5`): 87% of draw-frames are unchanged from the frame before and 34 to 40% of frames are wholly still. A frame holds a median of about 100 draws (90th percentile 210 to 262). Paint-only frames are 8.0 to 10.7% of changing frames. The first cause of a changing draw is an affine move (49%), then regeneration by updaters (25%), partial drawing (16%), morphs (7%) and the camera (0.5%). Carrying any group's values by reference, other than the view group's, is refused: it breaks the binary64 composition rule and the key's logical form for a gain no film shows yet. On heavy illustration, whose 2,217 draws sit under 14 moving groups, it would take 0.5 ms a frame off a quiet core and several off a busy one. But 26% less CPU a frame left that film's rate where it was, so cores don't hold it back (`N1`'s plan has the form and what reopens it).

### 4.5 Producing frames

- **Workers.** A pool of threads, one per core. Each takes a frame, evaluates its description, computes its key and checks the caches. Misses go to the GPU. A generator's memo is per worker, or sharded with lock-free reads: one shared table behind one lock stopped scaling at 4 to 8 threads.
- **Frames in flight** each have their own targets, so the GPU work of different frames overlaps. Their number is set from the device's memory before recording, because on Metal frame memory can fail at submission. Heavy 3D frames, whose fragment lists take gigabytes at 4K, run one or two at a time.
- **Recording is independent of submission (binding on the layer).** No recording call waits on a submission, an admission or a completion another thread has in progress. The driver's queue submission runs outside the layer's own lock. Staged copies are recorded when they are committed, on the caller's thread. A submission reports a GPU interval only where the device was made with submission timing on, since the two timestamp writes order the queue.
- **A frame's path makes and frees no driver object (binding on the layer; `gpu.h`, "A steady frame frees nothing").** While a frame is in flight, no thread that records, commits, submits or delivers frees device memory or destroys a driver object, and a frame of a shape and sizes the device has served makes none. *Why:* on the L4 one release of a mapped chunk costs 1.1 to 1.5 ms, about a whole 2D frame.
- **No CPU wait on the GPU.** Completion is by serial. Readback and hand-off happen off the producing threads.
- **Order.** Frames are produced in whatever order fills the GPU; each chunk's frames reach its encoder in order. A frame is handed to an encoder only after its submission completed without a fault, an overflow or a counted error, so the check sits on the hand-off and not on a producing thread. Where a frame is resolved straight into an encoder's surface it cannot start without one, so the out-of-order window is bounded by the encoder's ring (4.9), and a faulted frame is rendered again into the surface it still holds.
- **Recording and submitting.** Many threads record, and every submission goes to one queue. The layer serialises the submit calls. The frame loop submits a unit's segments in unit order and grants every master submission from one credit ledger before it is made, so that one decision orders the queue; a read across instances is ordered by the producer's claim on the product. The copy queue and multi-queue submission enter only behind a stress test in the conformance battery, because of a third-party report of device loss on a recent NVIDIA driver on exactly that path.
- **Jobs.** Several jobs, and several shards of one job, run at once on one device. This amends the root's serialized job queue. It widens what one device fault takes down, and it needs priority classes and budgets (`B17`): the edit loop is a latency clock on shared machines, and a master that takes every core and all GPU memory must yield to it and to the MacBook's load guard.
- **Purity has more to prove.** Remembered generator outputs, eviction and pack size are hidden state. "Cached equals uncached" and "any order, any pack size, any thread count" are proved by tests that force eviction and sweep those settings (`NA2`).
- **Packing several frames into one submission** is a per-device setting that never changes a frame's bits, and it is off. Barriers were not the cost, and on the L4 packs of 8 raised the GPU time per frame from 0.40 to 0.60 ms.

**Measured** (spike B, timed; its findings, 5.2 to 5.4). Production's 2D algorithms on the new layer, frames bit-identical to production's, on `W-math`. Five passes over 120 frames a row, run once, no 3D:

| Frames per second | mini 1080p | mini 4K | L4 1080p | L4 4K |
|---|---|---|---|---|
| production's frame loop | 433 | 146 | 425 | 119 |
| the same loop on the new layer | 501 | 234 | 579 | 177 |
| only: no CPU wait per frame | 1,101 | 385 | 1,019 | 257 |
| only: a worker per core, each frame on one core | 1,337 | 343 | 1,799 | 378 |
| every change and the fused output (4.7), frame copied to the CPU | 3,012 | 928 | 1,567 | 388 |
| the same, frame consumed on the GPU, RGBA8 / NV12 | 3,084 / 1,983 | 967 / 558 | 2,237 / 3,304 | 649 / 1,143 |

The gain is in the execution model. Not waiting on each frame gives 1.4 to 2.2 times alone; a worker per core gives 1.5 to 3.1 times alone. At 4K both GPUs are then saturated; at 1080p both are about 85% busy and the CPU's strip build is next. The two rows with the fused output are retaken on `N5`'s function (section 14, `N5`); the others on `N4`'s port.

### 4.6 The GPU layer

It replaces the nouns of `cpp/rhi/` and keeps its three binding rules (`B4`) and what its backends learned (failure per submission, the watchdogs, the timestamp rules, the hand-off, the pipeline cache, the conformance battery).

| Concern | Shape | Metal 4 | Vulkan |
|---|---|---|---|
| Memory | large arenas that stay mapped; three lifetimes: resident, per batch, GPU scratch | shared-storage buffers, placement heaps, residency sets | buffer device address; memory types by who touches the buffer (below) |
| Binding | one root pointer and a small pushed block per draw or dispatch; textures are indices into one global table | argument table with one buffer; GPU addresses and resource ids | descriptor indexing; push data |
| Recording | any thread records; work is submitted in a stated order | command allocator per thread | command pool per thread |
| GPU-sized work | indirect dispatch and draw; bump allocation with overflow reported at completion | indirect commands | indirect and draw-count commands |
| Synchronisation | derived from ownership and from the instantiated pass graph | queue and pass barriers by stage | `synchronization2`; `VK_KHR_unified_image_layouts` where exposed |
| Per-backend passes | the normal case where the fastest algorithm differs | tile memory, imageblocks, raster order groups | atomics, interlock, mesh shaders where they pay |
| Shaders | Slang with pointers; pipelines cached on disk and warmed when a package opens | the battery holds the list of pointer forms the engine may use, and a change of the Slang pin reruns it | SPIR-V physical storage buffers |

The nouns alone change frame rates by under 1%. They are replaced because the old ones are the wrong shape for parallel recording, direct memory and GPU-driven work, and because what they removed (bind groups, layouts, staging, upload ordering) was most of the old interface. The layer is derived from the frame templates the ceiling needs (the fused 2D output, frames in flight in parallel, the 3D frame), not the other way round, and is the smallest one that serves them and Phase 2's known needs.

`cpp/gpu/include/palladion/gpu/gpu.h` states the contract as landed, and wins over this section on a detail of its interface. `N2`'s plan holds the evidence behind each rule below.

#### Synchronisation and ownership (`B4`, `B5`, `B6`)

With a root pointer and a global table, what a shader touches is no longer visible in what is bound, so a declaration could silently understate it. Three things replace that check: ownership, one derivation, and the rule on addresses.

**Ownership decides cross-frame hazards.** Every range of GPU memory is in one of four classes:

- *Resident:* written once from the CPU, then immutable. A cached product the CPU wrote (the 2D function's CPU coverage records) and a generator's remembered output are resident too, owned by their cache, evicted under its budget, with a life set by their pins and not by a package.
- *Frame-local:* belongs to one frame, scratch included. Scratch is never aliased between frames.
- *Shared derived:* written by one frame's GPU pass and read by others (the static 3D view, a cached filtered layer, GPU-built coverage). It is written once by a named producer pass and immutable after that pass's serial. Workers that miss together make one producer (single flight). Submission order puts the producer before every consumer, with one barrier at the first reader. A producer's fault or overflow invalidates every consumer. A consumer's bits are the same whether it reused the product or rendered it again.
- *Encoder surfaces:* these alternate between the renderer and the encoder, and the encoder's release is its own event, not one of our serials.

**Pins, not serials, keep memory alive.** A range is pinned at lookup and released at its reader's completion. A serial exists only from submission on, which is too late for a frame that is recorded and not yet submitted.

**Uploads into resident memory.** A mapped write into a range no in-flight frame reads needs nothing. A staged copy needs a barrier before its first reader, and a timeline wait when it ran on another queue; these edges are derived per batch, because a frame's own graph cannot know whether it is a range's first reader.

**In-frame barriers come from one derivation over the instantiated pass graph (`NX4`)**, memoised by the graph's shape. The proof is on the algorithm: the derived mode equals the conservative oracle mode, bit for bit, over randomised graphs, with mutation tests. It runs on every hardware executor a head is landed for, because an executor that runs commands in order cannot see an ordering fault. Vulkan's synchronisation validation is silent for a shader's access by address or through the table, so this comparison is the only proof there. A rule for one device's behaviour has a structural test on the lowering and a hardware case that fails without it.

**A GPU address is handed out only by the declaration that names its use.** Long-lived data refers to a resource by table index only, and an address appears only in per-frame data the plan writes, so a resource can be moved, evicted or partly present without touching what refers to it (4.13). Pointer arithmetic inside a shader is unchecked on both APIs, so engine shaders are covered by the battery and by guard regions on the CPU Vulkan executor, and a package shader never receives a pointer (4.11).

#### GPU-sized work (`B8`)

A list laid out by atomic bump allocation has an order that varies from run to run, and a floating-point reduction over it would break same-host bit identity. So GPU-side allocation is by count and prefix sum, or its consumers are order-insensitive (integer or fixed point), or the list is sorted by a total key, as the A-buffer is.

**The bump helper (binding on every kernel that allocates from a pool; `gpu.h`, "The bump helper", and `shaders/gpu/palladion/gpu/bump.slang`).** It is one atomic 32-bit add per request, and no kernel adds a loop around it or retries a refused request. A refused thread writes nothing through that request, asks no more of the pool in that pass, and adds the rest of its demand once, or its kernel is declared a lower bound. The pass declares its pool, its largest single request and, when dispatched indirectly, its maximum thread count, so the layer refuses by name one whose counter could wrap. Compute takes the plain form; a pool bumped from a raster stage takes the guarded one. An unguarded pool has overflowed when `used > capacity`, a guarded one when `rest() != 0`; a pool's owner asks `BumpCounterWords::overflowed(form)` and sizes the retry by `demand(form)`. A consumer's loops over a pool are bounded independently of its contents. *What lost:* a compare-and-swap loop that wastes no word costs 0.9 to 6.3 s a dispatch under contention on the L4 against 0.03 to 0.06 ms.

#### One binding path (`B7`)

Buffer addresses and descriptor indexing run on the L4, on the Vulkan-on-Metal pre-flight driver and on a CPU Vulkan driver. The pre-flight and the CPU executor are evidence for production only while they run the same path, so a newer mechanism (descriptor heaps, absent on the pre-flight) enters only if it measures a gain and every executor has it.

#### Where memory lives

- **Frame targets:** a per-backend choice of the plan. Device memory on a discrete GPU, with one copy out only for a consumer on the CPU, because writing across PCIe slows the kernel (3.03 against 2.39 ms at 4K). On the unified mini the same placement saves a copy.
- **Uploads:** by size. Under about 1 MB, written in place into device memory; larger ones (a heavy frame's 34 to 68 MB) through mapped staging and a copy on the transfer queue, which overlaps the frame before.
- **A buffer the CPU never touches takes plain device-local memory (binding on the Vulkan backend).** Scratch, product and surface buffers take that type; stream and resident buffers, which the CPU writes in place, keep the host-visible one. On the L4 the driver caps the device-local host-visible type at about 10.5 of 24.15 GB, and neither the heap's size nor the budget extension reports the cap.
- *Open:* whether resident data moves to plain device-local memory by a staged upload, decided on a timed row. Until then a refusal inside the budget stays possible for stream and resident buffers, where it ends in a wait.

#### A negative control must not hang a GPU (binding on every executor)

A mutation that drops barriers is safe only if no loop bound, index, address, table index or indirect argument it can reach depends on data another pass writes. Breaking this hung the mini's GPU for about 19 minutes and stalled an L4. A mutated device refuses a GPU-written indirect use, and the edges that leaves unexercised have named CPU tests (`gpu.h`, `Mutation`). A kernel's loops are bounded whatever its input holds, because production's watchdog cannot be assumed to free the GPU.

#### NVIDIA reads stale data behind sufficient barriers (#343)

A copy can read a buffer as it was before an earlier copy wrote it, although a barrier orders the two, on driver 615.71.10 (L4) and 570.211.01 (L40S), silently under validation. The cause inside the driver is not known. The device rule that answers it, and its evidence, are in `cpp/gpu/src/derive.cpp` (`computeSrc`) and `N2`'s plan.

- **A change to the Vulkan lowering lands only when the fixed window of generated graphs is clean on new memory on both driver branches (binding)**, while the second is reachable, with its cost measured before and after.
- One driver branch does not stand for a vendor. A wrong picture on one vendor is first compared with the conservative mode.

#### A cold start on Metal is the text step

Compiling the graph's 12 modules from Metal text takes about 5 s of a cold warm-up; from libraries made by Apple's offline tools the same warm takes 0.21 s, with equal bytes. Apple's own cache hides it until it is emptied or a new kernel text arrives. So the library route becomes Metal's default, in this order, none of it built (`N2`'s plan has the measurements):

1. `N2` turns the test-only library seam into the module's library source. **The bytes are checked before the load against the kernel's content hash, its flags and setting, and the compiler's identity (binding)**, because a stale library would otherwise load silently.
2. The shader toolchain writes the engine's libraries beside their text. `N6`'s builder writes a package kernel's as a blob with its binding. A package built on Linux carries text, which a Mac's daemon with the toolchain compiles once and keeps under the text's hash.
3. **The render preset fixes the library source, and a failed or mismatched load refuses by name and never falls back to text at run time (binding)**: same-host identity needs one compiler per preset.
4. The graph check keeps the text path as the standing byte oracle on the mini. Then the load is the default on Metal.

Vulkan has no text step and keeps the layer's cache and a threaded warm.

#### Pass and encoder boundaries

On Apple a second render pass on the same attachments costs 11.5 to 39% of a single pass's GPU time; on NVIDIA 0.4 to 2.6%. The rules that follow:

- **Adjacent render passes on the same attachments may be lowered as one rendering instance.** Not built: no frame has two such passes. It is built with the first form that does (`N2`'s plan has the proof).
- **The graph keeps such passes adjacent on every device class, and on a tile GPU no list boundary falls inside such a run.** On NVIDIA the plan may cut a run between lists for parallel recording. Where a run is cut is a function of the graph, the resolved preset and the device class only, and a cut changes no byte.
- **A native pass is for a foreign encoder only** (one of Apple's or a vendor's that the layer cannot record through). It is not a way to hand-write what the layer lowers.
- **Timestamp passes stay off a frame's path.**
- **Suspending a render pass at a list boundary and resuming it in the next list is reserved, not built.** It is built when a figure asks for it: one render pass whose recording takes about 1 ms or more on one thread, or frames in flight that need a boundary inside a pass. On Metal 4 the suspended form fails (`MTL4CommandQueueErrorDomain` error 1 in 12 of 12 runs, cause not found) and is not run there.

#### A recording's life cycle (binding; inherited by `N4`)

`gpu.h` states it ("Refusals and `Invalidated`", `Outcome`, `SegmentEvent`). What a caller builds on: a neighbour's failure is never the dependent's error, so a segment that depends on another recording's failure or stop is accepted, ends Invalidated with no error counted, and still delivers `onSegment` and `onDone` in serial order. The claim that the life cycle is right rests on an exhaustive check on the trace device against a model written from the public header, not on reading, so a change to it extends that check.

#### Waiting for memory (binding; the contract in full is `gpu.h`'s, "Room", "Stalls" and `Refusal`)

A frame's memory is admitted from a tree of budgets before it records. A refusal is a typed value: Wait, with a ticket for `Budget::whenRoom`; OwnEvent, naming the act the caller owes; or Never. What a caller must keep:

- It never repeats a refused admission without a ticket or the event, and its retry presents the lineage the refusal gave it.
- **What it needs all-or-nothing is one creation**, since two calls it unwinds together can answer its own wait. So a mesh's vertices and indices are one resident range with one pin.
- **A stall is reported and never resolved by the layer.** On `AHolderEnds` the caller ends at least one holder and never all, and does not readmit an ended frame before a survivor has been served. A growth refused with `done(false)` means "end this frame", not a refusal for size.
- A room waiter runs once, short and without blocking, on the thread whose call made the room.

The layer's proof is a model of closed worlds, with every rule's mutation caught by name; a change to a rule changes the model.

#### A lost device ends the process (binding on every backend and on the core)

At the first detection, on the detecting thread, the layer writes one reason line and ends the process: no exit handler, destructor, GPU teardown, callback or lock (`gpu.h`, "A lost device ends the process", with the detection sites and their death tests). *Why:* the root makes the daemon crash-only, and `NX7` has a job resumed by its client, so a process that survived a loss would be a second recovery path; two forms of in-process survival were built, and every read found new ways to break them. An in-process recovery returns only with a consumer, designed as a quiescence of the whole layer. On Metal a timeout is not a loss.

#### Rules of the Metal backend

- **Under Metal's validation a device takes a fresh command buffer for each list**, and pools them otherwise, because the validation layer faults on a reused one. So pooled reuse is the one exception to the rule that new GPU code meets validation first; the heap-churn test covers it.
- **Family limits.** The reference Macs are Apple7 and Apple8. Indirect mesh draws and address-driven acceleration-structure builds need Apple9, so every allocation keeps its (buffer, offset) recoverable beside its address.

#### One dispatch is kept short (binding on the plan for `apple_tile`, and on the battery)

An Apple GPU ends one long dispatch with a timeout: 6 of 20 runs at about 1 s, and a much longer one after about 0.1 s of GPU time. The same work cut into dispatches of 2 to 5 ms in one submission never failed, and cost nothing more. So the limit is on one dispatch, not on a submission, and is not a constant.

- **The plan cuts a pass, down to its finest unit, until no dispatch is estimated above a stated bound**: 8 ms by default, with a ceiling of 25 ms on the setting, both provisional. The bound also sets the grain at which an edit is let in.
- A finest unit above the bound is lowered, counted and reported, not refused; it is a finding to price or to cut finer. Above a hard ceiling per class, kept apart from the setting, it is refused by name (`registry.h`, `hard_dispatch_ns`).
- **A test holds a flight pending with a delivery hook, never with a long dispatch.** Nothing is measured above the bound without this document's writer's word.
- *Open:* on the L4 no such limit has been seen, and none is assumed absent. `N5`'s child `G` measures one for its deep tiles.

#### A native indexed draw (`N2`'s #515)

It stands beside vertex pull, selectable; the interface is in `gpu.h`. Index capability is declared when a range is allocated (`ResidentUsage`) and carried in the store's key (`NX9`); an index range may still be bound for a pulled read, so one mesh range serves both arms.

No default changes before a measured interleaved pair on each device class, on a smooth scene, a mixed one and a flat-shaded one (whose indices are the identity: the required negative case). On `W-3d` a CPU count reads 23.8 million vertex pulls where index reuse would read 8.0 to 8.5 million; no vertex-stage time has been measured. Cards stay non-indexed. The view's indexed arm is not cleared on Metal until the job `gpu-indexed` has passed on the mini, since that the index fetch counts at the vertex stage there is an assumption.

### 4.7 2D on the GPU

`N5` builds this section. [Its design](2026-12-22-c12-n5-2d-function-design.md) governs the function, the tile record and its key, reuse, strokes and outputs; spike A's findings ledger (sections 13 to 22) holds the evidence. What stays here is what other children build on, and why the form was chosen.

**Three levers**, in the order the evidence ranks them:

1. **A frame with no 3D is resolved straight to the output**, and where no cache write is wanted, straight into the encoder's planes, writing 1.5 to 4 bytes a pixel in place of 16 and a second pass. Every output pixel is written every frame, with untouched tiles taking the background as a constant fill in the same dispatch: a surface holds an older frame's pixels, and remembering them is the hidden history 4.5 forbids. When a job asks for the entity buffer the same kernel writes it as a second target (or a separate pass does), and a frame that does not ask pays nothing. The output format is chosen per backend with what the encoder accepts: fused straight to NV12 was the L4's fastest output and the mini's slowest fused one.
2. **Coverage is reused for every part of the frame whose geometry did not change.** A tile's coverage depends only on the draws that touch it and their order, so a tile no changed draw touches, before or after its move, keeps its coverage exactly, and a paint-only frame is the case where every tile is kept. The unit of reuse is a region of the frame and never a draw: conflation-free coverage needs the draws that meet there resolved together. A reuse key holds everything coverage depends on, including one "shows" bit per draw, because a draw whose float32 product of alpha and opacity is zero is dropped and shifts every later paint index.
3. **Coverage is computed by one integer function with a GPU executor and a CPU executor that give the same bytes** (the owner's ruling, section 9, item 5). Which one runs a frame is then a choice inside a byte-identity group (`B9`).

**The function.** An integer function on a 2⁻¹⁰ px grid (2⁻⁸ px moved pixels away from the exact image, 2⁻¹² px breaks the exact-float argument on 4K frames), with two rules for tiny floats. The 64-sample hybrid, no conflation at abutting edges, and `b_s` as point tests are kept. On the L4 a frame with 12,000 path points or more is built whole by the GPU executor and a lighter one takes the CPU executor's coverage, which is never slower than either alone on the films timed. On the Mac the CPU executor computes coverage and the GPU composites, because the composite is the one step dear on a core and cheap on a GPU.

**What lost.** *Today's production bytes kept, with strips built on the CPU*: level on the Mac, but on the L4 it leaves the GPU 80 to 89% idle on heavy frames, and it can never be one function on both backends' GPUs. *Production's function reproduced bit for bit on a GPU*: 2.3 times slower than the CPU strips on mathematics frames. *Hardware rasterisation with ordered blending*: exact and 2 to 15 times slower than the compute resolve. *Apple's tile memory*: 1.2 to 2.1 times slower than a plain compute pass. *Float coverage on Metal's GPU*: behind the CPU executor, with differences up to 159 codes, not diagnosed. *Fewer than 64 samples*: buys 3 to 9% (32) or bleeds at abutting edges (none).

**The resolve is the next place to work.** Once coverage is reused the resolve is the whole frame.

**What `C2` builds on.** Layers, clips, filters, gradients, images, blend modes and mattes are designed onto the 2D function, which has no strip buffer.

- *What does not change:* its front passes do not assume one target (a target is one more coordinate of the tile index); a clip is a binned path plus a per-pixel mask; a group is a target of its own with one fine level per nesting depth. Gradients and images are paints, so an animated gradient is a paint-only frame and keeps its coverage. An unchanged layer is recognised by its section hash and keeps its target.
- *What has to be lifted from the flat form:* the opaque cut becomes per target, and never applies below a blend that reads its backdrop; the per-pixel state gains a stack; `b_s` needs an accumulator per group depth, because a group of opacity `o` transmits `1 − o(1 − Π)`, which is not a product over draws; and a group's entry in the tile key carries its child target's keys as values.
- **A group carries its complex pixels' fragments into its parent**, never one colour per pixel, which brings seams back where its content shares an edge with a parent draw (`N5`'s design, "Groups and clips").
- *Cost, from `S1`'s prototype on the L4:* 51 layer targets add 0.9 / 3.2 ms at 1080p / 4K, and filters 3.1 / 4.0 ms.

### 4.8 3D

Resident meshes, materials and textures; draws driven from GPU-side lists; the fastest exact transparency per backend as `S3` found it (a compute-resolved A-buffer on Vulkan, fragment lists in tile memory on Apple); expression surfaces from `K8`'s kernels. A still 3D view under a moving overlay is rendered once. `C5` has not been dispatched, so most of Tier 1 is yet to be designed, and it is designed on this layer from the start.

**The transparency resolve is bounded by the work the GPU finds, not by an estimate made on the CPU** (binding). Every CPU-side estimate tried met a counterexample, and walking a pixel's list again for each page of eight fragments costs up to ⌈n/8⌉ walks per sample. So a shallow path has a fixed cost per pixel whatever the lists hold, and a tail takes the longer lists: pixels are routed by their actual list length, read on the GPU after the fill, and a pixel's fragments are ordered once per sample (`shaders/view3d/shallow.slang`, `tail_*.slang`). What a change to it, or another transparency form, keeps:

- **The ordering is made parallel, never the blend**: the order by depth, then draw and sub-element, then packed colour; one representative per coincident depth and key; the exact serial front-to-back recurrence and the front id; the four-sample combine in its present order. There is no tree blend and no early exit on alpha, and atomic ticket order places independent pixels only (`B8`).
- **On `apple_tile` every dispatch of it is bounded**, sized from the bound `N3` passes into sizing, and the cost charged to a band is its largest page's, never a mean and never zero for an empty band.
- **A list over the 4,096-link guard stays a terminal failure by name.** Any other refusal stays only for what no cut can cure. An overflow writes defined outputs, condemns the step before publication, and the frame replays from the first failed step.
- Its tests stress many draws, many sheets of one mesh, an offscreen outlier, page ties, and an overflow whose replay keeps its prefix.

*Advisory:* retaining the view alone leaves most of a moving overlay's cost ([the motion findings](../ledgers/2026-12-13-c12-motion-findings.md)). Compare an ordered composite over one backdrop with sparse overlay storage, even when picking requires a fresh view each frame. When the geometry moves, generating and resolving the views dominates.

### 4.9 Output

- **Colour conversion is on the GPU, with a hand-off to the hardware encoder and no copy.** A frame bound for a hardware encoder never crosses to the CPU: the copy costs about 0.5 ms at 1080p and 2.4 to 4 ms at 4K on the L4 and bounds every delivered row there. The output is written in device memory in the encoder's own format, and only consumers that need bytes on the CPU (a cache write, a software encoder, a contact sheet) pay the copy.
- **Bytes read back are consumed in place, off the completion thread (binding).** By default a readback's span is valid only until the completion hook that read it returns. A hook may instead take a hold on the slot: it stays mapped, unreused and charged to its frame's budget until the hold is dropped, from any thread. A hold charges the whole chunk it keeps from reuse (about 33 MiB for a 4K frame), and dropping it credits and wakes as a range's release does.
- **Whether a pass writes read-back memory directly or through device memory and a copy is a schedule choice** (advisory until the output port's own figures exist). On the L4 a 4K RGBA32F frame written as one band took 156.7 ms directly and 17.6 ms staged; in 7-row bands, 14.9 and 16.0 ms. The bytes are the same, so the choice sits with the band height in the lowering, per device class, chosen on total frame time through the real sink.
- **Several chunks encode at once where the hardware has more than one engine to give**, each a closed GOP, joined by stream copy. On the L4 at 1080p two sessions give 1,965 fps against 1,004 for one at the same quality; at 4K one session at the fastest preset already uses both engines. The mini has one video engine shared by HEVC and H.264, and a second session gives nothing. Software encoders take the cores the frame workers need.
- **Identical frames are not encoded.** A run of equal keys becomes one coded picture followed by constructed repeat pictures, inserted after the encoder, at a constant frame rate. It is exact, costs no rate or quality on NVENC, and survives joining chunks by stream copy. On the owner's content 59.9% of frames are distinct pictures, so the encoder's effective rate rises 1.67 times. **On by default for HEVC once it is built** (the owner), and off for AV1, whose times come out wrong in NVIDIA's own parser ([the decoder ledger](../ledgers/2026-12-22-c7-repeat-pictures-decoders.md)). No player, phone or upload is checked. The frame loop's team builds it with `N4`'s hardware sinks; the row is `C7`'s.
- **The mini's encoder has a fast mode and a second engine.** Speed priority doubles HEVC (102 fps at 4K against 52; 369 at 1080p against 198); at quality 0.9 it restores the mathematics figure. The ProRes engine is separate, runs beside HEVC and takes 430 fps at 4K, at 202 Mb/s on mathematics and 1.8 Gb/s on illustration, which makes it a mezzanine and not a master. The default is section 9's item 4 and `B18`.
- **The encoder's ring bounds the frames in flight on a Mac.** VideoToolbox held at most 9 surfaces (11 with reordering) and releases them in submission order. The figure is in no header, so the layer reads no constant, and the bound is whatever the session's pool hands out. NVENC took 600 inputs a session with no limit.
- **The frame cache stores a frame only when rendering it again would cost more than storing and reloading it, and loads one only where loading is measured cheaper than drawing.** On `vertex_form` at 1080p an edit took 1.785 s drawing every frame and 2.807 s loading its 391 unchanged ones; `C11`'s sweep on an illustration shot gained 11% at 720p and lost 21% at 2160p, so a figure taken at one size does not scale to another.
  - A job's setting, `auto | always | never` (`never` is `--no-cache`), `auto` the default. It changes no rendered byte, so it is outside the frame key and the render key. `auto` decides per kind and size of frame from what the frame loop measured on that host, never from `N3`'s cost rows, which are upper envelopes; a kind nobody measured is neither written nor loaded. The loop's plan has the form.
  - Incremental render keeps its property at `C7`'s level: under unchanged encoder settings only chunks holding a changed render key are encoded again, and a dirty chunk's unchanged frames are drawn again or loaded, whichever costs less.
- Decoded video (media-in) would enter by the same hand-off in the other direction. The root defers zero-copy video input to `P2`, and nothing here builds it.

### 4.10 Consumers on the CPU

Lint, layout dumps, picking and review tools read evaluated scenes today (`g1`). `EvaluatedScene(t)` stays as a query, evaluated on demand and off the render path. The reference harness's closed-form fixtures are hand-built snapshots today (a snapshot, a preset and a binary64 expectation, with no package). They stay hand-built snapshots in `K4`'s registry and enter the new path through a bridge `N1` ships (snapshot bytes to a frame description, every draw a resident record, with no package and no evaluator), so the harness stays independent of the evaluator it judges and `K4`'s contract does not change. `N1` also ships the builder for descriptions written by hand.

### 4.11 Shaders as package resources

A package carries its own shaders, and authors write **raw Slang as the main route** (the owner's ruling, over traced Python first). A checker comes with it, in the five parts below.

Engine shaders are compiled from Slang when the engine is built. One kind of GPU code already comes from a package: an `ExprIR` graph, from which the engine emits a kernel as SPIR-V words and Metal text at run time, with no compiler front end. Under 4.6 a kernel takes a parameter block and table indices, so a shader from any origin plugs in the same way.

- **One source type, three origins.** Pipeline creation takes code bytes (SPIR-V and Metal) plus the entry point's declared interface. Engine-built shaders, emitted kernels and package blobs are the same thing to the layer. Pipelines are cached on disk by content hash and warmed when a package opens.
- **Compiled at build, never on a render node.** The build job compiles a package shader for every native target by running the pinned Slang compiler as a separate process, and stores each result as a hash-addressed resource, so the package stays closed and renders on a machine of the other backend. The daemon links no compiler front end, and the Python builder's output stays Composition IR (root `I5`). The package carries the shader's Slang source as a resource too: its hash is what the frame key takes (4.12). The front end costs about 23 ms a module warm and about 200 ms for the first in a process (`S5`), paid only when a shader's source changed.
- **The Metal route is the pinned compiler's own Metal target.** The root's designated fallback (Slang to SPIR-V to SPIRV-Cross) is not shown to carry shaders that use pointers. `N2`'s battery checks it once, and `X6`'s first version names the fallback only for what it is shown to carry.
- **Fixed extension points, each a Slang interface**: a 2D paint, a 2D layer filter, a 3D material, a post effect. 4.12's table places them by stage and adds two more, a data node (stage 1) and the pointwise look hook inside the composite; section 14 says which child adds which. The engine publishes the interfaces in a Slang module that authors import, with its colour, noise and distance-field library. An author's type implements the interface, and the engine's wrapper entry point is generic over it. Tier 1 treats built-in, generated (MaterialX in Phase 2) and package materials alike through the same interface.
- **Two compiled forms of a pointwise extension (a paint, a pointwise post effect), with identical bits.** *Separate:* the author's type in its own kernel, writing a product the engine's pass reads. Its blob depends on nothing in the engine, so it renders on any engine build. *Specialised:* the engine's own pass compiled over the author's type, so the paint is evaluated inside the fused output only where a draw covers the pixel. The specialised form costs 0 to 20% of a fused frame's GPU time, the separate one 16% on the L4 and 128% on the mini (spike B). The build stores both. The daemon uses the specialised blob when it was compiled against its own engine build and the separate blob otherwise, so a package built by another engine build renders the same pixels, slower, until it is rebuilt. The separate form is also the specialised form's standing oracle.
- A filter reads a neighbourhood, so it is a separate kernel by nature. A 3D material's form is Tier 1's to choose (`C5`).
- **Appearance only.** A package shader decides pixels; as a data node (stage 1) it may also produce instance data and textures. Instance data is a data texture read as a table, with a count its parameters give and the GPU never decides. Geometry, layout and anything the key's contract or the layout lint reasons about stay in `ExprIR`, which has derivatives and interval bounds; Slang has no interval evaluator.
- **What a package kernel is given.** Its parameter block is at most 80 bytes with its texture and sampler handles: a draw or dispatch has one pushed block of 128 bytes (`NX3`), and the engine's wrapper keeps 48. A larger set of values rides in a texture. Textures are declared by being fields of the block, and the scene binds each to a package resource, which enters the node's hash by its content hash, or to another node's output, which enters by that node's hash; a handle is never hashed. Its identity condition and its reach are `ExprIR` expressions over its parameters, evaluated by the daemon, which runs no Slang on the CPU.
- **Traced Python remains** what it is today (an `Expr` lowered through the emitter), for expressions that need the CPU evaluator's guarantees.

**A kernel may be repeated** (the owner's ruling, section 9, item 8). An algorithm whose pass count follows its parameters or its output's size (jump flooding, a downsample chain, a parallel reduction, a relaxation) is one node whose kernel runs `k` times, each pass reading the pass before it. An author's kernel could not do this otherwise, being one pass a node, and a loop unrolled in Python cannot follow the output size, which the builder does not know. What is fixed:

- `k` is an `ExprIR` expression over the node's parameters and its product's extent, with a stated maximum, evaluated by the daemon when the plan is made. The expression enters the node's hash. Its value is a derived shape value: part of the plan's memo key, absent from the node's hash. So the preset stays out of the frame key, and a plan is one entry for each distinct `k`, its passes written out.
- The kernel is given the pass index and `k`, and one of its texture fields is bound to the previous pass (the first pass reads what the scene binds there). A pass's extent may be an expression of the pass index and the product's extent, which is what a chain of halvings needs.
- Only the last pass's output is the node's product. The passes between are scratch, alternate between two textures where their extents allow, and are never keyed, published or read by another node. A repeated filter's reach is declared for the whole node, as an expression that may use `k`.
- A kernel may declare that it is done. The passes after that one are the identity by definition, so the product's bits are those of running all `k`, and the engine may skip them on the GPU by an indirect dispatch with no read back to the CPU. The maximum is always stated, so the checker's bound and the probe's cost per pass hold.
- A repeated kernel is a separate kernel by nature and has no specialised form. Its wrapper block is its own: the same 32 plain bytes as every wrapper, then the pass index and `k` (4 bytes each) and one 8-byte address (the count a done kernel writes for the next pass; zero when it declares none), then the author's values, then the two handles. So its values are at most 64 bytes with its previous-pass handle, where every other package kernel keeps its 80 and gains no instruction.

**The checker.** Each part covers something that cannot be seen in a frame at all: a read outside what was declared, a value that goes wrong only on the other backend or at a parameter value no rendered frame used, a hang, a reach larger than declared. That is the root's second ground for a mechanical check. None judges how a result looks, and none is a sandbox.

1. **Conformance is a compile error.** A type that does not implement its extension point's interface fails in the builder with file and line.
2. **The shader reads only what it declared (binding).** It receives its parameter values, its declared textures and the pixel position; never a pointer into engine memory. The build scans the compiled SPIR-V against an allowlist of capabilities and storage classes and refuses anything else. Without this the frame key could be silently wrong, since the key covers the shader's source hash, its parameters and its textures, and nothing else.
3. **A CPU reference run.** The pinned Slang (`2026.23.1`) compiles the same source to a CPU library. The checker samples the shader over its parameter ranges and reports NaN, infinity, and colour or alpha outside the contract (premultiplied in [0, 1]). It compares the CPU result with each backend's GPU result and reports where they disagree beyond a threshold, the class `K6` recorded for engine shaders (`tan`, `atan2`, no `precise` on Metal). The CPU build can run under sanitizers for out-of-bounds and uninitialised reads.
4. **A probe on first use.** The first time the daemon sees a shader hash, it runs it on a small target under a short watchdog, before any full frame, and records milliseconds per megapixel on that machine. Lint reports the cost. A shader that hangs fails at 64×64 instead of stalling a 4K frame on the machine that drives the owner's display. A loop without a constant bound is a warning.
5. **A filter declares its reach (binding).** A filter that moves or spreads pixels states how far, as an expression of its parameters. Tile culling, the fused output and the layout lint use it; the probe verifies it with a marker. A wrong reach would break tiled rendering, not only lint.

### 4.12 The frame is a graph of typed products

The old frame is a fixed sequence written in one function, so anything new (a filter, a denoiser, a second view, a user kernel) has no place to go except a new branch in it.

**Two graphs, kept apart (`B9`).** One graph carrying both the key and the execution would put engine bookkeeping into the key: the number of transparency bands doubles when a pool overflows, so it depends on memory history.

- **The logical product graph** is built from the frame description alone. A node is an operation with a meaning (a layer, a filter, the 3D view, a composite), and an edge is a typed product. It carries the types, the key and what may be reused. Bands, splits at a size limit, how shutter steps are collapsed and what is fused are not in it.
- **The execution plan** is lowered from the logical graph as a function of its shape, the resolved preset and the device class, and of nothing else: not of what is cached, not of which frames share a pack. The shape includes the outputs a job asked for (the picture, the entity buffer, a cache write, the kind of sink), which are roots of the logical graph; one output's bytes never depend on which others were asked for. It also includes each node's frame as an offset from the host frame, and which ports are asked for ids.
- 4.6 derives barriers from the plan's instantiation (`NX4`): the plan with repetitions expanded and each reused product read instead of produced. So a hit and a miss have one plan and two instantiations.

**What can change speed and never bytes is outside that rule, on one condition: a standing sweep or compare mode shows the bytes equal.** Four such things exist:

1. Which of several executors held to byte identity runs a node (which worker thread; the CPU or the GPU executor of one 2D function).
2. A capacity learned from earlier frames. A count the frame itself gives is preferred; the alternative is an overflow and a retry on every heavy frame.
3. For kept 2D coverage, which pinned frame serves as the reference and whether a frame writes records. The 2D section is one node with several forms held to byte identity, not a chain with a memoised coverage product inside it, so fusion's first condition is not what governs it.
4. Whether the frame that produces a reusable product publishes it to the store or keeps it to itself, which is the scheduler's choice. An unpublished product is frame-local and is never a hit. Without this choice every frame's 3D view would be allocated from the shared budget and produced in a unit of its own, for nothing under a moving camera. The reuse arm of `graph-check` compares a reader's bytes with the product read, published, kept and fused, and kept and unfused (not built yet: `N3`'s `M3` part 2, section 14).

**The key is the logical graph's Merkle hash.** A node's hash is its kind, its parameter values and its inputs' hashes; for a package kernel, the hash of its source. Compiled code and the engine build stay in the render epoch, so a frame key is the same on both backends. The preset enters at lowering, so it stays in the render key and out of the frame key. A node at its identity (a blur of radius 0, an identity grade) is left out of the graph, and a package kernel declares its identity condition or is always present. Otherwise animating a filter late in a scene would re-key every earlier frame.

**Product types.** A type has four parts:

| Part | Values |
|---|---|
| Domain | data (a field, a table, instance data, depth, ids, motion) · scene-linear radiance · display-linear · sRGB-encoded · the **backdrop triple** `(O, W, S)`, which is mixed: `O` is display-referred colour that never passes the view transform, `S` is weighted scene-linear radiance, `W` their weight (root `I4`: `B = O + W·TM(S/W)`) |
| Structure | per 3D sample · per pixel per shutter step · per pixel |
| Coverage | the coverage that travels with the colour: `(o, a)` per sample, `W` in the triple, `(ô, a, b_s)` for an overlay |
| Raster | the view, the pixel grid and extent, and the sample pattern. A half-resolution buffer, an offscreen layer, a second view and a sheet cell are different types; `b_s` ties an overlay's pattern to one view's 3D sample positions |

A product also has a form, which is how it is stored. Forms are the execution plan's and enter no frame key, while the stored form and its split limit enter the product's key, so a store never serves another layout; a kernel rounds with its form's own function before it stores, so that a store is exact on every device (a half-float store's rounding is otherwise the device's, root `I6`) and a fused kernel can apply the same function.

**Conversions.** `I4`'s rules are the only conversions between domains, each done by one engine node: ingest of a tagged source (an image, a video frame) into the working encoding; the view transform, once per class of steps, inside the composite; sRGB encode and decode in the overlay composite, with linear-light blending as a per-group option; averaging over samples and steps in display-linear only; the output encode; and render-to-texture, by which a 2D layer or a nested view becomes a texture that a material reads (`I4`'s footprint-matched Tier 0 texture for in-world 2D). A node declares its types and a graph that does not type-check does not build.

Types cannot check what a raw Slang kernel does inside. Where `I4` constrains the inside of a node, the node's form is restricted instead (stage 3 below).

**Insertion points.**

| Stage | Product | What goes here | Status |
|---|---|---|---|
| 1. Data | data | user compute nodes: a field, a generated texture, instance data | fixed now |
| 2. Sample | scene-linear, per 3D sample | materials; in-world 2D | signature with `C5` |
| 3. Scene | the backdrop triple | Phase 2's denoiser; bloom, glare, fog | named, not fixed (below) |
| 5. Layer | sRGB-encoded with coverage | 2D paints and layer filters | named, not fixed: `C2` has not designed blend modes, mattes or backdrop filters, and an unfiltered layer is not a product at all, since it clips per sample |
| 6. Frame | display-linear, per pixel | effects over everything (grain, a whole-frame grade, lens effects) | fixed now |
| 7. Output | encoded | conversion and hand-off | fixed now |

There is no stage 4. Classes of shutter steps are per-pixel runs that the composite streams with one open accumulator, so a per-class picture is ragged and depends on the overlay, and no spatial filter can run there. In its place there is a **pointwise look hook** inside the composite, after the view transform.

**Stage 3 is restricted in form, and its algebra is not yet defined.**

- So that light cannot move without its coverage, a stage 3 node does not write the triple freely. A *spreading* effect supplies weights only, and the engine applies them identically to `O`, `W` and `S`. A *radiance* effect supplies a pointwise map on `L = S/W`. Effects compose from these two and a sum. The checker's CPU reference run gains a property test for it.
- `I4` fixes bloom's result in two cases only (over the bare background and over an opaque wall). It gives no rule for a translucent pixel, or for display-referred in-world content in front of the glow. That algebra has to be written before this stage's signature can bind.
- **A filtered pixel loses the inside-pixel correlation.** `I4` keeps an overlay's edge correlated with the 3D samples inside a pixel. A denoiser, bloom or a depth-of-field post returns one value per pixel, so at every pixel it touches the overlay composites over a resolved pixel and a pale fringe can return. A path tracer has no fixed sample positions at all. The owner has allowed that for motion blur alone (root `I4`); for a denoiser, bloom or depth of field the question is open (section 9, item 6a).
- **The denoiser against the shutter.** Denoising per step, pooled only when the whole frame has one class, is unsound: a label fading anywhere would switch the whole frame's noise for the length of the fade. The recommendation: the shutter-accumulated product is the definition, and the denoiser runs once per frame, independent of the overlay. At the rare pixels with more than one class, each class's radiance is scaled by the ratio of denoised to noisy accumulated radiance (or the denoiser's weights are applied to every step's triple). A path tracer, which samples time per ray, then needs no per-step products. This needs Phase 2's confirmation on real frames.

**Reads of other frames.**

- A node may read products of other frames at stated offsets (a temporal denoiser's window, optical-flow retiming). Each product is a pure function of its own frame, so the frame stays a pure function of `(package, t, settings)`, and its key includes the hashes it reads. A shard renders or fetches the neighbours its window needs.
- A port that reads another frame's product names that frame's node, which the reading frame's graph holds, built at that frame's values with its ancestors. Reading another frame is then reuse by hash, and an instance never depends on another frame's instance. (Having the scheduler admit the neighbour's producer from that frame's own instance lost: a second dependency mechanism, and a shard that is not self-sufficient.) Nodes of equal hash are one node, so a still scene collapses its window.
- *The cost is real:* one edited 3D frame denoises `2k+1` frames again, which need the noisy inputs of `4k+1`. So products get a disk cache under the same cost rule as frames (4.9), keyed by the product's key: the node's hash, its port, the preset key, the epoch, the stored layout and, for a partial frame, the sample range. The stored layout is the form and tuning's limit; a part count learned at run time is in no key, and a stored product carries the split it was published at. Phase 1 defines that key and builds no such cache.
- A preview preset lowers temporal nodes to a window of 0, as a stated difference from the master.

**A node never reads its own earlier output** (root `I3`; section 9, item 9). A simulation whose state is a texture is reserved for Phase 2 as a **baked recurrence**: `state(n) = f(state(n-1), the node's values at step n)` is produced in order by a job of the daemon and stored, every step or as checkpoints with replay between them, and a frame reads the state at its step as it reads any stored product. Two things are fixed now, so that it is added beside what exists:

- *The key.* A chained node's hash is taken over its kernel, its values at step `n` and its predecessor's node hash, a running hash along the steps, and its product's key is formed from that hash as any product's. The predecessor enters as a hash-typed parameter and not as an input, so no preset, epoch or stored layout reaches the frame key. The reading frame's graph holds the one node it reads and none of its predecessors along the chain, which are reached through the store alone. Only the daemon's job produces such a node, so an instance refuses by name any answer for it but to read it.
- *The binding.* A kernel's texture field may be bound to the node's own previous step, valid only inside a baked recurrence and refused anywhere else.

What it will cost when built: a seek replays from the nearest checkpoint; the chain is produced in order while everything that reads it stays parallel; a state's bits are per device class; and it needs the product disk cache. `N4`'s resolver is written so that one more answer, to advance from a stored predecessor, can be added beside its three.

**Randomness (`B19`).** A stochastic node's seed is a function of the node's hash, never of the frame index. A still scene then path-traces to identical frames and is rendered once. A package kernel receives it as its wrapper's `seed`: the first four bytes of its node's hash, little-endian, the same value whether the kernel runs as a separate pass or fused into a specialised one, and independent of the preset, so two presets of one frame carry the same grain. A kernel has no other source of variation. Grain that should move takes time as a declared input, and then every frame is unique: a time-varying node at stage 6 ends identical-frame skipping at the encoder, and reuse survives only upstream of it.

**Reach and ids.** A node that moves or spreads pixels declares how far (4.11), and what it does to the entity-id buffer (`X4`): `keep` (ids pass through unchanged, read where the geometry is: a blur, a glow, a shadow) or `remap` (it supplies the inverse of its coordinate map and the engine fetches the nearest id: a warp, a displacement, a placed view). A package kernel is `keep` only, until `N6` gives a filter a signature for its inverse map. An ids product is frame-local and never read from the store, since entity ids renumber with the package, and a node asked for ids is produced in that frame.

**Reuse.** A logical node's product is reused when its hash is equal. Static-view reuse, coverage reuse on a paint-only change, an unchanged layer, equal shutter steps and a run of identical frames are this one rule, under the shared derived ownership of 4.6. The 3D view is one node across a frame's steps when nothing 3D varies inside the shutter and one per step otherwise; two equal steps of a varying view are not found, since `N1` hashes the 3D section once.

**Fusion, with four conditions (`B10`).** The plan may lower a chain to one kernel, chosen among fused forms built when the engine is built, or, for a pointwise package kernel's specialised form, when the package is built. The daemon composes none at run time, since it links no compiler front end.

1. **An elided product has one read, is no root and is reached through no port with an offset.** The plan fixes both lowerings of every fused match. Where the chain crosses a product of a reusable kind, the instance takes one by the resolver's answer: the product is materialised whenever the answer is to read it, or to produce and publish it, and the chain is fused only where the answer is to produce and keep it. A hit then cuts a chain that a kept miss fuses, and the two give the same bits because conditions 2 to 4 make the fused chain equal the unfused one. So every fused form across a reusable product is in the gate's reuse arm on every device class that has it. *The simpler rule, never to fuse across a product that can be memoised, lost:* the 2D section's kind is reusable, so under it no frame would reach 4.7's first lever.
2. **A fused kernel applies each elided product's storage rounding** (`Y5` is binary16 today).
3. **An unfused mode is the standing oracle**, held to bit identity per device.
4. **Contraction is pinned off at build time wherever identity between the two forms is claimed.** As emitted, both GPUs fuse `a*b+c` (issue #261). `#pragma METAL fp contract(off)` on Metal and `NoContraction` on every SPIR-V float operation give one rounding per operation, and cost nothing measurable.

[The streamed composition amendment](2026-12-13-c12-streamed-composition-design.md) adds to these (`B10`, `NX6`): a same-frame list may link a chain only at one effective step, not for a held input broadcast over a longer shutter. Private scratch lifetimes are lowered to explicit slot reuse before dependency derivation; different slots are never bound to overlapping memory. `N4` and `N5` compare the stored and streamed paths, including memory and actual sink delivery, on both native backends as specified there.

**What generality costs.** A frame with nothing inserted lowers to the fused pipeline. A package kernel as a separate kernel breaks the chain and brings an intermediate back, so a pointwise one is specialised where the blob matches the engine build (4.11). A filter still materialises its input.

**What is fixed now, and what waits.**

- *Fixed on approval*, by the root contract each belongs to. The contracts `X1`–`X6` are published at Phase 1's close as a first version and versioned from then, not frozen: a later phase may replace a contract's forms on measured evidence with a migration. Two guarantees carry across every version: nothing already paid for is bought again or marked stale, and an existing scene keeps building, with any change to what it renders named and approved by the owner.
  - `X4` (frame keys): the logical graph's Merkle hash; the preset in the render key and out of the frame key; identity nodes left out.
  - `X3` and `X4` (stateless random access): reads of other frames and the seed rule.
  - `X5` (resolve): the domains, the raster part, the conversion list and stage 3's restricted form.
  - `X1` and `X6` (closed package; shader compilation): package kernels and their extension points, stages 1, 6 and 7.
  - That every engine pass is written as a node, and the two graphs with what each carries, are the engine's structure and belong to no contract.
- *Not needed for `X5`'s first version to be true:* Phase 1 builds no spatial filter, denoiser or path tracer, so the inside-pixel correlation holds wherever Phase 1 renders. The triple's general algebra is stated as open to Phase 2.
- *Named, to be fixed by their owners:* stage 2 with `C5`; stage 3 with Phase 2; stage 5 with `C2`; nested views; pixel-moving nodes and the id buffer.

**Regions and bands** (advisory for `N3`, `N4` and `N5`). Bands are what carry the time: a chain taken band by band, with the filter's halo, ran 1.3 to 3.9 times faster than the whole frame at 1440p and 4K on the L4. `N3`'s runs of regional nodes (`L8`) and its reader's region grant are built on these rules, which a further form keeps:

- A region is a union of half-open rectangles of integer output pixels anchored at (0,0), a coordinate convention and not a tile size. Inputs are expanded by the declared reach before clipping to the true frame, and each destination pixel is written exactly once.
- A region choice enters no key and changes no byte and no ID (`B9`, `B12`): the lowering with every stage whole is the standing oracle, and a control that shrinks a region below the true influence fails. Unknown influence or reach makes the affected stage full, never empty.
- A product standing alone is never partly written. Reductions, sorts, bump pools and judged points stay whole, or report under a capacity id of their own, since a demand measured over a region would teach the capacity table a figure a whole frame overflows.
- *For `N4` and `N5` to settle:* logical cells of 16 by 16 (which fit the 2D function's grid and divide Metal's tile sizes); an unchanged backdrop and an unchanged final composition kept as two predicates; `N5` may supply conservative spans of overlay change over all ordered steps, and without them the whole differing overlay is composited. Shutter step zero always initialises IDs, and what is kept is kept inside the frame and is not a cache hit.

### 4.13 What Phase 2 needs from this design

Phase 2 adds hardware ray query, a wavefront path tracer, volumes and imported production assets (root `P2`). None of it is built now. These are rules in the layer's definition and one sentence in the material signature; no package contract changes, and no streaming, tracing or checkpoint machinery is built in Phase 1.

**Acceleration structures fit, and are named now.** A bottom-level structure of a constant mesh is built once by a GPU pass and immutable after it, so it is *shared derived* memory (4.6), keyed by the mesh's hash and the build settings. A top-level structure is frame-local (per shutter step), or shared derived when no instance moved. A deforming mesh's structure is frame-local. A structure is reached by an index in the global table like a texture, and a build is a pass that declares its inputs, output and scratch. Two rules are Phase 2's to prove: the structure's internal layout may differ from build to build, so a hit is chosen by a total rule (nearest, ties by primitive id), and any accumulation over unordered hits is order-insensitive.

*Motion (advisory).* The baseline for a path tracer is a ray's time drawn from a fixed set of steps the preset names, each with its own structure. It keeps a ray inside one shutter step, and so inside one overlay class, and it is what shipping GPU renderers do when they accumulate sub-frames. Ray query in compute has no motion on either API: on Vulkan it exists only in one vendor's extension of the ray-tracing pipeline, and on Metal with the intersector object and not with intersection queries (from Apple's documentation, not verified here). Candidates to measure against the baseline when the tracer is built: swept bounds with the layer's own intersection test, the intersector form on Metal, the pipeline form on Vulkan.

**Ray query in compute kernels, not ray-tracing pipelines.** A wavefront tracer is compute kernels over lists of rays, the same on both APIs, and it can stop and continue between iterations. A ray-tracing pipeline has a different shape on each API and would be a second way to call a material. Nothing is reserved for it.

**A material (and only a material: 2D coverage and anti-aliasing are the 2D function's own) is a function of a surface-point record with an explicit footprint (`B14`)**: position, normal, texture coordinates and their derivatives passed in, never a fragment shader's implicit derivatives or raster-only inputs. Then the same package material is called from Tier 1's fragment stage and from a wavefront shading kernel, and Phase 1 packages path-trace without being rebuilt. This binds stage 2's signature (4.12, with `C5`) and the material extension point.

What that leaves open (advisory until `C5` writes the signature, and settled there before any package material ships):

- *What a material returns.* The function cannot return radiance from its own loop over lights: a path tracer has to evaluate the scattering for a pair of directions, sample a direction and know its density. So it returns a description of scattering and emission (a parameter record of a fixed model, or lobes) that the engine evaluates, and Tier 1 loops its lights over the same description.
- *A stylised look that is a function of the light arriving* (a ramp over the lit term) is not a description of scattering. It is either a closure of its own that only direct lighting evaluates or a hook after the engine's lighting, and what it means under a path tracer is stated.
- *A point that is not on a surface* needs a record of its own class: a hair or curve has a tangent and no normal; a point in a medium returns extinction, albedo, a phase function and emission; skin scatters light out at another point. The rule is read as an explicit-footprint record per class of primitive, of which the surface is the first.

**A frame may span many submissions (`B12`; binding on the frame pipeline and the scheduler).** A path-traced frame takes seconds to minutes. So:

- A frame is a sequence of bounded submissions (sample passes, wavefront iterations), each sized to a time budget of the plan. The bound is on one dispatch as well (4.6): a sample pass or an iteration is cut by region or by sample count until no dispatch is estimated above the plan's bound, and that cut belongs to the fixed order below, so it never changes bits.
- A frame's state between submissions is frame-local memory that outlives a serial. The frame's completion is an event of the plan; a serial completes a submission.
- **The split never changes bits.** Sample `s` takes its seed from the node's hash and `s`. The accumulation is defined as a fixed order over sample indices in passes whose size the preset fixes, so pausing, resuming, and dividing passes between devices or shards give the same sum. The stopping rule (a sample count, or an error bound computed from the samples) is in the preset and never in wall time, because the render key does not depend on how a frame was submitted.
- **A partial frame is a product.** The accumulated product after `k` passes is cached under the product's key, whose last part is the sample range, so a crash or a preemption costs at most the passes since the last save.
- Time parallelism degenerates as it should: one frame in flight when one frame fills the GPU.

**Resident means hash-addressed and reached through the table, not "wholly in GPU memory"** (`B6`, `B13`, `B20`).

- *Indirection.* Long-lived data refers to a resource by table index only. A GPU address appears only in per-frame data that the plan writes. So a resource can be moved, evicted, reloaded or partly present without touching anything that refers to it. Phase 1 needs the whole-resource form anyway, since resident memory has a budget and is evicted under it (4.2).
- *Parts are addressable in the package, and this needs no new hash.* A package resource's address is the BLAKE3-256 of its bytes, and BLAKE3 is already a tree hash over 1 KiB chunks, so any byte range can be fetched and verified against the existing address. What partial loading needs is layout, and of Phase 2's new resource kinds only: each separately loadable part (a texture tile per level, a mesh cluster, a volume brick) is a contiguous byte range, with an index of the ranges. No existing address or frame key changes, and the same bytes never get a second address. An external blob is different: its digest is SHA-256 of the whole content, so a large one that must be read in parts takes a new digest algorithm under the tag that exists for this (`BlobHashAlgorithm`), when needed and through the Phase 1 design session.
- *What a frame reads is a function of the frame alone.* An interactive engine that streams draws with whatever is loaded. Here that would make a frame's bits depend on load timing, which section 3 forbids. So the level or cluster a frame uses is a function of its view and values. A part that is not in memory makes the frame wait or continue after a load, and never makes it render differently. The property is testable: any memory budget, the same bytes.
- *What this does not solve.* Geometry larger than memory under ray tracing is a research item of Phase 2 or 4. Whether partial textures use the APIs' sparse textures or a page table read in the shader is decided at Phase 2. Neither is precluded.

**What a relight may keep** (advisory, from [the edit-reuse findings](../ledgers/2026-12-14-c12-edit-reuse.md); a CPU model of Tier 1 with its real shading). Keep scene-linear lighting separable until the nonlinear operations. A light edit may reuse visibility only for transport whose hit set, order and coverage are independent of that edit, and colour-dependent ties are preserved until fresh shading. For one fixed direction on uniform materials, keeping the BRDF and the cosine apart preserved the order of multiplication and matched fresh shading at every sample, while scaling a combined unit response changed packed samples. Neither result licenses an approximate reconstruction, or the reuse of visibility under changing shadows or indirect transport.

**Kept forms, tried on the native devices** (advisory; none is a default until a paired delivery of a first file and its edit pays for the capture, the memory and the misses). *Picture:* the exact linear composite kept under its product key, so a change of output conversion alone, or a renumbering of entities, redraws no picture. *Relight:* for one held pose of translucent meshes under direct lighting, every contender's coverage, depth, identity and geometry kept, and shading, colour-dependent ties and the resolve done again. *Factors:* the relight form for one light direction, with the BRDF and the cosine kept apart. Whatever form is taken, a hit is identical to a fresh draw on that device, picks and ties included, and the kept bytes are shared derived products under `N4`'s resolver.

**A wider sample pattern keeps coverage and radiance paired at every point** (advisory). Two shutter steps can have equal overlay colour and equal coverage on the first four points while two other points swap; merging them on equal colour gave code 89 where 74 is right. So for a pattern wider than four points the test that steps share an overlay state compares every point's coverage before radiance is pooled, and a mask is reused only for a packet of the same full pattern.

### 4.14 Both sides of a speed–quality trade-off stay selectable

Speed and visual quality are co-primary at the root: neither is given up silently for the other, and where a real trade-off exists both sides stay available as options. Each item below names the mechanism the other side hangs on and who takes it. A last-bit difference no viewer can see (the snap grid, the composite's last bit) is not a quality trade-off and is not in this list.

1. **The hardware encoders' setting is a job's option** (`B18`; section 9, item 10), with today's values as every job's default. On the mini, speed priority costs about 2 dB of PSNR on heavy illustration (measured at quality 0.8); on the L4 the fastest preset costs 10 to 20% more bytes at equal QP and nothing in the picture. Speed priority, the quality figure and the NVENC preset travel through the sinks' options. The options move neither the frame key nor the render key (the output encode is a root outside them, `NX2`); they enter `C7`'s chunk key, so a chunk is never reused under other settings.
2. **Output is 8 bits, undithered**, though root `I4` presumes a dither. What is lost is the smoothness of gradients, glows and soft 3D shading; it is unmeasured here and judged the largest cap this document puts on the picture itself. It hangs on one more output kind in `N3`'s registry (P010 or 16-bit RGBA), chosen by the job's sink, and on a dither as a preset line, since it changes bits. The master's formats are `C7`'s; this document's side is that the registry and the fused output form do not assume 8 bits.
3. **Transparency is exact on every preset.** That is right for a master. Root `I4` allows a preview to cap the layer count and report the overflow. It hangs on a second identity group for the 3D view's transparency on a preview preset line (`NX8`), a candidate for `N4`'s second part once the exact path is delivered; what it would buy is unmeasured.
4. **2D coverage keeps 64 samples on every preset** (within the owner's ruling on the 2D identities). The mechanism for another side is a preview identity group of the overlay kind; 32 samples pass `FD15` and buy only 3 to 9%. `N5` settles that group against root `I4`'s analytic preview before its switch (child S); the 64-sample function stays the default.
5. **Float coverage on Metal is not offered** until its pixel differences (single pixels up to 159 codes) are diagnosed: an option whose error is not understood is not a quality option.
6. **Group edges for `C2`:** `N5`'s design takes fragments at every complex pixel, which keeps root `I4` at a cost of 2 to 5% more storage than one colour per pixel. A form that relaxes root `I4` would be the owner's to allow.
7. **A redrawn plot under a moving camera has two forms.** Pool entries (baked paths selected by the frame's instant) are no read node and cost this design nothing on a camera-only frame. `C3`'s lifted parametric curve is a read node, evaluated on every camera frame, and follows the camera exactly. Both stay selectable: the render preset picks, the pool form is the speed preset's default, and the preset's wiring is this document's, built with `N1`'s carry (section 14, `N1`).
8. **The view transform runs once per class of shutter steps, and the classes are discontinuous in the overlay** (root `I4`, which carries the cases and figures). A change of one rounding step in an overlay's packed value can move a pixel from one class of steps to two, and the backdrop under a translucent overlay then shifts. The stock 3D workload does not show it. Tone-mapping every step instead changes bare scene pixels, and a definition with no seam needs every step's backdrop kept until the pooled mean is known. The per-class rule stands, and a continuous rule goes to the owner only if a real scene shows the seam.

Outside this list:

- Every built-in preset uses one shutter step today, so motion blur is off although it can be asked for. **It becomes the default for finished 3D videos** (the owner, 2026-12-22, Phase 1 spec), 2D videos and quick looks staying sharp, once the two-view form below also draws glass, cards and changing shapes, so that no scene falls back to eight steps: on Linux first, on a Mac when it renders through the loop. The preset tables are `C1`'s. So 3D's speed is read at one step first, and a figure at eight steps is named as the one with motion blur on.
- **The shutter's length is a setting** (a job's `--shutter-angle`, whole degrees, 180 when blur is on; the daemon's second step builds it). Given alone it turns blur on, and the engine chooses how the blur is made: eight steps today. `--shutter-steps` asks for plain steps. The angle is a field of the resolved preset and so in its key; at one step it is set to the whole frame before the key is taken. One function in `cpp/eval` gives a frame's step times to every reader.
- **Eight sharp steps show as ghosts on fast motion.** The form to build in their place draws two views of a frame and looks each pixel up along its motion, with the backdrop, the nearest surface with its motion, and glass kept apart, and the overlay put over the light at each sub-instant, so `I4`'s rule holds for the steps. Inside a pixel that the blur really changes, a still overlay meets one finished backdrop value, which root `I4` allows there and nowhere else: an overlay over 3D that is sharp at that pixel, and one that itself moves or changes within the shutter, keep the exact rule. Nothing more is built to make eight sharp views faster.
- Lights are sampled at the shutter's opening only, so a light that changes during the exposure is not blurred with the geometry it lights. A preset that wants it sampled per step gets that as a selectable line, which changes the frame description, when asked.
- Acceptance tracks speed only: `NA4` retakes section 5's rows, all in frames per second. `C11` has proposed the first quality measure, decoded spatial and temporal error against a matched lossless reference. A quality row joins `NA4` when that measure exists, so that a speed gain taken by lowering quality shows as a trade and not as a gain.

## 5. Where the ceiling goes (measured where a spike has reported; estimates elsewhere)

The rows are the figures `NA4` retakes on the implementation. `N5` retakes the 2D rows and 4.5's two rows with the fused output.

| Workload | Today | Bound after this design | What gets it there |
|---|---|---|---|
| 2D mathematics, render, L4 (`W-math`, 1080p / 4K) | production's frame loop: 425 / 119 fps | **measured** (spike B, same bits): 2,237 / 649 fps as RGBA8 and 3,304 / 1,143 as NV12 with the consumer on the GPU; 1,567 / 388 when each frame is copied to the CPU. Bound: the GPU at 4K; at 1080p the GPU is 84% busy and the CPU strip build is next | no CPU wait; a worker per core; the fused output; the frame kept in device memory |
| 2D mathematics, render, mini (`W-math`, 1080p / 4K) | production's frame loop: 433 / 146 fps | **measured** (spike B, same bits): 3,084 / 967 fps (RGBA8). Bound: the GPU at 4K; at 1080p the GPU is 85% busy and the strip build is next | the same |
| CPU frame production (evaluate, description, key), L4, one thread | `W-math` 1,954 µs a frame; 10⁴ static paths 17,589 µs; 10⁵ glyphs 188,394 µs | **measured** (spike C, same draws and keys): 176 µs; 3.15 µs; 90 µs. Scenes that generate geometry every frame stop scaling at 4 to 8 threads until the generator memo is per worker | the resident scene; only what varies is evaluated; one leaf per draw |
| 2D mathematics, finished file, L4 (1080p / 4K) | `foundation_seams` end to end: 849 / 428 fps | **measured parts**: the encoders give 1,965 / 502 fps (two sessions at 1080p, one at 4K, fastest preset), and 1.67 times that on the owner's content with repeats inserted (about 3,280 / 840); the renderer gives 2,237 to 3,304 / 649 to 1,143. So the two are about level, and which one binds depends on how still the scene is | two sessions at 1080p; repeats inserted; the frame handed over in GPU memory |
| 2D mathematics, finished file, mini (1080p / 4K) | `foundation_seams` end to end (spike D): 171 / 52 fps | **measured parts**: the one video engine gives 198 / 52 fps at today's settings and 369 / 102 with speed priority; with repeats inserted about 615 / 170 on the owner's content. The renderer's 3,084 / 967 fps is far above every one of these, so the mini's file is bound by its encoder whatever the renderer does. ProRes takes 430 fps at 4K as a mezzanine | speed priority at quality 0.9 (the owner's ruling); repeats inserted |
| Heavy illustration (`W-illus-flat`: `W-illus` with layers dropped, layer opacity folded in and each gradient set to its mean stop, which is what production's Tier 0 renders; 10,055 draws; 1080p / 4K), L4 | production as built: 62 / 38 fps on a quiet machine (16.2 / 26.2 ms a frame in spike A's timed retake at load 0.07; earlier rows of 26 / 20 fps were taken under load and are withdrawn) | **measured** (spike B's harness, same bits, a frame per core, steady state): 150 / 85 fps with the restructured builder, 131 / 77 with production's. Bound: the CPU, at 184 / 320 core-ms a frame; the GPU is 11 to 20% busy | a frame per core; the integer 2D function the owner ruled in (section 9, item 5) on the GPU: 3.87 / 7.51 ms a frame measured alone, about 258 / 133 fps (timed at 2⁻¹⁰), and 260 / 166 with frames given to its CPU executor as well (timed, 4.7); coverage kept across frames. The restructured builder's row to the left is the alternative that keeps production's bytes, which lost |
| Heavy illustration, mini | production as built: 46 / 22 fps | **measured**: 68 / 36 fps with the restructured builder. Bound by both sides: 144 / 250 core-ms a frame on ten cores, and a resolve of 10 / 26 ms that keeps the GPU 60 to 80% busy (production's resolve at width 64; spike A's one-pass resolve took 4 / 10 ms). With the integer function (section 9, item 5), as its CPU executor's coverage composited by the GPU: 62 / 37 fps (untimed, 4.7), level with the restructured builder and the one-pass resolve composed from their timed parts (63 / 37) | the integer function's CPU executor with the split GPU composite, and no mixing; coverage kept across frames; the executor's remaining cost on ARM |
| 3D with transparency | GPU-bound | still the GPU; gains come from Tier 1's own algorithms and from static-view reuse | `C5` on the new layer |
| Edit loop | 0.37–0.80 s, mostly Python | Python start remains the bound; the daemon's part shrinks further (resident scene after an edit; warmed pipelines) | outside this design's scope, noted for `C11` |

For 2D, rendering goes 3.3 to 7 times faster with today's algorithms and bits when each frame is copied to the CPU, and 5.3 to 9.6 times when the consumer takes it on the GPU. A finished file gains less than the render does. On the L4 the renderer and the encoders end about level, so both have to change for the file to gain. On the mini the one video engine bounds the file, and the only render-side gain that reaches it is the frames never sent to the encoder.

### Aims by subject (the owner, 2026-12-23)

Seconds from a built package to a finished 1080p file, for five minutes at 60 frames a second (18,000 frames), on an L4 with the daemon running. They are aims and not gates (`P1-D8`). The two new ones came from the progress-explainer session and no child has costed them yet: a child that finds one out of reach, or too easy, says so with a measurement.

| Subject | Aim | The forty-sixth's tree | Today's renderer | Shots measured |
|---|---:|---:|---:|---|
| 2D mathematics | 6 s | 13 (4K: 25) | 37 | `tangent`, `four_shapes`, `worked`, `linearity`, `formula`, `row_swap`, `recap`, `unit_circle`, `area_scale`, `mvt`, `gears` |
| Science animation (physics, chemistry; in most shots nearly every frame differs) | 10 s (new) | 19 (4K: 34) | 67 | `physics`, `squeeze`, `flask`, `standing_wave`, `tetrahedron`, `experiment`, `projectile`, `thin_film`, `impulse` |
| Illustration, a heavy film | 30 s (new) | 161 (4K: 174) | 1,172 | `raindrop`; the lighter `illustration` takes 29 (4K: 48) |
| 3D with light and motion blur | 60 s under one sun, 90 s under three large lamps | not built | – | [the 3D light design](2026-12-23-c5-3d-light-design.md), acceptance 5. Without either, `classroom`, `expr_surface`, `volume` and `discs` take 18 (4K: 43), and `cube_shell`, all glass, 34 (4K: 121) |

- *How the figures are made:* wall time of `palladion master`, the second video of a daemon, medians of two, summed over a row's shots and scaled by their frames (`final-46-4a750bf80` and `final-46-rain-012510bdd` in the gate's runs, 2026-12-22). The shots are short, so each carries its own start and end. The eleven-minute film came to 17 on the same scale, measured on an earlier head.
- *What holds each back:* mathematics nears the encoders, and repeated frames are what takes it below them. The slower science shots and illustration wait for the CPU that prepares each new picture, while one encoder session would carry about 1,850 different pictures a second, some 10 s for the five minutes.
- *When they are read again:* all four, once `C2`'s gradients and `C5`'s first light are on `main`, since both change what a frame costs. Until then the two new aims are worked on beside 2D's picture quality.

## 6. What this reopens

| Contract | Owner | What changes |
|---|---|---|
| `FrameSnapshot` as the renderer's input; "one encoding" (`FD6`); `Y3` | `K1` | becomes the frame description; validation once, where it enters the renderer |
| Frame key composition (`FD6`) | `K1`, `C11` | the Merkle hash of the logical product graph (4.4, 4.12); all cached frames and chunks miss once; `C6`'s pins fall back without spending |
| Delegate purity (`FD6`): the renderer reads only snapshot, preset, hashed resources, device | `K9` | unchanged in meaning; "snapshot" becomes "frame description and resident resources". `RenderDelegate` stays the root's term for a scene kind's pure translator: on the new path it emits frame-description records and graph nodes, so a later phase adds a delegate by adding record and node kinds |
| `Y4` (the RHI) and every pass written against it | `K2`, `K5`–`K8` | replaced by the layer |
| `Y5` (Tier 0's output record) | `K5` | kept only where 3D needs it; absent for 2D-only frames |
| Tier 0's strip builder and resolve | `K5` | replaced by the integer 2D function (`N5`). There is no strip record. Production's CPU builder and its CPU mirror stay as oracles for the comparison `B16` registers |
| The 2D reference images, the cached 2D frames, and every comparison that holds 2D pixels to the present path's bytes | `C1` (`K4`, `K5`; `FD15`) | each changes once, within `FD15`'s accuracy. `FD15`'s visual rows and its two cross-backend rows stand; identity with the present path's 2D bytes is replaced by section 13's registered tolerance, and `G7`'s clips are rendered again and compared (`NA1`) |
| Frame pipeline, frames in flight, job scheduling; `palladiond`'s serialized job queue | `K6`, `K9`; root | rewritten around a worker per core, frames in flight in parallel and jobs at once |
| Output: one session per job | `K7`, `C7` | chunk-parallel sessions, built by `C7` |
| Root `I4` advisory text (Tier 0 mechanism, static-view reuse); root `I3` advisory (frame cache); root `I6`'s RHI-shape bullet; `X4`'s list at Phase 1's close | root | rewritten to match (section 17, last item) |
| Package contents, the builder and the SDK | root `I1`, `I5`; `C2`, `C4` | a new resource kind for compiled shaders; the build job gains the pinned Slang compiler, run as a process; the SDK gains the extension points; the checker's findings join lint's |
| `X5` (the resolve contract) and the frame pipeline's shape | root; `K6` | `I4`'s arithmetic is unchanged; it is restated as product types and conversion rules on a logical frame graph (4.12) |

`C3`'s arithmetic (values, path sources, morph bakes, plots, layout) is reused as it is, and its CPU implementations remain the oracle and the generated-geometry path.

## 7. What is not yet known, and what each answer changes

The four spikes have answered: yes to all four directions, with the limits the text carries (2D on Metal is CPU coverage with a GPU composite, 4.7; packing frames is not a default, 4.5; the encoder stays the mini's bound, 4.9). Spike D's quality figures rest on VMAF and PSNR with no viewing. Section 20 links the findings. What is still open is in section 13's table of delegated unknowns.

## 8. Alternatives weighed

- **Keep the RHI and add to it.** The binding nouns are worth under 1% either way, so keeping them would lose no speed; keeping the execution model would lose the largest gain, and a worker per core needs recording on many threads, which the RHI excludes. The nouns are still replaced, for three reasons that are not speed: with many recorders the synchronisation has to be derived from ownership anyway; a package kernel plugs into a parameter block and table indices with no generated layouts; and only about six production files called the old interface.
- **Keep today's 2D bytes.** It changes no reference image. It lost on the L4 and because the two backends could never run one coverage function on their GPUs (4.7, section 9 item 5).
- **Two separate renderers, one per API.** Rejected as the default because most passes are compute kernels that are the same on both APIs, and the thin layer already lets any pass be written natively. It is right for a given pass exactly when its algorithm differs by hardware class, and the design allows that per pass.
- **Evaluate values on the GPU as well.** Rejected: binary64 CPU evaluation is authoritative, the values are few once only what varies is evaluated, and the CPU cost disappears into the worker pool.
- **Key a frame by the package hash plus its values.** The cheapest possible key. Rejected because any edit would change every frame's key.
- **Cache the coverage of individual static draws across frames.** Rejected: conflation-free coverage needs draws resolved together wherever their edges meet, so reuse is keyed on a region of the frame (4.7).

## 9. Decisions that are the owner's

1. **The direction: approved.** Frames described by value from a resident scene; a frame per core with no CPU wait on the GPU; a new GPU layer replacing `cpp/rhi`; the fused 2D output; the new output stage; the frame graph; package shaders in raw Slang with the checker. Phase 1 does not close on today's forms: the unbuilt children (`C2`, `C4`, `C5`, `C7`, `C11`) are built on the new foundation.
2. **Lanes below the package: ruled, and applied.** Speed work on the present forms stopped; correctness fixes there continue.
3. **How Phase 1 is re-cut:** this second foundation child, with `C2`, `C4`, `C5`, `C7` and `C11` dispatched onto it.
4. **The master's encoder preset: ruled.** L4: the fastest NVENC preset, P1. Mini: speed priority on, with VideoToolbox's quality setting at 0.9 in place of 0.8. It doubles the rate at about equal quality on mathematics (63.0 and 61.1 dB of luma against 62.2 and 60.7). The bytes are about twice as many on mostly still scenes and 4.2 to 4.4 times on moving content; the owner was told the measured figure.
5. **Which identities 2D keeps: ruled ("Replace it").** The 2D function is redefined once, in the integer form of 4.7, which every executor computes.
   - *Kept:* the visual properties (no bleed at touching edges, the 64-sample hybrid, `FD15`'s accuracy, `b_s` as point tests); identical bytes from run to run on one machine; identical bytes between the CPU and GPU executors and between Metal and Vulkan.
   - *Dropped:* identity with today's production bytes.
   - *The cost, as put to the owner:* every cached frame and reference image of 2D content changes once, within `FD15`'s accuracy. Against production's pixels the function differs on about 0.1% of a mathematics frame's pixels, about 1% of a heavy illustration's and 8 to 15% of a frame of 60,000 small shapes; 78 to 97% of those by at most 2 codes of 255, none by more than 13. It is nearer the exact image than production on every frame checked, though not at every pixel.
   - *What it buys:* speed on the L4, where the GPU builds the whole frame; coverage reuse on both; on the Mac the shared bytes.
   - *On the Mac* there is no fallback to a builder with other bytes; the owner approved `N5`'s design with that cost named (4.7).
6. **The frame graph's open points** (4.12).
   - **(a) Settled for motion blur (the owner, 2026-12-22): root `I4`, "Correlated resolve inside a pixel", states where a still overlay may meet one finished value a pixel.** Open for every other pass that returns one value a pixel: a denoiser, bloom, a depth-of-field post, a path tracer without fixed sample positions. Whoever builds the first of them brings it to the owner with a picture, before it is used by default. Until then the correlation holds up to the last per-sample product, as `X5` says, and a soft effect or a mask over sharp 3D gives its alpha at the four sample positions.
   - **(b)** The denoiser rule (once per frame on the accumulated product, transferred to classes) and the triple's algebra at a translucent pixel: with Phase 2.
   - **(c)** The default place of a package's post effect: under the labels, unless the author asks for the whole frame. A default chosen in the owner's place and reported.
   - **(d)** Whether a user compute node may produce geometry: instance data and textures yes; anything the layout lint reasons about stays in `ExprIR` or declares bounds. A default chosen in the owner's place and reported.
7. **What Phase 2 needs fixed now: ruled, all four are rules** (4.13), and none of Phase 2's machinery is built in Phase 1. A frame may span many submissions with a split that never changes bits. Resident means hash-addressed and reached by table index. A large resource's separately loadable parts are contiguous byte ranges under its existing address. A material (not 2D coverage or anti-aliasing) is a function of a surface point with an explicit footprint.
8. **Pass counts that follow parameters or data: ruled ("Add it in C12").** `N6` builds the repeat form of 4.11. Reserving it only, and leaving it, were the other choices.
9. **State carried from frame to frame: ruled ("Reserve now, build Phase 2").** Root `I3` is kept. Simulations become baked recurrences in Phase 2; `C12` fixes the chained product's key rule and the previous-step binding now (4.12) and builds neither the bake job nor its storage. Building it in `C12`, and allowing live feedback at render time, were the other choices.
10. **The encoders' setting is a job's option: ruled ("Selectable, same defaults").** Speed priority, the quality figure and the NVENC preset become a setting of each job; the values of item 4 stay the default for every job; no rendered frame changes. The frame loop's fourth milestone carries the setting through the sinks; where a job states it above the package is the Phase 1 writer's to place.

## 10. Sequence after approval (coarse)

Replaced by the children (section 14) and their ordering (section 16). Two points stand: the removal of `cpp/rhi/` and the old frame path is last, once every fixture passes on the new path, and the full evaluation path stays as the self-check oracle.

## 11. What the critic's review changed

Every finding is folded into the text above.

## 12. Purpose and parent-level acceptance

**Purpose.** Build sections 4.1 to 4.13 beside the present renderer, prove them against it, move the engine onto them, and remove what they replace, so that the Phase 1 children not yet built are built once, on the forms the engine keeps and Phase 1 publishes as the contracts' first version.

**Parent-level acceptance.** All seven hold on the gate's two hosts, the mini (Metal 4) and the L4 (Vulkan), because GPU work that can hang is kept off the MacBook. The MacBook is used for two things only, each through `tools/env` under the load guard and only with code that has first passed `N2`'s battery and `N4`'s frame loop on the mini: showing that master admission yields to its load guard (`NA5`), and one run of the supported examples on its Apple family before the old path is removed (`NA1`). The speed-ceiling machine's rows are `C11`'s. No figure below is a pass/fail bar (`P1-D8`); each is reported.

1. **NA1 — The same pictures.** Every job of `premerge` passes with the engine on the new path: `C1`'s jobs, the cross-backend member that compares every frame of every supported scene between Metal and Vulkan, `C3`'s parity jobs and `C6`'s `materializer-engine` among them.
   - **Against the present path, as `B16` words it.** Where the arithmetic is unchanged, identity with the present path on the same host is the check: colour, `b_s`, and the entity buffer on request. Where a mechanism changes, the tolerance registered for it (section 13, Registered tolerances, or an `FD15` row the Phase 1 spec already registers) is the contract, and it is registered before its run. A faster form that moves a bit inside a registered tolerance does not fail this item.
   - **Between the backends.** Metal and Vulkan agree on every fixture within `FD15` on the new path, as `G3` and `A3` require of the present one.
   - **The clips the owner accepted.** Whenever a registered tolerance is used on a path `G7`'s three clips exercise, the clips are rendered again and compared with the accepted renders by root `I5`'s perceptual comparison. The replacement of the 2D function (section 9, item 5) is such a change, so the comparison runs when `N5` lands. The owner is shown only what it flags.
   - **On the MacBook's Apple family.** Before `N7` removes the old path, the supported examples run once on the M1 Max (Apple7), through `tools/env` under the load guard and only after `N2`'s battery and `N4`'s frame loop have passed on the mini, because Phase 1's `A1`–`A5` and `C1`'s gates name that machine and the gate's `mac` host is a different Apple family.
2. **NA2 — Purity.** A frame's bytes are the same in any production order, with any number of workers, any number of frames in flight, any frames per submission, with caches cold, warm or evicted by force, and under any memory budget that lets the frame complete. A standing test sweeps each of these. The caches swept are the ones this child builds (resident memory, generator memos, shared derived products, kept coverage) and the frame cache as it stands; bounding and evicting the frame cache stays `C7`'s. Each sweep arm records the nodes it executed against the nodes it reused, so the path under test is shown to have run: the cold arm shows zero reuse hits across every memo this child builds, and each reuse arm shows a nonzero hit count on the cache it claims to test.
3. **NA3 — Keys.** The key's contract holds on the new keys:
   - `G6`'s two properties: equal frame keys over a hold; a beat shifted by whole frames keeps its keys (`N1` proves it: every key of the shifted beat is in the base's set) and re-renders nothing from a warm cache (`N4`'s `engine-parity` proves it, since `N1` has no cache).
   - The key half of `A2`'s two incremental-render fixtures: one frame inserted and deleted early re-keys nothing after the edited chunk; an edit that makes the solve change later durations re-keys exactly the frames it changes.
   - The edits spike C tested: a colour, a position, a late animation on a constant node, ranks renumbered without reordering, a constant plot made time-dependent.
   - The self-check mode (full evaluation against the frame description) passes on every supported example.
4. **NA4 — The ceiling, measured on the implementation.** Every row of section 5 is retaken, timed, on the implementation and not on a spike's harness, beside `C1`'s recomposition rows as the baseline, and recorded in `perf/` by `C11`'s one command. A row below its spike figure is explained.
5. **NA5 — Jobs.** The daemon runs several jobs, and several shards of one job, at once on one device.
   - **Order, not a clock.** While a master render runs, the scheduler admits an edit-loop job's work before it admits any further master frame. The test counts admissions; the latency is measured and reported on the mini, the L4 and the MacBook under its load guard. The MacBook's latency row runs only code that has first passed `N2`'s battery and `N4`'s frame loop on the mini.
   - **Yield to the load guard.** Master admission pauses while the machine's one-minute load is above a threshold the scheduler states, set below the load guard's stop line, and resumes when the load falls below it. The test counts master admissions above and below the threshold; it runs through `tools/env` on the MacBook, with code that has passed on the mini first.
   - **Recovery.** A typesetting hang during a master render ends with the daemon restarted, its on-disk caches intact, the next job served (Phase 1's `A5`), and the render resumed by its client. The fixture has two arms with the same bytes: the cache `always`, where the resume finds the frames in the frame cache by render key, and the cache `never`, where the client's replay draws them again (4.9: under `auto` a 2D master writes no frame cache, so drawing again is the common case). Resuming from encoded chunks is `C7`'s, which builds them.
6. **NA6 — One path.** `cpp/rhi/` and the old frame path are removed, once every caller resolves its preset through `cpp/graph/`'s registry (`NX8`); the registry in `cpp/rhi/` and the `ResolvedPreset` table go with the directory. The full evaluation path stays as the self-check oracle. No production file includes the old interface.
7. **NA7 — Phase 2 is not blocked.** The four rules of 4.13 the owner ruled (section 9, item 7) are stated in the layer's and the material extension point's interface documents, and each has a test that fails if it is broken: a frame split over many submissions gives the same bytes; no long-lived data holds a GPU address, and a resource evicted and loaded again gives the same bytes; a byte range of a resource is fetched and verified against the resource's existing address (`B20`); a material compiles into a compute kernel with its footprint passed in. Every allocation keeps its (buffer, offset) recoverable beside its address (4.6), which Phase 2's acceleration-structure builds on the Apple7 and Apple8 Macs need, and a test fails if it is lost.

## 13. What in the design binds the children

Everything in section 4 is advisory unless listed here. Each binding item names the reason only the joint view could settle it.

| Id | Binding decision | Section | Why it binds |
|---|---|---|---|
| `B1` | The frame key is a function of the frame's logical content by value: one leaf per active draw, sections in resolved paint order, the logical graph's Merkle hash. Engine bookkeeping (what is resident, how reuse is grouped, bands, packs, the preset) never enters the frame key. Entity ids never enter it either, as today. | 4.4, 4.12 | every cache, the chunk store, `C6`'s pins and `X4` rest on it |
| `B2` | The frame description is, logically, today's flat snapshot, canonical by value, with one departure: a draw under the view group carries its placement in the group's coordinates and the group's transform is carried once per shutter step, except a draw past `K5.d`'s switch, which is written per step as today and is not composed (4.3). The full evaluation path stays as the standing oracle, written out in the description's form. | 4.3, 4.4 | the renderer reads by reference while the key hashes content; only the oracle catches a stale reference |
| `B3` | Generated geometry: it counts in the key by the hash of its output; it arrives in local float32 and goes through the same transform implementation as resident geometry; every draw's transform reaches the GPU in anchor form with the property `K5.d` set (0.05 px for zoom × distance up to 10⁹). | 4.3 | exact abutment and deep zoom are properties across resident and generated shapes |
| `B4` | The layer's three carried rules: a pass declares what it touches and the backend derives all synchronisation; submission never blocks and completion is per serial; the encoder hand-off states who holds a surface when. | 3, 4.6 | every pass of every child is written against them |
| `B5` | The four ownership classes and pins: resident, frame-local, shared derived (one producer, immutable after its serial, single flight, a fault invalidates consumers), encoder surfaces; a range is pinned at lookup and released at its reader's completion. | 4.6 | cross-frame safety is by construction only if every child uses the classes |
| `B6` | Long-lived data refers to a GPU resource by table index only; a GPU address appears only in per-frame data the plan writes; a package shader never receives a pointer. | 4.6, 4.11, 4.13 | owner's ruling; eviction and partial loading depend on every child keeping it |
| `B7` | One binding path on every executor (the L4, the Vulkan-on-Metal pre-flight, a CPU Vulkan driver). A newer mechanism enters only if it measures a gain and every executor has it. | 4.6 | the pre-flight and CPU executors are evidence only while they run production's path |
| `B8` | GPU-sized work is deterministic: sized by count and prefix sum, or consumed order-insensitively, or sorted by a total key. | 4.6 | same-host bit identity (root `I6`) |
| `B9` | Two graphs: the logical product graph carries types, key and reuse; the execution plan is a function of the graph's shape, the resolved preset and the device class and of nothing else; the shape includes the requested outputs, and what changes speed and never bytes (the executor within a byte-identity group, learned capacities, the coverage reference, whether a reusable product is published) is outside the rule only under a standing sweep or compare mode that shows equal bytes. | 4.12 | cached equals uncached (root `I3`'s pure function; stated today in `I4`'s static-view bullet) fails if the plan can see cache state |
| `B10` | Fusion's four conditions and the streamed composition amendment in 4.12, with the unfused mode as a standing oracle held to bit identity per device, and contraction pinned off wherever identity between two forms is claimed. | 4.12 | the same |
| `B11` | Product types and the conversion list are `I4`'s rules and the only conversions; stage 3's restricted form; stages 1, 6 and 7 fixed. | 4.12 | root `X5`; several children add nodes |
| `B12` | A frame may span many submissions; its completion is an event of the plan; how its work is split never changes its bytes; a stopping rule is in the preset and never in wall time. | 4.13 | owner's ruling; the scheduler and every long pass depend on it |
| `B13` | What a frame reads is a function of the frame alone; a part not in memory makes the frame wait or continue after a load, never render differently. | 4.13 | owner's ruling; frame purity |
| `B14` | A material is a function of a surface-point record with an explicit footprint. | 4.13 | owner's ruling; Phase 1 packages must path-trace unchanged |
| `B15` | Package shaders are raw Slang compiled by the builder with the pinned compiler and carried in the package as a resource. The checker's parts that need no GPU pass before the package is written: part 1 (conformance is a compile error), part 2 (the shader reads only what it declared), part 3's CPU reference run (NaN, infinity, colour or alpha outside the contract, the sanitizers) and part 5's declared reach. The parts that are a probe on a device run in the daemon before the package's first full frame: part 3's comparison of the CPU result with the backend's GPU result, part 4 (the probe on first use) and part 5's check of the declared reach with a marker. | 4.11 | owner's rulings; root `I2` and `X1` (the closed package) |
| `B16` | The new path is built beside the old one and nothing is switched over on trust: identical frames on the same host wherever the arithmetic is unchanged, a tolerance registered before the run wherever a mechanism changes. | 4.1 | it is how every child's acceptance is checked; root `I6` makes the tolerance the contract and identity a regression check |
| `B17` | Priority classes and budgets: two classes, edit and master; the scheduler admits an edit-loop job's work before any further master frame and submits it before any further master submission, since a submission is the grain at which a device's queue lets an edit in (4.6); master admission and submission pause while the machine's one-minute load is above a stated threshold set below the load guard's stop line (the guard's start line, which only `tools/env` gives the daemon, as `PALLADION_LOAD_CEILING`; without it nothing pauses), and resume below it by a margin; frames in flight are budgeted from memory before recording. | 4.5 | the machines are shared; one child's scheduler serves every job |
| `B18` | The encoder setting the owner ruled is the default of every job and is carried unchanged as that default: on the mini, VideoToolbox speed priority with quality 0.9, real-time mode off; on the L4, NVENC at P1. `K7.b` builds it on the present tree, and no child here retunes the default. Speed priority, the quality figure and the NVENC preset are a job's setting (4.14, item 1), carried through the sinks' options; the output encode is outside the frame key, so the setting moves no frame key. | 4.9, 4.14, 9 | owner's rulings |
| `B19` | A stochastic node's seed is a function of the node's hash (its kind, its parameter values and its input hashes) and never of the frame index; a node reads other frames' products only at stated offsets; a node never reads its own earlier output. | 4.12 | `X3` and `X4` (stateless random access); `N3`'s graph, `N6`'s package nodes and Phase 2's sampling must agree on it |
| `B20` | A large resource's separately loadable parts are byte ranges under its existing address; the same bytes are never given a second address. | 4.13 | owner's ruling; every package address, frame key and lockfile digest stays as it is |

Named advisory items a reader might take as binding: arena layout and upload routes by size; frames per submission; where a frame target's memory lives; descriptor indexing against heaps (subject to `B7`); the generator memo's structure; constant frame rate with constructed repeats (`C7`'s to confirm); the two compiled forms of a pointwise package kernel; the stored coverage form's layout (its rules are `N5`'s design); the defaults of section 9, items 6(c) and 6(d), which a child may overturn with evidence.

**Registered tolerances.** A tolerance that `B16` and `NA1` make the contract for a changed mechanism is registered below. A row is written only by this document's writer, before the run that uses it, and is never looser than the Phase 1 parent's `FD15` or `A3` bar for the same comparison; a child that needs one asks the writer. Using any row on a path `G7`'s three clips exercise sets off `NA1`'s comparison of those clips. A peak above a bound goes to the advisor session with its pixel and cause, and a row is not widened without this document's writer. Three rows are registered.

**Row 1: `N1`'s frame description after composing, against production's snapshot.** Under a bound: the composed transform and stroke width of each draw written in view, because the two products associate the same matrices differently. Byte for byte: everything else. The bound and its derivation are in `cpp/scene/src/compare.h`. It goes with production's path at `N7`.

**Row 2: `N5`'s 2D function against today's renderer on flat scenes**: PDL, one shutter step, a fixed background, SDR RGB8, at 1080p and 4K. (Registered 2026-12-21, before the first comparison.)

- *Frames:* `W-math` 0 to 110 by 10, `W-illus-flat` 0 to 54 by 6, `S-60k` 0 to 7.
- *Must hold (1):* the largest difference in any channel of any pixel, in 8-bit codes, 1080p / 4K: `W-math` 12 / 12, `W-illus-flat` 10 / 9, `S-60k` 13 / 14.
- *Must hold (2):* against the exact-area reference the new function meets `FD15` on all its fixtures. This is the quality bar, since at the worst pixels the prototype was 0.2 to 5.9 codes from exact where today's was 7.7 to 16.9.
- *Must hold (3):* no bleed where edges touch, and every pixel written.
- *Reported, and fails nothing:* pixels differing by 6 codes or more, summed over the frames, beside the prototype's (751 / 1,023; 199 / 324; 15,163 / 23,054), with histograms and the worst pixels; pixels whose front draw (`b_s`) differs from today's, beside the prototype's (39 / 68; 0 / 0; 5,131 / 10,728). A count more than about 10% above these means something beyond the known causes changed, and the cause is found before going on; nobody explains every pixel.
- *Mechanism change:* the integer function in place of today's 2D coverage (section 9, item 5). The bounds are the maxima of spike A's findings, section 14 (11 / 11, 9 / 8, 12 / 13), plus one code for the half-float output and the pinned transfer.

**Row 3: `N5`'s 2D function on mixed scenes, 2D over a 3D view**: SDR RGB8 before video encoding, both sides from the same frame description, the same frozen views (their edge samples included) and the same view transform and id request, each host against itself. (Registered 2026-12-21, before the first comparison.)

- *Frames:* `G7`'s clips on their accepted grid and settings; three fixtures (a seam between 2D and 3D, moving occlusion, shutter runs) at 1080p and 4K, at 1 step and at the preset's shutter; about ten frames of each other supported mixed scene.
- *Must hold (1):* every pixel within 1 code of an independent refold of the 2D function's own values over the same views. This is the check that the new path does what the function says.
- *Must hold (2):* against today's renderer, where the overlay and the arithmetic are unchanged, equal, or 1 code where only the pinned transfer or rounding changed; where the overlay changed but a pixel's sample weights and its runs of equal steps did not, at most 14 codes. The class of a pixel is found from the inputs, before any output is read.
- *Must hold (3):* `FD15`, no bleed and every pixel written, on the existing fixtures.
- *Must hold (4):* `NA1`'s comparison of the accepted clips.
- *Reported, and fails nothing:* pixels where the weights or the runs changed, against today's renderer: a histogram, the count at 6 codes or more, and each fixture's three worst pixels as today's, new and refolded crops, with weights only, runs only and both counted apart; pixels whose entity changed, and whether their opening point moved.
- *Why no bound on that class:* one coverage point that moves can select a different, bright 3D sample, and a small change in `Y5` can split a run that is tone-mapped once. So a bound of 14 would refuse a correct picture and one of 255 would catch nothing; its correctness is (1)'s to show. The 14 is the flat row's worst bound.

**Delegated unknowns.**

| Unknown | Who answers it, and by when |
|---|---|
| The CPU executor's cost on small shapes on ARM (3 to 20% over the byte-keeping builder per frame after spike A's work; 22 to 27% under that path as a whole render on the mini before it). The Mac's form holds whatever the answer | `N5`'s child `P` |
| The scope of the inside-pixel correlation under a denoiser, bloom or depth of field (section 9, item 6a) | the owner, with a picture, before the first such pass is a default |
| The denoiser rule; the algebra of the backdrop triple at a translucent pixel | Phase 2, with the owner |
| The layer's 3D speed and its render pipelines on Vulkan | `N4` (the 3D frame through the loop, timed per node beside the present path: `N2`'s first 3D figure) |
| A CPU Vulkan executor with guard regions; the Vulkan-on-Metal driver's GPU path. The executor is lavapipe; guard regions are imported host memory with unreadable pages | `N2` (guard regions; the driver's path under the condition in `N2`'s acceptance) |
| About 4,000 minor page faults a frame in spike B's heavy rows | `N4` |
| The longest dispatch an L4 can be relied on to finish (4.6) | `N5`'s child `G`, before its deep-tile route relies on it |

## 14. Children

Each child's `C1` milestones are named in its Edges line, as `P1-D2` asks; all are on trunk. Paths and gate jobs are in section 15. A child's plan and report hold how it was built, its figures and its run ids; the Status line here says what holds now, what remains and what each open row waits for.

*State on 2026-12-22.* `main` holds the forty-fifth landing (`d0a75893a`, #750). The forty-sixth closes on 2026-12-23, and a row said to be "for the forty-sixth" is meant for it.

#### N1: Frame Values — Resident Scene, Frame Description, Keys — `plan`

- **Purpose:** Replace the per-frame rebuild of everything with the resident scene, the frame program, generators and the by-value key (4.2 to 4.4), on the CPU, with production's snapshot as the oracle.
- **Acceptance:** met: the same draws and the same key classes as production's on every supported example and the plan's corpus, `NA3`'s fixtures, lazy and content-addressed opening shown by counts, generators equal from any worker in any order, and `K4`'s fixtures through the bridge. Each item is checked with its evidence in `N1`'s plan, Outcomes.
- **Edges:** `blocked-by: C1` (`K1`, `K4`, `K9.a`, `K5.d`, the step clip); `blocks: N3, N4`.
- **Contracts:** `NX1`, `NX2`, `NX9`; root `I2`, `I3`.
- **Design inheritance:** 4.2, 4.3, 4.4, 4.10; `B1`, `B2`, `B3`, `B13`.
- **What still binds whoever edits `cpp/scene`:**
  - `N1` runs the present evaluator's steps and writes no second evaluator, so a change to evaluation is inherited by linking. It mirrors three things by hand (the snapshot writer, the analysis of what varies, what a geometry step reads and writes), each watched by a tripwire of region digests in `scene-values`. Anything it does not recognise varies or is not memoized; an evaluated form its writer does not know gives no draw, which only the tripwire and the self-check catch. A change to a mirrored region lands with its re-recorded digest and a read against `N1`.
  - **The list hash when paint order changes:** taken over the draws by position in resolved paint order, and only the groups that overlap the stretch that moved are hashed again. A key is a function of the frame alone, so hashing in resident order beside a list of moved draws is refused.
  - **Worker state follows what can vary:** a worker's memory is proportional to the nodes that can vary and what they reach, not to the scene (a copy of the scene per step would cost 28 workers 35 GB at eight steps on 107,146 nodes).
  - A later-frame describe performs no atomic read-modify-write on a line shared between workers and copies no shared pointer per shutter step.
- **Redrawn geometry arrives as pool entries (binding with `C3`; deferred until an emitter exists).** No emitter writes a `PathChoice` slot or a `SampleMode::Hold` clip today, and `N1`'s path is already correct on them, so what is deferred is speed.
  - *What the package guarantees:* a node's geometry on a frame is one pool entry of baked paths, addressed by content and selected by that frame's instant alone, so no slot is a read node and the description, the hashes and the sections digest need nothing new; deduplicated alternates, no track whose samples all equal its base, no empty path for a member with no points, and a path operation or a warp on a slot refused at validation.
  - *The carry, when the first emitter appears:* three changes in the analysis of what varies, with their acceptance, in `N1`'s plan. `C3` reviews the diff. The preset that picks between this and the second form is 4.14's item 7.
- **Required:** required for parent acceptance.
- **Status:** `in-flight`. Everything but what follows is on `main`, checked against its acceptance (its plan, Outcomes). On `palladion-cpu` a described frame on the deep glyph tiling takes 0.94 ms against production's 121. A frame describes only what is present at it (#745): in a film of eleven shots a described frame takes 0.13 ms, 1.6 times the same shots alone. What remains:
  - its closing milestone;
  - `orderfile.sh check` on the mini; the timed rows there are done;
  - a cold contact sheet is slower than production's on 18 of 24 packages: a finding, no row yet;
  - the empty-stroke drop of 4.4, after `C3`'s half;
  - the redraw carry above, waiting for an emitter;
  - *deferred:* **the tagged ranged geometry of 4.4** (its plan's `D11`; source `C3`'s #337, on `main`), a third kind of geometry reference, equal byte for byte, after expansion, to what `C3`'s narrowing gives. It is built when the first scene calls `plot.trail` or an exported `TracedPath`, and not before: on the videos we have it would save under 5% of `N1`'s time, and with tiles and per-draw geometry kept between frames all strokes that grow or are trimmed cost `N5`'s CPU executor about 0.02 ms a frame.

#### N2: The GPU Layer — Both Backends and Its Battery — `plan`

- **Purpose:** The layer of 4.6 on Metal 4 and Vulkan, beside `cpp/rhi/`, with a conformance battery that proves its rules, so that every pass after it is written once against the forms the engine keeps.
- **Acceptance** (`N2`'s plan names the proof and the milestone of each):
  - **Battery:** it passes on the mini, the L4 and a CPU Vulkan executor, and on a Vulkan-on-Metal driver, less named exclusions, once a user path runs Vulkan on a Mac. Derived barriers equal the conservative oracle bit for bit over randomised pass graphs, recorded on one thread and on many. Negative controls change results on the mini and the L4 and keep 4.6's rule that a control must not hang a GPU. Guard regions catch a read past a range on the CPU executor.
  - **Zero errors:** every GPU job runs under the backend's validation and fails on a non-zero backend error count, with the shader-access tracking and its positive control.
  - **Landed, and kept by the battery** (the contracts are `gpu.h`'s): errors counted per submission; a device closed by its owner after everything submitted has been waited for (a close made safe in the middle of work found a new interleaving at every review); a frame's memory admitted before it records, with no admitted frame failing at submission at the default budget; what admission charges read from the device's own functions and copied by no caller; every allocation's (buffer, offset) beside its address.
  - **A refused upload fails its dependents (binding):** an upload that cannot be staged fails the work that depends on it, at once and by name, and no pass is recorded over what its target held before. On the old path a refused staging allocation lets a resolve run with loop bounds from the previous frame's words, which can hang a GPU.
  - **Native path:** where a pass needs a backend's own mechanism (Metal's tile memory is the one candidate), it runs under derived synchronisation with three frames in flight and equals the conservative oracle bit for bit. None is owed without a frame it makes faster.
  - **Queues:** the staged-copy test of 4.6 is in the battery. A second queue on the L4 is built when a measured frame spends a share of its GPU time in copies that overlap would recover (today the GPU is 92 to 96% busy on one, and the largest copy goes with the encoder sink). It is then accepted by frames bit-identical with it on and off and by 4.5's multi-queue stress test.
  - **First 3D figure:** the view producer on the layer, through the frame loop, equals the present path on finished frames (`n4-view3d-pixels` exactly, whole films within their named controls) and is timed per node beside it on both backends, with the largest cost per backend that comes from one of the layer's rules named. The figure is reported, not a bar.
  - **Phase 2's rules:** `B6` and `B12` each have a battery test: a resource moved or evicted between frames changes no result; a frame's work split over many submissions gives the same bytes.
  - **Encoder surfaces:** a frame is handed to VideoToolbox and to NVENC with no CPU copy: real sessions accept and encode a surface the layer handed off, the consumer's own view of the memory equals the frame, and the ownership controls fail every time.
  - The rows of 4.5's table that belong to the layer alone (nouns, mapped writes, uploads by size) are retaken and reported.
- **Edges:** `blocked-by: C1` (`K0`; `K2.a`–`K2.d`); `blocks: N3, N4, N5, N6, C5, C7, C9`.
- **Contracts:** `NX3`, `NX4`, `NX5`, `NX8` (the device classes), `NX9`; root `I6`.
- **Design inheritance:** 4.6, 4.13; `B4`–`B8`, `B12`, `B13`, `B16`. *Advisory:* unbounded depth in flight is dear on a slow GPU. The present path's staging pool held 4.44 to 4.88 GB on the mini, where the GPU takes 12 ms a frame, against 640 to 680 MB on the L4.
- **Required:** required for parent acceptance.
- **Status:** `in-flight`. `M1` to `M3`, the delivery group and the waiting contract of 4.6 are on `main` (section 20), with the memory rows: no backend free on a thread that drops, records or delivers (#667); idle memory freed only by a need on its own root, by a device refusal or a standing wait on the device, or by time (#702); macOS's memory-pressure source (#703) and Vulkan's memory budget (#740); poison mode, which fills the memory frames share so that a producer's gaps show, textures excepted (#742); and a GPU timestamp that belongs to its recording (#722). What remains was judged again on 2026-12-22 by what it buys, in order:
  1. Metal's import of a VideoToolbox surface, with the Mac's encoder sink on it: built, its runs on the mini are due (the forty-sixth).
  2. `M6`: a survey on the mini of each node's time beside the rules' estimate of it. A cost is changed only where a wrong estimate changes a choice the graph makes on a Mac.
  3. Guard regions on the CPU executor, and 4.11's fallback check on the mini.
  4. Metal's tile memory for 3D transparency, as additions to `Render` (what the form needs is written, on the gpu-driven-rendering session's branch), only if `n4-view3d-tile-compare` shows tiles clearly ahead of the lists on the mini (`N7`'s entry condition).
  5. `M7`: the battery at the final head, the first 3D figure, a whole-branch review and the layer's rows.
  - *Dropped, each until the event that brings it back* (the plan has them): an idle pool for products (product allocations that grow with a film's length); a placement that yields on refusal, and a caller with several requests (a job that records `HolderEnds`); a grown retry for bump pools (`N5`'s bound on segments proving far too loose); the staged stream route (`N5`'s first timed pin, which has an arm for it); one rendering instance for adjacent passes; the Metal library source and the two length probes.

#### N3: The Frame Graph and the Execution Plan — `plan`

- **Purpose:** The logical product graph with its types and key, and the lowering to an execution plan with reuse, conditioned fusion and an unfused oracle (4.12), so that every engine pass and every later insertion is a node.
- **Acceptance:**
  - **Types:** a graph that breaks a type or conversion rule does not build; the checks are `I4`'s list. The 3D pass's buffers for the composite are a typed product (`y10.v1`).
  - **Key:** the frame key is the logical graph's Merkle hash and passes `N1`'s key tests on today's node kinds. A node at its identity is absent, so frames that differ only in such a node share a key where production's snapshot gives them two. That is the one relaxation of `N1`'s "both directions" test, stated per node kind; none of today's kinds has an identity condition.
  - **Plan:** a function of shape, resolved preset and device class only (`B9`): the same frame planned with caches cold and warm gives the same plan. It lowers to graphs in `NX4`'s form. The cost of planning a frame, cold and from the memo, is reported.
  - **Preset and variants:** the resolved preset, how a node kind's implementations register, and where the device class enters the render key are defined here, in the registry under `cpp/graph/` (`NX8`). A preset's line is per node kind and device class and names identity groups, sets of implementations that cannot differ in a byte.
  - **Fusion, reuse and insertion, on graphs of its own:** fused equals unfused, bit for bit, on each executor, with contraction pinned, beside a control that must differ on every executor by construction and a reading of the compiled modules that shows the pin (`N3`'s plan, `M3`, keeps the three apart); reuse by node hash gives the same bytes as rendering again; stages 1, 6 and 7 accept a node; a node that reads another frame's product carries the hashes it reads in its key (`B19`).
  - **Rounding to a 16-bit float is one function (binding on every kernel):** a value stored to a 16-bit float product is rounded in the kernel first, by `roundHalf` (`shaders/graph/palladion/graph/forms.slang`): to nearest with ties to even, subnormals kept, clamped to the largest finite half. A device's cast, a pack and unpack pair, and `OpQuantizeToF16` are not that function (issue #326). It costs under 1% of a kernel's GPU time.
  - **An 8-bit normalised product's code is `floor(c*255 + 0.5)` in binary32 (binding on every kernel; `unorm8Code` there)**, and no kernel stores anything but the exact value of a code, because the devices' own 8-bit stores break ties differently.
  - **A warmed pipeline set is a value (binding):** an instance holds the set it was instantiated against, and a further set can be made while frames against the old one are in flight, because package shaders load in the middle of a session (`N6`). Fixed storage in the lowering is raised in preference to refusing when a real graph meets a limit.
  - **Real instances:** each is checked by the child that builds it, as "`N3`'s property holds on this instance": the fused 2D output in `N5`; the 3D frame, the static view, equal shutter steps, a run of identical frames, a product read from another frame at a shard boundary, and stage 7 through the sinks in `N4`; an unchanged layer in `C2`.
- **What a pass author may declare** (binding; `cpp/graph/include/palladion/graph/kind.h` and `exec.h` state each rule and what breaks it):
  - **Ids:** a node with reach declares `keep` or `remap` (4.12), and each input port which elements' ids it reads (`PortDecl::ids_reads`). A demand for ids never changes how the picture is lowered.
  - **Regional (`Executable::regional`; `L8` in the plan):** its passes compute any rectangle of its main output, reading each input within that rectangle grown by the reach, with no judged point, render pass or repetition axis. The lowering may then run a chain of such nodes rectangle by rectangle, and whatever the schedule it writes the whole-extent lowering's bytes. A package's frame effects and filters are regional by their wrapper.
  - **Memory:** `lifetime_local` lets an own scratch slot share storage between lifetimes; `recyclable` lets one physical slot serve every shutter step of a private product. At cold 4K the second takes the 3D frame's charge from 3.39 to 1.65 GB on Metal; it is chosen per preset by an interleaved pair, because the interleaved order pays a render-to-compute dependency per step.
  - **`Complement`:** two or more templates that write slots whole together, the only case where a pass may lower to no chunk. That the members cover the slots is the node's own assertion.
  - *To build:* a transient attachment on `vulkan_core` lowered as an ordinary frame-local Write-first texture, which scratch reuse shares, so a unit keeps one declaration for both classes.
- **What a retry keeps.** A Readback root is never carried: a retry writes it again, so its owner can hold its bytes (#633). A capacity hint never ends in a terminal refusal: advisory capacities are shed and the frame is instantiated once more on observed demand, and a prediction never enters `Instance::demands`.
- **Demand counted past a miss is the default for `engine.view3d` where the loop composes its registry** (`CountLinks::Requested`, passed at that one call site; the granted form stays as a test control until the paired delivery comparison is in). It takes the cold frames' retries from 10 to 4 on four frames. The loop submits later judged segments of a condemned attempt only where each kernel's trip counts are bounded independently of the overflowed product, or the kernel is told the attempt is condemned.
- **Cost and calibration (binding on every lane that prices a pass).** An estimate exists so that the cut keeps each dispatch under the class's bound (4.6), so the unsafe direction is an underestimate. `Cost` in `exec.h` states what a cost says. The rules for measuring and fitting, for judging, and for keeping an Apple device awake are the headers of `cpp/graph/check/include/palladion/graph/check/` (`calibrate.h`, `dispatch_timing.h`, `keep_awake.h`). What an author needs before that:
  - A cost is `Provisional` unless a named sitting fitted it. A provisional figure is conservative, its comment says what it was scaled from, and a zero never stands for "not measured". Provisional costs are allowed in production; the frame loop's list of them only shrinks.
  - **A cost counts all of its kernel's work.** Every input-dependent loop, an interpreter's included, is a named count with an honest worst unit or is bounded by a constant, and has a fixture that concentrates work in that loop alone. A kernel whose threads do input-dependent work also carries its deepest thread as a per-dispatch count.
  - A node whose dispatches per chunk vary cannot be `Calibrated`, and a row holds only inside the ranges its sitting swept.
  - A fit's fixed term is measured, not inferred: a determining point is at least 80% fixed. Only the six expression fits may qualify by `E <= 0.10` instead (the 2D-nodes plan, `D21`), and that is looked at again when their run term is refitted.
  - **What a run may judge.** Under validation, nothing timed. Unvalidated, `graph-cost` judges the dispatch bound. Only a timed, guarded run judges a `Calibrated` row's envelope.
  - `check_declared_costs` runs over every registry that reaches production, on both device classes, where it is composed.
  - A chunk costs 8.2 µs on the mini, so a conservative estimate costs a long pass about 1%, and a short kernel is the first to calibrate. No production render pass is cut: on a tile GPU each chunk would be an encoder of its own, with a store and a load.
  - *Open* (`N3`'s plan, `M5`): the run term, the version-4 artifact, which the 2D rows' adoption waits for, and a count's prefix sums, without which one heavy tile prices every tile. A prefix that disagrees with its count (its ends, its total, its worst unit) is a named `Defect`, since it would underprice a long dispatch. No row is calibrated on the NVIDIA class.
- **Edges:** `blocked-by: N1, N2; C1` (`K1.a`, `K2.c`); needs the schema owner (`ClassPreset` in `preset.fbs`); `blocks: N4, N5, N6, C4, C9`.
- **Contracts:** `NX2`, `NX4`, `NX6`, `NX8`; root `I3`, `I4`, `I6`.
- **Design inheritance:** 4.12; `B1`, `B9`, `B10`, `B11`, `B19`. Stages 2, 3 and 5 get no kind from this child; their owners register them under `NX6`. The product disk cache: this child defines the key and builds nothing. The plan's ordering keeps render passes on the same attachments adjacent (4.6).
- **Required:** required for parent acceptance.
- **Status:** `in-flight`. `M1`, `M2`, `M3`'s first part, calibration and zero chunks, the over-bound chunk and the row quantum are on `main` (section 20), with a component of a product that is defined only where another says so (#743), so that 2D stores only the tiles that hold ink, and `M3` part 2 (#717): the two arms of `graph-check` that compare a frame's bytes when a stored product is read, published or kept, fused and unfused, and that cover frames reading other frames. What remains:
  - `N5`'s requests, in its plan ("`N5`'s requests of the graph"). On `main`: the reader's region grant (#672); **A**, a fused form that applies only where an input is absent, with a refusal where a form leaves a present input unread (#676); **C**, an executable says whether it fits a frame (#688). **B** (a reduction that ends in an output) and **D** (a store for kept coverage) are built when `N5`'s children near them.
  - A fused form may declare that it writes no draw numbers, and applies only where nobody asks for them. A form and a member that run the same compiled module, by its hash, meet fusion's fourth condition by that fact.
  - Pipelines warmed on several threads (the loop's lane builds it, `N3`'s lead reads it).
  - *Publishing inside the frame's own unit*, agreed with the loop's author, whose three binding rules are in the plan. No code yet. Until it lands each published product is a unit of its own.
  - The split of a regional run at a recycled group; the transient attachment on `vulkan_core`; the per-range charge; the deep chain; expression wiring; rings; the `OnRefusal` row; the carry-identity note; `linux` as a host of `graph-check`; `M5` as above. `N3`'s plan says what each is.
  - `M4`: the gate job, the rows and the report.

#### N4: Frame Production — Workers, Scheduler, and the Present Passes Ported — `decomposing`

- **Purpose:** Workers per core, frames in flight, completion and readback off the producing threads, the job scheduler with priority classes (4.5), and the present passes ported, so that today's scenes render and encode through the new path with today's pictures.
- **Its four parts.** The first two (the motion path inside a frame; the 3D producer) are the advisor session's, by the owner's word to it. The third is the frame loop and the job scheduler. The fourth is the present 2D and expression passes as nodes. This document's writer holds the cut and what crosses the parts (`P1` to `P8`, below).
- **Acceptance (coarse; each part's own refines it):**
  - **Ported passes:** the Tier 0 resolve as it is, Tier 1, the expression kernels, the composite and the conversion to the encoder's format. `Y7`'s operation table and tape format are kept, and so is the kernel ABI (`abi.h`) in everything a kernel reads and writes: the word layouts, the job record, the regions and the logical dispatch shape. Its five buffers are five addresses in a pushed block, which also carries three bases that map a chunk of a cut dispatch onto the logical grid.
  - **Ported output:** the four sink classes of `Y11` (NVENC, VideoToolbox, readback, ffmpeg) and the `encode-check` gate with its negative controls, one session. Each sink's function is unchanged: fed the same frames it writes today's bytes, so an encoded byte differs from today's only where a finished frame does under the identity rule below. `C7` then builds on a path that already encodes.
  - **Same pictures:** `NA1` for everything except a changed 2D function; `NA2`.
  - **Where identity is held (the owner's ruling, binding).** Each unchanged ported pass equals its own old output byte for byte, the 2D node's (`Y5`'s samples and the opening ids) included: a finished picture's 8 bits can hide a wrong intermediate. A finished frame is compared through one test-only control for all of `N4`, which restores both the default contraction and the old `writeFinal` transfer, since neither alone gives today's frame, and which must equal today's picture in every channel. Production has neither (`B10`), so its finished frame may differ from today's in the last bit of a pixel: ids are exact, and a differing channel is accepted only where it is an adjacent code that those two switches explain, the control being equal there. Any other mismatch is classified by its cause and comes to this document's writer; no tolerance is set.
    - **Not covered by that ruling (binding):** changing the contraction of the 3D kernels to remove the per-step store and load, or dropping ordered adds on steps a shutter wholly holds. Either goes to the owner with the measured saving.
  - **Instances of `N3`'s properties:** fusion on the 3D frame; reuse on the static view, equal shutter steps and a run of identical frames; a product read from another frame at a stated offset, keyed and rendered correctly at a shard boundary; insertion at stage 7 through the ported sinks.
  - **Jobs:** `NA5`, under `NX7`, with the client's resume by drawing again or from the frame cache (the cache `never` and `always`). The setting of 4.9 is the loop's to read, and `auto`'s cost comparison is made where a cache or repeat hit becomes a demand (`P6`).
  - **Opened packages:** the daemon keeps opened packages by package hash, so a second job on the same package opens nothing, and an edited package reuses its unchanged resident resources (`NX9`). Both are counted, not timed.
  - **Errors stop output** (binding; `C7`'s sinks, the frame cache's readers and every producer depend on the order; the loop's plan, `S7`, `S8` and `S10`, has the states):
    - No frame of a job reaches an encoder or a raw file after a backend error of that job is counted. "After" has one point per position: a check made under the job's lock by the stream's thread before its sink's one irreversible act. It reads the layer's count of errors and not its notifications, and while an incident is not yet attributed every commit and every cache publication on the device waits.
    - *The one exception is a Metal timeout within its bound*, because on the mini one arrives about once in a hundred battery runs with no cause found (#341), and a frame is pure. The frame is produced again once and delivered in its own place, counted and named: one retry a position, three a job and four a daemon in any 15 minutes, first numbers revised through this document's writer. The daemon-wide count exists because the system counts timeouts toward revoking the process's access to the GPU.
    - A frame-cache entry is published on its own, when its attempt is final and clean and its sources are trusted; it is never a commit of its position, and a job that fails leaves the entries published before its error.
  - **From `C1`'s integration review, each a requirement on the port:**
    - *A path's own overlaps on a card.* Tier 1's in-world card clamps the mean winding to 1, so edge pixels along a joint of an outline whose parts overlap (a tall delimiter, radical or brace) can take up to twice their coverage. The port resolves the overlaps on the card, or the typesetting library unions the parts. The fixture is a `\left( ... \right)` matrix on a card against the exact-area oracle, and a pixel this changes is a correction.
    - *One meaning for a frame recorded and never submitted*, for all four sinks, tested.
    - *A refused upload:* the port of Tier 0's resolve records no pass whose strip words, paints or uniforms were not staged.
    - *A description is checked once*, where it is written, or only in the self-check mode; the port counts the checks per frame. It has no limit on its number of draws, and `N4` shows a frame past 1,000,000 FlatBuffer tables' worth rendering on a path that can carry one (3D, description-only, or `N5`'s function).
  - **Commands kept:** `palladion keys` and `palladion frame` keep their output format. Key values change once at the cut-over, every cached frame and chunk misses once, and `C6`'s pins fall back to re-render and compare without spending.
  - **Rows:** 4.5's table and section 5's heavy rows are retaken on the implementation, and the 3D frame's rate through the whole loop is reported beside `N2`'s first 3D figure. The two rows with the fused output are `N5`'s. Each retaken row starts both arms from the same frame description, since a description composes a transform differently from `W-math`'s capture in the last bits.
- **Edges:** `blocked-by: N1, N2, N3; C1` (`K5`, `K6`, `K7`, `K8`, `K9`); `blocks: N5, N7, C4, C5, C7, C11`.
- **Contracts:** `NX1`, `NX4`, `NX5`, `NX6`, `NX7`, `NX9`; root `I3`, `I4`, `I5`.
- **Design inheritance:** 4.2 (residency), 4.5, 4.8, 4.9 (the hand-off only), 4.10; `B12`, `B13`, `B16`–`B20`.

**Duties on the loop from the other children (binding).** The loop's plan holds how each is met.

- *From `NX6`.* `N4` implements the three interfaces `N3` defines: the resolver (read a product, produce and publish it, or produce and keep it), the chooser, and the lifetime of the capacity table. It admits a producer's unit before any frame that reads its product. A product is never resized in place: one that failed, or was never produced at the components now asked for, is replaced by a new one, and a read returns the split it was published at. A product reached through a port with an offset is published by default.
- *Descriptions.* The loop supplies the instance with the description of each frame a graph holds nodes of. A memo of node hashes by place and absolute frame keeps a neighbour's nodes from being hashed `2k+1` times over a run.
- *Overflow.* A pool's demand is read by the bump helper's rule in the hook of the judged segment. **A retry that would carry nothing is released once its submissions have drained, and is admitted fresh on observed demand**: at cold 4K that peaks at 3.39 GB against 5.35 grown in place. Every frame recorded with a learned capacity overflows together at a content jump, so the retry's cost is measured at one.
- *Hooks never wait*, on an encoder, a back-pressured queue or a client.
- *Every wait is covered.* Every wait in frame production either holds nothing another waiter needs, or is covered by a rule that picks a victim, which is always available because a frame is pure. It is shown by a stress test: every frame in flight overflows at once at a full budget, with a shared single-flight product and a full encoder ring, and the job finishes with the same bytes. A victim is chosen by class before age.
- *Evaluators.* An evaluator made with `defer_missing_bakes` writes from const methods and stays on one thread. `N1` makes every evaluator with default options; any other use on more than one thread goes to `C3` first.
- **A job never waits on its client while it holds anything another job needs**: no device, no worker, no budget another job waits on, no lock. A job that calls its client is admitted in the edit loop's class, the time the client spends answering counts against no deadline of the daemon's, and it ends when its connection closes or a call passes its per-call timeout. The session wire's rules are the interface ledger's `Y8` row. Jobs that produce no frame (measure, layout, solve) touch no device and run on none of the frame workers.
- *A lost device ends the process* (4.6), so the loop treats it as the process's end and never as a job's failure. A process that opened an NVIDIA Vulkan device ends without running exit handlers, once its outputs are flushed: on driver 570.211.01 the driver's own exit handlers crashed 21 of 100 test runs (#342).

*Advisory, on time to a first frame,* none built: warm what a frame's instances use and not a class's whole set; warm on several threads; fill the cache when the engine is installed; embed a bundle identifier in the daemon's binary, so that Apple's shader cache gives it a folder of its own.

##### First part: the motion path inside a frame

The reuse of resolved regions that lie outside what moved during the shutter, the ordered composition over them, the function that decides which regions qualify, and the reduction of what geometry is submitted. In `cpp/render/regions/`.

- *Binding* (a reuse outside a key must be provably invisible): it is written against `N1`'s description and `N3`'s registry. The function that decides eligibility and bounds is CPU code that depends only on the frame description and the render preset, with no GPU type in its interface. A reuse that is in no key changes no byte and no id, under a standing comparison with the path that reuses nothing on every executor (`B9`). A variant that changes bytes is a preset choice and is keyed. A draw or cluster is left out only when it provably touches no pixel and no id of the frame, from the description alone, with a control whose bound is made too small failing.
- *Advisory:* one tile grid serves these regions, `N3`'s banding, `N5`'s sparse overlay storage and Tier 1's tile resolve. Keeping a region across steps costs differently in Metal's tile memory and on NVIDIA, so both are measured before the preset fixes one. Its interface is not bound to rasterised shutter steps more than the eligibility function needs, since Phases 2 and 3 go toward path tracing. Leaving clusters of triangles out is not a default: at 4K over eight steps it saved no GPU time and cost up to 1 ms of CPU.
- *Candidate, untimed:* the composite's stored rows in a mixed layout. A CPU proof per scanline says which rows of a stored view need 64 bytes a pixel and which 32; on a `W-3d` frame at 4K all but 24 rows take the smaller form, and the frame's requested charge falls by 256 to 384 MiB. It says nothing yet of fit or speed.

##### Second part: the 3D producer

The real `engine.view3d`: Tier 1's present passes for `W-3d` recorded against `N2`, registered with `N3` and feeding `engine.composite`, built from `N1`'s description. In `cpp/render/view3d/`. It also owns the frame context shared by `N4`'s producers.

- *Binding:* resident data reaches a kernel through a pin scoped to one recording (`RecordContext::pin`). The producer passes resident ranges through frame data, never addresses, and pins inside the record callback. The pin's address and handle are written only into that recording's pushed blocks or stream regions. The range is named by the node's parameters, so its content is in the node's hash. A refused pin leaves the recording refused, and the frame is recorded again once the range is resident. A retry pins again, so no pin crosses recordings.
- *Binding:* the `W-3d` kernels are ported once, as the producer's production shaders. `N2`'s first 3D figure is taken from the producer through the frame loop, against the present path's finished frames.
- *Binding, on the band chain:* a band whose pool is judged reports its capacity under its own capacity id, and its judged readbacks end its own segment. A replayed band never adds its earlier steps to the composite's accumulator twice.
- The resolve's structure is 4.8's. Lists of 9 to 32 links are sorted serially or with all four samples at once (#641). The parallel sort takes 22 to 31% off whole 4K frames of `W-3d` on the L4 at the same memory and becomes `vulkan_core`'s default with #724; `apple_tile` keeps the serial one until it is timed there.
- *The list build is left as it is.* On the L4 (4K, one view of `W-3d`, 12.0 million fragments) it takes 8.0 ms: 5.2 for two atomics a fragment and 2.8 for the raster, the shading and the node. Keeping the list head in an image saves 1.3 ms, about 6% of such a frame. What reopens it: a real film whose frames spend a large share of their time in the list build.
- *Two quality rows owed after parity:* very small in-world cards lose coverage before any sample is taken (a constant-depth square of 11/32 of a pixel loses up to 96 codes). A native witness is on `main` (#612); a selectable support fix with its cost measured follows. The loss of correlation along a card's joints is the second row.
- A view with no translucent mesh and no glyph builds no list, tail or pool for them (68cd5c3b6). On the Classroom scene that raised the steady rate at one step by 11% at 1080p and 4K on the L4, held at 1500 MHz, and took a third off a 4K frame's memory.
- *Advisory:* a light-only edit that reuses visibility with fresh shading, and the replay of separately kept BRDF and cosine, as 4.13 states them; a complete fresh render stays the oracle, and the number of edits at which it pays is measured with the replay.

##### Third part: the frame loop and the job scheduler — `plan`

[Its plan](../plans/2026-12-14-p1-c12-n4-frame-loop.md) holds its design (`S1` to `S16`), its milestones, and the order of its work, and is the one place its rows are kept. It is one part and not a loop and a scheduler apart, because admission is one mechanism: which frame takes memory next is decided over every job at once.

- *Acceptance:* of the items above, Ported output, Instances of `N3`'s properties, Jobs, Opened packages, Errors stop output, Commands kept, the two of `C1`'s review items that are the loop's, and the retaken rows of 4.5's table. And three of its own:
  - **Order and progress.** Every frame of a chunk reaches its encoder in order under every schedule the tests force: jobs shuffled, a frame made late with a forced retry, a surface ring of the smallest size. A job's earliest frame still due is delivered whenever the device has memory for one frame of its size, whatever later frames hold: at any time one position on the device is the progress winner, it alone waits while holding, and it may revoke whatever other attempts hold before their first submission (`S4`). A frame the device cannot hold alone fails by name.
  - **The edit loop under a master, measured.** An edit job's time to its first frame and the 95th percentile of its frame latency are reported beside the same edit alone, and the master's throughput beside the master alone. The bound is on an estimate: the estimated master backlog ahead of an edit's first submission is at most the larger of a stated credit of GPU time and one master submission granted on an empty backlog. An edit's own submissions are never refused. The credit's value is measured, not fixed here.
  - **No hidden state.** The frames' bytes are equal under any order, any pack size, any thread count, any window and forced eviction, and no choice the scheduler makes is in a key.
- *Binding:* it is written against `N1`, `N2` and `N3` as they are on `main`, with no dependency on `cpp/rhi` or the old frame path outside a test baseline. What it needs in their code goes to that code's author through this document's writer.

What its plan settled that other children build on (binding, because each is depended on outside the lane):

- **Classes (`NX7`, `B17`).** A job's class is its kind's by default: a sheet, keys, a pick, a frame and a render of at most 16 frames are edit work; a longer render and an encode are master work. The request's optional `priority` field makes it right where the kind is wrong; it comes only with the client keyword that sets it and a test. Each class has a child of the device's frame and surface budgets. How much memory master frames may not take is measured before it is fixed.
- **Output namespaces.** Before its first destructive act a job reserves the canonical paths it may create, replace or remove, sidecars included, resolved through symlinks. A job whose paths equal or lie under another's waits, holding nothing, and takes its whole namespace in one step.
- **Recovery.** A replayable job (render, frame, sheet, pick, keys) is replayed and finds what was published to the frame cache. An encode is not replayed, and a new encode request reads what the cache holds. Resuming a stream from its chunks is `C7`'s.
- **The sink interface (`NX5`; the contract `C7` builds on).** A sink records no GPU work. It hands out its ring's surfaces without blocking, or says that it reads bytes and in which layout. It receives each committed position in order on its stream's thread. It proves a consumer's release before it reports one. On a drain it forces the consumer to release what it can and fails the stream by name when nothing is released within its bound. `finish()` reports the positions committed. It never sees a position after its job's stop. `FrameSink`'s meaning is kept.
- **Residency's form (`NX9`; `palladion/render/loop/residency.h`, on an interface-only target).** One store per device maps (content hash, layout id, layout version, usage) to a resident range under the resident budget. A request is a key, a label, a `measure()` and a `write(dst)`; the answer is an entry with a pin or a refusal by name. A mesh is one packed range with its index offset as metadata. A range is trusted as `P7` says. The store is passed by reference into a producer's own frame data, so the frame context carries none. Usage is in the key because a hit skips `measure()`. Opened packages are one cache per daemon.
- **A run of equal frames may be one position.** The proof is `N1`'s `OpenedScene::holds_between` over the whole interval, the shutter's included, on one opened scene and one shutter count. A hold is never inferred from equal keys at an interval's ends. Ids are equal inside a run, since the proof is of the whole description. **Neighbours with equal keys are one picture too**, whatever the proof can show: a clock read in an expression defeats it, and in the eleven-minute film 7,346 of 20,271 frames repeat their neighbour. The caller gives the source its frames' keys (`PackageSource`, `keys`), as the daemon's jobs can, since they plan with them. Where entity ids are asked for only the proof joins, since no key says which entity a pixel shows. (Finding equal neighbours while they are described needed a second half in the loop; it was built, is not landed, and returns only for a lasting caller that cannot have the keys before its first frame.)
- **An edit goes ahead of a master by takeover**: the master's work that is recorded and not yet submitted is dropped, the edit is granted first, and the master records again. Letting the master's round run first is the latency `NA5` exists to remove. A master whose rework is above a few percent of its CPU time reopens the choice.
- **Redrawing only what an edit changed: measured, not built.** On the L4, one 4K frame of 7.9 million triangles at 8 steps falls from 194 to 21 ms for a 0.03% change, and from 183 to 74 ms for a 50% one. It is built when a preview at the settings people use spends more than about 20 ms redrawing. The form: `N1` compares the two descriptions and gives the changed screen area, or everything when it cannot bound it; the output asks the graph for that area only, so 2D and 3D both gain; the preview session owns its last finished picture and patches it only once the whole attempt fits. A picture in the frame cache is never patched.
- **The job's record** keeps its counters per job, cumulative and apart (`JobCounts`), and `C11` reads them as they are.

How it waits, is refused, grows and holds readbacks, and what its model covers, bind inside the lane alone and are its plan's (`S1` to `S4`, `M2`). Its candidates and the reasoning on the scheduler's shape are there and in [the reassessment](../ledgers/2026-12-14-c12-execution-ceiling.md).

##### Fourth part: the present 2D and expression passes as nodes — `plan`

[Its plan](../plans/2026-12-14-p1-c12-n4-2d-nodes.md) (`D1` to `D21`) holds its design. It records Tier 0's resolve, with production's CPU builder feeding it, and the expression kernels against `N2`'s layer and registers them with `N3`. It is the overlay input the motion part's composite reads, and what the loop needs for 4.5's `W-math` rows. Its acceptance is identity, where the ruling above places it, so that when `N5` replaces the 2D function a changed pixel is the function's and not the foundation's. `N5` replaces the function inside this node and keeps the node.

- *"As they are" is about bytes, not work (binding).* Each distinct overlay step is a node and a product of its own, so equal steps are resolved once a frame, and a step read from the store is not resolved at all. The wide-tile width is a tuning value chosen per frame by a rule per device class (`NX8`): production's Metal resolve is 2.6 to 2.8 times slower at width 64 than at width 8 on heavy frames, and the reverse holds end to end on light ones. An empty overlay writes zero records. Today's refusals stay, by name: more than 65,536 visible draws in a step, and a stroke the curve library refuses.
- *A harness compares with today's renderer unless a run asks for less by name (binding):* `PLD_OVERLAY2D_REFERENCE=determinism`, set only by `check.sh`'s lavapipe arm. An automatic fallback would let a device whose oracle fails to open pass on the weaker check with nobody seeing it.
- *The expression kind is declared in its lane and registered by the composer (binding):* `cpp/graph` does not call into `cpp/render`, and a change to the kind's declaration comes to this document's writer, since its terms enter the kind hashes.
- *The overlay's resolve has two forms with equal bytes, and an option selects one:* one pass over both lists, simple groups and complex ones (*fused*, the default in #535 on both classes), or one pass per list (*boundary*). Boundary over fused measured 0.62 on simple-only frames, 0.77 to 0.86 mixed and 1.08 on complex-only ones on the mini, and 0.92 on large mixed frames and level elsewhere on an L4.
- *No measured price is adopted for this function*, since `N5` replaces it: #535 is offered on its placeholder rows.
- *Candidates, in order, none built:* the step-invariant hoist, computing once a frame what no shutter step changes in the expression passes; then a resident index template per grid topology for expression surfaces, drawn through `N2`'s indexed draw (12,898 vertex invocations against 35,910 on `expr_surface`), after the 3D pair gives a vertex-stage price.

##### What crosses the four parts (binding: no part can change one alone; a change comes to this document's writer)

- **`P1`, the frame context.** One value per frame, made by the frame loop and read by every producer: `regions::FrameContext` (`palladion/render/regions/context.h`, target `pld_render_context`, which pulls in no CPU builder and no GPU lifetime). It carries the frame's description, the preset's settings, the resource lookup and each producer's own frame data. The loop holds it shared and constant. Owner: the second part.
- **`P2`, the worker lease.** What a producer needs from the thread it runs on (the 2D strip builder, the 3D shape cache) is leased, not owned. The loop opens `regions::WorkerScope` on the executing worker around the work before recording (instantiate, retry, prepare) and never around recording. A producer takes `regions::WorkerLease`, and one that finds no lease builds with a fresh builder and counts it. Owner: the second part. Opened by: the third.
- **`P3`, one record and how counts reach it.** The frame loop's record is the one account of a job, keyed by job, stream, position, attempt and generation, with the cause of a failure, with queue completion and sink completion as two times, and with each instance's `Instance::over_bound_chunks` (4.6). The loop opens `regions::CounterScope` on the executing thread around each pool invocation; a producer adds plain counts to the worker-local `regions::ProducerCounts` when one is present, and pays no atomic and reads no clock when none is (`palladion/render/regions/counters.h`). A render key is not a join key alone, since repeats share it. The record leaves the process as an opt-in, versioned sidecar outside the output names reserved to the run. Owner of the record: the third part; of the header: the advisor session.
- **`P4`, the overlay input.** The fourth part's 2D node produces what the first part's composite reads: `Y5`'s samples and the opening ids. The composite does not change for it.
- **`P5`, expression surfaces.** Expression evaluation is a node of its own, `engine.expr_surface` (a data-stage node, shared across readers, of `N3`'s `Records` structure), whose list feeds the 3D producer's kernel-only port with one element per non-empty kernel draw, the draws' original ids kept. Its product's form is `expr.streams.v1`: `abi.h`'s output, region by region over all steps, whose layout the fourth part exports in a header that depends on no GPU type. It holds no derivative stream: a selectable stream would change the layout and so would have to enter the key. The node's hash covers exactly what the evaluation reads (the kernel resource, the selected outputs in their order, the grid and domain, every step's leaves) and not the model, the material or the entity. The Tape and Kernel evaluators are two identity groups, chosen by the preset's line (the tape in preview, the kernel in master). Owner: the fourth part. Consumer: the second.
- **`P6`, outputs and delivery.** A frame's outputs are `N3`'s output kinds (`engine.out.rgba8`, `engine.out.nv12`, `engine.out.surface`), and a cache write is a root on the RGBA8 kind. The loop owns the ported sinks, their order, and the hold on a readback. A cache entry's publication is not a position's delivery: a position is committed, then delivered when its sink reports the commit's I/O done, or abandoned. A cache or repeat hit is a demand for a retained source and never supplies ids. Owner: the third part. Producers neither order nor deliver.
- **`P7`, faults and retries.** A producer never retries itself and never waits for memory by repeating a refused admission; it refuses by name before recording, and the loop decides. A producer refused before it records leaves its product empty: the loop abandons the claim by name, schedules no unit that reads the product, retires its pending publication and wakes its waiters. A failure after the product is bound is the layer's, which invalidates every reader recorded meanwhile and counts no error against a dependent. A counted backend error stops a job's output, with the one exception of a Metal timeout within its bound. Reusable state is bound to the final verdict of the submission that produced it. Owner: the third part. Bound: all four.
- **`P8`, paths.** They are in section 15. `cpp/render/{tier0,expr}` stay untouched as the oracle until `N7`.

**How `N4` closes.** Not on its parts being green: a supported scene, 2D and 3D, renders and encodes through the frame loop with the real producers and sinks on both backends; this section's acceptance holds on that path; and the three-arm comparison of the advisor session's ledger has been run on it and read.

- **Required:** required for parent acceptance.
- **When a render moves from today's renderer to the loop.** Not before one comparison of the two on the same films, one of them as long as the owner's videos (20,000 frames: what grows with a film's length does not show in shots of 24 to 100 s), at 1 and 8 shutter steps, at 1080p and 4K, through the real hardware encoder, with every row below on `main` together. It is taken at the forty-sixth landing. The loop is the default for a kind of scene once it is slower in none of these rows and refuses no supported scene; a row where it stays slower is brought with its cause.
- **Status:** `in-flight`, in four parts.
  - *First and second (the advisor session).* On `main`: the 3D producer, a view form without transparency lists for opaque frames, and all shutter steps of a frame folded in one pass, eight views, four or one at a time by the memory measured (#731); the composite and the output encode in one pass (#709); a tile's samples resolved once per frame (#728); lists of 9 to 32 links sorted with all four samples at once on Vulkan (#724). For the forty-sixth: at one step, an opaque frame's output written straight from the raster, with no stored view (the gpu-driven-rendering session; at 4K the GPU's part falls from 4.1 to 1.8 ms on the L4, same bytes); formula surfaces drawn by the 3D view, with which all 43 supported scenes draw through the loop; and an opaque view resolved with one thread a pixel on Vulkan (#770: eight steps of Classroom at 4K take 23.6 ms of the GPU, not 31.9). With them `y10.v1` loses `depth`, which nothing reads, and holds draw numbers only where entity ids are asked for. A view with lists starts threads for its lists alone (#781). Next: long lists, whose filling and folding are most of a glass scene's 4K frame; and motion blur from two views (#767, the incremental-animation session), which cost Classroom less than half of eight steps: glass, cards and changing shapes in it, then the preset.
  - *Third.* On `main`: the loop with its model and record, the output kinds, the raw and FFV1 sinks, the store, runs of equal frames as one position (#706: four films draw 4,671 frames of 7,218), a scheduler whose cost per frame does not grow with the job (#713), a refused resident range (#718), destruction off the scheduler thread (#721), a thread kept for edits (#733), a surface given back while its frame is still being delivered (#730), equal frames joined by the caller's keys (#725), and **the daemon's first job on the new path** (#749): `palladion master` with `PALLADION_FRAME_PATH=loop`, opt-in; it refuses by name what the later steps bring. Next in the daemon (`M3`), in order: `frame`, `sheet`, `render` and `keys`, with the shutter's length; then an edit beside a master in one engine that lives as long as the daemon, with its encoder and the resident store kept between jobs; a cache of finished frames only if figures ask for one. **Then a film as a list of shots** ([its design](2026-12-22-film-of-shots-design.md); the cinematic-rendering session): the loop's source over several opened packages, and `palladion master` of a film through it with neither the GPU nor the encoder stopped at a cut. It stands on the engine that lives as long as the daemon; a frame's index is the film's, and its keys are the shot's own, so a shot at two places in a film draws once. Also for the forty-sixth: the first memory window opened only on the first frame's clean verdict (#739), a frame that asks for a margin over what earlier frames needed (#738), and a daemon's pipelines compiled on eight threads (#768). Next beside `M3`: a daemon's first video pays no pipeline compile it can avoid (the layer's cache on disk, an earlier start, the package's own pipelines first; the cinematic-rendering session). After `M3`: stepping under device pressure, the count of over-bound chunks in the job's record (`P3`), publishing inside the frame's unit, and the rest of `M4`.
  - *The hardware encoder sinks, first piece of `M4` (the render-delivery session; `N2`'s executor for the Mac).* On `main`: the NVENC sink, with held frames as repeats (#711), which writes today's file byte for byte on seven of eight film and size pairs when every frame is encoded, and the encoder opened beside the first frames, with two sessions at 1080p and one at 4K, where one session already uses both engines (#732). For the forty-sixth: its start-up (#747), the VideoToolbox sink, and strips (#754), off by default: at 4K only the strips of a picture that changed are encoded, which makes the files of three maths films 1.5 to 2.2 times faster to write on a quiet L4 for at most about 6% more bytes. Next: the strips named by `N5`'s lists of changed rows, which has missed none over four whole films; then a setting of the daemon's kept encoder. Also next, as an option of the job: 10-bit video, whose smooth gradients keep 2 to 5 times less error than 8 bits at nearly the same size (NVENC, constant QP 20); a dither at 8 bits is dropped, since the encoder rounds it away. Whether 10 bits becomes the default is the owner's.
  - *Fourth.* On `main`: the overlay node (#535), Apple's prices near the mini's figures (#687), a held overlay that builds nothing (#696), and 2D's row of output kinds (#719). For the forty-sixth: the node that evaluates formula surfaces (#744), byte for byte equal to today's on 1,160 frames of an L4. Its prices on Apple are placeholders until `N3`'s version-4 artifact, and decide only how a surface is cut.
  - *Joining them.* On `main`: whole films, 3D (#637, #646) and 2D (#689), timed through the old and the new renderer.

#### N5: The 2D Function on the New Foundation — `decomposing`

- **Purpose:** 2D at its ceiling (4.7): the integer 2D function the owner ruled in (section 9, item 5) with a CPU executor and a GPU executor that join at per-tile coverage, the fused output, coverage kept across frames, then the resolve.
- **Design:** [its own composite](2026-12-22-c12-n5-2d-function-design.md), approved by the owner at `79a1afc04`, holds its children, their acceptance and edges, and governs wherever it refines what follows. It ends the function at `Y5`, sets no limit on draws per tile, pins the composite's sRGB decode so that a 2D-only frame's final output is identical on both backends, and settles the group question (fragments at every complex pixel).
- **Acceptance (coarse; its own cut refines it):**
  - **Properties:** the visual properties of `FD15` and the Tier 0 fixtures; same-host identity from run to run.
  - **`FD15`'s two cross-backend rows are kept:** 2D-only pixels within 1 code between the backends, and equal `b_s` and entity hashes between the two hosts. The integer function is expected to meet both exactly. `FD15`'s gate on the Tier 0 GPU resolve against its CPU mirror is kept too, and compares the GPU output with the CPU executor's.
  - **Every pixel written** every frame, shown by rendering into a surface pre-filled with a poison pattern and getting identical output.
  - **One 2D function** serves 2D-only frames, the per-sample path composited with 3D (`Y5`) and render-to-texture, so a scene does not change 2D function on the frame where 3D appears.
  - **Instances of other children's properties:** the fused 2D output equals the unfused chain bit for bit on each device (`N3`'s). A pointwise package kernel's specialised form, evaluated inside the fused output, gives the same bits as its separate form (`N6`'s).
  - **Identities as ruled:** between the CPU and GPU executors and between Metal and Vulkan, shown by byte comparison of each tile's canonical record and of the output. Identity with the old path's 2D bytes is not claimed: that comparison runs under section 13's rows 2 and 3, and `G7`'s clips are compared as `NA1` says.
  - **Entity buffer:** the fused output still yields the entity buffer on request, identical between the executors and the backends. Against the old path's it is equal wherever the two functions agree on which draw shows; the pixels where it differs are counted and reported, and lie among the pixels the registered tolerance already covers.
  - **Kept coverage:** reuse never changes bytes: a frame composited from kept records equals the frame rendered directly; a standing mode recomputes every kept tile and compares; the reference is any completed frame the plan names, never "the previous frame". A tile the coverage budget cannot retain is computed in full and its retention skipped; the frame never fails and is never run again for it.
  - **Groups:** what a clip and an isolated group cost, and what it costs to keep a group's edge free of seams where it abuts a draw outside the group, are stated before `C2` builds on it.
  - **Rows:** section 5's 2D rows are retaken, and with them 4.5's two rows with the fused output. `S1`'s 4K `W-illus` margins are repeated on this function when `C2`'s layers and filters exist.
- **Edges:** `blocked-by: N2, N3, N4` to close. Its CPU children wait on nothing. Its GPU child is built and tested alone on `N4`'s overlay node (#535, on `main`), with no preset selecting it and no user render reaching it (the owner's leave). `blocks: N7, C2` (`C2`'s compositor milestone only; its curves, SVG, images, themes, rigs and Manim entries do not wait).
- **Contracts:** `NX6`, `NX9`; root `I4`, `I6`.
- **Design inheritance:** 4.3 rule 5, 4.5's two rows with the fused output, 4.7, section 5's 2D rows; `B3`, `B8`, `B10`, `B16`; spike A's findings.
  - *Binding, from `NX6`:* the 2D section is one node kind, `engine.overlay2d`. Its forms (the GPU executor; the CPU executor with the GPU composite; the composite from kept records) register as one identity group with a compare arm, every member declaring the same form on every port. The chooser's policy is per device class. Kept coverage is a private derived store used only through that group. The cost of the entity rule on the fused output is stated before `C2` builds on it.
  - *Binding, the bump-pool rule of 4.6, whole:* a pass declares its largest single request and, when dispatched indirectly, its maximum thread count, when it is recorded; a thread beyond that count returns before touching memory; a refused thread asks no more and adds the rest of its demand once; and no kernel loops or retries.
  - *Advisory:* a growing stroke arrives as the same resource with one more segment (4.4's ranged geometry), so its coverage could be kept for the unchanged part and only the tiles rebuilt that the new segments, the changed join at the old end and the end piece reach, each from that tile's complete segment list in index order. It holds for strokes and not for fills of an open path. Its worth is measured on a traced-path scene first.
  - *Advisory, from [the edit-reuse findings](../ledgers/2026-12-14-c12-edit-reuse.md) and [the reassessment](../ledgers/2026-12-14-c12-execution-ceiling.md):* a change dirties its old and its new footprint, and every draw meeting a dirty tile is rebuilt in paint order. A translated solid axis-aligned rectangle of unchanged paint leaves out the tiles strictly inside both of its positions, without which a moving full-screen sky dirties the whole frame. A result is copied into a complete fresh layer, with no chain of earlier ones. Broad motion takes fresh work: real parallax still rebuilds 98.5% of the segments.
  - *Advisory, from 4.6:* the fused output's render passes on one target stay adjacent, so that they can become one rendering instance.
- **Required:** required for parent acceptance.
- **Status:** `in-flight`. Its children, in order: **F**, the function, its oracle and checks (#642, on `main`); **P**, the CPU executor (#645, #660, #675, #683, #690, #691 and #692, on `main`; tiles and segments are kept between frames); **G**, the GPU executor and the node (its plan, #650, is on `main`; built and reviewed with the choice between the executors for each frame, for the forty-sixth); **O**, fused outputs, **R**, reuse, and **S**, the switch and the rows (after G). Of its requests to `N3` and `N4`: A is #676, C is #688, B and D are designed when O and R near them, E needs nothing, F is the loop's publish-or-keep rule: #656 started it, for masters only, and O waits for the loop's remaining row (edit jobs, steps, and the proof on the fused arm), with `N3`'s elision information.

#### N6: Package Shaders — `plan`

- **Purpose:** A package carries compiled Slang (4.11): the resource kind, the builder's compile with the pinned compiler, the five-part checker, the daemon's load with pipelines warmed at open, and the two compiled forms of a pointwise kernel.
- **Acceptance (coarse):**
  - **A test extension point of its own:** a pointwise test kernel on a test node is the extension point this child's compile, checker and load are proved on, so none of them waits for `C2`'s paint point.
  - **Build and refusal:** a package with the test kernel, a data node and a whole-frame effect written in Slang builds, and the checker refuses a package for each of its five classes of fault, with a diagnostic that names the source line: in the builder for the parts that need no GPU, in the daemon before the package's first full frame for the parts that are a probe on a device (`B15`).
  - **Same pictures (closes after `N4`):** a package with a whole-frame effect and a data node renders identically on both backends within the registered tolerance; a package shader never receives a pointer (`B6`); emitted arithmetic is marked no-contraction (#261).
  - **Specialised form:** the check that a pointwise kernel's specialised form, evaluated inside the fused output, gives its separate form's bits is `N5`'s instance.
  - **A repeated kernel (4.11):** a package whose data node runs a kernel `k` times builds and renders, with `k` an expression of a parameter and of the output's extent, so that the same package renders with a different pass count at two output sizes and has one frame key at both. Shown on a test kernel of this child's own (a flood or a chain of halvings): the product equals the same passes written as `k` separate nodes, bit for bit; the passes between use two textures and appear in no key and no store; a kernel that declares itself done gives the bits of running all `k`; a count above the stated maximum, and a previous-pass binding outside a repeated kernel, are refused by name. The binding of a field to the node's own previous step (4.12's baked recurrence) is refused by name until Phase 2.
  - **Extension points:** the points for stages 1 and 6 exist. `C2` adds the paint and filter points, `C4` the look hook, `C5` the material point with `B14`'s signature.
  - Compile time in the build and pipeline warm-up at open are reported.
- **Edges:** `blocked-by: N2, N3`; its render check closes after `N4`; needs the schema owner (the new resource kind) and `C3` (the SDK's extension points); changes in the builder's paths, the shader toolchain and the dependency lock go as the ledger's shared-files table says; `blocks: N7, C2, C4, C5`.
- **Contracts:** `NX6`, `NX9`; root `I2`, `I5`, `I6`; `X1`.
- **Design inheritance:** 4.11, 4.12 (what generality costs); `B6`, `B14`, `B15`, `B19`.
  - *Binding, from `NX6`:* the three signatures (a data texel at stage 1, a frame effect and a frame filter at stage 6) live in the Slang module this child publishes. Its resource kind carries the identity and reach expressions and each texture field's binding. Its builder checks the 80-byte cap. A package's specialised forms register as fused forms when the package opens, and only where the blob was built against the running engine build. A package kernel's entity rule is `keep`. The plan's author compiles the signatures' final spelling on both targets, and a spelling that must change goes back to `N3` before this child lands code.
  - *Binding, the route into a running engine:* a registry made over the engine's base snapshot, `add_implementation`, `freeze`, then the pipelines warmed, all off every frame's path. The Kernel evaluator of `engine.expr_surface` uses it first; this child extends it and adds no second one. An emitted module's id carries its structure and its emit options.
  - *Scope:* this child is above the package in part (the resource kind, the builder, the SDK) and is the one exception to section 19's rule.
  - *Advisory, a parameter set over the cap* (to settle before `C3`'s SDK fixes the author-facing rule). 4.11 says a larger set of values rides in a texture, which today means the author packs one by hand, and an animated set over the cap has no stated route at all. Two candidates, neither built. The engine's wrapper loads an oversized block from frame memory through an address under its own root-pointer convention and hands the author's type its values, so the author's code still holds no pointer, and the checker's second part tells the wrapper's load from the author's module. Or the builder packs a data texture and the wrapper unpacks it. The cost of each beside a pushed block is measured before one is chosen (pushed parameters against a texture were within 0.6% on the mini).
  - *A package's Metal form* follows 4.6's cold-start order. The checker's parts read the text and the SPIR-V, never the library.
  - *What specialising buys:* a package's frame effect as a separate kernel before the encode took 46 to 49% more GPU time than the form specialised into the encode, at three sizes on the mini.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by N2, N3)`.

#### N7: Cut-Over and Removal — `plan`

- **Purpose:** Move every production caller onto the new path, retake the gates, remove `cpp/rhi/` and the old frame path.
- **Acceptance:**
  - **Gates:** `NA1`, `NA4`, `NA6`, `NA7`; the properties of `G3`–`G6` retaken on the new path beside `C1`'s recomposition rows (`G3`'s by `N2`'s battery, which runs a native-path pass, where one is built, under derived synchronisation with three frames in flight, the staged-copy test, and the second queue's tests where one is built; `G4`'s with the ported `encode-check`, `G5`'s through `N1`'s bridge from the hand-built snapshots, `G6`'s on the new keys).
  - **Videos on the new forms:** every Phase 1 video made on the present path (`C10`'s first) is rendered again through the new path before the old one is removed; its package does not change, and it is compared with its present-path render under the reference harness's registered tolerances. The root publishes `X1`–`X6`'s first version "after the Phase 1 videos have shipped on them", and this is what makes that true of the forms it publishes.
  - **Removal:** every caller resolves its preset through `cpp/graph/`'s registry before `cpp/rhi/` goes, and the registry there and the `ResolvedPreset` table go with it; `FrameSnapshot` and the full evaluation path stay as the self-check oracle.
  - **Clipped in-view draws** are placed with `N1`'s own composed transform, with the regime its plan names (a translation near 2^31 under a group scaled by 2^32) as a named test. If production's transform is kept instead, writing every clipped in-view draw as its own geometry becomes a row.
  - The final rows of section 5 are recorded in `perf/`.
  - **3D transparency on `apple_tile` keeps its fragments in tile memory, or a measurement shows it need not** (entry condition). 4.8 names fragment lists in tile memory as Apple's exact transparency, and the old path has them (`cpp/render/tier1/src/tile_mtl.mm`); `view3d` registers the per-pixel list form on both device classes. On the old path at 1080p and 8 steps the mini took 70.35 ms with the tile form and 117.83 ms with lists; the new path is untimed. The old path is not removed while the new one's 3D frame on the mini is slower than it for this reason. `N2` gives what the form needs (`M5`), and the advisor session builds it in `view3d`.
- **Edges:** `blocked-by: N4, N5, N6`; closes after `C7`'s chunk milestone and `C11`'s harness; `blocks: —`.
- **Contracts:** all of `NX1`–`NX9`.
- **Design inheritance:** 4.1 (principle 5), section 10; `B2`, `B16`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by N4, N5, N6)`.

The output stage (4.9) is not a child here. Its hand-off is `N2`'s and `N4`'s; its sessions, repeats and chunks are `C7`'s.

## 15. Cross-child contracts, paths and gate jobs

| Id | Contract | Owner | Binds | Replaces or amends |
|---|---|---|---|---|
| `NX1` | the frame description | `N1` | `N3`, `N4`, `C2`, `C4`, `C5` | `Y3`'s `FrameSnapshot` as the renderer's input (the snapshot stays as the oracle's form) |
| `NX2` | leaves, section hashes, the frame key, the render key and the render epoch | `N1` (leaves), `N3` (the graph's hash) | `N4`, `C2`, `C4`, `C5`, `C7` (chunk keys), `C11`, `C6` (through `keys`), `C3` (`V3`) | `Y3`'s key composition; every cached frame and chunk misses once |
| `NX3` | the layer's interface | `N2` | every pass; `C2`, `C4`, `C5`, `C7`, `C9`, `C11` | `Y4`'s RHI half |
| `NX4` | the instantiated pass graph | `N2` (form and derivation) | `N3`, `N4`, `N5`, `C9` | the RHI's per-pass declarations as the synchronisation input |
| `NX5` | the encoder-surface hand-off | `N2` (the class), `N4` (the ported sinks and `encode-check`) | `C7` | `Y11`'s hand-off primitives |
| `NX6` | a node | `N3` | `N4`, `N5`, `N6`, `C2`, `C4`, `C5` | `Y10`; `C4`'s "interface through which a 3D pass supplies its resolved buffers" |
| `NX7` | a job | `N4` | `C7`, `C8`, `C11`, `C9` (hardening) | amends `Y8` and `FD14`, and the root's "serialized local job queue" |
| `NX8` | the resolved preset, registration and device classes | `N3`; `N2` (the enumeration of device classes) | `C4`, `C5`, `C9`, `C11` | `Y4`'s preset and variant half (`preset.h`), which `N7` removes with that directory |
| `NX9` | residency | `N4` | `N1`, `N2`, `N5`, `N6`, `C5` | new: the old path re-opens the package for each job |

**`NX1`.** The description's records, sections and canonical-by-value rules; the one function that composes a view-group draw's transform; the rule that a draw past `K5.d`'s switch is written per step and not composed (4.3); and the pin a worker holds on what it references. A step copied out of a description owns nothing: it is readable only while its description, or the generation current when it was read, is held. A cache over steps is keyed by hash value and never by a step's address.

**`NX2`.** Leaves, section hashes and the digest of the section list are `N1`'s. The frame key is the graph's Merkle hash over those section hashes, taken at the picture node, the last node before the output encode. The output encode, a cache write, the sink's kind and entity ids are roots outside it. The render key and the render epoch are built from it by `N3`. The render epoch covers every library whose code can change a frame's bytes, the platform's math library included, by static linking from a pinned source or by the library's identity entering the epoch as an input under its own domain string. `N1`'s plan says which, per function (`D12`); `N4` and `N5` state the same for the CPU code that runs after the description. The output format of `palladion keys` and `palladion frame` is kept.

**`NX3`.** Arenas and classes, the table, declarations, recording, submission and serials, completion events, errors per submission, budgets (`gpu.h`). A draw or dispatch has one pushed block of 128 bytes.

**`NX4`.** What `N3`'s lowering produces and `N2`'s derivation consumes. `cpp/gpu/include/palladion/gpu/pass_graph.h` has the form and its rules, `N2`'s plan the reasons, and the lowering's checks are `L5` in `N3`'s. Three points reach past the two of them: an access is `Read`, `Write` or `ReadWrite` and there is no fourth value; an overflow is judged by the owner's verdict per segment, and not rejecting is a legitimate verdict for one private to a frame; and a rejection does not reach back to what an earlier segment settled.

**`NX5`.** The layer's hand-off ends the renderer's use of a surface. Giving the surface to the encoder is the frame loop's act after completion, once it has judged the frame, so a rejected frame is rendered again into the surface it still holds. The ring's depth bounds frames in flight. `FrameSink`'s meaning is kept, so what is written above it carries over.

**`NX6`.** A node's declared types, parameters, identity condition, reach, its rule for the entity buffer and its reuse, and per input port the list elements whose ids it reads; a port that reads another frame, which names a node the reading frame's graph holds; its implementations and what each declares to the plan (needs, identity group, forms, the judge, and whether it is regional); fused forms; the per-segment verdict handed to `N4`; and for a package kernel its Slang signature per extension point and the cap on its parameter block (80 bytes, handles included). The 3D pass's buffers for the composite are a product under this contract, in the form `y10.v1`. Its text is `N3`'s plan, section "NX6", with the header under `cpp/graph/`.

**`NX7`.**

- A job has a priority class (edit or master: its kind's by default, the request's optional `priority` field where given) and a budget. The scheduler promises the edit loop a bound on the estimated master backlog ahead of an edit's first submission.
- Crash-only stays the one recovery mechanism, so a client whose executing job passes its deadline may still end the daemon, as `FD14` says. A job ended with the daemon loses at most what was not durable and is resumed by its client, by drawing again or from the frames in the frame cache (section 14, `N4`, Recovery).
- Jobs reserve their output paths, and a counted backend error stops a job's output at once (section 14, `N4`).
- The paths a job may read and write are stated as the code has them (`jobs.fbs`: absolute, or relative to the output root; `resolve()` accepts any absolute path), since no process is a trust boundary.

**`NX8`.**

- The device classes are `apple_tile` and `vulkan_core`, the second covering the L4, the Vulkan-on-Metal pre-flight and the CPU driver. The facts a device reports beside its class may set tuning and splits only and never a bit.
- `FD8`'s rule stands: the resolved choices that can change a bit are in the preset key. A field is tuning, and outside it, only with a standing sweep that shows equal bytes.
- Resolution is by device class, into `ClassPreset`, whose canonical hash is the preset key: a preset's line is per node kind and device class, an ordered list of identity groups, each of implementations that cannot differ in a byte. A need beyond the class fails by name instead of falling through to another variant (`cpp/graph/include/palladion/graph/preset.h`).

**`NX9`.** The map from a resident resource's content hash to its table index, lazy upload, eviction under the memory budget, and pins held across concurrent jobs. Its form is in section 14, `N4`'s third part.

**Paths and gate jobs.** No two children edit one file. `C12` creates its own new directories, and this document's writer allocates paths among `N1`–`N7` below. `C1` is closed: the below-package files it owned are `C12`'s, and the rest (`deps.lock`, `CMakePresets.json`, `tools/`, `cpp/ir/`, the top-level build) are assigned by the interface ledger's writer per request, as the ledger's shared-files table says. A new directory's entry in the top-level build is such a change.

| Child | Paths | Gate jobs |
|---|---|---|
| `N1` | `cpp/scene/`, `ci/jobs.d/n1.toml`, its plan and report. It edits no file under `cpp/eval/` or `cpp/curve/`, and compiles against `cpp/eval/src/scene_impl.h` and the kit headers of `cpp/eval/tests/` read-only | `scene-values` (in `premerge`: every workload in full on `cross`; on `mac` the supported scenes in full and each workload's first frames) |
| `N2` | `cpp/gpu/` with `metal/` and `vulkan/`; `shaders/gpu/` for battery kernels; `ci/jobs.d/n2.toml`; `deps.d/n2.lock`; its plan | `gpu-battery` (hosts `mac`, `l4`, `linux`; beside `rhi-battery` until `N7`); on demand `gpu-fuzz`, `gpu-stress`, `gpu-hang`, `gpu-indexed`, `gpu-rows` |
| `N3` | `cpp/graph/` (`N6` under `kernel/`); `shaders/graph/`; `ci/jobs.d/n3.toml`; its plan and report | `graph-check` (hosts `mac`, `l4`; `linux` is an open row of `N3`'s); on demand `graph-cost`, `graph-fuzz`, `graph-rows` |
| `N4`, first and second parts | `cpp/render/regions/`, `cpp/render/view3d/`, `shaders/regions/`, `shaders/view3d/`, `ci/jobs.d/n4-motion.toml`, `ci/jobs.d/n4-view3d.toml`; `cpp/render/source/` until the loop's `M3` takes it over | the on-demand jobs `n4-motion`, `n4-view3d-*`; the standing whole-frame comparison |
| `N4`, third part | `cpp/render/loop/`, `shaders/loop/`, `ci/jobs.d/n4-loop.toml`; `cpp/daemon/jobs/` for every frame job (render, frame, sheet, encode, pick and keys); the ported sinks in `cpp/media/` under new file names, with the targets `pld_media_io` and `pld_frame_cache`, so that the on-disk format has one writer. `sink.h`, `cpp/daemon/core/`, `cpp/daemon/cli/`, `python/palladion/client/` and the `Y8` wire change by request to the Phase 1 writer | `engine-parity` (new path against old); `encode-check` carried |
| `N4`, hardware encoder sinks | `loop_*` files in `cpp/media/`, `cpp/gpu/**/export.*`; the padded output form in the third part's `outputs.*` with that part's author | `encode-check` |
| `N4`, fourth part | `cpp/render/overlay2d/`, `cpp/render/exprnodes/`, `shaders/overlay2d/`, `shaders/exprnodes/`, `ci/jobs.d/n4-2d.toml` | its on-demand jobs |
| `N5` | `cpp/render/coverage2d/`, `shaders/coverage2d/`, `ci/jobs.d/n5.toml`; it changes `cpp/render/overlay2d/` only to register its group, and `cpp/render/regions/` for the pinned transfer | `tier0-parity`; a member of `xbackend` |
| `N6` | `cpp/graph/kernel/`; the resource kind in `cpp/ir/` through the schema owner; the compile in `cpp/daemon/jobs/`, `tools/shaders/` and `deps.lock` by the ledger's table; `python/palladion/` through `C3` | `shader-check` |
| `N7` | removes `cpp/rhi/` and the old frame path (`cpp/render/frame/` and the recording halves of `cpp/render/{tier0,tier1,expr,delegate}/`) as each is replaced; what is kept there stays (`abi.h`; the CPU builder and the CPU mirror, as oracles) | `premerge` on the new path |

## 16. Ordering

```
N1 frame values ───────────┐
N2 GPU layer ──────────────┼──► N3 frame graph ──► N4 frame production ──► N5 2D function ──► N7 cut-over
                           │           │                  ▲
                           │           └──► N6 package shaders ──────────────────────────────► N7
C7's chunk milestone; C11's harness ─────────────────────────────────────────────────────────► N7 closes
N4 frame production ─────────────────────────────────────────────────────────────────────────► N6's render check closes
```

- `N2`, `N3` and `N4` run side by side now, each serving the others' requests; the order within each is its Status.
- `N5`'s CPU children wait on nothing. Its GPU child needs only `N4`'s overlay node, which is on `main`. It closes after the loop.
- `N6` can start when `N2` and `N3` have closed the parts it builds on, and runs beside `N4`; its render check closes after `N4`.
- `N7` is last. It cannot close before `C7`'s chunk milestone and `C11`'s harness, because `NA4` retakes section 5's finished-file rows on `C7`'s chunks and records every row with `C11`'s one command.
- `C5`'s design can be grilled against `N2`'s interface now, before `N4` lands.
- `N3` proves fusion, reuse and insertion on synthetic graphs with test kernels; each real instance is checked in the child that builds it.

## 17. Verification

**Reviews.** Each plan child's execution document gets the `doperpowers:adversarial-reviewer` agent's buildability read. Whole-branch `doperpowers:review-code` is at `high` for `N1`–`N5` (a wrong key serves a stale frame with no error) and `medium` for `N6` and `N7`. Recomposition gets an integration review at `high` over `NX1`–`NX9`, then a scale review. A set of rows offered for one landing is built together, all targets, before it is offered, and a row that changes a public interface lists what it adds and who implements it outside its directory. `N3`'s evidence is taken at the head merged with its predecessors; after a landing's rebuild it stands only if the trees under `cpp/` and `shaders/` are identical.

**Timed rows (binding on every child):**

- The row's manifest states whether the validation layer was on **as read from the device** the tool made, not from the tool's source.
- A row that starts Python inside a gate job writes the SDK's bytecode first (0.50 s against 0.135 s a start on the L4).
- **A before-and-after figure is an interleaved pair taken in one sitting on one machine**, never two rows from different sittings: one unchanged path swung by 11% between sittings on one L4.
- **The guard.** A timed script runs under `tools/measure --quiet-gpu`, which holds the measure lock, refuses (75, nothing measured) when others are using the GPU, and marks the artifact refused when they are at the end. It also refuses by name while a `palladiond` other than the job's own or any other Palladion test or render binary is alive.
- **An isolated submission on the L4 runs at a low core clock**, so a row of short, spaced submissions samples or holds the clocks (`nvidia-smi`'s performance state and clocks) and says which.
- **A timed sweep that calibrates a cost** follows `cpp/graph/check/include/palladion/graph/check/calibrate.h` and, on Apple, `keep_awake.h`: a warm-up, two passes, each point at its slower one, and a sitting that is accepted or refused whole. What is sealed is points, samples, the preflight, the guard's reads, commit counts and the device's facts; fits and verdicts are recomputed offline.
- *The old path's figures to compare with*, validation off, are in [`C1`'s plan](../plans/2026-12-05-p1-c1-foundation.md) (the fixture's cost a frame through the daemon's path, and the pipelined tier0-replay rate). A child that compares against the mini's Tier 0 GPU time takes the old path's figure in the same session, because it now reads about half the recorded one, unattributed.

**GPU runs on hardware (binding on every child):**

- New GPU code meets validation on an executor before it runs there unvalidated. The one named exception is pooled command-buffer reuse on Metal (4.6).
- An unvalidated pass never runs on an executor whose validated pass failed at the same head. So the validated battery is a gate run of its own, and nothing after it is launched until its result has been read.
- A Metal failure that names `MTL4CommandQueueErrorDomain` error 1 (Timeout) is issue #341's: it is reported with its case, nothing is changed and no test retries. The Phase 1 writer rules a rerun, one only, and both results are recorded.

**CPU comparisons between two binaries (binding on every child's CPU row).** Link layout alone moves these paths by up to 30% across links of one source, so a gap between two heads measured on one link each is not read as code. Heads are compared by the distributions of their seed medians over randomised `lld` links (function sections, shuffled sections), at least twelve seeds a head for a gap of a few percent, interleaved by seed, the host alone, one repeat a seed. No layout tool tried narrows the spread enough to replace this. A row that carries production records the transparent-huge-page mode and the C library's version and tunables. A count shows that work was removed, not that time was.

**The thread-sanitize preset sees C++ only.** The Rust typesetting library is linked uninstrumented, so a hand-off through it is invisible to ThreadSanitizer, and a report on memory handed across it is not evidence of a race by itself. It is decided by a build of that library with the sanitizer on; a suppression is not a decision.

**A stored package is rebuilt when the schema version moves.** The container refuses a package whose schema version differs from the binary's. A lane rebuilds what it keeps at a head that includes the landing before a key, verify or scene-values run reads it, and names the rebuild in its evidence. (Version 36, which removes the runtime binding time, landed with #657.)

**Amendments above this document.** The root and Phase 1 amendments of section 6 are written by the Phase 1 spec's writer from this document's proposed wording, the rest of them no later than `C12`'s recomposition.

## 18. Risks & Mitigations

- **The old path drifts while the new one is built beside it.** Correctness fixes still land there. Each one that changes the per-frame path is listed in the interface ledger with the child here that must carry it, and a change to a file `N1` mirrors trips a digest check in `scene-values`.
- **Identity with the old path is claimed where the arithmetic changed.** `B16` requires a tolerance registered in section 13 before the run.
- **Speed against the old renderer** (L4, 2026-12-22, natural clocks). *3D*, Classroom at one step, which is what every preset uses: 3 to 6% above the old renderer's steady rate at 1080p and 4K. An opaque frame written straight from the raster (the forty-sixth) takes the loop's own 4K rate from about 230 to 500 with frames kept on the card, and from 155 to 222 into CPU memory. At eight steps the forty-fifth's rows take it from 84.3 to 123 frames a second at 1080p and from 20.4 to 31.7 at 4K, and one resolve thread a pixel (the forty-sixth) to about 44. Of the 4,867 frames with 3D in the supported scenes and `C11`'s shots, 954 can take the raster form and 3,445 are stopped only by something translucent, so glass is where 3D goes next. *2D*, scene to finished file through the encoder sink with runs of equal frames: faster on all four films at both sizes, 2 to 3 times at 1080p and 1.5 to 2.3 at 4K. With `N5`'s node (the forty-sixth), two sessions at 1080p finish 2,310 to 2,550 frames a second on mathematics and 833 on heavy illustration, against 400 to 720 and 43 today, and 4K films run 2 to 4.5 times as fast; the encoder alone is then the limit on mathematics, so `N5` does not write into the output directly. *An eleven-minute film* of real shots at 1080p, to a finished file: 188 s with the old renderer, 22 with the loop and today's 2D pass, where the pool's CPU time is the limit and most of it is that pass's strips; `N5` takes about a third of that CPU time. At 4K a change is judged on the whole film at natural clocks: the card can sit at its power limit, where a change that saves time but no energy gains little. The 3D passes are untimed on the mini, where `N7`'s entry condition guards the tile-memory form.
- **The first video does not wait for this foundation.** `C7`'s assembly, chunks, muxing, audio, media-in and frame-range workers run on the present sinks; its encode sessions, hand-off and repeats wait for `N2` and `N4`. `C10`'s first video runs on the old path and is rendered again on the new one under `N7`. The cost: chunks made before the cut-over miss once.
- **A Metal kernel that loops on corrupt data can hang the GPU for minutes.** Metal work that can hang runs on the mini under a watchdog, never on the MacBook.
- **Two meanings of one name.** `G2` is `C1`'s gate; spike A's findings and the older ledgers use the same name for the integer 2D function.

## 19. Deferred / Out of Scope

**Deferred (may return):**

- coverage reuse beyond what `N5` needs;
- descriptor heaps; frames per submission as a tuned per-device setting; suspend and resume of a render pass (4.6);
- the product disk cache beyond frames (`N3` defines its key, with the sample-range part reserved for Phase 2's partial frame, and builds none);
- everything of 4.13 beyond its rules;
- baked recurrences (4.12 fixes their key rule and binding; Phase 2 builds the bake job and its storage);
- a repeated kernel whose passes read levels kept from earlier passes (a pyramid with skips, a V-cycle). The repeat form of 4.11 gives a pass only the pass before. With a fixed level count an author writes separate nodes; with a count that follows the output's size only an engine kind can. The candidate when an author needs it is an extension point (an engine kind generic over the author's down and up types), not a wider repeat form;
- the speed-ceiling machine's rows (`C11`'s).

**Explicitly out of scope:** anything above the package, with one exception, `N6`, which adds a resource kind, a builder step and SDK extension points through their owners; DirectX and Windows; the master's encoder defaults (`B18`); a web player, which is not planned; checks of finished files on phones, upload sites or further players.

## 20. Tracking Map

> **Approved direction:** `c9c3be378`. **Approved cut (sections 12 to 20):** `c9df13096`. **2D's identities (section 9, item 5):** ruled on the design at `09639f552`. All by the owner, 2026-12-11.

| Child | Grain | Artifact | PRs on `main` | Status |
|---|---|---|---|---|
| spike A | `spike` | [findings](../ledgers/2026-12-10-archrev-tier0-native-findings.md) | — | `done` |
| spike B | `spike` | [findings](../ledgers/2026-12-10-archrev-gpu-layer-findings.md) | — | `done` |
| spike C | `spike` | [findings](../ledgers/2026-12-10-archrev-frame-values-findings.md) | — | `done` |
| spike D | `spike` | [findings](../ledgers/2026-12-10-archrev-encode-ceiling-findings.md) | — | `done` |
| `N1` | `plan` | [plan](../plans/2026-12-11-p1-c12-n1-frame-values.md) | #288, #334, #350, #381, #421, #462, #496, #523, #524, #525, #537, #564, #581, #631, #745 | `in-flight`; what remains is in its Status |
| `N2` | `plan` | [plan](../plans/2026-12-11-p1-c12-n2-gpu-layer.md) | #289, #319, #328, #331, #375, #391, #408, #425, #436, #455, #501, #503, #504, #536, #539, #544, #570, #515, #627, #634, #667, #698, #700, #702, #703, #722, #740, #742 | `in-flight` |
| `N3` | `plan` | [plan](../plans/2026-12-11-p1-c12-n3-frame-graph.md) | #307, #313, #346, #351, #373, #377, #378, #387, #396–#399, #401, #403, #405, #406, #413–#418, #528, #538, #540, #541, #545, #546, #552, #580, #624, #633, #672, #676, #688, #695, #699, #717, #743 | `in-flight` |
| `N4`, first and second parts | `direct` | the advisor session's ledgers | #359, #367, #374, #379, #388, #393, #490, #569, #612, #641, #636, #647, #651, #652, #637, #646, #681, #694, #709, #724, #728 | `in-flight` |
| `N4`, third part | `plan` | [plan](../plans/2026-12-14-p1-c12-n4-frame-loop.md) | #419, #451, #463, #483, #498, #551, #588, #625, #626, #643, #656, #668, #671, #678, #697, #701, #705, #706, #711, #708, #713, #718, #721, #725, #730, #731, #732, #733, #746, #749 | `in-flight` |
| `N4`, fourth part | `plan` | [plan](../plans/2026-12-14-p1-c12-n4-2d-nodes.md) | #395, #535, #687, #689, #696, #714, #719 | `in-flight` |
| `N5` | `decomposing` | [design](2026-12-22-c12-n5-2d-function-design.md) | #642, #645, #650, #669, #660, #675, #683, #690, #691, #692 | `in-flight` |
| `N6` | `plan` | `docs/doperpowers/plans/2026-12-11-p1-c12-n6-package-shaders.md` | — | `not-dispatched (blocked-by N2, N3)` |
| `N7` | `plan` | `docs/doperpowers/plans/2026-12-11-p1-c12-n7-cut-over.md` | — | `not-dispatched (blocked-by N4, N5, N6)` |

A child's Status line in section 14 is the one statement of where it stands.

## Outcomes & Retrospective

Pending — written when this child closes, after its recomposition against `NA1`–`NA7`.
