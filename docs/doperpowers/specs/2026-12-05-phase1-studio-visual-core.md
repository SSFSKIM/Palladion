# Phase 1 — Studio Visual Core (2026-12-05)

> **Parent:** `docs/doperpowers/specs/2026-12-05-palladion-design.md`, child `P1`, `parent-pin: 402427dcd52e620188f634c2b04a83632db6b486 (sha256:9095fdb7a44fc035bc54738d56776668ed4d6fcbcf9ec4c122875c2050f6eccb)`. **Level name:** Phase 1. Children dispatch per their grain hint, each carrying its section as its spec; every child artifact (plan, spike findings, ledger, PR, or ticket) opens by citing this document (path + child id + parent pin).

## Purpose

Build the engine for the daily workload: mathematics, 2D illustration and some 3D, narrated, with occasional generative cuts. When Phase 1 closes, an automated studio pipeline authors a video as a program of sections in declarative Python, iterates on a section in about one second, materializes speech and generative media under spend control, and renders narrated 4K60 masters on macOS Apple Silicon and Linux GPU, re-rendering only the sections an edit touched.

Phase 1 is done when three real videos have shipped through it and the owner has looked at them, when agents that have never seen the API can author sections with it, and when pinned workloads render at the registered speeds. At Recomposition the cross-phase contracts `X1`–`X6` of the root spec freeze on that evidence.

Terms (`Section`, `Program`, `frame key`, `render epoch`, `blob store`, the three trust roles) are defined in the root spec.

## Parent-Level Acceptance

All six hold on macOS Apple Silicon and on the Linux reference machine (`P1-D5`).

1. **A1 — Three real videos.** Agents author, from briefs and holding only the shipped guide, stubs and CLI:
   - (a) a narrated mathematics video of at least 8 minutes with real synthesized speech;
   - (b) a Kurzgesagt-style illustrated explainer of at least 3 minutes;
   - (c) a mixed video of at least 2 minutes with Tier-1 3D mathematics and at least one real conditioned generative video cut.
   Each builds to closed `ScenePackage`s, passes `lint --strict` with zero errors, and renders a 4K60 master with loudness-normalized narration and a caption file. Every visual cue fires within ±1 frame of its cue timestamp in the lockfile. **The owner reviews each video and signs it off**; their notes become corrective work before closure.
2. **A2 — Agent authoring.** On 24 held-out section briefs, run three times each (72 runs) by cold-context mid-tier agents with a limit of 6 build attempts and 10 minutes per run, where success means the section builds, `lint --strict` reports zero errors, and every hidden assertion over the layout dump and IR passes: at least 85% of runs succeed; at least 60% build on the first attempt; median attempts are 2 or fewer; every brief succeeds at least once; every failure caused by a non-existent API produced a diagnostic naming the fix. On the mathematics stratum the owner prefers the Palladion result over a Manim baseline in at least 8 of 12 blind pairs. *(These thresholds are priors. `S1` measures the baseline and proposes final numbers before `C3` starts; after that they are fixed.)*
3. **A3 — Speed.** Measured wall-clock on the reference machines with the pinned workloads of `P1-D5`, including encode:
   - **Edit loop:** after a local edit in a section of up to 60 seconds, plain `python3` → IR → solve, layout and lint → 12-cell contact sheet completes in a median of 1.0 s or less with warm daemon and helper. The same bound holds when the edit changes an `ExprIR` expression.
   - **Master throughput at 4K60:** `W-math` at 60 fps or more without motion blur and 15 fps or more with it; `W-illus` at 15 fps or more; `W-3d` at 15 fps or more.
   - **Preview throughput at 1080p:** `W-math` and `W-3d` at 60 fps or more; `W-illus` at 30 fps or more.
   - **Incremental render:** after editing one section of video (a), the master rebuild re-renders that section only, reuses every other section's encoded chunks, and takes no longer than that section's render plus assembly.
   *(Bars are pre-registered here. `S2` and `S4` may propose a revision with evidence before `C1` starts; after that they are fixed, and a miss reopens the mechanism, not the bar.)*
