# Palladion — Unified 2D/3D/Math/GenAI Animation Engine (2026-12-05)

> **Parent:** root — the project's standing purpose (`CLAUDE.md`). **Level name:** Program Root (Phases 1–5). Children dispatch per their grain hint, each carrying its section as its spec; each child's artifact (brief, plan, ledger, findings, PR, ticket, or composite spec) opens by citing this document (path + child id + parent pin). This document is the approved brainstorming design extended in place with the Phase 1–5 roadmap topology.

## Purpose

Palladion is an **automated AI-studio rendering and compositing backend** authored primarily by AI coding agents. From declarative Python scripts, agents can produce complete, broadcast-ready educational and visual videos that blend **3Blue1Brown-class mathematics**, **Kurzgesagt-class animated 2D illustration**, **Blender-class and beyond-Blender cinematic 3D**, and **conditioned generative AI video and image cuts** (such as Seedance and image-generation models), synchronized to narration and verified programmatically before final rendering.

After Palladion is built, an automated studio pipeline can write a single Python scene script, run sub-100 ms headless spatial and visual linting plus contact-sheet inspection in a tight self-correction loop, materialize conditioned AI assets under explicit budget and lockfile control, and render deterministic 4K60 narrated videos across local Apple Silicon Macs and headless Linux GPU render clusters—while keeping the exact same scene representation portable to client-side interactive browser explainers in Phase 5.

**Terms of art used in this spec:**
- **Composition IR (`palladion::ir`):** The immutable, strongly typed intermediate representation of a video's tracks, clips, nodes, symbolic cues, materials, and math expressions.
- **`ExprIR`:** The pure, typed mathematical expression DAG embedded inside Composition IR, supporting IR-level forward-mode automatic differentiation and lowering to CPU SIMD, Slang shaders, and Phase 5 WGSL.
- **Active-at-`t` Canonical Input Slice:** The pruned canonical IR subgraph containing only the nodes, tracks, cameras, materials, assets, and resolved integer-Flicks instant active at conditioning time `t`, plus render spec and engine version—used to compute cross-architecture-invariant GenAI conditioning hashes without evaluating floating-point transcendentals.
- **`EvaluatedScene`:** Resolution- and view-independent evaluation of a Composition IR at an exact timestamp in FP64 world coordinates; authoritative input to Layer-2 CPU linting and `FrameSnapshot` realization.
- **`FrameSnapshot`:** View-realized, shutter-interval (`[t_open, t_close]`) render payload consumed by every `RenderDelegate`.
- **`RenderDelegate`:** A pluggable rendering backend consuming `FrameSnapshot` and emitting pixels plus `EntityID` and `VisibleCoverage` diagnostic passes (AOVs).
- **`palladiond`:** The warm native C++23 daemon owning `palladion_rs` (typesetting + CSS box layout), `ExprIR` evaluation, spatial linting, the Vulkan/Metal GPU device, compiled shader pipelines, and content-addressed resource caches.
- **`palladion-materializer`:** The separate privileged asset broker holding external provider secrets and spend budgets; never executes untrusted agent Python.
- **`ScenePackage`:** A closed, 100% Python-free, post-materialization bundle of canonical Composition IR, baked STN/layout/`StatefulDomain` tracks, locked asset blob references, and typed `RuntimeInput` slots ready for local rendering, distributed Linux GPU sharding, or Phase 5 WASM playback.

## Parent-Level Acceptance

Closing the five-phase Palladion program as a whole requires demonstrating all of the following end-to-end on both macOS Apple Silicon (Metal 4) and Linux GPU servers (Vulkan 1.3/1.4):

1. **Unified Studio Showcase:** An AI-authored declarative Python script combining (a) narrated `GenSpeech`-driven timing, (b) `MathTex` structural equation morphing and FP64 deep-zoom `NumberPlane`, (c) Kurzgesagt-styled 2D rigged illustration, SVG artwork, and animated data charts, (d) Tier-1 Forward PBR and Tier-2 hardware path-traced 3D with OpenPBR/MaterialX, OpenUSD/OpenVDB assets, and unified GPU/CPU physics + PDE continuum simulation, (e) a Phase-4 implicit/4D-sliced or non-linear-ray scientific shot, and (f) a bidirectionally conditioned Seedance video cut with post-AI matting/depth/retiming compiles to a closed `ScenePackage`, passes two-tier `scene.lint()` with zero errors, and renders a deterministic 4K60 narrated video whose sharded Linux multi-GPU render matches a monolithic Linux render bit-for-bit at shard boundaries.
2. **Cross-Backend Visual Correctness & Determinism:** Canonical correctness suites covering analytic/per-sample 2D coverage, orthogonal 2D-in-3D embedding, dual-domain OpenColorIO (AgX vs. display-referred exact hex), reversed-Z depth peeling, and path-traced energy/exposure parity pass against the 16×16 supersampled CPU ground-truth oracle within documented linear and perceptual tolerances on both Metal 4 and Vulkan; Active-at-`t` conditioning hashes match bit-for-bit across macOS arm64 and Linux x86-64; and `EvaluatedScene` coordinates agree across architectures within `1e-9` FP64 tolerance with no threshold flips.
3. **Interactive Client-Side Web Portability:** A closed `ScenePackage` containing Tier-0/1 2D math, Kurzgesagt graphics, and PBR 3D driven by `RuntimeInput` sliders renders interactively in a WebGPU browser via the Phase 5 WASM+WebGPU `RenderDelegate` without modifying the scene script or degrading native Vulkan/Metal performance.

*(Each Phase child P1–P5 declares its own standalone Parent-Level Acceptance so Phase 1 ships as a complete, production-usable studio engine long before Phases 2–5 land.)*

## Design

Authority grades follow the Derivation Contract: decisions tagged **`[binding — <joint-view reason>]`** are settled across child boundaries and never re-litigated locally; unmarked prose is advisory inheritance a child may overturn with evidence.

### D1. Authoring Surface — Approach D (AI-Native Core + Native Manim Math Vocabulary)

- **`[binding — governs every authoring module, IR emitter, and agent diagnostic across Phases 1–5]`** Palladion exposes **one unified, declarative, strongly typed Python authoring API** (`palladion`) across 2D, 3D, Math, Symbolic Cues, GenAI, and Narration, with Manim's high-leverage math vocabulary (`Axes`, `NumberPlane`, `MathTex`, `ParametricCurve`, `ParametricSurface`, `RiemannRectangles`, `VectorField`, `MatrixTransform`, `Brace`, `Graph`, smooth morphs) built directly on the clean Composition IR—and **zero** Manim Community Edition `.points` NumPy array emulation or mutable global `Scene` state.
  - *Why:* Two alternatives were weighed and rejected: (a) *Near drop-in Manim CE compatibility* forces single-threaded sequential Python execution from $t=0$ whenever mutable `.points` or arbitrary updaters appear, killing distributed Linux GPU sharding and instant seeking while propagating CE's top LLM failure modes (`Transform` vs. `ReplacementTransform`, raw substring `MathTex` slicing, brittle coordinate shifts); (b) *Idiomatic Manim dialect alongside a separate composition API* forces AI agents to juggle two conflicting mental models in one video. Because AI agents are primary authors and receive typed stubs, concise docs, examples, and automated lint feedback, one orthogonal declarative core with Manim's math nouns yields maximum parallelism and higher first-pass reliability.
