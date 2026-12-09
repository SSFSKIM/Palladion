# C1.K2 — GPU Substrate: execution (2026-12-05)

> **Cites:** `docs/doperpowers/plans/2026-12-05-p1-c1-foundation.md`, child `K2`. That section, and `FD7`, `FD8`, `FD12` and `FD15` there, are the design and the acceptance; this file is their execution and is kept current by `K2`'s executor. The composite has one writer, the `C1` design session: the interface header is read by five other children, so a change to its binding rules, or a capability that would touch existing passes, goes there before it lands.

## Purpose

When `K2` is on trunk, a pass written once against `cpp/rhi/` runs on the hand-written Vulkan and Metal 4 backends with frames in flight and no synchronisation call of its own, a pass may have a Metal-native variant chosen by the render preset, and a hardware encoder can be handed the final target. `K5`–`K9` write every pass of `C1` against it, and `C2`, `C4`, `C5`, `C7` and `C11` after them.

## Progress

- [x] (2026-12-07) M1 — interface, shader toolchain, both backends on the conformance battery (gate `K2.a`). Reviewed clean at 720b3a6 (two fix rounds). Battery zero backend errors on the L4, the mini (Metal and KosmicKrisp) and the M1 Max (Metal and KosmicKrisp); `rhi-xbackend` within 1 code. Shipped with: a resource use that differs by target inside one group is checked per group, not per binding (`rhi.h` states the rule); the Metal feedback timeout path has no test.
- [x] (2026-12-07) M2 — derived synchronisation, non-blocking submission, frames in flight, copy queue (gate `K2.b`). Reviewed clean at 05796ed (two fix rounds). Hazard battery identical to oracle mode on five devices; zero full barriers; 1, 2 and 3 frames in flight identical; the dropped cross-queue wait on the L4 gives 6 of 6 frames wrong and is caught. Oracle mode is `SyncMode::Oracle`: test-only, and its `submit` waits (one frame in flight, as `FD7` defines it); the default mode never blocks. A `Queue::Copy` encoder copies colour textures to 4-byte-aligned offsets only, on every backend; Metal has no copy queue and runs it on its main queue.
- [x] (2026-12-07) M3 — variants and preset resolution, native seam, hand-off primitives, further resource kinds (gate `K2.c`); whole-branch review at `high`. Task review clean at f40f862; the whole-branch review at `high` then ran six rounds. It found and fixed three Metal holes in the synchronisation derivation, reproduced on the GPU, plus Vulkan chaining under the specification and a completion-retirement hole. Two copy-queue holes stay known, as disabled tests for `K2.d`, with the copy queue off by default until then. Clean at 011ff46. The Metal pipeline-cache reload case runs under a scoped `FD2` exception that the `C1` design session approved.
- [x] (2026-12-07) M4 — the obligation model, an independent symbolic checker, six standing mutations and the GPU differential generator (gate `K2.d`; added 2026-12-07 by the `C1` design session).
  - **Derivation.** It keeps obligations per queue. A dependency discharges only the obligation it names. Completion retires reads, never a write's visibility. Counts stay low by merging, never by dropping. This closes the two copy-queue holes, H2 and H3; the copy queue itself stays opt-in until `K2.e`.
  - **Layout changes (Vulkan).** Each is one barrier from `ALL_COMMANDS` to `ALL_COMMANDS` with memory read and write on its queue, and the image's state on that queue restarts there. A cross-queue wait in front of one is at `ALL_COMMANDS`. They are counted apart, in `layoutBarriers`; `fullBarriers` stays 0. This was adopted after three review rounds found holes in per-image coverage bookkeeping. `G3` and `FD7` were reworded to match.
  - **Checker.** It was read against Vulkan 1.4.363 and the Metal 4 header. It finds no transition finding of any class over 3 × 3000 programs, and holds no assumption taken from an informative note.
  - **GPU generator.** Its fixed seeds run in `rhi-battery`, with `rhi-fuzz` on demand. DeclaredWriteReplaces and LateUpload show on Metal, and H3 on the L4. The rest rest on the checker's witnesses.
  - **Real workload.** `K6.a`'s `f12` frame on the L4 is within the run-to-run spread of the narrower rule.
