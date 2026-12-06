# Phase 1 — Studio Visual Core (2026-12-05)

> **Parent:** `docs/doperpowers/specs/2026-12-05-palladion-design.md`, child `P1`, `parent-pin: fabd1e0a8f51c01d9d97bb4500d2716d38e75e03 (sha256:7b8d2af17abd48cf377035dc7b61515f7092f3387f9dd1c468be98d7a43d1a9f)`. **Level name:** Phase 1. Children dispatch per their grain hint, each carrying its section as its spec; every child artifact (plan, spike findings, ledger, PR, or ticket) opens by citing this document (path + child id + parent pin).

## Purpose

Build Palladion's first complete, production-usable AI-studio engine. When Phase 1 closes, an automated AI-studio pipeline can author a single declarative Python script combining narrated `GenSpeech` cues, Manim-vocabulary math visualizations, Kurzgesagt-styled 2D illustrations (vectors, imported SVGs, animated data charts, and 2D puppet rigs), Tier-1 Forward PBR 3D scenes with orthogonal 2D-in-3D math/labels, and Procedural→Generative conditioned Seedance/image-gen cuts—iterate in fast warm lint-and-contact-sheet loops, materialize external media under transactional budget and lockfile isolation, and output fast hardware-encoded or archival-master 4K60 narrated MP4s on both macOS Apple Silicon (Metal 4) and Linux GPU servers (Vulkan 1.3/1.4).

At Phase 1 Recomposition, the validated cross-phase contracts (`X1`–`X6` in the Root Spec) freeze for `P2`–`P5` based on real production-scene experience rather than a single early fixture.

## Parent-Level Acceptance

All five hold on the Apple M1 Max (Metal 4) and on the Linux reference machine (Vulkan, `P1-D5`).

1. **A1 — Three real videos.** Agents author, from briefs:
   - (a) a narrated mathematics video of at least 8 minutes with real synthesized speech;
   - (b) a Kurzgesagt-style illustrated explainer of at least 3 minutes;
   - (c) a mixed video of at least 2 minutes with Tier-1 3D mathematics and at least one real conditioned generative video cut.

   Each builds to a closed `ScenePackage`, passes `lint --strict` with zero errors, and renders a 4K60 master with loudness-normalized narration and a caption file.
   - **Scheduling:** every visual cue fires within ±1 frame of its cue timestamp in the lockfile.
   - **Speech sync:** on at least 20 hand-labelled cues per video, the visual event lands within the tolerance `S4` registers of the spoken word in the decoded master audio.
   - **Owner review:** the owner reviews each video. A note describing something the engine did wrong becomes corrective work before closure. A note on content or authoring taste goes to the briefs and does not block.
   - **Recorded, not gated:** agent wall-clock, build attempts and provider cost per finished minute.
