# Phase 1 — Studio Visual Core (2026-12-05)

> **Parent:** `docs/doperpowers/specs/2026-12-05-palladion-design.md`, child `P1`, `parent-pin: fabd1e0a8f51c01d9d97bb4500d2716d38e75e03 (sha256:7b8d2af17abd48cf377035dc7b61515f7092f3387f9dd1c468be98d7a43d1a9f)`. **Level name:** Phase 1. Children dispatch per their grain hint, each carrying its section as its spec; every child artifact (plan, spike findings, ledger, PR, or ticket) opens by citing this document (path + child id + parent pin).

## Purpose

Build Palladion's first complete, production-usable AI-studio engine. When Phase 1 closes, an automated AI-studio pipeline can author a single declarative Python script combining narrated `GenSpeech` cues, Manim-vocabulary math visualizations, Kurzgesagt-styled 2D illustrations (vectors, imported SVGs, animated data charts, and 2D puppet rigs), Tier-1 Forward PBR 3D scenes with orthogonal 2D-in-3D math/labels, and Procedural→Generative conditioned Seedance/image-gen cuts—iterate in fast warm lint-and-contact-sheet loops, materialize external media under transactional budget and lockfile isolation, and output fast hardware-encoded or archival-master 4K60 narrated MP4s on both macOS Apple Silicon (Metal 4) and Linux GPU servers (Vulkan 1.3/1.4).

At Phase 1 Recomposition, the validated cross-phase contracts (`X1`–`X6` in the Root Spec) freeze for `P2`–`P5` based on real production-scene experience rather than a single early fixture.

## Parent-Level Acceptance

All five hold on the Apple M1 Max (Metal 4) and on the Linux reference machine (Vulkan, `P1-D3`).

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
   - **The performance record** exists for the reference machines on the pinned workloads of `P1-D3`: edit-loop time (plain `python3` → IR → solve, layout and lint → 12-cell contact sheet, warm, including an edit that changes an `ExprIR` expression); render throughput at 4K60 master and 1080p preview settings; encode throughput per encoder; end-to-end throughput; and the speedup over Manim CE rendering the content of `W-math` at the same resolution. Every lint diagnostic carries a stable semantic node id and Python `file:line`.
   - **Tracking:** the pinned workloads run on every merge, and a slowdown beyond measurement noise is reported to the child whose merge caused it.
   - **Convergence:** optimization stops when two consecutive profile-driven rounds each gain less than 5% on every pinned workload. The record then states what limits each workload.
3. **A3 — Visual correctness.** The correctness suite of root `I4` passes on both native backends and in the core-WebGPU conformance lane (root `I6`):
   - abutting flat shapes show zero conflation bleed and at least 48 dB PSNR against the 256-sample reference, within `S1`'s calibrated single-pixel floor;
   - an opaque display-referred sRGB colour is byte-identical on sRGB-encoded output, and within ΔE2000 of 1 under the declared output transform on Rec.709 video, Display P3 and PQ HDR10, on `Screen` and `PlanarInWorld`;
   - GPU colour matches OpenColorIO's CPU processor for AgX and ACES 2.1 within one code value at 8 bits;
   - a 12-layer translucent stack equals sorted back-to-front compositing, including coplanar layers from distinct draws; a preview that caps layers reports `PEEL_CAP_EXCEEDED`;
   - the resolve fixtures pass: `TM(mean L)` with no overlay; the swapped-backdrop pair gives `0.50` and `1.00` both when read as two shutter steps and when read as the two halves of one pixel; a 2D shape whose edge runs along a bright 3D outline shows no fringe against the reference; a label riding a moving emissive object leaves no leak along the trail; a display-referred in-world card at 2-of-4 samples on a silhouette;
   - a large circle of confusion renders as smooth bokeh with no ghosting;
   - analytic 3D fixtures (white furnace, Lambert sphere, grey card at known EV) pass; Khronos glTF sample models and the in-scope resvg tests pass at tolerances registered in `C6`'s plan before its first run; equation layout stays within the tolerance registered in `S2`'s section; plots of `tan x`, `1/x` and `floor x` do not connect across discontinuities;
   - per-entity coverage returns 0 for a fully hidden focal object, `t` behind an occluder of transmittance `t`, and correct fractions for two overlapping focal spheres; `DISPLAY_BEHIND_TRANSMISSIVE` is detected;
   - the two native backends agree with each other on every fixture within the tolerance registered in `C6`'s plan.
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

### P1-D2. Sequencing Rule — Spikes → Vertical Slice → Parallel Breadth → Contract Freeze

