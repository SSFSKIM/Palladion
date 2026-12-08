# Phase 1 — Studio Visual Core (2026-12-05)

> **Parent:** `docs/doperpowers/specs/2026-12-05-palladion-design.md`, child `P1`, `parent-pin: 30ba3568365ab944239c03206684fee0ef2077a5 (sha256:c7f5500244e0ba977dc281b8866f509172e3e16f964356cf957f8beec001ceb3)`. **Level name:** Phase 1. Children dispatch per their grain hint, each carrying its section as its spec; every child artifact (plan, spike findings, ledger, PR, or ticket) opens by citing this document (path + child id + parent pin).

## Purpose

Build the engine for the daily workload: mathematics, 2D illustration and some 3D, narrated, with occasional generative cuts. When Phase 1 closes, an automated studio pipeline authors a video as a declarative Python script, iterates on it in about one second, materializes speech and generative media under a lockfile, and renders narrated 4K60 masters on macOS Apple Silicon (Metal 4) and Linux GPU (Vulkan 1.3/1.4), re-rendering only the frames an edit changed.

Phase 1 is done when three real videos, written by agents, have gone through it and the owner has looked at them; when its speed has been measured on pinned workloads and pushed until further rounds stop paying; and when the correctness, portability and spend checks below pass. At Recomposition the cross-phase contracts `X1`–`X6` of the root spec freeze on that evidence.

Terms (`frame key`, `render key`, `render epoch`, `blob store`, the three processes) and the two assumptions about the authoring agents are defined in the root spec.

## Parent-Level Acceptance

All five hold on the Apple M1 Max (Metal 4) and on the Linux reference machine (Vulkan, `P1-D5`).

