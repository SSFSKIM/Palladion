# Phase 1 — Studio Visual Core (2026-12-05)

> **Parent:** `docs/doperpowers/specs/2026-12-05-palladion-design.md`, child `P1`, `parent-pin: 3b8741bd7393ecb99ec8d620e83bacec915feca5 (sha256:17c6954a587a37fd0d0d24f0f7c68e1bfcaf2d77b70b806d3a75d2721ea4b1ed)`. **Level name:** Phase 1. Children dispatch per their grain hint, each carrying its section as its spec; every child artifact (plan, spike findings, ledger, PR, or ticket) opens by citing this document (path + child id + parent pin).

## Purpose

Build the engine for the daily workload: mathematics, 2D illustration and some 3D, narrated, with occasional generative cuts. When Phase 1 closes, an automated studio pipeline authors a video as a program of sections in declarative Python, iterates on a section in about one second, materializes speech and generative media under a lockfile, and renders narrated 4K60 masters on macOS Apple Silicon (Metal 4) and Linux GPU (Vulkan 1.3/1.4), re-rendering only the sections an edit touched.

Phase 1 is done when three real videos, written by agents holding only the shipped guide, have gone through it and the owner has looked at them; when its speed has been measured on pinned workloads and pushed until further rounds stop paying; and when the correctness, portability and trust checks below pass. At Recomposition the cross-phase contracts `X1`–`X6` of the root spec freeze on that evidence.

Terms (`Section`, `Program`, `program manifest`, `frame key`, `render key`, `render epoch`, `blob store`, the three trust roles) are defined in the root spec.

## Parent-Level Acceptance

All five hold on the Apple M1 Max (Metal 4) and on the Linux reference machine (Vulkan, `P1-D5`).

1. **A1 — Three real videos.** Agents author, from briefs and holding only the shipped guide, stubs and CLI:
   - (a) a narrated mathematics video of at least 8 minutes with real synthesized speech;
   - (b) a Kurzgesagt-style illustrated explainer of at least 3 minutes;
   - (c) a mixed video of at least 2 minutes with Tier-1 3D mathematics and at least one real conditioned generative video cut.

   Each builds to closed `ScenePackage`s and a program manifest, passes `lint --strict` with zero errors, and renders a 4K60 master with loudness-normalized narration and a caption file.
   - **Scheduling:** every visual cue fires within ±1 frame of its cue timestamp in the lockfile.
   - **Speech sync:** on at least 20 hand-labelled cues per video, including cues in a section that follows a transition or an audio tail, the visual event lands within the tolerance `S4` registered of the spoken word in the decoded master audio.
   - **Owner review:** the owner reviews each video. A note describing something the engine did wrong becomes corrective work before closure. A note on content or authoring taste goes to the guide and the briefs and does not block.
   - **Recorded, not gated:** agent wall-clock, build attempts and provider cost per finished minute.
2. **A2 — Speed, measured and pushed.** No number here passes or fails (`P1-D8`).
   - **The performance record** exists for both reference machines on the pinned workloads of `P1-D5`: edit-loop time (plain `python3` → IR → solve, layout and lint → 12-cell contact sheet, warm, including an edit that changes an `ExprIR` expression); render throughput at 4K60 master and 1080p preview settings; encode throughput per encoder; end-to-end throughput; incremental rebuild time; and the speedup over Manim CE rendering the content of `W-math` at the same resolution.
   - **Tracking:** the pinned workloads run on every merge, and a slowdown beyond measurement noise is reported to the child whose merge caused it.
   - **Convergence:** optimization stops when two consecutive profile-driven rounds each gain less than 5% on every pinned workload. The record then states what limits each workload.
   - **Incremental render** (a property, not a speed): after an edit to one section of video (a) that leaves its exports unchanged, the master rebuild re-renders that section only and reuses every other section's encoded chunks. After an edit that changes an exported exit pose, the importing section rebuilds as well, and no other.
3. **A3 — Visual correctness.** The reference suite of root `I4` passes on both backends and in the core-WebGPU conformance lane:
   - abutting flat shapes show zero conflation bleed and at least 48 dB PSNR against the 2D coverage reference;
   - an opaque display-referred sRGB colour is byte-identical on sRGB-encoded output, and within ΔE2000 of 1 under the declared output transform on Rec.709 video, Display P3 and PQ HDR10, on `Screen` and `PlanarInWorld`;
   - GPU colour matches OpenColorIO's CPU processor for AgX and ACES 2.1 within one code value at 8 bits;
   - a 12-layer translucent stack equals sorted back-to-front compositing, including coplanar layers from distinct draws; a preview that caps layers reports it;
   - the resolve fixtures pass: `TM(mean L)` with no overlay; the swapped-backdrop pair read as two shutter steps (`0.50` and `1.00`); a label riding a moving emissive object leaves no leak along the trail; a display-referred in-world card at 2-of-4 samples on a silhouette;
   - a large circle of confusion renders as smooth bokeh with no ghosting;
   - analytic 3D fixtures (white furnace, Lambert sphere, grey card at known EV) pass; Khronos glTF sample models and the in-scope resvg tests pass at tolerances registered in `C9`'s plan before its first run; equation layout stays within the tolerance registered in `S2`'s section; plots of `tan x`, `1/x` and `floor x` do not connect across discontinuities;
   - per-entity coverage returns 0 for a fully hidden focal object, `t` behind an occluder of transmittance `t`, and correct fractions for two overlapping focal spheres;
   - the two native backends agree with each other on every fixture within the tolerance registered in `C9`'s plan.
4. **A4 — Reproducibility and portability.**
   - **Second machine:** a program manifest, its `.pldn` packages and their complete blob closure (materialized media and imported assets) render, assemble and caption a master on a machine with no Python interpreter, no network, no project checkout, an initially empty asset cache and the origin machine unreachable. Frame count, cue schedule and captions equal the origin's.
   - **Same host:** raw frames are bit-identical between cached and `--no-cache` renders, between monolithic and shuffled random-access renders on cold caches, and across non-aligned shards (`0:137`, `137:419`, `419:600`) of a section with a moving baked rig.
   - **Chunks:** the stream-copy concatenation of encoded chunks decodes to exactly the concatenation of the separately decoded chunks, with the right frame count and continuous timestamps. With the lossless archival codec it decodes to the raw frames bit-for-bit.