- **`[binding — prevents building Wave-2 breadth atop unverified empirical unknowns]`**
  1. **Wave 0 (`S1`–`S5`):** All five spikes run in parallel first. `S1`, `S2`, `S3` and `S5` gate `C1`; `S4` gates `C5`. Findings land in `docs/doperpowers/ledgers/2026-12-05-p1-<id>-findings.md`. A pass/fail bar exists only where a spike's section registers one; the other results are measurements with a verdict.
  2. **Wave 1 (`C1`):** Vertical Slice establishes working end-to-end seams, ships the core 256-sample stratified `(0,8,2)`-net Sobol / 16×16 CMJ CPU Reference Oracle, schema-generated hasher, and ASan/UBSan CI baseline, exercising mock speech, build-time opaque curve sampling, baked 1D spring, per-entity diagnostic queries, and both Metal 4 + Vulkan rendering before Wave 2 fans out.
  3. **Wave 2 (`C2`–`C6`):** Five strictly parallel subsystem children evolve shared interfaces flexibly through `docs/doperpowers/plans/phase1-interface-ledger.md` (no premature permanent freeze).
  4. **Recomposition:** Agents author the three `A1` videos on the integrated engine and the owner reviews them; the `A2` performance record is completed and optimization run to convergence; then verify `A1`–`A5`, run Scale Review, and formally freeze `X1`–`X6` for `P2`–`P5`.

### P1-D3. Reference Machines & Spike Workloads

