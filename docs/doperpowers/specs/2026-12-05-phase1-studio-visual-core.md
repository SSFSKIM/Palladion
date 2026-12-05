# Phase 1 — Studio Visual Core (2026-12-05)

> **Parent:** `docs/doperpowers/specs/2026-12-05-palladion-design.md`, child `P1`, `parent-pin: cec926283f26c9baf208127c6fe1aa002a3d2d2a (sha256:1c07cd4b063c205b0cf6809695fdca07502761b404a2050cc0b0b9c596792830)`. **Level name:** Phase 1. Children dispatch per their grain hint, each carrying its section as its spec; every child artifact (plan, spike findings, ledger, PR, or ticket) opens by citing this document (path + child id + parent pin).

## Purpose

Build Palladion's first complete, production-usable AI-studio engine. When Phase 1 closes, an automated AI-studio pipeline can author a single declarative Python script combining narrated `GenSpeech` cues, Manim-vocabulary math visualizations, Kurzgesagt-styled 2D illustrations (vectors, imported SVGs, animated data charts, and 2D puppet rigs), Tier-1 Forward PBR 3D scenes with orthogonal 2D-in-3D math/labels, and Procedural→Generative conditioned Seedance/image-gen video cuts—iterate in sub-100 ms warm lint-and-contact-sheet loops, materialize external media under explicit budget and lockfile isolation, and output deterministic 4K60 narrated MP4s on both macOS Apple Silicon (Metal 4) and Linux GPU servers (Vulkan 1.3/1.4).

Phase 1 also freezes all ten permanent cross-phase contracts (`X1`–`X10` in the Root Spec) so Phases 2–5 plug in cleanly without rewriting the IR, evaluator, daemon, or RHI seams.

## Parent-Level Acceptance

Closing Phase 1 as a whole requires passing all five end-to-end checks on **both** macOS Apple Silicon (Metal 4) and Linux GPU (Vulkan 1.3/1.4):

1. **A1 — End-to-End Narrated Multi-Domain Showcase Render:**
   - Run `palladion materialize examples/p1_showcase.py --budget-usd 0 --provider mock` followed by `palladion lint examples/p1_showcase.py --strict` and `palladion render examples/p1_showcase.py --preset master-4k60 --out out/p1_showcase.mp4`.
   - The showcase script exercises: `GenSpeech` narration driving STN cues, `Sequential`/`beat()` chaining, `MathTex` structural AST tree-diff `MorphEquation`, FP64 deep-zoom `NumberPlane` (1,000× zoom), imported SVG + Kurzgesagt `TactileStyle` (clipped rim highlight, grain, soft shadow), animated `BarChart` + Sugiyama `FlowChart`, 2D puppet rig with stateless 2-bone IK + baked 240 Hz FABRIK & follow-through spring, Tier-1 Forward OpenPBR 3D glTF model + translucent glass (Depth Peeling) + `PlanarInWorld` Slug equation + `Curve3D` ribbon + sub-frame 2D/3D motion blur, and a Procedural→Generative conditioned `GenVideo` clip with cadence/color conform and micro-crossfade.
   - Expected result: `lint` exits 0 with zero errors; rendered 4K60 MP4 decodes cleanly via `ffprobe` with exact frame count, EBU R128 normalized stereo audio aligned within ±1 frame of visual cues (priming-compensated), and zero visual corruption.
2. **A2 — Sub-100 ms Warm Agent Edit-Lint-Preview Loop:**
   - With warm `palladiond` and warm Accelerate-safe Python builder active, modify one equation parameter and one layout gap in `examples/p1_showcase.py`, run `palladion lint --json` + `palladion contact-sheet --grid 4x3 --overlay-ids --out /tmp/sheet.png`.
   - Expected result: median warm incremental turnaround (Python diff → IPC → STN/layout/lint + 4×3 720p contact sheet PNG) is **< 100 ms** on local Apple M1 Max and Linux RTX/datacenter GPU, and every lint diagnostic includes stable semantic node ID and Python `file:line`.
3. **A3 — Conditioning Hash Portability & Bit-Exact Linux Shard Parity:**
   - Compute the Active-at-`t` Canonical Input Slice hash for `p1_showcase.py`'s conditioning frame on macOS arm64 and Linux x86-64: hashes must be **bit-identical**; editing an inactive track or a clip at a different timestamp must leave the hash unchanged; editing an active node at `t` must emit `STALE_CONDITIONING` without regenerating media.
   - Render `p1_showcase.py` on Linux in two stateless shards (`--frame-range 0:300` and `--frame-range 300:600`, spanning a moving baked FABRIK/spring rig) and concatenate + final-mux audio once; compare frame 300 and full decoded video frames against a monolithic `0:600` render on the same Linux host: **bit-identical video frames** across the shard seam and zero audio/GOP glitch.
   - Across macOS arm64 and Linux x86-64, `EvaluatedScene` coordinates agree within `1e-9` FP64 tolerance with zero flipped discrete layout/lint decisions.
4. **A4 — Visual Correctness Against 16×16 Supersampled CPU Oracle:**
   - Run `ctest --preset release -L oracle` on both Metal 4 and Vulkan 1.3/1.4 covering: abutting flat SVG shapes (verifying final per-sample bitmask Sparse Strips eliminates background-bleed conflation), `Screen` and `PlanarInWorld` `DisplayReferred` exact hex color preservation (zero AgX shift), `SceneReferred` OpenPBR + AgX tone-mapping + Multi-Pass Depth Peeling OIT, sub-frame motion-blur & partially occluded overlay accuracy, PQ/HDR10 203-nit graphics-white output, and `DISPLAY_BEHIND_TRANSMISSIVE` lint detection.
   - Expected result: all tests pass within documented linear/perceptual tolerances against the 16×16 CPU supersampled oracle.