4. **A4 — Visual correctness.** The reference suite of root `I4` passes on the Phase 1 backend route and in the core-WebGPU conformance lane:
   - abutting flat shapes show zero conflation bleed and at least 48 dB PSNR against the 2D coverage reference;
   - an opaque display-referred sRGB colour is byte-identical on sRGB output and within ΔE2000 of 1 on Display P3 and PQ output, on `Screen` and `PlanarInWorld`;
   - GPU colour matches OpenColorIO's CPU processor for AgX and ACES 2.1 within one code value at 8 bits;
   - a 12-layer translucent stack equals sorted back-to-front compositing, including coplanar layers from distinct draws; a preview that caps layers reports it;
   - the resolve fixtures pass: `TM(mean L)` with no overlay; the swapped-backdrop pair read as two shutter steps (`0.50` and `1.00`); a label riding a moving emissive object leaves no leak along the trail; a display-referred in-world card at 2-of-4 samples on a silhouette;
   - analytic 3D fixtures (white furnace, Lambert sphere, grey card at known EV) pass; Khronos glTF sample models and the in-scope resvg tests pass at their stated loose tolerances; equation layout stays within tolerance of real LaTeX on the comparison set; plots of `tan x`, `1/x` and `floor x` do not connect across discontinuities (tolerances for the external suites are registered in `C7`'s plan before its first run; the LaTeX tolerance is the one `S3` set);
   - per-entity coverage returns 0 for a fully hidden focal object, `t` behind an occluder of transmittance `t`, and correct fractions for two overlapping focal spheres.
5. **A5 — Reproducibility and portability.**
   - A program's `.pldn` packages plus their hydrated blobs render on a second machine with no Python interpreter, no network, an initially empty asset cache and the origin machine unreachable.
   - On one host, raw frames are bit-identical between cached and `--no-cache` renders, between monolithic and shuffled random-access renders on cold caches, and across non-aligned shards (`0:137`, `137:419`, `419:600`) of a section with a moving baked rig.
   - Encoded chunks concatenated by stream copy decode to exactly the frames of a single-pass encode's source.
6. **A6 — Trust and spend.**
   - **Brokered profile:** with the materializer running under another principal, a section script cannot read provider credentials, cannot write the ledger, lockfile or blob store, and cannot cause a paid request except through a declared generation node.
   - **Local profile:** the documentation states that it provides accident containment only.
   - **Spend:** two concurrent refreshes racing for one remaining attempt make at most one provider call; a dropped provider reply enters `UNKNOWN_PENDING_RECONCILE` and is not resubmitted; a crash on either side of the durable acknowledgement loses no paid completion; a second build that would change a speech request fails with `SPEECH_REQUEST_DRIFT`; a final-tier request without approval is refused.
   - **Fresh clone:** with an empty ledger and asset cache and access to the blob remote, materializing one new asset keeps every existing binding and re-spends nothing.
   - **Conditioning:** an unrelated edit and a render-epoch change with identical pixels both reuse the asset; a render-epoch change with visibly different pixels, a moved contributing keyframe, and a prompt edit each raise `STALE_CONDITIONING`; none spends.
   - **Authoring guards:** `float()`/`bool()` on each of the five forbidden cases of root `I1` raises its diagnostic and succeeds on a `Constant`; a `Time × RuntimeInput` value entering a baked sink fails with `RUNTIME_INPUT_IN_BAKED_SINK`.
   - **Hardening:** an IR referencing a path outside declared roots is rejected; a helper panic, hang and runaway allocation each leave the daemon serving the next job on both operating systems; sanitizer builds and fuzz corpora for the third-party-format parsers run clean.

## Design

Phase 1 inherits `I1`–`I6` from the root. The rules below are local to Phase 1.

### P1-D1. Repository Layout (advisory — owned by `C1`)

- `python/palladion/` — the authoring SDK; `python/palladion_materializer/` — the materializer, a separate package and executable.
- `cpp/ir/` (schema, generated canonical hash, binding-time validator, `ExprIR` evaluators), `cpp/eval/` (time, timing solve, tracks, `EvaluatedScene`, `FrameSnapshot`, bakes), `cpp/curve/` (2D content kernel), `cpp/render/` (`RenderDelegate`, Tier 0, compositor, Tier 1, colour, diagnostics), `cpp/rhi/` (RHI interface and the backend route `F1` selects), `cpp/media/` (encode, mux, assembly), `cpp/daemon/` (`palladiond`, helper supervision, lint, CLI modes).
- `rust/palladion_typeset_helper/` — layout, typesetting, SVG parsing.
- `shaders/` — single-source Slang. `corpus/` — the `S1` corpus sections, run in CI. `tests/` — unit, reference, parity, hardening. `spikes/` — Wave-0 prototypes, never merged into production paths.

### P1-D2. Sequencing (binding — breadth is never built on unmeasured unknowns)

1. **Wave 0 (`S1`–`S5`)** runs in parallel. `S1`–`S4` gate `C1`; `S5` gates `C5`. Each spike writes findings to `docs/doperpowers/ledgers/2026-12-05-p1-<id>-findings.md` against the bars registered in its section.
2. **Wave 1 (`C1`)** is a walking skeleton: one real corpus section from Python to MP4, with the build, CI, trunk and core contracts.
3. **Wave 2 (`C2`–`C7`)** runs in parallel on trunk.
4. **Wave 3 (`C8`)** produces the three videos and the acceptance measurements.
5. **Recomposition** verifies `A1`–`A6`, runs the Scale Review, and freezes `X1`–`X6`.

### P1-D3. The Corpus Is the Workload (binding — keeps every child aimed at real videos)

`S1` produces 15–20 target section scripts for real videos in the daily mix, approved as a list by the owner. That corpus is the workload for the other spikes, the feature census that orders Wave-2 work, the fixture set for lint, the source of the pinned workloads, and the CI suite from `C1` onward. A feature no corpus section uses is deferred to `P2` unless the owner overrules; the standing candidates are the large-bokeh gather pass and PQ HDR10 output. Held-out briefs for `A2` are written by `S1` and kept outside this repository.

### P1-D4. Trunk and Schema (binding — replaces long-lived branches coordinated by a document)

Children merge to trunk in milestones, behind the corpus CI. One schema owner, the session holding this composite, lands shared IR additions on trunk; children rebase onto them. Parallel branches never reserve field-id ranges: FlatBuffers explicit ids must be contiguous from zero, so reserved gaps do not compile. The interface ledger (`docs/doperpowers/plans/phase1-interface-ledger.md`) records every shared record, diagnostic code and diagnostic buffer with its owner and consumers; it coordinates, and the schema on trunk is the contract.

### P1-D5. Reference Machines, Workloads and Prerequisites (binding — the bars mean nothing without them)

- **Machines:** the Apple M1 Max development machine (macOS 27); one Linux reference machine with an NVIDIA GPU, pinned by model and driver, with a capability manifest (the Vulkan features Tier 1 requires, such as sample-rate shading, and HEVC hardware encoding). Vulkan 1.3 devices need explicit feature checks; a version number does not qualify a device.
- **Workloads**, taken from the corpus and fixed by `S1`: `W-math` (a typical 2D mathematics section), `W-illus` (a heavy illustrated section, on the order of 10⁴ paths and 50 filtered layers), `W-3d` (a Tier-1 section with translucent parametric surfaces and in-world labels).
- **Prerequisites and their owners:**

| Prerequisite | Needed by | Owner |
|---|---|---|
| Ruling on `F1` (backend rule) and `F2` (2D art source) | gate | the owner |
| Linux reference machine | `S2`, `S4` Linux measurements; all Linux acceptance | the owner decides how it is provided; this composite's session provisions it |
| Approved corpus list | `S1` | the owner, on `S1`'s proposal |
| Spend cap and provider keys for real calls | `S5`, `C5`, `C8` | the owner |
| Provider-side quota or prepaid balance (the hard cap) | before any real-budget materialization | the owner |
| Look reviews | `C1` exit, `C8` | the owner |

### P1-D6. Acceptance Style (binding)

Child acceptance is written as properties and fixtures. A mechanism named in an acceptance bullet is advisory. A child that replaces a mechanism reports it to this composite's writer in its ledger; a child that cannot meet a property raises it as parent impact.

---

## Children

### Wave 0 — Spikes (deliverable = findings, never a merge)

#### S1: Authoring Corpus and Cold-Agent Baseline — `spike`

- **Purpose:** Retire `U1`. Establish what the daily workload contains and whether agents can write the API, before the IR is built around it.
- **Acceptance:** a findings report with:
  - **Corpus:** 15–20 section briefs and target scripts covering mathematics, illustrated explainer, charts and data, 3D mathematics, and a generative cut, written against type stubs, a pure-Python IR builder and validator (binding times, float-escape rule, section model; no renderer), and a draft agent guide. The brief list is approved by the owner before scripts are written.
  - **Census:** a table of the primitives, effects and timing patterns each script uses; the three pinned workloads; the list of features nothing uses.
  - **Cold-agent baseline:** mid-tier agents with cold context, holding only guide, stubs and validator, author at least 12 held-out briefs. Reported: success rate, first-attempt build rate, attempts to valid, and failures by class (non-existent API, float escape, timing model, section boundary).
  - **Verdicts**, each by a registered rule: `play`-shaped sugar versus a did-you-mean error (take the variant with the higher first-attempt build rate if the gap is 10 points or more, otherwise the smaller API); default timing idiom (tree of sequential/parallel groups anchored to cues versus general relative constraints, same rule); final thresholds for `A2`; builder time per IR node as input to the edit-loop budget.
  - If baseline success on the better variant is below 60%, the report proposes an API revision and re-measures once before `C1`.
- **Edges:** `blocked-by: —`; `blocks: C1`.
- **Contracts:** feeds root `I1`, `I2`; fixes the workloads of `P1-D5`.
- **Design inheritance:** root `I1`, `I2`, `I3`; `P1-D3`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (dispatchable after the gate)`.

#### S2: Tier-0 Rasterizer Cost, Baselines and Frame Budget — `spike`

- **Purpose:** Retire `U2`. Measure what conflation-free 2D costs at 4K and whether the `A3` bars hold, against rasterizers that already exist.
- **Acceptance:** a findings report with:
  - **Prototype:** per-sample-mask sparse strips with GPU resolve and a minimal compositor, run on `W-math` and `W-illus` at 4K and 1080p. Reported: CPU strip time, GPU time, peak GPU memory, and end-to-end wall-clock per frame including readback and hardware encode.
  - **Baselines:** `vello_cpu` and Blend2D on the same workloads, with each one's behaviour on the abutting-edge fixture.
  - **Mask width:** cost and maximum coverage error for 64-sample, 256-sample and hybrid masks, measured against exact analytic area on axis-aligned fixtures and the 256-sample reference elsewhere.
  - **Bars:** zero conflation bleed and at least 48 dB on the abutting-edge fixture; `W-math` and `W-illus` meet their `A3` master and preview bars on the M1 Max, and on the Linux reference machine when it exists.
  - **Verdict:** keep the mechanism; or keep it with a revised bar and the evidence for the revision; or reopen it (a hybrid that pays for per-sample coverage only where edges meet, or an adopted rasterizer with supersampling), with the measurement that forces the change.
- **Edges:** `blocked-by: —` (uses `S1`'s workloads as they become available; starts on synthetic stand-ins of the stated size); `blocks: C1`.
- **Contracts:** feeds root `I3`, `I4`.
- **Design inheritance:** root `I4` Tier 0 and reference strategy; `P1-D5`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (dispatchable after the gate)`.

#### S3: Typesetting Coverage, Equation Provenance, Helper Containment and SVG Import — `spike`

- **Purpose:** Retire `U3`. Find out how much real LaTeX the Typst path handles, and prove the helper's process boundary on both operating systems.
- **Acceptance:** a findings report with:
  - **Coverage:** `mitex_parser` → Typst on at least 2,000 LaTeX math strings harvested from public Manim sources: compile rate and failure classes; on a 200-string sample, layout deviation (bounding boxes and baselines) against real LaTeX. Bar: at least 95% compile and at least 90% of the sample within tolerance. Below the bar, the report sizes the tail and recommends extending the emitter or promoting external TeX to a cached first-class path.
  - **Provenance:** on 20 representative `amsmath` equations, every glyph and every synthesized bar, radical and delimiter carries the id of its syntax node; repeated terms, reordered sums, and many-to-one and one-to-many correspondences (`x + x → 2x`, `a(b + c) → ab + ac`) resolve deterministically.
  - **Latency:** median under 5 ms per equation not seen before, in a warm helper. Cache hits are excluded.
  - **Containment**, on macOS and on Linux: a panic, a non-terminating job and a runaway allocation each end with the helper replaced and the daemon serving the next job. The report records which memory bound was actually installed on each OS and how it was verified.
  - **SVG:** `usvg` in the helper imports a real illustration set into the node tree with ids and groups preserved, and reports what it flattens or drops.
- **Edges:** `blocked-by: —`; `blocks: C1`.
- **Contracts:** feeds root `I5`.
- **Design inheritance:** root `I5` helper, provenance and containment mechanisms.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (dispatchable after the gate)`.

#### S4: GPU Substrate — Backend Route, Core-WebGPU Validity, Slang Targets, Shader Latency — `spike`

- **Purpose:** Retire `U4`. Decide `F1` by measurement and find every place Tier 0/1 would leave core WebGPU, before a renderer exists to rewrite.
- **Acceptance:** a findings report with:
  - **Prototypes** of the two heaviest pipelines: (1) the 4K per-sample 2D resolve and composite; (2) 4× multisampled forward shading with depth peeling, a per-sample tie-break key, the `(O3, W3, S3)` resolve, an entity-id buffer and the coverage reduction; plus a public-domain Slug text card in perspective.
  - **Core-WebGPU validity:** both pipelines and the card are created and drawn on a Dawn device with no optional features and default limits. The report lists every format, usage and limit constraint met and the layout that satisfies it.
  - **Backend overhead (`F1`):** on the M1 Max, frame time on Dawn-over-Metal, on Vulkan over KosmicKrisp, and on a throwaway direct-Metal harness; on the Linux reference machine, Dawn-over-Vulkan against direct Vulkan. Dawn runs with command validation and shader robustness transforms disabled. The 10% margin is registered in root `F1`.
  - **Slang targets:** direct WGSL and Metal output against the SPIR-V fallback on these shaders, with a verdict per target.
  - **Shader latency:** time from a changed `ExprIR` expression to a drawable pipeline through Slang, through direct emission, and through an interpreter shader over an expression tape. Bar: some path at 250 ms or less.
  - **Transparency cost:** the 12-layer stack at 4K and 4× multisampling against the `W-3d` bar; whether dual depth peeling is needed.
- **Edges:** `blocked-by: —`; `blocks: C1`.
- **Contracts:** feeds root `I4`, `I6`; resolves `F1` under the owner's rule.
- **Design inheritance:** root `I4` Tier 1 mechanisms, `I6`; `P1-D5`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (dispatchable after the gate)`.

#### S5: Provider and Narration Reality — `spike`

- **Purpose:** Retire `U5`. The conditioning design, conform policy and cue-sync bar all assume provider behaviour nobody has measured.
- **Acceptance:** a findings report from real calls under the owner's spend cap:
  - **Per provider:** accepted conditioning inputs and which combine (first frame, last frame, reference images, reference video); durations; output frame rate, codec, bit depth and colour tags; result URL lifetime; whether a seed reproduces output; cost per second by tier; whether the provider offers a per-key quota and a usage API.
  - **Conditioning fidelity:** how closely a returned clip's first and last frames match the frames supplied, which sets the tolerance the cut and conform policy must absorb.
  - **Cadence:** sample clips of provider-rate video conformed to 60 fps by nearest frame, by blending and by learned interpolation, for the owner to judge.
  - **Narration:** word-timestamp error of provider timestamps and of forced alignment against hand labels, on at least 5 minutes of spoken mathematics; the cue-sync tolerance that is achievable in practice.
  - **Verdicts:** the adapter contract; the draft and final tier mapping; the default conform policy; whether interpolation enters Phase 1; guidance on master frame rate for videos with generative cuts.
- **Edges:** `blocked-by: —`; `blocks: C5`.
- **Contracts:** feeds root `I5`.
- **Design inheritance:** root `I2` materialization order, `I5`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (dispatchable after the gate and the owner's spend cap)`.

---

### Wave 1 — Walking Skeleton

#### C1: Walking Skeleton — One Real Section from Python to MP4 — `plan`

- **Purpose:** Prove every seam end to end on one corpus section and establish what all other children build on: build system, CI, trunk, schema, evaluation core, section model, frame keys. Breadth is not this child's job.
- **Acceptance:**
  - **G1 — Build and CI:** the C++ core, the Rust helper and the Python packages build on macOS arm64 and Linux x86-64, in release and under address and undefined-behaviour sanitizers. CI builds the corpus and runs every section that the current trunk can render.
  - **G2 — IR and evaluation core:** schema with generated canonical hash; a round-trip test (Python → wire → C++ → `.pldn` → reload) that preserves every bit including `-0.0`, and a test that every field not marked non-semantic changes the hash. Binding-time validation including `RUNTIME_INPUT_IN_BAKED_SINK`, and one closed-package test in which a `RuntimeInput` slider moves an `ExprIR` curve. `ExprIR` value, derivative (within 1e-6 of finite differences) and interval evaluators. Timing solve fixtures: a conflicting cycle is named; the odd-sum case returns integers; two runs agree. Track fixtures: half-open boundaries, `from_current()`, `AMBIGUOUS_PREDECESSOR`, `PROPERTY_CONFLICT`. Section model: local time on the frame grid, exported duration and exit poses, a two-section program with carry.
  - **G3 — One section end to end:** a 2D mathematics corpus section (equation, layout, plotted function, narration cues, a baked spring) runs from plain `python3` through the daemon and helper to a Tier-0 render on the backend route `S4` selected, encodes to MP4, and replays from its `.pldn` with no Python to bit-identical raw frames on the same host. The path jail rejects an out-of-root reference. Basic lint, a contact sheet and a layout dump work on it. The warm edit loop is measured against `A3`.
  - **G4 — Frame keys:** canonical `FrameSnapshot` hashing; a section-level render cache; cached and `--no-cache` renders bit-identical.
  - **G5 — Look gate:** the owner reviews three short clips rendered from corpus sections.
- **Edges:** `blocked-by: S1, S2, S3, S4`; `blocks: C2, C3, C4, C5, C6, C7`.
- **Contracts:** opens the interface ledger; first implementation of what becomes `X1`, `X3`, `X4`.
- **Design inheritance:** root `I1`–`I6`; `P1-D1`–`P1-D6`; the verdicts of `S1`–`S4`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by S1, S2, S3, S4)`.

---

### Wave 2 — Parallel Breadth on Trunk

#### C2: 2D Illustration — Content Kernel, Compositor, SVG, Image Layers, Rigs — `plan`

- **Purpose:** Kurzgesagt-class programmatic 2D over the Tier-0 path.
- **Acceptance:**
  - **Curves:** arc-length trim, dashing, offsetting, booleans (union, subtract, intersect, exclusive-or) and fillets match analytic fixtures; rendered flattening error stays within 0.1 px; morphs between shapes of different topology run without self-intersection pops on the fixture set.
  - **SVG:** the illustration set imports with ids, groups, gradients, clips and masks intact and animatable; unsupported features produce diagnostics; at least 95% of the resvg tests in the categories the plan declares in scope pass at the stated tolerance.
  - **Compositor:** multi-stop gradients, clipped shading and rim bands, grain and halftone, blend modes, alpha and luma mattes, blur, glow, drop and inner shadow, displacement. Abutting edges meet the `A4` conflation bar. Unchanged layers are reused bit-identically.
  - **Image layers:** raster images place, transform, mask and mesh-warp, colour-managed from their tags. *(Scope follows `F2`.)*
  - **Themes:** design tokens and tactile styles restyle a section without touching its structure.
  - **Rigs:** bones, analytic two-bone IK, baked iterative IK and follow-through springs, bendy limb strokes, cage warp on vectors and images; a moving rig passes same-host shard parity.
  - Every compositor shader runs in the core-WebGPU lane; the illustrated corpus sections render and `W-illus` meets its `A3` bars.
- **Edges:** `blocked-by: C1`; `blocks: C8`.
- **Contracts:** root `I2`, `I3`, `I4`, `I6`.
- **Design inheritance:** root `I4` Tier 0 and content-kernel mechanisms; `S2`, `S3` verdicts.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C3: Authoring Surface, Mathematics and Charts — `plan`

- **Purpose:** The complete agent-facing API for mathematics, layout, charts and programs, with the guide and the eval that keep it writable.
- **Acceptance:**
  - **Surface:** the API in the shape `S1` selected, with type stubs and an agent guide; a diagnostic naming the fix for every failure class `S1` recorded and for accidental Manim CE idioms.
  - **Programs:** a program file assembles sections with carry, transitions and audio tails; a boundary pop is linted.
  - **Mathematics:** `MathTex` with structural morphing (repeated terms, reordering, many-to-one and one-to-many), term highlight, braces, and the `engine="tex"` opt-in, whose cold-cache width read raises `UNMATERIALIZED_EXTERNAL_TEX` and whose measured width feeds layout; `Axes`; `NumberPlane` stable at 1,000× zoom; `ParametricCurve` with traced and build-time-sampled functions, and plots that break at discontinuities; `ParametricSurface` with derivative normals; `RiemannRectangles`, `VectorField`, `MatrixTransform`, `Graph`.
  - **Layout:** flex and grid containers; key-pose avoidance valid over the swept interval; continuous anchoring; layered flowchart and graph layout with routed edges.
  - **Charts:** animated bar, line, scatter and pie charts, flowcharts and node graphs with automatic ticks and collision-free labels.
  - **Eval in CI:** every API change runs the 24 briefs against trunk and fails when a previously passing brief fails twice.
  - The mathematics corpus sections build and render through whatever trunk provides; rendered cases that need `C2` or `C4` are corpus sections in CI and close in `C8`.
- **Edges:** `blocked-by: C1`; `blocks: C8`.
- **Contracts:** root `I1`, `I2`, `I3`, `I5`.
- **Design inheritance:** root `I1`; `S1`, `S3` verdicts.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C4: Tier-1 3D, 2D-in-3D and Colour — `plan`

- **Purpose:** Production Tier-1 rendering with exact 2D-in-3D integration and the colour pipeline, aligned with Tier 2 in materials and units.
- **Acceptance:**
  - **Shading:** forward OpenPBR with physical lights, image-based lighting and a physical camera; the analytic 3D fixtures of `A4` pass.
  - **Transparency:** the guarantee of root `I4` holds on its fixtures: twelve layers, coplanar layers from distinct draws, preview overflow reported, master completes or errors.
  - **2D-in-3D:** every embedding in both radiometric domains; `DISPLAY_BEHIND_TRANSMISSIVE` raised where specified.
  - **Resolve:** the four resolve fixtures of `A4`; motion blur whose cost scales with screen velocity; static-view reuse bit-identical to `--no-cache`.
  - **Colour:** the byte-identity, ΔE and OpenColorIO-CPU comparisons of `A4`; sRGB, Rec.709 and Display P3 output. *(PQ HDR10 output and the large-bokeh pass follow the census, `P1-D3`.)*
  - **Assets:** glTF import with axis conversion; the Khronos sample subset within tolerance; the importer fuzzed.
  - **Diagnostics:** entity ids, backdrop radiance and per-entity coverage with the semantics of root `I4`, passing the `A4` coverage fixtures.
  - Every Tier-1 pipeline runs in the core-WebGPU lane; any further backend `S4`'s verdict requires is built here; `W-3d` meets its `A3` bars.
- **Edges:** `blocked-by: C1`; `blocks: C8`.
- **Contracts:** root `I3`, `I4`, `I6`.
- **Design inheritance:** root `I4`, `I6`; `S4` verdict.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C5: Materializer, Generative Media, Narration, Encode and Assembly — `plan`

- **Purpose:** Everything between a declared generation or speech node and a finished master: the broker, spend control, asset durability, provider adapters, conform, encode, and program assembly.
- **Acceptance:**
  - **Broker and spend:** the `A6` brokered-profile, spend and fresh-clone tests pass, against a deterministic mock provider in CI.
  - **Assets:** provider results are fetched and stored in the blob store before acknowledgement; push to and hydrate from the blob remote; the `A5` second-machine render.
  - **Adapters:** video, image and speech adapters to the contract `S5` set, with draft and final tiers and an attempt cap; placeholder plates before anything is materialized; forced alignment as a fallback for word timestamps.
  - **Conditioning:** the conditioning modes `S5` found available; the `A6` staleness cases.
  - **Conform:** cadence, colour match and transition policies absorb duration and cadence residuals; interpolation if `S5` ruled it in.
  - **Encode and assembly:** hardware and software encoders; closed-GOP chunks that satisfy the `A5` concatenation check; a program assembler that renders transition overlaps, checks audio tails for collisions, runs the narration mux once, and writes captions; stateless `--frame-range` workers.
- **Edges:** `blocked-by: C1, S5`; `blocks: C8`.
- **Contracts:** root `I2`, `I3`, `I5`.
- **Design inheritance:** root `I5`; `S5` verdicts.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1, S5)`.

#### C6: Lint, Diagnostics Consumers and Review Artifacts — `plan`

- **Purpose:** The agent's self-correction loop: findings an agent can act on, and artifacts that show layout and motion without a human watching.
- **Acceptance:**
  - **CPU layer:** swept-interval collisions aware of semantic roles and relations, safe frames per aspect, legibility, reading time, boundary pops, never-visible elements, timing slack and infeasibility, and the diagnostic codes of the root spec, each with entity id and `file:line`.
  - **Rendered layer:** contrast, focal occlusion and flicker on the deterministic schedule of root `I5`, each finding with measured value against threshold and affected time range, plus an evidence crop on request.
  - **Accuracy:** every defect in the seeded defect suite is caught; zero error-level findings on the clean corpus sections, including illustrated sections with intentional decorative overlap.
  - **Artifacts:** contact sheet; per-timestamp layout dump (bounds, visibility, order, style); filmstrips or onion skins for a time range; a timeline table of clips against narration words.
  - **Loop:** lint results are reused per section and per frame key; the `A3` edit-loop bar holds on corpus sections.
- **Edges:** `blocked-by: C1`; `blocks: C8`.
- **Contracts:** root `I3`, `I4`, `I5`.
- **Design inheritance:** root `I5` lint and review mechanisms.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C7: Reference Suite, Conformance Lane, Parity Gates and Hardening — `plan`

- **Purpose:** The evidence machinery for `A4`–`A6`, independent of the children it checks.
- **Acceptance:**
  - **Reference suite:** the six parts of root `I4`'s reference strategy run in CI with registered tolerances, and accept fixtures from `C2`–`C5` as they land.
  - **Conformance lane:** every Tier 0/1 pipeline on trunk is created and drawn on a core WebGPU device with no optional features; a pipeline that cannot be is a CI failure.
  - **Cross-checks:** backend-against-backend comparison where more than one exists, and the shaders on a CPU Vulkan driver as an extra executor.
  - **Parity gates:** the three same-host checks of `A5`.
  - **Hardening:** sanitizer builds; fuzz corpora for the third-party-format parsers; crash-only daemon restart with caches intact; the helper containment cases; the capability manifest check on the Linux reference machine; the harness for the brokered-profile tests.
- **Edges:** `blocked-by: C1`; `blocks: C8`.
- **Contracts:** root `I3`, `I4`, `I5`, `I6`.
- **Design inheritance:** root `I4` reference strategy, `I5` hardening, `I6`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

---

### Wave 3 — Real Videos

#### C8: Three Videos and the Acceptance Measurements — `plan`

- **Purpose:** Integration is work, not a status flip. This child authors, materializes and renders the `A1` videos through the finished engine, fixes the seams that only real videos expose, and takes the `A2` and `A3` measurements.
- **Acceptance:**
  - The three `A1` videos exist as programs in the repository with their lockfiles, masters and captions, and each has the owner's sign-off.
  - The `A2` run of 72 is recorded with its per-brief results, together with the 12 blind pairs (the same mathematics briefs authored in Manim CE by the same agent tier) and the owner's choices.
  - The `A3` measurements are recorded on both reference machines.
  - Every defect found is fixed on trunk through the child that owns the code, or logged with the owner's agreement to ship with it.
- **Edges:** `blocked-by: C2, C3, C4, C5, C6, C7`; `blocks: —`. Video (a) may begin as soon as `C3`, `C5` and `C6` have merged the milestones it needs.
- **Contracts:** exercises `X1`–`X6` before they freeze.
- **Design inheritance:** `A1`–`A3`; `P1-D3`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C2–C7)`.

---

## Ordering & Dependency Map

```
Wave 0 (parallel):  [S1 authoring]  [S2 2D cost]  [S3 typesetting]  [S4 GPU substrate]      [S5 providers]
                          \              |               |               /                        |
                           ▼             ▼               ▼              ▼                         |