- **`[binding — spikes, children and acceptance measure on the same machines and inputs]`**
  - **Machines:** the Apple M1 Max development machine (macOS 27, Metal 4); an Apple M2 Pro with 16 GB reached over SSH (macOS 27), which is the low-memory Mac and a second host for replay checks; and, for Linux, an NVIDIA L4 instance rented by the hour from a cloud (Vulkan, hardware HEVC encode), pinned by image and driver version. (Owner's rulings, 2026-12-06: the L4 is rented by the hour with no spend cap; the M2 Pro is available.) A measurement taken on the Macs alone is **provisional** until repeated on the L4.
  - **Workloads:** `W-math` (a typical 2D mathematics scene), `W-illus` (a heavy illustrated scene, on the order of 10⁴ paths and 50 filtered layers), `W-3d` (a Tier-1 scene with translucent parametric surfaces and in-world labels). In Wave 0 they are replayable display lists with fixed frame ranges and render presets, built by `S1` (2D) and `S3` (3D), so prototypes and existing rasterizers run the same input.

---

## Children

### Wave 0 — Spikes (Deliverable = Findings, Never a Merge)

Each spike answers a question whose answer nobody has yet (root `U1`–`U5`). Checks whose answer is already known are unit tests in `C1`.

#### S1: Tier-0 Rasterizer — Cost, Baselines, Fastest Correct Mechanism — `spike (findings, never a merge)`

- **Purpose:** Retire Unknown `U1`: measure what conflation-free 2D costs at 4K against rasterizers that already exist, and choose the fastest mechanism that is correct.
- **Acceptance:** Committed findings report (`docs/doperpowers/ledgers/2026-12-05-p1-s1-findings.md`) with:
  - **Workloads:** replayable display lists for `W-math` and `W-illus` (paths, fills, strokes, layers, filters, per-frame transforms, a fixed frame range), built from public SVG illustration and Typst-typeset equations at the sizes `P1-D3` states.
  - **Prototype:** per-sample-mask Sparse Strips with GPU resolve and a minimal compositor, at 4K and 1080p. Reported: CPU strip time, GPU time, peak GPU memory, and render, encode and end-to-end throughput separately. The resolve shader and one captured strip buffer are published early for `S3`.
  - **Baselines:** `vello_cpu` and Blend2D on the same display lists, with each one's behaviour on the abutting-edge fixture.
  - **Mask width:** cost and maximum coverage error for 64-sample, 256-sample and hybrid masks, against exact analytic area on axis-aligned fixtures and the 256-sample reference elsewhere; this calibrates the single-pixel error floor `C2` and `A3` use.
  - **Correctness property every candidate must meet:** zero conflation bleed and `PSNR >= 48 dB` on the abutting-edge fixture.
  - **Verdict:** the fastest mechanism that meets the property (the prototype as designed, a hybrid that pays for per-sample coverage only where edges meet, or an adopted rasterizer with supersampling), with its margin over the others and what limits it. A verdict from the Macs alone is provisional (`P1-D3`).
- **Edges:** `blocked-by: —`; `blocks: C1`.
- **Contracts:** Feeds `I3, I4, I6`.
- **Design inheritance:** Root `I4` (Tier 0, oracle); `P1-D3`; `A2`, `A3`.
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
  - **Workload:** a replayable `W-3d` display list (translucent parametric surfaces, in-world labels, motion blur) at the size `P1-D3` states.
  - **Prototype, written once in Slang:** 4× multisampled forward shading with depth peeling and a per-sample `(depth, draw_id)` tie-break key in a multisample-capable format; the correlated resolve of root `I4`, with unresolved samples kept on pixels whose samples differ and the per-sample `Screen` composite (its GPU time and memory reported, and both two-sample counterexamples checked across shutter steps and inside one pixel); an `EntityID` buffer and the coverage reduction; a Slug text card in perspective; and `S1`'s 2D resolve over its captured buffer. It runs on a hand-written Metal 4 harness on the M1 Max and a hand-written Vulkan harness on the Linux reference machine (and on the Mac through the KosmicKrisp Vulkan driver as a pre-flight).
  - **RHI interface proposal:** the interface both harnesses fit (command recording, resource binding within four groups, pipeline creation, multisampled targets, readback for encode), listing each place the two APIs differ and how the interface absorbs it, including Metal 4's command allocators and argument tables against Vulkan's descriptor sets and dynamic rendering.
  - **Validity run:** the same pipelines created and drawn from validated WGSL on a core WebGPU device with no optional features and default limits, at 1080p; the report lists every format, usage and limit constraint met and the layout that satisfies it.
  - **Slang targets:** direct Metal and WGSL output against the `SPIR-V → SPIRV-Cross / Naga` fallback on these shaders, with a verdict per target.
  - **Transparency:** plain depth peeling, Dual Depth Peeling, and any other exact technique that stays inside core WebGPU, on `W-3d` and on the 12-layer fixture (coplanar layers from distinct draws included); the verdict is the fastest exact one.
  - **Cross-backend:** frames from the two native harnesses compared, every difference explained.
- **Edges:** `blocked-by: —` (takes `S1`'s shader and buffer when published); `blocks: C1`.
- **Contracts:** Feeds `I4, I6`.
- **Design inheritance:** Root `I3` (static-3D reuse), `I4`, `I6`; `P1-D3`.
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
- **Edges:** `blocked-by: —`; `blocks: C5`.
- **Contracts:** Feeds `I2, I5`.
- **Design inheritance:** Root `I2` (materialization order), `I5`; `A1`, `A5`.
- **Required:** required for parent acceptance (knowledge gate for `C5`).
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

### Wave 1 — End-to-End Vertical Slice

#### C1: End-to-End Vertical Slice — Core IR, Crash-Only `palladiond`, Helper, Thin RHI & Core Stratified Oracle — `plan`

- **Purpose:** Establish the build system (including ASan/UBSan CI and schema-generated BLAKE3 hasher), ship the **core 256-sample stratified `(0,8,2)`-net Sobol / 16×16 CMJ CPU Reference Oracle + baseline fixtures** (so Wave-2 render children `C2` and `C4` verify independently in parallel), and prove every core seam live end-to-end on both macOS Metal 4 and Linux Vulkan 1.3/1.4 before Wave-2 breadth fans out (keeping internal wire/module details flexible via the Interface Ledger until Phase 1 close).
- **Acceptance:**
  - `G1 (Build, IR, Schema-Generated Hasher, Transitive Binding Times & STN)`: C++23 core + Rust `palladion-typeset-helper` + Python `palladion` build cleanly on macOS arm64 and Linux x86-64 under Release and **ASan + UBSan**. IR (FlatBuffers serialized with `ForceDefaults(true)` + explicit IEEE-754 bit literals for `ExprIR`, verified by a full Python → C++ → `.pldn` → reload `-0.0` `atan2` round-trip test) + **`.bfbs` build-time generated canonical BLAKE3 hasher** (verifying via schema-audit test that every non-`(hash_ignore)` field affects the hash, `-0.0` hashes distinct from `+0.0`, and explicit `+0.0` defaults match absent defaults) + `ExprIR` (CPU SIMD + IR forward-mode AD + interval bounds + Slang emitter) + visual events on the frame grid with an exact integer-feasible convex STN in frame units (`GRID_INFEASIBLE` on a half-frame hard offset) + half-open `[start, end)` Property Track Stack (`PROPERTY_CONFLICT`, `AMBIGUOUS_PREDECESSOR`, baked `from_current()`) + `EvaluatedScene` / shutter-interval `FrameSnapshot` + `RenderDelegate` (per-entity visibility counters, `EntityID`, pre-overlay `BackdropRadiance`, scissored per-entity backdrop queries) pass unit tests and initial libFuzzer targets (IPC framing, FlatBuffers `Verify*`, `ExprIR`, `.pldn`)—including **mixed `Time * RuntimeInput` → forbidden-bake rejection (`RUNTIME_INPUT_IN_BAKED_SINK`)** AND a closed `.pldn` test proving a `RuntimeInput` slider live-updates an `ExprIR` curve without Python. The known-answer checks an earlier spike list carried are unit tests here: the trace matrix (arithmetic, `__array_ufunc__`, the `__array_function__` allowlist, transitive binding-time propagation), forward-mode AD within `1e-6` of high-precision finite differences, the five float-escape cases against the allowed `Constant` read, exact negative-cycle blame and a 1,000-cue solve, and bit-identical output of a baked 240 Hz track across shuffled random-access order, cold caches and non-aligned shards on one host.
  - `G2 (Live Vertical Slice + Core Oracle + WGSL CI Gate)`: End-to-end fixture combining: (a) stub `palladion-materializer` + mock speech cue manifest, (b) one `MathTex` equation + `taffy` Flexbox/Grid layout via `palladion-typeset-helper` + one `Constant` intrinsic width query (`float(eq.intrinsic_width)`), (c) one `ExprIR` animated curve + one build-time sampled SciPy curve, (d) one baked 240 Hz `StatefulDomain` 1D spring, (e) one Tier-1 PBR 3D cube + `PlanarInWorld` Slug card + opaque `Screen` `DisplayReferred` label over a checkerboard backdrop + a 50%-occluded focal sphere executes through plain `python3` → queued crash-only `palladiond` (path-jailed) → Sparse Strips minimal 2D + minimal Forward PBR + Dual-Domain OCIO (bundled AgX + built-in ACES 2.1) → per-entity diagnostic queries (`visible_cov`/`projected_cov`, `EntityID`, `BackdropRadiance`) → basic Layer-2/3 `scene.lint()` → `libavcodec` MP4 on **both** Metal 4 and Vulkan 1.3/1.4, passing `slangc -target wgsl` + `tint`/`naga` (or `Naga` from SPIR-V per `S3`) and matching `C1`'s **core 256-sample stratified CPU Reference Oracle** within `S1`'s bounds.
  - `G3 (Closed ScenePackage Replay & Warm Turnaround Checkpoint)`: Exporting `G2`'s fixture to `.pldn` and rendering via `palladion render --worker` in a zero-Python environment produces bit-identical raw frames on the same host; warm plain-Python edit→lint→preview turnaround is measured and recorded as the first entry of `A2`'s performance record.
- **Edges:** `blocked-by: S1, S2, S3, S5`; `blocks: C2, C3, C4, C5, C6`.
- **Contracts:** Establishes initial working interfaces tracked in `docs/doperpowers/plans/phase1-interface-ledger.md` (frozen as `X1`–`X6` at Phase 1 Recomposition).
- **Design inheritance:** Root `I1`–`I6`; `P1-D1`, `P1-D2`; `P1-D3`; incorporates the verdicts of `S1`, `S2`, `S3`, `S5` (the rasterizer mechanism, the typesetting path and memory bound, the RHI interface and transparency technique, the expression-shader path).
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by S1, S2, S3, S5)`.

---

### Wave 2 — Parallel Phase-1 Studio Breadth

#### C2: 2D Curve Kernel, SVG Import, Kurzgesagt Tactile Compositor & 2D Puppet Rigging — `plan`

- **Purpose:** Deliver Kurzgesagt-class programmatic 2D illustration and animation over `C1`'s Sparse-Strips pipeline and core stratified 256-sample CPU Reference Oracle: full CPU curve kernel (with adaptive flattening + Clipper2 booleans/offsetting), SVG import, Slang 2D Layer & Effects Compositor Graph, `TactileStyle`/`DesignToken` themes, and native 2D puppet rigging.
- **Acceptance:**
  - CPU curve kernel passes exact tests—including direct evaluation and rendering of `TrimPath` (`Create`/`Write`) and `MorphPath` IR fixtures against `phase1-interface-ledger.md`—for arc-length trim, dashing, parallel inset/offset (`ClipperOffset`), planar booleans via **adaptive flattening + Clipper2** (`Union`, `Subtract`, `Intersect`, `XOR`, `Fillet`; view-space `<= 0.1 px` sagitta tolerance for rendering, tight bbox-relative tolerance for intrinsic/morph queries), and minimum-transport topology-aware morphing.
  - SVG importer parses multi-layer Kurzgesagt-style SVGs into animatable 2D node trees preserving element IDs, sRGB gradients, and spec-accurate isolated sRGB group blending, guarded by an ASan/UBSan libFuzzer target on untrusted SVG inputs.
  - Slang 2D Layer Compositor renders multi-stop gradients, clipped internal shading & rim-highlight bands, procedural grain/halftone, blend modes, alpha/luma track mattes, separable/Kawase blur, glow, drop/inner shadow, displacement, cross-frame static-interval caching of unchanged 2D strips/layers (verified bit-identical against `--no-cache`), WGSL compile-gate validation of all 2D compositor shaders, and per-sample coverage bitmask Sparse Strips verified against `C1`'s stratified 256-sample CPU Reference Oracle (`PSNR >= 48 dB` and `S1`'s calibrated single-pixel linear error floor on abutting SVG edges).
  - `palladion.rig2d` delivers hierarchical bones, stateless 2-bone analytic IK, baked 240 Hz `StatefulDomain` FABRIK IK & follow-through springs (cubic/Hermite interpolated), tapered/bendy Bezier limb strokes, and cage/mesh warp—passing same-host raw frame-300 shard parity.
- **Edges:** `blocked-by: C1`; `blocks: —` (feeds Phase-1 Recomposition).
- **Contracts:** Coordinates additive schema updates via `phase1-interface-ledger.md`; honors `I2, I3, I4, I6`.
- **Design inheritance:** Root `I2, I3, I4, I6`; `P1-D1`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C3: Approach D Authoring Ergonomics, Manim Math Dialect & Data Charts/Diagrams — `plan`

- **Purpose:** Deliver the complete AI-agent Python authoring surface for 3Blue1Brown-class math and animated educational charts/diagrams over `C1`'s IR, `ExprIR`, `palladion-typeset-helper`, and STN cue solver.
- **Acceptance:**
  - `Sequential` / `beat()` chains STN-constrained clips, marks canonical layout key poses, and emits did-you-mean diagnostics for accidental Manim CE calls (`self.play`, `.points`, `get_value()`).
  - `palladion.math` delivers `MathTex` (automatic `mitex_parser` AST tree-diff `MorphEquation` with parent-span fraction-bar/radical attribution, deterministic repeated-term tie-breaking, reordering, and keyed many-to-one/one-to-many correspondence such as `x + x → 2x` and `a(b + c) → ab + ac`, term highlight, `Brace`, optional explicit tags, explicit `engine="tex"` opt-in plugin), `Axes`, `NumberPlane` (FP64 view-space tiling verified at 1,000× zoom), `ParametricCurve` (adaptive `ExprIR` sampling, with interval bounds so plots of `tan x`, `1/x` and `floor x` do not connect across discontinuities, + build-time Python sampling fallback for opaque SciPy functions), `ParametricSurface`, `RiemannRectangles`, `VectorField`, `MatrixTransform`, and `Graph`.
  - **Parallel branch-test scope (`C3` vs. `C2`/`C4`):** Because `C3` runs in parallel with `C2` (`cpp/curve/`) and `C4` (production Tier-1 PBR 3D), `C3`'s branch tests verify Python authoring ergonomics, canonical IR emission against `phase1-interface-ledger.md` (including `TrimPath`, `MorphPath`, and `ParametricSurface` nodes), `mitex_parser` AST tree-diff correspondence matching (exact subtree match/move/insert/delete/morph-pair output), FP64 tiling math, layout/routing, and rendered static + affine-transform previews over `C1`'s minimal renderer. Rendered `C3`+`C2` contour-morph/curve-trim interpolation (`MorphEquation` shape pairs, `Create`/`Write`) and `C3`+`C4` full PBR `ParametricSurface` rendering close at Phase-1 Recomposition (`A1`), while `C2` and `C4` independently verify `TrimPath`/`MorphPath`/`ParametricSurface` IR fixtures on their own branches.
  - Cold-cache `float(MathTex(..., engine="tex").intrinsic_width)` raises `UNMATERIALIZED_EXTERNAL_TEX` (returning concrete width once cached), while an `engine="tex"` equation inside a `taffy` Flexbox row measures cleanly during Step 4 (Early Intrinsic Measurement) before Step 5 layout.
  - Key-pose discrete `avoid` (swept-interval validity) + continuous per-frame `anchor_to`, plus Sugiyama layered Flowchart/Graph layout & orthogonal/spline edge routing alongside `taffy` Flexbox/Grid.
  - `palladion.charts` renders animated `BarChart`, `LineChart`, `ScatterPlot`, `PieChart`, `FlowChart`, and `NodeGraph` with automatic ticks, collision-free labels, and smooth transitions.
- **Edges:** `blocked-by: C1`; `blocks: —` (feeds Phase-1 Recomposition).
- **Contracts:** Coordinates via `phase1-interface-ledger.md`; honors `I1, I2, I3, I5`.
- **Design inheritance:** Root `I1, I2, I3, I5`; `P1-D1`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C4: Production Tier-1 Forward PBR 3D, Exact Depth Peeling, glTF & Orthogonal 2D-in-3D — `plan`

- **Purpose:** Deliver production Blender-EEVEE-class Phase-1 3D rendering and mathematically exact 2D-in-3D integration across macOS Metal 4 and Linux Vulkan 1.3/1.4, aligned in OpenPBR materials and physical units for Phase-2 path tracing and WGSL-clean for Phase-5 Web.
- **Acceptance:**
  - Forward OpenPBR Surface v1.1.2 shading with physical lights (Lumen/Candela/Nit + prefiltered HDRI IBL), physical camera exposure (EV100, focal length, aperture/DoF), **4× core MSAA** (`texture_depth_multisampled_2d` + `SV_SampleIndex`), Reversed-Z depth, shadow maps, and Multi-Pass Depth Peeling with deterministic **`(depth, draw_id)` equal-depth tie-breaking** (`prev_id` texture in a multisample-capable format, so coplanar translucent surfaces from distinct draws never drop; preview cap detects overflow via occlusion query and warns `PEEL_CAP_EXCEEDED`; master exact alpha-OIT loops via occlusion query to 0 remaining fragments with a hard safety ceiling error, verified on a 12-layer overlapping translucent surface stack separately from Tier-1 thin-glass Fresnel/alpha approximation; or the faster exact technique `S3` selects).
  - Selective static-interval caching (static shadow maps/IBL once per beat, bit-identical vs. `--no-cache`; static 3D HDR+Depth+AOV buffers reused with `0` 3D passes, together with the unresolved samples of pixels whose samples differ, bit-identical vs. `--no-cache`), IR-driven adaptive shutter `N(frame)` for 1D motion blur ($O(v)$) and small-CoC DoF (`r_CoC <= 2 px`) plus a two-layer scene-referred HDR gather bokeh DoF post-pass (pre-tone-mapping, pre-`Screen` overlays) for large bokeh radii (no ghosting), WGSL compile-gate validation of all Tier-1 shaders, and correlated uncovered-HDR resolve `mean_i(O_i) + W_bg * TM(L_uncovered)` passing the HDR moving-highlight no-overlay fixture, both swapped-background counterexamples (`0.50` and `1.00`), the per-sample `Screen` composite of root `I4` (both counterexamples inside one pixel, and no fringe where a `Screen` edge runs along a bright 3D outline; `PlanarInWorld`/Slug and `Curve3D` natively inside the 4× MSAA pass), and `PSNR >= 42 dB` against `C1`'s stratified 256-sample CPU Reference Oracle (bounded to the Tier-1 analytical shading/peeling/OCIO/AOV specification; shadow-map/IBL verified via Metal-vs-Vulkan parity and shadow/energy sanity tests) on both Metal 4 and Vulkan.
  - glTF 2.0 importer converts Y-up to right-handed Z-up cleanly (guarded by an ASan/UBSan libFuzzer target on malformed glTF inputs); `ParametricSurface` renders with exact `ExprIR` forward-mode AD normals.
  - Complete orthogonal 2D-in-3D (`Screen`, `PlanarInWorld` Slug + footprint-matched Tier-0 texture including boolean-flattened cards, coplanar host-material decals, `Curve3D` ribbons & lit tubes) × (`DisplayReferred`, `SceneReferred`) through OpenColorIO 2.6 (bundled AgX + built-in ACES 2.1 + Rec.709/Display P3/PQ HDR10 203-nit graphics-white), emitting per-entity visibility counters (`visible_cov[id]`, depth-off `projected_cov[id]`), `EntityID`, pre-overlay `BackdropRadiance`, and scissored per-entity backdrop queries.
- **Edges:** `blocked-by: C1`; `blocks: —` (feeds Phase-1 Recomposition).
- **Contracts:** Coordinates via `phase1-interface-ledger.md`; honors `I3, I4, I6`.
- **Design inheritance:** Root `I3, I4, I6`; `P1-D1`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C5: Isolated `palladion-materializer`, Transactional Spend Control, GenAI, Minimal Narration Mux & Hardware Video I/O — `plan`

- **Purpose:** Deliver the complete studio media, GenAI, minimal Phase-1 narration, fast `libavcodec` hardware video I/O, and CLI shard pipeline under hard secret and transactional spend isolation.
- **Acceptance:**
  - Separate `palladion-materializer` binary enforces isolated provider credentials, `--proxy` placeholder plates, **git-committed `palladion.lock.json` as the source of truth for approved asset bindings** (updated strictly by locked monotonic read-modify-write merge via temp-write + `fsync` + `rename`, never overwritten from an empty DB), and **machine-local SQLite WAL `palladion.budget.db` (`BEGIN IMMEDIATE`) as the source of truth for spend reservations (`idempotency_key`, `UNKNOWN_PENDING_RECONCILE` no-resubmit state) and a crash-recovery journal (`completed_not_in_lock`)** replayed/merged into `palladion.lock.json` on startup.
  - **Coarse-hash + pixel-compare conditioning:** Lockfile omits `engine_version`; coarse-hash misses re-render the single conditioning frame locally and compare against the frozen conditioning blob (a perceptual, tile-wise measure whose threshold is registered in this child's plan before its first run), reusing unchanged frames and emitting `STALE_CONDITIONING` only on real visible or prompt/seed/model changes.
  - **Fresh-clone, spend, concurrency & speech safety gates:** (a) deleting `palladion.budget.db` (fresh clone) and materializing one new asset merges monotonically into `palladion.lock.json` preserving all prior paid bindings with zero re-spend; (b) two concurrent `--refresh` calls racing for a 1-call budget execute at most one provider call; (c) two distinct concurrent paid completions survive a simulated crash between SQLite `completed_not_in_lock` commit and lockfile merge with both approved blobs merged on restart; (d) a dropped provider reply enters `UNKNOWN_PENDING_RECONCILE` and refuses automatic resubmission; (e) a mock narration script mutating its `GenSpeech` request in Pass 2 is rejected with `SPEECH_REQUEST_DRIFT`.
  - Pluggable adapters ship for Seedance video, image gen, `GenSpeech` TTS (with optional forced-aligner fallback writing word cues into `palladion.lock.json`), and a deterministic mock provider for CI; `MediaNode` conform policies (`cadence`: nearest/frame_blend/speed_conform, `color_match`, `transition`: hard_cut/micro_crossfade/whip_blur) absorb duration/cadence residuals.
  - Standard `libavcodec`/`libavformat` media pipeline drives fast hardware encoders (`hevc_nvenc` on Linux, `hevc_videotoolbox` on macOS) for studio previews/exports plus software archival masters (`libx265`, `libsvtav1`, ProRes 4444 alpha, `FFV1`). Bounded Phase-1 narration mux runs **once** at final concat (stem offset, gain, fades, one EBU R128 loudness pass, priming compensation); CLI `--frame-range` shards match monolithic renders bit-for-bit on raw uncompressed frames at shard boundaries. Masters encode as closed-GOP chunks that concatenate by stream copy (`A4`), and a caption file is written from the narration text and word timestamps.
  - **Deployment profiles and blob store (root `I5`):** the materializer runs in the local profile and, as a service under another principal, in the brokered profile, where the brokered tests of `A5` pass. Materialized media and imported assets live in a content-addressed blob store with a durable remote; a paid completion is acknowledged only after its blob is durable locally and in the remote; a package's blob closure can be exported, so the second-machine render of `A4` passes. The conditioning coarse hash covers the render epoch and input blob hashes, and a stale asset can be accepted and re-pinned without spending.
- **Edges:** `blocked-by: C1, S4`; `blocks: —` (feeds Phase-1 Recomposition).
- **Contracts:** Coordinates via `phase1-interface-ledger.md`; honors `I2, I3, I5`.
- **Design inheritance:** Root `I2, I3, I5`; `P1-D1`; `S4`'s verdicts (adapter contract, conform policy, which providers recover a lost reply).
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1, S4)`.

#### C6: Production Two-Tier Agent Linter, Contact-Sheet/Slice CLI, Crash-Only Daemon Hardening & Oracle CI Harness — `plan`

- **Purpose:** Deliver the complete AI-agent self-correction loop (with deterministic Layer-3 sampling and false-positive control), crash-only daemon & helper hardening (with ASan/UBSan + libFuzzer CI gates), and cross-backend visual correctness CI suite over `C1`'s core stratified 256-sample CPU Reference Oracle (with the three `A1` videos closing at Phase-1 Recomposition).
- **Acceptance:**
  - Layer-2 CPU swept-interval linter uses IR `SemanticRole` (`focal`, `label`, `decoration`, `backdrop`) and relations (`contains`, `labels`, `attached_to`) to catch swept-interval collisions (without false-positive spam on Kurzgesagt art), per-aspect safe frames (16:9 / 9:16), cap-height legibility, reading-time sufficiency, clip-boundary pops, never-visible elements, `PROPERTY_CONFLICT`, `AMBIGUOUS_PREDECESSOR`, `DISPLAY_BEHIND_TRANSMISSIVE`, `STALE_CONDITIONING`, `SPEECH_REQUEST_DRIFT`, `RUNTIME_INPUT_IN_BAKED_SINK`, `PEEL_CAP_EXCEEDED`, STN slack/infeasibility, and zoom-exceeds-opaque-sample-density warnings—each carrying stable node ID + Python `file:line`.
  - Layer-3 Per-Entity Visual Linter consumes `EntityID`, per-entity visibility counters (`visible_cov[id]` / depth-off `projected_cov[id]`), pre-overlay `BackdropRadiance`, and scissored per-entity backdrop queries (triggered when Layer-2 flags overlapping labels or `PlanarInWorld` labels behind translucency) at `640×360` using a **deterministic IR-driven sampling schedule**: settled key-pose midpoints (skipping low-alpha mid-fade frames), 3-frame clip/transition boundary brackets `[t-1, t, t+1]`, and Layer-2-flagged intervals (plus uniform `0.5 s` stride under `--strict`, logging exact sampled timestamps in JSON). Every Layer-3 finding returns `entity_id`, Python `file:line`, **measured numeric value vs. threshold, aggregated affected time range `[t_start, t_end]`, and optional evidence crop PNG** (when `--evidence-dir` is set). Verifies 100% capture on a defect suite (WCAG contrast on opaque label over varying checkerboard, overlapping/in-world label contrast, 50%-occluded focal sphere including two overlapping focal spheres, 1-frame boundary flicker, etc.) AND **0 error-level false positives** on a clean synthetic IR/AOV fixture corpus covering intentional decorative overlap, fades, and valid layouts (expanded to the three `A1` videos at Phase-1 Recomposition).
  - `palladion contact-sheet` (labeled 4×3 ~640×360/cell grid with timestamp, cue name, and optional ID/bbox overlay) and `palladion render-slice` run through queued `palladiond`, their warm plain-Python turnaround measured on the pinned workloads on every merge (`A2`).
  - Daemon & helper hardening verified under adversarial tests: project-root path jail rejects escape paths; serialized queue handles back-to-back jobs cleanly; killing or hanging `palladion-typeset-helper` or simulating a GPU fault in crash-only `palladiond` exits cleanly and auto-restarts on the next CLI invocation with on-disk BLAKE3/Slang caches intact.
  - Automated CI harness runs: (a) `C1`'s stratified 256-sample CPU oracle + Metal 4 vs. Linux Vulkan regression fixtures (ready to ingest `C2`–`C5` production scenes at Recomposition); (b) **ASan + UBSan** across the C++23 unit/IR/curve/daemon/security suite; and (c) bounded **libFuzzer** corpus regression across all untrusted C++ input boundaries (IPC framing, FlatBuffers `Verify*`, `ExprIR`, SVG, glTF, `.pldn`); (d) the core-WebGPU conformance lane of `A3`: the Tier 0/1 pipelines created and drawn through the CI-only WebGPU backend on a core device with no optional features; and (e) the pinned workloads of `P1-D3` on every merge, with slowdowns reported (`A2`).
- **Edges:** `blocked-by: C1`; `blocks: —` (feeds Phase-1 Recomposition).
- **Contracts:** Coordinates via `phase1-interface-ledger.md`; honors `I3, I4, I5`.
- **Design inheritance:** Root `I3, I4, I5`; `P1-D1`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

---

## Cross-Child Coordination (Interface Ledger → Frozen `X1`–`X6` at Recomposition)

Rather than prematurely freezing 10 permanent wire contracts at `C1` before Wave-2 subsystems touch real scenes, Phase 1 uses a single living **Interface Ledger** (`docs/doperpowers/plans/phase1-interface-ledger.md`) opened at `C1` close and kept current across `C2`–`C6` (every shared IR record, diagnostic code, AOV channel, and helper schema with its owner and consumers), governed throughout by Root invariants `I1`–`I6`. At **Phase 1 Recomposition**, after `A1`–`A5` pass, the proven contracts are promoted into permanent Root Canon `X1`–`X6` for `P2`–`P5`.

## Ordering & Dependency Map

```
Wave 0 (all parallel):   [S1]   [S2]   [S3]   [S5]        [S4 (gates C5)]
                           \     |      |     /
                            ▼    ▼      ▼    ▼
Wave 1 (vertical slice): [C1: End-to-End Vertical Slice + Core Stratified 256-Sample Oracle + Schema Hasher + WGSL/ASan CI]
                         /    /    |     \     \
                        ▼    ▼     ▼      ▼     ▼
Wave 2 (all parallel): [C2] [C3]  [C4]   [C5]  [C6]   (coordinated via phase1-interface-ledger.md)
                         \    \    |     /     /
                          ▼    ▼   ▼    ▼     ▼
Recomposition:        [Phase 1 Scale Review, A1–A5 Showcase & Freeze X1–X6 for P2–P5]
```

## Verification

- **Phase 1 Composite Spec:** Self-review + independent technical review via `doperpowers:adversarial-reviewer` before human gate approval.
- **Wave-0 Spikes (`S1`–`S5`):** Verified by committed findings reports; where a spike's section registers a bar, it is applied as registered; no branch merge into production code.
- **Wave-1 & Wave-2 Leaf Plans (`C1`–`C6`):** Standalone execution plans under `docs/doperpowers/plans/` with independent buildability review via `doperpowers:adversarial-reviewer`.
- **Wave-1 & Wave-2 Leaf Branches:** Whole-branch `doperpowers:review-code` at `high` rung for `C1`, `C4`, `C5` and `medium` rung for `C2`, `C3`, `C6`.
- **Phase 1 Recomposition:** Mandatory **Scale Review** + full `A1`–`A5` execution on macOS Apple Silicon (Metal 4) and Linux GPU (Vulkan 1.3/1.4) + lineage verification + freeze of `X1`–`X6`.

## Risks & Mitigations

| Risk | Mitigation |
|---|---|
| Slang's `experimental` Metal or WGSL backend breaks on Tier 0/1 shaders | Explicitly tested in `S3` on M1 Max and the Linux reference machine; clean fallback to `Slang → SPIR-V (supported) → SPIRV-Cross (MSL) / Naga (WGSL)` with zero shader rewrites. |
| Per-sample 2D or exact transparency is slow | `S1` and `S3` compare mechanisms on the pinned workloads, existing rasterizers included, and take the fastest correct one before `C1` is built; oracle bounds are not relaxed. |
| `mitex_parser` lacks a command spec for an uncommon LaTeX macro | `S2` measures the compile rate on at least 2,000 real LaTeX strings and sizes the failing tail; unsupported exotic macros route cleanly to explicit `engine="tex"` opt-in with actionable diagnostics. |
| Parallel Wave-2 branches drift on shared IR/schema fields | Maintain `docs/doperpowers/plans/phase1-interface-ledger.md` as single coordination ledger; the IR schema has one owner through whom every schema change lands, because FlatBuffers field ids must be contiguous from 0 and cannot be reserved in ranges. |
| Linux GPU runner unavailable locally during Mac development | Run Vulkan 1.3/1.4 CI and oracle gates on the hourly cloud L4 of `P1-D3` (Lavapipe smoke tests never substitute for real Vulkan GPU gates in `A1`–`A5`). |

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
| `S1` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s1-findings.md` | `not-dispatched (dispatchable now)` | — |
| `S2` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s2-findings.md` | `not-dispatched (dispatchable now)` | — |
| `S3` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s3-findings.md` | `not-dispatched (dispatchable now)` | — |
| `S4` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s4-findings.md` | `not-dispatched (dispatchable now)` | — |
| `S5` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s5-findings.md` | `not-dispatched (dispatchable now)` | — |
| `C1` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c1-vertical-slice.md` | `not-dispatched (blocked-by S1, S2, S3, S5)` | — |
| `C2` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c2-2d-curve-kurzgesagt-rig.md` | `not-dispatched (blocked-by C1)` | — |
| `C3` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c3-math-ergonomics-charts.md` | `not-dispatched (blocked-by C1)` | — |
| `C4` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c4-tier1-pbr-2d3d.md` | `not-dispatched (blocked-by C1)` | — |
| `C5` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c5-materializer-genai-media.md` | `not-dispatched (blocked-by C1, S4)` | — |
| `C6` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c6-linter-daemon-oracle.md` | `not-dispatched (blocked-by C1)` | — |

## Outcomes & Retrospective

Pending — written when Phase 1 closes after Scale Review, Parent-Level Acceptance `A1`–`A5` verification, and formal freeze of `X1`–`X6`.