2. **A2 — Speed, measured and pushed.** No number here passes or fails (owner's ruling, 2026-12-06: no speed goal; measure, and aim as high as possible).
   - **The performance record** exists for the reference machines on the pinned workloads of `P1-D5`: edit-loop time (plain `python3` → IR → solve, layout and lint → 12-cell contact sheet, warm, including an edit that changes an `ExprIR` expression); render throughput at 4K60 master and 1080p preview settings; encode throughput per encoder; end-to-end throughput; and the speedup over Manim CE rendering the content of `W-math` at the same resolution. Every lint diagnostic carries a stable semantic node id and Python `file:line`.
   - **Tracking:** the pinned workloads run on every merge, and a slowdown beyond measurement noise is reported to the child whose merge caused it.
   - **Convergence:** optimization stops when two consecutive profile-driven rounds each gain less than 5% on every pinned workload. The record then states what limits each workload.
3. **A3 — Visual correctness.** The correctness suite of root `I4` passes on both native backends and in the core-WebGPU conformance lane (root `I6`):
   - abutting flat shapes show zero conflation bleed and at least 48 dB PSNR against the 256-sample reference, within `S1`'s calibrated single-pixel floor;
   - an opaque display-referred sRGB colour is byte-identical on sRGB-encoded output, and within ΔE2000 of 1 under the declared output transform on Rec.709 video, Display P3 and PQ HDR10, on `Screen` and `PlanarInWorld`;
   - GPU colour matches OpenColorIO's CPU processor for AgX and ACES 2.1 within one code value at 8 bits;
   - a 12-layer translucent stack equals sorted back-to-front compositing, including coplanar layers from distinct draws; a preview that caps layers reports `PEEL_CAP_EXCEEDED`;
   - the resolve fixtures pass: `TM(mean L)` with no overlay; the swapped-backdrop pair gives `0.50` and `1.00` both when read as two shutter steps and when read as the two halves of one pixel; a 2D shape whose edge runs along a bright 3D outline shows no fringe against the reference; a label riding a moving emissive object leaves no leak along the trail; a display-referred in-world card at 2-of-4 samples on a silhouette;
   - a large circle of confusion renders as smooth bokeh with no ghosting;
   - analytic 3D fixtures (white furnace, Lambert sphere, grey card at known EV) pass; Khronos glTF sample models and the in-scope resvg tests pass at tolerances registered in `C9`'s plan before its first run; equation layout stays within the tolerance registered in `S2`'s section; plots of `tan x`, `1/x` and `floor x` do not connect across discontinuities;
   - per-entity coverage returns 0 for a fully hidden focal object, `t` behind an occluder of transmittance `t`, and correct fractions for two overlapping focal spheres; `DISPLAY_BEHIND_TRANSMISSIVE` is detected;
   - the two native backends agree with each other on every fixture within the tolerance registered in `C9`'s plan.
4. **A4 — Reproducibility and portability.**
   - **Second machine:** a `.pldn` package and its complete blob closure (materialized media and imported assets) render and caption a master on a machine with no Python interpreter, no network, no project checkout, an initially empty asset cache and the origin machine unreachable. Frame count, cue schedule and captions equal the origin's.
   - **Same host:** raw frames are bit-identical between cached and `--no-cache` renders, between monolithic and shuffled random-access renders on cold caches, and across non-aligned shards (`0:137`, `137:419`, `419:600`) of a scene with a moving baked rig.
   - **Chunks:** masters encode as closed-GOP chunks; the stream-copy concatenation of encoded chunks decodes to exactly the concatenation of the separately decoded chunks, with the right frame count and continuous timestamps. With the lossless archival codec it decodes to the raw frames bit-for-bit.
5. **A5 — Trust and spend.**
   - **Brokered profile:** with the materializer running under another principal, a scene script cannot read provider credentials, cannot write the ledger or the blob remote, and cannot cause a paid request except through a declared generation node. A lockfile entry naming a missing or mismatching blob is rejected.
   - **Local profile:** the documentation states that it provides accident containment only.
   - **Spend:** two concurrent refreshes racing for a one-call budget make at most one provider call; a dropped provider reply enters `UNKNOWN_PENDING_RECONCILE` and is not resubmitted; a crash on either side of the durable acknowledgement loses no paid completion on providers that support recovery by client identifier (`S4`); a second build that would change a speech request fails with `SPEECH_REQUEST_DRIFT`.
   - **Fresh clone:** with an empty ledger and asset cache and access to the blob remote, materializing one new asset keeps every existing binding and re-spends nothing.
   - **Conditioning:** an unrelated edit, and a render-epoch change that leaves the pixels identical, both reuse the asset. A render-epoch change, a changed input blob, or a moved keyframe that visibly alters the conditioning frame raises `STALE_CONDITIONING`, as does a prompt edit. Accepting a stale asset re-pins it without spending. None of these spends by itself.
   - **Authoring guards:** in the production SDK, `float()`/`bool()` on each of the five forbidden cases of root `I1` raises its diagnostic before the script can branch on the value, and succeeds on a `Constant`; a `Time × RuntimeInput` value entering a baked sink fails with `RUNTIME_INPUT_IN_BAKED_SINK`.
   - **Hardening:** an IR referencing a path outside declared roots is rejected; a helper panic, hang and runaway allocation each leave the daemon serving the next job on both operating systems; ASan + UBSan builds and libFuzzer corpora for the untrusted input boundaries (IPC framing, FlatBuffers `Verify*`, `ExprIR`, SVG, glTF, `.pldn`) run clean.

## Design

Phase 1 inherits the six binding invariants `I1`–`I6` from `docs/doperpowers/specs/2026-12-05-palladion-design.md`. Internal layouts, wire formats, and build wiring below are **advisory** during Phase 1 (coordinated via `docs/doperpowers/plans/phase1-interface-ledger.md`) and freeze into `X1`–`X6` only at Phase 1 Recomposition.

### P1-D1. Repository & Build Layout (Advisory — owned and refined by `C1` + Interface Ledger)

- `cpp/ir/` — IR schemas (FlatBuffers `.fbs`/`.bfbs` serialized with `ForceDefaults(true)` and explicit IEEE-754 bit fields for `ExprIR` float literals), **schema-generated canonical BLAKE3 hasher** (build-time `.bfbs` codegen iterating all fields in canonical ID order with exact IEEE-754 bit hashing, explicit `(hash_ignore)` skips only), transitive `{has_runtime_input, has_time}` validator, `ExprIR` + IR-level forward-mode AD.
- `cpp/eval/` — Flicks clock, convex STN cue solver, Property Track Stack, `EvaluatedScene`, shutter-interval `FrameSnapshot`, key-pose/continuous layout orchestrator, `StatefulDomain` bakery (240 Hz cubic/Hermite).
- `cpp/curve/` — CPU curve kernel (arc-length trim, dash, `ClipperOffset` parallel inset/offset, adaptive flattening + **Clipper2** booleans, topology-aware morphing, SVG parser/importer).
- `cpp/render/` — `RenderDelegate` (per-entity visibility counters, `EntityID`, pre-overlay `BackdropRadiance`, scissored per-entity backdrop queries), Render Graph, C++23 SIMD Sparse Strips (analytic + per-sample bitmask), Slang 2D Layer Compositor, Clean Tier-1 Forward OpenPBR + 4× core MSAA + exact unbounded/preview alpha-OIT Depth Peeling with `(depth, draw_id)` coplanar tie-breaking + selective static-3D caching + motion/small-CoC adaptive `N` correlated uncovered-HDR resolver + two-layer HDR gather bokeh DoF post-pass, Slug `InWorldCard`, OpenColorIO 2.6 (built-in ACES 2.1 + bundled AgX config), and core 256-sample stratified `(0,8,2)`-net Sobol / 16×16 CMJ CPU Reference Oracle + fixtures.
- `cpp/rhi/` — Thin native Vulkan 1.3/1.4 and Metal 4 RHI + Slang compiler with per-target reflection, WGSL CI compile check (`slangc -target wgsl` + `tint`/`naga`), a CI-only WebGPU backend that creates and draws the Tier 0/1 pipelines on a core device (root `I6`), and `SPIRV-Cross`/`Naga` backup toolchain if Slang experimental MSL/WGSL hits bugs.
- `cpp/media/` — Standard `libavcodec`/`libavformat` wrapper driving hardware encoders (`hevc_nvenc` / `hevc_videotoolbox`), software masters (`libx265`, `libsvtav1`, ProRes 4444 alpha, `FFV1`), and single-pass final narration muxer (offset/gain/fades/EBU R128/priming).
- `cpp/daemon/` — Crash-only local Unix-socket `palladiond` with serialized FIFO queue, project-root path jail, `palladion-typeset-helper` supervisor (per-OS memory bound + `SIGKILL` watchdog), Layer-2 & Layer-3 linter, contact-sheet & slice CLI, and stateless `--worker --frame-range` mode.
- `rust/palladion_typeset_helper/` — Standalone recyclable Rust helper binary embedding `taffy` + `typst` + `mitex_parser` (rowan AST emitter) + `ttf_parser` + bundled exact-version Latin/Math/Mono/CJK fonts (direct Rust→Rust `taffy`↔`typst` measurement inside the helper).
- `shaders/` — Single-source Slang modules (standard WGSL core limits for Tier 0/1).
- `python/palladion/` — Approach D Python SDK (`ir`, `expr`, `math`, `gfx2d`, `charts`, `rig2d`, `scene3d`, `themes`, `genai`, `audio`, `cli`) + strictly separate `python/palladion_materializer/` package/binary (provider adapters, forced-aligner fallback, machine-local SQLite WAL `palladion.budget.db` spend/crash-journal ledger, Pass-2 speech drift check, exclusive-locked monotonic `palladion.lock.json` merger).
- `spikes/` & `tests/` — Labeled Wave-0 spike prototypes and unit/security/oracle/showcase test suites.

### P1-D2. Sequencing (binding — breadth is never built on unmeasured unknowns)

1. **Wave 0 (`S1`–`S5`)** runs in parallel. `S1`, `S2`, `S3` and `S5` gate `C1`. `S4` gates `C6` and `C7`. Each spike writes findings to `docs/doperpowers/ledgers/2026-12-05-p1-<id>-findings.md`.
2. **Wave 1 (`C1`)** is the foundation: thin in every subsystem, wide across all of them, on both backends. `C6` runs beside it.
3. **Wave 2 (`C2`–`C9`)** runs in parallel on trunk. A child may dispatch as soon as the `C1` milestones its section names are on trunk.
4. **Beside Wave 2:** integration (`C10`) and performance (`C11`) start when `C1` closes and run to the end of the phase.
5. **Recomposition** verifies `A1`–`A5`, runs the Scale Review, and freezes `X1`–`X6`.

### P1-D3. Scope and Real Scenes (binding)

Engineering capacity is treated as unlimited; what is scarce is calendar time and coordination. Nothing in this document is deferred to save effort. Work is cut so that as much as possible runs at once and so that every unit has one owner.

`examples/` holds real scenes, each a fragment of a video someone would publish, that together exercise every feature family in this document. They run in CI from `C1` onward on an explicit supported list, which only grows. The owner approves the topics of the three `A1` videos at the start, so every child builds toward them.

### P1-D4. Trunk and Schema (binding — replaces long-lived branches coordinated by a document)

Children merge to trunk in milestones, behind CI. One schema owner, the session holding this composite, lands shared IR additions on trunk; children rebase onto them. Parallel branches never reserve field-id ranges: FlatBuffers explicit ids must be contiguous from zero, so reserved gaps do not compile. The interface ledger (`docs/doperpowers/plans/phase1-interface-ledger.md`) is opened by this composite's session when Wave 1 dispatches. It records every shared record, file format, diagnostic code and diagnostic buffer with its owner and consumers; it coordinates, and what is on trunk is the contract.

### P1-D5. Reference Machines, Workloads and Prerequisites (binding)

- **Machines:** the Apple M1 Max development machine (macOS 27, Metal 4); an Apple M2 Pro with 16 GB reached over SSH (macOS 27), which serves as the second machine of `A4` and as the low-memory Mac in the performance record; a cloud NVIDIA L4 instance rented by the hour (Vulkan, HEVC and AV1 hardware encoding), pinned by image and driver version, with a capability manifest of the Vulkan features Tier 1 requires. A measurement taken on the Mac alone is **provisional** until repeated on the L4.
- **Workloads:** `W-math` (a typical 2D mathematics scene), `W-illus` (a heavy illustrated scene, on the order of 10⁴ paths and 50 filtered layers), `W-3d` (a Tier-1 scene with translucent parametric surfaces and in-world labels). In Wave 0 they are replayable display lists with fixed frame ranges and render presets, built by `S1` (2D) and `S3` (3D), so prototypes and existing rasterizers run the same input. Once the engine can render them, `C11` replaces each with a real scene from `examples/` of the same composition.
- **Prerequisites and their owners:**

| Prerequisite | Needed by | Owner |
|---|---|---|
| A cloud project able to start an L4 instance | Linux measurements in Wave 0; all Linux acceptance | the owner grants it; this composite's session provisions the machine |
| Topics of the three `A1` videos | `C10` | the owner |
| Provider keys for real calls | `S4`, `C6`, `C10` | the owner |
| Blob remote (an object-storage bucket or a shared directory) | `C6`, `A4`, `A5` | the owner decides; this composite's session provisions it |
| Look reviews | `C1` exit, `C10` | the owner |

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
| Spend | no cap on GPU rental or on real provider calls; spend is reported | 2026-12-06 |
| Foundation scope | engineering capacity is unlimited; `C1` stays wide | 2026-12-06 |
| 2D art source | a mix: agents write vector art in code, image models supply raster layers; no spike | 2026-12-06 |
| Agent guide as a shipped deliverable | not specified; the wording of `I1` is enough, and more can be added later if needed | 2026-12-06 |
| A video as a program of sections | not now: it touches how scene transitions can be expressed; the single-script model stands and sections are tried later | 2026-12-06 |
| `Screen` overlay over 3D inside a pixel | correlated per 3D sample (root `I4`) | 2026-12-06 |
| Second Mac | an M2 Pro with 16 GB is available over SSH | 2026-12-06 |
| Blob remote | pending | — |
| Topics of the three videos | pending | — |

---

## Children

### Wave 0 — Spikes (Deliverable = Findings, Never a Merge)

Each spike answers a question whose answer nobody has yet (root `U1`–`U5`). Checks whose answer is already known are unit tests in `C1`.

#### S1: Tier-0 Rasterizer — Cost, Baselines, Fastest Correct Mechanism — `spike (findings, never a merge)`

- **Purpose:** Retire Unknown `U1`: measure what conflation-free 2D costs at 4K against rasterizers that already exist, and choose the fastest mechanism that is correct.
- **Acceptance:** Committed findings report (`docs/doperpowers/ledgers/2026-12-05-p1-s1-findings.md`) with:
  - **Workloads:** replayable display lists for `W-math` and `W-illus` (paths, fills, strokes, layers, filters, per-frame transforms, a fixed frame range), built from public SVG illustration and Typst-typeset equations at the sizes `P1-D5` states.
  - **Prototype:** per-sample-mask Sparse Strips with GPU resolve and a minimal compositor, at 4K and 1080p. Reported: CPU strip time, GPU time, peak GPU memory, and render, encode and end-to-end throughput separately. The resolve shader and one captured strip buffer are published early for `S3`.
  - **Baselines:** `vello_cpu` and Blend2D on the same display lists, with each one's behaviour on the abutting-edge fixture.
  - **Mask width:** cost and maximum coverage error for 64-sample, 256-sample and hybrid masks, against exact analytic area on axis-aligned fixtures and the 256-sample reference elsewhere; this calibrates the single-pixel error floor `C2` and `A3` use.
  - **Correctness property every candidate must meet:** zero conflation bleed and `PSNR >= 48 dB` on the abutting-edge fixture.
  - **Verdict:** the fastest mechanism that meets the property (the prototype as designed, a hybrid that pays for per-sample coverage only where edges meet, or an adopted rasterizer with supersampling), with its margin over the others and what limits it. A verdict from the Macs alone is provisional (`P1-D5`).
- **Edges:** `blocked-by: —`; `blocks: C1`.
- **Contracts:** Feeds `I3, I4, I6`.
- **Design inheritance:** Root `I4` (Tier 0, oracle); `P1-D5`; `A2`, `A3`.
- **Required:** required for parent acceptance (knowledge gate for `C1`).
- **Status:** `not-dispatched (dispatchable now — after human gate)`.

#### S2: Typesetting Coverage, Equation Provenance, Helper Containment & SVG Import — `spike (findings, never a merge)`

- **Purpose:** Retire Unknown `U2`: find out how much real LaTeX the `mitex_parser` → Typst path handles, and prove the helper's process boundary on both operating systems.
- **Acceptance:** Committed findings report (`docs/doperpowers/ledgers/2026-12-05-p1-s2-findings.md`) with:
  - **Coverage:** `mitex_parser` → Typst on at least 2,000 LaTeX math strings harvested from public Manim sources: compile rate and failure classes. Bar: at least 95% compile.
  - **Layout against real LaTeX**, registered here before any result is seen: a sample of 200 compiled strings drawn with a seed recorded in the findings before the harvest; both renderings set in the same math font family and scaled to the same em; a string passes when its overall width and height are within 5% and each top-level term's centre is within 0.15 em of its LaTeX position after aligning origins. Bar: at least 90% pass. If the spike judges this tolerance wrong, it reports results under both the registered tolerance and the one it proposes.
  - Below either bar, the report sizes the tail and recommends extending the emitter or promoting external TeX to a cached first-class path.
  - **Provenance:** on 20 representative `amsmath` equations, every glyph and every synthesized bar, radical and delimiter carries the id of its syntax node; repeated terms, reordered sums, and many-to-one and one-to-many correspondences (`x + x → 2x`, `a(b + c) → ab + ac`) resolve deterministically.
  - **Latency:** per-equation typesetting time in a warm helper for equations not seen before, reported; cache hits excluded.
  - **Containment**, on macOS and on Linux: a Rust panic, a non-terminating job and a runaway allocation each end with the helper replaced, memory use bounded, and `palladiond` serving the next job. The report records which memory bound was installed on each OS and how it was verified (on macOS an address-space limit cannot be set below the process's existing virtual size, so it is not a footprint budget).
  - **In-helper layout:** `taffy` Flexbox and CSS Grid named areas measure `typst` text directly inside the helper process.
  - **SVG:** `usvg` in the helper imports a real illustration set into the node tree with ids and groups preserved, and reports what it flattens or drops.
- **Edges:** `blocked-by: —`; `blocks: C1`.
- **Contracts:** Feeds `I5`.
- **Design inheritance:** Root `I5` (helper, provenance, containment); `A3` (layout tolerance), `A5`.
- **Required:** required for parent acceptance (knowledge gate for `C1`).
- **Status:** `not-dispatched (dispatchable now — after human gate)`.

#### S3: GPU Substrate — RHI Shape on Vulkan & Metal 4, Core-WebGPU Validity, Slang Targets, Transparency — `spike (findings, never a merge)`

- **Purpose:** Retire Unknown `U3`: fix the RHI interface against both native APIs before it is built, since an interface designed on one and retrofitted to the other is the usual way two backends go wrong; and find every place Tier 0/1 would leave core WebGPU.
- **Acceptance:** Committed findings report (`docs/doperpowers/ledgers/2026-12-05-p1-s3-findings.md`) with:
  - **Workload:** a replayable `W-3d` display list (translucent parametric surfaces, in-world labels, motion blur) at the size `P1-D5` states.
  - **Prototype, written once in Slang:** 4× multisampled forward shading with depth peeling and a per-sample `(depth, draw_id)` tie-break key in a multisample-capable format; the correlated resolve of root `I4`, with unresolved samples kept on pixels whose samples differ and the per-sample `Screen` composite (its GPU time and memory reported, and both two-sample counterexamples checked across shutter steps and inside one pixel); an `EntityID` buffer and the coverage reduction; a Slug text card in perspective; and `S1`'s 2D resolve over its captured buffer. It runs on a hand-written Metal 4 harness on the M1 Max and a hand-written Vulkan harness on the Linux reference machine (and on the Mac through the KosmicKrisp Vulkan driver as a pre-flight).
  - **RHI interface proposal:** the interface both harnesses fit (command recording, resource binding within four groups, pipeline creation, multisampled targets, readback for encode), listing each place the two APIs differ and how the interface absorbs it, including Metal 4's command allocators and argument tables against Vulkan's descriptor sets and dynamic rendering.
  - **Validity run:** the same pipelines created and drawn from validated WGSL on a core WebGPU device with no optional features and default limits, at 1080p; the report lists every format, usage and limit constraint met and the layout that satisfies it.
  - **Slang targets:** direct Metal and WGSL output against the `SPIR-V → SPIRV-Cross / Naga` fallback on these shaders, with a verdict per target.
  - **Transparency:** plain depth peeling, Dual Depth Peeling, and any other exact technique that stays inside core WebGPU, on `W-3d` and on the 12-layer fixture (coplanar layers from distinct draws included); the verdict is the fastest exact one.
  - **Cross-backend:** frames from the two native harnesses compared, every difference explained.
- **Edges:** `blocked-by: —` (takes `S1`'s shader and buffer when published); `blocks: C1`.
- **Contracts:** Feeds `I4, I6`.
- **Design inheritance:** Root `I3` (static-3D reuse), `I4`, `I6`; `P1-D5`.
- **Required:** required for parent acceptance (knowledge gate for `C1`).
- **Status:** `not-dispatched (dispatchable now — after human gate)`.

#### S4: Provider & Narration Reality — `spike (findings, never a merge)`

- **Purpose:** Retire Unknown `U4`: the conditioning design, the conform policies, the lost-reply handling and narration-driven cue timing all assume provider behaviour nobody has measured.
- **Acceptance:** Committed findings report (`docs/doperpowers/ledgers/2026-12-05-p1-s4-findings.md`) from real calls, with the spend reported (the owner set no cap, 2026-12-06):
  - **Per provider:** accepted conditioning inputs and which combine (first frame, last frame, reference images, reference video); durations; output frame rate, codec, bit depth and colour tags; result URL lifetime; whether a seed reproduces output; cost per second by tier; whether the provider offers a per-key quota and a usage API.
  - **Recovery:** whether a request that was accepted but whose reply was lost can be found again by an identifier the client chose, and its result downloaded. This decides for which providers `UNKNOWN_PENDING_RECONCILE` can be resolved without paying twice.
  - **Conditioning fidelity:** how closely a returned clip's first and last frames match the frames supplied, which sets the residual the `MediaNode` conform policies must absorb.
  - **Draft and final:** whether a cheaper tier's result predicts the final tier's result for the same request well enough to approve on.
  - **Cadence:** sample clips of provider-rate video conformed to 60 fps by nearest frame, by blending and by learned interpolation, for the owner to judge.
  - **Narration:** word-timestamp error of provider timestamps and of forced alignment against hand labels, on at least 5 minutes of spoken mathematics, and from it the speech-sync tolerance `A1` uses.
  - **Verdicts:** the adapter contract; the default conform policy; whether interpolation enters Phase 1; guidance on master frame rate for videos with generative cuts.
- **Edges:** `blocked-by: —`; `blocks: C6, C7`.
- **Contracts:** Feeds `I2, I5`.
- **Design inheritance:** Root `I2` (materialization order), `I5`; `A1`, `A5`.
- **Required:** required for parent acceptance (knowledge gate for `C6`, `C7`).
- **Status:** `not-dispatched (dispatchable now — after human gate)`.

#### S5: Expression Shaders in the Edit Loop — `spike (findings, never a merge)`

- **Purpose:** Retire Unknown `U5`: a changed `ExprIR` expression may need a new shader inside the edit loop of `A2`, and how expressions reach the GPU is fixed in `C1`.
- **Acceptance:** Committed findings report (`docs/doperpowers/ledgers/2026-12-05-p1-s5-findings.md`) with the time from a changed expression to a drawable pipeline, on Metal 4 and on Vulkan, for 20 expressions of the kinds real scenes use (plotted functions, parametric curves and surfaces with derivative normals), through three paths: generating Slang and compiling it; emitting the target shader language directly from `ExprIR`; and a fixed interpreter shader over an expression tape. Reported per path: latency cold and warm, steady-state frame cost, and whether it stays inside core WebGPU. Verdict: the fastest path for the edit loop and the fastest for masters, which may differ.
- **Edges:** `blocked-by: —`; `blocks: C1`.
- **Contracts:** Feeds `I2, I6`.
- **Design inheritance:** Root `I2` (`ExprIR`), `I6`; `A2`.
- **Required:** required for parent acceptance (knowledge gate for `C1`).
- **Status:** `not-dispatched (dispatchable now — after human gate)`.

---

### Wave 1 — Foundation

#### C1: Foundation — Every Seam, Both Backends, End to End — `plan`

- **Purpose:** Establish what every other child builds on, and prove each seam between subsystems on both backends before breadth fans out: build and CI, IR and evaluation core, the RHI with its Vulkan and Metal 4 backends, daemon and helper, a minimal Tier 0, a minimal Tier 1, a minimal frame pipeline, diagnostics, the reference harness, static-interval caching and encode. It is thin in each subsystem and wide across all of them. A seam left out here would be invented separately by parallel children and collide at integration.
- **Acceptance:**
  - **G1 — Build and CI:** the C++ core, the Rust helper and the Python packages build on macOS arm64 and Linux x86-64, in release and under address and undefined-behaviour sanitizers; CI builds and renders the supported list in `examples/`.
  - **G2 — IR and evaluation core:** schema with generated canonical hash; a round-trip test (Python → wire → C++ → `.pldn` → reload) that preserves every bit including `-0.0`, and a test that every field not marked non-semantic changes the hash. Binding-time validation including `RUNTIME_INPUT_IN_BAKED_SINK`, and one closed-package test in which a `RuntimeInput` slider moves an `ExprIR` curve. `ExprIR` value, derivative (within 1e-6 of finite differences) and interval evaluators. Timing solve fixtures: a conflicting cycle is named; a hard half-frame offset raises `GRID_INFEASIBLE`; the odd-sum case returns whole frames; two runs agree. Track fixtures: half-open boundaries, `from_current()`, `AMBIGUOUS_PREDECESSOR`, `PROPERTY_CONFLICT`. Frame rate is part of the package hash.
  - **G3 — RHI and backends:** the RHI interface `S3` proposed, with hand-written Vulkan and Metal 4 backends and the Slang toolchain `S3` selected. Every pipeline in this child runs on both, and their frames agree within a registered tolerance.
  - **G4 — One fixture through every seam, on both backends:** a 2D mathematics scene (equation, flex and grid layout, a plotted `ExprIR` function, a build-time-sampled function, narration cues, a baked spring) with one Tier-1 PBR object, an in-world text card, a display-referred screen label over a varying backdrop, and a half-occluded focal object. It runs from plain `python3` through the path-jailed daemon and the helper to Tier 0, minimal Tier 1, a view transform and the display-linear composite; emits entity ids, backdrop radiance and per-entity coverage; passes basic lint; produces a contact sheet and a layout dump; and encodes to MP4. It replays from its `.pldn` with no Python to bit-identical raw frames on the same host. Its speech cues come from a fixture of word timestamps, which moves to `C6`'s lockfile format when that lands. Expressions reach the GPU by the path `S5` selected. Edit-loop time is measured and reported.
  - **G5 — Reference harness:** the core 256-sample stratified CPU Reference Oracle, the closed-form fixture runner, and comparison against OpenColorIO's CPU processor, so render children verify independently; the fixture's frames pass it.
  - **G6 — Static-interval caching:** cached and `--no-cache` renders are bit-identical.
  - **G7 — Look gate:** the owner reviews three short clips rendered from `examples/`.
  - If a spike reported a provisional verdict, `C1` repeats that measurement on the L4 before Wave 2 dispatches.
  - **Sizing:** the plan runs three tracks in parallel (IR and evaluation; RHI and backends; daemon and helper), joined by `G4`. If the plan trips the split signals at dispatch, `C1` becomes a composite of those tracks with `G4`–`G7` as its recomposition.
- **Edges:** `blocked-by: S1, S2, S3, S5`; `blocks: C2, C3, C4, C5, C7, C8, C9, C10, C11`.
- **Contracts:** first implementation of what becomes `X1`, `X3`, `X4`, `X6`.
- **Design inheritance:** root `I1`–`I6`; `P1-D1`–`P1-D8`; the verdicts of `S1`, `S2`, `S3`, `S5`; `A3`, `A4`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by S1, S2, S3, S5)`.

---

### Wave 2 — Parallel Breadth

#### C2: 2D Illustration — Content Kernel, Compositor, SVG, Image Layers, Rigs — `plan`

- **Purpose:** Kurzgesagt-class programmatic 2D over the Tier-0 path.
- **Acceptance:**
  - **Curves:** arc-length trim, dashing, offsetting, booleans (union, subtract, intersect, exclusive-or) and fillets match analytic fixtures; rendered flattening error stays within 0.1 px; morphs between shapes of different topology run without self-intersection pops on the fixture set.
  - **SVG:** the illustration set imports with ids, groups, gradients, clips and masks intact and animatable; unsupported features produce diagnostics; at least 95% of the resvg tests in the categories the plan declares in scope pass at the registered tolerance.
  - **Compositor:** multi-stop gradients, clipped shading and rim bands, grain and halftone, blend modes, alpha and luma mattes, blur, glow, drop and inner shadow, displacement. Abutting edges meet the `A3` conflation bar. Unchanged layers are reused bit-identically.
  - **Image layers:** raster images place, transform, mask and mesh-warp, colour-managed from their tags, and are read from the blob store by hash.
  - **Themes:** design tokens and tactile styles restyle a scene without touching its structure.
  - **Rigs:** bones, analytic two-bone IK, baked iterative IK and follow-through springs, bendy limb strokes, cage warp on vectors and images; a moving rig passes same-host shard parity.
  - Every compositor shader passes the conformance lane; illustrated scenes join `examples/`; throughput on `W-illus` is reported at each milestone.
- **Edges:** `blocked-by: C1`; `blocks: C10`.
- **Contracts:** root `I2`, `I3`, `I4`, `I6`.
- **Design inheritance:** root `I4` Tier 0 and content-kernel mechanisms; `S1`, `S2` verdicts; `A3`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C3: Authoring Surface, Mathematics and Charts — `plan`

- **Purpose:** The complete agent-facing API for mathematics, layout and charts.
- **Acceptance:**
  - **Surface:** the API of root `I1`; a diagnostic naming the fix for accidental Manim CE idioms and for each misuse the guards below catch.
  - **Authoring guards:** the five-case `float()`/`bool()` matrix of `A5` passes in the production SDK, with the permitted `Constant` and static-geometry reads as controls.
  - **Mathematics:** `MathTex` with structural morphing (repeated terms, reordering, many-to-one and one-to-many), term highlight, braces, and the `engine="tex"` opt-in, whose cold-cache width read raises `UNMATERIALIZED_EXTERNAL_TEX` and whose measured width feeds layout; `Axes`; `NumberPlane` stable at 1,000× zoom; `ParametricCurve` with traced and build-time-sampled functions, and plots that break at discontinuities; `ParametricSurface` with derivative normals; `RiemannRectangles`, `VectorField`, `MatrixTransform`, `Graph`.
  - **Layout:** flex and grid containers; key-pose avoidance valid over the swept interval; continuous anchoring; layered flowchart and graph layout with routed edges.
  - **Charts:** animated bar, line, scatter and pie charts, flowcharts and node graphs with automatic ticks and collision-free labels.
  - Mathematics scenes join `examples/` as trunk becomes able to render them.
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
  - **Resolve:** shutter-step accumulation with the correlated formula of root `I4`; an interface through which a 3D pass supplies its resolved buffers and the unresolved samples of pixels whose samples differ; the per-sample `Screen` composite of root `I4`; the fixtures `TM(mean L)` and the swapped-backdrop pair (in both readings) pass against a synthetic scene-referred backdrop. 2D motion blur costs in proportion to screen velocity.
  - Its shaders pass the conformance lane; throughput on `W-math`, with and without motion blur, is reported at each milestone.
- **Edges:** `blocked-by: C1`; `blocks: C10`.
- **Contracts:** root `I3`, `I4`, `I6`.
- **Design inheritance:** root `I4` colour and resolve; `A3`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C5: Tier-1 3D and 2D-in-3D — `plan`

- **Purpose:** Production Tier-1 rendering with exact 2D-in-3D integration, aligned with Tier 2 in materials and units.
- **Acceptance:**
  - **Shading:** forward OpenPBR with physical lights, image-based lighting and a physical camera; the analytic 3D fixtures of `A3` pass.
  - **Transparency:** the guarantee of root `I4` holds on its fixtures: twelve layers, coplanar layers from distinct draws, preview overflow reported, master completes or errors.
  - **2D-in-3D:** every embedding in both radiometric domains; `DISPLAY_BEHIND_TRANSMISSIVE` raised where specified.
  - **Resolve:** the 3D pass supplies its resolved buffers and the unresolved samples of pixels whose samples differ through `C4`'s interface; once `C4`'s resolve is on trunk, the emissive-trail, in-world-card and outline-fringe fixtures of `A3` pass; static-view reuse is bit-identical to `--no-cache`.
  - **Depth of field:** small circles of confusion by lens jitter and large ones by the scene-referred gather pass; the large-bokeh fixture of `A3` passes.
  - **Assets:** glTF import with axis conversion, its files read from the blob store by hash; the Khronos sample subset within the registered tolerance; the importer fuzzed.
  - **Diagnostics:** entity ids, backdrop radiance and per-entity coverage with the semantics of root `I4`, passing the `A3` coverage fixtures.
  - Every Tier-1 pipeline passes the conformance lane; throughput on `W-3d` is reported at each milestone.
- **Edges:** `blocked-by: C1`; `blocks: C10`.
- **Contracts:** root `I3`, `I4`, `I6`.
- **Design inheritance:** root `I4`, `I6`; `S3` verdict; `A3`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C6: Materializer — Broker, Spend, Blob Store, Provider Adapters, Speech — `plan`

- **Purpose:** The privileged side: everything between a declared generation or speech request and a durable, locked asset.
- **Acceptance:**
  - **Formats first:** the request manifest and the lockfile format are published in the interface ledger as its first milestone, and `C1`'s speech fixture is converted to the lockfile format.
  - **Broker and spend:** the brokered-profile, spend and fresh-clone tests of `A5` pass against a deterministic mock provider in CI; the documentation states what the local profile does and does not provide.
  - **Blob store:** put, get, verify, push to and hydrate from the remote, for materialized media and for imported assets; a paid completion is acknowledged only after local and remote durability; the blob-closure half of `A4`'s second-machine check.
  - **Adapters:** video, image and speech adapters to the contract `S4` set; recovery by client identifier where the provider supports it; placeholder plates before anything is materialized; forced alignment as a fallback for word timestamps.
  - **Conditioning:** the conditioning modes `S4` found available; the staleness cases of `A5`, including accept-and-repin.
  - **Orchestration:** once `C1` is on trunk, the eight-step materialization order of root `I2` runs for a scene, including `SPEECH_REQUEST_DRIFT`.
- **Edges:** `blocked-by: S4` (runs beside `C1`; its orchestration milestone lands after `C1`); `blocks: C10`.
- **Contracts:** root `I2`, `I5`.
- **Design inheritance:** root `I5`; `S4` verdicts; `A4`, `A5`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by S4)`.

#### C7: Media and Assembly — Conform, Encode, Chunks, Narration Mux — `plan`

- **Purpose:** From rendered frames and locked media to a finished master.
- **Acceptance:**
  - **Media in:** locked clips and stills decode into the frame pipeline, colour-managed from their tags; conform policies for cadence, colour match and transition absorb duration and cadence residuals; interpolation if `S4` ruled it in.
  - **Encode:** hardware and software encoders; closed-GOP chunks that concatenate by stream copy; the chunk bullet of `A4`.
  - **Assembly:** final assembly with no Python concatenates the chunks, runs the narration mux once, and writes captions; the assembly half of `A4`'s second-machine check.
  - **Workers:** stateless `--frame-range` workers; the shard-parity bullet of `A4`.
  - Encode and end-to-end throughput are reported at each milestone.
- **Edges:** `blocked-by: C1, S4`; `blocks: C10`.
- **Contracts:** root `I3`, `I5`.
- **Design inheritance:** root `I5` media mechanisms; `S4` verdicts; `A2`, `A4`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1, S4)`.

#### C8: Lint, Diagnostics Consumers and Review Artifacts — `plan`

- **Purpose:** The agent's self-correction loop: findings an agent can act on, and artifacts that show layout and motion without a human watching.
- **Acceptance:**
  - **CPU layer:** swept-interval collisions aware of semantic roles and relations, safe frames per aspect, legibility, reading time, boundary pops, never-visible elements, timing slack and infeasibility, and the diagnostic codes of the root spec, each with entity id and `file:line`.
  - **Rendered layer:** contrast, focal occlusion and flicker on the deterministic schedule of root `I5`, each finding with measured value against threshold and affected time range, plus an evidence crop on request.
  - **Accuracy:** every defect in the seeded defect suite is caught; zero error-level findings on the clean scenes in `examples/`, including illustrated scenes with intentional decorative overlap.
  - **Artifacts:** contact sheet; per-timestamp layout dump (bounds, visibility, order, style) with a published schema; filmstrips or onion skins for a time range; a timeline table of clips against narration words.
  - **Loop:** edit-loop time on `examples/` is reported at each milestone.
- **Edges:** `blocked-by: C1`; `blocks: C10`.
- **Contracts:** root `I3`, `I4`, `I5`.
- **Design inheritance:** root `I5` lint and review mechanisms; `A1`, `A2`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C9: Reference Suite, Conformance Lane, Parity Gates and Hardening — `plan`

- **Purpose:** The evidence machinery for `A3`–`A5`, independent of the children it checks.
- **Acceptance:**
  - **Reference suite:** `C1`'s harness extended to the full correctness suite of `A3` (the CPU oracle, closed-form fixtures, OpenColorIO's CPU processor, analytic 3D fixtures and the external suites), run in CI, accepting fixtures from the other children as they land. Tolerances for the external suites and for cross-backend agreement are registered in this child's plan before the first run.
  - **Conformance lane:** a WebGPU backend behind the RHI interface, used in CI only, on which every Tier 0/1 pipeline on trunk is created and drawn from validated WGSL on a core device with no optional features and default limits at 1080p; a pipeline that cannot be is a CI failure.
  - **Cross-checks:** Vulkan against Metal 4 on every fixture, and the shaders on a CPU Vulkan driver as an extra executor.
  - **Parity gates:** the same-host checks of `A4`.
  - **Hardening:** sanitizer builds; fuzz corpora for the third-party-format parsers; crash-only daemon restart with caches intact; the helper containment cases; the capability manifest check on the L4; the harness for the brokered-profile tests.
- **Edges:** `blocked-by: C1`; `blocks: C10`.
- **Contracts:** root `I3`, `I4`, `I5`, `I6`.
- **Design inheritance:** root `I4` oracle, `I5` hardening, `I6`; `A3`, `A4`, `A5`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

---

### Beside Wave 2

#### C10: Integration and Three Videos — `plan`

- **Purpose:** Integration is work with an owner, not a status flip at the end. This child keeps real videos building and rendering on trunk from the foundation onward, fixes the seams only real videos expose, and delivers `A1`.
- **Acceptance:**
  - **M1 — First full-length video:** as soon as `C3`'s mathematics, `C6`'s speech, `C7`'s encode and assembly and `C8`'s basic lint have merged, a narrated mathematics video of at least 8 minutes with real speech builds and renders on trunk and stays in CI. The owner looks at it.
  - **M2 — Three videos:** the `A1` videos exist as scripts in the repository with their lockfiles, masters and captions, each authored by agents; the owner has reviewed each, and every engine defect they named is fixed.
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
  - **Harness:** the pinned workloads in `perf/`, moved from Wave-0 display lists to real scenes of the same composition as the engine becomes able to render them; one command produces the performance record of `A2` on either reference machine.
  - **Tracking:** the workloads run on every merge; a slowdown beyond measurement noise is reported to the child whose merge caused it.
  - **Rounds:** profile, find what limits each workload, change it through the child that owns the code, measure again. The edit loop is a workload like the others. If a profile shows frame transfer or encode staging limiting throughput, zero-copy encode is pulled into Phase 1.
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
  S2 typesetting ────┼──► C1 foundation ──► C2, C3, C4, C5, C8, C9
  S3 GPU substrate ──┤         │
  S5 expr shaders ───┘         │
  S4 providers ────────────────┴──► C7 media and assembly   (needs C1 and S4)
  S4 ──► C6 materializer   (runs beside C1)

C1 ──► C10 integration and C11 performance (run beside Wave 2; close after C2–C9)
C10, C11 ──► Recomposition: A1–A5, Scale Review, freeze X1–X6
```

Hand-off inside Wave 0: `S1` publishes its resolve shader and a captured buffer to `S3`.

## Verification

- **This composite:** self-review; a design critique and two technical reviews of an earlier, larger revision, of which the owner accepted the parts recorded here item by item. This cut has had no independent read since.
- **Spikes:** committed findings against what each section registers; no merge into production paths.
- **Plans (`C1`–`C11`):** standalone execution documents under `docs/doperpowers/plans/`, each with an independent buildability review.
- **Branches:** whole-branch `doperpowers:review-code` at `high` for `C1`, `C3`, `C4`, `C5`, `C6` and `medium` for `C2`, `C7`, `C8`, `C9`, `C11`. `C10` is verified by the owner's reviews and its records.
- **Recomposition:** Scale Review, `A1`–`A5` on both reference machines, lineage check of every child's parent pin, then the freeze.

## Risks & Mitigations

| Risk | Mitigation |
|---|---|
| Slang's `experimental` Metal or WGSL backend breaks on Tier 0/1 shaders | Explicitly tested in `S3` on M1 Max and the Linux reference machine; clean fallback to `Slang → SPIR-V (supported) → SPIRV-Cross (MSL) / Naga (WGSL)` with zero shader rewrites. |
| Per-sample 2D or exact transparency is slow | `S1` and `S3` compare mechanisms on the pinned workloads, existing rasterizers included, and take the fastest correct one before `C1` is built; oracle bounds are not relaxed. |
| `mitex_parser` lacks a command spec for an uncommon LaTeX macro | `S2` measures the compile rate on at least 2,000 real LaTeX strings and sizes the failing tail; unsupported exotic macros route cleanly to explicit `engine="tex"` opt-in with actionable diagnostics. |
| Parallel Wave-2 branches drift on shared IR/schema fields | Maintain `docs/doperpowers/plans/phase1-interface-ledger.md` as single coordination ledger; the IR schema has one owner through whom every schema change lands, because FlatBuffers field ids must be contiguous from 0 and cannot be reserved in ranges. |
| Linux GPU runner unavailable locally during Mac development | Run Vulkan 1.3/1.4 CI and oracle gates on the hourly cloud L4 of `P1-D5` (Lavapipe smoke tests never substitute for real Vulkan GPU gates in `A1`–`A5`). |

## Deferred / Out of Scope

**Deferred (owned by `P2`–`P5` or backlog):**
- Tier-1.5/2 Hardware Path Tracing, MaterialX node graphs, OpenUSD/Alembic/OpenVDB/3DGS import, OpenSubdiv, Manifold CSG, 3D skeletal rigging, full Audio DSP/SFX/ducking/scrubbing, post-AI perception passes (matting, monocular depth, optical-flow retiming), and optional zero-copy hardware video I/O (`AVVulkanFramesContext`/`CVMetalTextureCache`) if profiled → `P2`.
- Jolt rigid bodies, GPU cloth/fluid/smoke/hair physics, and scientific PDE/high-cardinality particle & graph solvers → `P3`.
- Direct implicit/SDF/4D-sliced geometry, non-linear geodesic ray transport, and spectral/caustic integrators → `P4`.
- Phase 5 third thin WebGPU RHI backend (`cpp/rhi/webgpu/`, Emscripten WASM player, AOT WGSL + compact OCIO LUT web `ScenePackage` export, WebCodecs adapter) and optional light native preview window → `P5`.
- A video as a program of independently built sections (root, Deferred): to be tried later; the single-script model stands for now (owner, 2026-12-06).
- IR-diff sessions / sub-100 ms live reload, multi-tenant gRPC/VRAM quotas, and syntax-highlighted code-diff widgets → backlog.
- The Slang `RayQuery` check on Metal 4 and Vulkan, which runs as the first spike of `P2`.

**Explicitly Out of Scope (Standing Exclusions):**
- DirectX 12 / Windows desktop backend (`I6`).
- Drop-in Manim CE `.points` emulation or mutable global `Scene` runtime (`I1`).
- Per-shard audio muxing or full DAW DSP inside Phase 1's minimal narration lane (`I5`).
- Silent fallback to external TeX/Tectonic (`I5`).
- Cross-architecture CPU bit-exactness / `CORE-MATH` Rust interposition (`I3`).

## Tracking Map

> **Approved Phase-1 cut baseline commit:** pending human gate approval of the streamlined cut.

| Child | Grain | Artifact | Status | Closing Evidence |
|---|---|---|---|---|
| `S1` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s1-findings.md` | `not-dispatched` | — |
| `S2` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s2-findings.md` | `not-dispatched` | — |
| `S3` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s3-findings.md` | `not-dispatched` | — |
| `S4` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s4-findings.md` | `not-dispatched` | — |
| `S5` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s5-findings.md` | `not-dispatched` | — |
| `C1` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c1-foundation.md` | `not-dispatched (blocked-by S1, S2, S3, S5)` | — |
| `C2` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c2-2d-illustration.md` | `not-dispatched (blocked-by C1)` | — |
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

Pending — written when Phase 1 closes after Scale Review, Parent-Level Acceptance `A1`–`A5` verification, and formal freeze of `X1`–`X6`.
