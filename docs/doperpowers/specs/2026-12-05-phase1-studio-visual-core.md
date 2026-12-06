# Phase 1 — Studio Visual Core (2026-12-05)

> **Parent:** `docs/doperpowers/specs/2026-12-05-palladion-design.md`, child `P1`, `parent-pin: 312c9e2b0dc930bf0108a4cdccff4a5ec47efe03 (sha256:72fac8f5bda35e70a1a5434b13221846f91548cc200d90ed375c333735e904a3)`. **Level name:** Phase 1. Children dispatch per their grain hint, each carrying its section as its spec; every child artifact (plan, spike findings, ledger, PR, or ticket) opens by citing this document (path + child id + parent pin).

## Purpose

Build the engine for the daily workload: mathematics, 2D illustration and some 3D, narrated, with occasional generative cuts. When Phase 1 closes, an automated studio pipeline authors a video as a program of sections in declarative Python, iterates on a section in about one second, materializes speech and generative media under spend control, and renders narrated 4K60 masters on macOS Apple Silicon and Linux GPU, re-rendering only the sections an edit touched.

Phase 1 is done when three real videos have shipped through it and the owner has looked at them, when agents that have never seen the API can author sections with it, and when pinned workloads render at the registered speeds. At Recomposition the cross-phase contracts `X1`–`X6` of the root spec freeze on that evidence.

Terms (`Section`, `Program`, `program manifest`, `frame key`, `render key`, `render epoch`, `blob store`, the three trust roles) are defined in the root spec.

## Parent-Level Acceptance

All six hold on macOS Apple Silicon and on the Linux reference machine (`P1-D5`).

1. **A1 — Three real videos.** Agents author, from briefs and holding only the shipped guide, stubs and CLI:
   - (a) a narrated mathematics video of at least 8 minutes with real synthesized speech;
   - (b) a Kurzgesagt-style illustrated explainer of at least 3 minutes;
   - (c) a mixed video of at least 2 minutes with Tier-1 3D mathematics and at least one real conditioned generative video cut.

   Each builds to closed `ScenePackage`s and a program manifest, passes `lint --strict` with zero errors, and renders a 4K60 master with loudness-normalized narration and a caption file.
   - **Scheduling:** every visual cue fires within ±1 frame of its cue timestamp in the lockfile.
   - **Speech sync:** on at least 20 hand-labelled cues per video, including cues in a section that follows a transition or an audio tail, the visual event lands within the tolerance `S5` registered of the spoken word in the decoded master audio.
   - **Owner review:** the owner reviews each video. A note describing something the engine did wrong becomes corrective work before closure. A note on content or authoring taste goes to the guide and the briefs and does not block.
   - **Recorded, not gated:** agent wall-clock, build attempts and provider cost per finished minute.
2. **A2 — Agent authoring.** On the sealed set of 24 section briefs, run three times each (72 runs) by cold-context agents on the pinned model, with a limit of 6 build attempts and 10 minutes per run, where success means the section builds, `lint --strict` reports zero errors, and every hidden assertion over the IR and the layout dump passes: at least 85% of runs succeed; at least 60% build on the first attempt; median attempts are 2 or fewer; every brief succeeds at least once; every failure caused by a non-existent API produced a diagnostic naming the fix.
   - These thresholds are priors. `S1` measures a baseline that is an upper bound on them and may propose a revision before `C1` starts; after that they are fixed.
   - **Reported with the run:** how often lint was clean while an assertion failed, and how often lint raised an error on a section whose assertions all passed. This is the linter's accuracy on material it was not tuned on.
   - **Taste check:** the owner looks at 12 blind pairs, Palladion against a Manim CE baseline, on the mathematics stratum. The outcome is recorded with their `A1` judgment and has no numeric threshold: 8 of 12 happens by chance 19% of the time.
3. **A3 — Speed.** Measured on the reference machines with the pinned workloads of `P1-D5`.
   - **Edit loop:** after a local edit in a section of up to 60 seconds, plain `python3` → IR → solve, layout and lint → 12-cell contact sheet completes in a median of 1.0 s or less with warm daemon and helper, including when the edit changes an `ExprIR` expression. The time for the longest corpus section is reported, and the guide states the section length that keeps the loop under the bar.
   - **Master render throughput at 4K60** (frames delivered to the encoder per second, a floor on both machines): `W-math` at 60 or more without motion blur and 15 or more with it; `W-illus` at 15 or more; `W-3d` at 15 or more. `W-illus` and `W-3d` run with the blur settings their corpus sections author.
   - **Preview render throughput at 1080p:** `W-math` and `W-3d` at 60 or more; `W-illus` at 30 or more.
   - **Reported beside them:** encode throughput and end-to-end throughput per encoder, and the speedup over Manim CE rendering the content of `W-math` at the same resolution.
   - **Incremental render:** after an edit to one section of video (a) that leaves its exports unchanged, the master rebuild re-renders that section only, reuses every other section's encoded chunks, and takes no longer than that section's render plus assembly. After an edit that changes an exported exit pose, the importing section rebuilds as well, and no other.
   - The numbers are priors. `S2` and `S4` must confirm or replace each one, with evidence, before `C1` starts; after that they are fixed, and a miss reopens the mechanism, not the bar.
4. **A4 — Visual correctness.** The reference suite of root `I4` passes on every Phase 1 backend and in the core-WebGPU conformance lane:
   - abutting flat shapes show zero conflation bleed and at least 48 dB PSNR against the 2D coverage reference;
   - an opaque display-referred sRGB colour is byte-identical on sRGB-encoded output, and within ΔE2000 of 1 under the declared output transform on Rec.709 video and Display P3 (and on PQ if Phase 1 ships it, `P1-D3`), on `Screen` and `PlanarInWorld`;
   - GPU colour matches OpenColorIO's CPU processor for AgX and ACES 2.1 within one code value at 8 bits;
   - a 12-layer translucent stack equals sorted back-to-front compositing, including coplanar layers from distinct draws; a preview that caps layers reports it;
   - the resolve fixtures pass: `TM(mean L)` with no overlay; the swapped-backdrop pair read as two shutter steps (`0.50` and `1.00`); a label riding a moving emissive object leaves no leak along the trail; a display-referred in-world card at 2-of-4 samples on a silhouette;
   - analytic 3D fixtures (white furnace, Lambert sphere, grey card at known EV) pass; Khronos glTF sample models and the in-scope resvg tests pass at tolerances registered in `C9`'s plan before its first run; equation layout stays within the tolerance registered in `S3`'s section; plots of `tan x`, `1/x` and `floor x` do not connect across discontinuities;
   - per-entity coverage returns 0 for a fully hidden focal object, `t` behind an occluder of transmittance `t`, and correct fractions for two overlapping focal spheres.