Wave 1:             [C1: walking skeleton — one real section, Python to MP4]                      |
                      /        /         |          \          \          \                       |
                     ▼        ▼          ▼           ▼          ▼          ▼                      ▼
Wave 2 (on trunk): [C2 2D]  [C3 API]  [C4 3D+colour]  [C6 lint]  [C7 reference]  [C5 materializer+media]
                      \        \         |           /          /          /
                       ▼        ▼        ▼          ▼          ▼          ▼
Wave 3:             [C8: three real videos + A2/A3 measurements]
                                         |
Recomposition:      [A1–A6, Scale Review, freeze X1–X6]
```

## Verification

- **This composite:** self-review; one design critique and one technical review were run on the previous revision and their findings are folded in here; one bounded buildability review of this revision before the owner's gate.
- **Spikes:** committed findings against the bars registered in each section; no merge into production paths.
- **Plans (`C1`–`C8`):** standalone execution documents under `docs/doperpowers/plans/`, each with an independent buildability review.
- **Branches:** whole-branch `doperpowers:review-code` at `high` for `C1`, `C4`, `C5` and `medium` for `C2`, `C3`, `C6`, `C7`. `C8` is verified by the owner's sign-offs and the recorded measurements.
- **Recomposition:** Scale Review, `A1`–`A6` on both reference machines, lineage check of every child's parent pin, then the freeze.

## Risks & Mitigations

| Risk | Mitigation |
|---|---|
| Cold agents fail on the API | `S1` measures before the IR hardens; one API revision is budgeted; the eval runs on every API change. |
| Per-sample 2D misses the throughput bars | `S2` measures against baselines and names the fallback mechanism. |
| Tier 0/1 needs something outside core WebGPU | `S4` creates the real pipelines on a core device; `C7` keeps the lane in CI. |
| The chosen backend route is slower on Linux than on the Mac | `S4` measures both when the Linux machine exists; if only the Mac was measured at `C1` start, `C1` repeats the comparison on Linux before Wave 2. |
| Typst covers too little LaTeX | `S3` measures on 2,000 real equations and sizes the fallback. |
| Providers differ from their documentation | `S5` makes real calls; adapters are written to its findings. |
| Shared schema drifts across parallel children | Trunk merges, one schema owner (`P1-D4`). |
| Integration defects surface only at the end | Corpus sections run in CI from `C1`; `C8` is a child with its own time. |

## Deferred / Out of Scope

**Deferred to later phases or the backlog:**
- Everything the root spec assigns to `P2`–`P5`.
- The ray-query spike, which runs at `P2` dispatch.
- Features no corpus section uses (`P1-D3`).
- Per-frame salvage inside long sections, unless the corpus shows long sections dominate.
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
| `C1` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c1-walking-skeleton.md` | `not-dispatched (blocked-by S1–S4)` | — |
| `C2` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c2-2d-illustration.md` | `not-dispatched (blocked-by C1)` | — |
| `C3` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md` | `not-dispatched (blocked-by C1)` | — |
| `C4` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c4-tier1-3d-colour.md` | `not-dispatched (blocked-by C1)` | — |
| `C5` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c5-materializer-media.md` | `not-dispatched (blocked-by C1, S5)` | — |
| `C6` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c6-lint-review.md` | `not-dispatched (blocked-by C1)` | — |
| `C7` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c7-reference-hardening.md` | `not-dispatched (blocked-by C1)` | — |
| `C8` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c8-three-videos.md` | `not-dispatched (blocked-by C2–C7)` | — |

## Outcomes & Retrospective

Pending — written when Phase 1 closes after the Scale Review, `A1`–`A6`, and the freeze of `X1`–`X6`.