5. **A5 — Closed `ScenePackage` & Three-Role Security Isolation:**
   - Export a post-materialization `ScenePackage` (`.pldn`) and render it inside a container/environment with **no Python interpreter installed** and **network disabled**: frames match the local render bit-for-bit.
   - Automated security/contract tests verify: (a) untrusted agent script attempting to read `/etc/passwd` or paths outside declared project roots via IR asset references is rejected by `palladiond`; (b) agent script cannot access `palladion-materializer` provider env secrets; (c) calling `float()`/`bool()` on `Time`, `RuntimeInput`, unresolved container `placed_bounds`, or unmaterialized `GenSpeech` duration raises a structured fix diagnostic, while `float(eq.intrinsic_width)` on a `Constant` `MathTex` succeeds via cached IPC and produces a closed IR.

## Design

Phase 1 inherits all binding decisions `D1`–`D10` and permanent contracts `X1`–`X10` from `docs/doperpowers/specs/2026-12-05-palladion-design.md`. Below are the Phase-1-specific structural commitments that bind sibling children `S1`–`S5` and `C1`–`C6`.

### P1-D1. Repository & Build Topology

- **`[binding — shared by C1–C6 so parallel Wave-2 branches compose without merge conflicts]`** Monorepo layout frozen by `C1`:
  - `cpp/ir/` — FlatBuffers schemas (`schemas/*.fbs`), canonical versioned BLAKE3 hasher, Active-at-`t` slicer, `ExprIR` + IR-level forward-mode AD.
  - `cpp/eval/` — Flicks clock, convex STN cue solver, Property Track Stack, `EvaluatedScene`, `FrameSnapshot`, key-pose/continuous layout orchestrator, `StatefulDomain` bakery (240 Hz cubic/Hermite).
  - `cpp/curve/` — CPU curve kernel (arc-length trim, dash, offset, planar cubic booleans, topology-aware morphing, SVG parser/importer).
  - `cpp/render/` — `RenderDelegate` interface, Render Graph (barrier batching + transient aliasing), C++23 SIMD Sparse Strips (analytic + per-sample bitmask), Slang 2D Layer Compositor, Clean Tier-1 Forward OpenPBR + Depth Peeling + Sub-Frame Accumulator, Public-Domain Slug `InWorldCard`, OpenColorIO 2.6 Dual-Domain pipeline, 16×16 CPU Reference Oracle.
  - `cpp/rhi/` — Thin Native RHI (`vulkan/` using `volk`+`VMA`+`VK_EXT_descriptor_heap`, `metal/` using `metal-cpp`/ObjC++ Metal 4, `slang/` using `libslang` per-target reflection + pipeline cache).
  - `cpp/media/` — FFmpeg `AV_HWDEVICE_TYPE_VULKAN`, VideoToolbox `CVMetalTextureCache`, software mastering encoders, single-pass final narration muxer (offset/gain/fades/EBU R128/priming).
  - `cpp/daemon/` — `palladiond` IPC/gRPC service, project-root path jail, VRAM/timeout/cancellation guard, Layer-2 & Layer-3 linter, contact-sheet & slice renderers, stateless shard worker mode.
  - `rust/palladion_rs/` — Isolated Rust C-ABI static library (`typst` + `mitex` AST emitter with `SpanMode::Mapped` + `ttf_parser` + bundled exact-version Latin/Math/Mono/CJK fonts + re-entrant `taffy` CSS Block/Flexbox/Grid).
  - `shaders/` — Single-source Slang modules (2D compositor, Slug, Tier-1 OpenPBR, Depth Peeling, sub-frame resolve, diagnostic AOVs).
  - `python/palladion/` — Approach D Python SDK (`ir`, `expr`, `math`, `gfx2d`, `charts`, `rig2d`, `scene3d`, `themes`, `genai`, `audio`, `cli`, `worker` warm Accelerate-safe builder) + `palladion_materializer/` (strictly separate package/entrypoint holding provider adapters, forced-aligner fallback, spend guard, and `palladion.lock.json` manager).
  - `spikes/` — Isolated, labeled Wave-0 spike prototypes (`s1_expr_ipc/`, `s2_strips_peel/`, `s3_rs_slug/`, `s4_stn_determinism/`, `s5_metal_rayquery/`), never linked into production binaries unless explicitly promoted in a hardening milestone.
  - `tests/` — Unit, determinism, security, 16×16 CPU oracle, cross-backend Metal/Vulkan visual regression, and studio showcase suites.
- Build system (advisory): CMake 3.28+ / Ninja + Corrosion (or explicit Cargo custom target) building `palladion_rs` as a static archive linked into `palladiond`, with C++23 `-ffp-contract=off -fno-fast-math` on `cpp/eval/` and `cpp/ir/`.

### P1-D2. Sequencing Rule — Spikes → Vertical Slice → Parallel Breadth

- **`[binding — prevents building Wave-2 breadth atop unverified seams]`**
  1. **Wave 0 (`S1`–`S5`):** All five spikes run in parallel first. `S1`–`S4` gate `C1`; `S5` is an early Phase-2 gate and does **not** block `C1` or Phase 1 closure. Every spike writes findings under `docs/doperpowers/ledgers/2026-12-05-p1-<id>-findings.md` with explicit promote/discard verdicts that may trigger upward revision of `C1` contracts before `C1` starts.
  2. **Wave 1 (`C1`):** One cohesive Vertical Slice freezes every cross-child contract (`P1-X1`–`P1-X10`) and proves an end-to-end rendered frame + lint + MP4 on both macOS Metal 4 and Linux Vulkan before any Wave-2 child starts.
  3. **Wave 2 (`C2`–`C6`):** Five independent subsystem children fan out in parallel against `C1`'s frozen contracts. Before the first Wave-2 executor starts, open `docs/doperpowers/plans/phase1-interface-ledger.md` if any two Wave-2 children extend a shared IR schema or C-ABI header concurrently.

### P1-D3. IPC, Wire Framing & Materializer Separation (Advisory Means, Binding Boundaries)