5. **A5 — Trust and spend.**
   - **Brokered profile:** with the materializer running under another principal, a section script cannot read provider credentials, cannot write the ledger or the blob remote, cannot create an approval record, and cannot cause a paid request except through a declared generation node. A lockfile entry naming a missing or mismatching blob is rejected.
   - **Local profile:** the documentation states that it provides accident containment only.
   - **Spend:** two concurrent refreshes racing for one remaining attempt make at most one provider call; a request beyond the per-asset attempt cap is refused; a dropped provider reply enters `UNKNOWN_PENDING_RECONCILE` and is not resubmitted; a crash on either side of the durable acknowledgement loses no paid completion on providers that support recovery by client identifier (`S4`); a second build that would change a speech request fails with `SPEECH_REQUEST_DRIFT`; a final-tier request without an approval record is refused.
   - **Binding identity:** two sections that use the same local node name keep separate bindings through a reorder and an unrelated edit of each; nothing is lost, swapped or re-spent.
   - **Fresh clone:** with an empty ledger and asset cache and access to the blob remote, materializing one new asset keeps every existing binding and re-spends nothing.
   - **Conditioning:** an unrelated edit, and a render-epoch change that leaves the pixels identical, both reuse the asset. A render-epoch change, a changed input blob, or a moved keyframe that visibly alters the conditioning frame raises `STALE_CONDITIONING`, as does a prompt edit. Accepting a stale asset re-pins it without spending. None of these spends by itself.
   - **Authoring guards:** in the production SDK, `float()`/`bool()` on each of the five forbidden cases of root `I1` raises its diagnostic before the script can branch on the value, and succeeds on a `Constant`; a `Time × RuntimeInput` value entering a baked sink fails with `RUNTIME_INPUT_IN_BAKED_SINK`.
   - **Hardening:** an IR referencing a path outside declared roots is rejected; a helper panic, hang and runaway allocation each leave the daemon serving the next job on both operating systems; sanitizer builds and fuzz corpora for the third-party-format parsers run clean.

## Design

Phase 1 inherits `I1`–`I6` from the root. The rules below are local to Phase 1.

### P1-D1. Repository Layout (advisory — owned by `C1`)

- `python/palladion/` — the authoring SDK; `python/palladion_materializer/` — the materializer, a separate package and executable.
- `cpp/ir/` (schema, generated canonical hash, binding-time validator, `ExprIR` evaluators), `cpp/eval/` (time, timing solve, tracks, `EvaluatedScene`, `FrameSnapshot`, bakes), `cpp/curve/` (2D content kernel), `cpp/render/` (`RenderDelegate`, Tier 0, compositor, frame pipeline, Tier 1, diagnostics), `cpp/rhi/` (the RHI interface with `vulkan/`, `metal/`, and the CI-only `webgpu/` backend), `cpp/media/` (encode, mux, assembly), `cpp/daemon/` (`palladiond`, helper supervision, lint, CLI modes).
- `rust/palladion_typeset_helper/` — layout, typesetting, SVG parsing.
- `shaders/` — single-source Slang. `examples/` — real sections that run in CI. `tests/` — unit, reference, parity, hardening. `perf/` — pinned workloads and the performance record. `spikes/` — Wave-0 prototypes, never merged into production paths.

### P1-D2. Sequencing (binding — breadth is never built on unmeasured unknowns)

1. **Wave 0 (`S1`–`S6`)** runs in parallel. `S1`, `S2`, `S3` and `S5` gate `C1`. `S4` gates `C6` and `C7`. `S6` gates `C2`. Each spike writes findings to `docs/doperpowers/ledgers/2026-12-05-p1-<id>-findings.md`.
2. **Wave 1 (`C1`)** is the foundation: thin in every subsystem, wide across all of them, on both backends. `C6` runs beside it.
3. **Wave 2 (`C2`–`C9`)** runs in parallel on trunk. A child may dispatch as soon as the `C1` milestones its section names are on trunk.
4. **Beside Wave 2:** integration (`C10`) and performance (`C11`) start when `C1` closes and run to the end of the phase.
5. **Recomposition** verifies `A1`–`A5`, runs the Scale Review, and freezes `X1`–`X6`.

### P1-D3. Scope and Real Sections (binding)

Engineering capacity is treated as unlimited; what is scarce is calendar time and coordination. Nothing in this document is deferred to save effort. Work is cut so that as much as possible runs at once and so that every unit has one owner.

`examples/` holds real sections, each a fragment of a video someone would publish, that together exercise every feature family in this document. They run in CI from `C1` onward on an explicit supported list, which only grows. The owner approves the topics of the three `A1` videos at the start, so every child builds toward them.

### P1-D4. Trunk and Schema (binding — replaces long-lived branches coordinated by a document)

Children merge to trunk in milestones, behind CI. One schema owner, the session holding this composite, lands shared IR additions on trunk; children rebase onto them. Parallel branches never reserve field-id ranges: FlatBuffers explicit ids must be contiguous from zero, so reserved gaps do not compile. The interface ledger (`docs/doperpowers/plans/phase1-interface-ledger.md`) is opened by this composite's session when Wave 1 dispatches. It records every shared record, file format, diagnostic code and diagnostic buffer with its owner and consumers; it coordinates, and what is on trunk is the contract.

### P1-D5. Reference Machines, Workloads and Prerequisites (binding)

- **Machines:** the Apple M1 Max development machine (macOS 27, Metal 4); a cloud NVIDIA L4 instance rented by the hour (Vulkan, HEVC and AV1 hardware encoding), pinned by image and driver version, with a capability manifest of the Vulkan features Tier 1 requires. A measurement taken on the Mac alone is **provisional** until repeated on the L4.
- **Workloads:** `W-math` (a typical 2D mathematics section), `W-illus` (a heavy illustrated section, on the order of 10⁴ paths and 50 filtered layers), `W-3d` (a Tier-1 section with translucent parametric surfaces and in-world labels). In Wave 0 they are replayable display lists with fixed frame ranges and render presets, built by `S1` (2D) and `S3` (3D), so prototypes and existing rasterizers run the same input. Once the engine can render them, `C11` replaces each with a real section from `examples/` of the same composition.
- **Prerequisites and their owners:**