1. **A1 — Three real videos.** Agents author, from briefs:
   - (a) a narrated mathematics video of at least 8 minutes with real synthesized speech;
   - (b) a Kurzgesagt-style illustrated explainer of at least 3 minutes;
   - (c) a mixed video of at least 2 minutes with Tier-1 3D mathematics and at least one real conditioned generative video cut.
   - **Topics** (owner's ruling, 2026-12-07): remakes of three of the owner's OpenCognita chapters, so each can be compared side by side with the owner's Manim CE version made from the same brief: (a) `precalc-unit-circle`; (b) `ap2-u15c01-blackbody-photoelectric`, redone in a Kurzgesagt-like style; (c) `calcab-u8c05-disc-method`, with translucent solids of revolution and a generated potter's-wheel or lathe shot. Their sources and renders are in the reference set outside the repository (`~/.local/share/palladion-manim-ref/`, by these names; `precalc-unit-circle` also has four variants there).

   Each builds to a closed `ScenePackage`, passes `lint --strict` with zero errors, and renders a 4K60 master with loudness-normalized narration and a caption file.
   - **Scheduling:** every visual cue fires within ±1 frame of its cue timestamp in the lockfile.
   - **Speech sync:** on at least 20 hand-labelled cues per video, at least 90% of visual events land within 100 ms of the spoken word's onset in the decoded master audio and none beyond 200 ms (registered here, before any measurement of a video; restated from "every cue within 100 ms" after `S4` measured provider timestamps at 95% of words within 100 ms, under which a 20-cue all-pass holds only about 37% of the time).
   - **Owner review:** the owner reviews each video. A note describing something the engine did wrong becomes corrective work before closure. A note on content or authoring taste goes to the briefs and does not block.
   - **Recorded, not gated:** agent wall-clock, build attempts and provider cost per finished minute.
2. **A2 — Speed, measured and pushed.** No number here passes or fails (owner's ruling, 2026-12-06: no speed goal; measure, and aim as high as possible).
   - **The performance record** exists for the reference machines on the pinned workloads of `P1-D5`: edit-loop time (plain `python3` → IR → solve, layout and lint → 12-cell contact sheet, warm, including an edit that changes an `ExprIR` expression); render throughput at 4K60 master and 1080p preview settings; encode throughput per encoder; end-to-end throughput; incremental rebuild time; and the speedup over Manim CE rendering the content of `W-math` at the same resolution. Every lint diagnostic carries a stable semantic node id and Python `file:line`.
   - **Tracking:** the pinned workloads run on every merge, and a slowdown beyond measurement noise is reported to the child whose merge caused it.
   - **Convergence:** optimization stops when two consecutive profile-driven rounds each gain less than 5% on every pinned workload. The record then states what limits each workload.
   - **Incremental render** (a property, not a speed): after an edit that changes the frames of one stretch of video (a), the master rebuild re-encodes only the chunks that contain a frame whose render key changed, and renders only those frames where the frame cache still holds the rest of the chunk. Two fixtures: inserting and deleting one frame early in a video of independently locked utterances and beat-local animation re-renders and re-encodes nothing after the edited chunk, with timestamps continuous; an edit that makes the solve change later durations invalidates exactly the frames it changes. Peak disk and memory of the frame cache are recorded on the 8-minute video.
3. **A3 — Visual correctness.** The reference suite of root `I4` passes on both native backends, for every pass implementation a render preset can select (root `I6`):
   - abutting flat shapes within one isolation group show zero conflation bleed and at least 48 dB PSNR against the exact-area 2D coverage reference; with curves flattened as the renderer flattens them, per-pixel coverage error stays within 0.12 and its RMS over edge pixels within 0.025 (`S1`'s calibrated floor); Tier 0 flattens within 0.05 px, since at 0.1 px the hairlines of the GUST italic face in the regenerated `F-coverage` reach 0.1214 (`C1`'s `K5.a`, 3974a20);
   - an opaque display-referred sRGB colour is byte-identical on sRGB-encoded output, and within ΔE2000 of 1 under the declared output transform on Rec.709 video, Display P3 and PQ HDR10, on `Screen` and `PlanarInWorld`;
   - GPU colour matches OpenColorIO's CPU processor for AgX and ACES 2.1 within one code value at 8 bits;
   - a 12-layer translucent stack equals sorted back-to-front compositing, including coplanar layers from distinct draws; a preview that caps layers reports `PEEL_CAP_EXCEEDED`;
   - the resolve fixtures pass: `TM(mean L)` with no overlay; the swapped-backdrop pair gives `0.50` and `1.00` in display-linear light when read as two shutter steps, and code values 128 and 255 when read as the two halves of one pixel (coverage inside a pixel blends in sRGB-encoded values, root `I4`); a 2D shape whose edge runs along a bright 3D outline, and an opaque overlay exactly covering a 3D shape that fills 90% of a pixel, stay within the per-sample-count tolerance registered in `C9`'s plan against the reference, and the error falls as 3D samples are added; a label riding a moving emissive object leaves no leak along the trail; a display-referred in-world card at 2-of-4 samples on a silhouette;
   - a large circle of confusion renders as smooth bokeh with no ghosting;
   - analytic 3D fixtures (white furnace, Lambert sphere, grey card at known EV) pass; Khronos glTF sample models and the in-scope resvg tests pass at tolerances registered in `C9`'s plan before its first run; equation layout stays within the tolerance and bar registered in `S2`'s section, measured against the pinned Manim CE's own classic-`latex` output (`S2`'s second registration: ink boxes, baseline-aligned), since parity is with Manim CE (root `I1`), on a holdout drawn with a seed registered before the run, of 1,000 strings: raised from 200 on 2026-12-07 (ruling of this spec's writer on `C1`'s recommendation), after two 200-string draws at 89.0% and 89.5% put the rate at the bar, where one draw of 200 (standard error about two points) passes or fails almost by chance and one of 1,000 (under one point) does not; a holdout whose results have informed a change to the emitter is not scored again; plots of `tan x`, `1/x` and `floor x` do not connect across discontinuities;
   - **Manim CE parity** (root `I1`): the parity scenes registered in `C3`'s plan, rendered by the pinned Manim CE release and by Palladion, agree within one pixel at 1080p on what is exactly defined, rate-function values and the positions and sizes of shapes placed by coordinates, at the registered frames; positions that depend on typeset text and `Transform`'s in-between shapes are judged by the side-by-side renders alone (owner's ruling, 2026-12-07; typeset text has its own layout bar above); a white shape at half opacity over black reads code value 128 ± 1 on sRGB output; the owner sees the side-by-side renders;
   - `DISPLAY_BEHIND_TRANSMISSIVE` is detected;
   - the two native backends agree with each other on every fixture within the tolerance registered in `C9`'s plan.
4. **A4 — Reproducibility and portability.**
   - **Second machine:** a `.pldn` package and its complete blob closure (materialized media and imported assets) render and caption a master on a machine with no Python interpreter, no network, no project checkout, an initially empty asset cache and the origin machine unreachable. Frame count, cue schedule and captions equal the origin's.
   - **Across hosts:** a master whose chunks were rendered on different machines of one backend shows no visible seam at chunk boundaries under the perceptual comparison of root `I5`; bit equality across hosts is not required.
   - **Same host:** raw frames are bit-identical between cached and `--no-cache` renders, between monolithic and shuffled random-access renders on cold caches, and across non-aligned shards (`0:137`, `137:419`, `419:600`) of a scene with a moving baked rig.
   - **Chunks:** masters encode as closed-GOP chunks; the stream-copy concatenation of encoded chunks decodes to exactly the concatenation of the separately decoded chunks, with the right frame count and continuous timestamps. With the lossless archival codec it decodes to the raw frames bit-for-bit.
5. **A5 — Spend, assets and guards.**
   - **Spend:** two concurrent refreshes racing for one remaining attempt make at most one provider call; a request beyond the per-asset attempt cap is refused; a final-tier request without a go-ahead record is refused, and a delivered asset without an approval record naming its hash does not enter the lockfile; a dropped provider reply enters `UNKNOWN_PENDING_RECONCILE` and is not resubmitted; a crash on either side of the durable acknowledgement loses no paid completion on providers that support recovery by client identifier (`S4`); a second build that would change a speech request fails with `SPEECH_REQUEST_DRIFT`.
   - **Fresh clone:** with an empty ledger and asset cache and access to the blob remote, materializing one new asset keeps every existing binding and re-spends nothing.
   - **Conditioning:** an unrelated edit, and a render-epoch change that leaves the pixels identical, both reuse the asset. A render-epoch change, a changed input blob, or a moved keyframe that visibly alters the conditioning frame raises `STALE_CONDITIONING`, as does a prompt edit. Accepting a stale asset re-pins it without spending. None of these spends by itself.
   - **Authoring guards:** in the production SDK, `float()`/`bool()` on each of the five forbidden cases of root `I1` raises its diagnostic before the script can branch on the value, and succeeds on a `Constant`; a `Time × RuntimeInput` value entering a baked sink fails with `RUNTIME_INPUT_IN_BAKED_SINK`.
   - **Robustness:** a lockfile entry naming a missing or mismatching blob is rejected; a reference to a file outside the project that is not in the blob store is reported at build time; a typesetting job that crashes or hangs ends with the daemon restarted, its on-disk caches intact, and the next job served; ASan + UBSan builds and libFuzzer corpora for the input boundaries (IPC framing, FlatBuffers `Verify*`, `ExprIR`, SVG, glTF, `.pldn`) run clean.

## Design

Phase 1 inherits `I1`–`I6` from the root. The rules below are local to Phase 1.

### P1-D1. Repository Layout (advisory — owned by `C1`)

- `python/palladion/` — the authoring SDK; `python/palladion_materializer/` — the materializer, a separate package and executable.
- `cpp/ir/` (schema, generated canonical hash, binding-time validator, `ExprIR` evaluators), `cpp/eval/` (time, timing solve, tracks, `EvaluatedScene`, `FrameSnapshot`, bakes), `cpp/curve/` (2D content kernel), `cpp/render/` (`RenderDelegate`, Tier 0, compositor, frame pipeline, Tier 1, entity ids), `cpp/rhi/` (the RHI interface with `vulkan/` and `metal/` backends), `cpp/media/` (encode, mux, assembly), `cpp/daemon/` (`palladiond`, lint, CLI modes).
- `rust/palladion_typeset/` — layout, typesetting and SVG parsing, a library linked into the daemon.
- `shaders/` — single-source Slang. `examples/` — real scenes that run in CI. `tests/` — unit, reference, parity, hardening. `perf/` — pinned workloads and the performance record. `spikes/` — Wave-0 prototypes, never merged into production paths.

### P1-D2. Sequencing (binding — breadth is never built on unmeasured unknowns)

1. **Wave 0 (`S1`–`S5`)** runs in parallel. `S1`, `S2`, `S3` and `S5` gate `C1`. `S4` gates `C6` and `C7`. Each spike writes findings to `docs/doperpowers/ledgers/2026-12-05-p1-<id>-findings.md`.
2. **Wave 1 (`C1`)** is the foundation: thin in every subsystem, wide across all of them, on both backends. `C6` runs beside it.
3. **Wave 2 (`C2`–`C9`)** runs in parallel on trunk. A child may dispatch as soon as the `C1` milestones its section names are on trunk. In every Edges line, `blocked-by` is what a child needs before it starts, and "closes after" is what it needs before it can close; `blocks: C10` on `C2`–`C9` means `C10` cannot close before them, not that it cannot start.
4. **Beside Wave 2:** integration (`C10`) and performance (`C11`) start when `C1` closes and run to the end of the phase.
5. **Recomposition** verifies `A1`–`A5`, runs the Scale Review, and freezes `X1`–`X6`.

### P1-D3. Scope and Real Scenes (binding)

Engineering capacity is treated as unlimited; what is scarce is calendar time and coordination. Nothing in this document is deferred to save effort. Work is cut so that as much as possible runs at once and so that every unit has one owner.

`examples/` holds real scenes, each a fragment of a video someone would publish, that together exercise every feature family in this document. They run in CI from `C1` onward on an explicit supported list, which only grows. The owner approves the topics of the three `A1` videos at the start, so every child builds toward them.

### P1-D4. Trunk and Schema (binding — replaces long-lived branches coordinated by a document)

Children merge to trunk in milestones, behind CI. One schema owner, the session holding this composite, lands shared IR additions on trunk; children rebase onto them. Parallel branches never reserve field-id ranges: FlatBuffers explicit ids must be contiguous from zero, so reserved gaps do not compile. The interface ledger (`docs/doperpowers/plans/phase1-interface-ledger.md`) is opened by this composite's session when Wave 1 dispatches. It records every shared record, file format, diagnostic code and diagnostic buffer with its owner and consumers; it coordinates, and what is on trunk is the contract.

### P1-D5. Reference Machines, Workloads and Prerequisites (binding)

- **Machines:** the Apple M1 Max development machine (macOS 27, Metal 4); an Apple M2 Pro with 16 GB reached over SSH (macOS 27), which serves as the second machine of `A4` and as the low-memory Mac in the performance record; a cloud NVIDIA L4 instance rented by the hour (Vulkan, HEVC and AV1 hardware encoding), a Jarvislabs GPU VM paused between uses, pinned by image and driver version (Ubuntu 22.04, driver 615.71.10, Vulkan 1.4.351 since 2026-12-07, the Nebius VM's driver; 580.196.07 and Vulkan 1.4.312 at provisioning), with a capability manifest of the Vulkan features Tier 1 requires. A measurement taken on the Mac alone is **provisional** until repeated on the L4. A **speed-ceiling machine**, an NVIDIA RTX PRO 6000 Blackwell Server Edition (96 GB, 1.6 TB/s, four NVENC engines), joins the performance record and `C11`'s optimization; it judges no `A` item, and it is `P2`'s reference machine (owner's ruling, 2026-12-06). `S3` measures on a Jarvislabs GPU VM (Ubuntu 24.04, driver 595.91.07, Vulkan 1.4.329). From `C11` on it is a Nebius preemptible VM in eu-south1, stopped between uses (Ubuntu 24.04, kernel 7.0, driver 615.71.10, Vulkan 1.4.351 at provisioning); the two machines' numbers are not compared, and `C11` takes its own baseline on the Nebius VM. Nebius may stop the VM with 60 seconds' notice, so a measured run that a preemption interrupts is discarded and rerun.
- **Workloads:** `W-math` (a typical 2D mathematics scene), `W-illus` (a heavy illustrated scene, on the order of 10⁴ paths and 50 filtered layers), `W-3d` (a Tier-1 scene with translucent parametric surfaces and in-world labels, about one million triangles as `S3` built it). In Wave 0 they are replayable display lists with fixed frame ranges and render presets, built by `S1` (2D) and `S3` (3D), so prototypes and existing rasterizers run the same input. Once the engine can render them, `C11` replaces each with a real scene from `examples/` of the same composition.
- **Prerequisites and their owners:**

| Prerequisite | Needed by | Owner |
|---|---|---|
| A cloud account able to start an L4 instance | Linux measurements in Wave 0; all Linux acceptance | done 2026-12-06: Jarvislabs, prepaid by the owner; provisioned by this composite's session |
| Topics of the three `A1` videos | `C10` | done 2026-12-07: the owner chose three of their OpenCognita chapters (`A1`) |
| Provider keys for real calls | `S4`, `C6`, `C10` | the owner |
| A cloud account for the speed-ceiling machine | `C11`, `P2` | done 2026-12-07: Nebius, the owner's account; the VM, its price cap and an agent service account that starts and stops it are provisioned by this composite's session |
| Blob remote (Cloudflare R2) | `C6`, `A4`, `A5` | done 2026-12-06: bucket `palladion-blobs` on the owner's Cloudflare account, created through this Mac's logged-in `wrangler`; an S3-API token scoped to that bucket, created 2026-12-07 through the owner's browser at their instruction, is stored on this Mac as `R2_ACCESS_KEY_ID`, `R2_SECRET_ACCESS_KEY` and `R2_ENDPOINT` |
| Look reviews | `C1` exit, `C10` | the owner |
| Webhook relay (an always-on HTTPS endpoint that records provider callbacks durably) | `C6`, `A5` | this composite's session provisions it; a Cloudflare Worker writing into the same account's R2 or KV is the expected form; it holds a dedicated OpenRouter key with a $1 limit (`OPENROUTER_RELAY_KEY`, created 2026-12-07 through the owner's browser at their instruction), placed as a Worker secret by `C6`. Deployed by `C6` on 2026-12-07; its URL is in this Mac's secret store as `PALLADION_RELAY_URL` and stays out of the repository, and its read token is `PALLADION_RELAY_TOKEN` |
| Code host and CI | `C1` (`G1`), every child's merge | done 2026-12-07: public repository `SSFSKIM/Palladion` on GitHub, no licence yet, created by this composite's session (spike branch `spike/s4` stays local: its data names this Mac's tailnet host); GitHub-hosted runners for work without a GPU; the M2 Pro (Metal) and the L4 (Vulkan) are driven over ssh by `C1`'s `tools/gate`, which posts their results as commit statuses (no self-hosted runner, since the repository is public) |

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
| Linux reference machine | NVIDIA L4, rented hourly as a Jarvislabs GPU VM (a VM, so the driver is pinned on our disk); the prepaid balance bounds spend | 2026-12-06 |
| Speed in acceptance | no speed goal; measure, and aim as high as possible | 2026-12-06 |
| Agent-authoring spike | none; models write unfamiliar code when given enough information | 2026-12-06 |
| Spend | no cap on GPU rental or on real provider calls; spend is reported | 2026-12-06 |
| Foundation scope | engineering capacity is unlimited; `C1` stays wide | 2026-12-06 |
| 2D art source | a mix: agents write vector art in code, image models supply raster layers; no spike | 2026-12-06 |
| Agent guide as a shipped deliverable | not specified; the wording of `I1` is enough, and more can be added later if needed | 2026-12-06 |
| A video as a program of sections | not now: it touches how scene transitions can be expressed; the single-script model stands and sections are tried later | 2026-12-06 |
| `Screen` overlay over 3D inside a pixel | correlated per 3D sample (root `I4`) | 2026-12-06 |
| Sandboxing and isolation | removed: no brokered profile or credential isolation, no path jail, typesetter linked into the daemon; the process split stays for speed and the ledger for paying once | 2026-12-06 |
| Rendered lint layer and per-entity coverage/backdrop buffers | removed from Phase 1; agents judge frames, CPU lint and the entity-id buffer stay | 2026-12-06 |
| Remaining spec-v4 items | all adopted: reference strategy without a CPU Tier-1 oracle, frame and render keys, no-visible-seam across hosts, versioned wire format, phase edges, tiers and approval records, cap outside the agent's reach and ledger outside the repository, timing idiom, priorities, invariants as properties | 2026-12-06 |
| Second Mac | an M2 Pro with 16 GB is available over SSH | 2026-12-06 |
| Manim parity | the rendered look and the motion of mathematics scenes match a pinned Manim CE release (not ManimGL); not pixel identity | 2026-12-06 |
| Manim CE coverage | the whole public visual vocabulary of the pinned Manim CE release, classified item by item (same result, deliberately better, general mechanism, or excluded with a reason); speed and quality bound how an item is built, not whether; usage counts order the work ("공개 어휘 전체", after the owner's "단순히 '자주 쓰는것 우선'보다는 더 기술적으로 정당화되는 목적이 필요") | 2026-12-07 |
| Manim parity, numeric part | one pixel at 1080p only on what is exactly defined (rate-function values, positions and sizes of shapes placed by coordinates); positions that depend on text or equations and `Transform`'s in-between shapes are judged by eye in the side-by-side renders ("텍스트·수식에 의존하는 위치, Transform의 중간 모양은 필요가 없지 않나 싶다") | 2026-12-07 |
| Manim parity source data | the owner's existing Manim CE videos, supplied outside the repository (337 videos, indexed in `~/.local/share/palladion-manim-ref/INDEX.md`); they fix the pinned parity release at Manim CE 0.20.1 | 2026-12-06 |
| Blending of 2D layers | among themselves in sRGB-encoded values, as Manim does; 3D and the overlay-over-scene composite stay linear (the overlay-over-scene part superseded on 2026-12-07, next row) | 2026-12-06 |
| Overlays over 3D | Manim-style everywhere: overlays meet the scene in sRGB-encoded values too, decoded before a pixel's samples and shutter steps are averaged, so a fade reads the same over 3D, over 2D and in Manim (half-opacity white over black is code 128, not 188). Accepted with it: translucent 2D over 3D mixes as Manim mixes rather than as light does, and dims HDR highlights more; in-world 2D and 3D translucency stay linear (root `I4`) | 2026-12-07 |
| Blob remote | Cloudflare R2 (S3 API, no egress fees, presigned HTTPS URLs that providers can fetch for reference-video conditioning) | 2026-12-06 |
| Draft and final | drafts are lower-resolution renders of the same request (Wan 3.0 480p) for composition and timing; finals are 720p/1080p; Prime is not a tier by default; approval binds to the delivered asset's hash | 2026-12-06 |
| Topics of the three videos | remakes of three of the owner's OpenCognita chapters, compared side by side with the owner's Manim versions: (a) `precalc-unit-circle`, (b) `ap2-u15c01-blackbody-photoelectric` in a Kurzgesagt-like style, (c) `calcab-u8c05-disc-method` with a generated potter's-wheel or lathe shot (`A1`) | 2026-12-07 |
| 8× multisampling | no 8× render preset in Phase 1: only the NVIDIA machines have it, `S3` measured +47–55% 3D GPU time over 4×, and a Linux-only preset would make Linux masters differ in look from Mac renders | 2026-12-07 |
| Code host and CI | a GitHub repository, `SSFSKIM/Palladion`, public with no licence yet ("you can make it public. no license yet"; first ruled private the same day); GitHub-hosted runners build and run what needs no GPU; GPU jobs run on self-hosted runners, the M2 Pro for Metal and the L4 for Vulkan, started only when a job needs them; children merge through pull requests behind these checks. Amended by this composite's session once the repository went public: no self-hosted runner, because a fork's pull request may rewrite the workflow and only an approval click would stand between it and the owner's mini; `tools/gate` drives the two machines over ssh and posts commit statuses on the head commit, which `tools/land` requires like checks | 2026-12-07 |
| Relay result archiving | the webhook relay stores each finished video in R2 itself, with a dedicated low-limit OpenRouter key held as a Worker secret, so no paid result depends on OpenRouter's retention (about 24 hours, `S4`) and `A5`'s recovery promise needs no time bound | 2026-12-07 |
| The mini's console | the mini stays logged in at its console as a standing state; a locked screen keeps the session. Metal over ssh is proven only with a console session, and `premerge (mac)` gates every landing, so after a reboot someone logs back in; `C1`'s `gpu-smoke` names the cause when no Metal device is created ("항상 로그인 유지") | 2026-12-07 |
| Spike branches on the public remote | deleted from the remote on 2026-12-07 after `spike/s1` was found to hold a capture of one scene of a published chapter and outlines from a GPL font; the history left as it is, reachable by SHA until GitHub collects it ("그대로 둬도됨") | 2026-12-07 |
| The AgX config Palladion bundles | written by Palladion (`C1`'s `K6`) from OpenColorIO's own transform types: the inset and outset matrices and the log2 range taken as numbers from Filament's Apache-2.0 implementation with a notice, and the contrast curve as a 1D table generated by a committed script from Filament's Apache-2.0 polynomial. Nothing is copied from `sobotka/AgX`, `EaryChow/AgX` or their generator scripts, which state no licence, nor from Blender's GPL-shipped config. It is not bit-identical to Blender's "AgX Base sRGB" (no luminance compensation for out-of-gamut input, and a different curve fit); the difference, measured locally against a Blender install on the registered patch and ramp set, goes to `C4` and `C5` as residue, and a later swap of the config needs no code change, only a rebuild, since view transforms are compiled in at build time (`K6.b`) (ruling of this spec's writer on `C1`'s recommendation) | 2026-12-07 |
| Phase 1 gate | the composite spec approved; merged to `main`; Wave 0 spikes start | 2026-12-06 |
| Speed-ceiling machine | RTX PRO 6000 Blackwell joins the performance record and `C11`; acceptance stays on the L4; reference machine for `P2`. `S3` uses the Jarvislabs VM already provisioned; from `C11` on it is a Nebius preemptible VM (stops, not deleted, on preemption; max price held at the on-demand rate, $1.80) ("S3 후 Nebius spot으로") | 2026-12-06 |
| Cadence of generative clips | nearest (frame doubling) by default; RIFE interpolation opt-in per clip; no blending ("기본은 nearest, RIFE는 클립별로 켜는 선택 옵션으로. 사실상 4 컷 차이가 거의 없다") | 2026-12-06 |
| Web constraint in Phase 1 | none: native first, speed first, engineering capacity assumed sufficient; the Tier 0/1 renderer uses every native capability that pays, and the web player is a `P5` port ("지금 페이즈에선 네이티브 최우선 성능 우선") | 2026-12-06 |
| `S4` providers | video and image through OpenRouter: Wan 3.0 (`alibaba/wan-3.0`) for video, GPT Image 2.6 (`openai/gpt-image-2.6-flare` and `-sunburst`) for images; speech through ElevenLabs | 2026-12-06 |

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
  - **Correctness property every candidate must meet:** zero conflation bleed and `PSNR >= 48 dB` on the abutting-edge fixture; and, for a transformed, masked layer, it can supply both the layer's full-pixel coverage and its alpha at given sub-pixel sample positions, which the `Screen` composite of root `I4` needs. `S3` consumes the output of the winning mechanism, not of a stand-in.
  - **Verdict:** the fastest mechanism that meets the property (the prototype as designed, a hybrid that pays for per-sample coverage only where edges meet, or an adopted rasterizer with supersampling), with its margin over the others and what limits it. A verdict from the Macs alone is provisional (`P1-D5`).
- **Edges:** `blocked-by: —`; `blocks: C1`.
- **Contracts:** Feeds `I3, I4, I6`.
- **Design inheritance:** Root `I4` (Tier 0, reference strategy); `P1-D5`; `A2`, `A3`.
- **Required:** required for parent acceptance (knowledge gate for `C1`).
- **Status:** `done` (2026-12-06). Verdict: hybrid 64-sample sparse strips with a GPU resolve (64-sample masks only in 4×4 tiles where edges of two or more draws or a clip meet). Zero bleed at 59.3 dB on the abutting-edge fixture; `b_s` exact at the 4 MSAA positions; on the L4 at 4K, `W-illus` renders at 35.2 fps, 2.2× the 256-sample masks and 18% below the conflating preview. `vello_cpu` and Blend2D fail the property at every supersampling up to 16×. The L4 is bound by CPU strip build and upload, the Macs by the GPU; end to end at 4K is bound by the hardware encoder. Mac margins are provisional (shared machine). Parent impact applied to root `I4`, `A3`, `C2`, `C11`.

#### S2: Typesetting Coverage, Equation Provenance, Robustness & SVG Import — `spike (findings, never a merge)`

- **Purpose:** Retire Unknown `U2`: find out how much real LaTeX the `mitex_parser` → Typst path handles, and whether Typst ever hangs or crashes on real input, as evidence on the owner's ruling that it lives inside the daemon.
- **Acceptance:** Committed findings report (`docs/doperpowers/ledgers/2026-12-05-p1-s2-findings.md`) with:
  - **Coverage:** `mitex_parser` → Typst on at least 2,000 LaTeX math strings harvested from public Manim sources: compile rate and failure classes. Bar: at least 95% compile.
  - **Layout against real LaTeX**, registered here before any result is seen: a sample of 200 compiled strings drawn with a seed recorded in the findings before the harvest; both renderings set in the same math font family and scaled to the same em; a string passes when its overall width and height are within 5% and each top-level term's centre is within 0.15 em of its LaTeX position after aligning origins. Bar: at least 90% pass. If the spike judges this tolerance wrong, it reports results under both the registered tolerance and the one it proposes.
  - **Usage ranking:** from the same harvest, how often each Manim CE mobject class, animation class and rate function appears, ranked; it sets the core animation set whose motion `C3` matches (root `I1`).
  - Below either bar, the report sizes the tail and recommends extending the emitter or promoting external TeX to a cached first-class path.
  - **Provenance:** on 20 representative `amsmath` equations, every glyph and every synthesized bar, radical and delimiter carries the id of its syntax node; repeated terms, reordered sums, and many-to-one and one-to-many correspondences (`x + x → 2x`, `a(b + c) → ab + ac`) resolve deterministically.
  - **Latency:** per-equation typesetting time through the library for equations not seen before, reported; cache hits excluded.
  - **Robustness:** every panic, non-terminating job and runaway allocation met on the 2,000-string corpus and on 100 deliberately malformed strings is recorded with its input. The spike's harness runs each string under an external watchdog with a per-string timeout, kills and restarts on a hang, and confirms a known-good string typesets afterwards, so one hang does not stop the run. The typesetter stays a library inside the daemon (owner's ruling); failures on input an author would plausibly write are reported to the owner with what a separate process would cost per equation.
  - **Layout:** `taffy` Flexbox and CSS Grid named areas measure `typst` text directly inside the library.
  - **SVG:** `usvg` in the library imports a real illustration set into the node tree with ids and groups preserved, and reports what it flattens or drops.
- **Edges:** `blocked-by: —`; `blocks: C1`.
- **Contracts:** Feeds `I5`.
- **Design inheritance:** Root `I5` (typesetting library, provenance); `A3` (layout tolerance), `A5`.
- **Required:** required for parent acceptance (knowledge gate for `C1`).
- **Status:** `done` (2026-12-06). Coverage 97.4% of 32,046 strings; layout fails the registered 90% bar with the plain emitter (73.0%) and reaches 87.5% on the registered sample and 91.0% on the pre-registered holdout with a TeX spacing model and classic TeX font parameters, so the verdict is to extend the emitter, not to promote external TeX; provenance, latency (0.18 ms median unseen on the L4), robustness on real input (zero events) and SVG import pass. Its parent-impact items are folded into `C1` and `C2` as advisory inheritance.

#### S3: GPU Substrate — RHI Shape on Vulkan & Metal 4, Core-WebGPU Validity, Slang Targets, Transparency — `spike (findings, never a merge)`

- **Purpose:** Retire Unknown `U3`: fix the RHI interface against both native APIs before it is built, since an interface designed on one and retrofitted to the other is the usual way two backends go wrong; and find every place Tier 0/1 would leave core WebGPU.
- **Acceptance:** Committed findings report (`docs/doperpowers/ledgers/2026-12-05-p1-s3-findings.md`) with:
  - **Workload:** a replayable `W-3d` display list (translucent parametric surfaces, in-world labels, motion blur) at the size `P1-D5` states.
  - **Prototype, written once in Slang:** 4× multisampled forward shading with depth peeling and a per-sample `(depth, draw_id)` tie-break key in a multisample-capable format; the correlated resolve of root `I4`, with unresolved samples kept on pixels whose samples differ and the per-sample `Screen` composite (its GPU time and memory reported, and both two-sample counterexamples checked across shutter steps and inside one pixel); an `EntityID` buffer; a Slug text card in perspective; and `S1`'s 2D resolve over its captured buffer. It runs on a hand-written Metal 4 harness on the M1 Max and a hand-written Vulkan harness on the Linux reference machine (and on the Mac through the KosmicKrisp Vulkan driver as a pre-flight).
  - **RHI interface proposal:** the interface both harnesses fit (command recording, resource binding within four groups, pipeline creation, multisampled targets, readback for encode), listing each place the two APIs differ and how the interface absorbs it, including Metal 4's command allocators and argument tables against Vulkan's descriptor sets and dynamic rendering.
  - **Validity run:** the same pipelines created and drawn from validated WGSL on a core WebGPU device with no optional features and default limits, at 1080p; the report lists every format, usage and limit constraint met and the layout that satisfies it.
  - **Slang targets:** direct Metal and WGSL output against the `SPIR-V → SPIRV-Cross / Naga` fallback on these shaders, with a verdict per target.
  - **Transparency:** plain depth peeling, Dual Depth Peeling, and any other exact technique that stays inside core WebGPU, on `W-3d` and on the 12-layer fixture (coplanar layers from distinct draws included); the verdict is the fastest exact one.
  - **Cross-backend:** frames from the two native harnesses compared, every difference explained.
- **Edges:** `blocked-by: —` (takes `S1`'s shader and buffer when published); `blocks: C1`.
- **Contracts:** Feeds `I4, I6`.
- **Design inheritance:** Root `I4` (resolve, static-view reuse, Tier 1), `I6`; `P1-D5`.
- **Required:** required for parent acceptance (knowledge gate for `C1`).
- **Status:** `done` 2026-12-07. Composed on the L4 (findings F9): the Vulkan winner under derived barriers, three frames in flight, the copy queue and zero-copy NVENC renders `W-3d` at 2.06× the first round's frame rate at 1080p and 2.27× at 4K, GPU-bound, frames bit-identical to the one-frame path; Apple's tile pass is not yet covered by pass declarations (root `I6` now gives the native-pass form). Follow-up: `S1`'s hybrid-64 output resolves and composites right on both native backends; the RHI's binding changes are pass-level declarations as the only synchronisation input and submission that never blocks (frames in flight, +52% frame rate on the L4); transparency is a fused compute-resolve A-buffer on Vulkan and tile-memory fragment lists on Metal, each bit-identical to the A-buffer; Apple's resolve and composite move into tile memory (−28% time, −54% memory at 1080p on the M2 Pro); zero-copy encode gives 1.48× end to end on the L4 and saves CPU time and latency on Apple. Apple timings are provisional. Parent impact 4–7 applied to root `I4`, `I5`, `I6` and to `C1`, `C5`, `C7`, `C9`. First round done 2026-12-06: one RHI interface shaped like core WebGPU runs one renderer unchanged on hand-written Metal 4 and Vulkan and on Dawn; every pipeline passes on a core WebGPU device; Slang's direct targets work; the A-buffer is the fastest exact transparency on the L4; Metal and Vulkan agree with every difference explained. Mac timings are provisional. Parent impact applied to root `I4` and `I6`; `W-3d` is about one million triangles.
- **Follow-up (owner's ruling, 2026-12-06: native first, speed first; no WebGPU constraint in Phase 1):** findings appended to the same report.
  - **Winner's output:** the 2D resolve and the per-sample `Screen` composite re-run on `S1`'s winning hybrid-64 captures (publication `3c10a8f` on `spike/s1`), on both native backends.
  - **Native RHI:** the interface revised native first: which native capabilities enter it and in what form (precise barriers derived from declared pass resources, more than one queue, bindless resources and push constants, subgroups, half-precision arithmetic, 64-bit atomics, early fragment tests, 8× multisampling where present), and where a pass is implemented per backend instead (tile memory on Apple, interlock on Vulkan).
  - **Transparency, native:** the fastest exact technique per backend, on `W-3d` and the 12-layer fixture, among at least: the A-buffer with early fragment tests and subgroup sorting; on Apple, imageblocks with raster order groups (tile-resident fragment lists with an exact overflow path); on Vulkan, fragment-interlock variants; plain peeling as the reference.
  - **Resolve on tile memory:** on Apple, the correlated resolve and the per-sample composite done in tile memory with memoryless multisampled targets, against the current store-then-resolve, with time and memory.
  - **Zero-copy encode:** the final target handed to the hardware encoder without a CPU copy (an `IOSurface`-backed texture into VideoToolbox; Vulkan external memory into NVENC or Vulkan Video encode on the L4), with throughput against the readback path.

#### S4: Provider & Narration Reality — `spike (findings, never a merge)`

- **Purpose:** Retire Unknown `U4`: the conditioning design, the conform policies, the lost-reply handling and narration-driven cue timing all assume provider behaviour nobody has measured.
- **Acceptance:** Committed findings report (`docs/doperpowers/ledgers/2026-12-05-p1-s4-findings.md`) from real calls, with the spend reported (the owner set no cap, 2026-12-06):
  - **Providers:** the dispatch brief names the video, image and speech endpoints, models and tiers to exercise (at least one of each).
  - **Per provider:** accepted conditioning inputs and which combine (first frame, last frame, reference images, reference video); durations; output frame rate, codec, bit depth and colour tags; result URL lifetime; whether a seed reproduces output; cost per second by tier; whether the provider offers a per-key quota and a usage API.
  - **Recovery:** whether a request that was accepted but whose reply was lost can be found again by an identifier the client chose, and its result downloaded. This decides for which providers `UNKNOWN_PENDING_RECONCILE` can be resolved without paying twice.
  - **Conditioning fidelity:** how closely a returned clip's first and last frames match the frames supplied, which sets the residual the `MediaNode` conform policies must absorb.
  - **Draft and final:** whether a cheaper tier's result predicts the final tier's result for the same request well enough to approve on.
  - **Cadence:** sample clips of provider-rate video conformed to 60 fps by nearest frame, by blending and by learned interpolation, for the owner to judge.
  - **Narration:** word-timestamp error of provider timestamps and of forced alignment against hand labels, on at least 5 minutes of spoken mathematics, judged against `A1`'s 100 ms criterion. Verdict: provider timestamps, forced alignment, or neither meets it.
  - **Verdicts:** the adapter contract; the default conform policy; whether interpolation enters Phase 1; guidance on master frame rate for videos with generative cuts.
- **Edges:** `blocked-by: —`; `blocks: C6, C7`.
- **Contracts:** Feeds `I2, I5`.
- **Design inheritance:** Root `I2` (materialization order), `I5`; `A1`, `A5`.
- **Required:** required for parent acceptance (knowledge gate for `C6`, `C7`).
- **Status:** `done` (2026-12-06; $8.05 on OpenRouter and 9,090 ElevenLabs credits). ElevenLabs `eleven_multilingual_v2` timestamps meet the sync criterion (95% of words within 100 ms, median 20 ms late); forced alignment does not (letter names land about 180 ms late); `eleven_v3` timestamps are unusable. Video and image verdicts, the webhook relay, approval binding and tiers are applied above and in `C6`; `A1`'s speech-sync bullet is restated as a rate.

#### S5: Expression Shaders in the Edit Loop — `spike (findings, never a merge)`

- **Purpose:** Retire Unknown `U5`: a changed `ExprIR` expression may need a new shader inside the edit loop of `A2`, and how expressions reach the GPU is fixed in `C1`.
- **Acceptance:** Committed findings report (`docs/doperpowers/ledgers/2026-12-05-p1-s5-findings.md`) with the time from a changed expression to a drawable pipeline, on Metal 4 and on Vulkan, for 20 expressions of the kinds real scenes use (plotted functions, parametric curves and surfaces with derivative normals), through three paths: generating Slang and compiling it; emitting the target shader language directly from `ExprIR`; and a fixed interpreter shader over an expression tape. A path is eligible only if its values and derivative normals on the 20 expressions match the CPU evaluator within a tolerance registered in the findings before the runs, including at conditionals and discontinuities. Reported per eligible path: latency cold and warm, steady-state frame cost, and whether it stays inside core WebGPU. Verdict: the fastest eligible path for the edit loop and the fastest for masters, which may differ.
- **Edges:** `blocked-by: —`; `blocks: C1`.
- **Contracts:** Feeds `I2, I6`.
- **Design inheritance:** Root `I2` (`ExprIR`), `I6`; `A2`.
- **Required:** required for parent acceptance (knowledge gate for `C1`).
- **Status:** `done` (2026-12-06). Verdict: the tape interpreter for the edit loop, kernels emitted directly from `ExprIR` for masters; the render preset fixes which evaluator a render uses, since the two agree within tolerance but not bit for bit (root `I3`).

---

### Wave 1 — Foundation

#### C1: Foundation — Every Seam, Both Backends, End to End — `plan`

- **Purpose:** Establish what every other child builds on, and prove each seam between subsystems on both backends before breadth fans out: build and CI, IR and evaluation core, the RHI with its Vulkan and Metal 4 backends, daemon and typesetting library, a minimal Tier 0, a minimal Tier 1, a minimal frame pipeline, entity ids, the reference harness, render keys and encode. It is thin in each subsystem and wide across all of them. A seam left out here would be invented separately by parallel children and collide at integration.
- **Acceptance:**
  - **G1 — Build and CI:** the C++ core, the Rust typesetting library and the Python packages build on macOS arm64 and Linux x86-64, in release and under address and undefined-behaviour sanitizers; CI builds and renders the supported list in `examples/`.
  - **G2 — IR and evaluation core:** schema with generated canonical hash; a round-trip test (Python → wire → C++ → `.pldn` → reload) that preserves every bit including `-0.0`, and a test that every field not marked non-semantic changes the hash. Binding-time validation including `RUNTIME_INPUT_IN_BAKED_SINK`, and one closed-package test in which a `RuntimeInput` slider moves an `ExprIR` curve. `ExprIR` value, derivative (within 1e-6 of finite differences) and interval evaluators. Timing solve fixtures: a conflicting cycle is named; a hard half-frame offset raises `GRID_INFEASIBLE`; the odd-sum case returns whole frames; two runs agree. Track fixtures: half-open boundaries, `from_current()`, `AMBIGUOUS_PREDECESSOR`, `PROPERTY_CONFLICT`. Frame rate is part of the package hash.
  - **G3 — RHI and backends:** the native-first RHI interface of `S3`'s follow-up, with hand-written Vulkan and Metal 4 backends and the Slang toolchain `S3` selected; synchronisation derived from the bind groups each pass declares when it begins, with no barrier call in the interface, and no pass issuing a full barrier; on Vulkan a layout change of an image is a full barrier on its queue (`K2.d`: sound by the letter of the specification, where a narrower rule rested on a non-normative note and three review rounds each found a hole in it), counted separately so its cost stays visible, and it stands while `K6`'s frame on the L4 shows no GPU time above the narrower rule's beyond the spread of repeated runs (criterion fixed before the measurement; ruling of this spec's writer on `C1`'s recommendation, 2026-12-07; was "never a full barrier per pass"); submission that never blocks, with completion and timestamps per serial, so frames stay in flight, and a copy queue where the device has one; a mechanism by which a pass has per-capability implementations, chosen per backend and fixed by the render preset, including a pass written against Metal 4 directly behind a narrow native seam (`S3`'s tile pass), which declares its resource uses when it begins like every other pass, so it runs under derived synchronisation and with frames in flight (`S3` left that form unbuilt). Every pipeline in this child runs on both, and their frames agree within a registered tolerance.
  - **G4 — One fixture through every seam, on both backends:** a 2D mathematics scene (equation, flex and grid layout, a plotted `ExprIR` function, a build-time-sampled function, narration cues, a baked spring) with one Tier-1 PBR object, an in-world text card, a display-referred screen label over a varying backdrop. It runs from plain `python3` through the daemon and its typesetting library to Tier 0, minimal Tier 1, a view transform and the overlay-over-scene composite; emits entity ids; passes basic lint; produces a contact sheet and a layout dump; and encodes to MP4 through the zero-copy hand-off from the final target to the hardware encoder on both platforms, with the readback path kept for software encoders, and a decode-and-compare check of the hand-off runs as a standing gate. It replays from its `.pldn` with no Python to bit-identical raw frames on the same host. Its speech cues come from a fixture of word timestamps, which moves to `C6`'s lockfile format when that lands. Expressions reach the GPU by the path `S5` selected. Edit-loop time is measured and reported.
  - **G5 — Reference harness:** the 2D coverage reference, the closed-form fixture runner, and comparison against OpenColorIO's CPU processor, so render children verify independently; the fixture's frames pass it.
  - **G6 — Render keys:** canonical `FrameSnapshot` hashing into frame keys and render keys; a frame cache addressed by render key; equal frame keys detect static intervals; a beat shifted by whole frames keeps its keys; cached and `--no-cache` renders are bit-identical.
  - **G7 — Look gate:** the owner reviews three short clips rendered from `examples/`.
  - If a spike reported a provisional verdict, `C1` repeats that measurement on the L4 before it closes.
  - **Sizing:** the plan runs three tracks in parallel (IR and evaluation; RHI and backends; daemon and typesetting), joined by `G4`. If the plan trips the split signals at dispatch, `C1` becomes a composite of those tracks with `G4`–`G7` as its recomposition.
- **Edges:** `blocked-by: S1, S2, S3, S5`; `blocks: C2, C3, C4, C5, C7, C8, C9, C10, C11`.
- **Contracts:** first implementation of what becomes `X1`, `X3`, `X4`, `X6`.
- **Design inheritance:** root `I1`–`I6`; `P1-D1`–`P1-D8`; the verdicts of `S1`, `S2`, `S3`, `S5`; `A3`, `A4`. From `S2` (advisory): the emitter carries a TeX spacing model and the bundled math font uses classic TeX script parameters, without which layout misses `A3`'s tolerance and Manim parity; provenance needs an offset map to the source, native emission for every construct that draws marks, and scripts re-attached to their atom; the in-daemon typesetter runs with a macro-expansion budget, a depth check and a large stack, with `A5`'s watchdog as the backstop. From `S5`: the render preset fixes which expression evaluator a render uses. From `S3` (advisory, findings F1–F5): its RHI header (`spikes/s3/rhi/rhi.h` on `spike/s3`) is the starting point, and its transparency passes and Apple tile pass are the first per-capability implementations; the tile path restates the 3D resolve and composite arithmetic in MSL and should share one Slang source; Slang needs a post-compile patch step for what it cannot express (post-depth coverage, `globallycoherent`, raster order groups); synchronisation validation does not see a missing cross-queue wait (`K2.e`'s mutant with no wait at all gives wrong bytes on 11 of 24 seeds on the L4 with validation silent), sees shader reads and writes through descriptors only with `syncval_shader_accesses_heuristic` on (off for every "clean under validation" result from `K2.a` to `K2.d` and in `K5`'s, `K6`'s and `K8`'s GPU jobs; `C1` ruled it on where the Vulkan instance is created, with a positive control in `rhi-battery` that a descriptor-access hazard reaches the callback), and Metal's debug layer checks no synchronisation, so multi-queue paths and Metal carry frame-identity tests, and the copy queue's synchronisation is to rest on `K2.d`'s checker and the comparison with oracle mode, accepted only after `K2.e`'s differential is re-run with that control; with that tracking on, the RHI's own jobs and `K8`'s are clean, and `K5`'s and `K6`'s report only accesses inside one pass that do not race, which those passes now name (`raceFreeBuffers`, `raceFreeTextures`; interface ledger, RHI row) so that every other report stays an error; no Phase 1 preset uses 8× multisampling (owner's ruling, 2026-12-07; only the NVIDIA machines have it); a storage-texture binding counts as a write in the derivation, and upload staging buffers are pooled (`S3` F9: one staging buffer per write erased the transparency gain under frames in flight); half precision, 64-bit atomics and asynchronous compute stay out until a pass shows a gain.
- **Required:** required for parent acceptance.
- **Status:** `in-flight` (dispatched 2026-12-07). Split at dispatch, as Sizing allows, into a composite of ten children `K0`–`K9` with `G1`–`G7` as its recomposition: `docs/doperpowers/plans/2026-12-05-p1-c1-foundation.md` (485c999). On trunk: `K0` (64fbfd9), `K4` whole (`K4.a` 0ce0b56 and 9d10600, `K4.b` 1f3e2c7), `K1.a` (05cdae9; schema read by this composite's session before merge), `K2.a` (27f3d4e), `K3.a` (5140084: public corpus 97.44% compile, no panic or hang; provenance byte-identical across processes), `K1.b` (ff596ae: the `ExprIR` operation table and loops, schema version 4), `K2.b` (d62b873), `K0`'s cache fix (8df691c: a from-scratch premerge of trunk on every host found nothing a stale build had hidden), `K5.a` (3974a20: curves, flattening within 0.05 px, the CPU strip builder and resolve mirror), `K3`'s font swap (c80cede: Latin Modern text, so no GPL font is linked into the engine), `K1.c` (ca14388: time, the timing solve, tracks and bakes), `K2.c` (703135a), `K8` (b0a701b), `K5.b` (71d4207), the build-tool fix and Metal autorelease pools (c8a9db4), and `K3.b` with `K3.d`, `K7` and the gate's nice and quiet check (01897e4; `K7` complete), and `K1.d` with `K6.a` (3926079: evaluation and keys at schema version 5, so `K1` is complete and `C3` may dispatch; Tier 1's shared path and the frame entry point). On trunk since: `K3.e` with the gate's tooling follow-up and the display-referred rule (7339aee; `K1` complete), and `K2.d` with `K1`'s `Node.tween` rename (b339e6f, pull requests #33 and #32: the derivation rebuilt on explicit obligations, a checker written from the specifications and a generated differential test on the GPUs; the copy queue stays off by default). On trunk since: `K3.c` with `K5`'s Tier-0 resolve fix and `C3`'s fixture vocabulary (daca0e5, pull requests #38, #34 and #36: `palladiond`, its framed protocol, job registry, `measure` job and `palladion.client`, the daemon contract `Y8` whose text as landed is in the `K3` report; the resolve split so an entry point declares only the groups it binds). On trunk since: the typesetting interface's version 5 with the client's `stop()` fix and `C3`'s narration compile (829452e, pull requests #41, #44 and #45). In flight: `K2.e` (a mutant differential, then the copy queue's default); `K6.b`; `K9`, dispatched at 666f3a6, whose narration clip is on trunk 3847863 (pull request #37, schema version 6), carrying `C6`'s project file (#35) and `C3`'s `V2` curve half (#39). `K1.e`, the evaluator's static path (a constant evaluation step is computed once, and a node whose own inputs are constant runs only inheritance; the same bytes as without it, measured on the L4), is `C1`'s design carried by `C3`'s `V1` after its reads milestone; `K1.f`, the frame key's encoder and snapshot validation from `V1`'s profile, is in flight in `C1`'s lane. Synchronisation holes found in review are listed in the interface ledger's RHI row. Code landings across Phase 1 children follow one order that `C1` keeps (interface ledger, Rules). `K3.b`'s registered holdout scored 178 of 200 (89.0%) against the 90% layout bar, with 11 of its 22 failures too short in height, seven of those in one group 5.5–5.6% short: the bar stays (ruling of this spec's writer on `C1`'s recommendation), and a follow-up gate in `K3`, after `K3.c` so `K9` is not held, diagnoses the height class on `S2`'s registered sample, builds that fix and the exact cmr10 kerns, and scores a fresh holdout (seed 20261210, registered before the run, excluding both earlier draws). That holdout, `K3.d`'s, scored 179 of 200 (89.5%): the height class fell from 11 failures to 2 and the registered sample rose to 187 of 200, and the limit is now term positions. `K3.e` follows, justified by named differences from TeX's rules, each shown first on the registered sample to explain its position failures (all 13 are horizontal) and built only as TeX or LaTeX builds it: the italic correction pulling a subscript left (`W_1`, Appendix G rules 17–18; 4 strings); `\text{}` contents set as math instead of one Ord box in text mode (3); `\dots` and `\cdots` as one glyph instead of LaTeX's Inner atom of three dots (2); long arrows as one glyph instead of pieces joined by `\joinrel` (2), composed with LaTeX's glyphs so glyph counts match Manim's submobjects; and `\nulldelimiterspace` and a missing Op–Inner thin space; script sizes from the 7 pt and 5 pt designs only if a table of advances read from their TFM files suffices. Display `\binom`'s size and script clearances from boxes are real differences from TeX that explain none of the failures, and are residue (`sup2` in text style was built in `K3.d`'s review round); then a third holdout of 1,000 (seed 20261211, excluding the 600 already drawn, registered in `FD15` before any run). It scored 969 of 1,000 (96.9%) at #30's head c70a8d9, run once with the scorer as committed: one reference that Manim renders with no ink counts as a failure (ruled before any row was scored), and of the other 30 failures 13 are position only and 11 involve set text. The scorer's rule for a reference with no ink (it passes exactly when ours has none) is built before the next holdout draw. The mini stays logged in at its console (owner's ruling, 2026-12-07), the state in which Metal over ssh is proven.

---

### Wave 2 — Parallel Breadth

#### C2: 2D Illustration — Content Kernel, Compositor, SVG, Image Layers, Rigs — `plan`

- **Purpose:** Kurzgesagt-class programmatic 2D over the Tier-0 path.
- **Acceptance:**
  - **Curves:** offsetting, booleans (union, subtract, intersect, exclusive-or) and fillets match analytic fixtures; rendered flattening error stays within 0.1 px. Arc-length trim, dashing and morphs between shapes of different topology are `C3`'s, and `C2` builds on them (moved at `C3`'s dispatch, 2026-12-07: Manim's `Create`, `DashedLine` and `Transform` need them first).
  - **SVG:** the illustration set imports with ids, groups, gradients, clips and masks intact and animatable; unsupported features produce diagnostics; at least 95% of the resvg tests in the categories the plan declares in scope pass at the registered tolerance.
  - **Compositor:** multi-stop gradients, clipped shading and rim bands, grain and halftone, blend modes, alpha and luma mattes, blur, glow, drop and inner shadow, displacement. Abutting edges meet the `A3` conflation bar. Unchanged layers are reused bit-identically.
  - **Image layers:** raster images place, transform, mask and mesh-warp, colour-managed from their tags, and are read from the blob store by hash.
  - **Themes:** design tokens and tactile styles restyle a scene without touching its structure.
  - **Rigs:** bones, analytic two-bone IK, baked iterative IK and follow-through springs, bendy limb strokes, cage warp on vectors and images; a moving rig passes same-host shard parity.
  - **Manim CE entries:** the entries `C3`'s coverage table routes here (text, SVG and image mobjects among them) are built to their classification.
  - Illustrated scenes join `examples/`; throughput on `W-illus` is reported at each milestone. Once layers and filters land, `S1`'s provisional 4K `W-illus` margins are repeated on production Tier 0, on the Macs at low load and on the L4 (`C1`'s `K5` reruns only `S1`'s own binaries, since `W-illus` needs this child's layers and filters).
- **Edges:** `blocked-by: C1`; `blocks: C10`.
- **Contracts:** root `I2`, `I3`, `I4`, `I6`.
- **Design inheritance:** root `I4` Tier 0 and content-kernel mechanisms; `S1`, `S2` verdicts; `A3`. From `S1` (advisory): the hybrid-64 rasterizer and its published resolve; wide-tile width is a per-backend tuning value (8 px on Apple, 64 px on the L4); Tier 0 shaders pack halves with integer operations where a target lacks native `f16`; the 2D sample patterns are regenerated from the 3D sample positions (`tools/gen_samples.py`). From `S2` (advisory): the SVG importer keeps the source XML beside `usvg`'s tree so `tspan` ids, ids inside `symbol`s and class names survive, and external images go through the blob store, not `usvg`'s file loader. From `C3`'s `V2` (advisory, measured on the L4): Tier 0's strip format indexes paints with 16 bits, so a frame holds at most 65,536 visible draws and refuses more (`W-illus`'s 10⁴ paths fit; a 2D scene of 10⁵ visible marks does not render). Whether the format widens is `C2`'s with `C11`, weighed against the bytes a strip record costs.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C3: Authoring Surface, Mathematics and Charts — `plan`

- **Purpose:** The complete agent-facing API for mathematics, layout and charts.
- **Acceptance:**
  - **Surface:** the API of root `I1`; a diagnostic naming the fix for accidental Manim CE idioms and for each misuse the guards below catch.
  - **Manim CE coverage** (root `I1`, owner's ruling 2026-12-07): a coverage table generated from the pinned Manim CE 0.20.1 source lists every public `Mobject` and `Animation` subclass, rate function and camera capability that changes what is on screen (the public corpus uses 142 mobject classes, 66 animation classes and 46 rate functions; the owner's videos 80, 42 and 20). Each entry is classified as the same result, deliberately better (the difference named), expressed through a general Palladion mechanism (named), or excluded with a reason; no entry is unclassified, and translating the scenes of the owner's 337 videos meets no missing construct. Entries owned by other children are classified here and built there (text, SVG and image mobjects in `C2`; 3D mobjects and the 3D camera in `C5`). `S2`'s usage ranking orders the work and the parity scenes, not the extent.
  - **Manim CE parity:** the default theme and every animation the coverage table builds to the same result; parity scenes are drawn first from the owner's own Manim CE videos (scripts, renders, version and settings, kept outside the repository in `~/.local/share/palladion-manim-ref/`), which `S2`'s harvest also includes; the parity scenes and their frames are registered in this child's plan before the first comparison, and pass `A3`'s parity bullet.
  - **Authoring guards:** the five-case `float()`/`bool()` matrix of `A5` passes in the production SDK, with the permitted `Constant` and static-geometry reads as controls.
  - **Path sources** (moved from `C2` at dispatch, 2026-12-07): arc-length trim, dashing and morphs between shapes of different topology match analytic fixtures, and morphs run without self-intersection pops on the fixture set.
  - **Mathematics:** `MathTex` with structural morphing (repeated terms, reordering, many-to-one and one-to-many), term highlight, braces, and the `engine="tex"` opt-in, whose cold-cache width read raises `UNMATERIALIZED_EXTERNAL_TEX` and whose measured width feeds layout; `Axes`; `NumberPlane` stable at 1,000× zoom; `ParametricCurve` with traced and build-time-sampled functions, and plots that break at discontinuities; `ParametricSurface` with derivative normals; `RiemannRectangles`, `VectorField`, `MatrixTransform`, `Graph`.
  - **Layout:** flex and grid containers; key-pose avoidance valid over the swept interval; continuous anchoring; layered flowchart and graph layout with routed edges.
  - **Charts:** animated bar, line, scatter and pie charts, flowcharts and node graphs with automatic ticks and collision-free labels.
  - Mathematics scenes join `examples/` as trunk becomes able to render them.
- **Edges:** `blocked-by: C1` (may dispatch when `G2` is on trunk); `blocks: C10`. Its coverage acceptance closes when the entries it routes to `C2`, `C4` and `C5` have landed there. Routing settled at dispatch (2026-12-07): point clouds to `C2` (in a 3D scene, `C5`); an inset of 2D content is an instance of the same draws transformed and clipped to the inset (`C2`'s clips; vectors stay sharp at any zoom, deliberately better than Manim's pixel copy); an inset through a second 3D camera is a second view rendered into a layer, `C4`'s with `C5`'s renderer; `ManimBanner` is expressed through general shapes and text, since Palladion ships no other product's mark as a built-in.
- **Contracts:** root `I1`, `I2`, `I3`, `I5`.
- **Design inheritance:** root `I1`; `S2` verdict; `A1`, `A5`. From `C1`'s `K1.c` (advisory, 2026-12-07): every bound in the IR is hard and rounds inward on the grid, and softness is stated in the IR: the SDK's `beat(duration)` emits a window whose preferred length is the exact duration and whose minimum and maximum are the whole frames either side of it. A beat's length in frames therefore depends only on the beat and its constraints, so an upstream edit moves later beats by whole frames and they keep their frame keys, and an unanchored chain of beats of fractional frame length drifts by up to half a frame per beat (five `beat(0.1)` at 24 fps take 10 frames). A timing idiom that must reach a nominal end pins it with a cue or a pinned total; hard offsets from a sequence's start round inward and can be infeasible. When a group ends before a pinned successor (the next narration cue), elastic content stretches within its bounds before the group holds, and fixed content plays at its own speed and holds, as `self.wait()` does in Manim (a hold is costed above any child's deviation; ruling of this spec's writer on `C1`'s recommendation): whether an animation fills the time to a cue is the author's choice of a window or a fixed length. As built (`K1.c`, ca14388): the solve is lexicographic in exact integers, total hold first, and the section "Timing: stated behaviour for consumers" of pull request #18 is the statement written for `C3`. Manim CE runs each `play` for `ceil(run_time · fps)` frames (`np.arange(0, run_time, 1/fps)` in 0.20.1), so Manim drifts upward on fractional run times too, and frame-index parity with Manim holds only where run times are whole frames: parity scenes register their frames there.
- **Required:** required for parent acceptance.
- **Status:** `in-flight` (dispatched 2026-12-07, when `K1` was complete on trunk at 3926079; `parent-pin: bf6a92ff22769076a5c2358c0e332e0dcc0ecef1`). The coverage table (0bcd121) tripped the split signals, so `C3` is a composite of eleven children `V0`–`V10`: `docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md`, at aef68c5 after three review rounds. In flight: `V1` and `V2`, the engine's values and paths (execution files 966033d), and `V3`, the SDK kernel, whose first pull request, the fixture vocabulary of `AD12`, is on trunk daca0e5 (#36), and its narration compile on 829452e (#45); `V4`, geometry, and `V8`, layout, are dispatched on `V3`'s contract. `V1` also carries `K1.e`, `C1`'s evaluator static path, after its reads milestone. `C3` designs the whole authoring surface, so `K9.b` builds the fixture's SDK vocabulary in `C3`'s shapes where `C3` has published them and hands those modules to `C3` when it lands; until then `C3`'s code goes only in subpackages of `python/palladion/` that `K9` does not touch (interface ledger, shared files). Parity comparisons follow `K9`, which first renders a scene end to end.

#### C4: Frame Pipeline — Colour, Shutter Resolve, Overlay Composite, Output Transforms — `plan`

- **Purpose:** Everything between rendered layers and an output frame. Every video depends on it, including those with no 3D.
- **Acceptance:**
  - **Colour:** view transforms (AgX, ACES 2.1); overlays composited among themselves and over the scene in sRGB-encoded values, decoded to display-linear before a pixel's samples and shutter steps are averaged, with backdrop radiance tone-mapped once per class of steps sharing an overlay state (root `I4`); GPU results match OpenColorIO's CPU processor per `A3`.
  - **Authored colour:** the byte-identity and ΔE2000 bullets of `A3` on sRGB-encoded output, Rec.709 video, Display P3 and PQ HDR10 at 203-nit graphics white.
  - **Video output convention:** a test of tagged patterns in the players the videos are watched in (at least a browser on YouTube-style playback, QuickTime and VLC) fixes the default video transform and tags; the owner sees the comparison.
  - **Resolve:** shutter-step accumulation with the correlated formula of root `I4`; an interface through which a 3D pass supplies its resolved buffers and the unresolved samples of pixels whose samples differ; the per-sample `Screen` composite of root `I4`; the fixtures `TM(mean L)` and the swapped-backdrop pair (in both readings) pass against a synthetic scene-referred backdrop. 2D motion blur costs in proportion to screen velocity.
  - **Manim CE entries:** the camera entries `C3`'s coverage table routes here with `C2` (a scene seen through a second camera and shown in a layer: `MultiCamera`, `ImageMobjectFromCamera`, `SplitScreenCamera`) are built to their classification.
  - Throughput on `W-math`, with and without motion blur, is reported at each milestone.
- **Edges:** `blocked-by: C1`; `blocks: C10`.
- **Contracts:** root `I3`, `I4`, `I6`.
- **Design inheritance:** root `I4` colour and resolve; `A3`. From `C1`'s `K6.b` (advisory; `[parent-impact]` accepted 2026-12-07 as evidence replacing `C1` `FD10`'s table baked at daemon start): view transforms are OpenColorIO's generated GPU shader code, compiled in at build time, within 1 code of OpenColorIO's CPU processor on all 1,472 patches for AgX and ACES 2.1 on both backends, where a 65³ table with a shaper missed by up to 39 codes on negative-component patches and by 2 to 12 on saturated ramps. OpenColorIO links only into a build tool, never into anything that renders; the configuration hash still enters the render epoch; a new view or config is a rebuild, not a daemon restart; the generated code is BSD-3-Clause and joins the shipped-binary notices. `K6` reports each view's per-frame cost at 1080p and 4K before `C4` builds on it.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C5: Tier-1 3D and 2D-in-3D — `plan`

- **Purpose:** Production Tier-1 rendering with exact 2D-in-3D integration, aligned with Tier 2 in materials and units.
- **Acceptance:**
  - **Shading:** forward OpenPBR with physical lights, image-based lighting and a physical camera; the analytic 3D fixtures of `A3` pass.
  - **Transparency:** the guarantee of root `I4` holds on its fixtures: twelve layers, coplanar layers from distinct draws, preview overflow reported, master completes or errors.
  - **2D-in-3D:** every embedding in both radiometric domains, including a `SceneReferred` `Screen` plate drawn inside the 3D pass (a translucent HDR plate fixture distinguishes it from an overlay composited after tone mapping); `DISPLAY_BEHIND_TRANSMISSIVE` raised where specified.
  - **Resolve:** the 3D pass supplies its resolved buffers and the unresolved samples of pixels whose samples differ through `C4`'s interface; once `C4`'s resolve is on trunk, the emissive-trail, in-world-card and outline-fringe fixtures of `A3` pass; static-view reuse is bit-identical to `--no-cache`.
  - **Depth of field:** small circles of confusion by lens jitter and large ones by the scene-referred gather pass; the large-bokeh fixture of `A3` passes.
  - **Assets:** glTF import with axis conversion, its files read from the blob store by hash; the Khronos sample subset within the registered tolerance; the importer fuzzed.
  - **Diagnostics:** an entity-id buffer on every Tier-1 pipeline.
  - **Manim CE entries:** the entries `C3`'s coverage table routes here (3D mobjects and the 3D camera among them) are built to their classification, rendered through Tier 1.
  - Throughput on `W-3d` is reported at each milestone, per transparency implementation where a backend has more than one.
- **Edges:** `blocked-by: C1`; closes after `C4`'s resolve milestone; `blocks: C10`.
- **Contracts:** root `I3`, `I4`, `I6`.
- **Design inheritance:** root `I4`, `I6`; `S3` verdict (findings F3, F4: the Vulkan and Metal transparency passes and the Apple resolve and composite in tile memory; not yet built there: `S1`'s overlay inside the tile pass, automatic choice of the list capacity, a chunked stripe allocator); `A3`. From `C1`'s `K2` (advisory): KosmicKrisp runs a fragment shader per sample after a device atomic under multisampling, so a pass with atomics under multisampling does not match the L4 there, and KosmicKrisp cannot stand in for the L4 on the transparency pass. Root `I4`'s Background bullet (30ba356): translucent 3D content over the bare display-referred background is tone-mapped on its own coverage, and an effect that spreads light beyond 3D coverage (bloom, glow halos) carries coverage with the light it spreads; how `C5`'s effects do that is settled at its dispatch. From `C1`'s `K1.c` and `K8` (advisory, 2026-12-07): a `KernelGeometry` is always a surface, and a GPU-evaluated 3D curve has no snapshot form; `K8`'s pre-pass already evaluates curves (a grid of one row, tangent in place of normal), so the child that draws 3D curves (a tube or a line, as a 3D parametric curve from Manim's vocabulary needs) appends the snapshot form through the schema owner. From `C1`'s `K1` (advisory, 7339aee): display-referred Tier-1 draws render unlit, so the validator holds their emission, metalness and roughness at zero; that is a convention of the thin shading, and `C5` lifts it by a validator change if it lights them.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C6: Materializer — Spend, Blob Store, Provider Adapters, Speech — `plan`

- **Purpose:** Everything between a declared generation or speech request and a durable, locked asset.
- **Acceptance:**
  - **Formats first:** the request manifest and the lockfile format are published in the interface ledger as its first milestone, and `C1`'s speech fixture is converted to the lockfile format.
  - **Spend:** the spend and fresh-clone tests of `A5` pass against a deterministic mock provider in CI; the ledger lives outside the repository, keyed by provider account and budget period, so parallel worktrees share it.
  - **Blob store:** put, get, verify, push to and hydrate from the remote, for materialized media and for imported assets; a paid completion is acknowledged only after local and remote durability; the blob-closure half of `A4`'s second-machine check.
  - **Adapters:** video, image and speech adapters to the contract `S4` set, with draft and final tiers (resolution tiers on Wan 3.0), a per-asset attempt cap, go-ahead records and approval records bound to asset hashes; recovery by client identifier where the provider supports it, including through a durable, internet-reachable webhook relay keyed by the client identifier, which is the only recovery path OpenRouter video offers (`S4`), and which itself fetches each finished result into R2, so recovery does not end when OpenRouter stops serving the result (owner's ruling, 2026-12-07); a lost speech reply is recovered through the provider's speech history with its alignment (measured in M3); a provider with no recovery path (OpenRouter images) leaves a lost reply in `UNKNOWN_PENDING_RECONCILE` for a person; placeholder plates before anything is materialized; speech audio and its word timestamps locked together as one asset, since re-synthesis with the same seed does not repeat timing (`S4`); forced alignment as a fallback for word timestamps, trusted for cue timing only with a pronunciation lexicon for spoken letter names (`S4`: without one they land about 180 ms late). Measured in M3 against the bar `C6-D11` registered before any run (within 100 ms: 85% of `S4`'s 28 letter-name words and 90% of its 125-word sample), no fallback reaches it: MMS_FA with the letter-name lexicon scored 82.1% and 92.0%, ElevenLabs' forced-alignment endpoint 42.9% and 88.0%. So forced-alignment timings lock as `trust: caption`, and cue timing in Phase 1 rests on `eleven_multilingual_v2`'s own timestamps; a lost speech reply is recovered through the provider's speech history with its alignment. `eleven_v3`, or audio without usable provider timing, gives captions but no cues. The bar stays where it was registered; a larger hand-labelled letter-name set is how it is revisited.
  - **Conditioning:** the conditioning modes `S4` found available; the staleness cases of `A5`, including accept-and-repin.
  - **Orchestration:** once `C1` is on trunk, the eight-step materialization order of root `I2` runs for a scene, including `SPEECH_REQUEST_DRIFT`.
- **Edges:** `blocked-by: S4` (runs beside `C1`; its orchestration milestone lands after `C1`); `blocks: C10`.
- **Contracts:** root `I2`, `I5`.
- **Design inheritance:** root `I5`; `S4` verdicts; `A4`, `A5`.
- **Required:** required for parent acceptance.
- **Status:** `in-flight` (dispatched 2026-12-07 beside `C1`). M1, formats, on trunk at a3d3378 (241 tests, no provider calls); M2, blob remotes, spend ledger, records, conditioning, plates and closure against the mock, on trunk at 7b2c57d (363 tests, no provider calls; presign and a fresh-clone restore proved against R2). M3, the relay, real adapters and real spend, on trunk at cafca57 through pull request #16 (436 tests in the no-network suite; speech, image draft and final, and a video draft locked from real calls; lost video and speech replies recovered with one charge each; $0.50 on OpenRouter and 370 ElevenLabs credits). M4, orchestration and the end-to-end run, waits for `C1`'s `K9.b` (the build writing `requests.json`, the narrated fixture) and `K9.c` (keys, frame, encode).

#### C7: Media and Assembly — Conform, Encode, Chunks, Narration Mux — `plan`

- **Purpose:** From rendered frames and locked media to a finished master.
- **Acceptance:**
  - **Media in:** locked clips and stills decode into the frame pipeline, colour-managed from their tags; conform policies for cadence, colour match and transition absorb duration and cadence residuals. Cadence: frame doubling (nearest) by default for provider-rate 30 fps clips into a 60 fps master; learned interpolation (RIFE) as a per-clip opt-in; no blending (owner's ruling after `S4`'s samples). A clip conditioned on both first and last frames whose slot is not a whole number of seconds is retimed whole by the interpolator rather than trimmed, since trimming drops its pinned last frame (`S4`).
  - **Encode:** hardware and software encoders, the hardware ones fed by `C1`'s zero-copy hand-off and reached through `libavcodec`'s hardware-frame path only where it keeps that hand-off and its ordering (root `I5`, Media; `S3` did not test it), with the decode-and-compare check of the hand-off as a standing gate; closed-GOP chunks bounded at beat boundaries and keyed by the render keys of their frames and the encode preset, reused wherever their key sequence reappears and concatenated by stream copy with rebased timestamps; the bounded lossless frame cache of root `I3`; the chunk bullet of `A4`.
  - **Assembly:** final assembly with no Python concatenates the chunks, runs the narration mux once, and writes captions; the incremental-render property of `A2`; the assembly half of `A4`'s second-machine check.
  - **Workers:** stateless `--frame-range` workers; the shard-parity bullet of `A4`.
  - Encode and end-to-end throughput are reported at each milestone.
- **Edges:** `blocked-by: C1, S4`; `blocks: C10`.
- **Contracts:** root `I3`, `I5`.
- **Design inheritance:** root `I3` render-key caching, `I5` media mechanisms; `S4` verdicts; `S3` findings F5 (zero-copy encode on both platforms; NVENC with concurrent sessions across engines; Vulkan Video works on the L4 but is slower, and its AV1 stream was wrong on the RTX PRO 6000); `P1-D8`; `A2`, `A4`. From `C1`'s `K7` (advisory, 01897e4; `FrameSink` in the interface ledger): the hardware path hands frames to the encoder with no CPU readback on the M1 Max, the mini and the L4, at 984 fps at 1080p and 481 fps at 4K on the L4 (822 and 363 end to end); it writes 8-bit 4:2:0 HEVC Main with no reordering, so B-frames, real timestamps, a full-chroma lossless master and final colour tags are `C7`'s. On the mini the hardware encoder holds 4K at about 55 fps whichever path feeds it, so 4K speed on Apple has to come from VideoToolbox's speed settings, not yet tried, rather than from the hand-off; zero-copy still costs 1.1 ms of CPU a frame against 9.4 ms through readback. The mini's rows were taken at load 16–21 and are provisional until they are retaken at `C1`'s recomposition.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1, S4)`.

#### C8: Lint, Diagnostics Consumers and Review Artifacts — `plan`

- **Purpose:** The agent's self-correction loop: findings an agent can act on, and artifacts that show layout and motion without a human watching.
- **Acceptance:**
  - **CPU layer:** swept-interval collisions aware of semantic roles and relations, safe frames per aspect, legibility, reading time, boundary pops, elements provably never visible (outside the swept frame, zero opacity, or never on the timeline; occlusion by other content is left to the agent's eyes), timing slack and infeasibility, and the diagnostic codes of the root spec, each with entity id and `file:line`.
  - **No rendered lint layer** (owner's ruling, 2026-12-06): contrast, occlusion and flicker are judged by the agent from the artifacts below. A mechanical check is added later only for a defect class agents are observed to miss.
  - **Accuracy:** every defect in the seeded defect suite is caught; zero error-level findings on the clean scenes in `examples/`, including illustrated scenes with intentional decorative overlap.
  - **Artifacts:** contact sheet; per-timestamp layout dump (bounds, declared visibility, order, style) with a published schema; filmstrips or onion skins for a time range; a timeline table of clips against narration words.
  - **Loop:** edit-loop time on `examples/` is reported at each milestone.
- **Edges:** `blocked-by: C1`; `blocks: C10`.
- **Contracts:** root `I3`, `I4`, `I5`.
- **Design inheritance:** root `I5` lint and review mechanisms; `A1`, `A2`.
- **Required:** required for parent acceptance.
- **Status:** `not-dispatched (blocked-by C1)`.

#### C9: Reference Suite, Parity Gates and Hardening — `plan`

- **Purpose:** The evidence machinery for `A3`–`A5`, independent of the children it checks.
- **Acceptance:**
  - **Reference suite:** `C1`'s harness extended to all seven parts of root `I4`'s reference strategy, run in CI, accepting fixtures from the other children as they land. Tolerances for the external suites and for cross-backend agreement are registered in this child's plan before the first run.
  - **Cross-checks:** Vulkan against Metal 4 on every fixture; every pass implementation a render preset can select against the reference and against the pass's other implementations, within registered tolerances (implementations bit-identical on a machine today are held to identity there as a regression check, while the registered tolerance stays the contract, root `I6`); the shaders on a CPU Vulkan driver as an extra executor.
  - **Parity gates:** the same-host and across-host checks of `A4`.
  - **Hardening:** sanitizer builds; fuzz corpora for the third-party-format parsers and for IPC framing, FlatBuffers verification, `ExprIR` and `.pldn` loading; crash-only daemon restart with caches intact, including after a typesetting hang; the capability manifest check on the L4.
- **Edges:** `blocked-by: C1`; `blocks: C10`.
- **Contracts:** root `I3`, `I4`, `I5`, `I6`.
- **Design inheritance:** root `I4` reference strategy, `I5` hardening, `I6`; `A3`, `A4`, `A5`. From `C1` (advisory, 2026-12-07): every defect `K5`'s reviews found in Tier 0 had passed the fixtures and the CPU-mirror comparison, and `K2`'s synchronisation holes passed the hazard battery and validation, so `C9` builds property suites on generated input (geometry for Tier 0; recording sequences for the RHI, beside `K2.d`'s generator), judged against the exact-area reference and oracle mode rather than against stored images.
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
  - **Harness:** the pinned workloads in `perf/`, moved from Wave-0 display lists to real scenes of the same composition as the engine becomes able to render them; one command produces the performance record of `A2` on any reference machine, the speed-ceiling machine included.
  - **Tracking:** the workloads run on every merge; a slowdown beyond measurement noise is reported to the child whose merge caused it.
  - **Rounds:** profile, find what limits each workload, change it through the child that owns the code, measure again. The edit loop and the incremental rebuild are workloads like the others. If a profile shows frame transfer or encode staging limiting throughput, zero-copy encode is pulled into Phase 1.
  - **Convergence:** the rule of `A2`; the final record states what limits each workload on each machine, and the speedup over Manim CE.
- **Edges:** `blocked-by: C1`; closes after `C2`–`C9`; `blocks: —`.
- **Contracts:** root `I3`, `I4`, `I6`.
- **Design inheritance:** `A2`; `P1-D5`, `P1-D8`. From `S1`: `W-math` is a real Manim CE 0.20.1 scene from the owner's set, so the speedup baseline is that scene's Manim render time from its render logs; at 4K the hardware encoder bounds end-to-end throughput on every machine; the L4 is bound by CPU strip build and upload, both on the pipeline's main thread, the Macs by GPU layers and filters; GPU times are taken at a sustained clock (repeated submission) or from the GPU-bound pipelined rate, because the NVIDIA driver drops an idle GPU from 2040 to about 600 MHz while it waits on CPU work, which inflates sequential GPU times; CPU reference paths are checked for determinism across thread counts (an uninitialised accumulator in `S1`'s CPU resolve was clean at 10 threads and wrong at 28). From `C1`'s `K2`: KosmicKrisp's GPU timestamps do not bracket the work, so no timing is taken on it. From `C1`'s `K3` (residue): one unseen equation takes 0.58 ms on the L4 against `S2`'s 0.18 ms, which timed conversion and compilation only; compilation is 0.29 ms, and a single-request batch pays about 0.064 ms to clear the layout cache and 0.06 ms to hand off to the thread pool (outline extraction is under 0.004 ms). From `C1`'s `K8` (advisory, b0a701b; medians over `S5`'s 20 expressions per 2²⁰ samples, without and with the derivative stream): the tape interpreter costs 0.211 and 0.236 ms on the L4 and 1.196 and 1.217 ms on the mini, kernels 0.085 and 0.217 ms and 0.241 and 0.377 ms; a never-seen edit reaches its first dispatch in 1.63 ms by tape on the L4 and 0.22 ms on the mini, and 10.4 and 18.0 ms by kernel. Two candidates: the tape interpreter on the mini's M2 Pro is slower than `S5`'s prototype (1.2 ms against 0.74), and reusing a dropped surface's buffers would cut the tape's edit latency on the L4 to about 0.35 ms but needs an encoder identity from the RHI (the mini's figures were taken without the measurement lock and are retaken at `C1`'s recomposition). From `C1`'s `K5.b` (advisory, 71d4207; `W-math` through production Tier 0, hybrid-64, CPU strips then GPU resolve): 1080p 0.79 ms and 0.133 ms on the L4, 0.51 ms and 0.436 ms on the mini; 4K 1.16 ms and 0.541 ms on the L4, 1.29 ms and 1.747 ms on the mini (pipelined 1097, 742, 1753 and 545 fps). Candidates measured and not built: the Tier-0 output at 12 bytes a record (`b_i` as 8-bit values under an exact integer rule), about 25% off the resolve at 4K, which is bound by writing its output; not storing untouched tiles (at least 97.6% of `W-math`'s 4×4 tiles at 1080p, 98.2% at 4K); clipping curves to a guard band before flattening, since a curve crossing the frame from far away emits up to about 8,000 mostly off-screen segments (0.15 to 2 ms); flattening at 0.05 px costs 23 to 27% more segments than 0.1 px, at most about 0.1 ms a frame on `W-math`, to be measured again on curve-heavy illustration with `C2`. From `C1`'s `K2.d` (advisory, b339e6f; L4, validation off, GPU timestamps around each frame's main submission with `pld-frame-measure` in `cpp/rhi/tests/measure/`): one full barrier per layout change costs about 1.5–2.5 µs per layout barrier on light frames, beyond the run spread (+3 to +6 µs on `K6.a`'s small fixtures, +10 µs on the tone-mapping mean), and nothing measurable on the twelve-layer frame `f12` (+0.47%, inside the spread); the count grows with shutter steps (3 per step on `f12`, 2 on the two-step fixtures) and `layoutBarriers` reports it. The L4's driver exposes `VK_KHR_unified_image_layouts`, which keeps an image in one layout for nearly every use and would remove most of these barriers at no cost in soundness; a minimal transition rule proved by the checker is the other candidate. Metal's per-encoder consumer barriers look redundant on the M1 Max and M2 Pro (the SecondReader mutation showed in 0 of 1,000 runs); they are removed only after that mutation runs at scale on Apple GPUs. `f12`'s frame times fall into two modes, about 4.2 and 5.0 ms, under every barrier rule, unexplained. From `C3`'s `V2` (advisory; L4, release, measurement lock; an equation tiled to 10⁴ and 10⁵ glyph nodes): the evaluator costs about 2.4 µs per node per shutter step at 10⁴ nodes (25.6 ms a frame against 1.3 ms for the same equations as 716 whole nodes) and 3.4 µs at 10⁵, whether or not a node moves, so a static node costs what an animated one does; evaluating once the nodes whose inputs are all constant (root `I1`'s binding times make them known at build) would remove most of it, and the same cost falls on `W-illus`'s 10⁴ paths. `C3`'s `V1` builds that as `K1.e` (`C1`'s design, `C1` reading the diff) in a pull request of its own after its reads milestone, before recomposition though recomposition does not wait for it. `V1`'s profile at one shutter step (L4, 10⁴ static paths, 31.3 ms a frame) moved most of the cost elsewhere: the frame key 40% (canonical encoding by reflection, and BLAKE3), building the snapshot through the FlatBuffers object API 23%, evaluation 19%, snapshot validation 16% (run by the producer and again by the renderer, building field-path strings per draw). `C1` takes the key encoder and validation as `K1.f` (same canonical bytes, an encoder that follows the schema by construction, validation in full once where a snapshot enters the renderer); 8 steps cost 7.3 times one where evaluation alone would give about 2.3: at 8 steps the key's encoding is 45% and building the snapshot 28%, because the realizer builds and canonically encodes each shutter step's overlay to decide whether the steps collapse (`Realizer::overlay`), so `K1.e` realizes a static step's draw once and never re-encodes it for that test, and `K1.f` lands first with its encoder behind the same function. A candidate here, outside both gates because it changes how the frame key is composed: the producer writes canonical bytes and the key hashes the snapshot as built, removing most of the encoding and building cost together. What remains per frame comes here with the profile. On a `W-math`-sized scene (about 2,400 nodes) evaluation, snapshot and keys take about 3.1 ms a frame. The Python emitter's `to_wire` costs about 33 µs a node (240 ms at 10⁴ nodes, 3.35 s at 10⁵), the largest build-side cost and a direct cost to the edit loop. `C3` declares glyph nodes only where a part, selection or per-glyph animation uses them, so whole equations stay one node. From `C1`'s `K6.b` (advisory, in review): on `W-3d` rule B makes 6 layout barriers a shutter step, 5 of them avoidable, about 0.1 ms of a 34 ms frame; on the L4 after `K2.d`, `W-3d` at 8 shutter steps renders at 24.8 frames a second at 1080p and 7.0 at 4K against `S3`'s composed stack at 21.0 and 6.1, and three frames in flight add about 10%. Metal's tile-memory transparency is bit-identical to the A-buffer but not yet faster (16.3 against 14.7 ms at 1080p and one step on a loaded M1 Max), because translucent shading runs per sample where `S3` hoisted it to pixel rate; `K6` restructures it as its own milestone straight after `K6.b`, measured against `S3`'s ratio, and until then Metal renders lack the speed `S3` showed from tile memory.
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

- **This composite:** self-review; a design critique and two technical reviews of an earlier revision, of which the owner accepted or set aside each part (Decision Record); a final independent review of the result before the gate.
- **Spikes:** committed findings against what each section registers; no merge into production paths.
- **Plans (`C1`–`C11`):** standalone execution documents under `docs/doperpowers/plans/`, each with an independent buildability review.
- **Branches:** whole-branch `doperpowers:review-code` at `high` for `C1`, `C3`, `C4`, `C5`, `C6` and `medium` for `C2`, `C7`, `C8`, `C9`, `C11`. `C1`, a composite whose children land by milestones from separate branches, meets this child by child (each branch over the paths it owns, `K0` at `medium`) and with an integration review at `high` over its cross-child contracts at recomposition. `C10` is verified by the owner's reviews and its records.
- **Recomposition:** Scale Review, `A1`–`A5` on both reference machines, lineage check of every child's parent pin, then the freeze.

## Risks & Mitigations

| Risk | Mitigation |
|---|---|
| The two hand-written backends diverge | `S3` fixes the RHI interface against both first; `C1` runs every pipeline on both; `C9` compares them on every fixture. |
| Metal 4 is poorly known to the building agents | `S3`'s Metal 4 harness and interface notes are inherited by `C1`; builders work from Apple's documentation, not from memory. |
| Per-sample 2D or exact transparency is slow | `S1` and `S3` compare mechanisms and take the fastest correct one; `C11` keeps pushing. |
| Per-capability pass implementations drift apart | `C9` compares every selectable implementation against the reference and against each other on every fixture; the render preset fixes the choice, so same-host bit identity is unaffected. |
| Typst covers too little LaTeX, or hangs on real input | `S2` measures on 2,000 real equations, sizes the fallback, and records every hang or crash. |
| Providers differ from their documentation | `S4` makes real calls; adapters are written to its findings. |
| Shared schema drifts across parallel children | Trunk merges, one schema owner (`P1-D4`). |
| Integration defects surface only at the end | `C1` proves every seam; `C10` keeps a full-length video on trunk from mid-Wave 2. |
| Nothing forces speed without a bar | `C11` owns it, with per-merge tracking and a convergence rule (`P1-D8`). |
| The rented L4 is not there when a measurement is due | The Vulkan backend runs on the Mac through KosmicKrisp between sessions, except for passes with atomics under multisampling and for timings, which KosmicKrisp does not reproduce (`C1` `K2`); verdicts stay provisional until the L4 confirms them. |

## Deferred / Out of Scope

**Deferred to later phases or the backlog:**
- Everything the root spec assigns to `P2`–`P5`.
- The ray-query spike, which runs at `P2` dispatch.
- A video as a program of independently built sections (root, Deferred).
- IR-diff live reload.

**Out of scope for Phase 1:**
- The root spec's standing exclusions, including sandboxing of agent Python and a rendered lint layer.
- Per-shard audio muxing and audio mixing beyond the single narration mux at assembly.
- A CPU reference implementation of Tier-1 shading.

## Tracking Map

> **Approved Phase-1 cut baseline commit:** `d1d58f6` (approved by the owner on 2026-12-06: "병합하고 스파이크를 시작하자").

| Child | Grain | Artifact | Status | Closing Evidence |
|---|---|---|---|---|
| `S1` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s1-findings.md` | `done` | findings `5197ba0` on `spike/s1` (publication for `S3` at `3c10a8f`); parent impact applied to root `I4`, `A3`, `C2`, `C11` |
| `S2` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s2-findings.md` | `done` | findings `c709ff2` on `spike/s2` (corpus counts and usage rankings under `spikes/s2/` there); parent impact folded into `C1`, `C2` |
| `S3` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s3-findings.md` | `done` | follow-up `516e22b` on `spike/s3` (RHI header `spikes/s3/rhi/rhi.h` there; F9 is the composed stack on the L4); first round `6a5c4a1`; parent impact applied to root `I4`, `I5`, `I6` and `C1`, `C5`, `C7`, `C9` |
| `S4` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s4-findings.md` | `done` | findings `b7bbecf` on `spike/s4`; parent impact applied to root `I5`, `A1`, `A5`, `C6` |
| `S5` | `spike` | `docs/doperpowers/ledgers/2026-12-05-p1-s5-findings.md` | `done` | findings `e7e6721` on `spike/s5`; tolerance registered in `1334d5a` before any run; no parent impact |
| `C1` | `composite` (`K0`–`K9`) | `docs/doperpowers/plans/2026-12-05-p1-c1-foundation.md` | `in-flight` (complete: `K0`, `K1`, `K4`, `K5`, `K7`, `K8`; on trunk in part: `K2` to `K2.d`, `K3` to `K3.e` with `K3.c` and the typesetting version 5, `K6.a`; in flight: `K1.f`, `K2.e`, `K6.b`, `K9` (its narration clip on trunk 3847863)) | dispatched 2026-12-07; composite document 485c999; trunk at 829452e |
| `C2` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c2-2d-illustration.md` | `not-dispatched (blocked-by C1)` | — |
| `C3` | `composite` | `docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md` (its own composite) | `in-flight` (dispatched 2026-12-07; coverage table on trunk 0bcd121, `docs/doperpowers/ledgers/2026-12-05-p1-c3-coverage.md`; composite aef68c5; `V1`, `V2`, `V3`, `V4`, `V8` in flight; `V3`'s first pull request on trunk daca0e5, its narration compile 829452e) | — |
| `C4` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c4-frame-pipeline.md` | `not-dispatched (blocked-by C1)` | — |
| `C5` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c5-tier1-3d.md` | `not-dispatched (blocked-by C1)` | — |
| `C6` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c6-materializer.md` | `in-flight` (M1 on trunk a3d3378, M2 7b2c57d) | dispatched 2026-12-07 |
| `C7` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c7-media-assembly.md` | `not-dispatched (blocked-by C1, S4)` | — |
| `C8` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c8-lint-review.md` | `not-dispatched (blocked-by C1)` | — |
| `C9` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c9-reference-hardening.md` | `not-dispatched (blocked-by C1)` | — |
| `C10` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c10-integration-videos.md` | `not-dispatched (blocked-by C1)` | — |
| `C11` | `plan` | `docs/doperpowers/plans/2026-12-05-p1-c11-performance.md` | `not-dispatched (blocked-by C1)` | — |

## Outcomes & Retrospective

Pending — written when Phase 1 closes after Scale Review, Parent-Level Acceptance `A1`–`A5` verification, and formal freeze of `X1`–`X6`.
