# Palladion — Unified 2D/3D/Math/GenAI Animation Engine (2026-12-05)

> **Parent:** root — the project's standing purpose (`CLAUDE.md`). **Level name:** Program Root (Phases 1–5). Children dispatch per their grain hint, each carrying its section as its spec; each child's artifact (brief, plan, ledger, findings, PR, ticket, or composite spec) opens by citing this document (path + child id + parent pin). This document is the approved brainstorming design extended in place with the Phase 1–5 roadmap topology.

## Purpose

Palladion is an **automated AI-studio rendering and compositing backend** authored primarily by AI coding agents. From declarative Python scripts, agents produce complete, broadcast-ready educational and visual videos blending **3Blue1Brown-class mathematics**, **Kurzgesagt-class animated 2D illustration**, **Blender-class and beyond-Blender cinematic 3D**, and **conditioned generative AI video and image cuts** (such as Seedance and image-generation models), synchronized to narration and verified programmatically before final rendering.

After Palladion is built, an automated studio pipeline authors a video as a **program of independently built sections**, iterates on any section in about one second (lint plus contact sheet), materializes conditioned AI assets under spend control and a lockfile, and renders narrated 4K60 masters on local Apple Silicon Macs and headless Linux GPU nodes, re-rendering only what an edit changed. The same closed `ScenePackage` plays interactively in WebGPU browsers in Phase 5.

The owner's priorities, in order, are **rendering speed, visual richness, visual correctness**. Speed carries no pass/fail number: it is measured on pinned workloads, tracked on every merge, and pushed as far as it will go. Because the scripts are written by agents, the API ships with a guide that is enough for an agent that has never seen it. A phase that proves pixel exactness and ships no real video has not met its purpose.

**How to read this document.** A clause marked **`[binding]`** states a property that holds across children, with the reason it had to be settled jointly. Everything listed under *Advisory mechanisms* is the current best means to that property: the owning child may replace it with evidence and reports the replacement to this document's writer. Acceptance in every child is written as observable properties and fixtures; a mechanism named inside an acceptance bullet is advisory unless that bullet says otherwise. One word has two uses here: a **Section** is the unit of a video defined below, while a child's "section of this document" is the part of this spec that serves as that child's contract.

**Terms of art used in this spec:**
- **Composition IR (`palladion::ir`):** Immutable, strongly typed intermediate representation of a section's tracks, clips, nodes, symbolic cues, materials, and math expressions.
- **`ExprIR`:** Pure typed mathematical expression DAG embedded in Composition IR, with IR-level forward-mode differentiation and interval evaluation, lowered to CPU SIMD and to shaders.
- **Section:** The unit of authoring, building, linting and caching. One Python entry point with a persistent **section id**, a local time origin, its own narration utterances, one time-constraint solve, one `ScenePackage`, one lint verdict, one committed lockfile. A section is built for an output frame rate and exports its duration and the exit poses of named nodes.
- **Program:** An edit list of sections with assembler-level transitions and audio stems, emitted as a closed, Python-free **program manifest**. Program offsets never enter a section's hash, so lengthening one section does not invalidate the others.
- **`EvaluatedScene`:** Resolution- and view-independent evaluation of a section at an exact timestamp in FP64 world coordinates; the input to CPU linting and to `FrameSnapshot` realization.
- **`FrameSnapshot`:** View-realized render payload for one frame's shutter interval `[t_open, t_close]`, consumed by every `RenderDelegate`. Its canonical hash is the **frame key**. The **render key** adds everything else a rendered frame depends on: render preset, render epoch, and the hashes of the blobs the frame reads.
- **Render epoch:** Fingerprint of everything that can change pixels without changing the scene: renderer build, shader hashes, colour configuration. Part of every render key; never part of a paid asset's identity.
- **`RenderDelegate`:** Pluggable rendering backend consuming `FrameSnapshot` and emitting final colour plus diagnostic outputs (entity ids, backdrop radiance, per-entity coverage).
- **`palladiond`:** Warm crash-only native daemon (serialized local job queue, restarted by the CLI on fault) owning the evaluator, linter, GPU device, compiled pipelines, and content-addressed caches.
- **`palladion-typeset-helper`:** Daemon-owned recyclable Rust worker process for layout, math typesetting and SVG parsing, run under time and memory bounds.
- **`palladion-materializer`:** The only process that holds provider credentials. It turns declarative generation requests into locked assets and never executes agent Python.
- **Blob store:** Content-addressed store, with a durable remote, for every external byte a package reads: materialized media (speech, images, video) and imported assets (illustrations, models, fonts beyond the bundled set). Lockfiles and packages name blobs by hash.
- **`ScenePackage` (`.pldn`):** Closed, Python-free bundle of one section: canonical Composition IR, baked timing/layout/simulation tracks, blob references, and typed `RuntimeInput` slots. Renderable locally, on Linux shards, or in Phase 5 WebGPU playback.

## Parent-Level Acceptance

Closing the five-phase program requires all three checks on macOS Apple Silicon (Metal 4) and on Linux GPU servers (Vulkan 1.3/1.4):