5. **A5 — Reproducibility and portability.**
   - **Second machine:** a program manifest, its `.pldn` packages and their complete blob closure (materialized media and imported assets) render, assemble and caption a master on a machine with no Python interpreter, no network, no project checkout, an initially empty asset cache and the origin machine unreachable. Frame count, cue schedule and captions equal the origin's.
   - **Same host:** raw frames are bit-identical between cached and `--no-cache` renders, between monolithic and shuffled random-access renders on cold caches, and across non-aligned shards (`0:137`, `137:419`, `419:600`) of a section with a moving baked rig.
   - **Chunks:** the stream-copy concatenation of encoded chunks decodes to exactly the concatenation of the separately decoded chunks, with the right frame count and continuous timestamps. With the lossless archival codec it decodes to the raw frames bit-for-bit.
6. **A6 — Trust and spend.**
   - **Brokered profile:** with the materializer running under another principal, a section script cannot read provider credentials, cannot write the ledger or the blob remote, cannot create an approval record, and cannot cause a paid request except through a declared generation node. A lockfile entry naming a missing or mismatching blob is rejected.
   - **Local profile:** the documentation states that it provides accident containment only.
   - **Spend:** two concurrent refreshes racing for one remaining attempt make at most one provider call; a dropped provider reply enters `UNKNOWN_PENDING_RECONCILE` and is not resubmitted; a crash on either side of the durable acknowledgement loses no paid completion on providers that support recovery by client identifier (`S5`); a second build that would change a speech request fails with `SPEECH_REQUEST_DRIFT`; a final-tier request without an approval record is refused.
   - **Binding identity:** two sections that use the same local node name keep separate bindings through a reorder and an unrelated edit of each; nothing is lost, swapped or re-spent.
   - **Fresh clone:** with an empty ledger and asset cache and access to the blob remote, materializing one new asset keeps every existing binding and re-spends nothing.
   - **Conditioning:** an unrelated edit, and a render-epoch change that leaves the pixels identical, both reuse the asset. A render-epoch change, a changed input blob, or a moved keyframe that visibly alters the conditioning frame raises `STALE_CONDITIONING`, as does a prompt edit. Accepting a stale asset re-pins it without spending. None of these spends by itself.
   - **Authoring guards:** in the production SDK, `float()`/`bool()` on each of the five forbidden cases of root `I1` raises its diagnostic before the script can branch on the value, and succeeds on a `Constant`; a `Time × RuntimeInput` value entering a baked sink fails with `RUNTIME_INPUT_IN_BAKED_SINK`.
   - **Hardening:** an IR referencing a path outside declared roots is rejected; a helper panic, hang and runaway allocation each leave the daemon serving the next job on both operating systems; sanitizer builds and fuzz corpora for the third-party-format parsers run clean.

## Design

Phase 1 inherits `I1`–`I6` from the root. The rules below are local to Phase 1.

### P1-D1. Repository Layout (advisory — owned by `C1`)

- `python/palladion/` — the authoring SDK; `python/palladion_materializer/` — the materializer, a separate package and executable.
- `cpp/ir/` (schema, generated canonical hash, binding-time validator, `ExprIR` evaluators), `cpp/eval/` (time, timing solve, tracks, `EvaluatedScene`, `FrameSnapshot`, bakes), `cpp/curve/` (2D content kernel), `cpp/render/` (`RenderDelegate`, Tier 0, compositor, frame pipeline, Tier 1, diagnostics), `cpp/rhi/` (RHI interface and backends), `cpp/media/` (encode, mux, assembly), `cpp/daemon/` (`palladiond`, helper supervision, lint, CLI modes).
- `rust/palladion_typeset_helper/` — layout, typesetting, SVG parsing.
- `shaders/` — single-source Slang. `corpus/` — the `S1` corpus sections. `eval/dev/` — the development briefs and runner. `tests/` — unit, reference, parity, hardening. `spikes/` — Wave-0 prototypes, never merged into production paths.

### P1-D2. Sequencing (binding — breadth is never built on unmeasured unknowns)

1. **Wave 0 (`S1`–`S7`)** runs in parallel. `S1`, `S2`, `S3`, `S4` and `S6` gate `C1`. `S5` gates `C6` and `C7`. `S7` gates `C2`. Each spike writes findings to `docs/doperpowers/ledgers/2026-12-05-p1-<id>-findings.md` against the bars registered in its section.
2. **Wave 1 (`C1`)** is a walking skeleton: one real corpus section from Python to MP4, with the build, CI, trunk and core contracts. `C6` runs beside it.
3. **Wave 2 (`C2`–`C9`, and `C11` if required)** runs in parallel on trunk. A child may dispatch as soon as the `C1` milestones its section names are on trunk.
4. **Integration (`C10`)** starts when `C1` closes and runs beside Wave 2. It puts a full-length narrated program on trunk as soon as the pieces it needs have merged, and ends with the three videos and the acceptance measurements.
5. **Recomposition** verifies `A1`–`A6`, runs the Scale Review, and freezes `X1`–`X6`.

### P1-D3. The Corpus Is the Workload (binding — keeps every child aimed at real videos)

`S1` produces 15–20 target section scripts for real videos in the daily mix, from a list the owner approves. That corpus is the feature census that orders Wave-2 work, the fixture set for lint, the definition of the pinned workloads, and the CI suite from `C1` onward. A feature no corpus section uses is deferred to `P2` unless the owner overrules; the standing candidates are the large-bokeh gather pass and PQ HDR10 output.

In CI, every corpus script must validate against `S1`'s reference validator. Production build and render run on an explicit list of supported sections, which only grows.

`S1` also writes two sets of eval briefs. The **development set** lives in the repository and runs in CI. The **sealed set** lives outside the repository, is named in no child's brief, and is run once, by `C10`, for `A2`.

### P1-D4. Trunk and Schema (binding — replaces long-lived branches coordinated by a document)

