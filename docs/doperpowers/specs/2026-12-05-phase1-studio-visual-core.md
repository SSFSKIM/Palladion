# Phase 1 — Studio Visual Core (2026-12-05)

> **Parent:** `docs/doperpowers/specs/2026-12-05-palladion-design.md`, child `P1`, `parent-pin: 33486f8f5316bd862f81ca0be38c02cce305effb (sha256:b322a26db2fe2cdf627786f6200be91ee445c22955226a178cae985269a5e0e6)`. **Level name:** Phase 1. Children dispatch per their grain hint, each carrying its section as its spec; every child artifact (plan, spike findings, ledger, PR, or ticket) opens by citing this document (path + child id + parent pin).

## Purpose

Build Palladion's first complete, production-usable AI-studio engine. When Phase 1 closes, an automated AI-studio pipeline can author a single declarative Python script combining narrated `GenSpeech` cues, Manim-vocabulary math visualizations, Kurzgesagt-styled 2D illustrations (vectors, imported SVGs, animated data charts, and 2D puppet rigs), Tier-1 Forward PBR 3D scenes with orthogonal 2D-in-3D math/labels, and Procedural→Generative conditioned Seedance/image-gen video cuts—iterate in sub-100 ms warm lint-and-contact-sheet loops, materialize external media under transactional budget and lockfile isolation, and output deterministic 4K60 narrated MP4s on both macOS Apple Silicon (Metal 4) and Linux GPU servers (Vulkan 1.3/1.4).

Phase 1 also freezes all ten permanent cross-phase contracts (`X1`–`X10` in the Root Spec) so Phases 2–5 plug in cleanly without rewriting the IR, evaluator, daemon, or RHI seams.

## Parent-Level Acceptance

Closing Phase 1 as a whole requires passing all five end-to-end checks on **both** macOS Apple Silicon (Metal 4) and Linux GPU (Vulkan 1.3/1.4):

1. **A1 — End-to-End Narrated Multi-Domain Showcase Render:**
   - Run `palladion-materializer materialize examples/p1_showcase.py --budget-usd 0 --provider mock` followed by `palladion lint examples/p1_showcase.py --strict` and `palladion render examples/p1_showcase.py --preset master-4k60 --out out/p1_showcase.mp4`.
   - The showcase script exercises: `GenSpeech` narration driving STN cues, `Sequential`/`beat()` chaining, `MathTex` structural AST tree-diff `MorphEquation`, FP64 deep-zoom `NumberPlane` (1,000× zoom), imported SVG + Kurzgesagt `TactileStyle` (clipped rim highlight, grain, soft shadow), animated `BarChart` + Sugiyama `FlowChart`, 2D puppet rig with stateless 2-bone IK + baked 240 Hz FABRIK & follow-through spring, Tier-1 Forward OpenPBR 3D glTF model + 12-layer translucent glass stack (exact unbounded Depth Peeling) + `PlanarInWorld` Slug equation + `Curve3D` ribbon + correlated sub-frame 2D/3D motion blur, and a Procedural→Generative conditioned `GenVideo` clip with cadence/color conform and micro-crossfade.
   - Expected result: `lint` exits 0 with zero errors; rendered 4K60 MP4 decodes cleanly via `ffprobe` with exact frame count, EBU R128 normalized stereo audio aligned within ±1 frame of visual cues (priming-compensated), and zero visual corruption.
2. **A2 — Sub-100 ms Warm Agent Edit-Lint-Preview Loop:**
   - With warm `palladiond` and warm Accelerate-safe Python builder active, modify one equation parameter and one layout gap in `examples/p1_showcase.py`, run `palladion lint --json` + `palladion contact-sheet --grid 4x3 --overlay-ids --out /tmp/sheet.png`.
   - Expected result: median warm incremental turnaround (Python diff → IPC → STN/layout/lint + 4×3 720p contact sheet PNG) is **< 100 ms** on local Apple M1 Max and Linux RTX/datacenter GPU, and every lint diagnostic includes stable semantic node ID and Python `file:line`.
3. **A3 — Transitive Conditioning Hash Portability & Bit-Exact Raw/Master Shard Parity:**
   - **Conditioning hash tests:** On a built `ScenePackage` distributed from macOS arm64 to Linux x86-64 (and on pure authored-literal independent builds), the transitive Active-at-`t` Canonical Input Slice hash is **bit-identical** across hosts. Mutating a contributing off-time neighbor keyframe on an interpolated track or an ended `from_current()` predecessor **changes** the hash and emits `STALE_CONDITIONING` without regenerating media; mutating a disjoint off-time key on the **same track** outside the interpolation stencil leaves the hash **unchanged**. On equivalent input IR graphs, `EvaluatedScene` coordinates agree across arm64 and x86-64 within `1e-9` FP64 tolerance with zero flipped discrete layout/lint decisions (exact IEEE-754 canonical hashing with zero lossy quantization catches visible small-literal branch flips such as `1e-8` vs. `2e-8`; cross-host portability for host-computed scripts relies on distributing the build-once `ScenePackage`).
   - **Raw-frame & master delivery shard parity:** On a pinned Linux GPU/driver/binary profile, render `p1_showcase.py` in two stateless lossless shards (`--frame-range 0:300` and `--frame-range 300:600`, spanning a moving baked FABRIK/spring rig) and concatenate + run a single final delivery encode + final audio mux; compare raw uncompressed shard frames (including frame 300) AND the final decoded master MP4 against a monolithic `0:600` lossless→final-encode render on the same pinned profile: **bit-identical raw frames and bit-identical decoded master frames**. Also verify fast parallel constant-QP `--segment-frames` lossy sharding matches a segment-reset monolithic encode bit-for-bit on the same pinned profile.
4. **A4 — Visual Correctness Against 16×16 Supersampled CPU Oracle:**
   - Run `ctest --preset release -L oracle` on both Metal 4 and Vulkan 1.3/1.4 covering: abutting flat SVG shapes (`PSNR >= 48 dB` / `max abs linear error <= 0.005`, zero background-bleed conflation under final per-sample bitmask Sparse Strips), `Screen` and `PlanarInWorld` `DisplayReferred` exact hex color preservation (zero AgX shift), `SceneReferred` OpenPBR + AgX tone-mapping + exact 12-layer Depth Peeling OIT, correlated uncovered-HDR resolve passing BOTH an HDR moving-highlight no-overlay fixture (`TM(mean_i(L_i))`, verifying zero early tone-mapping) AND the two-sample `0.50` partial-occlusion counterexample plus `PSNR >= 42 dB` on partially occluded motion-blurred overlays, PQ/HDR10 203-nit graphics-white output, opaque label contrast over a varying checkerboard backdrop + 50%-occluded focal 3D sphere via the 4-channel `X6` AOVs, and `DISPLAY_BEHIND_TRANSMISSIVE` lint detection.