1. **Unified Studio Showcase:** A program authored by an agent holding only the shipped guide, combining (a) narration-driven timing, (b) structural equation morphing and FP64 deep-zoom `NumberPlane`, (c) Kurzgesagt-styled rigged illustration, SVG artwork and animated charts, (d) Tier-1 and Tier-2 path-traced 3D with OpenPBR/MaterialX, OpenUSD/OpenVDB assets and physics/PDE simulation, (e) a Phase-4 implicit/4D-sliced or non-linear-ray shot, and (f) a conditioned generative video cut, builds to closed `ScenePackage`s, passes `lint --strict`, and renders a narrated 4K60 master. A sharded render on identical Linux nodes matches a monolithic render bit-for-bit on raw frames.
2. **Visual Correctness:** The reference suite of `I4` (2D coverage reference, closed-form compositing and resolve fixtures, colour against OpenColorIO's CPU processor, analytic 3D fixtures, external suites, cross-backend comparison) passes within pre-registered tolerances on every shipped backend.
3. **Web Portability:** A closed `ScenePackage` with Tier-0/1 math, illustration and PBR 3D driven by `RuntimeInput` sliders renders interactively at 60 fps in a WebGPU browser, with no change to the scene script and no regression on native targets.

*(Each phase declares its own standalone acceptance, so Phase 1 ships as a production-usable studio engine long before Phases 2–5 land.)*

## Design

Only the **six cross-phase invariants (`I1`–`I6`)** below are locked across children. They freeze into cross-phase contracts `X1`–`X6` at Phase 1 close, after real videos have shipped on them.

### I1. Authoring Surface — AI-Native Core with Manim's Math Vocabulary, Tested on Agents

- **`[binding — one surface for every authoring module, IR emitter and diagnostic]`** Palladion exposes **one declarative, strongly typed Python API** (`palladion`) across 2D, 3D, math, cues, generative media and narration. Manim's high-leverage math vocabulary (`Axes`, `NumberPlane`, `MathTex`, `ParametricCurve`, `ParametricSurface`, `RiemannRectangles`, `VectorField`, `MatrixTransform`, `Brace`, `Graph`, smooth morphs) is built directly on the Composition IR, with **no** emulation of Manim Community Edition's mutable `.points` arrays or global `Scene` state.
  - *Why:* drop-in CE compatibility forces single-threaded sequential Python from `t = 0` whenever `.points` or arbitrary updaters appear, which kills random access and sharding, and it imports CE's most common model failure modes (`Transform` vs. `ReplacementTransform`, substring slicing of `MathTex`, brittle coordinates).
- **`[binding — shapes hashing, lockfiles, caching and lint in every child]`** A video is a **program of sections** as defined in the terms above. A section's id is declared in its script and is independent of its position in the program and of its content; a paid binding is keyed by section id plus generation-node key, so reordering or editing sections never loses, swaps or re-spends a binding, and a section placed twice shares its bindings. Continuity across a section boundary has exactly three forms: keep the object in one section; **carry** (the next section imports the previous section's exported exit pose and hashes that pose record, not the previous package); or re-declare from shared definitions, checked by a boundary-pop lint. An edit that changes a section's exports rebuilds the sections that import them, and only those. Transitions between sections are assembler-level and image-space only; a transition's frames depend on both sections it joins. An utterance belongs to one section and is materialized on its own, so editing one sentence regenerates one utterance; a section may declare an audio tail that overhangs its end. Boundary pops, audio-tail collisions and caption offsets are rechecked at every assembly, including when every section's frames are reused.
  - *Why:* without a unit smaller than the video, every edit rebuilds, re-solves, re-lints and re-renders everything, and the one-second loop cannot hold at real video length. Sections also bound the blast radius of regenerated speech and let several agents author in parallel.
- **`[binding — the agent-facing surface ships with what an agent needs]`** The API ships with an agent guide, type stubs, and diagnostics that name the fix. The guide is sufficient when an agent that has never seen the API, holding only what ships, authors a section from a brief.
  - *Why:* this API is absent from every model's training data and reuses Manim names with different semantics. A model writes unfamiliar code well when it has enough information about it, so that information is a deliverable of the engine, not an afterthought.
- **Selective float/bool escape rule `[binding]`:** Concrete Python `float`/`bool` reads are permitted on `Constant` expressions and on in-daemon intrinsic static geometry (`eq.intrinsic_width` of a constant `MathTex`, `circle.radius`, build-time script arguments), emitting literals into the closed IR. They raise a diagnostic naming the reactive fix on: (1) `Time`-varying values, (2) `RuntimeInput`-varying values, (3) container-placed bounds inside unfinished layout containers, (4) unmaterialized speech durations, and (5) cold-cache external `MathTex(engine="tex")` (`UNMATERIALIZED_EXTERNAL_TEX`).
- **Advisory mechanisms:** `Sequential` / `beat()` helpers for sequential ergonomics inside a section; did-you-mean errors for accidental CE idioms (`self.play`, `.points`, `get_value()`), and no `play`-shaped sugar, since a call that looks like CE's and means something else invites wrong assumptions about mutable state. The default timing idiom is a tree of sequential and parallel groups anchored to narration cues, with general relative constraints as the escape hatch.

### I2. Closed IR, Three Binding Times, `ExprIR`

- **`[binding — makes ScenePackage Python-free on Linux shards and in Phase 5]`** Every IR node carries one of **three binding times** (`Constant < RuntimeInput < Time`), enforced by transitive `{has_runtime_input, has_time}` checks across the IR and `ExprIR` DAG.
  - Build-time parameters (`--locale`, `--theme`, locked narration timestamps) re-run the Python builder; there is no fourth tier.
  - **Sink rules for `has_runtime_input`:** rejected at compile time (`RUNTIME_INPUT_IN_BAKED_SINK`) wherever the value is baked at build (simulation bakes, build-time Python samples, generation requests, `engine="tex"`, baked layout choices and box dimensions); evaluated at run time in `ExprIR` math, transforms, continuous anchoring, style and material parameters, and containers that opt into dynamic layout.
  - **Closure:** after materialization a `ScenePackage` contains no Python callables and no network URLs. Functions that cannot be traced are sampled in Python at build time into immutable sampled-curve resources; lint flags camera zoom that exceeds their sample density.
  - Phase 1 keeps `RuntimeInput` honest with one end-to-end test (a slider driving an `ExprIR` curve in a closed package). Breadth belongs to `P5`, its only consumer.