Children merge to trunk in milestones, behind the corpus CI. One schema owner, the session holding this composite, lands shared IR additions on trunk; children rebase onto them. Parallel branches never reserve field-id ranges: FlatBuffers explicit ids must be contiguous from zero, so reserved gaps do not compile. The interface ledger (`docs/doperpowers/plans/phase1-interface-ledger.md`) is opened by this composite's session when Wave 1 dispatches. It records every shared record, file format, diagnostic code and diagnostic buffer with its owner and consumers; it coordinates, and what is on trunk is the contract.

### P1-D5. Reference Machines, Workloads and Prerequisites (binding — the bars mean nothing without them)

- **Machines:** the Apple M1 Max development machine (macOS 27); one Linux reference machine with an NVIDIA GPU, pinned by model and driver, with a capability manifest (the Vulkan features Tier 1 requires, such as sample-rate shading, and HEVC hardware encoding). A Vulkan version number does not qualify a device; the manifest does. A measurement taken on the Mac alone is **provisional** until repeated on the Linux machine.
- **Workloads:** `W-math` (a typical 2D mathematics section), `W-illus` (a heavy illustrated section, on the order of 10⁴ paths and 50 filtered layers), `W-3d` (a Tier-1 section with translucent parametric surfaces and in-world labels). `S1`'s census defines their composition from the corpus. `S2` (2D) and `S4` (3D) realize them as replayable display lists with fixed frame ranges and render presets, so that prototypes and baseline rasterizers run the same input before the engine exists.
- **Prerequisites and their owners:**

| Prerequisite | Needed by | Owner |
|---|---|---|
| Rulings on `F1` (backend rule) and `F2` (2D art source) | gate; `S7` if `F2` stays open | the owner |
| Linux reference machine | Linux measurements in `S2`, `S4`, `S6`; all Linux acceptance | the owner decides how it is provided; this composite's session provisions it |
| Approved corpus list | `S1` | the owner, on `S1`'s proposal |
| Spend cap and provider keys for real calls | `S5`, `S7`, `C6`, `C10` | the owner |
| A cap enforced outside the agent's principal | before any real-budget materialization | the owner |
| Blob remote (an object-storage bucket or a shared directory) | `C6`, `A5`, `A6` | the owner decides; this composite's session provisions it |
| Look reviews | `S7`, `C1` exit, `C10` | the owner |

### P1-D6. Acceptance Style (binding)

Child acceptance is written as properties and fixtures. A mechanism named in an acceptance bullet is advisory. A child that replaces a mechanism reports it to this composite's writer in its ledger; a child that cannot meet a property raises it as parent impact.

### P1-D7. Dispatch Package (binding — a child must be able to finish from what it is handed)

A child reads this whole document and the root. Its brief carries, verbatim: its section; every `A` item and `P1-D` rule that section cites; the Decision Record below as it stands that day; and the paths of the findings it inherits. A spike whose verdict depends on an input that does not exist yet (a workload, the Linux machine) says so in its findings and labels the verdict provisional.

## Decision Record

Dated rulings by the owner. Entries are added here as they are made; a pending entry shows the default the documents assume.

| Decision | Ruling | Date |
|---|---|---|
| `F1` backend rule | pending — default: measure, prefer Dawn within 10% | — |
| `F2` 2D art source | pending — default: vectors plus image layers, informed by `S7` | — |
| Linux reference machine | pending | — |
| Spend cap for real provider calls | pending | — |
| Blob remote | pending | — |

---

## Children

### Wave 0 — Spikes (deliverable = findings, never a merge)

#### S1: Authoring Corpus, Eval Sets and Cold-Agent Baseline — `spike`

- **Purpose:** Retire `U1`. Establish what the daily workload contains and whether agents can write the API, before the IR is built around it.
- **Acceptance:** a findings report with:
  - **Corpus:** 15–20 section briefs and target scripts covering mathematics, illustrated explainer, charts and data, 3D mathematics, and a generative cut, written against type stubs, a pure-Python IR builder and reference validator (binding times, float-escape rule, section model; no layout, no renderer), and a draft agent guide. The owner approves the brief list before scripts are written.
  - **Census and workload hand-off, delivered first:** for the three sections nominated as `W-math`, `W-illus` and `W-3d`, the counts that size them (paths, glyphs, layers, effects, translucent layers, blur settings, duration), published as soon as those three scripts exist so `S2` and `S4` can reconcile their display lists. The full census follows: primitives, effects and timing patterns per script, and the features nothing uses.
  - **Eval sets and runner:** a development set of 24 briefs in `eval/dev/`; a sealed set of 24 briefs, 12 of them mathematics, outside the repository; each brief with hidden assertions over the IR; and a runner that starts a cold agent with guide, stubs and CLI, counts attempts, and checks assertions. The authoring model is pinned by id in the runner's configuration (initially `claude-sonnet-5-5`). Assertions over the layout dump are added later, by `C10`.
  - **Cold-agent baseline** on the development set, at validator level (the script builds, the validator accepts it, the IR assertions pass): success rate, first-attempt rate, attempts to valid, and failures by class (non-existent API, float escape, timing model, section boundary). This is an upper bound on what `A2` can reach.
  - **Verdicts**, each by a registered rule: `play`-shaped sugar versus a did-you-mean error (take the variant with the higher first-attempt rate if the gap is 10 points or more, otherwise the smaller API); default timing idiom (tree of sequential and parallel groups anchored to cues versus general relative constraints, same rule); proposed `A2` thresholds; builder time per IR node; the section nominated as `C1`'s skeleton, with what it needs.
  - If the baseline on the better variant is below the `A2` success threshold, the report proposes an API revision and re-measures once.