| Prerequisite | Needed by | Owner |
|---|---|---|
| Ruling on `F2` (2D art source) | `S6`, `C2` | the owner |
| A cloud project able to start an L4 instance | Linux measurements in Wave 0; all Linux acceptance | the owner grants it; this composite's session provisions the machine |
| Topics of the three `A1` videos | `C10` | the owner |
| Provider keys for real calls | `S4`, `S6`, `C6`, `C10` | the owner |
| Blob remote (an object-storage bucket or a shared directory) | `C6`, `A4`, `A5` | the owner decides; this composite's session provisions it |
| Look reviews | `S6`, `C1` exit, `C10` | the owner |

### P1-D6. Acceptance Style (binding)

Child acceptance is written as properties and fixtures. A mechanism named in an acceptance bullet is advisory. A child that replaces a mechanism reports it to this composite's writer in its ledger; a child that cannot meet a property raises it as parent impact.

### P1-D7. Dispatch Package (binding — a child must be able to finish from what it is handed)

A child reads this whole document and the root. Its brief carries, verbatim: its section; every `A` item and `P1-D` rule that section cites; the Decision Record below as it stands that day; and the paths of the findings it inherits. A spike whose verdict depends on the Linux machine before it exists says so in its findings and labels the verdict provisional.

### P1-D8. Speed (binding — the first priority, with no number to hide behind)

No throughput or latency figure in Phase 1 is a pass/fail bar. Instead: a spike that chooses between mechanisms takes the fastest one that meets the correctness properties, and reports the margin. Every rendering child reports throughput on its workload at each milestone. `C11` owns the pinned workloads, the per-merge tracking, the profiling rounds and the convergence rule of `A2`. "About one second" for the edit loop is the design intent the architecture was shaped around, not a gate.

## Decision Record

Dated rulings by the owner.

| Decision | Ruling | Date |
|---|---|---|
| GPU backends | Vulkan and Metal 4, both hand-written in Phase 1 | 2026-12-06 |
| Linux reference machine | NVIDIA L4, rented hourly from a cloud | 2026-12-06 |
| Speed in acceptance | no speed goal; measure, and aim as high as possible | 2026-12-06 |
| Agent-authoring spike | none; models write unfamiliar code when given enough information | 2026-12-06 |
| Spend | "no spend cap needed", read as covering GPU rental and the Wave-0 provider calls; spend is reported | 2026-12-06 |
| Foundation scope | engineering capacity is unlimited; `C1` stays wide | 2026-12-06 |
| `F2` 2D art source | pending — default: vectors plus image layers, informed by `S6` | — |
| Blob remote | pending | — |
| Topics of the three videos | pending | — |

---

## Children

### Wave 0 — Spikes (deliverable = findings, never a merge)

#### S1: Tier-0 Rasterizer — Cost, Baselines, Fastest Correct Mechanism — `spike`

- **Purpose:** Retire `U1`. Measure what conflation-free 2D costs at 4K against rasterizers that already exist, and choose the fastest mechanism that is correct.
- **Acceptance:** a findings report with:
  - **Workloads:** replayable display lists for `W-math` and `W-illus` (paths, fills, strokes, layers, filters, per-frame transforms, a fixed frame range), built from public SVG illustration and Typst-typeset equations at the sizes `P1-D5` states.
  - **Prototype:** per-sample-mask sparse strips with GPU resolve and a minimal compositor, at 4K and 1080p. Reported: CPU strip time, GPU time, peak GPU memory, and render, encode and end-to-end throughput separately. The resolve shader and one captured strip buffer are published early for `S3`.
  - **Baselines:** `vello_cpu` and Blend2D on the same display lists, with each one's behaviour on the abutting-edge fixture.
  - **Mask width:** cost and maximum coverage error for 64-sample, 256-sample and hybrid masks, against exact analytic area on axis-aligned fixtures and the 256-sample reference elsewhere.
  - **Correctness property every candidate must meet:** zero conflation bleed and at least 48 dB on the abutting-edge fixture.
  - **Verdict:** the fastest mechanism that meets the property (the prototype as designed, a hybrid that pays for per-sample coverage only where edges meet, or an adopted rasterizer with supersampling), with its margin over the others and what limits it. A verdict from the Mac alone is provisional.
- **Edges:** `blocked-by: —`; `blocks: C1`.
- **Contracts:** feeds root `I3`, `I4`, `I6`.
- **Design inheritance:** root `I4` Tier 0 and reference strategy; `P1-D5`, `P1-D8`; `A3`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (dispatchable after the gate)`.

#### S2: Typesetting Coverage, Equation Provenance, Helper Containment and SVG Import — `spike`

- **Purpose:** Retire `U2`. Find out how much real LaTeX the Typst path handles, and prove the helper's process boundary on both operating systems.
- **Acceptance:** a findings report with:
  - **Coverage:** `mitex_parser` → Typst on at least 2,000 LaTeX math strings harvested from public Manim sources: compile rate and failure classes. Bar: at least 95% compile.
  - **Layout against real LaTeX**, registered before any result is seen: a sample of 200 compiled strings drawn with a seed recorded in the findings before the harvest; both renderings set in the same math font family and scaled to the same em; a string passes when its overall width and height are within 5% and each top-level term's centre is within 0.15 em of its LaTeX position after aligning origins. Bar: at least 90% pass. If the spike judges this tolerance wrong, it reports results under both the registered tolerance and the one it proposes.
  - Below either bar, the report sizes the tail and recommends extending the emitter or promoting external TeX to a cached first-class path.
  - **Provenance:** on 20 representative `amsmath` equations, every glyph and every synthesized bar, radical and delimiter carries the id of its syntax node; repeated terms, reordered sums, and many-to-one and one-to-many correspondences (`x + x → 2x`, `a(b + c) → ab + ac`) resolve deterministically.
  - **Latency:** per-equation typesetting time in a warm helper for equations not seen before, reported; cache hits excluded.
  - **Containment**, on macOS and on Linux: a panic, a non-terminating job and a runaway allocation each end with the helper replaced, memory use bounded, and the daemon serving the next job. The report records which memory bound was installed on each OS and how it was verified. (On macOS an address-space limit cannot be set below the process's existing virtual size, so it is not a footprint budget.)
  - **SVG:** `usvg` in the helper imports a real illustration set into the node tree with ids and groups preserved, and reports what it flattens or drops.
- **Edges:** `blocked-by: —`; `blocks: C1`.
- **Contracts:** feeds root `I5`.
- **Design inheritance:** root `I5` helper, provenance and containment mechanisms; `A3`, `A5`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (dispatchable after the gate)`.