5. **A5 — Closed `ScenePackage`, Three-Role Security & Transactional Spend Isolation:**
   - Export a post-materialization `ScenePackage` (`.pldn`)—originally built from a scene containing mock speech cues, an opaque Python callable, and a baked `StatefulDomain` spring—and render it inside an environment with **no Python interpreter installed** and **network disabled**: raw frames match the local render bit-for-bit.
   - Automated adversarial tests verify: (a) untrusted agent IR referencing paths outside declared project roots is rejected by `palladiond`; (b) agent Python cannot read `palladion-materializer` provider secrets; (c) calling `float()`/`bool()` on `Time`, `RuntimeInput`, unresolved container `placed_bounds`, unmaterialized `GenSpeech` duration, or cold-cache `MathTex(engine="tex").intrinsic_width` (`UNMATERIALIZED_EXTERNAL_TEX`) raises a structured fix diagnostic, while `float(eq.intrinsic_width)` on a `Constant` in-daemon `MathTex` succeeds via cached IPC and produces a closed IR; (d) `Time * RuntimeInput` entering a baked sink is rejected with `RUNTIME_INPUT_IN_BAKED_SINK`; (e) Pass-2 speech mutation is rejected with `SPEECH_REQUEST_DRIFT`; (f) concurrent `--refresh` races cannot exceed the budget ledger, two distinct concurrent successful paid requests both persist in `palladion.lock.json` even across a simulated crash between DB commit and lock projection, and a dropped provider reply enters `UNKNOWN_PENDING_RECONCILE` without resubmitting.

## Design

Phase 1 inherits all binding decisions `D1`–`D10` and permanent contracts `X1`–`X10` from `docs/doperpowers/specs/2026-12-05-palladion-design.md`. Below are the Phase-1-specific structural commitments that bind sibling children `S1`–`S5` and `C1`–`C6`.

### P1-D1. Repository & Build Topology

- **`[binding — shared by C1–C6 so parallel Wave-2 branches compose without merge conflicts]`** Monorepo layout frozen by `C1`:
  - `cpp/ir/` — FlatBuffers schemas (`schemas/*.fbs`), canonical versioned BLAKE3 hasher, transitive Active-at-`t` slicer (exact canonical IEEE-754 bit serialization, zero lossy quantization), transitive `{has_runtime_input, has_time}` sink validator, `ExprIR` + IR-level forward-mode AD.
  - `cpp/eval/` — Flicks clock, convex STN cue solver, Property Track Stack, `EvaluatedScene`, shutter-interval `FrameSnapshot`, key-pose/continuous layout orchestrator, `StatefulDomain` bakery (240 Hz cubic/Hermite).
  - `cpp/curve/` — CPU curve kernel (arc-length trim, dash, offset, planar cubic booleans, topology-aware morphing, SVG parser/importer).
  - `cpp/render/` — `RenderDelegate` interface (4-channel diagnostic AOVs), Render Graph (barrier batching + transient aliasing), C++23 SIMD Sparse Strips (analytic + per-sample bitmask), Slang 2D Layer Compositor, Clean Tier-1 Forward OpenPBR + exact unbounded/preview Depth Peeling + correlated Sub-Frame Accumulator, Public-Domain Slug `InWorldCard`, OpenColorIO 2.6 Dual-Domain pipeline, and **core 16×16 supersampled CPU Reference Oracle engine + baseline fixture harness**.
  - `cpp/rhi/` — Thin Native RHI (`vulkan/` using `volk`+`VMA`+`VK_EXT_descriptor_heap`, `metal/` using `metal-cpp`/ObjC++ Metal 4, `slang/` using `libslang` per-target reflection + pipeline cache).
  - `cpp/media/` — FFmpeg `AV_HWDEVICE_TYPE_VULKAN`, VideoToolbox `CVMetalTextureCache`, lossless shard intermediates (`FFV1`) + constant-QP reset-segment encode mode + software mastering encoders, single-pass final narration muxer (offset/gain/fades/EBU R128/priming).
  - `cpp/daemon/` — `palladiond` IPC/gRPC service, project-root path jail, VRAM/timeout/cancellation guard, Layer-2 & Layer-3 linter, contact-sheet & slice renderers, stateless shard worker mode.
  - `rust/palladion_rs/` — Isolated Rust C-ABI static library (`typst` + `mitex` AST emitter with `SpanMode::Mapped` + `ttf_parser` + bundled exact-version Latin/Math/Mono/CJK fonts + re-entrant `taffy` CSS Block/Flexbox/Grid).
  - `shaders/` — Single-source Slang modules (2D compositor, Slug, Tier-1 OpenPBR, Depth Peeling, correlated sub-frame resolve, 4-channel diagnostic AOVs).
  - `python/palladion/` — Approach D Python SDK (`ir`, `expr`, `math`, `gfx2d`, `charts`, `rig2d`, `scene3d`, `themes`, `genai`, `audio`, `cli`, `worker` warm Accelerate-safe builder) + `palladion_materializer/` (strictly separate package/entrypoint holding provider adapters, forced-aligner fallback, durable `palladion.budget.db` spend guard, Pass-2 speech drift check, and atomic `palladion.lock.json` manager).
  - `spikes/` — Isolated, labeled Wave-0 spike prototypes (`s1_expr_ipc/`, `s2_strips_peel/`, `s3_rs_slug/`, `s4_stn_determinism/`, `s5_metal_rayquery/`), never linked into production binaries unless explicitly promoted in a hardening milestone.
  - `tests/` — Unit, determinism, security, 16×16 CPU oracle, cross-backend Metal/Vulkan visual regression, and studio showcase suites.
- Build system (advisory): CMake 3.28+ / Ninja + explicit Cargo custom target building `palladion_rs` as a static archive linked into `palladiond`, with C++23 `-ffp-contract=off -fno-fast-math` on `cpp/eval/` and `cpp/ir/`.

### P1-D2. Sequencing Rule — Spikes → Vertical Slice → Parallel Breadth

- **`[binding — prevents building Wave-2 breadth atop unverified seams]`**
  1. **Wave 0 (`S1`–`S5`):** All five spikes run in parallel first. `S1`–`S4` gate `C1`; `S5` is an early Phase-2 gate and does **not** block `C1` or Phase 1 closure. Every spike writes findings under `docs/doperpowers/ledgers/2026-12-05-p1-<id>-findings.md` with pre-registered pass/fail bars and explicit promote/discard verdicts that may trigger upward revision before `C1` starts.
  2. **Wave 1 (`C1`):** One cohesive Vertical Slice freezes every cross-child contract (`P1-X1`–`P1-X10`), ships the core 16×16 CPU Reference Oracle engine, exercises real mock speech/reverse-RPC/baked-spring/4-channel-AOV seams end-to-end on both Metal 4 and Vulkan, and verifies preview latency budget before any Wave-2 child starts.
  3. **Wave 2 (`C2`–`C6`):** Five independent subsystem children fan out in parallel against `C1`'s frozen contracts and core oracle harness (zero Wave-2 inter-dependencies; integrated multi-renderer golden checks close at Phase-1 Recomposition). Before the first Wave-2 executor starts, open `docs/doperpowers/plans/phase1-interface-ledger.md` if any two Wave-2 children extend a shared IR schema or C-ABI header concurrently.

### P1-D3. IPC, Wire Framing & Materializer Separation (Advisory Means, Binding Boundaries)

- Local IPC between Sandboxed Python Builder and `palladiond` (advisory): length-prefixed FlatBuffers over Unix domain socket (`$XDG_RUNTIME_DIR/palladiond.sock` / `$TMPDIR`), with stateful session IDs accepting incremental IR-diff patches, synchronous `QueryIntrinsicBounds` RPC (for `Constant` geometry), and reverse `EvalOpaqueCallable` RPC callbacks. Linux cluster workers use gRPC over TCP/Unix socket consuming immutable `ScenePackage` files.
- **`[binding — enforces Root X2 security isolation]`** `palladion-materializer` ships as a distinct CLI/service binary (`palladion-materializer`) whose process environment alone receives external API credentials; `palladion` builder processes strip/refuse provider secret access and fail fast if asked to execute unbudgeted external API calls directly.

---

## Children

### Wave 0 — De-Risking Spikes (Deliverable = Findings, Never a Merge)