- **Edges:** `blocked-by: —`; `blocks: C1, C6`.
- **Contracts:** feeds root `I1`, `I2`; defines the workloads of `P1-D5`.
- **Design inheritance:** root `I1`, `I2`, `I3`; `P1-D3`; `A2`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (dispatchable after the gate)`.

#### S2: Tier-0 Rasterizer Cost, Baselines and Frame Budget — `spike`

- **Purpose:** Retire `U2`. Measure what conflation-free 2D costs at 4K and whether the `A3` bars hold, against rasterizers that already exist.
- **Acceptance:** a findings report with:
  - **Workloads:** replayable display lists for `W-math` and `W-illus` (paths, fills, strokes, layers, filters, per-frame transforms, a fixed frame range), built from public SVG illustration and Typst-typeset equations at the sizes `P1-D5` states, then reconciled with `S1`'s census. Final numbers are reported on the reconciled lists.
  - **Prototype:** per-sample-mask sparse strips with GPU resolve and a minimal compositor, run from validated WGSL on a core WebGPU device at 4K and 1080p. Reported: CPU strip time, GPU time, peak GPU memory, which default limits 4K exceeds, and render, encode and end-to-end throughput separately. The resolve shader and one captured strip buffer are published early for `S4`'s backend comparison.
  - **Baselines:** `vello_cpu` and Blend2D on the same display lists, with each one's behaviour on the abutting-edge fixture.
  - **Mask width:** cost and maximum coverage error for 64-sample, 256-sample and hybrid masks, against exact analytic area on axis-aligned fixtures and the 256-sample reference elsewhere.
  - **Bars:** zero conflation bleed and at least 48 dB on the abutting-edge fixture; the `A3` render-throughput bars for `W-math` and `W-illus`.
  - **Verdict:** keep the mechanism; or keep it with a replaced bar and the evidence; or reopen it (a hybrid that pays for per-sample coverage only where edges meet, or an adopted rasterizer with supersampling), with the measurement that forces the change. A verdict from the Mac alone is provisional.
- **Edges:** `blocked-by: —` (starts on the stated sizes; its final numbers need `S1`'s hand-off); `blocks: C1`.
- **Contracts:** feeds root `I3`, `I4`, `I6`.
- **Design inheritance:** root `I4` Tier 0 and reference strategy, `I6`; `P1-D5`; `A3`, `A4`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (dispatchable after the gate)`.

#### S3: Typesetting Coverage, Equation Provenance, Helper Containment and SVG Import — `spike`