- [ ] M5 — mutant differential against synchronisation validation; the copy queue's default (gate `K2.e`; added 2026-12-07 by the `C1` design session).
- [ ] M6 — parameter blocks a Metal entry point declares, checked at pipeline creation (own pull request; after #34).

## Plan of Work

### M1 — Interface, toolchain, both backends (gate `K2.a`)

- **Goal and observable result:** `tools/gate run rhi-battery` passes with zero backend errors on the L4, on KosmicKrisp, on the M1 Max and on the mini, under validation; `K2`'s member of `xbackend` finds the battery's frames within `FD15` between Metal and Vulkan (it uses `pld-compare`, so this milestone lands after `K4.a`); every shader entry point is built to SPIR-V and MSL with generated layouts.
- **Interfaces it exposes:** `Y4`'s interface, complete in its three binding rules from the first commit that lands: passes declare their resources (bind groups, and the vertex and index buffers a render pass draws from), `submit` returns a serial, nothing in the interface names a barrier or a layout. A backend may implement them conservatively in this milestone (that conservative implementation is the oracle mode kept afterwards); what must not happen is an interface that later has to change under passes already written.
- **Scope boundary:** no pass of the renderer proper; the battery's passes live with the RHI's tests. The preset tables come from `K1.a`; until it lands, the battery runs without presets.

### M2 — Synchronisation and submission (gate `K2.b`)

- **Goal and observable result:** the hazard battery, which includes a vertex buffer written by a compute pass and drawn by a later render pass, is bit-identical between derived synchronisation and oracle mode; instrumentation shows no full barrier; an undeclared group fails; submission does not block; 1, 2 and 3 frames in flight are identical; timestamps per serial are clean with timing on; the copy queue on the L4 is identical and the dropped-wait control is caught; staging buffers are pooled.
- **Interfaces it exposes:** frame slots and completion notification as `K6`, `K7` and `K9` will use them.
- **Scope boundary:** no asynchronous compute queue, no fences (`S3`: no gain).

### M3 — Variants, native seam, hand-off, resources (gate `K2.c`)

- **Goal and observable result:** preset resolution with the resolved ids in the preset key (the preset tables and their generated hash come from `K1.a`, which this milestone waits for); a Metal 4 tile-memory test variant declared through `beginNativePass`, under derived synchronisation with 3 frames in flight, identical to its own oracle-mode run and within one code of the shared variant; hand-off primitives exercised with a test consumer and negative controls on each platform, each run under a deliberately delayed GPU workload so that it fails every time; views, mips, arrays, cubes, comparison samplers, depth bias, array bindings and the pipeline cache covered by the battery; the SPIRV-Cross route passes on Metal; capability manifests checked and recorded.
- **Interfaces it exposes:** `Y4`'s variant registry (which `K6` and `K8` register into), the native seam headers, and the RHI side of `Y11`.
- **Scope boundary:** the transparency tile pass is `K6`'s; the encoders are `K7`'s. The test variant exists to prove the seam and stays in the battery.

### M4 — Generated differential synchronisation test (gate `K2.d`)

- **Why it was added:** the whole-branch review of `K2.c` found three holes in the Metal derivation, each silent under validation and each found by reasoning about one recording order at a time. The holes:
  - a second reader in another encoder;
  - a declared write that ran no work replacing the producer stages;
  - a late upload after a declared write.

  `K2.c` fixes all three, with one hand-written regression each, and routes every producer through one path. This milestone adds the mechanical check for the whole class (ruling of the `C1` design session, 2026-12-07).
- **Goal and observable result:** a seeded generator builds recording sequences over a few resources, from the operations the RHI offers:
  - declared writes at each stage, with or without work: no draw, draws that produce no primitives or fragments, empty native passes, zero-count dispatches;
  - staged uploads at each point relative to an open encoder and a declaration;
  - reads by blit, dispatch and draw;
  - table declarations;
  - take-back and re-import where cheap.

  Sequences run across 1–3 encoders per submission and 1–3 submissions in flight. Producers are deliberately slow. Every reader's output is read back and compared with `SyncMode::Oracle`.
  - A fixed seed set runs in `rhi-battery` on Metal, KosmicKrisp and the L4.
  - A larger sweep is the on-demand job `rhi-fuzz`.
  - One test-only mutation per known hole, of the kind `DropBarriers` already is, must make the fixed seeds fail. That is the standing proof that the generator reaches the class.
- **Scope boundary:** no port to `K2.b`'s code. A fourth hole the generator finds is fixed here and reported to the `C1` design session at once.
- **Edges:** after `K2.c` on trunk. `K6.a` lands after `K2.d`; `K7` and `K8` do not wait for it.

### M5 — Mutant differential against synchronisation validation; the copy queue's default (gate `K2.e`)

- **Why it was added:** the checker is the only witness for the stricter class and for whatever validation cannot see. Its verdicts run on the same scope and access machinery in which reading rounds kept finding unsound rules. One calibration against an independent implementation, synchronisation validation, bounds that, and no reading round follows it. The `C1` design session ruled it on 2026-12-07.
- **Goal and observable result:** random single mutants of the derivation's output, each dropping one emitted dependency or wait or narrowing one stage or access mask, are run on the L4 under synchronisation validation and through the checker.
  - The cell where validation reports a hazard and the checker reports none is empty. Each entry found is a model defect, fixed with a test. If a fix exposes a derivation hazard, the `C1` session is told at once.
  - The opposite cell is reported as counts by hazard class, with no relaxation switches.
  - Size it to what is cheap: thousands of mutants if a run is fast, hundreds if not.
  - Then the copy queue's default goes to the `C1` session as one ruling. The evidence for it: the checker, the generator's fixed seeds and the L4 run under validation, all with the copy queue on, and `G3`'s identity between on and off.
- **Scope boundary:** no change to the derivation's rule beyond what a model defect forces. The mutation hook stays test-only.

### M6 — Parameter blocks a Metal entry point declares (own pull request)

- **Goal and observable result:**
  - `pld_shaderc` records, for each entry point, the groups its Metal function declares (`[[buffer(g)]]`, or `spvDescriptorSetBuffer<g>` on the SPIRV-Cross route) in `ShaderEntryPoint`. Pipeline creation on every backend refuses a layout that leaves out a declared group, naming the entry point and the group.
  - The generator reports declared-but-unused groups without failing the build. `tier1_build`'s `vsMesh` is correct code of that kind.
  - A finding on whether clearing or poisoning stale bindings between passes in the debug configuration is cheap. Metal keeps one compute argument table per device, which is how every test missed the class.
- **Edges:** it lands after #34 (`K6`'s fix of the second instance, in `shaders/tier0/tier0_resolve.slang`), or it fails the build.

## Notes and pitfalls (advisory, provisional)

- **Port, do not copy.** `spikes/s3/rhi/` on `spike/s3` at `516e22b` is the evidence: `rhi.h`, `vulkan/rhi_vk.cpp` with `sync_vk.h`, `metal/rhi_mtl4.mm` with `sync_mtl4.h` and `rhi_mtl4_native.h`, the capability manifests, `tools/build_shaders.py` with its `//! patch` step, `app/` for the smoke test, `renderer/inflight.cpp` for frame slots. Notes: `spikes/s3/notes/rhi-caps*.md`, `apple-tile.md`, `integ.md`; findings sections 4, 6, F2, F4 (the table of Metal 4 facts and its two traps), F9.
- **What `S3` left for this child** (F9): the derivation must treat a storage-texture binding as a write; a native pass must declare its uses to the derivation, and on Metal the backend's writer mask must include the tile stage; the tile techniques were never run under derived synchronisation or in flight; the pipelined path read timestamp queries before they were written; one staging buffer per upload cost 30% of process time on the L4.
- **Metal 4 is poorly known to models.** Work from the macOS 27 SDK headers and Apple's Metal 4 documentation, not from memory; `S3`'s backend is a working reading of them.
- **Slang.** Re-check `S3` section 6's Metal rules on the pinned release: the `Texture2DMS.Load` wrappers, the crash of `-preserve-params` with the Metal target, `discard` without a return, `SV_Position` under sample-rate shading, `ParameterBlock`s only. The SPIRV-Cross route needs its own unoptimised SPIR-V build with preserved parameters and the argument-buffer flags `S3` lists.
- **Machines.** KosmicKrisp is in the LunarG macOS SDK; `tools/bootstrap` places or finds it. Ask the composite's writer before using the L4 if it has not said the machine is up: its driver is moving to the 615 line, and layout tracking and descriptor management must stay inside the Vulkan backend so that unified image layouts or descriptor heaps would change nothing else.
- **Apple GPUs run a fragment function's tail once per covered sample after a device-memory atomic** (`S3` F3); the battery's atomics test should show the gate working.

## Acceptance & Verification

The gates `K2.a`–`K2.d` in the composite, demonstrated by `tools/gate run rhi-battery xbackend` with jobs in `ci/jobs.d/k2.toml`. Each milestone is reviewed before a consumer builds on it and lands as a pull request through `tools/land`. The branch ends with `doperpowers:review-code` at `high` over `K2`'s base to its head, limited to `K2`'s paths.

## Outcomes & Retrospective

**Delivered.** The four gates landed on trunk: `K2.a` (#8), `K2.b` (#11), `K2.c` (#19) and `K2.d`. Two short changes outside the gates landed inside other merges: the Metal backend's own autorelease pools (#23), and hand-off controls that decide by program order (#24). The execution report, `docs/doperpowers/ledgers/2026-12-05-p1-c1-k2-report.md`, has the evidence.

**What held and what did not.** The interface held: `Y4`'s three binding rules never changed under a pass. The derivation did not hold on first reading.
- **`K2.c`.** Its review found three Metal holes, of which two reproduced on hardware. Validation saw none of them.
- **`K2.d`.**
  - A checker written from the specifications, independently of the derivation, found that the checker itself was unsound in three reading rounds.
  - Clever per-image coverage around Vulkan layout changes then failed three more review rounds.
  - A plain rule, one full barrier per layout change counted apart, ended it, at no measurable cost on the heaviest real frame. It costs a few microseconds on the lightest frames.

**Lesson.** For synchronisation, the derivation should be sound by an argument a reader can check in one line. An exemption or a classifier is itself a thing that can be wrong, and reading rounds are no substitute for that.

**Left for later.**
- `VK_KHR_unified_image_layouts`: the L4 exposes it, and it would remove most layout changes.
- A minimal, checker-proved transition rule.
- Metal's per-encoder consumer barriers: they are redundant on the hardware, and removing them needs the SecondReader mutation at scale first.
- The copy queue's default, in `K2.e`.
- The mutant differential against synchronisation validation.

These are listed in the report's Residue.