#### S1: `ExprIR` Tracing, Selective Float-Escape, IR-AD & Warm Accelerate-Safe Python IPC — `spike (findings, never a merge)`

- **Purpose:** Retire Unknown `U1`: prove that Approach D Python tracing (`__array_ufunc__` + explicit `__array_function__` allowlist + selective float-escape allowing `Constant`/intrinsic IPC queries while rejecting `Time`/`RuntimeInput`/placed-bounds/unmaterialized cues), IR-level forward-mode AD, and a warm preloaded CPU-only Python worker talking over Unix IPC to a warm C++ stub daemon stay well within their explicit share of `A2`'s `<100 ms` turnaround budget without macOS Accelerate `fork()` UB.
- **Acceptance:** Committed findings report (`docs/doperpowers/ledgers/2026-12-05-p1-s1-findings.md`) with pre-registered pass/fail bars:
  - **Latency share bar:** On a representative **200-node scene diff** (modifying an equation parameter, an `ExprIR` plot, and a layout gap), warm Python diff + Unix IPC + C++ `ExprIR`/STN evaluation must achieve **`<= 20 ms` p95** on this Apple M1 Max (leaving `80 ms` for layout, lint, 12 preview views, and PNG encode); exceeding `20 ms` p95 triggers architecture revision (e.g., binary incremental builder / protocol redesign) before `C1`.
  - **Fork-safety bar:** 100 consecutive post-fork NumPy array/BLAS invocations from a pre-forked macOS arm64 zygote (zero pre-fork BLAS compute) with zero hangs/crashes—or explicit discard verdict selecting pre-spawned idle worker processes instead of `fork()`.
  - **Tracing & AD bar:** Verified trace matrix (`__array_ufunc__` + `__array_function__` allowlist), IR forward-mode AD vs. finite-difference error `< 1e-6`, `Constant` intrinsic IPC float query working, and `Time`/`RuntimeInput`/`placed_bounds`/unmaterialized-cue float-escape raising exact fix diagnostics.
- **Edges:** `blocked-by: —`; `blocks: C1`.
- **Contracts:** `P1-X1, P1-X2`.
- **Design inheritance:** Root `D1, D3, D4`; `P1-D3`.
- **Required:** required for parent acceptance (knowledge gate for `C1`).
- **Status:** `not-dispatched (dispatchable now — after human gate)`.

#### S2: C++23 SIMD Sparse Strips, Correlated Overlay Resolve & Exact Depth Peeling — `spike (findings, never a merge)`

- **Purpose:** Retire Unknown `U2`: benchmark C++23 SIMD Sparse Strips (preview analytic vs. final per-sample coverage bitmask mode) at 4K on $10^4$ animated paths + 50 filtered Kurzgesagt layers against a **pre-registered resource envelope and independent quality bound**, validate correlated per-sub-frame overlay resolve against the exact `0.50` two-sample counterexample, and benchmark preview-capped vs. exact unbounded master Depth Peeling on a **12-layer translucent stack** on M1 Max Metal 4 and Linux Vulkan.
- **Acceptance:** Committed findings report (`docs/doperpowers/ledgers/2026-12-05-p1-s2-findings.md`) evaluated against **pre-registered pass/fail bars** (failure reopens the rendering architecture rather than relaxing the bar):
  - **Resource envelope bar:** 4K 10⁴-path + 50-filtered-layer frame achieves **`< 40 ms` CPU strip generation** across available cores and **`< 1.5 GB` peak aliased GPU VRAM** on M1 Max and Linux GPU (determining exact tile dimensions for `C1`).
  - **Conflation-free quality bar:** Final per-sample bitmask Sparse Strips achieves **`PSNR >= 48 dB` and `max abs linear error <= 0.005`** on abutting flat SVG edges against the 16×16 supersampled CPU oracle (zero 25% background-bleed seam).
  - **HDR motion-blur & correlated overlay bar:** Independent of performance calibration, passes BOTH: (a) an **HDR moving-highlight no-overlay fixture** verifying `TM(mean_i(L_i))` against the 16×16 CPU oracle (proving zero early tone-mapping of HDR motion blur/DoF), AND (b) **both** two-sample partial-occlusion cases via `mean_i(O_i) + W_bg * TM(L_uncovered)`—`(White, Black) → 0.50` AND `(Black, White) → 1.00` under static-3D caching (proving uniform-only resolved caching never collapses swapped sub-sample backgrounds to `0.50`!)—plus **`PSNR >= 42 dB`** on a partially occluded motion-blurred overlay.
  - **Exact transparency, adaptive `N`, static caching & WGSL compile bar:** Tests a **12-layer translucent stack** with opaque-once + translucent-only scissored peeling: Preview mode (4–8 peel cap) emits `PEEL_CAP_EXCEEDED`; Master Exact OIT mode iterates via hardware occlusion query until 0 remaining fragments (rendering all 12 layers accurately). Measures: (a) selective static-3D beat reuse (`0` 3D passes on uniform-coverage tiles while 2D equations move across a static 3D scene; benchmarks sparse tile-masked re-render at `N_aa` spatial × `K` temporal overlay steps vs. sparse per-tile sample retention on non-uniform edge tiles within `< 1.5 GB` VRAM, verifying zero boundary seam against cached uniform tiles), (b) adaptive `N(frame)` (`N_aa = 4` on static frames scaling up to `N = 16` only on fast motion/DoF, verifying zero static→moving AA transition pop using nested Sobol/Halton prefixes), (c) translucent-only scissored peel cost across `N ∈ {1, 4, 8, 16}` on Metal 4 and Vulkan (triggering Dual Depth Peeling as a native Vulkan/Metal fast path if dynamic translucent peeling still dominates worst-case frame time), and (d) `slangc -target wgsl` + `tint`/`naga` validation of all Tier 0/1 prototype shaders.
- **Edges:** `blocked-by: —`; `blocks: C1`.
- **Contracts:** `P1-X6, P1-X7, P1-X8`.
- **Design inheritance:** Root `D7, D8, D9, D10`.
- **Required:** required for parent acceptance (knowledge gate for `C1`).
- **Status:** `not-dispatched (dispatchable now — after human gate)`.

#### S3: MiTeX AST-to-Typst (`SpanMode::Mapped`), Re-Entrant `taffy` Containment & Public-Domain Slug in Slang — `spike (findings, never a merge)`

- **Purpose:** Retire Unknown `U3`: prove the isolated Rust `palladion_rs` C-ABI architecture (direct MiTeX AST-to-Typst codegen with `SpanMode::Mapped`, bundled fonts, re-entrant `taffy` ↔ C++ ↔ `typst` measurement, AND **three distinct crash/hang/OOM containment mechanisms**), and prove public-domain Slug MIT reference shaders compile through `libslang` with per-target reflection to both SPIR-V 1.6 and Metal 4 MSL for perspective `PlanarInWorld` cards.
- **Acceptance:** Committed findings report (`docs/doperpowers/ledgers/2026-12-05-p1-s3-findings.md`) with pre-registered pass/fail bars:
  - **Typesetting & AST bar:** Prototype compiles 20 representative `amsmath` equations (fractions, nested roots, matrices, aligned blocks, CJK+inline math) in `< 2 ms` warm with verified AST subtree IDs on every glyph AND every synthesized fraction bar/delimiter.
  - **Re-entrancy bar:** `taffy` Flexbox + CSS Grid named-areas test invokes C++ measure callbacks calling back into `typst` cleanly with zero deadlock/UB.
  - **Three distinct containment bars (each immediately followed by a successful independent job in the same daemon process):** (1) intentional Rust panic caught cleanly via `catch_unwind`; (2) non-panicking infinite loop / exponential Typst macro expansion terminated cleanly within a 250 ms deadline; (3) excessive memory allocation tripped cleanly by an allocation limit (e.g., 128 MB per job) without crashing or leaking memory in the host process. **If any of (1)–(3) fails in-process, `S3` MUST reopen in-process containment** to a daemon-owned recyclable helper worker (inside the daemon trust domain per Root `X2`), and MUST prove BOTH the re-entrant `taffy`↔C++↔`typst` measure callback AND all three containment + healthy-follow-up fixtures **over that actual helper transport** before `C1` freezes `P1-X5`.
  - **Slug Slang bar:** Public-domain Slug renders a perspective-tilted 3D equation card cleanly through `libslang` per-target reflection on both this M1 Max (Metal 4) and Linux Vulkan 1.3/1.4 AND validates cleanly via `slangc -target wgsl` + `tint`/`naga`, pinning exact `palladion_rs.h` signatures and `ParameterBlock` Slang binding layouts for `C1`.