- **Purpose:** Retire `U3`. Find out how much real LaTeX the Typst path handles, and prove the helper's process boundary on both operating systems.
- **Acceptance:** a findings report with:
  - **Coverage:** `mitex_parser` → Typst on at least 2,000 LaTeX math strings harvested from public Manim sources: compile rate and failure classes. Bar: at least 95% compile.
  - **Layout against real LaTeX**, registered before any result is seen: a sample of 200 compiled strings drawn with a seed recorded in the findings before the harvest; both renderings set in the same math font family and scaled to the same em; a string passes when its overall width and height are within 5% and each top-level term's centre is within 0.15 em of its LaTeX position after aligning origins. Bar: at least 90% pass. If the spike judges this tolerance wrong, it reports results under both the registered tolerance and the one it proposes.
  - Below either bar, the report sizes the tail and recommends extending the emitter or promoting external TeX to a cached first-class path.
  - **Provenance:** on 20 representative `amsmath` equations, every glyph and every synthesized bar, radical and delimiter carries the id of its syntax node; repeated terms, reordered sums, and many-to-one and one-to-many correspondences (`x + x → 2x`, `a(b + c) → ab + ac`) resolve deterministically.
  - **Latency:** median under 5 ms per equation not seen before, in a warm helper. Cache hits are excluded.
  - **Containment**, on macOS and on Linux: a panic, a non-terminating job and a runaway allocation each end with the helper replaced, memory use bounded, and the daemon serving the next job. The report records which memory bound was installed on each OS and how it was verified. (On macOS an address-space limit cannot be set below the process's existing virtual size, so it is not a footprint budget.)
  - **SVG:** `usvg` in the helper imports a real illustration set into the node tree with ids and groups preserved, and reports what it flattens or drops.
- **Edges:** `blocked-by: —`; `blocks: C1`.
- **Contracts:** feeds root `I5`.
- **Design inheritance:** root `I5` helper, provenance and containment mechanisms; `A4`, `A6`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (dispatchable after the gate)`.

#### S4: GPU Substrate — Backend Route, Core-WebGPU Validity, Slang Targets, Transparency Cost — `spike`

- **Purpose:** Retire `U4`. Decide `F1` by measurement and find every place Tier 1 would leave core WebGPU, before a renderer exists to rewrite.
- **Acceptance:** a findings report with:
  - **Workload:** a replayable `W-3d` display list (translucent parametric surfaces, in-world labels, the blur its corpus section authors), sized from `P1-D5` and reconciled with `S1`'s census.
  - **Prototype:** 4× multisampled forward shading with depth peeling, a per-sample tie-break key, the `(O3, W3, S3)` resolve, an entity-id buffer and the coverage reduction; plus a Slug text card in perspective.
  - **Two runs, labelled separately.** *Validity:* the pipeline and the card are created and drawn from validated WGSL on a core WebGPU device with no optional features and default limits, at 1080p; the report lists every format, usage and limit constraint met and the layout that satisfies it. *Performance:* the same pipeline, and `S2`'s 2D resolve over its captured buffer, timed at 4K on Dawn with command validation and robustness transforms disabled, on Vulkan over KosmicKrisp, and on a throwaway direct-Metal harness on the M1 Max; and on Dawn-over-Vulkan against direct Vulkan on the Linux reference machine. The performance run proves nothing about validity.
  - **`F1` verdict** under the owner's rule and the 10% margin registered in the root; provisional if only the Mac was measured.
  - **Slang targets:** direct WGSL and Metal output against the SPIR-V fallback on these shaders, with a verdict per target.
  - **Transparency cost:** `W-3d` against its `A3` bar; the cost of the 12-layer correctness fixture, reported; whether dual depth peeling is needed.
- **Edges:** `blocked-by: —` (takes `S2`'s shader and buffer and `S1`'s hand-off when they are published); `blocks: C1`.
- **Contracts:** feeds root `I4`, `I6`; resolves `F1`.
- **Design inheritance:** root `I4` Tier 1 mechanisms, `I6`, `F1`; `P1-D5`; `A3`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (dispatchable after the gate)`.

#### S5: Provider and Narration Reality — `spike`

- **Purpose:** Retire `U5`. The conditioning design, conform policy, recovery guarantee and speech-sync bar all assume provider behaviour nobody has measured.
- **Acceptance:** a findings report from real calls under the owner's spend cap:
  - **Per provider:** accepted conditioning inputs and which combine (first frame, last frame, reference images, reference video); durations; output frame rate, codec, bit depth and colour tags; result URL lifetime; whether a seed reproduces output; cost per second by tier; whether the provider offers a per-key quota and a usage API.
  - **Recovery:** whether a request that was accepted but whose reply was lost can be found again by an identifier the client chose, and its result downloaded. This decides which providers the no-loss guarantee covers.
  - **Conditioning fidelity:** how closely a returned clip's first and last frames match the frames supplied, which sets the tolerance the cut and conform policy must absorb.
  - **Draft and final:** whether a draft-tier result predicts the final-tier result for the same request well enough to approve on.
  - **Cadence:** sample clips of provider-rate video conformed to 60 fps by nearest frame, by blending and by learned interpolation, for the owner to judge.
  - **Narration:** word-timestamp error of provider timestamps and of forced alignment against hand labels, on at least 5 minutes of spoken mathematics; the speech-sync tolerance `A1` registers.
  - **Verdicts:** the adapter contract; the draft and final tier mapping; the default conform policy; whether interpolation enters Phase 1; guidance on master frame rate for videos with generative cuts.
- **Edges:** `blocked-by: —`; `blocks: C6, C7`.
- **Contracts:** feeds root `I5`.
- **Design inheritance:** root `I2` materialization order, `I5`; `A1`, `A6`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (dispatchable after the gate and the owner's spend cap)`.

#### S6: Expression Shaders in the Edit Loop — `spike`

- **Purpose:** Retire `U6`. A changed `ExprIR` expression may need a new shader inside the one-second loop, and how expressions reach the GPU is fixed in the skeleton.
- **Acceptance:** a findings report with the time from a changed expression to a drawable pipeline, on the M1 Max and on the Linux reference machine, for 20 expressions of the kinds the corpus uses (plotted functions, parametric curves and surfaces with derivative normals), through three paths: generating Slang and compiling it; emitting the target shader language directly from `ExprIR`; and a fixed interpreter shader over an expression tape. Reported per path: latency cold and warm, steady-state frame cost, and whether it stays inside core WebGPU. Bar: some path at 250 ms or less. Verdict: the path for the edit loop and the path for masters, which may differ.
- **Edges:** `blocked-by: —`; `blocks: C1`.
- **Contracts:** feeds root `I2`, `I6`.
- **Design inheritance:** root `I2` `ExprIR`, `I6` shader mechanisms; `A3` edit loop.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (dispatchable after the gate)`.

#### S7: 2D Art Source — `spike`

- **Purpose:** Retire `U7` and inform `F2`. Whether agents and image models can produce consistent, layered, riggable illustration decides video (b) and the scope of `C2`.
- **Acceptance:** for one illustrated corpus section (a character, a background, three props), the art produced by each route still open after the owner's ruling: agent-written vectors; image-model raster layers; a mix. For each: the assets, shown as stills and as a simple posed sequence made with existing tools; whether style holds across the set; whether the parts separate cleanly enough to rig; attempts and cost. The owner judges the results, and the findings record their ruling on `F2` and what it means for `C2`'s scope.
- **Edges:** `blocked-by: —`; `blocks: C2`.
- **Contracts:** resolves `F2`.
- **Design inheritance:** root `F2`, `I4` content-kernel mechanisms.
- **Required:** conditional — skipped if the owner rules `F2` and does not want the evidence.
- **Status:** `not-dispatched (dispatchable after the gate and the owner's spend cap)`.

---

### Wave 1 — Walking Skeleton

#### C1: Walking Skeleton — One Real Section from Python to MP4 — `plan`

- **Purpose:** Prove every seam end to end on one corpus section and establish what all other children build on: build system, CI, trunk, schema, evaluation core, section model, render keys. Breadth is not this child's job.
- **Acceptance:**
  - **G1 — Build and CI:** the C++ core, the Rust helper and the Python packages build on macOS arm64 and Linux x86-64, in release and under address and undefined-behaviour sanitizers. CI validates every corpus script against `S1`'s reference validator, and production-builds and renders the supported list, which starts with the skeleton section.
  - **G2 — IR and evaluation core:** schema with generated canonical hash; a round-trip test (Python → wire → C++ → `.pldn` → reload) that preserves every bit including `-0.0`, and a test that every field not marked non-semantic changes the hash. Binding-time validation including `RUNTIME_INPUT_IN_BAKED_SINK`, and one closed-package test in which a `RuntimeInput` slider moves an `ExprIR` curve. `ExprIR` value, derivative (within 1e-6 of finite differences) and interval evaluators. Timing solve fixtures: a conflicting cycle is named; a hard half-frame offset raises `GRID_INFEASIBLE`; the odd-sum case returns whole frames; two runs agree. Track fixtures: half-open boundaries, `from_current()`, `AMBIGUOUS_PREDECESSOR`, `PROPERTY_CONFLICT`. Section model: section id, local time on the frame grid, frame rate in the package hash, exported duration and exit poses, a two-section program with carry in which changing the export rebuilds the importer.
  - **G3 — One section end to end:** the 2D mathematics section `S1` nominated (equation, layout, plotted function, narration cues, a baked spring) runs from plain `python3` through the daemon and helper to a Tier-0 render on the backend `S4` selected, encodes to MP4, and replays from its `.pldn` with no Python to bit-identical raw frames on the same host. Its speech cues come from a fixture of word timestamps; the lockfile format is `C6`'s to publish, and the fixture moves to it when it lands. Expressions reach the GPU by the path `S6` selected. The path jail rejects an out-of-root reference. Basic lint, a contact sheet and a layout dump work on it. The warm edit loop is measured against `A3`.
  - **G4 — Render keys:** canonical `FrameSnapshot` hashing; a section-level render cache; cached and `--no-cache` renders bit-identical.
  - **G5 — Look gate:** the owner reviews three short clips rendered from sections on the supported list.
  - If `S2` or `S4` reported a provisional verdict, `C1` repeats that measurement on the Linux reference machine before Wave 2 dispatches.
- **Edges:** `blocked-by: S1, S2, S3, S4, S6`; `blocks: C2, C3, C4, C5, C7, C8, C9, C10`.
- **Contracts:** first implementation of what becomes `X1`, `X3`, `X4`.
- **Design inheritance:** root `I1`–`I6`; `P1-D1`–`P1-D7`; the verdicts of `S1`–`S4` and `S6`; `A3`, `A5`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by S1, S2, S3, S4, S6)`.

---

### Wave 2 — Parallel Breadth on Trunk

#### C2: 2D Illustration — Content Kernel, Compositor, SVG, Image Layers, Rigs — `plan`

- **Purpose:** Kurzgesagt-class programmatic 2D over the Tier-0 path.
- **Acceptance:**
  - **Curves:** arc-length trim, dashing, offsetting, booleans (union, subtract, intersect, exclusive-or) and fillets match analytic fixtures; rendered flattening error stays within 0.1 px; morphs between shapes of different topology run without self-intersection pops on the fixture set.
  - **SVG:** the illustration set imports with ids, groups, gradients, clips and masks intact and animatable; unsupported features produce diagnostics; at least 95% of the resvg tests in the categories the plan declares in scope pass at the registered tolerance.
  - **Compositor:** multi-stop gradients, clipped shading and rim bands, grain and halftone, blend modes, alpha and luma mattes, blur, glow, drop and inner shadow, displacement. Abutting edges meet the `A4` conflation bar. Unchanged layers are reused bit-identically.
  - **Image layers:** raster images place, transform, mask and mesh-warp, colour-managed from their tags, and are read from the blob store by hash. *(Scope follows the `F2` ruling.)*
  - **Themes:** design tokens and tactile styles restyle a section without touching its structure.
  - **Rigs:** bones, analytic two-bone IK, baked iterative IK and follow-through springs, bendy limb strokes, cage warp on vectors and images; a moving rig passes same-host shard parity.
  - Every compositor shader passes the conformance lane; the illustrated corpus sections join the supported list; `W-illus` meets its `A3` bars.
- **Edges:** `blocked-by: C1, S7`; `blocks: C10`.
- **Contracts:** root `I2`, `I3`, `I4`, `I6`.
- **Design inheritance:** root `I4` Tier 0 and content-kernel mechanisms; `S2`, `S3`, `S7` verdicts; `A3`, `A4`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1, S7)`.

#### C3: Authoring Surface, Mathematics, Charts and Program Manifest — `plan`

- **Purpose:** The complete agent-facing API for mathematics, layout, charts and programs, with the guide and the eval that keep it writable.
- **Acceptance:**
  - **Surface:** the API in the shape `S1` selected, with type stubs and an agent guide; a diagnostic naming the fix for every failure class `S1` recorded and for accidental Manim CE idioms.
  - **Authoring guards:** the five-case `float()`/`bool()` matrix of `A6` passes in the production SDK, with the permitted `Constant` and static-geometry reads as controls.
  - **Programs:** a program file assembles sections with ids, carry, transitions and audio tails, and emits the closed program manifest that `C7` consumes; a boundary pop is linted; changing an export marks its importers for rebuild.
  - **Mathematics:** `MathTex` with structural morphing (repeated terms, reordering, many-to-one and one-to-many), term highlight, braces, and the `engine="tex"` opt-in, whose cold-cache width read raises `UNMATERIALIZED_EXTERNAL_TEX` and whose measured width feeds layout; `Axes`; `NumberPlane` stable at 1,000× zoom; `ParametricCurve` with traced and build-time-sampled functions, and plots that break at discontinuities; `ParametricSurface` with derivative normals; `RiemannRectangles`, `VectorField`, `MatrixTransform`, `Graph`.
  - **Layout:** flex and grid containers; key-pose avoidance valid over the swept interval; continuous anchoring; layered flowchart and graph layout with routed edges.
  - **Charts:** animated bar, line, scatter and pie charts, flowcharts and node graphs with automatic ticks and collision-free labels.
  - **Eval in CI:** every API change runs the development set against trunk and fails on a reproducible regression. The rule that defines "reproducible" is fixed in the plan and must raise a false alarm on fewer than 5% of changes; failing twice in a row does not meet that, since 85%-reliable runs do it by chance on 42% of changes.
  - The mathematics corpus sections join the supported list as trunk becomes able to render them.
- **Edges:** `blocked-by: C1` (may dispatch when `G2` is on trunk); `blocks: C10`.
- **Contracts:** root `I1`, `I2`, `I3`, `I5`.
- **Design inheritance:** root `I1`; `S1`, `S3` verdicts; `P1-D3`; `A2`, `A6`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C4: Frame Pipeline — Colour, Shutter Resolve, Overlay Composite, Output Transforms — `plan`

- **Purpose:** Everything between rendered layers and an output frame. Every video depends on it, including those with no 3D.
- **Acceptance:**
  - **Colour:** view transforms (AgX, ACES 2.1) and display-linear compositing in the output's primaries; GPU results match OpenColorIO's CPU processor per `A4`.
  - **Authored colour:** the byte-identity and ΔE2000 bullets of `A4` on sRGB-encoded output, Rec.709 video and Display P3. *(PQ HDR10 follows the census, `P1-D3`.)*
  - **Video output convention:** a test of tagged patterns in the players the videos are watched in (at least a browser on YouTube-style playback, QuickTime and VLC) fixes the default video transform and tags; the owner sees the comparison.
  - **Resolve:** shutter-step accumulation with the correlated formula of root `I4`; an interface through which a 3D pass supplies `(O3, W3, S3)`; the fixtures `TM(mean L)` and the swapped-backdrop pair pass against a synthetic scene-referred backdrop. 2D motion blur costs in proportion to screen velocity.
  - Its shaders pass the conformance lane; `W-math` meets its `A3` bars with and without motion blur.
- **Edges:** `blocked-by: C1`; `blocks: C10`.
- **Contracts:** root `I3`, `I4`, `I6`.
- **Design inheritance:** root `I4` colour and resolve; `A3`, `A4`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C5: Tier-1 3D and 2D-in-3D — `plan`

- **Purpose:** Production Tier-1 rendering with exact 2D-in-3D integration, aligned with Tier 2 in materials and units.
- **Acceptance:**
  - **Shading:** forward OpenPBR with physical lights, image-based lighting and a physical camera; the analytic 3D fixtures of `A4` pass.
  - **Transparency:** the guarantee of root `I4` holds on its fixtures: twelve layers, coplanar layers from distinct draws, preview overflow reported, master completes or errors.
  - **2D-in-3D:** every embedding in both radiometric domains; `DISPLAY_BEHIND_TRANSMISSIVE` raised where specified.
  - **Resolve:** the 3D pass supplies `(O3, W3, S3)` through `C4`'s interface; once `C4`'s resolve is on trunk, the emissive-trail and in-world-card fixtures of `A4` pass; static-view reuse is bit-identical to `--no-cache`.
  - **Assets:** glTF import with axis conversion, its files read from the blob store by hash; the Khronos sample subset within the registered tolerance; the importer fuzzed.
  - **Diagnostics:** entity ids, backdrop radiance and per-entity coverage with the semantics of root `I4`, passing the `A4` coverage fixtures.
  - Every Tier-1 pipeline passes the conformance lane; `W-3d` meets its `A3` bars. *(The large-bokeh pass follows the census, `P1-D3`.)*
- **Edges:** `blocked-by: C1`; `blocks: C10`.
- **Contracts:** root `I3`, `I4`, `I6`.
- **Design inheritance:** root `I4`, `I6`; `S4` verdict; `A3`, `A4`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C6: Materializer — Broker, Spend, Blob Store, Provider Adapters, Speech — `plan`

- **Purpose:** The privileged side: everything between a declared generation or speech request and a durable, locked asset.
- **Acceptance:**
  - **Formats first:** the request manifest and the section lockfile format are published in the interface ledger as its first milestone, and `C1`'s speech fixture is converted to the lockfile format.
  - **Broker and spend:** the brokered-profile, spend, binding-identity and fresh-clone tests of `A6` pass against a deterministic mock provider in CI; the documentation states what the local profile does and does not provide.
  - **Blob store:** put, get, verify, push to and hydrate from the remote, for materialized media and for imported assets; a paid completion is acknowledged only after local and remote durability; the blob-closure half of `A5`'s second-machine check.
  - **Adapters:** video, image and speech adapters to the contract `S5` set, with draft and final tiers, an attempt cap and approval records; recovery by client identifier where the provider supports it; placeholder plates before anything is materialized; forced alignment as a fallback for word timestamps.
  - **Conditioning:** the conditioning modes `S5` found available; the staleness cases of `A6`, including accept-and-repin.
  - **Orchestration:** once `C1` is on trunk, the eight-step materialization order of root `I2` runs for a section, including `SPEECH_REQUEST_DRIFT`.
- **Edges:** `blocked-by: S1, S5` (runs beside `C1`; its orchestration milestone lands after `C1`); `blocks: C10`.
- **Contracts:** root `I2`, `I5`.
- **Design inheritance:** root `I5`; `S5` verdicts; `A5`, `A6`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by S1, S5)`.

#### C7: Media and Assembly — Conform, Encode, Chunks, Program Assembler, Narration Mux — `plan`

- **Purpose:** From rendered frames and locked media to a finished master.
- **Acceptance:**
  - **Media in:** locked clips and stills decode into the frame pipeline, colour-managed from their tags; conform policies for cadence, colour match and transition absorb duration and cadence residuals; interpolation if `S5` ruled it in.
  - **Encode:** hardware and software encoders; closed-GOP chunks keyed by render keys and encode preset; the chunk bullet of `A5`.
  - **Assembly:** a program assembler that consumes the program manifest with no Python, renders transition overlaps, rechecks boundary pops, audio-tail collisions and caption offsets on every assembly, runs the narration mux once, and writes captions; the incremental-render bullets of `A3`; the assembly half of `A5`'s second-machine check.
  - **Workers:** stateless `--frame-range` workers; the shard-parity bullet of `A5`.
- **Edges:** `blocked-by: C1, S5`; `blocks: C10`.
- **Contracts:** root `I3`, `I5`.
- **Design inheritance:** root `I3` render-key caching, `I5` media mechanisms; `S5` verdicts; `A3`, `A5`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1, S5)`.

#### C8: Lint, Diagnostics Consumers and Review Artifacts — `plan`

- **Purpose:** The agent's self-correction loop: findings an agent can act on, and artifacts that show layout and motion without a human watching.
- **Acceptance:**
  - **CPU layer:** swept-interval collisions aware of semantic roles and relations, safe frames per aspect, legibility, reading time, boundary pops, never-visible elements, timing slack and infeasibility, and the diagnostic codes of the root spec, each with entity id and `file:line`.
  - **Rendered layer:** contrast, focal occlusion and flicker on the deterministic schedule of root `I5`, each finding with measured value against threshold and affected time range, plus an evidence crop on request.
  - **Accuracy:** every defect in the seeded defect suite is caught; zero error-level findings on the clean corpus sections, including illustrated sections with intentional decorative overlap.
  - **Artifacts:** contact sheet; per-timestamp layout dump (bounds, visibility, order, style) with a published schema; filmstrips or onion skins for a time range; a timeline table of clips against narration words.
  - **Loop:** lint results are reused per section and per render key; the `A3` edit-loop bar holds on corpus sections.
- **Edges:** `blocked-by: C1`; `blocks: C10`.
- **Contracts:** root `I3`, `I4`, `I5`.
- **Design inheritance:** root `I5` lint and review mechanisms; `A2`, `A3`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C9: Reference Suite, Conformance Lane, Parity Gates and Hardening — `plan`

- **Purpose:** The evidence machinery for `A4`–`A6`, independent of the children it checks.
- **Acceptance:**
  - **Reference suite:** the six parts of root `I4`'s reference strategy run in CI and accept fixtures from the other children as they land. Tolerances for the external suites are registered in this child's plan before the first run.
  - **Conformance lane:** every Tier 0/1 pipeline on trunk is created and drawn from validated WGSL on a core WebGPU device with no optional features and default limits at 1080p; a pipeline that cannot be is a CI failure.
  - **Cross-checks:** backend-against-backend comparison where more than one exists, and the shaders on a CPU Vulkan driver as an extra executor.
  - **Parity gates:** the same-host checks of `A5`.
  - **Hardening:** sanitizer builds; fuzz corpora for the third-party-format parsers; crash-only daemon restart with caches intact; the helper containment cases; the capability manifest check on the Linux reference machine; the harness for the brokered-profile tests.
- **Edges:** `blocked-by: C1`; `blocks: C10`.
- **Contracts:** root `I3`, `I4`, `I5`, `I6`.
- **Design inheritance:** root `I4` reference strategy, `I5` hardening, `I6`; `A4`, `A5`, `A6`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C11: Additional GPU Backend — `plan`

- **Purpose:** Exists only if the `F1` ruling and `S4`'s verdict require Phase 1 to ship more than one backend behind the RHI interface.
- **Acceptance:** the additional backend runs every Tier 0/1 pipeline on trunk; `A4` passes on it; `A3` holds on the machine it serves; backend-against-backend comparison passes in `C9`.
- **Edges:** `blocked-by: C1`; `blocks: C10`. `conditional-on: F1 ruling and S4 verdict`.
- **Contracts:** root `I6`.
- **Design inheritance:** root `I6`, `F1`; `S4` verdict.
- **Required:** conditional.
- **Status:** `not-dispatched (conditional)`.

---

### Integration — Runs Beside Wave 2

#### C10: Integration, Three Videos and the Acceptance Measurements — `plan`

- **Purpose:** Integration is work with an owner, not a status flip at the end. This child keeps real programs running on trunk from the skeleton onward, fixes the seams only real videos expose, and takes the `A1`–`A3` measurements.
- **Acceptance:**
  - **M0 — Assertion sets:** once the layout-dump schema is on trunk, layout-level assertions are added to the development and sealed briefs. The sealed additions stay outside the repository.
  - **M1 — First full-length program:** as soon as `C3`'s mathematics, `C6`'s speech, `C7`'s encode and assembly and `C8`'s basic lint have merged, a multi-section narrated mathematics program of at least 8 minutes with real speech builds and renders on trunk and stays in CI. The owner looks at it.
  - **M2 — Three videos:** the `A1` videos exist as programs in the repository with their lockfiles, masters and captions; the scheduling and speech-sync checks are recorded; the owner has reviewed each, and every engine defect they named is fixed.
  - **M3 — Measurements:** the sealed `A2` run of 72 with per-brief results and the linter's agreement figures; the 12 blind pairs (the same mathematics briefs authored in Manim CE by the same model) with the owner's choices; the `A3` measurements on both reference machines; wall-clock, attempts and provider cost per finished minute.
  - Every defect found is fixed on trunk through the child that owns the code, or logged with the owner's agreement to ship with it.
- **Edges:** `blocked-by: C1`; closes after `C2`–`C9` (and `C11` if it exists); `blocks: —`.
- **Contracts:** exercises `X1`–`X6` before they freeze.
- **Design inheritance:** `A1`–`A3`; `P1-D3`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

---

## Ordering & Dependency Map

```
Wave 0, all parallel:
  S1 authoring ─┐
  S2 2D cost ───┤
  S3 typesetting┼──► C1 walking skeleton ──► C3, C4, C5, C8, C9, (C11 if required)
  S4 GPU ───────┤            │
  S6 shaders ───┘            ├──► C7 media and assembly   (also needs S5)
  S5 providers ──────────────┤
  S7 art source ─────────────┴──► C2 2D illustration      (also needs C1)
  S1 + S5 ──► C6 materializer   (runs beside C1)

C1 ──► C10 integration (runs beside Wave 2; closes after C2–C9 and C11)
C10 ──► Recomposition: A1–A6, Scale Review, freeze X1–X6
```

Hand-offs inside Wave 0: `S1` publishes workload sizes to `S2` and `S4`; `S2` publishes its resolve shader and a captured buffer to `S4`.

## Verification

- **This composite:** self-review; a design critique and two technical reviews were run across the two revisions before this one, and their findings are folded in.
- **Spikes:** committed findings against the bars registered in each section; no merge into production paths.
- **Plans (`C1`–`C11`):** standalone execution documents under `docs/doperpowers/plans/`, each with an independent buildability review.
- **Branches:** whole-branch `doperpowers:review-code` at `high` for `C1`, `C3`, `C4`, `C5`, `C6`, `C11` and `medium` for `C2`, `C7`, `C8`, `C9`. `C10` is verified by the owner's reviews and the recorded measurements.
- **Recomposition:** Scale Review, `A1`–`A6` on both reference machines, lineage check of every child's parent pin, then the freeze.

## Risks & Mitigations

| Risk | Mitigation |
|---|---|
| Cold agents fail on the API | `S1` measures before the IR hardens; one API revision is budgeted; the development set runs on every API change and the sealed set stays unseen. |
| Per-sample 2D misses the throughput bars | `S2` measures against baselines and names the fallback mechanism. |
| Tier 0/1 needs something outside core WebGPU | `S2` and `S4` create the real pipelines on a core device; `C9` keeps the lane in CI. |
| The chosen backend route is slower on Linux than on the Mac | Mac-only verdicts are provisional; `C1` repeats them on Linux before Wave 2. |
| Typst covers too little LaTeX | `S3` measures on 2,000 real equations and sizes the fallback. |
| Providers differ from their documentation | `S5` makes real calls; adapters are written to its findings. |
| Agents and image models cannot produce usable 2D art | `S7` tries each open route on one section before `C2` is scoped. |
| Shared schema drifts across parallel children | Trunk merges, one schema owner (`P1-D4`). |
| Integration defects surface only at the end | `C10` keeps a full-length program on trunk from mid-Wave 2. |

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
| `S6` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s6-findings.md` | `not-dispatched` | — |
| `S7` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s7-findings.md` | `not-dispatched (conditional)` | — |
| `C1` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c1-walking-skeleton.md` | `not-dispatched (blocked-by S1–S4, S6)` | — |
| `C2` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c2-2d-illustration.md` | `not-dispatched (blocked-by C1, S7)` | — |
| `C3` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md` | `not-dispatched (blocked-by C1)` | — |
| `C4` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c4-frame-pipeline.md` | `not-dispatched (blocked-by C1)` | — |
| `C5` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c5-tier1-3d.md` | `not-dispatched (blocked-by C1)` | — |
| `C6` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c6-materializer.md` | `not-dispatched (blocked-by S1, S5)` | — |
| `C7` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c7-media-assembly.md` | `not-dispatched (blocked-by C1, S5)` | — |
| `C8` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c8-lint-review.md` | `not-dispatched (blocked-by C1)` | — |
| `C9` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c9-reference-hardening.md` | `not-dispatched (blocked-by C1)` | — |
| `C10` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c10-integration-videos.md` | `not-dispatched (blocked-by C1)` | — |
| `C11` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c11-additional-backend.md` | `not-dispatched (conditional)` | — |

## Outcomes & Retrospective

Pending — written when Phase 1 closes after the Scale Review, `A1`–`A6`, and the freeze of `X1`–`X6`.