#### S3: GPU Substrate — RHI Shape on Vulkan and Metal 4, Core-WebGPU Validity, Slang Targets, Transparency — `spike`

- **Purpose:** Retire `U3`. Fix the RHI interface against both native APIs before it is built, since an interface designed on one and retrofitted to the other is the usual way two backends go wrong; and find every place Tier 0/1 would leave core WebGPU.
- **Acceptance:** a findings report with:
  - **Workload:** a replayable `W-3d` display list (translucent parametric surfaces, in-world labels, motion blur) at the size `P1-D5` states.
  - **Prototype, written once in Slang:** 4× multisampled forward shading with depth peeling, a per-sample tie-break key, the `(O3, W3, S3)` resolve, an entity-id buffer and the coverage reduction; a Slug text card in perspective; and `S1`'s 2D resolve over its captured buffer. It runs on a hand-written Metal 4 harness on the M1 Max and a hand-written Vulkan harness on the L4 (and on the Mac through KosmicKrisp as a pre-flight).
  - **RHI interface proposal:** the interface both harnesses fit (command recording, resource binding within four groups, pipeline creation, multisampled targets, readback for encode), listing each place the two APIs differ and how the interface absorbs it, including Metal 4's command allocators and argument tables against Vulkan's descriptor sets and dynamic rendering.
  - **Validity run:** the same pipelines created and drawn from validated WGSL on a core WebGPU device with no optional features and default limits, at 1080p; the report lists every format, usage and limit constraint met and the layout that satisfies it.
  - **Slang targets:** direct Metal and WGSL output against the SPIR-V fallback on these shaders, with a verdict per target.
  - **Transparency:** plain depth peeling, dual depth peeling, and any other exact technique that stays inside core WebGPU, on `W-3d` and on the 12-layer fixture; the verdict is the fastest exact one.
  - **Cross-backend:** frames from the two native harnesses compared, every difference explained.