- **Edges:** `blocked-by: —`; `blocks: C1`.
- **Contracts:** `P1-X5, P1-X7, P1-X8`.
- **Design inheritance:** Root `D2, D7, D8, D9`.
- **Required:** required for parent acceptance (knowledge gate for `C1`).
- **Status:** `not-dispatched (dispatchable now — after human gate)`.

#### S4: Integer-Flicks Convex STN, Transitive Active-at-`t` Slicing & Baked `StatefulDomain` Shard Parity — `spike (findings, never a merge)`

- **Purpose:** Retire Unknown `U4`: validate the integer-Flicks convex L2 STN solver + structural `from_current()`, prove the **transitive** Active-at-`t` Canonical Input Slice pruner on paired off-time mutation tests, clarify independent-build vs. build-once cross-arch behavior empirically, and verify 240 Hz cubic/Hermite baked `StatefulDomain` frame-300 raw shard parity.
- **Acceptance:** Committed findings report (`docs/doperpowers/ledgers/2026-12-05-p1-s4-findings.md`) with pre-registered pass/fail bars:
  - **STN bar:** `< 1 ms` solve on 1,000 cues, exact negative-cycle conflict blame, deterministic integer-Flicks tie-break, and structural `from_current()` resolution across cue shifts.
  - **Paired transitive Active-at-`t` slice tests:** (a) mutating a contributing off-time neighbor keyframe on an interpolated camera track OR an ended clip feeding `from_current()` / baked spring **changes** the hash; (b) mutating a disjoint off-time keyframe on the **same track** outside the interpolation stencil leaves the hash **bit-identical**.
  - **Exact hashing & cross-architecture tests (macOS arm64 vs. Linux x86-64):** (a) visible small-literal branch-flip regression test changing an active literal from `1e-8` to `2e-8` on `p.where(x > 1.5e-8, white, black)` AND changing `-0.0` to `+0.0` on `atan2(y, -1)` **must** produce different exact-IEEE-754 Active-at-`t` hashes (proving zero lossy quantization and signed-zero fidelity); (b) a build-once distributed `ScenePackage` (from a script containing a computed Python constant, an intrinsic query, and a baked track) reproduces bit-identical conditioning hashes across both hosts; (c) on **equivalent input IR graphs**, macOS arm64 and Linux x86-64 `EvaluatedScene` coordinates agree within `< 1e-9` FP64 under `-ffp-contract=off` (while explicitly documenting that scripts with host-dependent computed literals/branches rely on build-once `ScenePackage` distribution).
  - **Shard parity bar:** 240 Hz baked spring/FABRIK track sampled at 25 fps, 23.976 fps, and 60 fps shutter intervals produces **bit-identical** frame-300 raw outputs across shards `[0..299]`/`[300..599]` vs. monolithic `[0..599]` on the same architecture.
- **Edges:** `blocked-by: —`; `blocks: C1`.
- **Contracts:** `P1-X1, P1-X3, P1-X4, P1-X9`.
- **Design inheritance:** Root `D4, D5, D6, D10`.
- **Required:** required for parent acceptance (knowledge gate for `C1`).
- **Status:** `not-dispatched (dispatchable now — after human gate)`.

#### S5: On-Device Metal 4 & Linux Vulkan Slang Inline `RayQuery` Correctness & Benchmark (Early Phase-2 Gate) — `spike (findings, never a merge)`

- **Purpose:** Retire Unknown `U5` early (non-blocking for Phase 1): prove **intersection correctness** and benchmark Slang inline `RayQuery` against `MTL4AccelerationStructure` on this Apple M1 Max and `VK_KHR_ray_query` on Linux Vulkan using per-target Slang reflection, determining whether pure Slang `RayQuery` holds for `P2` or triggers Root `X8`'s narrow pre-authorized native MSL ray-intersection leaf exception.
- **Acceptance:** Committed findings report (`docs/doperpowers/ledgers/2026-12-05-p1-s5-findings.md`) containing:
  - **Correctness bar:** Deterministic known hit/miss scene (3 triangles + 1 sphere proxy at known coordinates) verifying exact hit/miss booleans, triangle/instance IDs, and hit distances within **`1e-5`** on BOTH Apple M1 Max Metal 4 and Linux Vulkan (a shader returning all misses fails immediately).
  - **Fixed timing workload:** 1080p 50k-triangle Cornell/glass scene measured at 1 SPP and 4 SPP on M1 Max and Linux Vulkan, with exact Slang version pinned.
  - **Governance verdict:** Explicit promote-pure-Slang verdict OR invocation of `X8`'s narrow pre-authorized native MSL ray-intersection leaf exception (strictly BVH traversal returning `HitInfo`, zero shading logic; any broader split explicitly flagged as requiring Root Spec revision before `P2` opens).
- **Edges:** `blocked-by: —`; `blocks: P2` (explicitly does **not** block `C1` or Phase 1 closure!).
- **Contracts:** `P1-X8`.
- **Design inheritance:** Root `D8, D9`.
- **Required:** conditional — non-blocking for Phase 1 closure (Phase 1 closes regardless of `S5` outcome; `S5` findings gate `P2` dispatch).
- **Status:** `not-dispatched (dispatchable now — after human gate)`.

---

### Wave 1 — Frozen Seams Vertical Slice

#### C1: End-to-End Vertical Slice — Core IR, `palladiond`, Thin RHI, Core Oracle & Live Media/RPC/Bake Seams — `plan`

