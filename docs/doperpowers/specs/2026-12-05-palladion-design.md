# Palladion — Unified 2D/3D/Math/GenAI Animation Engine (2026-12-05)

> **Parent:** root — the project's standing purpose (`CLAUDE.md`). **Level name:** Program Root (Phases 1–5). Children dispatch per their grain hint, each carrying its section as its spec; each child's artifact (brief, plan, ledger, findings, PR, ticket, or composite spec) opens by citing this document (path + child id + parent pin). This document is the approved brainstorming design extended in place with the Phase 1–5 roadmap topology.

## Purpose

Palladion is an **automated AI-studio rendering and compositing backend** authored primarily by AI coding agents. From declarative Python scripts, agents produce complete, broadcast-ready educational and visual videos blending **3Blue1Brown-class mathematics**, **Kurzgesagt-class animated 2D illustration**, **Blender-class and beyond-Blender cinematic 3D**, and **conditioned generative AI video and image cuts** (such as Seedance and image-generation models), synchronized to narration and verified programmatically before final rendering.

After Palladion is built, an automated studio pipeline can author a single Python scene script, iterate in ~1-second warm spatial/visual lint + contact-sheet self-correction loops, materialize conditioned AI assets under transactional budget and lockfile control, and render deterministic 4K60 narrated videos on local Apple Silicon Macs and headless Linux GPU render nodes—while keeping the exact same closed `ScenePackage` playable interactively in WebGPU browsers in Phase 5 via a third thin RHI backend.

**Terms of art used in this spec:**
- **Composition IR (`palladion::ir`):** Immutable, strongly typed intermediate representation of a video's tracks, clips, nodes, symbolic cues, materials, and math expressions.
- **`ExprIR`:** Pure typed mathematical expression DAG embedded in Composition IR, supporting IR-level forward-mode automatic differentiation and lowering to CPU SIMD, Slang shaders, and Phase 5 WGSL.
- **`EvaluatedScene`:** Resolution- and view-independent evaluation of a Composition IR at an exact timestamp in FP64 world coordinates; authoritative input to Layer-2 CPU linting and `FrameSnapshot` realization.
- **`FrameSnapshot`:** View-realized, shutter-interval (`[t_open, t_close]`) render payload consumed by every `RenderDelegate`.
- **`RenderDelegate`:** Pluggable rendering backend consuming `FrameSnapshot` and emitting final color plus diagnostic outputs: `EntityID`, pre-overlay `BackdropRadiance`, per-entity visibility counters (`visible_cov[id]`, depth-off `projected_cov[id]`), and scissored per-entity backdrop queries for overlapping/in-world labels.
- **`palladiond`:** Warm crash-only native C++23 daemon (serialized local FIFO queue, auto-restarted cleanly by CLI on fault) owning the evaluator, spatial linter, Vulkan/Metal GPU device, compiled shader pipelines, and content-addressed resource caches.
- **`palladion-typeset-helper`:** Daemon-owned recyclable Rust worker process hosting `taffy` (CSS box layout) + `typst` + `mitex_parser` + `ttf_parser` + bundled fonts under OS memory limits (`setrlimit`) and a daemon `SIGKILL` watchdog.
- **`palladion-materializer`:** Separate privileged asset broker holding external provider secrets and the machine-local serialized SQLite WAL spend/crash-journal ledger (`palladion.budget.db`), monotonically merging approved bindings into git-committed `palladion.lock.json` (the binding truth); never executes untrusted agent Python.
- **`ScenePackage`:** Closed, 100% Python-free, post-materialization bundle of canonical Composition IR, baked STN/layout/`StatefulDomain` tracks, locked asset blob references, and typed `RuntimeInput` slots ready for local rendering, distributed Linux CLI sharding, or Phase 5 WebGPU playback.

## Parent-Level Acceptance

Closing the five-phase Palladion program as a whole requires demonstrating all three end-to-end checks on both macOS Apple Silicon (Metal 4) and Linux GPU servers (Vulkan 1.3/1.4):

1. **Unified Studio Showcase:** An AI-authored declarative Python script combining (a) narrated `GenSpeech`-driven timing, (b) `MathTex` structural equation morphing and FP64 deep-zoom `NumberPlane`, (c) Kurzgesagt-styled 2D rigged illustration, SVG artwork, and animated data charts, (d) Tier-1 Forward PBR and Tier-2 hardware path-traced 3D with OpenPBR/MaterialX, OpenUSD/OpenVDB assets, and unified GPU/CPU physics + PDE continuum simulation, (e) a Phase-4 implicit/4D-sliced or non-linear-ray scientific shot, and (f) a bidirectionally conditioned Seedance video cut with post-AI matting/depth/retiming compiles to a closed `ScenePackage`, passes two-tier `scene.lint()` with zero errors, and renders a 4K60 narrated video whose sharded Linux render matches a monolithic Linux render bit-for-bit on raw uncompressed frames at shard boundaries.
2. **Cross-Backend Visual Correctness:** Canonical correctness suites covering per-sample 2D Sparse Strips coverage, orthogonal 2D-in-3D embedding, dual-domain OpenColorIO (bundled AgX and built-in ACES 2.1 vs. display-referred exact hex), reversed-Z exact depth peeling, correlated uncovered-HDR overlay resolve, and path-traced energy/exposure parity pass against the 256-sample stratified `(0,8,2)`-net Sobol / 16×16 CMJ CPU reference oracle (bounded in Tier 1 to the Tier-1 shading/peeling/OCIO/AOV specification rather than path-traced shadow/IBL ground truth) within pre-registered linear and perceptual tolerances on both Metal 4 and Vulkan.
3. **Interactive Client-Side Web Portability:** A closed `ScenePackage` containing Tier-0/1 2D math, Kurzgesagt graphics, and PBR 3D driven by `RuntimeInput` sliders renders interactively at 60 fps in a WebGPU browser via Phase 5's third thin RHI backend (`cpp/rhi/webgpu/`, sharing the exact Tier 0/1 renderer and AOT-compiled WGSL shaders) without modifying the scene script or degrading native Vulkan/Metal performance.

*(Each Phase child `P1`–`P5` declares its own standalone Parent-Level Acceptance so Phase 1 ships as a complete, production-usable studio engine long before Phases 2–5 land.)*

## Design

Authority grades follow a strict **"bind invariants at the top, keep mechanisms flexible below"** discipline. Only the **six cross-phase system invariants (`I1`–`I6`)** marked **`[binding]`** below are locked across children; all remaining implementation details are **advisory** during Phase 1 (coordinated across parallel branches via the Interface Ledger) and promoted to frozen cross-phase contracts (`X1`–`X6`) at **Phase 1 close (Recomposition)** once validated against real end-to-end studio scenes.