- **`[binding — prevents silent static-plot bugs while preserving natural Python idioms on static geometry]`** **Selective float/bool escape rule:**
  - Concrete Python `float`/`bool` reads are **permitted on `Constant` expressions and intrinsic static geometry queries** (`eq.intrinsic_width` of a standalone constant `MathTex`, `circle.radius`, build-time script parameters like `locale` or `theme`), resolved immediately via fast cached IPC to `palladiond` so concrete literals emit directly into the closed IR.
  - Concrete `float`/`bool` reads are **forbidden (`__float__`/`__bool__` raise a diagnostic naming the reactive fix such as `p.where(...)` or reactive anchors) on:** (1) `Time`-varying values, (2) `RuntimeInput`-varying values, (3) container-placed bounds (`node.placed_bounds`) inside unfinished Flexbox/Grid containers before layout solves, and (4) unmaterialized `GenSpeech` cue durations (`CueExpr`).
  - *Why:* Banning float-escape on `Constant` values forces awkward boilerplate for common patterns like `if eq.intrinsic_width > 6.0:` without adding safety, because constant literals leave the IR 100% closed. Restricting the ban to `Time`, `RuntimeInput`, unresolved container placements, and unmaterialized cues catches every real silent-staleness bug while keeping Python natural for AI agents.
- **`[binding — keeps sequential math scripts ergonomic without reintroducing imperative global state]`** A declarative **`Sequential` / `beat()` helper** is a first-class idiom inside Approach D: it chains clips via STN constraints, defines canonical layout key poses at beat boundaries, and maps accidental legacy Manim calls (`self.play`, `.points`, `get_value()`) to clear did-you-mean errors. Agent documentation and canonical examples lead with this idiom.

### D2. Core Native Language Stack & Isolated Rust Crate

- **`[binding — determines FFI boundaries, build graph, memory ownership, and ASWF/VFX library integration across Phases 1–5]`** The core native engine is **C++23** across Composition IR, `ExprIR` evaluator, CPU curve kernel, procedural geometry/modifiers, deterministic solver graph, Render Graph, native Vulkan 1.3/1.4 & Metal 4 RHI, Slang shader pipeline, and zero-FFI VFX libraries (OpenColorIO, OpenUSD, OpenVDB, OpenSubdiv, MaterialX, Manifold CSG, Jolt Physics, OIDN, OptiX, FFmpeg).
  - *Why:* Almost the entire Blender-class 3D/VFX/codec stack is native C/C++. Splitting IR in Rust and geometry/VFX in C++23 would force live 3D geometry and spatial-lint queries across a permanent FFI serialization wall once Phase 2–3 modifiers, rigging, and solvers land; pure Rust would require maintaining 10+ complex C++ object-graph FFI bridges.
- **`[binding — fixes the narrow stateless C-ABI boundary for typesetting and CSS box layout]`** A single isolated Rust C-ABI static library (**`palladion_rs`**) embeds **`typst` + `mitex` + `ttf_parser`** (LaTeX math and rich multilingual/CJK typesetting) AND **`taffy`** (spec-compliant CSS Block, Flexbox, and CSS Grid with named areas).
  - *Why:* Primary-source verification showed Meta's C++ Yoga does not ship CSS Grid (PRs remain open) and defaults `flex-shrink: 0` (contradicting CSS-trained AI agent priors). `taffy` exposes a stateless low-level API over a caller-owned tree, compiles cleanly to Phase 5 WASM, and sits behind the exact same narrow C-ABI boundary as `typst`. The C-ABI measure callback must be re-entrant (`taffy` → C++ → `typst`), and every Rust FFI entry point is guarded by `std::panic::catch_unwind`, strict execution-step/memory timeouts (guarding Typst recursion), and periodic `typst::comemo::evict(...)`.

### D3. Three-Role Process Topology, Security & Agent Latency

- **`[binding — enforces security isolation, fork safety, crash containment, and single ownership of GPU/caches across all phases]`** Execution separates strictly into three processes:
  1. **Sandboxed Python Scene Builder** (CPU-only, zero GPU device, zero provider secrets): runs agent-authored Python scripts using lightweight `palladion` IR-builder bindings, queries cached static intrinsic geometry from `palladiond` over local Unix IPC, and emits Unmaterialized Composition IR + incremental **IR-diff patches**. Every IR node carries a **stable semantic/structural ID** and captured Python `file:line` callsite metadata (never fragile creation-order indices). An optional warm preloaded Python worker pool eliminates cold ~100–225 ms Python/NumPy import cost; on macOS arm64, pre-forked zygotes must **never execute BLAS/Accelerate compute before `fork()`** (Accelerate is fork-unsafe once initialized; verified in CI).
  2. **`palladiond`** (warm native C++23 daemon): sole owner of `palladion_rs` (`typst`/`mitex`/`taffy`), evaluator, spatial linter, Vulkan/Metal GPU device, Slang pipeline cache, OCIO LUTs, and BLAKE3 resource LRU cache. Resolves all asset paths strictly inside declared project/cache roots (preventing untrusted IR from reading arbitrary host files). Enforces per-job VRAM quotas, wall-clock timeouts, cancellation tokens, and GPU device-loss recovery across concurrent agent jobs. Runs identically in stateless/warm Linux GPU cluster worker mode consuming closed `ScenePackage` blobs (`--frame-range start:end`).
  3. **`palladion-materializer`** (isolated GenAI & speech broker): holds provider API secrets and explicit dollar/call spend budgets; **never** executes untrusted agent Python. Reads declarative asset requests from serialized IR + `palladion.lock.json`, invokes `palladiond` for conditioning renders, calls external provider APIs, and writes immutable BLAKE3 blobs + updated lockfiles.
- **Daemon-to-Sandbox Opaque Callable Protocol:** When an agent explicitly calls un-traceable Python/SciPy math, `palladiond` (after STN, layout, and camera determine the sampling plan) issues a bounded-timeout sampling RPC back to the sandboxed Python worker—never inside `palladiond` or `palladion-materializer`. Opaque callables are forbidden from depending on `RuntimeInput`, are never cached across runs without an explicit user cache key, and emit a lint warning when camera zoom exceeds sample density.

### D4. Closed IR, 3 Binding Times, `ExprIR` & Acyclic Generalized Materialization