- Local IPC between Sandboxed Python Builder and `palladiond` (advisory): length-prefixed FlatBuffers over Unix domain socket (`$XDG_RUNTIME_DIR/palladiond.sock` / `$TMPDIR`), with stateful session IDs accepting incremental IR-diff patches, synchronous `QueryIntrinsicBounds` RPC (for `Constant` geometry), and reverse `EvalOpaqueCallable` RPC callbacks. Linux cluster workers use gRPC over TCP/Unix socket consuming immutable `ScenePackage` files.
- **`[binding — enforces Root X2 security isolation]`** `palladion-materializer` ships as a distinct CLI/service binary (`palladion-materializer`) whose process environment alone receives external API credentials; `palladion` builder processes strip/refuse provider secret access and fail fast if asked to execute unbudgeted external API calls directly.

---

## Children

### Wave 0 — De-Risking Spikes (Deliverable = Findings, Never a Merge)

#### S1: `ExprIR` Tracing, Selective Float-Escape, IR-AD & Warm Accelerate-Safe Python IPC — `spike (findings, never a merge)`

- **Purpose:** Retire Unknown `U1`: validate that Approach D Python tracing (`__array_ufunc__` + explicit `__array_function__` allowlist + selective float-escape allowing `Constant`/intrinsic IPC queries while rejecting `Time`/`RuntimeInput`/placed-bounds), IR-level forward-mode AD, and a warm preloaded CPU-only Python worker talking over Unix IPC to a warm C++ stub daemon hit the `<100 ms` incremental turnaround target on Apple Silicon without macOS Accelerate `fork()` UB.
- **Acceptance:** Committed findings report (`docs/doperpowers/ledgers/2026-12-05-p1-s1-findings.md`) containing:
  - Measured p50/p95 warm edit→IR-diff→IPC→eval latency on this Apple M1 Max (target `<100 ms` total; breakdown of Python worker, IPC, and C++ eval).
  - Verified test transcript of macOS arm64 pre-forked zygote importing `numpy` (zero pre-fork BLAS compute) executing post-fork NumPy array ops reliably across 100 worker forks without hang/crash—or verdict to use pre-spawned worker pool instead of `fork()`.
  - Verified trace coverage matrix (`__array_ufunc__` + `__array_function__` allowlist, IR forward-mode AD vs. finite-difference error `<1e-6`, `Constant` intrinsic IPC float query working, `Time`/`RuntimeInput`/`placed_bounds` float-escape raising exact fix diagnostics) and promote/discard verdict for `C1`.
- **Edges:** `blocked-by: —`; `blocks: C1`.
- **Contracts:** `P1-X1, P1-X2`.
- **Design inheritance:** Root `D1, D3, D4`; `P1-D3`.
- **Required:** required for parent acceptance (knowledge gate for `C1`).
- **Status:** `not-dispatched (dispatchable now — after human gate)`.

#### S2: C++23 SIMD Sparse Strips (Analytic + Per-Sample Mask) & Sub-Frame Forward PBR/Depth-Peeling — `spike (findings, never a merge)`

- **Purpose:** Retire Unknown `U2`: benchmark C++23 SIMD Sparse Strips (both fast preview analytic mode and final conflation-free per-sample coverage bitmask mode) at 4K on a stress scene of $10^4$ animated paths and 50 filtered Kurzgesagt layers (measuring CPU ms/core and GPU VRAM), AND benchmark `N × (peels + 1)` sub-frame jittered Forward PBR + Multi-Pass Depth Peeling + per-sub-frame overlay depth accumulation against a 16×16 supersampled CPU oracle on Apple M1 Max Metal 4 and Linux Vulkan.
- **Acceptance:** Committed findings report (`docs/doperpowers/ledgers/2026-12-05-p1-s2-findings.md`) containing:
  - Measured 4K Sparse-Strips throughput (ms/frame and ms/core) for analytic vs. 4×4/8×8 per-sample bitmask modes, recommended tile dimensions, and peak VRAM for 50 offscreen filtered layers (with aliasing).
  - Verified zero background-bleed conflation error on abutting SVG edges under per-sample bitmask mode against the 16×16 supersampled CPU oracle.
  - Measured 4K frame times on M1 Max Metal 4 and Linux Vulkan for `N ∈ {1, 4, 8, 16}` sub-frames × `peels ∈ {4, 8}` plus measured pixel delta at partially occluded overlay edges against the 16×16 CPU oracle, fixing concrete preview/master `N` defaults and oracle pass tolerances for `C1`/`C4`/`C6`.
- **Edges:** `blocked-by: —`; `blocks: C1`.
- **Contracts:** `P1-X6, P1-X7, P1-X8`.
- **Design inheritance:** Root `D7, D8, D9, D10`.
- **Required:** required for parent acceptance (knowledge gate for `C1`).
- **Status:** `not-dispatched (dispatchable now — after human gate)`.

#### S3: MiTeX AST-to-Typst (`SpanMode::Mapped`), Re-Entrant `taffy` C-ABI & Public-Domain Slug in Slang — `spike (findings, never a merge)`

- **Purpose:** Retire Unknown `U3`: prove the isolated Rust `palladion_rs` C-ABI architecture (direct MiTeX AST-to-Typst codegen using `SpanMode::Mapped` preserving exact subtree membership for fraction bars/radicals/delimiters, bundled font loading, `comemo::evict`, `catch_unwind` + timeout safety, and re-entrant `taffy` ↔ C++ ↔ `typst` measurement) AND prove that public-domain Slug MIT reference shaders compile cleanly through `libslang` with per-target reflection to both SPIR-V 1.6 and Metal 4 MSL for perspective `PlanarInWorld` cards.
- **Acceptance:** Committed findings report (`docs/doperpowers/ledgers/2026-12-05-p1-s3-findings.md`) containing:
  - Working prototype of `palladion_rs` compiling 20 representative `amsmath` equations (fractions, nested roots, matrices, aligned blocks, CJK+inline math) in `<2 ms` warm with verified AST subtree IDs attached to every glyph AND every synthesized fraction bar/delimiter.
  - Verified re-entrant `taffy` Flexbox + CSS Grid named-areas test invoking C++ measure callbacks calling back into `typst`, plus intentional Typst infinite-recursion panic/timeout containment test proving zero C++ UB or crash.
  - Verified Slang compilation + rendered perspective card test of public-domain Slug on both Metal 4 (this M1 Max) and Vulkan 1.3/1.4, pinning exact `palladion_rs` C-ABI header signatures and Slang reflection bindings for `C1`.