### I1. Authoring Surface — Approach D (AI-Native Core + Native Manim Math Vocabulary)

- **`[binding — governs every authoring module, IR emitter, and agent diagnostic across Phases 1–5]`** Palladion exposes **one unified, declarative, strongly typed Python authoring API** (`palladion`) across 2D, 3D, Math, Symbolic Cues, GenAI, and Narration, with Manim's high-leverage math vocabulary (`Axes`, `NumberPlane`, `MathTex`, `ParametricCurve`, `ParametricSurface`, `RiemannRectangles`, `VectorField`, `MatrixTransform`, `Brace`, `Graph`, smooth morphs) built directly on the clean Composition IR—and **zero** Manim Community Edition `.points` NumPy emulation or mutable global `Scene` state.
  - *Why:* Drop-in Manim CE compatibility forces single-threaded sequential Python execution from $t=0$ whenever mutable `.points` or arbitrary updaters appear, killing distributed sharding while propagating CE's top LLM failure modes (`Transform` vs. `ReplacementTransform`, raw substring `MathTex` slicing, brittle coordinates). A declarative `Sequential` / `beat()` helper provides sequential ergonomics inside Approach D (chaining STN-constrained clips, marking canonical layout key poses, and mapping accidental CE idioms like `self.play`, `.points`, `get_value()` to did-you-mean errors).
  - **Selective float/bool escape rule:** Concrete Python `float`/`bool` reads are **permitted** on `Constant` expressions and in-daemon intrinsic static geometry (`eq.intrinsic_width` of a standalone constant `MathTex`, `circle.radius`, build-time script args like `locale`/`theme`), emitting concrete literals into the closed IR. Concrete `float`/`bool` reads are **forbidden** (`__float__`/`__bool__` raise a diagnostic naming the reactive fix) on: (1) `Time`-varying values, (2) `RuntimeInput`-varying values, (3) container-placed bounds (`node.placed_bounds`) inside unfinished Flexbox/Grid containers, (4) unmaterialized `GenSpeech` durations (`CueExpr`), and (5) cold-cache external `MathTex(engine="tex")` equations (`UNMATERIALIZED_EXTERNAL_TEX`).

### I2. Closed IR, 3 Binding Times, `ExprIR` & Acyclic Materialization

- **`[binding — makes ScenePackage 100% Python-free across Linux CLI shards and Phase 5 WebGPU]`** Every IR node carries one of **three public binding times** (`Constant < RuntimeInput < Time`) backed by transitive `{has_runtime_input, has_time}` dependency checking across the entire IR and `ExprIR` DAG.
  - Build-time parameters (`--locale`, `--theme`, locked narration timestamps) simply re-run the Python builder—no fourth `BuildInput` IR tier.
  - **Sink rules for `has_runtime_input == true`:** Rejected at compile time (`RUNTIME_INPUT_IN_BAKED_SINK`) on `StatefulDomain` bakes, build-time opaque Python samples, `GenNode`s, `engine="tex"`, baked key-pose `avoid` choices, and static baked box dimensions/gaps; dynamically evaluated in `ScenePackage` / Phase 5 WASM on `ExprIR` math/curves/surfaces, transforms, continuous `anchor_to`, style/material params, and containers opted into `dynamic_layout=True`.
  - **Post-materialization `ScenePackage` closure:** Once Phase A finishes, `ScenePackage` contains zero Python callables or network URLs. Rare un-traceable Python/SciPy functions are **sampled in Python at build time** into immutable sampled curve/table resources in the closed IR (rejecting `RuntimeInput`), with `scene.lint()` flagging when camera zoom later exceeds sample density—eliminating reverse daemon-to-Python RPC, `LAYOUT_SAMPLE_CYCLE`, and `declared_bounds`.