- **Edges:** `blocked-by: —` (takes `S1`'s shader and buffer when published); `blocks: C1`.
- **Contracts:** feeds root `I4`, `I6`.
- **Design inheritance:** root `I4` Tier 1 mechanisms, `I6`; `P1-D5`, `P1-D8`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (dispatchable after the gate)`.

#### S4: Provider and Narration Reality — `spike`

- **Purpose:** Retire `U4`. The conditioning design, conform policy, recovery guarantee and speech-sync bar all assume provider behaviour nobody has measured.
- **Acceptance:** a findings report from real calls, with the spend reported:
  - **Per provider:** accepted conditioning inputs and which combine (first frame, last frame, reference images, reference video); durations; output frame rate, codec, bit depth and colour tags; result URL lifetime; whether a seed reproduces output; cost per second by tier; whether the provider offers a per-key quota and a usage API.
  - **Recovery:** whether a request that was accepted but whose reply was lost can be found again by an identifier the client chose, and its result downloaded. This decides which providers the no-loss guarantee covers.
  - **Conditioning fidelity:** how closely a returned clip's first and last frames match the frames supplied, which sets the tolerance the cut and conform policy must absorb.
  - **Draft and final:** whether a draft-tier result predicts the final-tier result for the same request well enough to approve on.
  - **Cadence:** sample clips of provider-rate video conformed to 60 fps by nearest frame, by blending and by learned interpolation, for the owner to judge.
  - **Narration:** word-timestamp error of provider timestamps and of forced alignment against hand labels, on at least 5 minutes of spoken mathematics; the speech-sync tolerance `A1` registers.
  - **Verdicts:** the adapter contract; the draft and final tier mapping; the default conform policy; whether interpolation enters Phase 1; guidance on master frame rate for videos with generative cuts.
- **Edges:** `blocked-by: —`; `blocks: C6, C7`.
- **Contracts:** feeds root `I5`.
- **Design inheritance:** root `I2` materialization order, `I5`; `A1`, `A5`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (dispatchable after the gate)`.

#### S5: Expression Shaders in the Edit Loop — `spike`

- **Purpose:** Retire `U5`. A changed `ExprIR` expression may need a new shader inside the edit loop, and how expressions reach the GPU is fixed in the foundation.
- **Acceptance:** a findings report with the time from a changed expression to a drawable pipeline, on Metal 4 and on Vulkan, for 20 expressions of the kinds real sections use (plotted functions, parametric curves and surfaces with derivative normals), through three paths: generating Slang and compiling it; emitting the target shader language directly from `ExprIR`; and a fixed interpreter shader over an expression tape. Reported per path: latency cold and warm, steady-state frame cost, and whether it stays inside core WebGPU. Verdict: the fastest path for the edit loop and the fastest for masters, which may differ.
- **Edges:** `blocked-by: —`; `blocks: C1`.
- **Contracts:** feeds root `I2`, `I6`.
- **Design inheritance:** root `I2` `ExprIR`, `I6` shader mechanisms; `P1-D8`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (dispatchable after the gate)`.

#### S6: 2D Art Source — `spike`

- **Purpose:** Retire `U6` and inform `F2`. Whether agents and image models can produce consistent, layered, riggable illustration decides video (b) and the scope of `C2`.
- **Acceptance:** for one illustrated section (a character, a background, three props), the art produced by each route still open after the owner's ruling: agent-written vectors; image-model raster layers; a mix. For each: the assets, shown as stills and as a simple posed sequence made with existing tools; whether style holds across the set; whether the parts separate cleanly enough to rig; attempts and cost. The owner judges the results, and the findings record their ruling on `F2` and what it means for `C2`'s scope.
- **Edges:** `blocked-by: —`; `blocks: C2`.
- **Contracts:** resolves `F2`.
- **Design inheritance:** root `F2`, `I4` content-kernel mechanisms.
- **Required:** conditional — skipped if the owner rules `F2` and does not want the evidence.
- **Status:** `not-dispatched (dispatchable after the gate)`.

---

### Wave 1 — Foundation

#### C1: Foundation — Every Seam, Both Backends, End to End — `plan`

- **Purpose:** Establish what every other child builds on, and prove each seam between subsystems on both backends before breadth fans out: build and CI, IR and evaluation core, the RHI with its Vulkan and Metal 4 backends, daemon and helper, a minimal Tier 0, a minimal Tier 1, a minimal frame pipeline, diagnostics, the reference harness, render keys and encode. It is thin in each subsystem and wide across all of them. A seam left out here would be invented separately by parallel children and collide at integration.
- **Acceptance:**
  - **G1 — Build and CI:** the C++ core, the Rust helper and the Python packages build on macOS arm64 and Linux x86-64, in release and under address and undefined-behaviour sanitizers; CI builds and renders the supported list in `examples/`.
  - **G2 — IR and evaluation core:** schema with generated canonical hash; a round-trip test (Python → wire → C++ → `.pldn` → reload) that preserves every bit including `-0.0`, and a test that every field not marked non-semantic changes the hash. Binding-time validation including `RUNTIME_INPUT_IN_BAKED_SINK`, and one closed-package test in which a `RuntimeInput` slider moves an `ExprIR` curve. `ExprIR` value, derivative (within 1e-6 of finite differences) and interval evaluators. Timing solve fixtures: a conflicting cycle is named; a hard half-frame offset raises `GRID_INFEASIBLE`; the odd-sum case returns whole frames; two runs agree. Track fixtures: half-open boundaries, `from_current()`, `AMBIGUOUS_PREDECESSOR`, `PROPERTY_CONFLICT`. Section model: section id, local time on the frame grid, frame rate in the package hash, exported duration and exit poses, a two-section program with carry in which changing the export rebuilds the importer.
  - **G3 — RHI and backends:** the RHI interface `S3` proposed, with hand-written Vulkan and Metal 4 backends and the Slang toolchain `S3` selected. Every pipeline in this child runs on both, and their frames agree within a registered tolerance.
  - **G4 — One fixture through every seam, on both backends:** a 2D mathematics section (equation, flex and grid layout, a plotted `ExprIR` function, a build-time-sampled function, narration cues, a baked spring) with one Tier-1 PBR object, an in-world text card, a display-referred screen label over a varying backdrop, and a half-occluded focal object. It runs from plain `python3` through the path-jailed daemon and the helper to Tier 0, minimal Tier 1, a view transform and the display-linear composite; emits entity ids, backdrop radiance and per-entity coverage; passes basic lint; produces a contact sheet and a layout dump; and encodes to MP4. It replays from its `.pldn` with no Python to bit-identical raw frames on the same host. Its speech cues come from a fixture of word timestamps, which moves to `C6`'s lockfile format when that lands. Expressions reach the GPU by the path `S5` selected. Edit-loop time is measured and reported.
  - **G5 — Reference harness:** the 2D coverage reference, the closed-form fixture runner, and comparison against OpenColorIO's CPU processor, so render children verify independently; the fixture's frames pass it.
  - **G6 — Render keys:** canonical `FrameSnapshot` hashing; a section-level render cache; cached and `--no-cache` renders bit-identical.
  - **G7 — Look gate:** the owner reviews three short clips rendered from `examples/`.
  - If a spike reported a provisional verdict, `C1` repeats that measurement on the L4 before Wave 2 dispatches.
  - **Sizing:** the plan runs three tracks in parallel (IR and evaluation; RHI and backends; daemon and helper), joined by `G4`. If the plan trips the split signals at dispatch, `C1` becomes a composite of those tracks with `G4`–`G7` as its recomposition.
- **Edges:** `blocked-by: S1, S2, S3, S5`; `blocks: C2, C3, C4, C5, C7, C8, C9, C10, C11`.
- **Contracts:** first implementation of what becomes `X1`, `X3`, `X4`, `X6`.
- **Design inheritance:** root `I1`–`I6`; `P1-D1`–`P1-D8`; the verdicts of `S1`, `S2`, `S3`, `S5`; `A3`, `A4`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by S1, S2, S3, S5)`.

---

### Wave 2 — Parallel Breadth on Trunk

#### C2: 2D Illustration — Content Kernel, Compositor, SVG, Image Layers, Rigs — `plan`

- **Purpose:** Kurzgesagt-class programmatic 2D over the Tier-0 path.
- **Acceptance:**
  - **Curves:** arc-length trim, dashing, offsetting, booleans (union, subtract, intersect, exclusive-or) and fillets match analytic fixtures; rendered flattening error stays within 0.1 px; morphs between shapes of different topology run without self-intersection pops on the fixture set.
  - **SVG:** the illustration set imports with ids, groups, gradients, clips and masks intact and animatable; unsupported features produce diagnostics; at least 95% of the resvg tests in the categories the plan declares in scope pass at the registered tolerance.
  - **Compositor:** multi-stop gradients, clipped shading and rim bands, grain and halftone, blend modes, alpha and luma mattes, blur, glow, drop and inner shadow, displacement. Abutting edges meet the `A3` conflation bar. Unchanged layers are reused bit-identically.
  - **Image layers:** raster images place, transform, mask and mesh-warp, colour-managed from their tags, and are read from the blob store by hash. *(Scope follows the `F2` ruling.)*
  - **Themes:** design tokens and tactile styles restyle a section without touching its structure.
  - **Rigs:** bones, analytic two-bone IK, baked iterative IK and follow-through springs, bendy limb strokes, cage warp on vectors and images; a moving rig passes same-host shard parity.
  - Every compositor shader passes the conformance lane; illustrated sections join `examples/`; throughput on `W-illus` is reported at each milestone.
- **Edges:** `blocked-by: C1, S6`; `blocks: C10`.
- **Contracts:** root `I2`, `I3`, `I4`, `I6`.
- **Design inheritance:** root `I4` Tier 0 and content-kernel mechanisms; `S1`, `S2`, `S6` verdicts; `P1-D8`; `A3`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1, S6)`.

#### C3: Authoring Surface, Agent Guide, Mathematics, Charts and Program Manifest — `plan`

- **Purpose:** The complete agent-facing API for mathematics, layout, charts and programs, and the information an agent needs to write it without having seen it.
- **Acceptance:**
  - **Surface and guide:** the API of root `I1` with type stubs and an agent guide; a diagnostic naming the fix for accidental Manim CE idioms and for each misuse the guards below catch.
  - **Guide sufficiency:** a fresh agent holding only the guide, stubs and CLI authors each of five section briefs it has not seen (mathematics, chart, illustrated, 3D, generative cut) to a clean `lint --strict`. Where it fails, the guide or a diagnostic is fixed and a different fresh agent retries.
  - **Authoring guards:** the five-case `float()`/`bool()` matrix of `A5` passes in the production SDK, with the permitted `Constant` and static-geometry reads as controls.
  - **Programs:** a program file assembles sections with ids, carry, transitions and audio tails, and emits the closed program manifest that `C7` consumes; a boundary pop is linted; changing an export marks its importers for rebuild.
  - **Mathematics:** `MathTex` with structural morphing (repeated terms, reordering, many-to-one and one-to-many), term highlight, braces, and the `engine="tex"` opt-in, whose cold-cache width read raises `UNMATERIALIZED_EXTERNAL_TEX` and whose measured width feeds layout; `Axes`; `NumberPlane` stable at 1,000× zoom; `ParametricCurve` with traced and build-time-sampled functions, and plots that break at discontinuities; `ParametricSurface` with derivative normals; `RiemannRectangles`, `VectorField`, `MatrixTransform`, `Graph`.
  - **Layout:** flex and grid containers; key-pose avoidance valid over the swept interval; continuous anchoring; layered flowchart and graph layout with routed edges.
  - **Charts:** animated bar, line, scatter and pie charts, flowcharts and node graphs with automatic ticks and collision-free labels.
  - Mathematics sections join `examples/` as trunk becomes able to render them.
- **Edges:** `blocked-by: C1` (may dispatch when `G2` is on trunk); `blocks: C10`.
- **Contracts:** root `I1`, `I2`, `I3`, `I5`.
- **Design inheritance:** root `I1`; `S2` verdict; `A1`, `A5`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C4: Frame Pipeline — Colour, Shutter Resolve, Overlay Composite, Output Transforms — `plan`

- **Purpose:** Everything between rendered layers and an output frame. Every video depends on it, including those with no 3D.
- **Acceptance:**
  - **Colour:** view transforms (AgX, ACES 2.1) and display-linear compositing in the output's primaries; GPU results match OpenColorIO's CPU processor per `A3`.
  - **Authored colour:** the byte-identity and ΔE2000 bullets of `A3` on sRGB-encoded output, Rec.709 video, Display P3 and PQ HDR10 at 203-nit graphics white.
  - **Video output convention:** a test of tagged patterns in the players the videos are watched in (at least a browser on YouTube-style playback, QuickTime and VLC) fixes the default video transform and tags; the owner sees the comparison.
  - **Resolve:** shutter-step accumulation with the correlated formula of root `I4`; an interface through which a 3D pass supplies `(O3, W3, S3)`; the fixtures `TM(mean L)` and the swapped-backdrop pair pass against a synthetic scene-referred backdrop. 2D motion blur costs in proportion to screen velocity.
  - Its shaders pass the conformance lane; throughput on `W-math`, with and without motion blur, is reported at each milestone.
- **Edges:** `blocked-by: C1`; `blocks: C10`.
- **Contracts:** root `I3`, `I4`, `I6`.
- **Design inheritance:** root `I4` colour and resolve; `P1-D8`; `A3`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C5: Tier-1 3D and 2D-in-3D — `plan`

- **Purpose:** Production Tier-1 rendering with exact 2D-in-3D integration, aligned with Tier 2 in materials and units.
- **Acceptance:**
  - **Shading:** forward OpenPBR with physical lights, image-based lighting and a physical camera; the analytic 3D fixtures of `A3` pass.
  - **Transparency:** the guarantee of root `I4` holds on its fixtures: twelve layers, coplanar layers from distinct draws, preview overflow reported, master completes or errors.
  - **2D-in-3D:** every embedding in both radiometric domains; `DISPLAY_BEHIND_TRANSMISSIVE` raised where specified.
  - **Resolve:** the 3D pass supplies `(O3, W3, S3)` through `C4`'s interface; once `C4`'s resolve is on trunk, the emissive-trail and in-world-card fixtures of `A3` pass; static-view reuse is bit-identical to `--no-cache`.
  - **Depth of field:** small circles of confusion by lens jitter and large ones by the scene-referred gather pass; the large-bokeh fixture of `A3` passes.
  - **Assets:** glTF import with axis conversion, its files read from the blob store by hash; the Khronos sample subset within the registered tolerance; the importer fuzzed.
  - **Diagnostics:** entity ids, backdrop radiance and per-entity coverage with the semantics of root `I4`, passing the `A3` coverage fixtures.
  - Every Tier-1 pipeline passes the conformance lane; throughput on `W-3d` is reported at each milestone.
- **Edges:** `blocked-by: C1`; `blocks: C10`.
- **Contracts:** root `I3`, `I4`, `I6`.
- **Design inheritance:** root `I4`, `I6`; `S3` verdict; `P1-D8`; `A3`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C6: Materializer — Broker, Spend, Blob Store, Provider Adapters, Speech — `plan`

- **Purpose:** The privileged side: everything between a declared generation or speech request and a durable, locked asset.
- **Acceptance:**
  - **Formats first:** the request manifest and the section lockfile format are published in the interface ledger as its first milestone, and `C1`'s speech fixture is converted to the lockfile format.
  - **Broker and spend:** the brokered-profile, spend, binding-identity and fresh-clone tests of `A5` pass against a deterministic mock provider in CI; the documentation states what the local profile does and does not provide.
  - **Blob store:** put, get, verify, push to and hydrate from the remote, for materialized media and for imported assets; a paid completion is acknowledged only after local and remote durability; the blob-closure half of `A4`'s second-machine check.
  - **Adapters:** video, image and speech adapters to the contract `S4` set, with draft and final tiers, an attempt cap and approval records; recovery by client identifier where the provider supports it; placeholder plates before anything is materialized; forced alignment as a fallback for word timestamps.
  - **Conditioning:** the conditioning modes `S4` found available; the staleness cases of `A5`, including accept-and-repin.
  - **Orchestration:** once `C1` is on trunk, the eight-step materialization order of root `I2` runs for a section, including `SPEECH_REQUEST_DRIFT`.
- **Edges:** `blocked-by: S4` (runs beside `C1`; its orchestration milestone lands after `C1`); `blocks: C10`.
- **Contracts:** root `I2`, `I5`.
- **Design inheritance:** root `I5`; `S4` verdicts; `A4`, `A5`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by S4)`.