- **Advisory mechanisms:**
  - **`ExprIR`:** pure typed DAG (scalars, vectors, matrices, complex numbers, elementary functions, conditionals, bounded loops). Python `Expr` handles trace arithmetic, `__array_ufunc__`, and an explicit `__array_function__` allowlist. Three evaluators share one definition: values, forward-mode derivatives (one stable derivative on every target, avoiding shader-language autodiff), and **interval bounds** over parameter and time ranges (discontinuity-aware plotting, conservative swept bounds for lint, root isolation for Phase 4 implicit surfaces). CPU evaluation is authoritative. GPU lowering does not preserve the sign of zero or NaN payloads (WGSL permits implementations to ignore the sign of zero), so decisions that depend on them are taken on the CPU.
  - **Acyclic materialization order, per section:** (1) first IR build declares speech and audio nodes; (2) the materializer produces speech and word timestamps; (3) second IR build, rejected with `SPEECH_REQUEST_DRIFT` if it would change the speech request; (4) intrinsic measurement of opt-in `engine="tex"` equations; (5) time-constraint solve and key-pose layout, baked; (6) fixed-step simulation bakes; (7) procedural conditioning frames rendered and checked; (8) image and video generation. Actual clip durations never feed back upstream; the media conform policy absorbs residuals.
  - **Serialization:** FlatBuffers is the current wire format. Required properties: every value round-trips Python → wire → C++ → `.pldn` → reload bit-exactly, including `-0.0` (FlatBuffers builders elide values equal to the default, and `-0.0 == 0.0`, so default elision is disabled or float literals are stored as explicit bit patterns); the canonical hash is generated from the schema, covers every field not explicitly marked non-semantic, and hashes exact bit patterns. The wire format is **versioned, not frozen**: a package can always be rebuilt from Python.
  - Top-level IR reserves tagged slots for Phases 2–5 (`SubdivMesh`, `VolumeField`, `PointSplatCloud`, `ImplicitExpr`, `Sliced4D`, `SpaceDescriptor`, `AudioStemNode`, `RuntimeInputSlot`).

### I3. Coordinates, Integer Time, Timing Solve and Track Semantics

- **`[binding — universal coordinate, time and timeline-composition rules]`**
  - **Coordinates:** right-handed **Z-up** 3D (`+X` right, `+Y` forward, `+Z` up; 1 unit = 1 metre for lights and physics; glTF Y-up converted at import). Logical 2D design units map to the target aspect ratio and resolution.
  - **Time:** all timestamps and durations are `int64_t` Flicks (1/705,600,000 s), which represent the standard video rates (23.976 through 240 fps) and audio sample rates exactly. Time is section-local. **Visual events live on the frame grid:** clip boundaries, section durations and transition overlaps are whole frames at the section's output frame rate, which is a build input and part of the package hash. A speech cue maps to the nearest frame. Audio offsets and tails keep exact Flicks. An upstream duration edit therefore shifts later beats by whole frames and does not resample them.
  - **Timing solve:** intervals carry `(min, preferred, max)` durations and relative constraints `t_b − t_a ∈ [lo, hi]`. The solve places visual events on the frame grid; satisfies every hard constraint exactly or reports the conflicting cycle, and reports `GRID_INFEASIBLE` with the constraint named when a constraint set is satisfiable in continuous time but not on the grid (a hard offset of half a frame is the smallest case); minimizes a documented convex deviation from preferred durations; breaks ties by ascending node id; runs once per section at build time and is baked into the package.
  - **Property tracks:** `BaseValue` → `AbsoluteClip` → `AdditiveClip`, with **half-open `[t_start, t_end)`** clip intervals; a terminal clip holds its end value. `from_current()` resolves at build time to the value of the unique latest writer that ends at or before the clip's start, and raises `AMBIGUOUS_PREDECESSOR` when two unordered writers tie. Overlapping absolute clips on one `(node, property)` raise `PROPERTY_CONFLICT` unless a blend mode is declared.
  - **Stateless random access:** any frame of a section is a pure function of `(ScenePackage, t, render settings)`. Everything stateful (springs, iterative IK, later physics) is a `StatefulDomain`, baked at build time.
- **Advisory mechanisms:**
  - Solver: work in frame units with each bound rounded inward (`ceil(lo)`, `floor(hi)`); difference-constraint feasibility by Bellman-Ford, where a negative cycle that appears only after rounding is the grid conflict; then an integer separable-convex optimization. A continuous least-squares optimum over these constraints is not integral in general (two equally preferred intervals that must sum to an odd total split at a half), so the solver optimizes over integers or rounds and repairs deterministically.
  - Two-level evaluation: view-independent `EvaluatedScene(t)` in FP64, then `FrameSnapshot`. Zoom precision: origin-centred local geometry under FP64 hierarchical transforms, narrowed per view; unbounded math objects evaluate and tile in FP64 view space.
  - Simulation bakes at 240 Hz with cubic Hermite interpolants.
  - **Determinism in practice:** the built package, not recomputation, is what crosses hosts. On one host, raw frames are bit-identical across shuffled frame order, cold caches and arbitrary shard boundaries; that test exists to catch leaked state. Across different hosts the requirement is no visible seam, not bit equality, because GPUs and SIMD dispatch differ. The evaluator is compiled without floating-point contraction to keep Mac and Linux results close; that is a convenience, not a guarantee.
  - **Render-key caching:** the render key addresses a rendered frame. It serves four uses: reuse of rendered frames and encoded chunks, detection of static intervals (equal frame keys), the fast path of the conditioning staleness check (`I5`), and reuse of lint samples. A frame key holds values, not timestamps, so a beat shifted by whole frames keeps its keys. Masters encode as closed GOPs at constant quality so unchanged chunks concatenate by stream copy. Phase 1 caches at section granularity first and adds per-frame salvage inside long sections if measurement shows they dominate.

### I4. 2D-in-3D, Colour, Resolve and Transparency