- **`[binding — makes ScenePackage 100% Python-free across Linux shards and Phase 5 interactive web while keeping build-time scripting ergonomic]`** Every IR node carries one of **three explicit binding times**: `Constant` < `RuntimeInput` (Phase 5 interactive browser sliders) < `Time`.
  - Build-time parameters such as `--locale`, `--theme`, and resolved narration cue timestamps from `palladion.lock.json` are NOT a fourth IR binding-time tier—changing them simply re-runs the fast (`<50 ms`) warm Python builder, so scripts can branch imperatively on theme/locale and query concrete intrinsic geometry while emitting a clean closed IR.
  - A static IR check forbids `RuntimeInput` from feeding baked `StatefulDomain`s, opaque Python callables, or GenAI nodes (emitting a named diagnostic).
- **`[binding — unifies live math plots, parametric surfaces, Phase 4 SDFs/autodiff, and Phase 5 WGSL]`** **`ExprIR`** is a pure typed DAG (scalars, vectors, matrices, complex numbers, trig/math, conditionals, bounded loops) lowering to deterministic CPU SIMD, Slang shaders, and Phase 5 WGSL.
  - Python `Expr` handles implement arithmetic, `__array_ufunc__`, and an explicit `__array_function__` allowlist (`where`, `dot`, `sum`, `clip`, `linalg.norm`, etc.).
  - **IR-Level Forward-Mode Automatic Differentiation:** Exact first-order forward-mode AD executes directly on `ExprIR` (guaranteeing one stable derivative definition across CPU, Slang, and WGSL instead of relying on Slang's "Experimental" autodiff).
  - **Authoritative CPU Evaluation:** CPU `ExprIR` evaluation is the single source of truth for anything entering `EvaluatedScene`, layout, or linting; GPU `ExprIR` evaluation never feeds back into scene topology.
- **`[binding — fixes acyclic build order and guarantees post-materialization closure]`** **Generalized Phase A Materialization** executes strictly in this acyclic order:
  1. Pass-1 IR build declares `GenSpeech` / `AudioStem` nodes (with symbolic `CueExpr` durations for proxy preview).
  2. Speech/narration materialization (`palladion-materializer` generates audio + word timestamps / forced-aligner fallback → writes locked cue manifest into `palladion.lock.json`).
  3. Pass-2 IR build (if speech cues changed) + STN Cue Solver & Key-Pose Layout resolution (baked into the `ScenePackage` as exact Flicks/transforms so downstream Linux shards never re-solve STN or layout).
  4. Opaque Python callables (sandbox RPC), explicit `engine="tex"` external TeX plugins, and fixed-`dt_sim` (240 Hz) `StatefulDomain` bakes (multi-bone FABRIK IK, arbitrary-target follow-through springs, Phase 3 physics/PDEs—keyed on the resolved cue timestamps and stored with continuous cubic/Hermite interpolants so arbitrary shutter times and 25/23.976 fps sample cleanly).
  5. Procedural→Generative conditioning renders (keyed on the Active-at-`t` Canonical Input Slice).
  6. `GenImage` / `GenVideo` materialization (actual clip durations never feed back upstream into cues already consumed by earlier steps; residuals are absorbed by `MediaNode` conform policy, and mismatches surface as a lint).
  - Post-materialization **`ScenePackage`** is 100% closed and Python-free, serialized to FlatBuffers for fast IPC/transfer and hashed over a **canonical versioned serializer** (BLAKE3, schema-version prefixed, because FlatBuffers wire bytes are non-canonical).
- **`[binding — reserves Day-1 IR extension slots for Phases 2–5 without premature implementation]`** Top-level IR explicitly defines records for `Composition`, `Track`, `Clip`, `Node2D`, `Node3D`, `MediaNode`, `AudioStemNode`, `Material`, `Light`, `Camera`, `StyleToken`, `ExprIR`, `RuntimeInputSlot`, `LayoutSpec`, `SemanticRole`, `StatefulDomain`, `SpaceDescriptor` (minimal `SpaceId` + transform handle defaulting to `Euclidean2D`/`Euclidean3D` until Phase 4), and tagged geometry variants (`AnalyticPaths`, `TriangleMesh`, `ParametricExpr`, `Curve3D`, `InWorldCard`, plus Phase 2–4 reserved variants `SubdivMesh`, `VolumeField`, `PointSplatCloud`, `ImplicitExpr`, `Sliced4D`).

### D5. Time (Flicks), STN Cue Solver & Property Track State Model

- **`[binding — guarantees sample-accurate video+audio timing and cross-platform timeline determinism]`** All timestamps and durations use **pure `int64_t` Flicks** ($1\text{ flick} = 1 / 705{,}600{,}000\text{ s}$), representing every standard and NTSC frame rate (23.976, 24, 25, 29.97, 30, 48, 50, 59.94, 60, 90, 100, 120, 144, 240 fps) and every audio sample rate (44.1, 48, 96, 192 kHz) as exact integers. No redundant arbitrary-rational time type is maintained.
- **`[binding — enables elastic narration reflow with deterministic timing across hosts]`** Cue and clip scheduling uses a **Simple Temporal Network (STN)** where intervals carry `(min_dur, preferred_dur, max_dur)` and relative bounds `t_b - t_a ∈ [lo, hi]` solved in integer Flicks under a strictly convex L2 preference objective with deterministic tie-breaking. Infeasible constraints report exact negative cycles and offending cue IDs; feasible graphs report slack diagnostics.
- **`[binding — eliminates ambiguous animation overrides when cues shift]`** Every animatable node property evaluates through a layered **Property Track Stack**: `BaseValue` → `AbsoluteClip` → `AdditiveClip`. `from_current()` resolves by **structural STN precedence** (not fragile numeric time ordering) into a deterministic sample-and-hold IR node. Two overlapping `AbsoluteClip`s touching the same `(node_id, property)` emit a compile/lint error (`PROPERTY_CONFLICT`) unless the clip declares `blend="override" | "crossfade" | "additive"`.

### D6. Two-Level Evaluation, FP64 Zoom Invariance & Practical Determinism

- **`[binding — separates view-independent evaluation from shutter-interval rendering]`** Scene evaluation exposes a two-level contract:
  - **`EvaluatedScene(t)`:** Resolution- and view-independent evaluation in FP64 world coordinates; drives Layer-2 CPU linting and `FrameSnapshot` realization.
  - **`FrameSnapshot([t_open, t_close], view, resolution)`:** Shutter-interval, view-realized render payload consumed by every `RenderDelegate`. Collapses to `t_open == t_close` for instant previews/linting and carries multi-sample shutter poses for unified 2D + 3D motion blur, DoF, and AA (building shutter intervals in from Day 1 avoids a sweeping geometry-record retrofit later).
- **`[binding — establishes universal coordinates and units across 2D, 3D, physics, and imports]`** 3D world space is **right-handed Z-up** (`+X` right, `+Y` forward/depth, `+Z` up; 1 unit = 1 meter for physical lights and physics), matching Manim, Blender, and $z = f(x, y)$; glTF Y-up scenes convert to Z-up at import. 2D stages use canonical logical design units scaled cleanly to target aspect ratio and resolution.
- **`[binding — preserves BLAKE3 cache invariance under extreme math zoom without requiring GPU f64]`** Static geometric resources store local origin-centered coordinates placed via FP64 hierarchical transforms; per-`(RenderView, Object)` relative transform `double(M_view_inv * M_world)` composes in FP64 before narrowing to FP32 (works across main cameras, shadow cameras, and multi-view contact sheets). Large/infinite procedural math objects (`NumberPlane`, `Axes`, `ExprCurve`) evaluate and tile in FP64 view-space via `ExprIR` with view-dependent adaptive sampling before narrowing to tile-local FP32.
- **`[binding — ensures bit-exact Linux shard parity without brittle cross-arch libm interposition]`** **Same-architecture bit-exactness, cross-architecture numeric tolerance:**
  - *Why:* Link-time interposing `CORE-MATH` beneath Rust's `typst`/`taffy` stdlib across Mach-O and ELF adds brittle toolchain fragility for little gain: Linux GPU shards all execute the same binary on the same architecture, baked STN/layout/`StatefulDomain` outputs travel inside `ScenePackage` as exact numbers, and GenAI conditioning hashes key on the Active-at-`t` Canonical Input Slice rather than evaluated floats.
  - The C++23 evaluator compiles with `-ffp-contract=off -fno-fast-math` (two zero-cost flags eliminating FMA drift) and deterministic parallel reduction order for **bit-exact same-architecture replay and shard parity**. Across macOS arm64 and Linux x86-64, `EvaluatedScene` coordinates agree within `1e-9` FP64 tolerance, with small hysteresis margins on discrete layout/lint thresholds so 1-ULP libm differences do not flip branches.

### D7. Typesetting, 2D Layout, Curve Kernel, SVG & Kurzgesagt Tier-0 Renderer

- **`[binding — guarantees structural equation morphing and cross-host font parity]`** `palladion_rs` parses LaTeX math into the **MiTeX AST** and emits tagged Typst markup using `SpanMode::Mapped`, preserving exact AST subtree membership (including synthesized fraction bars, radicals, and stretched delimiters) for automatic AST tree-diff `MorphEquation` matching (with optional explicit tag overrides). Exact-version bundled Latin, Math (New Computer Modern / STIX Two), Mono, and CJK fonts guarantee identical layout on macOS and Linux. External TeX/Tectonic is strictly an explicit `engine="tex"` opt-in—never a silent fallback.
- **`[binding — prevents per-frame label teleporting while keeping moving anchors smooth]`** Discrete layout choices (such as which side `avoid` picks) solve at beat/key poses with swept-interval validity checks; continuous relations (`anchor_to`) evaluate smoothly per frame. Structured box layout (`Row`, `Column`, `Grid`, `Stack`, `SafeFrame`) runs through `taffy` inside `palladion_rs`; flowcharts and node graphs use a dedicated **Sugiyama layered layout + orthogonal/spline edge router**.
- **CPU Curve Kernel & SVG Import:** C++23 curve kernel provides arc-length trimming (`Create`/`Write`), dashing, parallel offset/stroke expansion (Kurzgesagt rim highlights and insets), planar cubic boolean ops (`SkPathOps` standalone C++ or robust adaptive cubic engine—provisional choice), curve refitting, topology-aware shape morphing, and **first-class SVG import** into animatable 2D node trees (preserving SVG spec sRGB gradients and sRGB isolated group blending).
- **`[binding — replaces experimental Vello GPU compute with deterministic, conflation-safe Sparse Strips + Slang Layer Compositor]`** **Tier 0 (2D Renderer)** uses **C++23 SIMD Sparse Strips** paired with an explicit **Slang 2D Layer & Effects Compositor Graph**:
  - *Why:* Upstream Linebender demoted Vello's compute renderer to `research/` in favor of Sparse Strips. Crucially, plain per-path analytic alpha still conflates on abutting flat/SVG edges (two 50%-covered edges blend to 0.75, leaking 25% background). Sparse Strips therefore runs in two modes sharing one tile pipeline: fast analytic coverage strips for rapid agent previews, and **per-sample coverage bitmask strips** resolved per-sample on GPU for final quality—eliminating conflation seams and matching the 16×16 supersampled CPU oracle. CPU strip coverage is deterministic per architecture (identical across Vulkan, Metal, CPU oracle, and Phase 5 WebGPU for identical strip inputs) and caches in the BLAKE3 store; GPU blending and filters stay within explicit linear/perceptual tolerances.
  - The Slang 2D Layer Compositor handles offscreen layer targets, multi-stop gradients, procedural grain/halftone, clipped internal shadow/rim-light bands, blend modes, alpha/luma track mattes, separable/Kawase blur, glow, and displacement, with **per-group explicit blend/interpolation spaces** (`OKLab` color interpolation + `Linear` AA/blur default; SVG groups preserve spec `sRGB`).
- **Phase-1 High-Level 2D Primitives:** `TactileStyle` + `DesignToken` themes, animated `palladion.charts` (bar/line/scatter/pie/flowchart/node-graph), and `palladion.rig2d` (hierarchical bones, stateless 2-bone analytic IK, baked 240 Hz FABRIK IK, tapered/bendy Bezier limb strokes, cage/mesh warp, baked/analytic follow-through springs).

### D8. Orthogonal 2D-in-3D Model, Clean Tier-1 Forward PBR, Tier-2 Path Tracing & Dual-Domain Color

- **`[binding — eliminates mathematically broken split tone-mapping and guarantees Tier-1 to Tier-2 continuity]`** 2D-in-3D integration factors cleanly into **two orthogonal axes**:
  - **Geometry Embedding:** `Screen` (HUD/screen-space overlay) | `PlanarInWorld` (free-floating 3D card rendered analytically via **public-domain Slug** MIT shaders—patent public domain since 2026-03-17—or footprint-matched Tier-0 texture; **coplanar surface decals** bind as material layers evaluated inside the host surface's shader, never depth-bias hacks) | `Curve3D` (camera-distance-scaled real geometric ribbon or world-space lit tube, behaving consistently in Tier-2 reflections).
  - **Radiometric Domain:** `DisplayReferred` (bypasses AgX view transform; exact hex colors guaranteed) | `SceneReferred` (full HDR PBR, AgX view transform, reflections, refraction, DoF).
  - **Single Exclusion:** Because tone mapping is nonlinear ($\text{TM}(L_{\text{front}} + T\cdot L_{\text{back}}) \neq \text{TM}(L_{\text{front}}) + T\cdot \text{TM}(L_{\text{back}})$), `DisplayReferred` content viewed behind transparent, refractive, or reflective 3D media cannot be resolved without seams; `scene.lint()` emits `DISPLAY_BEHIND_TRANSMISSIVE` offering explicit promotion to `SceneReferred`.
- **`[binding — prevents double tone-mapping of AI footage and AgX shifts on flat 2D graphics]`** **Dual-Domain Color Pipeline (OpenColorIO 2.6 built-in configs):** `SceneReferred` 3D HDR + optical bloom/DoF passes through AgX (or ACES 2.1) into working display linear space; `DisplayReferred` 2D graphics and Seedance/AI footage linearize via pure EOTF without double tone-mapping (AI assets deliberately assigned as lit 3D PBR textures/HDRIs pass through explicit albedo/inverse-tonemap calibration). Per-display output transforms cover sRGB, Rec.709, Display P3, and PQ HDR10 (configurable graphics-white nit policy, default 203 nits per ITU-R BT.2408).
- **`[binding — right-sizes Phase 1 3D for offline studio rendering and protects against M1 RT latency & Slang Metal RT immaturity]`** **Clean Tier-1 Forward PBR (Phase 1) + Wavefront Compute Path Tracer (Phase 2):**
  - *Why not game-engine VisBuffer/PPLL or single-transport Phase 1 RT:* VisBuffer, mesh shaders, and bounded PPLL/K-buffer solve 16 ms million-triangle game constraints while adding atomic overflow complexity. Collapsing to single-transport `RayQuery` in Phase 1 risks M1 Max software-RT latency, 60 fps low-SPP denoiser temporal flicker, brand-new Slang Metal `RayQuery` codegen (Feb–Nov 2026), and lacks a Phase 5 WebGPU counterpart.
  - **Tier 1 (Phase 1):** Forward OpenPBR Surface v1.1.2 + Reversed-Z + Shadow Maps + IBL + **Multi-Pass Depth Peeling** (exact OIT with zero overflow bugs). **Unified Sub-Frame Jittered Accumulation** across `[t_open, t_close]` is the sole AA, 2D+3D motion-blur, and DoF mechanism (`N` sub-frames: low `N` for fast preview, higher `N` for master; explicit cost model `N × (peels + 1)` passes + shadows). Display-referred `Screen`/`PlanarInWorld` layers accumulate per sub-frame against sub-frame depth (`mean(O_i) over TM(mean L)`), verified to an explicit tolerance against the 16×16 supersampled oracle at partially occluded pixels.
  - **Tier 1.5 / Tier 2 (Phase 2):** Portable Slang inline `RayQuery` Hybrid + Wavefront Compute Path Tracer + MaterialX 1.39+ Slang OpenPBR/VDF codegen + OIDN/OptiX/MetalFX denoising. **Explicit look-dev contract:** Tier 1 (direct + IBL) and Tier 2 (full GI) share OpenPBR parameters and physical units (Lumen/Candela/Nit, EV100)—exposure- and material-aligned like Blender EEVEE vs. Cycles, explicitly *not* GI-identical.

### D9. Thin Native RHI (Vulkan 1.3/1.4 & Metal 4), Slang & Video/Audio I/O

- **`[binding — preserves full native GPU capability with zero WebGPU compromises]`** Thin native RHI supports **Linux Vulkan 1.3/1.4** (`volk` + `VMA`, Dynamic Rendering, Sync2, Timeline Semaphores, Vulkan 1.3 Descriptor Indexing baseline + **`VK_EXT_descriptor_heap`** where supported—the Jan 2026 Khronos replacement for deprecated `VK_EXT_descriptor_buffer`) and **macOS Metal 4** (`metal-cpp`/ObjC++, `MTL4CommandBuffer`/`Allocator`, `MTL4ArgumentTable`, `MTLResidencySet`, UMA zero-staging uploads, `MTL4AccelerationStructure`; verified `Metal4=true`, `Raytracing=true`, `Apple9=false` on local Apple M1 Max). DirectX 12 is permanently excluded.
- **`[binding — avoids cross-backend shader layout UB]`** Single-source **Slang** (`libslang`) compiles to SPIR-V 1.6 and MSL 3.2/4.0 with on-disk hash caching. **Per-target Slang reflection** drives all descriptor/buffer packing (because `DescriptorHandle<T>` is `uint2` on SPIR-V and native layout on Metal). Shaders forbid GPU `f64` and use `[ForceUnroll]`.
- **Zero-Copy Video I/O, Mastering & Minimal Phase-1 Narration Mux:**
  - *Linux Vulkan:* FFmpeg 7.1+/8 `AV_HWDEVICE_TYPE_VULKAN` derived from Palladion's `VkDevice` (`AVVkFrame` semaphore handoff; explicitly guards against NVIDIA's multi-plane `host_image_copy` bug) with NVDEC/NVENC and CPU mastering fallback.
  - *macOS Metal:* VideoToolbox + `CVMetalTextureCache` zero-copy decode/encode (H.264/HEVC/ProRes 4444 alpha).
  - *Mastering & Final Mux:* Software mastering encoders (`libx265`, `libsvtav1`, ProRes 4444 alpha, FFV1) via `libavcodec`. **Phase-1 Minimal Narration Lane:** bounded strictly to `GenSpeech` / `AudioStem` nodes (with optional forced-aligner fallback in `palladion-materializer` emitting word/sentence cue timestamps into `palladion.lock.json`) and a single **final-concat FFmpeg mux** applying stem offset, gain, linear/equal-power fades, one EBU R128 loudness-normalization pass, and encoder priming compensation—never per-shard muxing. Full DSP effects, ducking, SFX synthesis, and live scrubbing stay strictly in Phase 2.

### D10. GenAI Locking, Media Conform & Two-Tier Agent Linting

- **`[binding — eliminates cross-backend cache misses, unrelated-edit misses, and silent re-spend]`** `palladion.lock.json` binds each `GenNode` by stable semantic ID to: canonical **Active-at-`t` Canonical Input Slice hash** (pruned IR of active nodes/tracks/cameras/materials/assets at `t` + resolved integer-Flicks instant + render spec + engine version) + prompt/model/seed, frozen conditioning asset blob hash, and approved output blob hash. Upstream edits that touch the active slice emit `STALE_CONDITIONING` instead of silently regenerating; edits to inactive tracks or other timestamps leave the hash untouched; refresh requires explicit `materialize --refresh` within configured spend budgets.
- **`[binding — prevents 24-in-60 fps judder and jarring seams in Phase 1]`** Phase 1 `MediaNode` defines explicit `conform` policies: `cadence` (`nearest`, `frame_blend`, `speed_conform`; Phase 2 adds `optical_flow`), `color_match` (exposure/white-balance/histogram transfer), and `transition` (`hard_cut`, `micro_crossfade`, `whip_blur`).
- **`[binding — prevents false-positive overlap spam and gives agents actionable diagnostics]`** Two-tier `scene.lint()` (every diagnostic carries stable node ID + Python `file:line`):
  - *Layer-2 CPU Swept-Interval Lint:* Uses IR `SemanticRole` (`focal`, `label`, `decoration`, `backdrop`) and relations (`contains`, `labels`, `attached_to`) to check swept-interval collisions, per-aspect safe frames (16:9 / 9:16), cap-height legibility, reading-time sufficiency, clip-boundary pops, never-visible elements, `PROPERTY_CONFLICT`, `DISPLAY_BEHIND_TRANSMISSIVE`, `STALE_CONDITIONING`, STN slack/infeasibility, and opaque-callable zoom-density warnings.
  - *Layer-3 Rendered-AOV Lint:* Every `RenderDelegate` emits lightweight `EntityID` + `VisibleCoverage` AOVs for WCAG text/backdrop contrast, 3D focal occlusion ratios, and single-frame flicker detection.
- **`[binding — defines non-circular ground truth for visual correctness]`** Ground-truth visual oracle is a **16×16 supersampled per-sample CPU reference rasterizer** (catching conflation and partial-occlusion edge defects rather than validating an analytic model against itself).

### Delegated Empirical Unknowns (Assigned to Phase 1 Wave-0 Spikes)

| Unknown | Assigned Spike | Question Answered |
|---|---|---|
| U1 | `P1.S1` | `ExprIR` tracing (`__array_ufunc__` + `__array_function__` + selective float-escape on `Time`/`RuntimeInput`/placed-bounds vs. allowed `Constant` intrinsic IPC query), IR forward-mode AD, and macOS Accelerate-safe warm Python worker + Unix IPC `<100 ms` edit→eval loop. |
| U2 | `P1.S2` | C++23 SIMD Sparse-Strips (analytic + per-sample bitmask) 4K throughput & VRAM on $10^4$ animated paths + 50 filtered layers; `N × (peels + 1)` sub-frame Forward PBR cost + overlay depth tolerance vs. 16×16 CPU oracle. |
| U3 | `P1.S3` | Direct MiTeX AST-to-Typst (`SpanMode::Mapped`) subtree attribution (including fraction bars/delimiters), re-entrant `taffy` ↔ C++ ↔ `typst` C-ABI safety, and public-domain Slug Slang SPIR-V + Metal 4 MSL compilation. |
| U4 | `P1.S4` | Integer-Flicks convex STN + structural `from_current()`, Active-at-`t` Canonical Input Slice pruning/hashing parity across macOS arm64 and Linux x86-64, same-arch bit-exactness (`-ffp-contract=off` + deterministic reductions), and 240 Hz cubic-interpolated baked `StatefulDomain` frame-300 shard parity. |
| U5 | `P1.S5` | *(Early Phase-2 gate, non-blocking for Phase 1)* On-device M1 Max Metal 4 + Linux Vulkan Slang inline `RayQuery` execution, per-target reflection, and thin native MSL ray-query fallback leaf. |

---

## Children

Per the Frontier rule, this root spec divides one level into the five Phases (`P1`–`P5`). `P1` is at the active execution frontier and opens into its own composite spec (`docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`); `P2`–`P5` remain coarse (`decomposing` at dispatch) while inheriting the full architecture above.

### P1: Phase 1 — Studio Visual Core — `decomposing`

- **Purpose:** Deliver Palladion's complete Phase 1 production engine—capable of taking an AI-authored declarative Python script combining narrated `GenSpeech` cues, Manim math visualizations, Kurzgesagt-style 2D illustration/SVG/charts/2D-rigs, Tier-1 Forward PBR 3D with orthogonal 2D-in-3D, and Procedural→Generative conditioned Seedance/ImageGen cuts, passing two-tier `scene.lint()`, and outputting deterministic 4K60 narrated MP4s on macOS Apple Silicon (Metal 4) and Linux GPU servers (Vulkan 1.3/1.4).
- **Acceptance:** Closed by the Phase 1 Composite Spec's Parent-Level Acceptance (end-to-end narrated showcase render on Metal 4 and Vulkan, `<100 ms` warm agent lint+contact-sheet turnaround, bit-identical Active-at-`t` conditioning hashes across arm64/x86-64, glitch-free bit-exact sharded Linux render, and 16×16 oracle visual regression pass).
- **Edges:** `blocked-by: —`; `blocks: P2, P5`.
- **Contracts:** `X1, X2, X3, X4, X5, X6, X7, X8, X9, X10`.
- **Design inheritance:** `D1`–`D10` (all `[binding]` clauses apply; Phase 2–5 items remain reserved IR slots).
- **Required:** required for parent acceptance.
- **Status:** `in-flight` (decomposed in `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`).

### P2: Phase 2 — Cinematic 3D, Full Audio & Bidirectional GenAI — `decomposing`

- **Purpose:** Elevate 3D rendering to Blender Cycles-class cinematic quality (Tier-1.5 hybrid RT + Tier-2 Wavefront Compute Path Tracer using portable Slang inline `RayQuery`, MaterialX 1.39+ Slang OpenPBR/VDF codegen, volumetrics, SSS, OIDN/OptiX/MetalFX denoising), add full VFX asset & procedural modeling pipelines (OpenUSD, Alembic, OpenVDB, 3DGS import, OpenSubdiv, bevel, watertight Manifold CSG booleans, instancing, 3D skeletal/IK/blendshape rigging), expand the bounded Phase-1 narration mux into a first-class native Audio Engine (full DSP mixing, music/SFX, ducking, multi-track sync), and add post-AI perception passes (SAM2/RVM alpha matting, monocular depth maps for depth-aware overlays behind AI video subjects, 24→60 fps optical-flow retiming).
- **Acceptance:** Coarse (refined at P2 dispatch): an AI-authored cinematic 3D + narrated + bidirectionally conditioned Seedance scene renders cleanly in Tier-2 path tracing (with denoised volumetrics/SSS/refraction and crisp `PlanarInWorld` Slug math) and mixes multi-track voiceover/music/SFX natively without breaking any Phase 1 `ScenePackage` or API contract.
- **Edges:** `blocked-by: P1, P1.S5` (early Metal 4 `RayQuery` spike findings); `blocks: P3`.
- **Contracts:** `X1, X2, X3, X4, X5, X6, X7, X8, X9, X10`.
- **Design inheritance:** `D2, D4, D6, D8, D9, D10` (all `[binding]` IR/RenderDelegate/Color contracts preserved; Tier-2 implementation details advisory until P2 dispatch).
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (deliberately late — blocked-by P1)`.

### P3: Phase 3 — Unified Physics & Continuum Solvers — `decomposing`

- **Purpose:** Populate the `StatefulDomain` deterministic solver graph with both Blender-class physics (CPU deterministic Jolt rigid bodies + GPU compute XPBD cloth, FLIP/grid fluids & smoke, hair/particles) and mathematical/scientific continuum & high-cardinality systems (PDE/field solvers, vector-field advection, reaction-diffusion, N-body, ultra-high-density particle and 3D graph simulations), all fixed-`dt_sim` baked with continuous cubic/Hermite interpolants for deterministic sharding and scrubbing.
- **Acceptance:** Coarse (refined at P3 dispatch): deterministic fixed-`dt_sim` rigid-body, fluid/smoke, PDE field, and $10^6$-particle/graph scenes bake through Phase A into closed `ScenePackage`s with bit-exact Linux shard boundaries and render seamlessly through both Tier 1 and Tier 2 delegates.
- **Edges:** `blocked-by: P2`; `blocks: P4`.
- **Contracts:** `X1, X2, X3, X4, X6, X8`.
- **Design inheritance:** `D4, D5, D6, D9` (binding `StatefulDomain` determinism, Flicks fixed step, and `ScenePackage` closure).
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (deliberately late — blocked-by P2)`.

### P4: Phase 4 — "Beyond Blender" Frontier Geometry & Non-Linear Optics — `decomposing`

- **Purpose:** Unlock visual domains traditional triangle-mesh Euclidean DCCs cannot express natively: direct implicit/SDF/algebraic/4D-sliced surface rendering (Hopf fibration, topology morphs, complex Riemann surfaces using `ExprIR` forward-mode AD normals), programmable non-linear geodesic ray transport (curved spacetime/relativity, $\mathbb{H}^3$/$S^3$ non-Euclidean spaces, graded-index optics via `SpaceDescriptor`), and spectral/caustic light transport (photon mapping / manifold next-event estimation).
- **Acceptance:** Coarse (refined at P4 dispatch): an AI-authored scene renders a 4D-sliced Hopf fibration / implicit SDF with exact `ExprIR` AD normals, a curved-ray gravitational-lensing or hyperbolic $\mathbb{H}^3$ scene, and a dispersive spectral caustic scene through the unified `RenderDelegate` architecture without breaking existing Euclidean Tier 1/2 scenes.
- **Edges:** `blocked-by: P3`; `blocks: —`.
- **Contracts:** `X1, X2, X4, X6, X8`.
- **Design inheritance:** `D4, D6, D8, D9` (`ExprIR` AD, `SpaceDescriptor`, `RenderDelegate` extensibility).
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (deliberately late — blocked-by P3)`.

### P5: Phase 5 — Client-Side Web (WASM+WebGPU) & Optional Light Viewer — `decomposing`

- **Purpose:** Deliver a dedicated Tier-0/1 WASM+WebGPU `RenderDelegate` executing closed `ScenePackage` bundles with live `RuntimeInput` interactivity directly in modern browsers—zero modifications or compromises to native Vulkan/Metal RHI or shaders—plus an optional lightweight native Vulkan/Metal scrubbable preview window for human creative-director inspection.
- **Acceptance:** Coarse (refined at P5 dispatch): a closed Phase-1 `ScenePackage` driven by `RuntimeInput` sliders compiles to WASM (`palladion` evaluator + `palladion_rs` + `ExprIR`→WGSL) and runs interactively at 60 fps in a WebGPU browser while native Vulkan/Metal benchmark throughput remains unchanged.
- **Edges:** `blocked-by: P1` (independent of Phases 2–4 once P1 freezes `ScenePackage`, `RuntimeInput`, `ExprIR`, and `RenderDelegate`!); `blocks: —`.
- **Contracts:** `X1, X2, X3, X4, X6, X7, X8`.
- **Design inheritance:** `D2, D4, D6, D7, D8, D9` (binding `RenderDelegate` seam, `RuntimeInput` static restrictions, zero WebGPU compromises on native RHI).
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (deliberately late — blocked-by P1)`.

---

## Cross-Child Contracts

All contracts below outlive individual phases and constitute Palladion's permanent architectural canon (owned by `P1` at creation; extended additively—never broken—by `P2`–`P5`):

- **X1 — Closed `ScenePackage` & Canonical IR Schema:** Immutable FlatBuffers wire schema + separate canonical schema-versioned BLAKE3 serializer covering all `D4` record types, three explicit binding times (`Constant < RuntimeInput < Time`), `ExprIR` with IR-level forward-mode AD, selective float-escape rules (`Constant` + intrinsic static geometry allowed; `Time`, `RuntimeInput`, placed bounds, and unmaterialized cues banned), and reserved geometry/audio/solver slots. Post-materialization `ScenePackage` contains zero Python callables or network URLs.
- **X2 — Three-Role Process & Security Contract:** Hard process boundaries between Sandboxed Python Builder (no GPU, no secrets, Accelerate fork-safe, static intrinsic IPC query + opaque-callable RPC), `palladiond` (sole GPU/cache/`palladion_rs` owner, project-root path jail, VRAM/timeout/cancellation enforcement), and `palladion-materializer` (sole secrets & spend-cap owner, never executes agent Python).
- **X3 — Pure Flicks, Deterministic STN & Property Track Semantics:** `int64_t` Flicks time base, strictly convex integer-Flicks STN solver with deterministic tie-breaking, structural `from_current()` resolution, `PROPERTY_CONFLICT` default error on overlapping `AbsoluteClip`s, and continuous cubic/Hermite interpolants for baked `StatefulDomain`s.
- **X4 — Two-Level Evaluation (`EvaluatedScene` vs. Shutter-Interval `FrameSnapshot`) & Practical Determinism:** `EvaluatedScene(t)` is resolution-/view-independent FP64 (`-ffp-contract=off -fno-fast-math` + deterministic parallel reductions for same-arch bit-exact shard parity; `1e-9` FP64 cross-arch tolerance with threshold hysteresis); `FrameSnapshot([t_open, t_close], view, resolution)` drives all `RenderDelegate`s.
- **X5 — `palladion_rs` Stateless C-ABI Contract:** Isolated Rust static library exposing MiTeX AST→Typst (`SpanMode::Mapped`) typesetting with bundled fonts, glyph outline extraction, and re-entrant `taffy` CSS Block/Flexbox/Grid layout—guarded by `catch_unwind`, step/memory timeouts, and `comemo::evict`.
- **X6 — `RenderDelegate` & Diagnostic AOV Contract:** Every delegate (Tier 0, Tier 1, Tier 1.5/2, Phase 4 integrators, Phase 5 WebGPU, 16×16 CPU Oracle) consumes `FrameSnapshot` and emits final color plus lightweight `EntityID` and `VisibleCoverage` AOVs for Layer-3 linting.
- **X7 — Orthogonal 2D-in-3D & Dual-Domain Color Contract:** Geometry Embedding (`Screen`, `PlanarInWorld` via Slug/texture, coplanar host-material decals, `Curve3D` ribbon/tube) × Radiometric Domain (`DisplayReferred`, `SceneReferred`), OpenColorIO 2.6 dual-domain transform (AgX for `SceneReferred`, pure EOTF for `DisplayReferred`, PQ 203-nit graphics-white), and `DISPLAY_BEHIND_TRANSMISSIVE` lint rule.
- **X8 — Native RHI & Per-Target Slang Reflection Contract:** Native Vulkan 1.3/1.4 (`VK_EXT_descriptor_heap` over Descriptor Indexing baseline) and Metal 4 only; single-source Slang with per-target reflection driving all buffer/descriptor layouts; no GPU `f64`; `[ForceUnroll]`.
- **X9 — Acyclic Materialization & `palladion.lock.json` Contract:** Strict order (`GenSpeech` → locked cue manifest / Pass-2 IR → STN/Layout bake → opaque callables/TeX/`StatefulDomain` bakes → conditioning renders → `GenImage`/`GenVideo`); lockfile keyed on stable semantic ID + Active-at-`t` Canonical Input Slice hash + frozen conditioning blob hash; `STALE_CONDITIONING` instead of silent re-spend.
- **X10 — Right-Handed Z-Up World & Two-Tier Linter Diagnostic Schema:** Z-up meters 3D coordinate system (glTF converted at import); structured JSON lint findings carrying stable node ID, Python `file:line`, `SemanticRole` awareness, severity, numeric metrics, and fix hint.

## Ordering & Dependency Map

```
[P1: Studio Visual Core] ──(P1.S5 early non-blocking spike)──┐
   │                                                         ▼
   ├──► [P2: Cinematic 3D, Full Audio & Bidirectional GenAI] ──► [P3: Physics & Continuum] ──► [P4: Frontier Optics]
   │
   └──► [P5: Client-Side Web (WASM+WebGPU) & Light Viewer]   (parallelizable with P2–P4 after P1 lands!)
```

- `P1` runs first and establishes all ten permanent contracts (`X1`–`X10`).
- `P1.S5` runs early inside Phase 1 as a non-blocking de-risking spike specifically to retire Metal 4 Slang `RayQuery` risk before `P2` opens.
- Once `P1` closes, `P2` and `P5` can run in parallel (since `P5` targets the closed Tier-0/1 `ScenePackage` + `RenderDelegate` seam). `P3` builds on `P2`'s volumetric/3D/USD infrastructure, and `P4` builds on `P2`/`P3`'s wavefront ray transport and solver foundations.

## Verification

- **Root & Phase Composite Specs:** Self-review (traceability & contradiction check) followed by independent technical review via `doperpowers:adversarial-reviewer` before human gate approval.
- **Leaf Child Execution Plans:** Independent buildability review via `doperpowers:adversarial-reviewer` per `doperpowers:execspec` Step 3.
- **Leaf Child Branches:** Whole-branch `doperpowers:review-code` at `high` rung for core IR/RHI/color/security/determinism children (`P1.C1`, `P1.C4`, `P1.C5`) and `medium` rung for higher-level authoring/tooling children (`P1.C2`, `P1.C3`, `P1.C6`).
- **Phase Recomposition:** Each Phase closes via a **Scale Review** against its Parent-Level Acceptance package (cross-child integration verification, cross-backend Metal 4 + Vulkan oracle suite, and lineage check against `parent-pin` commits).

## Risks & Mitigations

| Risk | Impact | Mitigation |
|---|---|---|
| Core seam mismatch across 2D, 3D, `ExprIR`, and daemon | Expensive mid-Phase-1 rewrites | Wave-0 spikes (`P1.S1`–`P1.S4`) + mandatory thin Vertical Slice (`P1.C1`) freeze every seam before Phase-1 breadth fans out. |
| Cross-architecture numeric jitter flipping discrete layout/lint branches or stale GenAI locks | Spurious lock misses or Mac-vs-Linux layout differences | Active-at-`t` Canonical Input Slice hashing (`X9`), integer-Flicks STN (`X3`), `-ffp-contract=off`, small hysteresis margins, and baking STN/layout directly into `ScenePackage` (`D6`). |
| Slang Metal 4 `RayQuery` immaturity (landed Feb–Nov 2026) | Blocks Phase 2 Tier-2 path tracing on Apple Silicon | Tier 1 does not depend on `RayQuery`; early non-blocking spike `P1.S5` verifies on-device M1 Max execution and defines a thin native MSL ray-query fallback leaf. |
| Unintended API spend or secret leak from agent Python scripts | Runaway GenAI costs or credential exfiltration | Hard 3-process isolation (`X2`): agent Python holds zero secrets; `palladion-materializer` enforces spend caps, `--proxy` mode, and `STALE_CONDITIONING` gating (`X9`). |
| Distant phase over-specification going stale | Wasted planning and reconciliation churn | `P2`–`P5` remain coarse `decomposing` children until dispatch while preserving joint-view architecture prose as advisory inheritance. |

## Deferred / Out of Scope

**Deferred (may return in named future phases or tickets):**
- Full native Audio DSP mixing, music/SFX tracks, automated ducking, and live audio scrubbing → `P2`.
- Tier-1.5/2 Hardware Path Tracing, OpenUSD/Alembic/OpenVDB/3DGS import, OpenSubdiv, Manifold CSG, 3D skeletal rigging, and post-AI perception passes (matting, monocular depth, optical-flow retiming) → `P2`.
- Jolt rigid bodies, GPU cloth/fluid/smoke/hair physics, and scientific PDE/high-cardinality particle & graph solvers → `P3`.
- Direct implicit/SDF/4D-sliced geometry, non-linear geodesic ray transport, and spectral/caustic integrators → `P4`.
- Client-side WASM+WebGPU Tier-0/1 `RenderDelegate` and optional lightweight native scrubbable preview window → `P5`.
- Native syntax-highlighted code/UI walkthrough blocks (can be composed from rich Typst text + box layout in Phase 1; dedicated diff-animation widgets deferred to backlog).

**Explicitly Out of Scope (Standing Exclusions):**
- **DirectX 12 / Windows desktop backend** (standing platform exclusion, cross-ref `X8`).
- **Drop-in Manim Community Edition `.points` NumPy emulation or mutable global `Scene` execution** (standing authoring exclusion, cross-ref `D1`).
- **Full interactive GUI video editor** (Palladion is a headless AI-studio backend; at most an optional lightweight scrubbable viewer in Phase 5).
- **`wgpu` as native RHI abstraction** (standing performance exclusion, cross-ref `X8`).
- **Silent fallback to external TeX/Tectonic** (explicit `engine="tex"` opt-in only, cross-ref `D7`).

## Tracking Map

> **Approved design baseline commit:** initial commit of this file (recorded on commit; human gate for the Phase 1 cut pending).

| Child | Artifact | Status | Closing Evidence |
|---|---|---|---|
| `P1` | `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md` | `in-flight` (spec authored; awaiting human gate) | — |
| `P2` | *(decomposing run at dispatch)* | `not-dispatched (deliberately late — blocked-by P1, P1.S5)` | — |
| `P3` | *(decomposing run at dispatch)* | `not-dispatched (deliberately late — blocked-by P2)` | — |
| `P4` | *(decomposing run at dispatch)* | `not-dispatched (deliberately late — blocked-by P3)` | — |
| `P5` | *(decomposing run at dispatch)* | `not-dispatched (deliberately late — blocked-by P1)` | — |

## Outcomes & Retrospective

Pending — written when the program closes after Phase 1–5 recomposition verification.