- **Purpose:** Establish the build system (`P1-D1`), ship the **core 16×16 supersampled CPU Reference Oracle engine + baseline fixtures** (so Wave-2 render children `C2` and `C4` verify independently in parallel), and freeze EVERY permanent Phase-1 cross-child contract (`P1-X1`–`P1-X10`) by exercising **all** live seams—including stub materializer/speech manifest exchange, reverse opaque-callable RPC (plus timeout/failure survival), baked `StatefulDomain`, 4-channel diagnostic AOVs, transitive `RuntimeInput` checking, and Metal 4 + Vulkan rendering—before Wave-2 breadth fans out.
- **Acceptance:**
  - `G1 (Build, IR, Transitive Binding Times & STN)`: CMake/Ninja C++23 + Cargo `palladion_rs` (reflecting `S3`'s containment verdict) + Python `palladion` build cleanly on macOS arm64 and Linux x86-64. FlatBuffers schema + canonical versioned BLAKE3 hasher + transitive Active-at-`t` slicer + `ExprIR` (CPU SIMD + IR forward-mode AD + Slang emitter) + Flicks convex STN + Property Track Stack (`PROPERTY_CONFLICT`, structural `from_current()`) + `EvaluatedScene` / shutter-interval `FrameSnapshot` + `RenderDelegate` (4-channel AOVs) compile and pass unit tests—including **mixed `Time * RuntimeInput` → forbidden-bake rejection (`RUNTIME_INPUT_IN_BAKED_SINK`)** AND a closed `.pldn` test proving a `RuntimeInput` slider live-updates an `ExprIR` curve without re-running Python.
  - `G2 (Live End-to-End Vertical Slice + Media/RPC/Bake Seams + Core Oracle)`: A thin end-to-end fixture combining: (a) stub `palladion-materializer` + mock speech cue manifest exchange, (b) one `MathTex` equation (`palladion_rs` MiTeX AST + `SpanMode::Mapped`) + one `taffy` Flexbox/Grid container + one `Constant` intrinsic width query (`float(eq.intrinsic_width)`), (c) one `ExprIR` animated curve + one reverse `EvalOpaqueCallable` sandbox RPC (plus a separate timed-out/failed callback test proving structured error reporting and daemon survival), (d) one minimal baked 240 Hz `StatefulDomain` 1D spring, (e) one Tier-1 PBR 3D cube + `PlanarInWorld` Slug card + opaque `Screen` `DisplayReferred` label over a checkerboard backdrop + a 50%-occluded focal sphere executes through Sandboxed Python → Unix IPC → `palladiond` (path-jailed) → Sparse Strips minimal 2D + minimal Forward PBR + Dual-Domain OCIO → all four `P1-X6` diagnostic AOVs (`EntityID`, `VisibleCoverage`, `UnoccludedProjectedCoverage`, pre-overlay `BackdropRadiance`) → basic Layer-2/3 `scene.lint()` → FFmpeg MP4 on **both** Metal 4 and Vulkan 1.3/1.4 (with every Tier-0/1 Slang shader also passing the `slangc -target wgsl` + `tint`/`naga` CI compile gate), matching `C1`'s **core 16×16 supersampled CPU Reference Oracle** within `S2`'s pre-registered bounds.
  - `G3 (Closed ScenePackage Replay & Integrated Preview Latency Checkpoint)`: Exporting `G2`'s fixture (including its mock speech cues, sampled opaque callable, and baked 1D spring) to `.pldn` and rendering via `palladiond --worker` with the Python worker completely stopped produces bit-identical raw frames on the same architecture. Integrated warm edit→IR-diff→lint→preview checkpoint confirms latency stays comfortably within `A2`'s `<100 ms` envelope.
- **Edges:** `blocked-by: S1, S2, S3, S4`; `blocks: C2, C3, C4, C5, C6`.
- **Contracts:** Owns creation and initial freeze of `P1-X1` through `P1-X10` (plus core 16×16 CPU Reference Oracle harness).
- **Design inheritance:** Root `D1`–`D10` (all `[binding]` clauses); `P1-D1`, `P1-D2`, `P1-D3`; incorporates verdicts from `S1`–`S4`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by S1, S2, S3, S4)`.

---

### Wave 2 — Parallel Phase-1 Studio Breadth

#### C2: 2D Curve Kernel, SVG Import, Kurzgesagt Tactile Compositor & 2D Puppet Rigging — `plan`

- **Purpose:** Deliver Kurzgesagt-class programmatic 2D illustration and animation capabilities on top of `C1`'s frozen IR, Sparse-Strips pipeline, and core 16×16 CPU Reference Oracle: full C++ CPU curve kernel, first-class SVG import, full Slang 2D Layer & Effects Compositor Graph, composable `TactileStyle`/`DesignToken` themes, and native 2D skeletal/puppet rigging.
- **Acceptance:**
  - CPU curve kernel (`cpp/curve/`) passes exact tests for arc-length trimming (`Create`/`Write`), dashing, parallel inset/offset strokes, planar cubic boolean ops (`Union`, `Subtract`, `Intersect`, `XOR`, `Fillet`), and minimum-transport topology-aware morphing without self-twisting.
  - SVG importer parses real multi-layer Kurzgesagt-style SVGs into animatable 2D node trees preserving element IDs, sRGB gradients, and spec-accurate isolated sRGB group compositing.
  - Slang 2D Layer Compositor renders multi-stop linear/radial/conic gradients, clipped internal shading & rim-highlight bands, procedural grain/halftone, blend modes, alpha/luma track mattes, separable/Kawase blur, glow, drop/inner shadow, displacement, static-interval caching of unchanged 2D CPU strips and GPU offscreen layer textures across frames, WGSL compile-gate validation of all 2D compositor Slang shaders, and final per-sample coverage bitmask Sparse Strips—verified directly against `C1`'s core 16×16 CPU Reference Oracle (`PSNR >= 48 dB`, `max abs linear error <= 0.005` on abutting SVG edges, zero conflation bleed).
  - `palladion.rig2d` delivers hierarchical bones, stateless 2-bone analytic IK, baked 240 Hz `StatefulDomain` FABRIK IK & critically-damped follow-through springs (cubic/Hermite interpolated), tapered/bendy Bezier limb strokes, and cage/mesh warp—passing bit-exact frame-300 raw shard parity.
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
  - **End-to-end Phase-A layout & cold-cache TeX tests:** (a) calling `float(MathTex(..., engine="tex").intrinsic_width)` on a cold cache during Pass 1 raises `UNMATERIALIZED_EXTERNAL_TEX`, while once cached in the project asset store it returns exact concrete width; (b) an `engine="tex"` opt-in equation placed inside a `taffy` Flexbox row measures in Step 4 (Early Intrinsic Measurement) and lays out cleanly in Step 5; (c) an auto-sized container wrapping a view-dependent opaque Python callable raises `LAYOUT_SAMPLE_CYCLE` when `declared_bounds` is omitted and schedules cleanly through the full pipeline when `declared_bounds` is declared.
  - Key-pose discrete `avoid` (with swept-interval validity checks) + continuous per-frame `anchor_to` constraints, plus a Sugiyama layered Flowchart/Graph layout & orthogonal/spline edge router operate cleanly alongside `taffy` Flexbox/Grid.
  - `palladion.charts` renders animated `BarChart`, `LineChart`, `ScatterPlot`, `PieChart`, `FlowChart`, and `NodeGraph` with automatic tick formatting, collision-free labels, and smooth state transitions.
- **Edges:** `blocked-by: C1`; `blocks: —` (feeds Phase-1 Recomposition; consumes curve/style IR records frozen in `C1`).
- **Contracts:** `P1-X1, P1-X3, P1-X4, P1-X5, P1-X10`.
- **Design inheritance:** Root `D1, D4, D5, D6, D7`; `P1-D1`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C4: Production Tier-1 Forward PBR 3D, Exact Depth Peeling, glTF & Orthogonal 2D-in-3D — `plan`

- **Purpose:** Deliver production Blender-EEVEE-class Phase-1 3D rendering and mathematically exact 2D-in-3D integration across macOS Metal 4 and Linux Vulkan 1.3/1.4, aligned in OpenPBR materials and physical units for Phase-2 Tier-2 path-tracing continuity.
- **Acceptance:**
  - Forward OpenPBR Surface v1.1.2 shading with physical light units (Lumen/Candela/Nit for area/point/spot/directional lights + prefiltered HDRI IBL), physical camera exposure (EV100, focal length, aperture/DoF), Reversed-Z depth, cascaded/filtered shadow maps, and Multi-Pass Depth Peeling: Preview mode respects its peel cap and emits `PEEL_CAP_EXCEEDED` on overflow; Master Exact OIT mode runs via hardware occlusion queries until 0 remaining transparent fragments (verified on a 12-layer translucent stack without dropping layers).
  - IR-driven **selective static-interval caching** (static shadow maps once per beat; resolved 3D HDR+Depth+AOV buffers reused strictly on uniform-coverage Sparse-Strip tiles with `0` 3D passes, while non-uniform edge/depth-piercing tiles run `S2`'s winning sparse tile-masked re-render or sparse per-tile sample path preserving exact `D8` correlation with zero boundary seam; optional static-camera opaque base reuse) plus **adaptive shutter sampling** `N(frame)` (`N_aa` on static frames scaling to `N_max` only on motion/DoF with nested Sobol/Halton prefixes), **translucent-only scissored depth peeling** (plus Dual Depth Peeling native fast path if triggered by `S2`), `slangc -target wgsl` CI validation of all Tier-1 shaders, and **correlated uncovered-HDR resolve** `mean_i(O_i) + W_bg * TM(L_uncovered)` (reducing identically to `TM(mean_i(L_i))` with zero overlay), passing the HDR moving-highlight no-overlay fixture, the `0.50` two-sample partial-occlusion counterexample, and `PSNR >= 42 dB` against `C1`'s core 16×16 CPU Reference Oracle on both Metal 4 and Vulkan.
  - glTF 2.0 importer converts Y-up to right-handed Z-up cleanly into animatable 3D node trees; `ParametricSurface` renders with exact `ExprIR` forward-mode AD normals.
  - Complete orthogonal 2D-in-3D: `Screen`, `PlanarInWorld` (public-domain Slug analytical rendering + footprint-matched Tier-0 texture; coplanar surface decals evaluated as host material layers), and `Curve3D` (camera-distance-scaled real geometric ribbons & world-space lit tubes), crossed with `DisplayReferred` vs. `SceneReferred` through OpenColorIO 2.6 (AgX, ACES 2.1, Rec.709/Display P3/PQ HDR10 with 203-nit graphics-white policy), emitting all four `P1-X6` diagnostic AOVs cleanly.
- **Edges:** `blocked-by: C1`; `blocks: —` (feeds Phase-1 Recomposition).
- **Contracts:** `P1-X4, P1-X6, P1-X7, P1-X8, P1-X10`.
- **Design inheritance:** Root `D6, D8, D9`; `P1-D1`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C5: Isolated `palladion-materializer`, Transactional Spend Control, GenAI, Minimal Narration Mux, Zero-Copy Video I/O & Sharding — `plan`

- **Purpose:** Deliver the complete studio media, GenAI, minimal Phase-1 narration, zero-copy hardware video I/O, and multi-GPU Linux sharding pipeline under hard process/secret/transactional-spend isolation.
- **Acceptance:**
  - Separate `palladion-materializer` binary enforces isolated provider credentials, `--proxy` placeholder plates, and a per-project serialized SQLite WAL database (`palladion.budget.db`, `BEGIN IMMEDIATE`) as the **single transactional truth for both spend reservations and approved asset bindings** (reserve-before-submit with deterministic `idempotency_key`, `UNKNOWN_PENDING_RECONCILE` no-resubmit state). After `fsync`ing the BLAKE3 blob and committing the binding in SQLite, it deterministically **projects `palladion.lock.json` from `palladion.budget.db`** under an exclusive project lock via temp-write + `fsync` + `rename` (keyed on stable semantic ID + exact transitive Active-at-`t` Canonical Input Slice hash + frozen conditioning blob hash; `STALE_CONDITIONING` instead of silent re-spend), automatically re-projecting on startup after any crash between DB commit and lockfile write.
  - **Spend, concurrency & speech safety gates:** (a) two concurrent `--refresh` invocations racing for a 1-call budget execute at most one provider call; (b) **two distinct concurrent successful paid requests** (sufficient budget for both) PLUS a simulated broker crash between DB commit and lockfile projection both survive restart in `palladion.lock.json` with zero lost updates; (c) a mock provider that accepts a paid call and drops the reply transitions the record to `UNKNOWN_PENDING_RECONCILE` and refuses automatic resubmission on restart; (d) a mock narration script that alters its `GenSpeech` text/voice in Pass 2 based on Pass-1 duration is rejected with `SPEECH_REQUEST_DRIFT` before any second provider call.
  - Pluggable adapters ship for Seedance video, image gen, `GenSpeech` TTS (with optional forced-aligner fallback writing word cues into `palladion.lock.json`), and a deterministic mock provider for offline CI; strict 8-step acyclic materialization order (`D4`) enforced with `MediaNode` conform policies (`cadence`: nearest/frame_blend/speed_conform, `color_match`, `transition`: hard_cut/micro_crossfade/whip_blur).
  - Zero-copy GPU video decode & encode: Linux FFmpeg `AV_HWDEVICE_TYPE_VULKAN` (`AVVkFrame` semaphore handoff, NVIDIA multi-plane `host_image_copy` guard, NVDEC/NVENC & software mastering fallback) + macOS VideoToolbox `CVMetalTextureCache` (H.264/HEVC/ProRes 4444 alpha) + software mastering (`libx265`, `libsvtav1`, FFV1).
  - Bounded Phase-1 narration mux runs **once** at final concat (never per shard) supporting stem offset, gain, linear/equal-power fades, one EBU R128 loudness-normalization pass, and encoder priming compensation. Lossless shards (`FFV1`) + single final delivery encode match monolithic renders bit-for-bit on raw and decoded master frames (pinned GPU/driver/encoder profile); constant-QP `--segment-frames` lossy sharding matches a segment-reset monolithic encode bit-for-bit on the same pinned profile.
- **Edges:** `blocked-by: C1`; `blocks: —` (feeds Phase-1 Recomposition).
- **Contracts:** `P1-X1, P1-X2, P1-X3, P1-X8, P1-X9`.
- **Design inheritance:** Root `D3, D4, D9, D10`; `P1-D1`, `P1-D3`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C6: Production Two-Tier Agent Linter, Contact-Sheet/Slice Tooling, Daemon Hardening & Cross-Backend CI Harness — `plan`

- **Purpose:** Deliver the complete AI-agent self-correction loop, multi-tenant daemon hardening, and expanded cross-backend regression harness over `C1`'s frozen contracts and core 16×16 CPU Reference Oracle (with full multi-renderer integrated golden suites closing at Phase-1 Recomposition so Wave-2 branches stay strictly parallel).
- **Acceptance:**
  - Layer-2 CPU swept-interval linter uses IR `SemanticRole` (`focal`, `label`, `decoration`, `backdrop`) and relations (`contains`, `labels`, `attached_to`) to accurately catch swept-interval collisions (without spamming false positives on Kurzgesagt illustrations), per-aspect safe frames (16:9 / 9:16), cap-height legibility, reading-time sufficiency, clip-boundary pops, never-visible elements, `PROPERTY_CONFLICT`, `DISPLAY_BEHIND_TRANSMISSIVE`, `STALE_CONDITIONING`, `SPEECH_REQUEST_DRIFT`, `RUNTIME_INPUT_IN_BAKED_SINK`, `LAYOUT_SAMPLE_CYCLE`, `PEEL_CAP_EXCEEDED`, STN slack/infeasibility, and opaque-callable zoom-density warnings—each carrying stable node ID + Python `file:line`.
  - Layer-3 Rendered-AOV linter consumes all four `P1-X6` diagnostic AOVs (`EntityID`, `VisibleCoverage`, `UnoccludedProjectedCoverage`, pre-overlay `BackdropRadiance`) to compute exact WCAG luminance contrast (verified on an opaque label over a varying checkerboard backdrop!), exact 3D focal occlusion ratio (`1 - visible/projected`, verified on a 50%-occluded focal sphere!), and single-frame flicker.
  - `palladion contact-sheet` (labeled grid with timestamp, cue name, and optional ID/bbox overlay) and `palladion render-slice` hit `<100 ms` warm incremental turnaround via warm Accelerate-safe Python worker + `palladiond` IR-diff sessions on `C1`'s baseline scene (and verify `A2` on `p1_showcase.py` at Recomposition).
  - Multi-tenant daemon hardening verified under adversarial tests: project-root path jail rejects escape paths; concurrent multi-agent jobs enforce per-job VRAM quotas, timeouts, cancellation, `palladion_rs` panic/deadline/OOM containment, and GPU device-loss recovery.
  - Automated CI harness runs `C1`'s 16×16 CPU oracle + Metal 4 vs. Linux Vulkan regression fixtures + arm64/x86-64 Active-at-`t` hash & `1e-9` FP64 tolerance tests cleanly (and is ready to ingest `C2`–`C5` production showcase scenes at Phase-1 Recomposition).
- **Edges:** `blocked-by: C1`; `blocks: —` (feeds Phase-1 Recomposition).
- **Contracts:** `P1-X2, P1-X4, P1-X6, P1-X10`.
- **Design inheritance:** Root `D3, D6, D10`; `P1-D1`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

---

## Cross-Child Contracts

Each Phase-1 contract operationalizes the corresponding permanent Root Contract (`X1`–`X10`). `C1` owns creation and initial freeze of all ten contracts (delivered at `C1.G1`/`C1.G2`, together with the core 16×16 CPU Reference Oracle engine); `C2`–`C6` consume them and coordinate any additive schema extensions through `docs/doperpowers/plans/phase1-interface-ledger.md` before executors start.

- **P1-X1 (implements Root `X1`):** `cpp/ir/schemas/*.fbs` + `cpp/ir/canonical_hash.{hpp,cpp}` + `cpp/ir/expr_ir.{hpp,cpp}` — immutable FlatBuffers wire schema, canonical versioned BLAKE3 hasher, 3 public binding times (`Constant < RuntimeInput < Time`) with transitive `{has_runtime_input, has_time}` sink validator (`RUNTIME_INPUT_IN_BAKED_SINK`), selective float-escape enforcement, `ExprIR` + IR forward-mode AD, and closed `.pldn` `ScenePackage` format. Owned by `C1`; extended additively by `C2, C3, C4, C5`.
- **P1-X2 (implements Root `X2`):** `cpp/daemon/ipc_protocol.fbs` + `python/palladion/worker.py` + `python/palladion_materializer/` — hard 3-trust-role OS process isolation (with `palladiond` permitted to supervise an internal recyclable `palladion_rs` helper per `S3`), Unix IPC IR-diff + `QueryIntrinsicBounds` + reverse `EvalOpaqueCallable` RPC (exercised live with timeout/failure survival in `C1`), macOS Accelerate fork-safe worker, project-root path jail, VRAM/timeout/cancellation guard. Owned by `C1`; hardened by `C5, C6`.
- **P1-X3 (implements Root `X3`):** `cpp/eval/flicks.hpp` + `cpp/eval/stn_solver.{hpp,cpp}` + `cpp/eval/property_stack.{hpp,cpp}` + `cpp/eval/stateful_bake.{hpp,cpp}` — pure `int64_t` Flicks, convex integer-Flicks STN, structural `from_current()`, `PROPERTY_CONFLICT`, and 240 Hz cubic/Hermite `StatefulDomain` bakery (exercised live with a baked 1D spring in `C1`). Owned by `C1`; consumed by `C2, C3, C5`.
- **P1-X4 (implements Root `X4`):** `cpp/eval/evaluated_scene.hpp` + `cpp/eval/frame_snapshot.hpp` — view-independent FP64 `EvaluatedScene` (same-arch bit-exact via `-ffp-contract=off` + deterministic reductions; `1e-9` cross-arch tolerance on equivalent input IR graphs with threshold hysteresis; exact IEEE-754 hashing with build-once `ScenePackage` distribution authoritative for cross-arch portability) and shutter-interval `FrameSnapshot([t_open, t_close])`. Owned by `C1`; consumed by `C2, C3, C4, C6`.
- **P1-X5 (implements Root `X5`):** `rust/palladion_rs/include/palladion_rs.h` — stateless C-ABI exposing MiTeX AST→Typst (`SpanMode::Mapped`), bundled fonts, glyph outline extraction, and re-entrant `taffy` CSS Block/Flexbox/Grid under `catch_unwind`, real deadline termination, allocation cap, and `comemo::evict` (or daemon-owned recyclable helper proven over its actual transport in `S3`). Owned by `C1` (prototyped in `S3`); consumed by `C3`.
- **P1-X6 (implements Root `X6`):** `cpp/render/render_delegate.hpp` + `cpp/render/cpu_oracle.{hpp,cpp}` — uniform delegate interface consuming `FrameSnapshot` and emitting final color plus all **four** diagnostic AOVs (`EntityID`, `VisibleCoverage`, `UnoccludedProjectedCoverage`, pre-overlay `BackdropRadiance`), together with `C1`'s core 16×16 supersampled CPU Reference Oracle engine. Owned by `C1`; extended by `C2, C4, C6`.
- **P1-X7 (implements Root `X7`):** `cpp/render/color_pipeline.{hpp,cpp}` + `cpp/render/embedding_2d3d.hpp` — Geometry Embedding (`Screen`, `PlanarInWorld` Slug/texture, host-material coplanar decals, `Curve3D` ribbon/tube) × Radiometric Domain (`DisplayReferred`, `SceneReferred`), correlated uncovered-HDR resolve `mean_i(O_i) + W_bg * TM(L_uncovered)` (reducing to `TM(mean_i(L_i))` with zero overlay), OpenColorIO 2.6 dual-domain AgX/EOTF/PQ-203-nit pipeline, exact unbounded master vs. preview-capped (`PEEL_CAP_EXCEEDED`) depth peeling, and `DISPLAY_BEHIND_TRANSMISSIVE`. Owned by `C1`; completed by `C2, C4`.
- **P1-X8 (implements Root `X8`):** `cpp/rhi/rhi_device.hpp` + `cpp/rhi/slang_compiler.{hpp,cpp}` — thin native Vulkan 1.3/1.4 and Metal 4 RHI + single-source Slang with per-target reflection, zero GPU `f64`, `[ForceUnroll]`. Tier 0/1 shaders strictly obey the WebGPU-expressible `<= 4 ParameterBlock` subset (enforced by a Phase-1 `slangc -target wgsl` + `tint`/`naga` CI gate so Phase 5 Web is a 3rd thin RHI backend); Tier 1.5+ has zero WebGPU constraints (unbounded `DescriptorHandle<T>`, `VK_EXT_descriptor_heap`, `RayQuery`, plus `X8`'s narrow pre-authorized Phase-2 MSL ray-intersection leaf evaluated in `S5`). Owned by `C1`; consumed by `C2, C4, C5`.
- **P1-X9 (implements Root `X9`):** `cpp/ir/active_slice.{hpp,cpp}` + `palladion.lock.json` + `palladion.budget.db` schema — 8-step acyclic Phase A materialization order (including Pass-2 `SPEECH_REQUEST_DRIFT` rejection, early intrinsic measurement for `engine="tex"`, `LAYOUT_SAMPLE_CYCLE`/`declared_bounds`), exact-IEEE-754 transitive Active-at-`t` Canonical Input Slice hashing (zero quantization), frozen conditioning blobs (`STALE_CONDITIONING`), serialized SQLite WAL spend/binding ledger (`palladion.budget.db` with `idempotency_key`, `UNKNOWN_PENDING_RECONCILE`, and exclusive-locked deterministic `palladion.lock.json` projection + crash recovery), `MediaNode` conform policies, lossless-shard + single-final-encode master parity (plus constant-QP `--segment-frames`), and bounded single-pass final narration mux. Owned by `C1` (slicer + stub mock speech exchange); completed by `C5`.
- **P1-X10 (implements Root `X10`):** `cpp/daemon/lint_schema.fbs` — right-handed Z-up meters world convention and structured JSON two-tier lint diagnostics (`code`, `severity`, `node_id`, `source_file`, `source_line`, `time_flicks`, `metrics`, `fix_hint`). Owned by `C1`; completed by `C3, C4, C6`.

## Ordering & Dependency Map

```
Wave 0 (all parallel):   [S1]   [S2]   [S3]   [S4]        [S5 (non-blocking -> P2)]
                           \     |      |     /
                            ▼    ▼      ▼    ▼
Wave 1 (seam freeze):   [C1: Vertical Slice + Live Media/RPC/Bake Seams + Core 16×16 Oracle]
                         /    /    |     \     \
                        ▼    ▼     ▼      ▼     ▼
Wave 2 (all parallel): [C2] [C3]  [C4]   [C5]  [C6]   (zero inter-child blocking in Wave 2)
                         \    \    |     /     /
                          ▼    ▼   ▼    ▼     ▼
Recomposition:        [Phase 1 Scale Review & A1–A5 Integrated Showcase Verification]
```

- **Wave 0 (`S1`–`S5`):** Zero mutual dependencies; all five execute in parallel immediately after human approval. `S1`–`S4` enforce pre-registered pass/fail bars before `C1` writes production code; `S5` de-risks Phase 2 early without blocking `C1` or Phase 1 closure.
- **Wave 1 (`C1`):** Deliberately sequential bottleneck—freezing all ten contracts, shipping the core 16×16 CPU Reference Oracle, and exercising real mock speech/RPC/baked-spring/4-channel-AOV seams on both Metal 4 and Vulkan prevents Wave-2 integration drift.
- **Wave 2 (`C2`–`C6`):** Strictly parallel across five independent owners—`C2` and `C4` verify against `C1`'s core 16×16 CPU Reference Oracle independently, while integrated cross-subsystem showcase and multi-renderer golden checks execute at Phase-1 Recomposition. Open `docs/doperpowers/plans/phase1-interface-ledger.md` before Wave-2 dispatch to coordinate additive IR fields.

## Verification

- **Phase 1 Composite Spec:** Self-review (traceability & zero placeholders) + independent technical review via `doperpowers:adversarial-reviewer` before human gate approval.
- **Wave-0 Spikes (`S1`–`S5`):** Verified by committed findings reports applying pre-registered pass/fail and promote/discard criteria; no branch merge into production code.
- **Wave-1 & Wave-2 Leaf Plans (`C1`–`C6`):** Each child authors its standalone execution plan under `docs/doperpowers/plans/` and gets an independent buildability review via `doperpowers:adversarial-reviewer` before implementation starts.
- **Wave-1 & Wave-2 Leaf Branches:** Whole-branch `doperpowers:review-code` at `high` rung for `C1`, `C4`, `C5` (core IR/RHI/color/security/media seams) and `medium` rung for `C2`, `C3`, `C6`.
- **Phase 1 Recomposition:** Mandatory **Scale Review** + full execution of Parent-Level Acceptance `A1`–`A5` on both macOS Apple Silicon (Metal 4) and Linux GPU (Vulkan 1.3/1.4), plus lineage verification of every child's `parent-pin` against the final revision of this spec.

## Risks & Mitigations

| Risk | Mitigation |
|---|---|
| `S1` finds macOS Accelerate unsafe on pre-fork import OR warm diff exceeds `20 ms` p95 | Switch warm Python builder to pre-spawned idle workers (zero change to `P1-X2`); if `>20 ms` p95, redesign incremental IR diffing before `C1` starts. |
| `S2` finds 4K Sparse Strips (`>40 ms` / `>1.5 GB`) or exact master peeling violates pre-registered bounds | Reopen Tier-0/Tier-1 architecture (e.g., tile-streamed layer caching, GPU path binning, or hybrid exact transparency) before `C1` freezes `RenderDelegate`—never relax quality bounds to pass `S2`. |
| `S3` finds in-process `palladion_rs` cannot terminate non-panicking Typst hangs or allocation overruns cleanly | Reopen in-process containment to a daemon-owned recyclable helper worker (inside the daemon trust domain per Root `X2`), verifying re-entrant `taffy`↔C++↔`typst` callbacks and all three containment tests over that actual helper transport in `S3` before `C1` freezes `P1-X5`. |
| Wave-2 parallel children (`C2`–`C6`) drift on additive FlatBuffers fields | Open `docs/doperpowers/plans/phase1-interface-ledger.md` before Wave-2 dispatch; reserve non-overlapping field ID ranges per child in `C1`. |
| Linux headless GPU environment unavailable locally during Mac dev | Run Vulkan 1.3/1.4 CI & oracle tests on a pinned Linux GPU cloud/devcloud runner (Lavapipe smoke tests never substitute for real Vulkan GPU oracle gates in `A1`–`A4`). |

## Deferred / Out of Scope

**Deferred (owned by `P2`–`P5` in the Root Spec):**
- Tier-1.5/2 Hardware Path Tracing, MaterialX node graphs, OpenUSD/Alembic/OpenVDB/3DGS import, OpenSubdiv, Manifold CSG, 3D skeletal rigging, full Audio DSP/SFX/ducking/scrubbing, and post-AI perception passes (SAM2 matting, monocular depth, optical-flow 24→60 fps retiming) → `P2`.
- Jolt rigid bodies, GPU cloth/fluid/smoke/hair physics, and scientific PDE/high-cardinality particle & graph solvers → `P3`.
- Direct implicit/SDF/4D-sliced geometry, non-linear geodesic ray transport, and spectral/caustic integrators → `P4`.
- Phase 5 third thin WebGPU RHI backend (`cpp/rhi/webgpu/`, Emscripten WASM player, AOT WGSL + compact OCIO LUT web `ScenePackage` export, WebCodecs adapter) and optional light native preview window → `P5`.
- Dedicated syntax-highlighted code-diff / UI walkthrough widgets → post-Phase-1 backlog.

**Explicitly Out of Scope (Standing Exclusions):**
- DirectX 12 / Windows desktop backend (Root `X8`).
- Drop-in Manim CE `.points` emulation or mutable global `Scene` runtime (Root `D1`).
- Per-shard audio muxing or full DAW DSP inside Phase 1's minimal narration lane (Root `D9`).
- Silent fallback to external TeX/Tectonic (Root `D7`).
- Cross-architecture CPU bit-exactness via `CORE-MATH` Rust interposition (Root `D6`).

## Tracking Map

> **Approved Phase-1 cut baseline commit:** `8464b97` (refined per independent adversarial spec review; human gate pending).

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