- **`[binding — radiometric honesty, exact 2D colour, and Tier-1 to Tier-2 continuity]`**
  - **Orthogonal 2D-in-3D:** *geometry embedding* (`Screen` | `PlanarInWorld` | `Curve3D`) is independent of *radiometric domain* (`DisplayReferred`, which bypasses the view transform so authored colours survive | `SceneReferred`, which is lit, tone-mapped, reflected and defocused). `DisplayReferred` content behind transmissive or reflective 3D raises `DISPLAY_BEHIND_TRANSMISSIVE` and offers promotion. A `Screen` overlay always draws over the 3D pass; content that 3D geometry must occlude belongs inside the 3D pass (`PlanarInWorld`, `Curve3D`).
  - **Colour:** scene-referred radiance passes through the view transform (ACES 2.1 from OpenColorIO's built-in configs; AgX from a config Palladion bundles, since the built-ins do not include it). Display-referred sources are converted from their tagged colour space into the **display-linear space of the output's primaries**, at 203-nit graphics white for PQ output (ITU-R BT.2408). All compositing of overlays over the tone-mapped scene happens in that space, and the output is encoded once afterwards. An opaque display-referred colour reproduces byte-identically only where the output's encoding matches its own (an sRGB colour on an sRGB-encoded output). On every other output (Rec.709 video, Display P3, PQ) it reproduces colourimetrically under the declared output transform: sRGB and Rec.709 share primaries but not a transfer curve or signal range, and reinterpreting primaries would change the colour. Output transforms cover sRGB, Rec.709, Display P3 and PQ HDR10.
  - **Correlated resolve across the shutter.** Overlay coverage and backdrop radiance are kept correlated across shutter steps, because a label that travels with a bright object covers that object in exactly the steps where the object is present. With per-step overlay colour `O_k`, uncovered weight `W_k` and uncovered radiance sum `S_k`:
    `W_bg = mean_k(W_k)`, `L_uncovered = Σ_k S_k / Σ_k W_k` (0 when the denominator is 0), `final = mean_k(O_k) + W_bg · TM(L_uncovered)`.
    Without overlays this is `TM(mean L)`: motion blur and defocus accumulate linearly before tone mapping. Inside one step the 3D pass resolves its own co-located samples `s` into `O3 = mean_s(o_s)`, `W3 = mean_s(1 − a_s)`, `S3 = mean_s((1 − a_s)·L_s)`, so display-referred in-world content and lit surfaces sharing a pixel stay correlated.
  - **Correlated resolve inside a pixel** (owner's ruling, 2026-12-06). A `Screen` overlay stays correlated with the 3D samples inside a pixel as well. Compositing it over the resolved pixel assumes the overlay's edge and the 3D detail under it are independent; where an overlay edge runs along a bright 3D outline that assumption leaves a pale one-pixel fringe, which more 3D samples do not remove. The overlay's colour `o` and alpha `a` come from its full 2D coverage. Its alpha `b_s`, read at the position of each 3D sample `s`, decides which 3D samples show through: with weights `q_s = (1 − b_s) / Σ_s(1 − b_s)` (`1/n` each when the denominator is 0),
    `O = o + (1 − a)·Σ_s q_s·o_s`, `W = (1 − a)·Σ_s q_s·(1 − a_s)`, `S = (1 − a)·Σ_s q_s·(1 − a_s)·L_s`.
    Where the 3D samples of a pixel are equal this is `O = o + (1 − a)·O3`, `W = (1 − a)·W3`, `S = (1 − a)·S3`. A pixel whose two halves are white and black 3D, half covered by an opaque white overlay, gives `0.50` when the overlay covers the white half and `1.00` when it covers the black half. Error that remains comes from the number of 3D samples and falls as they are added.
  - **Exact transparency:** Tier-1 translucent compositing is order-independent and equals sorted back-to-front alpha compositing. Fragments at equal depth from distinct draws composite in a deterministic order and none is dropped. Self-coincident fragments inside a single draw are outside the guarantee: the result is deterministic and counts them as one layer. A preview may cap the layer count but reports overflow (`PEEL_CAP_EXCEEDED`); a master completes or fails with an error and never truncates silently. Tier-1 thin-glass shading (Fresnel specular plus tinted alpha) is an approximation tested separately from this guarantee; physical refraction and absorption belong to Tier 2.
  - **Look continuity:** Tier 1 (direct light plus image-based lighting) and Tier 2 (full global illumination) share OpenPBR Surface parameters and physical units (lumen, candela, nit, EV100). They are aligned in exposure and material response the way Blender's EEVEE and Cycles are, and are explicitly not identical in global illumination.
- **Advisory mechanisms:**
  - **Tier 0 (2D):** CPU SIMD sparse strips; analytic coverage for previews and per-sample coverage masks, resolved on the GPU, for conflation-free masters (mask width chosen by `P1.S1`); a Slang layer-and-effects compositor (gradients, clipped shading bands, grain and halftone, mattes, blur, glow, displacement; per-group blend spaces, OKLab interpolation and linear-light antialiasing by default, with SVG groups keeping the specification's sRGB blending).
  - **2D art has two sources** (owner's ruling, 2026-12-06): vector art that agents write in code, and raster layers from image models. Raster image layers and mesh-warp rigs are first-class beside vectors; cutting generated images into riggable parts (matting) stays in `P2`.
  - **2D content kernel:** arc-length trim, dashing, offsetting and planar booleans by adaptive flattening plus Clipper2; topology-aware morphing; SVG import through `usvg` in the Rust helper into animatable node trees that keep element ids; raster image layers with mesh warp; themes and tactile styles; layered graph layout; charts; 2D rigs (bones, analytic two-bone IK, baked iterative IK and springs, bendy strokes, cage warp).
  - **Tier 1 (3D):** forward OpenPBR, reversed-Z, shadow maps, image-based lighting, 4× multisampling, and depth peeling for translucency with a per-sample tie-break key. That key lives in a format core WebGPU accepts as a 4× multisampled render attachment: `r32uint` is not one; `rgba8uint` and `rg16uint` are. `PlanarInWorld` text and vectors are drawn with the Slug algorithm (its patent is dedicated to the public domain; the reference shaders carry an upstream licence whose notice is kept) or from a footprint-matched Tier-0 texture; coplanar decals are layers of the host surface's material, not depth-biased geometry; `Curve3D` is a camera-scaled ribbon or a lit tube. Motion blur by shutter steps scaled to screen velocity; small circles of confusion by lens jitter; large bokeh by a scene-referred gather pass before tone mapping.
  - **Static-view reuse:** when everything rasterized in the 3D pass is unchanged across steps or frames (camera, lights, all in-world content), its resolved `(O3, W3, S3)`, the unresolved samples of every pixel whose samples differ, and its depth and diagnostic buffers are reused. Which pixels keep their samples depends on the 3D pass alone and never on an overlay, so an overlay moving over a static view costs no 3D pass and needs no classification of tiles (at 4K the reused buffers are 127 MiB resolved, and at most 506 MiB if every pixel keeps four samples). The static path is selected by snapshot equality, never by a cache flag, and `--no-cache` runs the same arithmetic on a re-rendered buffer, so cached and uncached frames are bit-identical. Sample patterns and dither depend on pixel and sample index, never on frame index.
  - **Video output convention:** players disagree on how they decode Rec.709 video. The default video transform and tags are chosen from a test of tagged patterns in the players the videos are watched in, so that an authored colour looks the same in the master as in an sRGB image.
  - **Diagnostics:** entity ids, pre-overlay backdrop radiance, and per-entity coverage. `projected_cov[id]` counts the entity's samples with depth testing off; `visible_cov[id]` sums, over those samples, the transmittance of everything in front (1 unoccluded, 0 behind opaque geometry). Both are reduced from winning samples after rasterization: a counter incremented in the fragment shader over-counts, because side-effecting fragments disable early depth rejection and nearer geometry can arrive later. Scissored per-entity backdrop queries cover overlapping and in-world labels.
  - **Reference strategy:** (1) a 2D coverage reference independent of sparse strips: exact analytic area for axis-aligned fixtures, and elsewhere 256 samples per pixel with one sample in each of 256 equal strata on each axis (which bounds the error of a single axis-aligned edge below 1/256; a regular 16×16 grid lacks this property); (2) closed-form fixtures for compositing, the resolve and transparency; (3) OpenColorIO's CPU processor for colour; (4) analytic 3D fixtures (white furnace, Lambert sphere, grey card at known EV); (5) external suites at stated tolerances (resvg's SVG tests, Khronos glTF sample renders, layout against real LaTeX, plots of discontinuous functions); (6) cross-backend comparison, with the same shaders on a CPU Vulkan driver as an extra executor that separates driver faults from logic faults. There is no CPU reimplementation of Tier-1 shading: written from the same spec by the same builders, it would share their misreadings.

### I5. Trust Roles, Spend Control, Asset Durability and Conditioning Staleness

- **`[binding — states what each role can do, and claims isolation only where a deployment enforces it]`**
  1. **Builder:** plain `python3` running a section script. It needs no provider secret, no GPU and no network, and its only output is Composition IR with stable ids and `file:line` provenance.
  2. **Render side (`palladiond`, render workers, typeset helper):** never executes Python; a render node receives only closed packages. It reads files only inside declared project and cache roots. Typesetting and parsing of untrusted markup run in the helper under bounded time and memory; when a job exceeds either, the helper is killed and respawned and the daemon serves the next job.
  3. **Materializer:** the sole holder of provider credentials. It accepts only declarative requests derived from a section's IR, and is built to run under a different principal or on a different machine from the builder.
  - **Deployment profiles.** *Local* (one user, such as a development Mac): the roles are separate processes and nothing more; an agent with a shell can read what the user can, so this profile claims accident containment only. *Brokered:* the materializer runs as a service under another principal and holds the keys; builders and agents hold none. Credential-isolation tests run against the brokered profile.
- **`[binding — spend]`** A hard spend cap is the owner's to set, and when one is set it lives **outside the authoring agent's principal**, because a file that agent can edit cannot bound it: a provider-side quota, a prepaid balance on a project-scoped key, or a brokered materializer that holds the cap. Independently of any cap, the local ledger contains accidents: reserve before submit, idempotency keys, no automatic resubmission after an unknown outcome (`UNKNOWN_PENDING_RECONCILE`), and a crash journal. It lives outside the repository, keyed by provider account and budget period, so parallel worktrees share it. Generation requests carry a **draft or final tier** with a per-asset attempt cap; a final-tier request needs an approval record, which in the brokered profile only the owner's principal can create.
- **`[binding — bindings and bytes]`** Each section's git-committed lockfile is the truth for its approved asset bindings; it is updated by monotonic merge and never rewritten from an empty ledger. A lockfile entry is honoured only when the blob it names exists and matches its hash, and it records the request it answers, so an entry whose request no longer matches the script is stale. Which asset a section uses is source, reviewed in git like the script itself. Asset bytes live in the blob store. A paid completion is acknowledged only after its blob is durable locally and in the remote and its lockfile entry is durable; until then it stays in the crash journal and is retried without spending. Across a lost provider reply, the no-loss guarantee holds for providers that let a request be found again by an identifier the client chose; for the others the outcome stays `UNKNOWN_PENDING_RECONCILE` for a person to resolve. A fresh clone with an empty asset cache and access to the blob remote renders with zero re-spend.
- **`[binding — conditioning staleness never spends by itself]`** A change to prompt, model or parameters marks an asset `STALE_CONDITIONING` immediately. Otherwise: if the conditioning frames' render keys are unchanged, the asset is reused; if not (a changed scene, input blob, preset or render epoch), the frames are re-rendered and compared perceptually against the frozen conditioning blob, and the asset is reused when they are visibly unchanged and marked `STALE_CONDITIONING` when they are not. A stale asset has two exits, each chosen explicitly: regenerate under the tier rules, or accept, which re-pins the binding to the new conditioning frames without spending. Engine version is not part of a paid asset's identity.
- **Advisory mechanisms:**
  - **Helper:** `taffy` (box layout), `typst`, `mitex_parser`, `usvg`, `ttf_parser` and bundled exact-version fonts in one Rust process, so layout calls typesetting directly. Upstream Typst has no step or time budget and declined cooperative cancellation (`typst/typst#9131`), hence the process boundary. Time is bounded by a daemon watchdog and `SIGKILL`. Memory is bounded per platform: an address-space or cgroup limit on Linux; on macOS an address-space limit cannot be set below a process's existing virtual size (about 443 GiB for a bare process on the development machine), so it cannot serve as a footprint budget, which leaves an allocation budget inside the helper plus a daemon footprint watchdog. `P1.S2` selects the bound from evidence. External TeX is an explicit `engine="tex"` opt-in, never a silent fallback.
  - **Equation provenance:** the emitter walks `mitex_parser`'s syntax tree and emits Typst with a source span per node, attributing synthesized fraction bars, radicals and delimiters to their enclosing operator, for structural tree-diff morphing with deterministic tie-breaks on repeated terms and keyed many-to-one and one-to-many correspondence (`x + x → 2x`, `a(b + c) → ab + ac`).
  - **Perceptual comparison:** tile-wise PSNR on the 8-bit display-encoded frame, thresholds calibrated on must-pass and must-fail fixtures. A uniform one-code-value shift of the whole frame scores 48.13 dB and must pass; a small displaced object must fail.
  - **Ledger and durability:** SQLite in WAL mode with immediate transactions; file and containing directory flushed on Linux, `F_FULLFSYNC` on macOS; the journal entry is cleared only afterwards. Placeholder plates stand in for generation nodes before anything is spent.
  - **Media:** `libavcodec` with hardware encoders (`hevc_nvenc`, `hevc_videotoolbox`) for throughput and software encoders (`libx265`, SVT-AV1, ProRes 4444, FFV1) for archival masters; a bounded narration mux at assembly (stem offset, gain, fades, one loudness pass, priming compensation); WebVTT captions from narration text and word timestamps; `MediaNode` conform policies for cadence, colour match and transition.
  - **Lint and review:** a CPU swept-interval layer over semantic roles and relations, and a rendered layer sampled on a deterministic schedule (settled key poses, three-frame brackets around transitions, intervals the CPU layer flagged; `--strict` adds a uniform stride and logs the sampled timestamps), each finding carrying entity id, `file:line`, measured value against threshold, and time range. A structured per-timestamp layout dump and motion review artifacts (filmstrips, onion skins, a timeline table) give agents what a contact sheet cannot.
  - **Input hardening:** parsers of third-party formats (SVG, glTF, fonts, media) are fuzzed and run under sanitizers in CI; SVG is parsed in Rust inside the helper.

### I6. Native Stack and GPU Backends

- **`[binding — native stack, platform scope, and web portability of Tier 0/1]`**
  - **Languages:** C++23 across IR, evaluator, rendering, solvers and the RHI, linking the VFX libraries directly (OpenColorIO, OpenUSD, OpenVDB, OpenSubdiv, MaterialX, Manifold, Jolt, OIDN, FFmpeg), with the isolated Rust helper.
  - **Platforms and backends:** Linux on Vulkan 1.3/1.4 and macOS Apple Silicon on Metal 4, both hand-written backends behind Palladion's own RHI interface from Phase 1 (owner's ruling, 2026-12-06: the highest native ceiling from the start, accepted with its cost). DirectX 12 and Windows are permanently excluded.
  - **Tier 0/1 stays inside core WebGPU:** no optional feature anywhere, at most four bind groups, and default limits at preview resolution (1080p). Limits are not features: a native 4K master may request higher limits (the 128 MiB default per storage binding need not constrain it) and still uses nothing a core device lacks. This is **proved by execution**: Phase 1 CI creates and draws the Tier 0/1 pipelines from validated WGSL on a core WebGPU device with no optional features and default limits. Validating shader text is not enough, since it cannot see an attachment format that does not support multisampling, a storage access mode that needs an optional feature, or the 32-byte default limit on colour attachment bytes per sample. A benchmark run with validation switched off, or with shaders supplied as SPIR-V, is not that proof.
  - **Tier 1.5 and above are uncompromised native** (hardware ray query, acceleration structures, unbounded descriptors, GPU solvers, zero-copy codecs) and arrive in `P2`.
  - **RHI shape:** for Tier 0/1 the RHI interface is shaped by core WebGPU, so a WebGPU backend is a thin third implementation. It runs in Phase 1 CI as the conformance proof and becomes the web player's backend in `P5`.
- **Advisory mechanisms:**
  - **Shaders:** single-source Slang with per-target reflection and no GPU `f64`. Slang's SPIR-V target is supported upstream; its Metal and WGSL targets are labelled experimental, so `Slang → SPIR-V → SPIRV-Cross / Tint / Naga` is the designated fallback that needs no shader rewrite.
  - **Local pre-flight:** the Vulkan backend can run on the Mac through KosmicKrisp (Khronos-conformant Vulkan 1.4 on Metal 4, in the Vulkan SDK), which catches most Vulkan faults between sessions on the rented Linux machine. It does not replace measurements on that machine.
  - **Expression shaders in the edit loop:** a changed `ExprIR` expression may need a new shader inside the one-second loop. `P1.S5` measures that latency; the candidates if Slang is too slow there are direct emission from `ExprIR` and a fixed interpreter shader over an expression tape for previews.
  - **Ray query (`P2`):** if Slang's Metal ray query fails intersection correctness, a narrow native Metal traversal leaf that returns hit records and contains no shading is pre-authorized. The check runs at `P2` dispatch against a traditional acceleration-structure build, because this M1 Max (Apple7 family) does not support the address-driven builds Metal 4 added for Apple9.

### Delegated Empirical Unknowns (Phase 1 Wave-0 Spikes)

| Unknown | Spike | Question answered |
|---|---|---|
| U1 | `P1.S1` | What does conflation-free per-sample 2D cost at 4K against existing rasterizers, and which mechanism is fastest? |
| U2 | `P1.S2` | How much real-world LaTeX does the Typst path typeset correctly? Does equation provenance hold? Does helper containment work on each OS? |
| U3 | `P1.S3` | What RHI interface fits Vulkan and Metal 4 alike? Do the Tier 0/1 pipelines exist on a core WebGPU device? Which Slang targets work? Which exact-transparency technique is fastest? |
| U4 | `P1.S4` | What do the video, image and speech providers actually accept, return and charge, and how accurate are word timestamps on spoken mathematics? |
| U5 | `P1.S5` | How long does a changed expression take to become a drawable shader, and by which path? |

---

## Children

Per the Frontier rule, this root divides one level into five phases. `P1` is at the execution frontier (`docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`); `P2`–`P5` stay coarse (`decomposing` at dispatch) and inherit the design above.

### P1: Phase 1 — Studio Visual Core — `decomposing`

- **Purpose:** Deliver the production engine for the daily workload: agent-authored, narrated programs of sections combining Manim-vocabulary mathematics, Kurzgesagt-style 2D illustration, Tier-1 PBR 3D with 2D-in-3D, and conditioned generative cuts, with a one-second section loop and 4K60 masters on macOS Apple Silicon and Linux GPU.
- **Acceptance:** the Phase 1 composite's `A1`–`A5`, then promotion of `X1`–`X6`.
- **Edges:** `blocked-by: —`; `blocks: P2, P3, P5`.
- **Contracts:** establishes and freezes `X1`–`X6` at Phase 1 close.
- **Design inheritance:** `I1`–`I6`, all binding clauses.
- **Required:** required for parent acceptance.
- **Status:** `in-flight` (decomposed in the Phase 1 composite; awaiting the owner's gate).

### P2: Phase 2 — Cinematic 3D, Full Audio and Generative Post — `decomposing`

- **Purpose:** Add Tier-1.5 hybrid ray tracing and Tier-2 wavefront path tracing (ray query, MaterialX OpenPBR code generation, volumes, subsurface, denoising) with the native backends they need; VFX asset and modelling pipelines (OpenUSD, Alembic, OpenVDB, splats, subdivision, CSG, instancing, 3D rigging); the full audio engine (mixing, music and effects, ducking, multi-track sync); post-generation perception passes (matting, monocular depth, optical-flow retiming); and zero-copy video I/O if profiling justifies it.
- **Acceptance:** coarse, refined at dispatch: an agent-authored cinematic 3D, narrated, conditioned section renders in Tier 2 with crisp in-world math and mixes voice, music and effects natively without breaking Phase 1 packages.
- **Edges:** `blocked-by: P1`; `blocks: P4`.
- **Contracts:** consumes `X1`–`X6`.
- **Design inheritance:** `I1`–`I6`. Advisory for its own cut: audio and the perception passes do not depend on the path tracer and should be able to land first; the ray-query check of `I6` is this phase's first spike.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (deliberately late — blocked-by P1)`.

### P3: Phase 3 — Physics and Continuum Solvers — `decomposing`

- **Purpose:** Fill the simulation-bake seam with Blender-class physics (deterministic rigid bodies, cloth, fluids and smoke, hair, particles) and scientific systems (PDE and field solvers, advection, reaction–diffusion, N-body, high-cardinality particle and graph simulation), all baked at fixed step with continuous interpolants.
- **Acceptance:** coarse, refined at dispatch: rigid-body, fluid, PDE-field and million-particle sections bake into closed packages with same-host bit-exact shard boundaries and render through every tier that exists when the phase closes.
- **Edges:** `blocked-by: P1`; `blocks: —`. Bakes render through Tier 1; Tier-2 rendering of them is verified when both `P2` and `P3` have landed.
- **Contracts:** consumes `X1`–`X6`.
- **Design inheritance:** `I2, I3, I4, I6`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (deliberately late — blocked-by P1)`.

### P4: Phase 4 — Frontier Geometry and Non-Linear Optics — `decomposing`

- **Purpose:** Direct rendering of implicit, algebraic and 4D-sliced surfaces with exact `ExprIR` normals and interval root isolation; programmable non-linear ray transport (curved spacetime, hyperbolic and spherical spaces, graded-index optics); spectral and caustic light transport.
- **Acceptance:** coarse, refined at dispatch: an agent-authored program renders a 4D-sliced or implicit surface, a curved-ray or non-Euclidean scene, and a dispersive caustic through the same `RenderDelegate` architecture without breaking Tier 1/2 scenes.
- **Edges:** `blocked-by: P2`; `blocks: —`.
- **Contracts:** consumes `X1`–`X6`.
- **Design inheritance:** `I2, I3, I4, I6`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (deliberately late — blocked-by P2)`.

### P5: Phase 5 — Client-Side Web and Light Viewer — `decomposing`

- **Purpose:** Run the shared Tier-0/1 renderer in WASM and WebGPU browsers directly from closed packages with live `RuntimeInput` interactivity (ahead-of-time compiled shaders including `ExprIR`, compact baked colour LUTs, bounded preview peeling, browser media decode), plus an optional lightweight native scrubbing viewer.
- **Acceptance:** coarse, refined at dispatch: a Phase-1 package exported for the web runs at 60 fps in a WebGPU browser with zero script changes and zero native regression.
- **Edges:** `blocked-by: P1`; `blocks: —`.
- **Contracts:** consumes `X1`–`X6`.
- **Design inheritance:** `I1, I2, I4, I6`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (deliberately late — blocked-by P1)`.

---

## Cross-Child Contracts (Frozen at Phase 1 Close)

During Phase 1, interfaces evolve on trunk under `I1`–`I6`. At Phase 1 Recomposition, after the Phase 1 videos have shipped on them, six contracts freeze as cross-phase canon. What freezes is semantics: the Python API, the lockfile, and the rules below. The wire format stays versioned.

- **X1 — Authoring, sections and the closed package (`I1`, `I2`):** the Python API and its agent guide; the program-of-sections model, section ids, carry and the program manifest; three binding times with sink rules; `ExprIR` with derivatives and interval bounds; reserved Phase 2–5 slots.
- **X2 — Trust, spend and assets (`I5`):** the three roles and two deployment profiles; where a hard cap may live, and local ledger semantics; section lockfiles as binding truth; blob store durability; conditioning staleness that never spends by itself.
- **X3 — Coordinates, time and tracks (`I3`):** Z-up metres, integer Flicks, section-local time with visual events on the frame grid, timing-solve properties, half-open clips, `from_current()`, stateless random access.
- **X4 — Evaluation, frame keys and diagnostics (`I3`, `I4`):** `EvaluatedScene` and `FrameSnapshot`; the frame key, render key and render epoch; the diagnostic outputs every `RenderDelegate` emits.
- **X5 — 2D-in-3D, colour, resolve and transparency (`I4`):** embedding × radiometric domain; display-linear compositing in output primaries; the correlated resolve across shutter steps and across the 3D samples of a pixel; the transparency guarantee.
- **X6 — Backends and shader compilation (`I6`):** platform scope and the Vulkan and Metal 4 backends; Tier 0/1 inside core WebGPU, proved by execution; the RHI interface; the Slang fallback path; native Tier 1.5+.

## Ordering & Dependency Map

```
[P1: Studio Visual Core] ──(freezes X1–X6 at close)──┬──► [P2: Cinematic 3D, Audio, Generative Post] ──► [P4: Frontier Geometry & Optics]
                                                     ├──► [P3: Physics & Continuum Solvers]
                                                     └──► [P5: Client-Side Web & Light Viewer]
```

## Verification

- **Root and phase composites:** self-review, one design critique and one technical review before the owner's gate. Review is bounded: once a round leaves nothing that changes what gets built, remaining unknowns go to spikes.
- **Leaf plans:** independent buildability review per `doperpowers:execspec`.
- **Leaf branches:** whole-branch `doperpowers:review-code`, at the rung each phase composite names.
- **Phase Recomposition:** a Scale Review against the phase's acceptance package, plus lineage verification of every child's `parent-pin`.

## Risks & Mitigations

| Risk | Mitigation |
|---|---|
| Agents misuse an API they have never seen | The guide, stubs and fix-naming diagnostics ship with the API (`I1`); the Phase 1 videos are authored from them alone. |
| Two hand-written backends diverge, or Metal 4 is poorly known to the builders | `P1.S3` prototypes the heaviest pipelines on both before the RHI interface is fixed; the foundation renders every frame on both and compares them. |
| A Slang experimental target breaks on Tier 0/1 shaders | Tested in `P1.S3`; fallback through SPIR-V needs no shader rewrite (`I6`). |
| Tier 0/1 silently depends on something outside core WebGPU | Pipelines are created and drawn on a core WebGPU device in Phase 1 CI (`I6`). |
| Per-sample 2D or exact transparency is slow | `P1.S1` and `P1.S3` compare mechanisms on pinned workloads and take the fastest correct one before the foundation is built. |
| The Typst path covers too little real LaTeX | `P1.S2` measures coverage on thousands of real equations before the default engine is fixed. |
| Providers do not deliver what the conditioning design assumes | `P1.S4` makes real calls; adapters and conform policy follow its findings. |
| A changed expression cannot reach the GPU inside the edit loop | `P1.S5` measures three paths before the foundation fixes one. |
| Paid assets are duplicated, lost, or stranded on one machine | Local ledger, attempt caps, lockfile merge, durable blob store, acknowledged-after-durable (`I5`). |

## Deferred / Out of Scope

**Deferred (owned by later phases or the backlog):**
- Hardware ray tracing and path tracing, MaterialX graphs, OpenUSD/Alembic/OpenVDB/splat import, subdivision, CSG, 3D rigging, the full audio engine, matting, depth and retiming passes, zero-copy video I/O → `P2`.
- Rigid bodies, cloth, fluids, smoke, hair, and scientific solvers → `P3`.
- Implicit and 4D-sliced geometry, non-linear ray transport, spectral and caustic integrators → `P4`.
- The browser player, web package export and optional native viewer; `RuntimeInput` breadth → `P5`.
- Incremental IR-diff sessions and sub-100 ms live reload; a sandboxed builder launcher for operators who want one; code-diff widgets → backlog.

**Explicitly out of scope:**
- DirectX 12 and Windows (`I6`).
- Emulation of Manim CE's `.points` arrays or global `Scene` (`I1`).
- A full interactive GUI video editor.
- Silent fallback to external TeX (`I5`).
- Bit-exact CPU results across architectures (`I3`).
- Ordering of self-coincident translucent fragments inside one draw (`I4`).
- A CPU reimplementation of Tier-1 shading as an oracle (`I4`).

## Tracking Map

> **Approved design baseline commit:** pending the owner's gate on this revision.

| Child | Artifact | Status | Closing Evidence |
|---|---|---|---|
| `P1` | `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md` | `in-flight` (awaiting gate) | — |
| `P2` | *(decomposing run at dispatch)* | `not-dispatched (deliberately late — blocked-by P1)` | — |
| `P3` | *(decomposing run at dispatch)* | `not-dispatched (deliberately late — blocked-by P1)` | — |
| `P4` | *(decomposing run at dispatch)* | `not-dispatched (deliberately late — blocked-by P2)` | — |
| `P5` | *(decomposing run at dispatch)* | `not-dispatched (deliberately late — blocked-by P1)` | — |

## Outcomes & Retrospective

Pending — written when the program closes after Phase 1–5 recomposition.