- **Edges:** `blocked-by: —`; `blocks: C1`.
- **Contracts:** `P1-X5, P1-X7, P1-X8`.
- **Design inheritance:** Root `D2, D7, D8, D9`.
- **Required:** required for parent acceptance (knowledge gate for `C1`).
- **Status:** `not-dispatched (dispatchable now — after human gate)`.

#### S4: Integer-Flicks Convex STN, Active-at-`t` Input Slicing & Baked `StatefulDomain` Shard Parity — `spike (findings, never a merge)`

- **Purpose:** Retire Unknown `U4`: validate the integer-Flicks convex L2 STN cue solver (elastic `(min, preferred, max)` durations, deterministic tie-breaking, negative-cycle conflict blame, structural `from_current()` resolution), verify that the Active-at-`t` Canonical Input Slice pruner produces bit-identical hashes across macOS arm64 and Linux x86-64 while ignoring edits on inactive tracks/timestamps, and verify that 240 Hz baked `StatefulDomain` tracks with cubic/Hermite continuous interpolation achieve bit-exact frame-300 parity across sharded vs. monolithic runs on the same architecture.
- **Acceptance:** Committed findings report (`docs/doperpowers/ledgers/2026-12-05-p1-s4-findings.md`) containing:
  - Verified STN benchmark (<1 ms on 1,000 cues), infeasibility cycle blame output, and deterministic tie-break proof.
  - Verified cross-architecture test comparing Active-at-`t` Canonical Input Slice BLAKE3 hashes on macOS arm64 and Linux x86-64 (bit-identical) and `EvaluatedScene` coordinate delta (`<1e-9` FP64 with `-ffp-contract=off` and hysteresis margins).
  - Verified 240 Hz baked spring/FABRIK test sampling 25 fps, 23.976 fps, and 60 fps shutter intervals with bit-exact frame-300 shard parity (`[0..299]` + `[300..599]` vs. `[0..599]`), finalizing the canonical hash & STN spec for `C1`.
- **Edges:** `blocked-by: —`; `blocks: C1`.
- **Contracts:** `P1-X1, P1-X3, P1-X4, P1-X9`.
- **Design inheritance:** Root `D4, D5, D6, D10`.
- **Required:** required for parent acceptance (knowledge gate for `C1`).
- **Status:** `not-dispatched (dispatchable now — after human gate)`.

#### S5: On-Device Metal 4 & Linux Vulkan Slang Inline `RayQuery` Execution (Early Phase-2 Gate) — `spike (findings, never a merge)`

- **Purpose:** Retire Unknown `U5` early (non-blocking for Phase 1): execute a minimal Slang inline `RayQuery` compute shader against `MTL4AccelerationStructure` on this Apple M1 Max and `VK_KHR_ray_query` on Linux Vulkan using per-target Slang reflection, measuring M1 Max software-RT frame cost and validating a thin native MSL ray-query fallback leaf in case Slang's brand-new Metal `RayQuery` codegen hits bugs.
- **Acceptance:** Committed findings report (`docs/doperpowers/ledgers/2026-12-05-p1-s5-findings.md`) containing on-device Metal 4 and Vulkan execution results, Slang version pinned, measured 1-SPP/4-SPP latency on M1 Max, and a clear verdict (pure Slang `RayQuery` vs. thin MSL ray-query fallback leaf) to feed `P2` at dispatch.
- **Edges:** `blocked-by: —`; `blocks: P2` (explicitly does **not** block `C1` or Phase 1 closure!).
- **Contracts:** `P1-X8`.
- **Design inheritance:** Root `D8, D9`.
- **Required:** conditional — non-blocking for Phase 1 closure (Phase 1 closes even if `S5` records fallback-required findings; `S5` findings gate `P2` dispatch).
- **Status:** `not-dispatched (dispatchable now — after human gate)`.

---

### Wave 1 — Frozen Seams Vertical Slice

#### C1: End-to-End Vertical Slice — Core IR, `palladiond`, Thin RHI, Minimal 2D/3D/Color/Lint/MP4 — `plan`

- **Purpose:** Establish the build system (`P1-D1`) and freeze EVERY permanent Phase-1 cross-child contract (`P1-X1`–`P1-X10`) by shipping one working end-to-end vertical slice from Approach D Python to a rendered, linted MP4 on both macOS Metal 4 and Linux Vulkan 1.3/1.4—so all five Wave-2 subsystem children (`C2`–`C6`) can build in parallel without seam ambiguity.
- **Acceptance:**
  - `G1 (Build & Core Contracts)`: CMake/Ninja C++23 + Cargo `palladion_rs` + Python `palladion` build cleanly on macOS arm64 and Linux x86-64; FlatBuffers IR schema + canonical versioned BLAKE3 hasher + Active-at-`t` slicer + 3-tier binding-time static checker + `ExprIR` (CPU SIMD + IR forward-mode AD + Slang emitter) + Flicks convex STN + Property Track Stack (`PROPERTY_CONFLICT`, structural `from_current()`) + `EvaluatedScene` / shutter-interval `FrameSnapshot` + `RenderDelegate` interface all compile and pass unit tests.
  - `G2 (End-to-End Vertical Slice Render)`: A minimal Python test scene containing one `MathTex` equation (via `palladion_rs` MiTeX AST + `SpanMode::Mapped`), one `taffy` Flexbox/Grid container, one `Constant` intrinsic width query (`float(eq.intrinsic_width)`), one animated `ExprIR` curve, one Tier-1 PBR 3D cube with a `PlanarInWorld` Slug card, and one `Screen` `DisplayReferred` overlay executes through Sandboxed Python Builder → Unix IPC → `palladiond` (path-jailed) → Sparse Strips minimal 2D + minimal Forward PBR + Dual-Domain OCIO → `EntityID`/`VisibleCoverage` AOVs → basic Layer-2/3 `scene.lint()` → FFmpeg MP4 on **both** Metal 4 and Vulkan 1.3/1.4, and matches the 16×16 CPU reference oracle skeleton within Spike `S2`'s tolerances.
  - `G3 (Closed `ScenePackage`)`: Exporting `.pldn` and rendering it via `palladiond --worker` in a zero-Python environment produces bit-identical output on the same architecture.