#### C7: Media and Assembly — Conform, Encode, Chunks, Program Assembler, Narration Mux — `plan`

- **Purpose:** From rendered frames and locked media to a finished master.
- **Acceptance:**
  - **Media in:** locked clips and stills decode into the frame pipeline, colour-managed from their tags; conform policies for cadence, colour match and transition absorb duration and cadence residuals; interpolation if `S4` ruled it in.
  - **Encode:** hardware and software encoders; closed-GOP chunks keyed by render keys and encode preset; the chunk bullet of `A4`.
  - **Assembly:** a program assembler that consumes the program manifest with no Python, renders transition overlaps, rechecks boundary pops, audio-tail collisions and caption offsets on every assembly, runs the narration mux once, and writes captions; the incremental-render property of `A2`; the assembly half of `A4`'s second-machine check.
  - **Workers:** stateless `--frame-range` workers; the shard-parity bullet of `A4`.
  - Encode and end-to-end throughput are reported at each milestone.
- **Edges:** `blocked-by: C1, S4`; `blocks: C10`.
- **Contracts:** root `I3`, `I5`.
- **Design inheritance:** root `I3` render-key caching, `I5` media mechanisms; `S4` verdicts; `P1-D8`; `A2`, `A4`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1, S4)`.

#### C8: Lint, Diagnostics Consumers and Review Artifacts — `plan`

- **Purpose:** The agent's self-correction loop: findings an agent can act on, and artifacts that show layout and motion without a human watching.
- **Acceptance:**
  - **CPU layer:** swept-interval collisions aware of semantic roles and relations, safe frames per aspect, legibility, reading time, boundary pops, never-visible elements, timing slack and infeasibility, and the diagnostic codes of the root spec, each with entity id and `file:line`.
  - **Rendered layer:** contrast, focal occlusion and flicker on the deterministic schedule of root `I5`, each finding with measured value against threshold and affected time range, plus an evidence crop on request.
  - **Accuracy:** every defect in the seeded defect suite is caught; zero error-level findings on the clean sections in `examples/`, including illustrated sections with intentional decorative overlap.
  - **Artifacts:** contact sheet; per-timestamp layout dump (bounds, visibility, order, style) with a published schema; filmstrips or onion skins for a time range; a timeline table of clips against narration words.
  - **Loop:** lint results are reused per section and per render key; edit-loop time on `examples/` is reported at each milestone.
- **Edges:** `blocked-by: C1`; `blocks: C10`.
- **Contracts:** root `I3`, `I4`, `I5`.
- **Design inheritance:** root `I5` lint and review mechanisms; `P1-D8`; `A1`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C9: Reference Suite, Conformance Lane, Parity Gates and Hardening — `plan`

- **Purpose:** The evidence machinery for `A3`–`A5`, independent of the children it checks.
- **Acceptance:**
  - **Reference suite:** `C1`'s harness extended to all six parts of root `I4`'s reference strategy, run in CI, accepting fixtures from the other children as they land. Tolerances for the external suites and for cross-backend agreement are registered in this child's plan before the first run.
  - **Conformance lane:** a WebGPU backend behind the RHI interface, used in CI only, on which every Tier 0/1 pipeline on trunk is created and drawn from validated WGSL on a core device with no optional features and default limits at 1080p; a pipeline that cannot be is a CI failure.
  - **Cross-checks:** Vulkan against Metal 4 on every fixture, and the shaders on a CPU Vulkan driver as an extra executor.
  - **Parity gates:** the same-host checks of `A4`.
  - **Hardening:** sanitizer builds; fuzz corpora for the third-party-format parsers; crash-only daemon restart with caches intact; the helper containment cases; the capability manifest check on the L4; the harness for the brokered-profile tests.
- **Edges:** `blocked-by: C1`; `blocks: C10`.
- **Contracts:** root `I3`, `I4`, `I5`, `I6`.
- **Design inheritance:** root `I4` reference strategy, `I5` hardening, `I6`; `A3`, `A4`, `A5`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

---

### Beside Wave 2

#### C10: Integration and Three Videos — `plan`

- **Purpose:** Integration is work with an owner, not a status flip at the end. This child keeps real programs running on trunk from the foundation onward, fixes the seams only real videos expose, and delivers `A1`.
- **Acceptance:**
  - **M1 — First full-length program:** as soon as `C3`'s mathematics, `C6`'s speech, `C7`'s encode and assembly and `C8`'s basic lint have merged, a multi-section narrated mathematics program of at least 8 minutes with real speech builds and renders on trunk and stays in CI. The owner looks at it.
  - **M2 — Three videos:** the `A1` videos exist as programs in the repository with their lockfiles, masters and captions, each authored by agents holding only the shipped guide, stubs and CLI; the owner has reviewed each, and every engine defect they named is fixed.
  - **M3 — Records:** the scheduling and speech-sync checks of `A1`; wall-clock, attempts and provider cost per finished minute.
  - Every defect found is fixed on trunk through the child that owns the code, or logged with the owner's agreement to ship with it.
- **Edges:** `blocked-by: C1`; closes after `C2`–`C9`; `blocks: —`.
- **Contracts:** exercises `X1`–`X6` before they freeze.
- **Design inheritance:** `A1`; `P1-D3`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C11: Performance — Workloads, Tracking and Optimization to Convergence — `plan`

- **Purpose:** Speed is the first priority and has no pass/fail number, so it needs an owner. This child measures, tracks and pushes it across the whole path from Python to encoded master.
- **Acceptance:**
  - **Harness:** the pinned workloads in `perf/`, moved from Wave-0 display lists to real sections of the same composition as the engine becomes able to render them; one command produces the performance record of `A2` on either reference machine.
  - **Tracking:** the workloads run on every merge; a slowdown beyond measurement noise is reported to the child whose merge caused it.
  - **Rounds:** profile, find what limits each workload, change it through the child that owns the code, measure again. The edit loop and the incremental rebuild are workloads like the others. If a profile shows frame transfer or encode staging limiting throughput, zero-copy encode is pulled into Phase 1.
  - **Convergence:** the rule of `A2`; the final record states what limits each workload on each machine, and the speedup over Manim CE.
- **Edges:** `blocked-by: C1`; closes after `C2`–`C9`; `blocks: —`.
- **Contracts:** root `I3`, `I4`, `I6`.
- **Design inheritance:** `A2`; `P1-D5`, `P1-D8`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

---

## Ordering & Dependency Map

```
Wave 0, all parallel:
  S1 2D rasterizer ──┐
  S2 typesetting ────┼──► C1 foundation ──► C3, C4, C5, C8, C9
  S3 GPU substrate ──┤         │
  S5 expr shaders ───┘         ├──► C7 media and assembly   (also needs S4)
  S4 providers ────────────────┤
  S6 art source ───────────────┴──► C2 2D illustration      (also needs C1)
  S4 ──► C6 materializer   (runs beside C1)