- **Advisory IR & `ExprIR` mechanisms:**
  - `ExprIR` is a pure typed DAG (scalars, vectors, matrices, complex numbers, trig/math, conditionals, bounded loops) with **IR-level forward-mode AD** (single stable derivative across CPU SIMD, Slang, and WGSL, avoiding Slang's experimental autodiff). Python `Expr` handles trace arithmetic, `__array_ufunc__`, and an explicit `__array_function__` allowlist (`where`, `dot`, `sum`, `clip`, `linalg.norm`). CPU `ExprIR` evaluation is authoritative for `EvaluatedScene`, layout, and linting.
  - **Acyclic Phase A Materialization order:** (1) Pass-1 IR build declares `GenSpeech`/`AudioStem` nodes (must be invariant to speech outputs); (2) `palladion-materializer` materializes speech + word timestamps (with optional forced-aligner fallback), recording spend/crash-journal state in `palladion.budget.db` and monotonically merging bindings into `palladion.lock.json`; (3) Pass-2 IR build (if cues changed) + normalized Pass-2 `GenSpeech` invariance check (rejecting changes with `SPEECH_REQUEST_DRIFT` before any second provider call); (4) Early intrinsic measurement for opt-in `engine="tex"` equations; (5) STN Cue Solver & Key-Pose Layout resolution (baked into `ScenePackage`); (6) Fixed-`dt_sim` (240 Hz) `StatefulDomain` bakes (multi-bone FABRIK IK, arbitrary-target springs, Phase 3 physics/PDEs, stored with continuous cubic/Hermite interpolants); (7) Procedural→Generative conditioning check/render; (8) `GenImage`/`GenVideo` materialization (actual clip durations never feed back upstream; residuals absorbed by `MediaNode` conform policy).
  - Top-level IR reserves Day-1 tagged geometry/track slots for Phases 2–5 (`SubdivMesh`, `VolumeField`, `PointSplatCloud`, `ImplicitExpr`, `Sliced4D`, `SpaceDescriptor`, `AudioStemNode`, `RuntimeInputSlot`). Wire format (FlatBuffers) remains advisory until Phase 1 close, with IR builders setting **`ForceDefaults(true)`** (and `ExprIR` float/double literals stored as explicit IEEE-754 bit fields or inline structs so Python/C++ FlatBuffers `x != d` default elision never strips `-0.0` before C++ sees it) and the canonical BLAKE3 hasher **generated directly from the IR schema** (`.bfbs` build-time codegen iterating all fields in canonical ID order, hashing exact IEEE-754 bit patterns—preserving `-0.0` vs. `+0.0` while normalizing NaN payloads and hashing absent `+0.0` defaults identically to explicit `+0.0`—and permitting skips only via explicit `(hash_ignore)` attributes on non-semantic metadata such as `file:line` provenance).

### I3. Coordinates, Pure Flicks Time, Deterministic STN & Property Track Semantics

- **`[binding — universal coordinate, time, and timeline-composition invariants across 2D, 3D, audio, and phases]`**
  - **Coordinates:** Right-handed **Z-up** 3D (`+X` right, `+Y` forward/depth, `+Z` up; 1 unit = 1 meter for lights/physics, matching Manim, Blender, and $z = f(x, y)$; glTF Y-up converted at import). Logical 2D design units mapped cleanly to target aspect ratio/resolution.
  - **Pure Flicks Time:** All timestamps and durations use `int64_t` Flicks ($1 / 705{,}600{,}000\text{ s}$), representing all standard/NTSC video rates (23.976, 24, 25, 29.97, 30, 50, 59.94, 60, 120, 240 fps) and audio sample rates (44.1, 48, 96, 192 kHz) as exact integers.
  - **Convex Integer-Flicks STN Cue Solver:** Intervals carry `(min_dur, preferred_dur, max_dur)` and relative constraints `t_b - t_a ∈ [lo, hi]`, solved in two clean stages: exact integer Bellman-Ford feasibility checking (reporting exact negative cycles and slack) followed by **exact integer-feasible convex L2 preference optimization** over the totally unimodular STN polytope (guaranteed integer-feasible whenever the STN is feasible, with deterministic ascending `node_id` tie-breaking).
  - **Layered Property Track Stack:** `BaseValue` → `AbsoluteClip` → `AdditiveClip` with **half-open `[t_start, t_end)` clip intervals** (adjacent `[a, b)` and `[b, c)` never overlap; terminal clips hold their end value for `t >= t_end`). `from_current()` resolves in Phase A (after STN solve) into a baked sample-and-hold value from the unique latest writer with `pred.end <= cur.start` on `(node_id, property)`—guaranteeing O(1) stateless random access—and emits **`AMBIGUOUS_PREDECESSOR`** if two unordered writers tie at the same resolved end time. Two overlapping `AbsoluteClip`s touching the same `(node_id, property)` emit `PROPERTY_CONFLICT` unless `blend="override" | "crossfade" | "additive"` is declared.
- **Advisory evaluation & determinism mechanisms:**
  - Two-level evaluation: `EvaluatedScene(t)` (view-independent FP64) and shutter-interval `FrameSnapshot([t_open, t_close], view, resolution)` carrying exact shutter velocities/CoC and static-interval cache keys.
  - **Zoom precision:** Origin-centered local geometry placed by FP64 hierarchical transforms narrowed per `(RenderView, Object)` via `double(M_view_inv * M_world)`; infinite/large math objects (`NumberPlane`, `Axes`, `ExprCurve`) evaluate/tile in FP64 view-space via `ExprIR`.
  - **Practical determinism:** C++23 evaluator compiles with `-ffp-contract=off -fno-fast-math` and deterministic parallel reductions; **build-once `ScenePackage` distribution** is authoritative across architectures (no brittle cross-arch `CORE-MATH` or `1e-9`/hysteresis contract); same-host raw-frame parity across **shuffled random-access frame order, cold caches, and arbitrary non-aligned shard boundaries** serves as a cheap automated leaked-state test.
  - **IR-Driven Selective Static-Interval Caching:** Static shadow maps and IBL prefilters render once per static-light/caster interval; static 2D groups cache CPU Sparse Strips and GPU filtered textures; resolved single-sample static 3D HDR + Depth + AOV buffers (`~100 MB` at 4K, avoiding a `1.59 GB` 16-sample full-frame cache) reuse **strictly on uniform-coverage Sparse-Strip tiles** (~95–99% of frame, paying **0 3D passes**), while non-uniform edge, motion-blurred, or depth-piercing tiles preserve exact `I4` correlation via sparse tile-masked re-render (stratified `N_aa` spatial × `K` temporal overlay steps when 3D is static, ensuring zero boundary seam) or sparse per-tile sample retention, benchmarked in `P1.S2` and guarded by an automated `--no-cache` cached-vs-uncached parity gate.

### I4. Orthogonal 2D-in-3D, Dual-Domain Color, Correlated Uncovered-HDR Resolve & Tiered Rendering

- **`[binding — preserves mathematical radiometric honesty, exact 2D colors, and Tier-1 to Tier-2 continuity]`**
  - **Orthogonal 2D-in-3D:** *Geometry Embedding* (`Screen` | `PlanarInWorld` via public-domain **Slug** MIT shaders or footprint-matched Tier-0 texture, with **coplanar surface decals** evaluated as host-surface material layers rather than depth-bias hacks | `Curve3D` camera-distance-scaled ribbon or world-space lit tube) × *Radiometric Domain* (`DisplayReferred` bypassing view transform for exact hex | `SceneReferred` full HDR lighting, view transform, reflections, refraction, DoF). `DisplayReferred` behind transmissive/reflective 3D triggers `DISPLAY_BEHIND_TRANSMISSIVE` offering explicit promotion to `SceneReferred`.
  - **Dual-Domain Color (OpenColorIO 2.6):** OCIO 2.6 built-in configs (`cg-config-v5.0.0_aces-v2.1_ocio-v2.6` / `studio-config`) provide **ACES 2.1**, while **AgX** is bundled as Palladion's own embedded OCIO config/LUT asset (since OCIO built-ins do not include AgX; this asset also feeds Phase 5's compact baked AgX 3D LUT). `SceneReferred` HDR passes through the view transform (AgX / ACES 2.1); `DisplayReferred` 2D graphics and AI footage linearize via pure EOTF without double tone-mapping. Output transforms cover sRGB, Rec.709, Display P3, and PQ HDR10 (203-nit graphics-white default per ITU-R BT.2408).
  - **Correlated Uncovered-HDR Sub-Frame Resolve:** No-overlay HDR motion blur and DoF accumulate linearly BEFORE tone-mapping: `TM(mean_i(L_i))`. When display-referred overlays `(O_i, alpha_i)` are present, only uncovered background samples enter the tone-mapped backdrop:
    `W_bg = mean_i(1 - alpha_i)`
    `L_uncovered = sum_i((1 - alpha_i) * L_i) / sum_i(1 - alpha_i)` (for `W_bg > 0`, else `0`)
    `final = mean_i(O_i) + W_bg * TM(L_uncovered)`.
    *(Reduces identically to `TM(mean_i(L_i))` when `alpha_i = 0`, and resolves both two-sample partial-occlusion cases—`(White, Black) → 0.50` and `(Black, White) → 1.00`—exactly. `PlanarInWorld` Slug and `Curve3D` rasterize inside the Tier-1 `4× MSAA` pass so they natively share 3D sample positions and depth; `Screen` overlays keep full 256-sample/analytic 2D coverage wherever 3D is locally uniform and sample `(O_i, alpha_i)` at matched `4× MSAA × N_aa` subpixel+shutter positions on pixels where both 2D coverage is fractional and 3D varies across the pixel.)*
  - **Exact Alpha-OIT, Coplanar Ordering & Tier-1/Tier-2 Look-Dev Contract:** Depth peeling guarantees **exact order-independent alpha compositing** (tested separately from Tier-1's thin-glass approximation of Fresnel specular + tinted alpha transmission; multi-interface physical refraction and Beer-Lambert absorption belong to Tier 2 in `P2`). Equal-depth translucent fragments tie-break deterministically via `(depth, draw_id)` using a lightweight `R32_UINT` `prev_id` peel texture (`z < prev_z || (z == prev_z && draw_id > prev_id)` in reversed-Z, core WebGPU compatible) so coplanar transparent layers never drop. Preview depth peeling caps peel count and detects overflow explicitly via occlusion query (`PEEL_CAP_EXCEEDED`); Master Exact OIT iterates via hardware occlusion queries until zero transparent fragments remain (with a hard pathological safety ceiling error rather than an infinite loop). Tier 1 (direct + IBL) and Tier 2 (full GI) share OpenPBR Surface v1.1.2 parameters and physical units (Lumen/Candela/Nit, EV100)—exposure- and material-aligned like Blender EEVEE vs. Cycles, explicitly *not* GI-identical.
- **Advisory Tier 0 / Tier 1 / 2D Stack mechanisms:**
  - **Tier 0 (2D Renderer):** C++23 SIMD **Sparse Strips** (fast analytic strips for previews; **per-sample coverage bitmask strips** resolved per-sample on GPU for conflation-free master flat/SVG art) + **Slang 2D Layer & Effects Compositor Graph** (gradients, clipped rim/shadow bands, procedural grain/halftone, track mattes, separable/Kawase blur, glow, displacement, per-group blend spaces: `OKLab` + `Linear` AA default, SVG groups preserve spec `sRGB`).
  - **CPU Curve Kernel, SVG & High-Level 2D:** Arc-length trim (`Create`/`Write`), dashing, parallel inset/offset (`ClipperOffset`), planar booleans via **adaptive flattening + Clipper2** (BSL-1.0, CMake, 64-bit integer robustness—avoiding Skia PathOps' lack of a standalone build; view-space `<= 0.1 px` sagitta tolerance for rendering, tight relative bbox tolerance for intrinsic/morph queries; `PlanarInWorld` boolean cards route via footprint-matched Tier-0 texture rather than dumping polylines into Slug), topology-aware morphing, first-class SVG import into animatable 2D node trees, `TactileStyle`/`DesignToken` themes, Sugiyama Flowchart/Graph router, animated `palladion.charts`, and `palladion.rig2d` (bones, stateless 2-bone analytic IK, baked 240 Hz FABRIK IK & springs, tapered/bendy strokes, cage warp).
  - **Tier 1 (3D PBR):** Clean Forward OpenPBR + Reversed-Z + Shadow Maps + IBL + **4× hardware MSAA** (core in Vulkan 1.3, Metal 4 TBDR, and WebGPU `"core-features-and-limits"` including `texture_depth_multisampled_2d` + `@builtin(sample_index)`, giving `4× MSAA × N_aa` spatial coverage beside 256-sample 2D edges) + opaque-once / translucent-only scissored Depth Peeling (with Dual Depth Peeling native fast path if `P1.S2` triggers it) + **IR-driven adaptive shutter `N(frame)`** for 1D motion blur ($O(v)$ scaling, e.g., up to 16 preview / 32–64 master) and small-CoC DoF (`r_CoC <= ~2 px`, scaling with area $O(r_{\text{CoC}}^2)$), plus a **two-layer (near/far) scene-referred HDR gather bokeh DoF post-pass** (pre-tone-mapping, pre-`Screen` overlays, like EEVEE) for large cinematic bokeh radii in Tier 1 (exact multi-layer/refractive bokeh belongs to Tier 2 in `P2`).
  - **Per-Entity Visual Diagnostics & Stratified 256-Sample CPU Oracle:** Every `RenderDelegate` emits `EntityID`, pre-overlay `BackdropRadiance` (fast path for non-overlapping `Screen` labels), **per-entity visibility counters** (`visible_cov[id]` via 32-bit atomics + depth-off `projected_cov[id]` for `focal` entities, remaining exact even when multiple focal objects overlap in screen projection or sit behind translucency), and **scissored per-entity backdrop queries** at `640×360` whenever Layer-2 flags overlapping labels or `PlanarInWorld` labels behind translucency. Ground-truth visual oracle uses a **256-sample 2D `(0,8,2)`-net Sobol or 16×16 Correlated Multi-Jittered (CMJ)** pattern (256 distinct strata in both X and Y plus stratified shutter time, resolving 257 levels / `<= 1/512` error on axis-aligned edges instead of a regular 16×16 grid's 17 levels). Its Phase-1 3D scope is explicitly bounded to a **CPU reference evaluator of the Tier-1 specification** (analytical lights, depth/exact-OIT compositing, 2D-in-3D, OCIO, AOVs, correlated shutter resolve—using unshadowed lights or identical prefiltered IBL/shadow lookups, *not* a Monte Carlo path tracer; shadow-map bias/PCF and prefiltered-IBL approximation errors are checked separately by Metal-vs-Vulkan parity and shadow/energy sanity tests).

### I5. Three-Role Trust Isolation, Transactional Spend Control & Coarse-Hash/Pixel-Compare Conditioning

- **`[binding — protects secrets, prevents duplicate/unbounded API spend, and isolates untrusted Typst/Python faults]`** Execution separates cleanly into **three trust roles**:
  1. **Untrusted Python Scene Builder (CPU-only, zero GPU, zero provider secrets):** Plain `python3` executing Approach D scripts, querying cached in-daemon intrinsic geometry over local IPC, emitting the whole compact Composition IR with stable semantic IDs and Python `file:line` provenance (no IR-diff sessions or forked Python zygote required in Phase 1).
  2. **Daemon Trust Domain (`palladiond` + daemon-owned `palladion-typeset-helper`):**
     - `palladiond` is a **crash-only local Unix-socket daemon with a serialized FIFO job queue** (auto-restarted cleanly by CLI on GPU/driver fault, preserving on-disk BLAKE3 and Slang caches; no gRPC, multi-tenant VRAM quotas, or in-process device-loss recovery in Phase 1). Resolves all file/asset paths strictly inside declared project and cache roots. Stateless Linux cluster sharding invokes `palladion render --worker --frame-range A:B scene.pldn` via CLI.
     - **`palladion-typeset-helper`** (isolated Rust worker process owned by `palladiond`, chosen from Day 1 because upstream Typst has no global step/time budget and declined cooperative cancellation in `typst/typst#9131` on 2026-12-03): embeds **`taffy` + `typst` + `mitex_parser` + `ttf_parser` + bundled exact-version Latin/Math/Mono/CJK fonts** together in ONE recyclable OS process bounded by `setrlimit`/memory cap and a daemon `SIGKILL` watchdog. Because `taffy` and `typst` share the helper process, `taffy` calls `typst` directly in Rust (zero cross-FFI re-entrant callbacks). External TeX/Tectonic is strictly an explicit `engine="tex"` opt-in.
  3. **Privileged `palladion-materializer` (isolated GenAI & speech broker):** Never executes agent Python. Owns provider credentials and splits state cleanly so fresh clones never orphan paid assets: **git-committed `palladion.lock.json` is the source of truth for approved asset bindings** (updated strictly by monotonic read-modify-write merge under an exclusive lock via temp-write + `fsync` + `rename`, never overwritten from an empty DB), while **machine-local SQLite WAL `palladion.budget.db` (`BEGIN IMMEDIATE`) is the source of truth for reserve-before-submit spend budgets, `idempotency_key`s, `UNKNOWN_PENDING_RECONCILE` no-resubmit state, and a crash-recovery journal (`completed_not_in_lock`)** automatically replayed/merged into `palladion.lock.json` on startup.
- **Coarse-Hash + Re-Render Pixel-Compare Conditioning Check (Advisory mechanism, strongly preferred):**
  - Lockfile stores explicit metadata (`prompt`, `model`, `seed`, `render_spec`)—**no `engine_version`** so Palladion upgrades never mark paid assets stale—plus a cheap **coarse input hash** and the **frozen conditioning blob**.
  - Prompt/model/seed changes flag `STALE_CONDITIONING` immediately. On a coarse-hash hit → instant reuse. On a coarse-hash miss → locally re-render only that conditioning frame (~5–30 ms) and compare against the frozen conditioning blob at a tight threshold (`max_abs_diff <= 1/255` and `PSNR >= 50 dB`): visually unchanged frames (unrelated off-time edits, Metal/Vulkan 1-LSB rounding, engine upgrades) auto-reuse; visibly changed frames (contributing neighbor keys, visible math branch flips) trigger `STALE_CONDITIONING` without silent re-spend.
- **Advisory typesetting provenance, media & linting details:**
  - **LaTeX AST Provenance (`mitex_parser`):** Because `SpanMode::Mapped` is a text-range mapper and Typst's `FractionItem`/`RadicalItem` assign the parent span to synthesized bars/radicals, our Rust emitter walks `mitex_parser::parse`'s `rowan::SyntaxNode` AST directly to emit Typst with explicit per-AST-node `RangeMapper` source spans, attributing synthesized fraction bars/radicals carrying the parent span to their enclosing operator AST node for structural tree-diff `MorphEquation`—with deterministic tie-breaking on repeated terms and first-class keyed many-to-one / one-to-many correspondence (`x + x → 2x`, `a(b + c) → ab + ac`).
  - **Phase-1 Media & Minimal Narration Mux:** Standard `libavcodec` with **hardware video encoders (`hevc_nvenc` / `hevc_videotoolbox`)** for fast studio throughput (~100–300 fps at 4K with ~0.08–1.3 ms staging transfer, avoiding brittle Phase-1 zero-copy `AVVkFrame`/`CVMetalTextureCache` driver plumbing; true zero-copy deferred to Phase 2 only if profiled as a bottleneck) plus software masters (`libx265`, `libsvtav1`, ProRes 4444 alpha, `FFV1`). Bounded Phase-1 narration mux runs once at final concat (stem offset, gain, fades, one EBU R128 loudness pass, priming compensation); `MediaNode` defines `cadence`, `color_match`, and `transition` conform policies.
  - **Two-Tier `scene.lint()` & Deterministic Layer-3 Sampling:** Layer-2 CPU swept-interval lint (using IR `SemanticRole` and relations, per-aspect safe frames, legibility, reading-time, pops, never-visible, `PROPERTY_CONFLICT`, `DISPLAY_BEHIND_TRANSMISSIVE`, `STALE_CONDITIONING`, `SPEECH_REQUEST_DRIFT`, `RUNTIME_INPUT_IN_BAKED_SINK`, STN slack, zoom-exceeds-opaque-sample-density) + Layer-3 per-entity visual lint (WCAG contrast, 3D focal occlusion, flicker) sampled at `640×360` on a deterministic IR-driven schedule: settled key-pose midpoints (skipping low-alpha mid-fade frames), 3-frame transition-boundary brackets `[t-1, t, t+1]`, and Layer-2-flagged intervals (plus uniform `0.5 s` stride under `--strict`, logging sampled timestamps in JSON), every finding returning stable `entity_id`, Python `file:line`, **measured value vs. threshold, aggregated affected time range `[t_start, t_end]`, and optional evidence crop PNGs**. Untrusted C++ input boundaries in `palladiond` (IPC framing, FlatBuffers `Verify*`, `ExprIR` validator, SVG/glTF/`.pldn` parsers) are guarded by ASan/UBSan and bounded libFuzzer regression gates.

### I6. Core C++23 Stack & Tiered Native RHI (Vulkan 1.3/1.4 & Metal 4, No DX12; WebGPU-Expressible Tier 0/1)

- **`[binding — establishes native stack, platform scope, and Phase-5 third-RHI Web portability]`**
  - **Core native language:** C++23 across IR, evaluator, curve kernel, rendering, solvers, RHI, and zero-FFI ASWF/VFX libraries (OpenColorIO, OpenUSD, OpenVDB, OpenSubdiv, MaterialX, Manifold, Jolt, OIDN, OptiX, FFmpeg), paired with the isolated Rust `palladion-typeset-helper`.
  - **Platforms:** Native **Linux Vulkan 1.3/1.4** and **macOS Apple Silicon Metal 4** (verified `Metal4=true`, `Raytracing=true`, `Apple9=false` on local Apple M1 Max). DirectX 12 is permanently excluded.
  - **WebGPU-Expressible Tier 0/1 vs. Uncompromised Tier 1.5+:** Tier 0/1 shaders strictly target **standard WGSL core limits with zero optional WebGPU extensions** (`<= 4 ParameterBlock`s mapping to Vulkan Descriptor Sets, Metal 4 `MTL4ArgumentTable`, and WebGPU `@group(0..3)`; `StructuredBuffer`/`ByteAddressBuffer`; `WTexture2D`; 32-bit int `Atomic` only; explicit instance base offset; `rgba16float`/compute-storage accumulators), verified in Phase 1 CI by `slangc -target wgsl` + `tint`/`naga` so Phase 5 Web is a **third thin RHI backend (`cpp/rhi/webgpu/`)** running the exact shared Tier 0/1 renderer over closed `ScenePackage`s (with AOT-compiled WGSL + compact baked OCIO LUTs, bounded preview peeling, and WebCodecs media import). *"Zero WebGPU compromises"* applies strictly to **Tier 1.5+** (hardware `RayQuery`, acceleration structures, unbounded `DescriptorHandle<T>`, `VK_EXT_descriptor_heap`, GPU compute solvers, zero-copy codecs).
  - **Single-Source Slang with Experimental-Target Mitigation:** Slang (`libslang`) compiles to SPIR-V 1.6 (Khronos `supported`) and MSL / WGSL (currently labeled `experimental` upstream), with per-target Slang reflection, zero GPU `f64`, and `[ForceUnroll]`. **`Slang → SPIR-V (supported) → SPIRV-Cross (MSL) / Naga (WGSL)`** is the designated zero-rewrite fallback compiler path if Slang's direct experimental MSL or WGSL codegen hits compiler bugs on Tier 0/1 shaders. For Phase 2 `RayQuery`, if `P1.S5` shows Slang's Metal `RayQuery` fails intersection correctness, a narrow native MSL ray-intersection leaf (strictly BVH traversal returning `HitInfo`, zero shading logic) is pre-authorized.

### Delegated Empirical Unknowns (Assigned to Phase 1 Wave-0 Spikes)

| Unknown | Assigned Spike | Question Answered |
|---|---|---|
| U1 | `P1.S1` | Lean `ExprIR` tracing (`__array_ufunc__` + explicit `__array_function__` allowlist + selective float-escape on `Time`/`RuntimeInput`/placed-bounds/cold-TeX vs. allowed `Constant` intrinsic IPC query) and IR-level forward-mode AD accuracy (`<1e-6` vs. finite differences). |
| U2 | `P1.S2` | C++23 SIMD Sparse-Strips (analytic + per-sample bitmask width vs. single-pixel linear error floor) 4K throughput/VRAM (`<40 ms`, `<1.5 GB`, `PSNR >= 48 dB` on abutting SVG edges against 256-sample `(0,8,2)`-net Sobol/CMJ oracle); HDR moving-highlight no-overlay (`TM(mean L)`) + swapped-background `(White,Black)→0.50` / `(Black,White)→1.00` selective static-3D caching; 4× MSAA + `SV_SampleIndex` 12-layer exact alpha-OIT master peeling (including `(depth, draw_id)` coplanar tie-breaking and matched 2D/3D sample positions on coincident edges) + motion/small-CoC adaptive `N(frame)` + two-layer HDR gather bokeh DoF; and **ordinary Metal 4 raster/compute + WGSL Slang codegen** (testing direct MSL/WGSL vs. `SPIRV-Cross`/`Naga` backup). |
| U3 | `P1.S3` | Recyclable `palladion-typeset-helper` process (`taffy` + `typst` + `mitex_parser` AST→Typst emitter attributing fraction bars/radicals via parent spans across 20 `amsmath` equations plus repeated-term, reordered, and many-to-one/one-to-many morphs (`x + x → 2x`, `a(b + c) → ab + ac`), direct in-helper Rust `taffy`↔`typst` measurement, OS `setrlimit` + `SIGKILL` watchdog recovery across panic/hang/OOM followed by healthy job) + public-domain Slug in Slang on Metal 4, Vulkan, and `slangc -target wgsl` (`SPIRV-Cross`/`Naga` backup if needed). |
| U4 | `P1.S4` | Exact integer-feasible convex STN + half-open `[start, end)` clips + `from_current()` (`AMBIGUOUS_PREDECESSOR`), full Python → FlatBuffers (`ForceDefaults(true)`) → C++ → `.pldn` → reload `-0.0` preservation, coarse-hash + re-render pixel-compare (`max_abs <= 1/255`, `PSNR >= 50 dB`) conditioning check on paired visible-change (neighbor key, `1e-8`→`2e-8`, `-0.0`→`+0.0`) vs. invisible-change (disjoint same-track key, Metal/Vulkan 1-LSB) cases, and 240 Hz cubic-interpolated baked `StatefulDomain` raw parity across shuffled random-access frames, cold caches, and arbitrary shard boundaries on one pinned host. |
| U5 | `P1.S5` | *(Early Phase-2 gate, non-blocking for Phase 1)* On-device M1 Max Metal 4 + Linux Vulkan Slang inline `RayQuery` exact hit/miss + distance (`1e-5`) + ID correctness and fixed 1080p 50k-triangle 1/4-SPP benchmark, determining pure Slang `RayQuery` vs. narrow native MSL ray-intersection leaf for `P2`. |

---

## Children

Per the Frontier rule, this root spec divides one level into the five Phases (`P1`–`P5`). `P1` is at the active execution frontier (`docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`); `P2`–`P5` remain coarse (`decomposing` at dispatch) while inheriting the architecture above.

### P1: Phase 1 — Studio Visual Core — `decomposing`

- **Purpose:** Deliver Palladion's complete Phase 1 production engine—capable of taking an AI-authored declarative Python script combining narrated `GenSpeech` cues, Manim math visualizations, Kurzgesagt-style 2D illustration/SVG/charts/2D-rigs, Tier-1 Forward PBR 3D with orthogonal 2D-in-3D, and Procedural→Generative conditioned Seedance/ImageGen cuts, iterating in `<= 1.0 s` warm lint+contact-sheet loops, and outputting 4K60 narrated MP4s on macOS Apple Silicon (Metal 4) and Linux GPU servers (Vulkan 1.3/1.4).
- **Acceptance:** Closed by the Phase 1 Composite Spec's Parent-Level Acceptance (`A1`–`A5`) and formal promotion of validated cross-phase contracts (`X1`–`X6`) at Phase 1 Recomposition.
- **Edges:** `blocked-by: —`; `blocks: P2, P5`.
- **Contracts:** Establishes and freezes `X1`–`X6` at Phase 1 close.
- **Design inheritance:** `I1`–`I6` (all `[binding]` clauses apply; Phase 2–5 IR slots remain reserved).
- **Required:** required for parent acceptance.
- **Status:** `in-flight` (decomposed in `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`).

### P2: Phase 2 — Cinematic 3D, Full Audio & Bidirectional GenAI — `decomposing`

- **Purpose:** Add Tier-1.5 hybrid RT + Tier-2 Wavefront Compute Path Tracing (portable Slang inline `RayQuery` or `P1.S5`'s narrow MSL intersection leaf, MaterialX 1.39+ Slang OpenPBR/VDF codegen, volumetrics, SSS, OIDN/OptiX/MetalFX denoising), VFX asset & procedural modeling pipelines (OpenUSD, Alembic, OpenVDB, 3DGS import, OpenSubdiv, bevel, watertight Manifold CSG booleans, instancing, 3D skeletal/IK/blendshape rigging), full native Audio Engine (DSP mixing, music/SFX, ducking, multi-track sync), post-AI perception passes (SAM2/RVM alpha matting, monocular depth maps, 24→60 fps optical-flow retiming), and optional zero-copy hardware video I/O (`AVVulkanFramesContext`/`CVMetalTextureCache`) if profiling justifies it.
- **Acceptance:** Coarse (refined at P2 dispatch): an AI-authored cinematic 3D + narrated + bidirectionally conditioned Seedance scene renders cleanly in Tier-2 path tracing (with denoised volumetrics/SSS/refraction and crisp `PlanarInWorld` Slug math) and mixes multi-track voiceover/music/SFX natively without breaking Phase 1 `ScenePackage`s.
- **Edges:** `blocked-by: P1, P1.S5`; `blocks: P3`.
- **Contracts:** Consumes frozen `X1`–`X6` from `P1`.
- **Design inheritance:** `I1`–`I6`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (deliberately late — blocked-by P1)`.

### P3: Phase 3 — Unified Physics & Continuum Solvers — `decomposing`

- **Purpose:** Populate `StatefulDomain` with Blender-class physics (CPU deterministic Jolt rigid bodies + GPU compute XPBD cloth, FLIP/grid fluids & smoke, hair/particles) and mathematical/scientific continuum & high-cardinality systems (PDE/field solvers, vector-field advection, reaction-diffusion, N-body, ultra-high-density particle and 3D graph simulations), all fixed-`dt_sim` baked with continuous cubic/Hermite interpolants.
- **Acceptance:** Coarse (refined at P3 dispatch): deterministic rigid-body, fluid/smoke, PDE field, and $10^6$-particle/graph scenes bake into closed `ScenePackage`s with bit-exact same-host raw shard boundaries and render seamlessly through Tier 1 and Tier 2.
- **Edges:** `blocked-by: P2`; `blocks: P4`.
- **Contracts:** Consumes `X1`–`X6`.
- **Design inheritance:** `I2, I3, I4, I6`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (deliberately late — blocked-by P2)`.

### P4: Phase 4 — "Beyond Blender" Frontier Geometry & Non-Linear Optics — `decomposing`

- **Purpose:** Unlock direct implicit/SDF/algebraic/4D-sliced surface rendering (Hopf fibration, topology morphs, complex Riemann surfaces via `ExprIR` forward-mode AD normals), programmable non-linear geodesic ray transport (curved spacetime/relativity, $\mathbb{H}^3$/$S^3$ non-Euclidean spaces, graded-index optics via `SpaceDescriptor`), and spectral/caustic light transport (photon mapping / manifold next-event estimation).
- **Acceptance:** Coarse (refined at P4 dispatch): an AI-authored scene renders a 4D-sliced Hopf fibration / implicit SDF with exact `ExprIR` AD normals, a curved-ray gravitational-lensing or hyperbolic $\mathbb{H}^3$ scene, and a dispersive spectral caustic scene through the unified `RenderDelegate` architecture without breaking existing Tier 1/2 scenes.
- **Edges:** `blocked-by: P3`; `blocks: —`.
- **Contracts:** Consumes `X1`–`X6`.
- **Design inheritance:** `I2, I3, I4, I6`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (deliberately late — blocked-by P3)`.

### P5: Phase 5 — Client-Side Web (3rd Thin WebGPU RHI) & Optional Light Viewer — `decomposing`

- **Purpose:** Deliver a **third thin RHI backend (`cpp/rhi/webgpu/`)** running Palladion's exact shared Tier-0/1 renderer in WASM+WebGPU browsers directly from closed `ScenePackage` bundles with live `RuntimeInput` interactivity—using AOT-compiled WGSL shaders (including `ExprIR`), compact baked OCIO 3D LUTs (~200 KB), bounded preview peeling (avoiding async `mapAsync` stalls), and WebCodecs behind the media-import seam—while keeping Tier 1.5+ completely uncompromised; plus an optional lightweight native Vulkan/Metal scrubbable preview window.
- **Acceptance:** Coarse (refined at P5 dispatch): a closed web-exported Phase-1 `ScenePackage` (AOT WGSL + baked OCIO LUTs + `RuntimeInput` sliders) executes through the shared Tier-0/1 renderer over `cpp/rhi/webgpu/` at 60 fps in a WebGPU browser with zero scene-script changes and zero native regression.
- **Edges:** `blocked-by: P1` (parallelizable with `P2`–`P4` once `P1` freezes `X1`–`X6`); `blocks: —`.
- **Contracts:** Consumes `X1`–`X6`.
- **Design inheritance:** `I1, I2, I4, I6`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (deliberately late — blocked-by P1)`.

---

## Cross-Child Contracts (Frozen at Phase 1 Close)

During Phase 1, internal wire shapes and module headers evolve flexibly through Phase 1's Interface Ledger under invariants `I1`–`I6`. At **Phase 1 Recomposition**, the six validated contracts below freeze as permanent cross-phase canon for `P2`–`P5`:

- **X1 — Closed `ScenePackage` & `ExprIR` Contract (`I1`, `I2`):** Post-materialization Python-free bundle, 3 binding times with transitive `{has_runtime_input, has_time}` sink rules, `ExprIR` + IR-level forward-mode AD, and reserved Phase 2–5 geometry/audio/solver slots.
- **X2 — Three-Role Trust & Transactional Materializer Contract (`I5`):** Untrusted Python builder vs. jailed daemon trust domain (`palladiond` + recyclable `palladion-typeset-helper`, ASan/UBSan + fuzz-guarded untrusted parsers) vs. privileged `palladion-materializer` (committed `palladion.lock.json` monotonic binding truth + machine-local `palladion.budget.db` SQLite WAL spend/crash-journal truth, `UNKNOWN_PENDING_RECONCILE`, Pass-2 `SPEECH_REQUEST_DRIFT`).
- **X3 — Coordinates, Pure Flicks, Convex STN & Property Track Semantics (`I3`):** Right-handed Z-up meters, integer Flicks, exact integer-feasible convex STN, half-open `[start, end)` clips, `from_current()` (`AMBIGUOUS_PREDECESSOR`), `PROPERTY_CONFLICT`, and cubic/Hermite baked `StatefulDomain` tracks.
- **X4 — Evaluation & Per-Entity Diagnostic `RenderDelegate` Contract (`I3`, `I4`):** View-independent `EvaluatedScene(t)` + shutter-interval `FrameSnapshot([t_open, t_close])` with selective uniform-tile static-3D caching; every `RenderDelegate` emits final color plus `EntityID`, pre-overlay `BackdropRadiance`, per-entity visibility counters (`visible_cov[id]`, depth-off `projected_cov[id]`), and scissored per-entity backdrop queries.
- **X5 — Orthogonal 2D-in-3D, Dual-Domain OCIO & Correlated Uncovered-HDR Contract (`I4`):** Embedding × Radiometric Domain with `DISPLAY_BEHIND_TRANSMISSIVE`, built-in ACES 2.1 + bundled AgX OCIO configs (PQ 203-nit graphics-white), exact unbounded alpha-OIT master depth peeling with `(depth, draw_id)` equal-depth tie-breaking, shared 2D/3D sample positions on coincident edges, and `mean(O) + W_bg * TM(L_uncovered)`.
- **X6 — Tiered RHI & Slang Compilation Contract (`I6`):** Linux Vulkan 1.3/1.4 + macOS Metal 4 (no DX12) + Phase 5 3rd thin WebGPU RHI; WebGPU-expressible Tier 0/1 subset (standard WGSL core limits, `<= 4 ParameterBlock`s, validated in CI); uncompromised Tier 1.5+; per-target Slang reflection + `SPIRV-Cross`/`Naga` backup path + narrow `P1.S5` MSL ray-intersection leaf exception.

## Ordering & Dependency Map

```
[P1: Studio Visual Core] ──(P1.S5 early non-blocking spike)──┐
   │  (freezes X1–X6 at P1 close)                            ▼
   ├──► [P2: Cinematic 3D, Full Audio & Bidirectional GenAI] ──► [P3: Physics & Continuum] ──► [P4: Frontier Optics]
   │
   └──► [P5: Client-Side Web (3rd Thin WebGPU RHI) & Light Viewer]   (parallelizable with P2–P4 after P1 closes)
```

## Verification

- **Root & Phase Composite Specs:** Self-review + independent technical review via `doperpowers:adversarial-reviewer` before human gate approval.
- **Leaf Child Plans:** Independent buildability review via `doperpowers:adversarial-reviewer` per `doperpowers:execspec` Step 3.
- **Leaf Child Branches:** Whole-branch `doperpowers:review-code` at `high` rung for core IR/RHI/color/security/materializer children (`P1.C1`, `P1.C4`, `P1.C5`) and `medium` rung for higher-level 2D/math/linter children (`P1.C2`, `P1.C3`, `P1.C6`).
- **Phase Recomposition:** Each Phase closes via a **Scale Review** against its Parent-Level Acceptance package and lineage verification of every child's `parent-pin`.

## Risks & Mitigations

| Risk | Mitigation |
|---|---|
| Slang's `experimental` Metal or WGSL target hits compiler bugs on Tier 0/1 shaders | Test ordinary Metal raster/compute + WGSL explicitly in `P1.S2`/`P1.S3`; fall back cleanly to `Slang → SPIR-V (supported) → SPIRV-Cross (MSL) / Naga (WGSL)` without rewriting shaders. |
| Typst lacks global step/time budgets and cooperative cancellation (`typst#9131`) | Host `taffy` + `typst` + `mitex_parser` inside recyclable `palladion-typeset-helper` from Day 1 with OS `setrlimit` and daemon `SIGKILL` watchdog (`I5`). |
| `S2` finds 4K Sparse Strips (`>40 ms` / `>1.5 GB`) or exact peeling violates bounds | Reopen Tier-0/1 rendering architecture before scaling Wave 2 rather than relaxing oracle quality bounds; trigger Dual Depth Peeling if dynamic translucent peeling dominates. |
| Slang Metal `RayQuery` immaturity blocks Phase 2 path tracing on Apple Silicon | Tier 1 does not use `RayQuery`; non-blocking spike `P1.S5` tests exact hit/miss/distance correctness on M1 Max and authorizes `X6`'s narrow native MSL ray-intersection leaf if needed. |
| Duplicate, lost, or fresh-clone-orphaned paid GenAI bindings | Hard 3-trust-role isolation + committed `palladion.lock.json` monotonic binding truth + machine-local SQLite WAL `palladion.budget.db` spend/crash-journal replayed on startup + `UNKNOWN_PENDING_RECONCILE` (`I5`). |

## Deferred / Out of Scope

**Deferred (owned by future phases or backlog):**
- Tier-1.5/2 Hardware Path Tracing, MaterialX node graphs, OpenUSD/Alembic/OpenVDB/3DGS import, OpenSubdiv, Manifold CSG, 3D skeletal rigging, full Audio DSP/SFX/ducking/scrubbing, post-AI perception passes (matting, monocular depth, optical-flow retiming), and optional zero-copy GPU video I/O (`AVVulkanFramesContext`/`CVMetalTextureCache`) if profiled → `P2`.
- Jolt rigid bodies, GPU cloth/fluid/smoke/hair physics, and scientific PDE/high-cardinality particle & graph solvers → `P3`.
- Direct implicit/SDF/4D-sliced geometry, non-linear geodesic ray transport, and spectral/caustic integrators → `P4`.
- Phase 5 third thin WebGPU RHI backend (`cpp/rhi/webgpu/`, Emscripten WASM player, AOT WGSL + compact OCIO LUT web `ScenePackage` export, WebCodecs adapter) and optional lightweight native scrubbable preview window → `P5`.
- Incremental IR-diff sessions / sub-100 ms live reload (not needed for multi-second LLM turns in Phase 1; add only if interactive human editing in Phase 5 demands it) and syntax-highlighted code-diff widgets → backlog.

**Explicitly Out of Scope (Standing Exclusions):**
- DirectX 12 / Windows desktop backend (`I6`).
- Drop-in Manim CE `.points` NumPy emulation or mutable global `Scene` runtime (`I1`).
- Full interactive GUI video editor.
- `wgpu` as native RHI abstraction (`I6`).
- Silent fallback to external TeX/Tectonic (`I5`).
- Cross-architecture CPU bit-exactness / `CORE-MATH` Rust interposition (`I3`).

## Tracking Map

> **Approved design baseline commit:** pending human gate approval of the streamlined cut.

| Child | Artifact | Status | Closing Evidence |
|---|---|---|---|
| `P1` | `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md` | `in-flight` (streamlined; awaiting human gate) | — |
| `P2` | *(decomposing run at dispatch)* | `not-dispatched (deliberately late — blocked-by P1, P1.S5)` | — |
| `P3` | *(decomposing run at dispatch)* | `not-dispatched (deliberately late — blocked-by P2)` | — |
| `P4` | *(decomposing run at dispatch)* | `not-dispatched (deliberately late — blocked-by P3)` | — |
| `P5` | *(decomposing run at dispatch)* | `not-dispatched (deliberately late — blocked-by P1)` | — |

## Outcomes & Retrospective

Pending — written when the program closes after Phase 1–5 recomposition verification.