- **Edges:** `blocked-by: S1, S2, S3, S4`; `blocks: C2, C3, C4, C5, C6`.
- **Contracts:** Owns creation and initial freeze of `P1-X1` through `P1-X10`.
- **Design inheritance:** Root `D1`–`D10` (all `[binding]` clauses); `P1-D1`, `P1-D2`, `P1-D3`; incorporates verdicts from `S1`–`S4`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by S1, S2, S3, S4)`.

---

### Wave 2 — Parallel Phase-1 Studio Breadth

#### C2: 2D Curve Kernel, SVG Import, Kurzgesagt Tactile Compositor & 2D Puppet Rigging — `plan`

- **Purpose:** Deliver Kurzgesagt-class programmatic 2D illustration and animation capabilities on top of `C1`'s frozen IR and Sparse-Strips pipeline: full C++ CPU curve kernel, first-class SVG import, full Slang 2D Layer & Effects Compositor Graph, composable `TactileStyle`/`DesignToken` themes, and native 2D skeletal/puppet rigging.
- **Acceptance:**
  - CPU curve kernel (`cpp/curve/`) passes exact tests for arc-length trimming (`Create`/`Write`), dashing, parallel inset/offset strokes, planar cubic boolean ops (`Union`, `Subtract`, `Intersect`, `XOR`, `Fillet`), and minimum-transport topology-aware morphing without self-twisting.
  - SVG importer parses real multi-layer Kurzgesagt-style SVGs into animatable 2D node trees preserving element IDs, sRGB gradients, and spec-accurate isolated sRGB group compositing.
  - Slang 2D Layer Compositor renders multi-stop linear/radial/conic gradients, clipped internal shading & rim-highlight bands, procedural grain/halftone, blend modes, alpha/luma track mattes, separable/Kawase blur, glow, drop/inner shadow, displacement, and final per-sample coverage bitmask Sparse Strips—passing zero-conflation abutting-edge tests against the 16×16 CPU oracle.
  - `palladion.rig2d` delivers hierarchical bones, stateless 2-bone analytic IK, baked 240 Hz `StatefulDomain` FABRIK IK & critically-damped follow-through springs (cubic/Hermite interpolated), tapered/bendy Bezier limb strokes, and cage/mesh warp—passing bit-exact frame-300 shard parity.
- **Edges:** `blocked-by: C1`; `blocks: —` (feeds Phase-1 Recomposition).
- **Contracts:** `P1-X1, P1-X3, P1-X4, P1-X6, P1-X7, P1-X8`.
- **Design inheritance:** Root `D4, D5, D7, D10`; `P1-D1`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C3: Approach D Authoring Ergonomics, Manim Math Dialect & Data Charts/Diagrams — `plan`

- **Purpose:** Deliver the complete AI-agent-friendly Python authoring surface for 3Blue1Brown-class math and animated educational diagrams/charts, built cleanly over `C1`'s Composition IR, `ExprIR`, `palladion_rs`, and STN cue solver.
- **Acceptance:**
  - `Sequential` / `beat()` helper chains STN-constrained clips, marks canonical layout key poses, and emits did-you-mean diagnostics for accidental Manim CE idioms (`self.play`, `.points`, `get_value()`).
  - `palladion.math` delivers `MathTex` (automatic MiTeX AST structural tree-diff `MorphEquation`, term highlight, `Brace`, optional explicit tags, explicit `engine="tex"` opt-in plugin), `Axes`, `NumberPlane` (FP64 view-space tiling verified at 1,000× zoom without cache thrash), `ParametricCurve` (view-dependent adaptive `ExprIR` sampling), `ParametricSurface`, `RiemannRectangles`, `VectorField`, `MatrixTransform`, and `Graph`.
  - Key-pose discrete `avoid` (with swept-interval validity checks) + continuous per-frame `anchor_to` constraints, plus a Sugiyama layered Flowchart/Graph layout & orthogonal/spline edge router operate cleanly alongside `taffy` Flexbox/Grid.
  - `palladion.charts` renders animated `BarChart`, `LineChart`, `ScatterPlot`, `PieChart`, `FlowChart`, and `NodeGraph` with automatic tick formatting, collision-free labels, and smooth state transitions.
- **Edges:** `blocked-by: C1`; `blocks: —` (feeds Phase-1 Recomposition; consumes curve/style IR records frozen in `C1`).
- **Contracts:** `P1-X1, P1-X3, P1-X4, P1-X5, P1-X10`.
- **Design inheritance:** Root `D1, D4, D5, D6, D7`; `P1-D1`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C4: Production Tier-1 Forward PBR 3D, Multi-Pass Depth Peeling, glTF & Orthogonal 2D-in-3D — `plan`

- **Purpose:** Deliver production Blender-EEVEE-class Phase-1 3D rendering and mathematically exact 2D-in-3D integration across macOS Metal 4 and Linux Vulkan 1.3/1.4, aligned in OpenPBR materials and physical units for Phase-2 Tier-2 path-tracing continuity.
- **Acceptance:**
  - Forward OpenPBR Surface v1.1.2 shading with physical light units (Lumen/Candela/Nit for area/point/spot/directional lights + prefiltered HDRI IBL), physical camera exposure (EV100, focal length, aperture/DoF), Reversed-Z depth, cascaded/filtered shadow maps, and Multi-Pass Depth Peeling exact OIT (zero K-buffer/PPLL overflow).
  - Unified sub-frame jittered accumulation across shutter `[t_open, t_close]` delivers true 2D + 3D motion blur, DoF, AA, and per-sub-frame overlay depth occlusion (`mean(O_i) over TM(mean L)`), passing within Spike `S2`'s tolerances against the 16×16 CPU oracle on both Metal 4 and Vulkan.
  - glTF 2.0 importer converts Y-up to right-handed Z-up cleanly into animatable 3D node trees; `ParametricSurface` renders with exact `ExprIR` forward-mode AD normals.
  - Complete orthogonal 2D-in-3D: `Screen`, `PlanarInWorld` (public-domain Slug analytical rendering + footprint-matched Tier-0 texture; coplanar surface decals evaluated as host material layers), and `Curve3D` (camera-distance-scaled real geometric ribbons & world-space lit tubes), crossed with `DisplayReferred` vs. `SceneReferred` through OpenColorIO 2.6 (AgX, ACES 2.1, Rec.709/Display P3/PQ HDR10 with 203-nit graphics-white policy).
- **Edges:** `blocked-by: C1`; `blocks: —` (feeds Phase-1 Recomposition).
- **Contracts:** `P1-X4, P1-X6, P1-X7, P1-X8, P1-X10`.
- **Design inheritance:** Root `D6, D8, D9`; `P1-D1`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C5: Isolated `palladion-materializer`, GenAI Conditioning, Minimal Narration Mux, Zero-Copy Video I/O & Sharding — `plan`

- **Purpose:** Deliver the complete studio media, GenAI, minimal Phase-1 narration, zero-copy hardware video I/O, and multi-GPU Linux sharding pipeline under hard process/secret isolation.
- **Acceptance:**
  - Separate `palladion-materializer` binary enforces isolated provider credentials, explicit dollar/call spend budgets, `--proxy` placeholder plates, and `palladion.lock.json` keyed on stable semantic ID + Active-at-`t` Canonical Input Slice hash + frozen conditioning blob hash; upstream edits trigger `STALE_CONDITIONING` instead of silent re-spend; pluggable adapters ship for Seedance video, image gen, `GenSpeech` TTS (with optional forced-aligner fallback writing word cues into `palladion.lock.json`), and a deterministic mock provider for offline CI.
  - Strict acyclic materialization order (`GenSpeech` → locked cue manifest / Pass-2 IR → STN/Layout → opaque callables/TeX/`StatefulDomain` bakes → conditioning renders → `GenImage`/`GenVideo`) enforced with lint errors on duration mismatch residuals absorbed by `MediaNode` conform policies (`cadence`: nearest/frame_blend/speed_conform, `color_match`, `transition`: hard_cut/micro_crossfade/whip_blur).
  - Zero-copy GPU video decode & encode: Linux FFmpeg `AV_HWDEVICE_TYPE_VULKAN` (`AVVkFrame` semaphore handoff, NVIDIA multi-plane `host_image_copy` guard, NVDEC/NVENC & software mastering fallback) + macOS VideoToolbox `CVMetalTextureCache` (H.264/HEVC/ProRes 4444 alpha) + software mastering (`libx265`, `libsvtav1`, FFV1).
  - Bounded Phase-1 narration mux runs **once** at final concat (never per shard) supporting stem offset, gain, linear/equal-power fades, one EBU R128 loudness-normalization pass, and encoder priming compensation; closed-GOP `--frame-range` Linux shards concatenate glitch-free and match monolithic Linux renders bit-for-bit.
- **Edges:** `blocked-by: C1`; `blocks: —` (feeds Phase-1 Recomposition).
- **Contracts:** `P1-X1, P1-X2, P1-X3, P1-X8, P1-X9`.
- **Design inheritance:** Root `D3, D4, D9, D10`; `P1-D1`, `P1-D3`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C6: Production Two-Tier Agent Linter, Contact-Sheet/Slice Tooling, Daemon Hardening & Oracle CI Suite — `plan`

- **Purpose:** Harden the AI-agent self-correction loop, multi-tenant daemon safety, and cross-backend visual correctness CI suite so AI agents reliably produce defect-free videos in `<100 ms` warm iterations.
- **Acceptance:**
  - Layer-2 CPU swept-interval linter uses IR `SemanticRole` (`focal`, `label`, `decoration`, `backdrop`) and relations (`contains`, `labels`, `attached_to`) to accurately catch swept-interval collisions (without spamming false positives on Kurzgesagt illustrations), per-aspect safe frames (16:9 / 9:16), cap-height legibility, reading-time sufficiency, clip-boundary pops, never-visible elements, `PROPERTY_CONFLICT`, `DISPLAY_BEHIND_TRANSMISSIVE`, `STALE_CONDITIONING`, STN slack/infeasibility, and opaque-callable zoom-density warnings—each carrying stable node ID + Python `file:line`.
  - Layer-3 Rendered-AOV linter consumes `EntityID` + `VisibleCoverage` AOVs from any `RenderDelegate` to check WCAG text/backdrop luminance contrast, 3D focal occlusion ratios, and single-frame flicker.
  - `palladion contact-sheet` (labeled grid with timestamp, cue name, and optional ID/bbox overlay) and `palladion render-slice` hit `<100 ms` warm incremental turnaround via warm Accelerate-safe Python worker + `palladiond` IR-diff sessions.
  - Daemon hardening verified under automated adversarial tests: project-root path jail rejects escape paths; concurrent multi-agent jobs respect per-job VRAM quotas, timeouts, cancellation, `palladion_rs` panic/recursion containment, and GPU device-loss recovery.
  - Full 16×16 supersampled CPU oracle + cross-backend Metal 4 vs. Linux Vulkan visual regression suite + arm64/x86-64 Active-at-`t` hash & `1e-9` FP64 tolerance tests run cleanly in CI.
- **Edges:** `blocked-by: C1`; `blocks: —` (feeds Phase-1 Recomposition).
- **Contracts:** `P1-X2, P1-X4, P1-X6, P1-X10`.
- **Design inheritance:** Root `D3, D6, D10`; `P1-D1`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

---

## Cross-Child Contracts

Each Phase-1 contract operationalizes the corresponding permanent Root Contract (`X1`–`X10`). `C1` owns creation and initial freeze of all ten contracts (delivered at `C1.G1`/`C1.G2`); `C2`–`C6` consume them and coordinate any additive schema extensions through `docs/doperpowers/plans/phase1-interface-ledger.md` before executors start.

- **P1-X1 (implements Root `X1`):** `cpp/ir/schemas/*.fbs` + `cpp/ir/canonical_hash.{hpp,cpp}` + `cpp/ir/expr_ir.{hpp,cpp}` — immutable FlatBuffers wire schema, canonical versioned BLAKE3 hasher, 3 binding times (`Constant < RuntimeInput < Time`), selective float-escape enforcement, `ExprIR` + IR forward-mode AD, and closed `.pldn` `ScenePackage` format. Owned by `C1`; extended additively by `C2, C3, C4, C5`.
- **P1-X2 (implements Root `X2`):** `cpp/daemon/ipc_protocol.fbs` + `python/palladion/worker.py` + `python/palladion_materializer/` — hard 3-process isolation, Unix IPC IR-diff + `QueryIntrinsicBounds` + reverse `EvalOpaqueCallable` RPC, macOS Accelerate fork-safe worker, project-root path jail, VRAM/timeout/cancellation guard. Owned by `C1`; hardened by `C5, C6`.
- **P1-X3 (implements Root `X3`):** `cpp/eval/flicks.hpp` + `cpp/eval/stn_solver.{hpp,cpp}` + `cpp/eval/property_stack.{hpp,cpp}` + `cpp/eval/stateful_bake.{hpp,cpp}` — pure `int64_t` Flicks, convex integer-Flicks STN, structural `from_current()`, `PROPERTY_CONFLICT`, and 240 Hz cubic/Hermite `StatefulDomain` bakery. Owned by `C1`; consumed by `C2, C3, C5`.
- **P1-X4 (implements Root `X4`):** `cpp/eval/evaluated_scene.hpp` + `cpp/eval/frame_snapshot.hpp` — view-independent FP64 `EvaluatedScene` (same-arch bit-exact via `-ffp-contract=off` + deterministic reductions; `1e-9` cross-arch tolerance with threshold hysteresis) and shutter-interval `FrameSnapshot([t_open, t_close])`. Owned by `C1`; consumed by `C2, C3, C4, C6`.
- **P1-X5 (implements Root `X5`):** `rust/palladion_rs/include/palladion_rs.h` — stateless C-ABI exposing MiTeX AST→Typst (`SpanMode::Mapped`), bundled fonts, glyph outline extraction, and re-entrant `taffy` CSS Block/Flexbox/Grid under `catch_unwind`, timeouts, and `comemo::evict`. Owned by `C1` (prototyped in `S3`); consumed by `C3`.
- **P1-X6 (implements Root `X6`):** `cpp/render/render_delegate.hpp` — uniform delegate interface consuming `FrameSnapshot` and emitting color + `EntityID` + `VisibleCoverage` AOVs (implemented by Tier 0, Tier 1, and 16×16 CPU Oracle in Phase 1). Owned by `C1`; extended by `C2, C4, C6`.
- **P1-X7 (implements Root `X7`):** `cpp/render/color_pipeline.{hpp,cpp}` + `cpp/render/embedding_2d3d.hpp` — Geometry Embedding (`Screen`, `PlanarInWorld` Slug/texture, host-material coplanar decals, `Curve3D` ribbon/tube) × Radiometric Domain (`DisplayReferred`, `SceneReferred`), OpenColorIO 2.6 dual-domain AgX/EOTF/PQ-203-nit pipeline, `DISPLAY_BEHIND_TRANSMISSIVE`. Owned by `C1`; completed by `C2, C4`.
- **P1-X8 (implements Root `X8`):** `cpp/rhi/rhi_device.hpp` + `cpp/rhi/slang_compiler.{hpp,cpp}` — thin native Vulkan 1.3/1.4 (`VK_EXT_descriptor_heap` over Descriptor Indexing) and Metal 4 RHI + single-source Slang with per-target reflection, zero GPU `f64`, `[ForceUnroll]`. Owned by `C1`; consumed by `C2, C4, C5`.
- **P1-X9 (implements Root `X9`):** `cpp/ir/active_slice.{hpp,cpp}` + `palladion.lock.json` schema — acyclic Phase A materialization order, Active-at-`t` Canonical Input Slice hashing, frozen conditioning blobs, `STALE_CONDITIONING`, `MediaNode` conform policies, and bounded single-pass final narration mux. Owned by `C1` (hasher/slicer); completed by `C5`.
- **P1-X10 (implements Root `X10`):** `cpp/daemon/lint_schema.fbs` — right-handed Z-up meters world convention and structured JSON two-tier lint diagnostics (`code`, `severity`, `node_id`, `source_file`, `source_line`, `time_flicks`, `metrics`, `fix_hint`). Owned by `C1`; completed by `C3, C4, C6`.

## Ordering & Dependency Map

```
Wave 0 (all parallel):   [S1]   [S2]   [S3]   [S4]        [S5 (non-blocking -> P2)]
                           \     |      |     /
                            ▼    ▼      ▼    ▼
Wave 1 (seam freeze):   [C1: End-to-End Vertical Slice]
                         /    /    |     \     \
                        ▼    ▼     ▼      ▼     ▼
Wave 2 (all parallel): [C2] [C3]  [C4]   [C5]  [C6]
                         \    \    |     /     /
                          ▼    ▼   ▼    ▼     ▼
Recomposition:        [Phase 1 Scale Review & A1–A5 Showcase Verification]
```

- **Wave 0 (`S1`–`S5`):** Zero mutual dependencies; all five execute in parallel immediately after human approval. `S1`–`S4` answer every empirical seam unknown before `C1` writes production code; `S5` de-risks Phase 2 early without blocking `C1` or Phase 1 closure.
- **Wave 1 (`C1`):** Deliberately sequential bottleneck—freezing all ten contracts and proving one live rendered+linted frame on both Metal 4 and Vulkan prevents Wave-2 integration drift.
- **Wave 2 (`C2`–`C6`):** Fully parallelizable across five independent owners once `C1` freezes the seams (with `docs/doperpowers/plans/phase1-interface-ledger.md` coordinating any additive IR extensions).

## Verification

- **Phase 1 Composite Spec:** Self-review (traceability & zero placeholders) + independent technical review via `doperpowers:adversarial-reviewer` before human gate approval.
- **Wave-0 Spikes (`S1`–`S5`):** Verified by committed findings reports applying explicit promote/discard criteria; no branch merge into production code.
- **Wave-1 & Wave-2 Leaf Plans (`C1`–`C6`):** Each child authors its standalone execution plan under `docs/doperpowers/plans/` and gets an independent buildability review via `doperpowers:adversarial-reviewer` before implementation starts.
- **Wave-1 & Wave-2 Leaf Branches:** Whole-branch `doperpowers:review-code` at `high` rung for `C1`, `C4`, `C5` (core IR/RHI/color/security/media seams) and `medium` rung for `C2`, `C3`, `C6`.
- **Phase 1 Recomposition:** Mandatory **Scale Review** + full execution of Parent-Level Acceptance `A1`–`A5` on both macOS Apple Silicon (Metal 4) and Linux GPU (Vulkan 1.3/1.4), plus lineage verification of every child's `parent-pin` against the final revision of this spec.

## Risks & Mitigations

| Risk | Mitigation |
|---|---|
| `S1` finds macOS Accelerate unsafe even on clean pre-fork import | Switch warm Python builder from `fork()` zygote to pre-spawned idle worker processes (zero behavior change to `P1-X2`, measured directly in `S1`). |
| `S2` finds 4K per-sample bitmask Sparse Strips or `N × (peels + 1)` depth peeling exceeds frame budget | `S2` calibrates tile dimensions, preview vs. master `N`, and peel depth cap (with optional early-out / hybrid fallback) before `C1` freezes `RenderDelegate` defaults. |
| `S3` finds MiTeX AST lacks attribution for an obscure LaTeX macro or Slug hits an MSL 4.0 compiler quirk | `S3` identifies exact unsupported macros (routed to explicit `engine="tex"` opt-in with clear diagnostic) and verifies Slug Slang→MSL 4.0 on this M1 Max before `C1` starts. |
| Wave-2 parallel children (`C2`–`C6`) drift on additive FlatBuffers fields | Open `docs/doperpowers/plans/phase1-interface-ledger.md` before Wave-2 dispatch; reserve non-overlapping field ID ranges per child in `C1`. |
| Linux headless GPU environment unavailable locally during Mac dev | Run Vulkan 1.3/1.4 CI & oracle tests on Linux GPU cloud/devcloud runner (with CPU Lavapipe smoke-only fallback never substituting for real Vulkan GPU oracle gates in `A1`–`A4`). |

## Deferred / Out of Scope

**Deferred (owned by `P2`–`P5` in the Root Spec):**
- Tier-1.5/2 Hardware Path Tracing, MaterialX node graphs, OpenUSD/Alembic/OpenVDB/3DGS import, OpenSubdiv, Manifold CSG, 3D skeletal rigging, full Audio DSP/SFX/ducking/scrubbing, and post-AI perception passes (SAM2 matting, monocular depth, optical-flow 24→60 fps retiming) → `P2`.
- Jolt rigid bodies, GPU cloth/fluid/smoke/hair physics, and scientific PDE/high-cardinality particle & graph solvers → `P3`.
- Direct implicit/SDF/4D-sliced geometry, non-linear geodesic ray transport, and spectral/caustic integrators → `P4`.
- Client-side WASM+WebGPU Tier-0/1 `RenderDelegate` and optional light native preview window → `P5`.
- Dedicated syntax-highlighted code-diff / UI walkthrough widgets → post-Phase-1 backlog.

**Explicitly Out of Scope (Standing Exclusions):**
- DirectX 12 / Windows desktop backend (Root `X8`).
- Drop-in Manim CE `.points` emulation or mutable global `Scene` runtime (Root `D1`).
- Per-shard audio muxing or full DAW DSP inside Phase 1's minimal narration lane (Root `D9`).
- Silent fallback to external TeX/Tectonic (Root `D7`).
- Cross-architecture CPU bit-exactness via `CORE-MATH` Rust interposition (Root `D6`).

## Tracking Map

> **Approved Phase-1 cut baseline commit:** pending baseline commit & human gate approval.

| Child | Grain | Artifact | Status | Closing Evidence |
|---|---|---|---|---|
| `S1` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s1-findings.md` | `not-dispatched (dispatchable now)` | — |
| `S2` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s2-findings.md` | `not-dispatched (dispatchable now)` | — |
| `S3` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s3-findings.md` | `not-dispatched (dispatchable now)` | — |
| `S4` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s4-findings.md` | `not-dispatched (dispatchable now)` | — |
| `S5` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s5-findings.md` | `not-dispatched (dispatchable now)` | — |
| `C1` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c1-vertical-slice.md` | `not-dispatched (blocked-by S1, S2, S3, S4)` | — |
| `C2` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c2-2d-curve-kurzgesagt-rig.md` | `not-dispatched (blocked-by C1)` | — |
| `C3` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c3-math-ergonomics-charts.md` | `not-dispatched (blocked-by C1)` | — |
| `C4` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c4-tier1-pbr-2d3d.md` | `not-dispatched (blocked-by C1)` | — |
| `C5` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c5-materializer-genai-media.md` | `not-dispatched (blocked-by C1)` | — |
| `C6` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c6-linter-daemon-oracle.md` | `not-dispatched (blocked-by C1)` | — |

## Outcomes & Retrospective

Pending — written when Phase 1 closes after Scale Review and Parent-Level Acceptance `A1`–`A5` verification.