C1 ──► C10 integration and C11 performance (run beside Wave 2; close after C2–C9)
C10, C11 ──► Recomposition: A1–A5, Scale Review, freeze X1–X6
```

Hand-off inside Wave 0: `S1` publishes its resolve shader and a captured buffer to `S3`.

## Verification

- **This composite:** self-review; a design critique and two technical reviews across its revisions, their findings folded in. A closing review pass was stopped by the owner; the findings it had returned by then are handled.
- **Spikes:** committed findings against what each section registers; no merge into production paths.
- **Plans (`C1`–`C11`):** standalone execution documents under `docs/doperpowers/plans/`, each with an independent buildability review.
- **Branches:** whole-branch `doperpowers:review-code` at `high` for `C1`, `C3`, `C4`, `C5`, `C6` and `medium` for `C2`, `C7`, `C8`, `C9`, `C11`. `C10` is verified by the owner's reviews and its records.
- **Recomposition:** Scale Review, `A1`–`A5` on both reference machines, lineage check of every child's parent pin, then the freeze.

## Risks & Mitigations

| Risk | Mitigation |
|---|---|
| The two hand-written backends diverge | `S3` fixes the RHI interface against both first; `C1` runs every pipeline on both; `C9` compares them on every fixture. |
| Metal 4 is poorly known to the building agents | `S3`'s Metal 4 harness and interface notes are inherited by `C1`; builders work from Apple's documentation, not from memory. |
| Per-sample 2D or exact transparency is slow | `S1` and `S3` compare mechanisms and take the fastest correct one; `C11` keeps pushing. |
| Tier 0/1 needs something outside core WebGPU | `S3` creates the real pipelines on a core device; `C9` keeps the lane in CI. |
| Typst covers too little LaTeX | `S2` measures on 2,000 real equations and sizes the fallback. |
| Providers differ from their documentation | `S4` makes real calls; adapters are written to its findings. |
| Agents and image models cannot produce usable 2D art | `S6` tries each open route on one section before `C2` is scoped. |
| Shared schema drifts across parallel children | Trunk merges, one schema owner (`P1-D4`). |
| Integration defects surface only at the end | `C1` proves every seam; `C10` keeps a full-length program on trunk from mid-Wave 2. |
| Nothing forces speed without a bar | `C11` owns it, with per-merge tracking and a convergence rule (`P1-D8`). |
| The rented L4 is not there when a measurement is due | The Vulkan backend runs on the Mac through KosmicKrisp between sessions; verdicts stay provisional until the L4 confirms them. |

## Deferred / Out of Scope

**Deferred to later phases or the backlog:**
- Everything the root spec assigns to `P2`–`P5`.
- The ray-query spike, which runs at `P2` dispatch.
- Per-frame salvage inside long sections, unless `C11` shows long sections dominate.
- A sandboxed builder launcher; IR-diff live reload.

**Out of scope for Phase 1:**
- The root spec's standing exclusions.
- Per-shard audio muxing and audio mixing beyond the single narration mux at assembly.
- A CPU reference implementation of Tier-1 shading.

## Tracking Map

> **Approved Phase-1 cut baseline commit:** pending the owner's gate on this revision.

| Child | Grain | Artifact | Status | Closing Evidence |
|---|---|---|---|---|
| `S1` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s1-findings.md` | `not-dispatched` | — |
| `S2` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s2-findings.md` | `not-dispatched` | — |
| `S3` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s3-findings.md` | `not-dispatched` | — |
| `S4` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s4-findings.md` | `not-dispatched` | — |
| `S5` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s5-findings.md` | `not-dispatched` | — |
| `S6` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s6-findings.md` | `not-dispatched (conditional)` | — |
| `C1` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c1-foundation.md` | `not-dispatched (blocked-by S1, S2, S3, S5)` | — |
| `C2` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c2-2d-illustration.md` | `not-dispatched (blocked-by C1, S6)` | — |
| `C3` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md` | `not-dispatched (blocked-by C1)` | — |
| `C4` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c4-frame-pipeline.md` | `not-dispatched (blocked-by C1)` | — |
| `C5` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c5-tier1-3d.md` | `not-dispatched (blocked-by C1)` | — |
| `C6` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c6-materializer.md` | `not-dispatched (blocked-by S4)` | — |
| `C7` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c7-media-assembly.md` | `not-dispatched (blocked-by C1, S4)` | — |
| `C8` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c8-lint-review.md` | `not-dispatched (blocked-by C1)` | — |
| `C9` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c9-reference-hardening.md` | `not-dispatched (blocked-by C1)` | — |
| `C10` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c10-integration-videos.md` | `not-dispatched (blocked-by C1)` | — |
| `C11` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c11-performance.md` | `not-dispatched (blocked-by C1)` | — |

## Outcomes & Retrospective

Pending — written when Phase 1 closes after the Scale Review, `A1`–`A5`, and the freeze of `X1`–`X6`.
