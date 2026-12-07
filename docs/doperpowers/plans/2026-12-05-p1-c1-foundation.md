# C1 — Foundation: Every Seam, Both Backends, End to End (2026-12-05)

> **Parent:** `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`, child `C1`, `parent-pin: d9ae716f6645a9d7033b6792bc1428714398b8c0 (sha256:44f6c8cf5e0410b6a03f25d36494d94c4f9b0cdcbe86011821bcb071a1aaf7e7)`. Root: `docs/doperpowers/specs/2026-12-05-palladion-design.md` (`I1`–`I6`). Inherited findings: `docs/doperpowers/ledgers/2026-12-05-p1-s1-findings.md`, `-s2-`, `-s3-` (F0–F10), `-s5-`. **Level name:** Phase 1 foundation (Wave 1).
> `C1`'s section in the parent is the design contract. This document is `C1`'s composite: it cuts the section into children `K0`–`K9` and settles what they have to agree on. It has one writer, the `C1` design session. A child with milestones gets an execution file `docs/doperpowers/plans/2026-12-05-p1-c1-<kid>-<topic>.md`, written by this document's writer when the child nears dispatch, citing this document and its child id; that file is the child executor's to keep current. Contracts between `K` children live here; whatever a Phase 1 sibling (`C2`–`C11`) consumes goes through the interface ledger (`docs/doperpowers/plans/phase1-interface-ledger.md`), whose writer is the session holding the Phase 1 composite.

## Purpose

After `C1`, an agent runs `python3 examples/foundation_seams/scene.py` on a Mac or on the Linux reference machine and gets, from one warm daemon: a closed `.pldn` package, lint findings with `file:line`, a contact sheet, a layout dump, and an MP4 whose frames went from the final render target to the hardware encoder without a CPU copy. The same package replays with no Python to bit-identical frames on that host. Every later child of Phase 1 (`C2`–`C11`) starts from code that already crosses each seam between subsystems on both backends, so none of them invents a seam of its own.

`C1` is thin in each subsystem and wide across all of them. Breadth belongs to the children the parent names: illustration to `C2`, the authoring surface to `C3`, the full frame pipeline to `C4`, production Tier 1 to `C5`, media and assembly to `C7`, lint to `C8`, the reference suite to `C9`.

Terms used below. **Fixture:** the scene `examples/foundation_seams/` of `G4`. **Gate:** `tools/gate`, the one set of job definitions that runs locally and as CI. **Variant:** one implementation of a pass (parent `G3`, root `I6`). **Resolved preset:** a render preset after each pass's variant has been chosen for a device. **Oracle mode:** a backend's test-only conservative synchronisation, used to check derived synchronisation by frame identity. **Mini:** the Apple M2 Pro reached with `ssh mini`. **L4:** the Linux reference machine, `ssh palladion-l4`.

## Progress

- [x] (2026-12-07) Residue grilled against the findings and the spike code; split, readings and process confirmed by the Phase 1 composite's session; `A3`'s layout reference changed in the parent on this child's evidence (898fa19).
- [x] (2026-12-07) Composite committed and merged to `main` (485c999); cut and contracts read and approved by the Phase 1 composite's session, which recorded the sibling-facing contracts in the interface ledger (8354d41).
- [x] (2026-12-07) Buildability review (`doperpowers:adversarial-reviewer`) folded: seventeen findings, all taken; what moved is in that commit's message.
- [x] (2026-12-07) The owner's rulings of that day folded (parent at 4a97f0b): trunk is a GitHub repository, public since that day, with pull-request checks (`FD2`, `K0`), no Phase 1 preset uses 8×, and `G7`'s 2D clip re-authors a fragment of `precalc-unit-circle`. The space in which overlays meet Tier-1 content is with the owner and is held as one switch until the answer (`FD9`). `K0`'s checkpoint decisions on dependencies recorded in `FD1`.
- [x] (2026-12-07) The repository became public and the Phase 1 composite's session decided against self-hosted runners (parent at 9ccbd7a): the gate drives the mini and the L4 over ssh and posts their results as commit statuses (`FD2`, `K0`).
- [x] (2026-12-07) The owner ruled that overlays meet the scene in sRGB-encoded values everywhere (root `I4` at 744cf5c): `FD9`'s switch is resolved, the background has no placement, and `FD10` carries the resolve by runs of shutter steps. `C6`'s speech fixture is on trunk (a3d3378) and named in `K9.b`.
- [ ] `K0` on trunk (dispatched 2026-12-07).
- [ ] `K1`–`K5` on trunk (`G2`, `G3`, `G5` tooling).
- [ ] `K6`–`K8` on trunk.
- [ ] `K9` on trunk (`G4`, `G6`).
- [ ] Recomposition: `G1`–`G7` on both machines, provisional measurements repeated, integration review, look gate.

## Parent-Level Acceptance

`G1`–`G7` as the parent's section states them, on the Apple M1 Max (Metal 4) and on the L4 (Vulkan). The table says what demonstrates each; the job names are the gate's contract (`FD2`). Closing `C1` also needs every row of `FD16` repeated and reported.

| Item | Demonstrated by | Built by |
|---|---|---|
| `G1` | `tools/gate run build build-sanitize unit unit-sanitize examples` exits 0 on this Mac and on the L4; the same job files drive the four `premerge` contexts of a pull request on `SSFSKIM/Palladion` (`FD2`: a GitHub-hosted Linux runner for what needs no GPU, the mini and the L4 driven by the gate over ssh), and those are green on the commit that closes `C1` | `K0`, every child's job file |
| `G2` | `tools/gate run unit` includes: the round trip Python → wire → C++ → `.pldn` → reload with bit equality (`-0.0`, NaN payloads, denormals, `int64` extremes); the reflection-driven hash-sensitivity test; `RUNTIME_INPUT_IN_BAKED_SINK`; the closed-package slider test; value, derivative and interval evaluators; the timing-solve and track fixtures; frame rate in the package hash | `K1` |
| `G3` | `tools/gate run rhi-battery xbackend`: zero backend errors under Vulkan validation with synchronisation validation and under the Metal debug layer; derived synchronisation bit-identical to oracle mode on the hazard battery; 1, 2 and 3 frames in flight bit-identical; copy queue on and off bit-identical on the L4; a native tile-memory variant declared through the native seam, under derived synchronisation with 3 frames in flight; Metal and Vulkan frames within `FD15` | `K2`, `K6` (the transparency tile variant) |
| `G4` | `python3 examples/foundation_seams/scene.py --all --out <dir>` on both machines produces the package, lint report (zero errors), contact sheet, layout dump, entity ids and MP4; `tools/gate run replay encode-check` passes: replay from the `.pldn` in an environment with no Python gives bit-identical raw frames; the decode-and-compare check passes on the zero-copy path and bites on its negative controls; the readback path encodes losslessly; edit-loop time is in the run's report | `K9`, with `K3`, `K5`–`K8` |
| `G5` | `tools/gate run reference`: the exact-area 2D reference, the closed-form fixture runner and the OpenColorIO CPU comparison run with no dependency on the code they judge; the fixture's frames pass them within `FD15` | `K4`, `K9` |
| `G6` | `tools/gate run unit replay`: equal frame keys over a hold; a beat shifted by whole frames keeps its keys and re-renders nothing from a warm cache; cached and `--no-cache` raw frames bit-identical | `K1`, `K9` |
| `G7` | three clips rendered from `examples/` on both machines, the 2D one a fragment of the owner's `precalc-unit-circle` chapter re-authored (`K9.c`); the owner's review of them, recorded by the Phase 1 composite's session, is what closes `G7`. `K9` closes on producing the clips; `C1` does not close before the review | `K9`, recomposition |

## Grounding Baseline

- **Trunk** holds documents only. No production code exists; `cpp/`, `rust/`, `python/`, `shaders/`, `examples/`, `tests/`, `perf/` are created by `K0`.
- **Spike code is evidence to port deliberately, never to merge** (`P1-D1`). What exists, with sizes that set expectations: `spike/s3` at `516e22b` (`spikes/s3/`: `rhi/rhi.h` 485 lines, Vulkan backend 1,755 + 169 sync, Metal 4 backend 1,077 + 104 sync, native seam header 40, renderer 1,279, tile step 732, 40 Slang files, NVENC hand-off 364, VideoToolbox encoder 202, Slug builder 447; notes under `spikes/s3/notes/`, `integ.md` for F9); `spike/s1` at `5197ba0` (strip builder 1,040, CPU resolve mirror 384, `resolve.slang` 457, exact-area reference 1,014, `tools/gen_samples.py`; publication `3c10a8f`); `spike/s2` at `c709ff2` (emitter 1,681, TeX spacing model 375, layout 174, corpus and harnesses); `spike/s5` at `e7e6721` (`ExprIR` prototype 278, tape and emitters 656, SPIR-V emitter 330, the 20 expressions and the checker). Read with `git show spike/<id>:<path>` or the worktrees under `.claude/worktrees/s1`, `s2`, `s3`, `s5`.
- **Machines.** This Mac (M1 Max, macOS 27.2, Xcode 27.2) is shared with other sessions and was at load 70–390 during the spikes: its timings are noisy. The mini is the quiet Mac. The L4 has 28 CPU threads and has run driver 615.71.10 with Vulkan 1.4.351 since 2026-12-07 (580.196.07 at dispatch; `S3` F10: the spike's gate passes on 615, and frame hashes moved with the driver). Present on this Mac: `cmake` 4.5.1, `ninja`, Rust 1.97.1, Python 3.12, FFmpeg 9.0.1, `typst`, TeX Live, the LunarG macOS SDK with KosmicKrisp under `~/.local/share/palladion-s3/VulkanSDK`. Absent: `flatc`, `slangc`, `spirv-cross`, OpenColorIO, Xcode's Metal Toolchain component (so MSL compiles at run time through `MTL4Compiler`).
- **Code host.** Trunk is `main` of the GitHub repository `SSFSKIM/Palladion` (owner's rulings, 2026-12-07, after `K0` was dispatched; public, with no licence yet): GitHub-hosted runners for work without a GPU, children merging through pull requests behind checks. The owner's ruling named self-hosted runners on the mini and the L4 for the GPU jobs; after the repository became public the Phase 1 composite's session replaced them with runs the gate drives over ssh (its decision, recorded in the parent at 9ccbd7a), so that neither machine accepts work from GitHub. Every session on this Mac acts as the one GitHub account. Everything committed, written on a pull request, printed by a workflow or uploaded as an artifact is public.

## Design

`[binding — reason]` marks what children must not change without this document's writer. Everything else is advisory: the best current means, with its reason, for the owning child to replace on evidence and report.

### FD1. Repository, build and dependencies

- **Layout:** `P1-D1` as written. Added: `tools/` (gate, land, bootstrap, remote build), `ci/jobs.d/` (one job file per child), `cmake/`, `tests/reference/` (the harness of `G5`), `perf/tools/` (replay importers for the Wave-0 display lists).
- **Build:** CMake with Ninja and two presets, `release` and `sanitize` (address and undefined-behaviour). C++23 with clang on both platforms (Apple clang 21, clang-20 on Linux), so one compiler family compiles both. CPU code whose results are compared across machines (`cpp/ir`, `cpp/eval`, `cpp/curve`, the strip builder) is compiled without floating-point contraction and without fast-math (root `I3`; `S1` found AVX2 and NEON strip buffers bit-identical under that rule). Rust builds as a static library with a C header through Cargo, driven by CMake. The Python packages are importable from the source tree with no build step, since the builder is plain `python3`.
- **`[binding — one shared location, because this Mac is shared and dependencies built once per worktree would stall every child]`** Third-party dependencies live outside the repository under `$PALLADION_DEPS` (default `~/.local/share/palladion-deps`). The lock is the committed `deps.lock` together with the fragments `deps.d/<child>.lock`, hashed as one; a child that needs a library adds its own fragment and never edits another's. A package is built once per platform and recipe hash and never changed afterwards. An install is an immutable view of the packages one lock hash names, with its Python environment. `tools/bootstrap` builds beside what exists and publishes by atomic rename, writes nothing inside the repository, and can list what is installed and remove what no current worktree's lock names. Worktrees whose locks agree share an install; a branch that changes the lock rebuilds only the packages it changed and cannot disturb the others.
- **`[binding — frames are compared across the two platforms, and an install must not move under its users]`** A library whose version can reach an output comes from an archive pinned by hash, at the same version on both platforms. Homebrew serves only build tools whose version reaches no output (`cmake`, `ninja`, `pkgconf`): a bottle would leave the two machines on different versions, and any session's `brew upgrade` on this Mac would move a library under an install (`K0`'s finding, replacing this section's earlier preference for bottles).
- **Caches** (advisory, `K0`'s choice): a compiler cache shared across worktrees; one Cargo target directory per build directory, because a shared one serializes every build on Cargo's lock and lets two worktrees overwrite each other's static library.
- **`[binding — machine capacity]`** While an executor works, its Linux builds and CPU-only tests run on the L4 (`tools/on l4 <command>` syncs the worktree and runs there), and the Mac builds what needs macOS or Metal. A pull request's checks run on the hosts of `FD2`. A timed run takes the machine's measurement lock and records the load average beside its numbers.
- **Pinned versions** enter through the lock, which is the truth; as `K0` pinned them: Slang 2026.23.1 (the newest a spike ran; `S3` ran 2026.17, so `K2` re-checks `S3`'s six Metal rules on it), FlatBuffers 25.12.19, BLAKE3 1.8.9, OpenColorIO 2.6.0 (`K0` reports which ACES its built-in configs carry; `FD10` wants 2.1 selectable), FFmpeg 9.1 in an LGPL configuration with VideoToolbox and NVENC, covering what `FD12` decodes and encodes, the same version on both machines so the decode check compares like with like, `nv-codec-headers` 13.0, the LunarG SDK 1.4.363.1 (Vulkan headers, loader, validation layers, SPIRV-Cross, KosmicKrisp), GoogleTest 1.18.0, CPython 3.12 through `uv`; `typst` 0.15.1, `mitex` at `23ab8dff`, `taffy` 0.16.1.

### FD2. Gates, trunk and ownership

- **`[binding — one definition of every check]`** `tools/gate` reads `ci/jobs.d/*.toml`. A job names its command, the hosts it needs, what it consumes from other jobs' runs on named hosts, and its timeout. Host names: `mac`, an Apple Silicon Mac with Metal (the mini over ssh in `premerge`, this M1 Max in the local loop); `mini`, the mini specifically, for runs that must happen there such as timed ones; `linux`, Linux with no GPU (the GitHub-hosted `ubuntu-22.04` runner in `premerge`, the L4 over `tools/on` locally); `l4`, the L4's GPU for Vulkan and NVENC. A pull request's head commit carries four contexts: `premerge (linux)`, a check run by the hosted workflow; `premerge (mac)` and `premerge (l4)`, commit statuses the gate posts after driving the mini and the L4 over ssh; and `premerge (cross)`, the jobs that consume the other runs' artifacts. `tools/gate list`, `tools/gate run <job>… [--host …]` and `tools/gate run premerge` are the whole interface; the workflow under `.github/workflows/` is a thin wrapper that runs `tools/bootstrap` and `tools/gate run …` on a hosted runner, so a red check reproduces with one local command. Each child adds its jobs in its own file and never edits another's or a workflow; several files may add entries to one job name, and membership of a group is set per entry. Job names fixed here, so children and CI agree: `build`, `build-sanitize`, `unit`, `unit-sanitize`, `rhi-battery`, `typeset-corpus`, `reference`, `examples`, `replay`, `encode-check`, `xbackend`, and the group `premerge`. `examples` is `K0`'s job and walks `examples/SUPPORTED`, to which children add scenes. `xbackend` is a group: each child that renders adds a member job comparing its own artifacts from two hosts with `pld-compare` (`K4.a`).
- **`[binding — trunk stays green while several executors and the Phase 1 composite's session write to it]`** Trunk is `main` of `SSFSKIM/Palladion`. A milestone reaches it only as a pull request landed by `tools/land`. Before that its milestone review is clean and all four `premerge` contexts are green on the pull request's head commit. The gate posts a status only for what ran: the commit is pushed, the tree is clean, and the host was synced to that commit. `tools/land` takes the lock `/Users/new/Developer/GitHub/Palladion/.git/palladion-land.lock`. Under it, it brings local `main` level with `origin/main` and refuses if local `main` is ahead or diverged; it requires the four contexts on the exact head commit, check runs and commit statuses alike, and that head to contain every commit of `main` touching anything outside `docs/`; it merges that commit with a merge commit, never a squash or a rebase, since review ranges and milestone history are the commits. Otherwise it refuses, and the branch merges `main` and passes again: two candidates tested on one tip do not both land untested against each other. Every writer to `main` takes the same lock and leaves local `main` equal to `origin/main`; document commits of this document's writer and of the Phase 1 composite's session are pushed directly under it. Because every session acts as one GitHub account, no server-side rule can tell writers apart, and `tools/land` is the enforcement. No owner credential enters GitHub secrets unless the Phase 1 composite's session agrees. When the L4 is down, KosmicKrisp stands in only for the Vulkan checks it can run; the L4's jobs are owed, written on the pull request, listed in the Tracking Map, and cleared before the child closes.
- **`[binding — the repository is public, and the mini is the owner's own machine]`** Neither the mini nor the L4 accepts work from GitHub: no self-hosted runner is registered, and their jobs run only when a session's gate drives them over ssh. A runner on the mini would run as the owner's user inside their session, and one mistaken approval of a fork's workflow edit would expose it; every property wanted here, GPU checks gating each merge on the exact commit, holds without that. Hosted runners can still be abused for compute, so the repository requires approval for every external contributor's run and no session approves one. Nothing that is committed, written on a pull request or a status, printed by a job or uploaded carries a hostname or address of the owner's machines beyond the aliases `mini` and `palladion-l4`, a token, an account identifier, or owner material.
- **`[binding — zero-error rule]`** Every GPU job runs under the backend's validation (Vulkan validation with synchronisation validation; the Metal debug layer and shader validation) and fails on a non-zero backend error count. Timed runs turn validation off.
- **`[binding — no two children edit one file]`** Path ownership: `K0` top-level build files, `cmake/`, `tools/`, `ci/` (not other children's job files), `.doperpowers/repo-facts.md`, `CLAUDE.md`'s layout lines; `K1` `cpp/ir/`, `cpp/eval/`, `python/palladion/{ir,expr,core}/`; `K2` `cpp/rhi/`, the shader toolchain under `tools/shaders/`, `shaders/common/`; `K3` `rust/palladion_typeset/`, `cpp/daemon/{core,ipc}/`, `python/palladion/client/`; `K4` `tests/reference/`; `K5` `cpp/curve/`, `cpp/render/tier0/`, `shaders/tier0/`, `perf/tools/pdl/`; `K6` `cpp/render/{tier1,frame}/`, `shaders/{tier1,frame}/`, `perf/tools/w3d/`; `K7` `cpp/media/`, `shaders/media/`; `K8` `cpp/render/expr/`, `shaders/expr/`; `K9` `cpp/render/delegate/`, `cpp/daemon/{jobs,lint,cli}/`, the rest of `python/palladion/`, `examples/`, `perf/`. Each child owns the tests of its paths. `K0` creates every directory with a stub build file, so no child edits the top-level build. A change needed in another child's path is asked of this document's writer, who routes it to the owner.
- **Schema files** are written by `K1`. Until `G2` is on trunk the schema owner (the Phase 1 composite's session) has delegated their landing to `K1`'s milestone merges (its ruling of 2026-12-07), on a condition kept here: the schema owner reads the schema diff before the merge, through this document's writer, since consumers start coding against `K1.a` the moment it lands. From `G2` on trunk, additions go through the schema owner (`P1-D4`).

### FD3. Processes and the build path

- **`[binding — closure: render nodes and the Phase 5 player never typeset, lay out or solve]`** Typesetting, layout, the timing solve and stateful bakes run only when a package is built. A closed package carries glyph outlines, solved boxes, solved times and baked tracks; rendering it needs neither the typesetting library's fonts nor a layout engine.
- **Build order inside the daemon** (root `I2`, the steps this child owns): verify the wire buffer; validate binding times, sinks and the structure of tracks; typeset and measure intrinsics; solve timing on the frame grid; resolve tracks on the solved times (`from_current()`'s predecessor and overlap conflicts are defined by solved clip boundaries, root `I3`, so they cannot be decided from preferred durations); lay out key poses; bake stateful domains; check every named blob; write the `.pldn` atomically. Each stage reports diagnostics (`FD5`) and a failed stage stops the build.
- **The builder talks to the daemon twice:** during the script, for intrinsic measurements that the float escape rule of root `I1` allows (`eq.intrinsic_width` of a constant `MathTex`); and at its end, to hand over the IR and ask for artifacts. Python computes no hash, solves nothing and lays nothing out.
- **Speech and the two builds** (root `I2`, steps 1–3; `C6` drives them and may not edit the SDK). Every build first writes the request manifest `palladion.requests/1` to `<out>/requests.json` through `palladion_materializer.formats`, before anything else can fail. If the script needs a speech asset that `<scene>.lock/` does not bind, the build stops there, reports which requests are unbound, and exits with a status of its own; a `float()` on such a duration is root `I1`'s fourth forbidden case. With the entry bound, the SDK reads it through `formats`, uses only words whose trust is `cue`, emits each cue's `t0` in integer Flicks as a constant, names the audio blob in the IR, and hands the request to `C6`'s library for its drift check (`SPEECH_REQUEST_DRIFT` is `C6`'s code). The daemon never parses a lockfile.
- **A library first, then a daemon.** `K1` ships its stages as a library with a command-line driver (`pld-ir`: wire in, `.pldn` and canonical hash out), so `G2` closes without the daemon; `K9` wires the same library into the daemon's build job.

### FD4. Schema, package and hashing

- **Wire format:** FlatBuffers (root `I2`, advisory there, kept). One schema directory under `cpp/ir/schema/` generates the C++ accessors, the Python emitter and, from the binary schema's reflection, the canonical hash and the hash-sensitivity test, so a field added later by any child is hashed and tested with no hand-written code.
- **`[binding — schema conventions every child adding a field follows]`**
  - Every builder forces defaults, so a scalar is always stored and `-0.0` survives. Scene scalars are `float64`; nothing narrows before `FrameSnapshot`.
  - A field marked `non_semantic` is excluded from the canonical hash; every other field is in it. Provenance (`file:line`), labels and builder version are non-semantic. Node ids are semantic.
  - A field marked `baked_sink` rejects any value with `has_runtime_input` (`RUNTIME_INPUT_IN_BAKED_SINK`). The validator is generic over the schema: it walks values to sinks using the attribute, so new sinks need no validator code.
  - The hash covers exact bit patterns, tags a table by type and a field by id, and distinguishes an absent sub-table from an empty one. The schema version is hashed: a package is rebuilt across versions, never migrated.
  - Arrays that can grow large (geometry, sampled curves, baked tracks, meshes) are resources named by hash, not vectors inside the IR buffer (FlatBuffers built from Python stops at 2 GiB, and per-element Python calls would dominate the edit loop).
- **`[binding — hash algorithms]`** Engine keys (canonical IR hash, package hash, resource addresses inside a package, frame key, preset key, render epoch, render key) are BLAKE3-256, printed as 64 lowercase hex digits. External bytes are named by SHA-256 as `C6`'s blob store defines; the IR stores those 32 bytes with an algorithm tag. The daemon reads the blob store's layout directly and maps blobs read-only.
- **`[binding — container]`** A `.pldn` is one file: a versioned header, the canonical IR buffer (root table `ScenePackage`: composition, baked results, blob references, `RuntimeInput` slots, frame rate as a rational, entity table), and a table of resources addressed by hash, aligned for mapping. The wire form from Python is the same container without baked results. No Python callable, pickle or URL can be expressed in it.
- **Reserved slots** for Phases 2–5 (root `I2`) are union members with empty tables.
- **`ExprIR` in the schema:** a flat, topologically ordered, hash-consed node array, typed, with leaves constant, `Time`, `RuntimeInput(slot)` and domain parameters; conditionals as `select`; bounded loops as loop nodes with a constant trip count (`S5`: unrolling is what made large expressions slow to compile and, on Metal, slow to run).
- **`[binding — one list of `ExprIR` operations]`** `K1` owns the operation table: for each operation its value rule, forward-mode derivative rule, interval rule and f32 error-bound rule. The CPU evaluators and the Python tracer are generated from or checked against it, and a test at `K1.b` fails when an operation lacks any of the four. `K8` owns the lowering table, keyed by the same operation ids: tape opcode, SPIR-V and MSL. A joined test at `K8` fails when an operation of the first table has no row in the second. Once both are on trunk, adding an operation means adding both rows.

### FD5. Identity and diagnostics

- **`[binding — caches, morph matching, lint suppressions and the solve's tie-break key on ids, so their stability rule is stated exactly]`** `NodeId` is 64 bits: the hash of the parent's `NodeId` and a local key, where the local key is the author's `key=` when given, otherwise the node's type name and its ordinal among unkeyed same-typed siblings. An unkeyed id is therefore positional: inserting or removing an earlier unkeyed sibling of the same type renumbers the later ones and their descendants. Edits elsewhere in the tree, siblings of other types, keyed siblings and line numbers change nothing. Authors key what must keep its identity across such edits, and SDK constructs that generate children from data key them by the datum. A collision is a build error naming both nodes.
- **`[binding — the entity-id buffer of `X4`]`** The buffer is `r32uint`, one value per pixel: the index of an entry in the package's entity table, `0` for none. An entry names a `NodeId`, an optional sub-element (a glyph or term), and non-semantic provenance. The value at a pixel is the frontmost contributor at 3D sample position 0 whose alpha there is non-zero, an overlay taking precedence over the 3D pass. The buffer is rendered on request and never cached across packages, because indices are dense per package.
- **`[binding — diagnostics]`** A diagnostic has a stable string code, a severity, a `NodeId`, `file:line`, a message that names the fix, and where it applies a measured value against its threshold and a time range. Codes live in one registry, a directory of per-child files under `cpp/ir/diagnostics/` generating the C++ and Python tables. `C6`'s sixteen codes enter it through the interface ledger.

### FD6. Evaluation, `FrameSnapshot` and keys

- **`[binding — keys are sound by construction]`** A `RenderDelegate` reads only the `FrameSnapshot`, the resolved preset, resources and blobs the snapshot names by hash, and the device. It has no access to the package, the timeline, the frame index or a clock. Sample patterns and dither depend on pixel and sample index only (root `I4`).
- **`[binding — a beat shifted by whole frames keeps its keys]`** Absolute time enters evaluation only through an explicit `Time` leaf. A clip's value is a function of clip-local integer time (`t − t_start` in Flicks); a baked domain is sampled by domain-local time.
- **`EvaluatedScene(t)`** is view-independent and `float64`: per node, world transform, evaluated properties, visibility, geometry (a resource hash, or evaluated arrays for geometry that changes per frame) and bounds. Lint and the layout dump read it.
- **`FrameSnapshot`** is the view-realized payload for one frame's shutter interval, narrowed to `float32` relative to the view, in a canonical order. It is independent of output resolution and of sample count, which belong to the preset. It has three sections, each with its own hash: the view (camera, exposure, shutter, the background, `FD9`), the Tier-1 section (lights, draws, in-world 2D content, expression kernels with their parameter values) and the overlay section (`Screen` display-referred content). The frame key hashes the three section hashes. A frame whose Tier-1 section is empty runs no 3D pass; that choice comes from the snapshot, never from a flag. `C5`'s static-view reuse keys on the view and Tier-1 hashes.
- **`[binding — key composition, root `I3` and the glossary]`** `render key = H(frame key, preset key, render epoch)`. The frame key already names every resource and blob by hash. The preset key hashes the output-affecting fields of the resolved preset (`FD8`). The render epoch hashes the engine build id, the shader pack hash, the colour configuration hash, and the device fingerprint (backend, adapter name, driver version).
- **Static intervals** are runs of equal frame keys: the renderer renders the first frame of a run and reuses it.
- **Frame cache:** one losslessly compressed raw frame per render key under the cache root (`FD14`), written atomically. `--no-cache` neither reads nor writes it and runs the same arithmetic. Bounding and eviction are `C7`'s.
- **Stateful domains** bake at a fixed step (240 Hz, cubic Hermite interpolants; root `I3`, advisory) into a baked-track resource. The fixture's spring is the first.
- **Timing solve:** root `I3`'s properties with its advisory algorithm; the deviation minimised is the weighted sum of squared differences from preferred durations, in whole frames. `K1` checks optimality against exhaustive search on small instances and invariance under input order, beyond the fixtures `G2` names.

### FD7. RHI

- **Starting point:** `spikes/s3/rhi/rhi.h` at `516e22b`, without its WebGPU backend, its `SyncMode` switch and its Vulkan Video encoder (`C7`'s, if a non-NVIDIA Linux GPU ever needs it).
- **`[binding — root `I6`, restated for the code]`**
  1. A pass declares every resource it will use when it begins. An interface pass declares the bind groups it will set and the vertex and index buffers it will draw from; its attachments and copy operands declare themselves. A native pass names each resource with its access (read or write) and the stages that touch it. Each backend derives all synchronisation from those declarations. The interface has no barrier, fence, layout or hazard call, and production paths never issue a full barrier per pass. Setting an undeclared group, or drawing from an undeclared buffer, is an error. A storage-texture binding is a write. A resource table may hold only resources that no pass writes once they are uploaded; those are not tracked.
  2. `submit` returns a serial and never blocks. Completion is waited on or notified per serial; GPU timestamps belong to a submission and are readable only once its serial has completed (`S3`'s pipelined path read queries early, a validation error). The renderer owns frame slots.
  3. The hand-off to a hardware encoder states which side holds a surface or buffer when (`FD12`).
- **`[binding — synchronisation is proved by identity, since validation cannot see it]`** Each backend keeps an oracle mode, test-only: conservative synchronisation, one frame in flight, one queue. Every path under derived synchronisation, frames in flight or a second queue has a standing test that its frames are bit-identical to oracle mode. `S3` showed why: synchronisation validation does not see a missing cross-queue wait, and Metal's debug layer checks none.
- **Inside the backends, invisible to passes:** Vulkan image-layout tracking and descriptor management (so unified image layouts and descriptor heaps on the 615 driver line change one backend and nothing else); Metal residency sets, argument tables and command allocators; pooled upload staging buffers (`S3` F9: one staging buffer per write erased the transparency gain under frames in flight).
- **Enters in this child as capabilities:** a copy queue where the device has one; storage textures; array bindings; sample counts as a capability mask (no Phase 1 preset uses 8×, owner's ruling of 2026-12-07, so no 8× variant is registered); texture views, mip chains, 2D arrays and cubes; comparison samplers; depth bias; pipeline caching and creation off the render thread. Stays out until a pass shows a gain (`S3`): push constants, half precision, 64-bit atomics, an asynchronous compute queue, fragment interlock. Stencil, indirect draws and presentation wait for a child that needs them; all are additive.
- **Native seam:** a backend-specific header per backend gives a native pass the native object behind each handle, residency for what it creates, and error accounting into the same count. `CommandEncoder::beginNativePass` takes the declaration of rule 1 and is the only way in.
- **Shaders:** single-source Slang, compiled at build time to SPIR-V and to MSL text, with bind-group layouts and threads-per-group generated from Slang reflection. Resources are declared in `ParameterBlock`s only (`S3`, Metal rule 6). A post-compile patch step covers what Slang cannot express (`//! patch`: post-depth coverage, `globallycoherent`, raster order groups). MSL compiles at run time through `MTL4Compiler`, with a disk cache keyed by the shader pack hash. The SPIR-V → SPIRV-Cross route to MSL stays buildable and passes the battery (root `I6`'s fallback).
- **Portability rules for shader authors** come from `S3` section 4.3 and are enforced by the battery where a rule can be tested: depth from an interpolated clip-space varying, never `SV_Position.z` under sample-rate shading; no storage write after `discard`; raw vertex and instance indices; on Apple, a fragment function that performs a device-memory atomic gates its stores to one sample.

### FD8. Pass variants and the render preset

- **`[binding — root `I6`: the preset fixes the choice, so same-host bit identity holds]`** A pass id has one or more registered variants, each stating the backend and capabilities it needs. A preset holds, per pass id and backend, an ordered preference list. Resolving a preset against a device takes the first variant the device supports and fails if none is; there is no fallback outside the list. The resolved variant ids are part of the preset key. Nothing chooses a variant, or an expression evaluator, from run-time progress (`S5`: a background compile finishing must never change a frame).
- **Preset record:** name; output size; 3D sample count; shutter steps; view transform; output transform; expression evaluator (`tape` or `kernel`); Tier-0 mode; the preference lists. Tuning fields that a standing identity test proves output-neutral stay outside the preset key and are listed as such in the code: frames in flight, copy queue, worker threads. Wide-tile width joins them only if `K5` shows it changes no bit.
- **Built-in presets:** `preview` (1920×1080, `tape`), `master-1080p` and `master-4k` (`kernel`), all 4× and one shutter step in this child.
- **First variants:** `tier1.transparency` has `abuf_px_cs` (shared Slang: per-pixel A-buffer with the compute resolve fused with the 3D resolve, no count pass; on Metal with the one-sample gate) and `tile` (Metal 4 native, tile-memory fragment lists with the 3D resolve in the tile). Vulkan presets list `abuf_px_cs`; Metal presets list `tile`, then `abuf_px_cs`.

### FD9. Tier 0

- **Mechanism:** `S1`'s hybrid: CPU sparse strips with 64-sample masks only in 4×4 tiles where edges of two or more draws or a clip meet, analytic coverage with the 3D sample bits elsewhere, resolved on the GPU by a simple and a fragment kernel. Flattening within 0.1 px (`A3`'s floor depends on it).
- **`[binding — the contract between the 2D pass and the composite, proven by `S1` and `S3`]`** For a `Screen` overlay target Tier 0 delivers, per pixel: premultiplied colour and alpha in sRGB-encoded values as four halves; the layer's alpha at each 3D sample position (`b_s`); and an entity index. The 2D sample patterns contain the 3D sample positions, so `b_s` is an exact point test; the positions are an input of the pattern generator, and a change of 3D sample count or positions regenerates the patterns. Devices are checked for the standard 4× positions at start-up.
- **Scope here:** solid fills (non-zero and even-odd), strokes expanded to fills, per-draw opacity, one isolation group, source-over in sRGB-encoded values. Gradients, layers, filters, clips, blend modes and image layers are `C2`'s.
- **A CPU mirror of the resolve** stays in the tree as the GPU resolve's oracle, checked for determinism across thread counts (`S1` found an uninitialised accumulator that was clean at 10 threads and wrong at 28).
- **Background.** A scene's background is display-referred and is one colour for the scene, carried in the snapshot's view section. It is the backdrop where nothing else is drawn, and overlays meet it in sRGB-encoded values like everything else behind them (root `I4`, owner's ruling of 2026-12-07): white at half opacity over black reads 128 in every scene, which is a fixture. A frame whose Tier-1 section is empty takes the same composite, with the background as its whole backdrop and the same arithmetic, so no pixel changes code on the frame a 3D object appears elsewhere. There is no second rule for 2D scenes and the snapshot carries no placement.

### FD10. Tier 1, resolve, composite and colour

- **Ported from `S3`, one shutter step at a time:** opaque forward at 4× with reversed Z; transparency by the preset's variant; the correlated 3D resolve into `(O3, W3)`, `S3`, an index into the unresolved-sample store, entity index and depth.
- **`[binding — root `I4`'s resolve as ruled on 2026-12-07; built new here, since `S3` composited in display-linear light]`** Per step the composite forms the backdrop parts `O'`, `W'`, `S'`, weighted over the pixel's 3D samples by the overlay's alphas `b_s`, with the overlay not folded in. Steps accumulate into a run: consecutive steps whose overlay state (`ô`, `a`, `b_s`) is equal. When a run closes, `B = mean(O') + mean(W') · TM(ΣS' / ΣW')`, and the run contributes `dec(ô + (1 − a) · enc(B))`, weighted by its share of the steps, to a display-linear accumulator that is encoded once to the output transform. Two identities are part of the contract, so that variants agree and a pixel without an overlay is what it was before the ruling: where `a = 0` the run contributes `B` itself, and where `a = 1` it contributes `dec(ô)`. When a frame's overlay section is the same at every step, the frame is one run and no per-pixel comparison is made. A run is root `I4`'s class in every case this child exercises (one and two steps); the two differ only when an overlay state recurs after a different one within one shutter, and the root's wording on that is with the Phase 1 composite's session.
- **Thin here:** a material with base colour, metalness, roughness and emission; one directional light and a constant environment; exposure in EV100. OpenPBR, physical lights, image-based lighting, shadows, depth of field and glTF are `C5`'s. Shutter accumulation is built for N steps and exercised at 1 and 2; motion blur in scenes is `C4`'s.
- **The Metal tile variant in this child is the resolve-in-tile form** (`S3`'s `tiler`): lists and 3D resolve in tile memory, resolved buffers and unresolved samples stored, then the shared composite pass. Moving the composite into the tile needs Tier 0's overlay inside the tile pass, which the parent leaves to `C5`.
- **Rounding** (`S3` F3): an `RGBA16Float` attachment store truncates toward zero on every device measured, a shader cast rounds to nearest. Variants that keep in registers what another stores copy the truncation; that makes them bit-identical per device today. The contract stays the tolerance of `FD15`; identity is reported as a regression signal.
- **In-world text** is drawn with Slug from the typesetting library's glyph outlines and rides the transparency pass with alpha as coverage, each glyph carrying an ascending sub-id for the `(depth, draw_id, sub_id)` tie-break. The fixture's card is `PlanarInWorld` and display-referred, so the three terms of the resolve are all exercised: `S` by the lit object, `O3` by the card, `o` by the screen label.
- **Colour:** scene-linear with sRGB primaries; the view transform (AgX from a bundled config by default, ACES 2.1 selectable) is baked from OpenColorIO's CPU processor into a lookup table when the daemon starts, keyed by the configuration hash that also enters the render epoch; overlays blend among themselves and over the scene in sRGB-encoded values, by the composite above. Output in this child is sRGB-encoded 8-bit. Rec.709 video, Display P3, PQ and the video output convention are `C4`'s.

### FD11. Expression kernels

- **`S5`'s verdict:** the fixed interpreter over a tape under `tape` presets, kernels emitted directly from `ExprIR` (SPIR-V and MSL, constants hoisted into a buffer and pipelines keyed by structure) under `kernel` presets. Slang stays the language of hand-written shaders and of the interpreter.
- **Expressions run in a compute pre-pass into vertex buffers** (position, both derivatives, normal), never inside a render pipeline: Tier 1 draws the same geometry several times per frame, and an edited expression then never rebuilds a render pipeline.
- **CPU evaluation is authoritative** (root `I2`). A 2D plot is evaluated on the CPU, because Tier 0 builds strips there and the breaks at discontinuities come from the interval evaluator. GPU kernels feed Tier-1 geometry. The fixture's lit object is an `ExprIR` parametric surface, which is how "expressions reach the GPU by the path `S5` selected" is shown under both evaluators.
- **f32 limits** (`S5`): the sign at a pole, a non-finite derivative normal at a cone point, and removable singularities such as `sin(x)/x` are handled on the CPU side; the first-order f32 error bound sits beside the interval evaluator and finds those places.
- **Metal math mode:** fast math for compiled kernels on Metal, held to the same CPU-match test (`S5`: eligible on all 20 expressions and up to 5× faster).

### FD12. Media

- **`[binding — the hand-off contract of `S3` F5; a broken rule corrupts frames with no API error]`**
  - Metal: the final pass (or a conversion pass) renders into a texture imported over an `IOSurface` taken from the encoder session's own pixel-buffer pool. The renderer writes the surface only between acquiring it and handing it off, hands it off only after the last submission writing it has completed as observed on the CPU, and writes it again only when the pool hands it out again.
  - Vulkan: a conversion pass writes NV12 into a buffer whose memory is exported and imported once into CUDA. The submission ends by handing the buffer off; the encoder side waits on the exported completion timeline for that submission's serial before it reads. The renderer takes the buffer back only after the encoder has returned that frame's bitstream and released its input: the timeline proves the producer finished, not that the encoder finished reading.
- **`FrameSink`** is what the frame pipeline writes to: a hardware sink per platform (VideoToolbox; NVENC through CUDA), a readback sink feeding software encoders, and a raw-frame sink for tests. The GPU converts into the encoder's native 4:2:0 layout on both platforms.
- **In this child:** HEVC 8-bit in MP4 from the hardware sinks; FFV1 through the readback sink as the lossless path. Video carries BT.709 primaries and matrix, limited range, with the sRGB transfer tag, provisionally: `C4`'s player test fixes the convention. Closed-GOP chunks, concurrent sessions, other codecs and whether `libavcodec`'s hardware-frame path can carry the hand-off are `C7`'s.
- **`[binding — standing gate]`** `encode-check` decodes every stream it encodes and compares each frame with its source, with one and with three frames in flight. Its hand-off sequence is a run of frames that all differ and carry a frame counter, so order and staleness are decidable. It includes negative controls that it must catch: a hand-off before completion and a surface reused early on Metal; a dropped CUDA wait and a buffer taken back early on Vulkan. Each control runs with the GPU work deliberately delayed, so the fault shows every time rather than when a race happens to lose (`S3` marked the undelayed early hand-off as seldom caught).

### FD13. Typesetting and layout

- **Library:** `palladion_typeset`, a Rust static library behind a C interface that takes a batch of requests and returns one result arena. Panics are caught at the boundary and returned as errors.
- **Emitter:** `S2`'s provenance emitter with the TeX spacing model, extended by the closed list of `S2` 3.5 (class overrides from TeX's mathcode table, `\iff`-style padding, TeX's delimiter-size rule, Inner spacing for fractions, row and column spacing of `aligned` and `cases`). The bundled math font carries classic TeX script parameters (`S2` 3.3); its licence terms decide whether the patched font is renamed.
- **Provenance:** every glyph and synthesized mark carries its syntax node's id through an offset map back to the LaTeX source; mark-synthesizing constructs are emitted as native Typst calls; scripts are re-attached to their last atom (`S2` section 5).
- **Output:** glyph outlines and rules as path data with provenance, boxes with width, height, depth and first baseline. These become package resources (`FD3`).
- **Layout:** `taffy` flex and grid whose leaves are measured by typesetting in the library, with rounding disabled and the first baseline reported (`S2` section 8 names both gaps).
- **Hardening** (`S2` section 7): a step budget on macro expansion, a nesting-depth check before parsing, and typesetting on a thread with a large stack. Typst has no cancellation, so the client's deadline and the crash-only restart remain the backstop.
- **`[binding — `A3` as the parent now states it]`** Layout is judged against the pinned Manim CE's own classic-`latex` output by `S2`'s second-registration method. `K3` registers its holdout in `FD15` before any run. The LuaLaTeX figure is reported for information.

### FD14. Daemon, protocol, caches and command line

- **`[binding — many sessions and worktrees share one machine]`** A daemon is identified by user and engine build id. The socket path contains both, the handshake carries the build id, and a client refuses a daemon of another build. The daemon holds no ambient project state: every job carries its roots (project, cache, blob store, output), so clients in different worktrees can share one daemon. Tests start their own daemon on a private socket.
- **`[binding — crash-only, with one owner of recovery]`** The daemon may be killed at any instant. Everything it writes to disk is content-addressed and appears by atomic rename. A client's deadline runs from the moment its job starts executing, which the daemon announces, never from the moment it was queued; a client that gives up while queued withdraws its request and kills nothing. Only the client whose job is executing may kill the daemon on its deadline. Whoever finds the daemon dead restarts it under a lock beside the socket, so two clients never start two, and reports what it did.
- **Protocol:** length-prefixed frames on a Unix-domain stream socket, each a verified FlatBuffers message, with resource frames beside them. Jobs: `measure`, `build`, `lint`, `sheet`, `dump`, `keys`, `frame`, `render`, `encode`, `shutdown`. The queue is serial; a render job keeps its own frames in flight. Client and daemon come from one build, so the protocol promises nothing across versions.
- **Cache root:** `$PALLADION_CACHE_DIR`, else `.palladion-cache/` at the project root (already ignored), with `frames/`, `typeset/`, `pipelines/` and `luts/` beneath it.
- **Command line:** a scene script ends in `palladion.run(scene)`, which reads the standard flags (`--build`, `--lint`, `--sheet`, `--dump`, `--render`, `--encode`, `--all`, `--preset`, `--out`, `--no-cache`). The native `palladion` binary does everything that starts from a `.pldn`, with no Python: `render`, `lint`, `sheet`, `dump`, `keys`, `frame`, `encode`, `blobs` (every blob reference a package names, with its role, for `C6`'s closure export), `daemon start|stop|status`.
- **Render-key query** (interface ledger, consumer `C6`): `palladion keys <package> --preset <name> [--size WxH] --frames <file>` prints `{"render_epoch", "preset_key", "frames": [{"frame": <descriptor>, "frame_key", "render_key"}]}` with keys as 64 hex digits, and renders nothing. A **frame descriptor** is `{"v": 1, "frame": <index on the package's frame grid>}`; fields are added, never changed. `palladion frame <package> --preset <name> [--size WxH] --frame <descriptor> --png <path>` renders one such frame for conditioning.
- **Review artifacts:** a contact sheet of twelve cells by default, and a layout dump `palladion.layout/0` (per timestamp: entity, `NodeId`, `file:line`, bounds, declared visibility, order, opacity). `C8` publishes the schema that replaces version 0.
- **Lint in this child:** the diagnostics of the build stages, plus one swept check, `OFF_FRAME`, to prove the path from `EvaluatedScene` to a finding with `file:line`.

### FD15. Tolerances registered before any run

| Comparison | Tolerance |
|---|---|
| Metal (M1 Max) against Vulkan (L4), 8-bit display-encoded frames, 2D-only pixels and closed-form fixtures | every pixel within 1 code |
| The same, frames with Tier-1 content | at least 99.99% of pixels within 1 code; none beyond 8 codes; entity indices differ on at most 0.001% of pixels (`S3` section 8 measured 0.0008%, a largest difference of 8, and identical entity buffers) |
| Variants of one pass on one device | every pixel within 1 code; bit identity reported, not gated |
| Same host: replay from `.pldn` against the original run; shuffled frame order; 1, 2, 3 frames in flight; derived synchronisation against oracle mode; copy queue on against off | raw frames bit-identical, each run on an empty cache or with the frame cache off and with a counter showing every frame was rendered (`A4` asks for cold caches: a warm cache would return the first run's bytes without running the path under test) |
| Same host: cached against `--no-cache` | raw frames bit-identical, the cached run served from a warm cache |
| Tier-0 GPU resolve against its CPU mirror | colour within 1 code; `b_s` and entity indices identical |
| Tier 0 against the exact-area reference on `S1`'s fixtures, 1080p and 4K, four frames each | `F-abut-white`: zero bleed (every pixel of the eroded interior of the union equals the reference in the background channel) and PSNR at least 48 dB; `F-abut-color` and `F-axis`: PSNR at least 48 dB (their interior differences are ordinary antialiasing where colours meet, not conflation, `S1` section 3); `F-coverage`: per-pixel coverage error at most 0.12 and RMS over edge pixels at most 0.025 (`A3`) |
| The fixture's 2D layer against the exact-area reference | PSNR at least 48 dB |
| Closed-form fixtures ported from `S3` (`f12`, `tm-mean`, the swap pairs in both readings), their expectations computed from root `I4` at 744cf5c: `swap-steps-a`/`-b` stay 0.50 and 1.00, because steps average light; `swap-pixel-a`/`-b` become codes 128 and 255 | no pixel more than 1 code from the CPU expectation; entity indices equal the frontmost layer's |
| The composite recomputed in `float64` from the GPU's own intermediate buffers | no pixel more than 1 code |
| GPU view transform against OpenColorIO's CPU processor, AgX and ACES 2.1, on a registered patch and ramp set | within 1 code at 8 bits |
| A white overlay at half opacity, sRGB output | code 128 ± 1 over a black background and over an unlit black Tier-1 surface alike (`FD9`) |
| `ExprIR` derivative against finite differences | within `1e-6 · max(1, abs(d))` at the registered sample points, away from discontinuities |
| `ExprIR` on the GPU against the CPU evaluator | `S5`'s registered tolerance, unchanged, on its 20 expressions, for both evaluators on both backends |
| Slug coverage against its CPU oracle | mean absolute coverage error at most 0.01 |
| Decode-and-compare | on the hand-off sequence of `FD12`, in the encoder's planes: every plane of every decoded frame at least 35 dB from its source and nearer its own source than any other frame's. On scenes, which contain holds and slow changes: frame count and timestamps exact, every plane at least 35 dB. The lossless path bit-for-bit |
| Equation layout, holdout: seed `20261209`, `S2`'s second-registration population and procedure, excluding the 200 strings already drawn | at least 90% of 200 within 5% in ink width and height and 0.15 em in substring position |
| Typesetting coverage on the public corpus (12,093 strings) | at least 95% compile (`S2`'s bar; it measured 97.4%, and the rate is reported against that); zero panics, hangs or crashes; zero on `S2`'s 100 malformed strings with the hardening in |

### FD16. Provisional spike measurements this child repeats

`P1-D5` makes a Mac-only measurement provisional. Apple timings cannot be repeated on the L4 by nature; they are retaken on the mini, the quiet Mac, with production code where this child has it. Linux figures move with the driver and are retaken on the L4 once its driver is settled. Rows marked new are foundation measurements under `P1-D8`, not repeats.

| Spike measurement | Provisional because | Repeated where, with what |
|---|---|---|
| `S1`: margins of hybrid-64 against the all-mask and analytic modes, and wide-tile width, on 4K `W-illus` | Mac figures from a shared M1 Max (the mini's were taken at load 46) | `W-illus` needs layers and filters, which are `C2`'s, so production code cannot repeat it in this child. `K5` reruns `S1`'s own binaries on the mini at low load; the repeat on production code is `C2`'s, reported to the Phase 1 composite's session |
| `S1`: the same margins on the L4, 64-px and 8-px tiles | final on driver 580; the driver changes | L4: `S1`'s own binaries rerun once the driver settles |
| New: `W-math` through production Tier 0, per mode and tile width | — | mini and L4 (`K5.b`) |
| `S3` F2: derived barriers (−6 to −9% GPU on the M1 Max) and frames in flight (+5 to +19%) on Apple | Mac only | mini: `W-3d` replayed through production Tier 1, oracle mode against derived, 1 against 3 in flight |
| `S3` F3, F4: `tile` against the gated A-buffer on Apple; resolve in tile memory, time and device memory | Mac only | mini: the two variants of `tier1.transparency` on `W-3d` and `f12` |
| `S3` F5a: zero-copy on Apple saves CPU time and latency, not frame rate | Mac only | mini: hardware sink against readback sink, CPU time per frame and frame rate |
| `S3` F9, F5b: the composed stack and zero-copy NVENC on the L4 | final on driver 580; retaken because the driver moves | L4: fixture and `W-3d` end to end, 1 and 3 in flight |
| `S5`: Metal edit latency and frame cost on the M1 Max under load | M1 Max loaded; the mini's figures are the clean ones | mini and L4: both evaluators through `K8`'s kernels |
| `S2`: latency per unseen equation | none (measured on both) | reported again through the production library, not a repeat owed |
| `S5`: core-WebGPU validity through `wgpu` only | Phase 5's question | not repeated here |

### Empirical unknowns

| Unknown | Resolved by |
|---|---|
| Whether a Metal tile pass holds bit identity under derived synchronisation with frames in flight (`S3` never built it) | `K2` (seam and a test variant), `K6` (the transparency variant) |
| Whether the Python FlatBuffers emitter keeps the builder's share of the edit loop small on a `W-math`-sized scene | `K1` measures; packing arrays as resources is the first lever, a small C accelerator the second |
| Whether a lookup table reaches one code against OpenColorIO's CPU processor for AgX and ACES 2.1 | `K6`; if not, `C4` inherits the gap with the measured error |
| Whether wide-tile width changes any output bit | `K5` |
| Whether the emitter reaches 90% against Manim's output (88.0% in `S2`) | `K3`; a shortfall is parent impact with the failing classes |
| What the 615 driver line changes | the Phase 1 composite's session reports the outcome; only the Vulkan backend may change |

---

## Children

Every child inherits root `I1`–`I6`, `P1-D1`–`P1-D8`, the parent's `C1` section and the `FD` sections named in its entry. Each reports throughput where it renders (`P1-D8`). A child's acceptance is a set of gates (`K2.a`, …) so that edges can name the gate another child waits for; the child's execution file slices its gates into milestones. Each gate lands on `main` when it passes (`FD2`). In an Edges line, `blocked-by` and "after" say what a child or gate needs on trunk before it starts; "lands after" says what it needs before it can land, when it may start earlier.

### K0: Skeleton and gates — `direct`

- **Purpose:** Everything another child needs before its first line of code: the directory skeleton, the build presets, the shared dependency prefix, remote builds on the L4, the gate, and the landing protocol. It lands first and small, because every other child is blocked on it and nothing else can be checked without it.
- **Acceptance:**
  - `tools/bootstrap` publishes an install under `$PALLADION_DEPS` on macOS arm64 and on Ubuntu 22.04 x86-64 from the lock (`deps.lock` and `deps.d/`), packages keyed by platform and recipe hash and the install by lock hash, each published by atomic rename (`FD1`); a second run does nothing; a changed lock rebuilds only the packages it changed and leaves the first install usable; nothing is written in the repository; the versions installed are printed; it lists what is installed with sizes and removes what no current worktree's lock names. On this Mac one install stays under 8 GB.
  - With the prefix in place, `cmake --preset release` and `cmake --preset sanitize` configure and build on both platforms a tree in which every directory of `FD2`'s ownership list exists with a stub target: a C++23 library and test in each `cpp/` directory, the Rust static library linked into a C++ test through its C header, and the Python packages importable with a `pytest` that passes.
  - `tools/on l4 <command>` and `tools/on mini <command>` sync the current worktree to the host (under `~/c1/<worktree name>/`) and run the command there with the prefix on its paths; two worktrees do not collide.
  - `tools/gate list`, `tools/gate run <job>… --host …` and `tools/gate run premerge` work from `ci/jobs.d/k0.toml`, which defines `build`, `build-sanitize`, `unit`, `unit-sanitize` and an `examples` job that walks `examples/SUPPORTED` and runs each scene's script with `--all` under the `preview` preset (the list is empty at this point), and the mechanism by which a job consumes another job's artifacts from a second host, which the `xbackend` members use; a failing job fails the run; logs land under a run directory outside the repository.
  - The workflow under `.github/workflows/` runs `premerge (linux)` on a hosted runner from the same job files. `tools/gate run premerge` drives the mini and the L4 over ssh and posts `premerge (mac)` and `premerge (l4)` as commit statuses on the exact head commit, and `premerge (cross)` gates the same commit on the jobs that consume across hosts. No self-hosted runner exists on either machine. Over `tools/on mini` a Metal device is created and a trivial pass runs and reads back, and likewise a Vulkan device over `tools/on l4`; what state the mini must be in for that is stated. Two sessions' runs on one host do not corrupt each other.
  - `tools/land <pull request>` lands only a head commit whose `premerge` checks are all green: it refuses a local `main` that is ahead of or diverged from `origin/main`, a head with a missing or failed check, or a head that lacks a commit of `main` touching anything outside `docs/`; it takes the lock of `FD2`, merges that exact commit with a merge commit, and leaves local `main` equal to `origin/main`. Two concurrent calls serialize, and of two candidates tested on one tip the second is refused until it has merged `main` and passed again. `K0` lands through its own pull request this way.
  - `.doperpowers/repo-facts.md` states the bootstrap, the build, the gate and the landing commands; `.gitignore` covers `.doperpowers/sde/`; `CLAUDE.md`'s layout section names the code directories.
- **Edges:** `blocked-by: —`; `blocks: K1–K9`, and `C6`'s CI job file.
- **Contracts:** owns `Y9`.
- **Design inheritance:** `FD1`, `FD2`.
- **Required:** required.
- **Status:** `in-flight` (dispatched 2026-12-07; extended the same day by the code-host ruling: the hosted workflow, commit statuses from the ssh-driven gate, `tools/land` over pull requests).

### K1: IR, evaluation and keys — `spec`

- **Purpose:** The closed IR and everything that turns it into a `FrameSnapshot` with a key: the first implementation of what becomes `X1`, `X3` and the record half of `X4`. It is CPU-only and has no dependency on the GPU or the daemon, so `C3` can dispatch as soon as it is on trunk.
- **Acceptance:**
  - **`K1.a` — schema, hash, container:** the schema of `FD4` with its conventions, including the `FrameSnapshot` section tables and the preset tables, so `K4`–`K8` code against them before evaluation exists; generated accessors, emitter and canonical hash; the `.pldn` container and the wire form; the Python core (`Expr` tracing with `__array_ufunc__` and an allowlisted `__array_function__`, nodes, properties, sequential and parallel groups with relative constraints, `NodeId`s by `FD5`, provenance, the `float()`/`bool()` guard on `Time` and `RuntimeInput` values); `pld-ir`. Tests: the round trip of `G2`; the reflection-driven sensitivity test (each semantic field changes the hash, each non-semantic field does not); frame rate in the package hash; a package with a callable or a URL cannot be written; the diagnostics registry with the four codes of `G2`; ids follow `FD5` exactly: an insertion elsewhere in the tree, a sibling of another type and a shift of every line number change no id; an earlier unkeyed sibling of the same type renumbers the later unkeyed ones and nothing else; a duplicate key is a build error.
  - **`K1.b` — `ExprIR` and binding times:** the operation table of `FD4` with its test that every operation has its four CPU rules; value, derivative and interval evaluators, with the f32 error bound; derivatives within `FD15` on `S5`'s 20 expressions and on each operation; intervals contain sampled values on random boxes, and the plot-break helper separates `tan x`, `1/x` and `floor x` at their discontinuities; binding-time validation driven by `baked_sink`, including a `Time × RuntimeInput` value in a baked sink; the closed-package test in which a `RuntimeInput` slider moves an `ExprIR` curve, run from a `.pldn` with no Python.
  - **`K1.c` — time, solve, tracks, bakes:** Flicks and the frame grid; the solve fixtures of `G2` (a conflicting cycle named, `GRID_INFEASIBLE` on a hard half-frame offset, whole frames in the odd-sum case, two runs equal) plus optimality against exhaustive search on small instances and invariance under input order; the track fixtures of `G2` (half-open boundaries, terminal hold, `from_current()`, `AMBIGUOUS_PREDECESSOR`, `PROPERTY_CONFLICT`), resolved on solved times, with one fixture in which a clip's preferred and solved boundaries differ and the predecessor follows the solved one; a baked spring whose bake is identical across runs and thread counts.
  - **`K1.d` — evaluation and keys:** `EvaluatedScene`, `FrameSnapshot` with section hashes, frame key, preset key, render epoch and render key by `FD6`. Tests: equal inputs give equal snapshot bytes in any frame order and from a fresh process; a hold gives equal keys; a beat shifted by whole frames keeps its key sequence; each semantic snapshot field changes the key; preset, epoch and device fingerprint each change the render key; a sampled-curve resource and a build-time-sampled function evaluate from the package alone.
  - Builder time for a `W-math`-sized scene (2,337 paths) is measured and reported.
- **Edges:** `blocked-by: K0`; `blocks: K2.c (K1.a), K4.b (K1.a), K5.b (K1.a), K6 (K1.a), K8 (K1.b), K9 (K1.d)`; parent: `C3` may dispatch when `K1` is on trunk.
- **Contracts:** owns `Y1`, `Y2`, `Y3`; owns the operation table of `Y7`.
- **Design inheritance:** `FD3`–`FD6`; root `I1` (escape rule), `I2`, `I3`.
- **Required:** required.
- **Status:** `not-dispatched (blocked-by K0)`.

### K2: GPU substrate — `spec`

- **Purpose:** The RHI and its two hand-written backends, the shader toolchain, and the three choices of root `I6` proven by test: declarations as the only synchronisation input, submission that never blocks, and the encoder hand-off. First implementation of what becomes `X6`. `S3` left the native-pass form of the declaration rule unbuilt; it is built here.
- **Acceptance:**
  - **`K2.a` — interface, toolchain, both backends:** the interface of `FD7`; Slang to SPIR-V and MSL in the build with layouts generated from reflection and the patch step; the Vulkan and Metal 4 backends pass a conformance battery (render and compute passes, copies, multisampled targets read per sample, storage buffers and textures, fragment-stage atomics, readback, the per-sample histogram of `S3`'s smoke test) with zero backend errors on the L4, on KosmicKrisp, on the M1 Max and on the mini; the battery's frames agree across backends within `FD15`; `S3`'s Metal rules re-checked on the pinned Slang.
  - **`K2.b` — synchronisation and submission:** a hazard battery covering each writer-and-reader pairing across render, compute and copy, including storage textures and a vertex buffer written by a compute pass and drawn by a later render pass, bit-identical between derived synchronisation and oracle mode; instrumentation shows stage-precise barriers only, and none where there is no hazard; setting an undeclared group or drawing from an undeclared buffer fails; `submit` returns before a long job completes; 1, 2 and 3 frames in flight give identical frames; timestamps are read per completed serial with zero errors while timing is on; on the L4 readback through the copy queue is identical, and a dropped cross-queue wait is caught by the identity test; upload staging buffers are pooled.
  - **`K2.c` — variants, native seam, hand-off, resources:** the variant registry and preset resolution of `FD8`, with the resolved ids in the preset key (the canonical hash of the resolved preset table, generated at `K1.a`); a Metal 4 tile-memory test variant of a battery pass, declared through `beginNativePass`, running under derived synchronisation with 3 frames in flight, bit-identical to its own oracle-mode run and within one code of the shared variant; the hand-off primitives of `FD12` exercised against a test consumer on each platform, with negative controls, run under a deliberately delayed GPU workload, that the test catches; texture views, mips, arrays, cubes, comparison samplers, depth bias, array bindings, and a pipeline cache; the SPIRV-Cross route passes the battery on Metal; each device's capability manifest (the features Tier 1 requires and the standard 4× sample positions) is checked at device creation and recorded.
  - Battery GPU times are reported per host.
- **Edges:** `blocked-by: K0`; `K2.a` lands after `K4.a` (the comparator its `xbackend` member uses); `K2.c` after `K1.a` (preset tables and their hash); `blocks: K5.b (K2.a), K6 (K2.a; K6.b needs K2.c), K7 (K2.b, K2.c), K8 (K2.a; lands after K2.c)`.
- **Contracts:** owns `Y4`.
- **Design inheritance:** `FD7`, `FD8`, `FD12` (the RHI side); root `I6`; `S3` sections 4, 6 and F2, F9.
- **Required:** required.
- **Status:** `not-dispatched (blocked-by K0)`.

### K3: Typesetting library and daemon — `spec`

- **Purpose:** The Rust typesetting library that the daemon links, and the daemon's own shell: identity, crash-only lifecycle, protocol and client. Equations and laid-out boxes are what the fixture's 2D content is made of, and the daemon is what keeps the GPU and the typesetter warm between edits.
- **Acceptance:**
  - **`K3.a` — library:** the emitter, provenance, output and layout of `FD13` behind the C interface; coverage and hardening within `FD15` on the corpora copied from `spike/s2` (`public.jsonl`, `malformed.jsonl`), as the `typeset-corpus` job; provenance complete on `S2`'s 20 `amsmath` equations (321 items, 75 synthesized) and byte-identical across processes; flex and grid layouts with typeset leaves reproduce `S2` section 8's two cases and report first baselines; latency per unseen equation reported on the Mac and the L4.
  - **`K3.b` — layout bar:** the holdout of `FD15` against Manim's own output, run on this Mac where the owner's Tex cache lives (it never enters the repository); the registered sample of `S2`'s second registration and the LuaLaTeX figures reported beside it.
  - **`K3.c` — daemon shell:** `palladiond` with the identity and crash-only rules of `FD14`; the framed protocol with every message verified; a serial job queue with a job-registration interface that `K9` extends; the `measure` job answering from the library, cached by content; the Python client (spawn, handshake, deadline, kill and restart); tests: a daemon of another build is refused; with two clients that carry different roots and a long first job, the second waits, is served from its own roots, and neither kills the other; two clients that find the daemon dead start exactly one; a kill at a random instant during a job loses no cache entry and the next job is served; a test-only hanging job ends with the daemon restarted and the next job served; malformed frames are rejected without a crash.
- **Edges:** `blocked-by: K0`; `blocks: K6.b (K3.a, glyph outlines), K9 (K3.c)`.
- **Contracts:** owns `Y6`, `Y8`.
- **Design inheritance:** `FD3`, `FD13`, `FD14`; root `I5` (typesetting, provenance); `S2`.
- **Required:** required. If `K3.b` falls short of 90%, the shortfall goes to the Phase 1 composite's session as parent impact with the failing classes, and `K3` closes on its other gates.
- **Status:** `not-dispatched (blocked-by K0)`.

### K4: Reference harness — `direct`

- **Purpose:** The tooling of `G5`, built apart from the code it judges so that render children verify independently, and early, because `K5` needs it for its first milestone.
- **Acceptance:**
  - **`K4.a`:** an exact-area 2D reference (sampling-free trapezoid decomposition, a port of `S1`'s `exact_render`, compositing in sRGB-encoded values) with a self-test on exact-area fixtures; a comparison library and command (`pld-compare`): PSNR, largest code difference, coverage error and its RMS over edge pixels, bleed over an eroded interior, ΔE2000, counts of pixels beyond a threshold, entity-buffer difference, and the decode-and-compare measures of `FD15`; the OpenColorIO CPU comparison, which evaluates a configuration's view on a registered patch and ramp set and compares codes; generators for `S1`'s `F-abut-white`, `F-abut-color`, `F-axis` and `F-coverage`.
  - **`K4.b`:** a closed-form fixture runner whose fixtures are a hand-built `FrameSnapshot`, a preset and an expectation computed on the CPU in `float64`, with a registry other children add to, and JSON results; the CPU expectations of `S3`'s `f12`, `tm-mean` and both swap pairs as its first entries, computed from root `I4`'s resolve as `FD10` states it and not copied from `S3`'s table (`FD15`).
  - The harness links none of `cpp/render/`, `cpp/curve/` or the strip code.
- **Edges:** `blocked-by: K0`; `K4.b` after `K1.a`; `blocks: K5.a (K4.a), K6 (K4.b), K9`.
- **Contracts:** consumes `Y3`.
- **Design inheritance:** root `I4` (reference strategy); `S1` section 3; `FD15`.
- **Required:** required.
- **Status:** `not-dispatched (blocked-by K0)`.

### K5: Tier 0 — `spec`

- **Purpose:** The minimal 2D rasterizer every 2D pixel of Phase 1 goes through, with the output the per-sample composite needs. `C2` builds illustration on it.
- **Acceptance:**
  - **`K5.a` — CPU:** `cpp/curve/` with paths, flattening within 0.1 px and stroke expansion (caps and joins); the hybrid-64 strip builder; the CPU mirror of the resolve; against `K4`'s reference on the four `S1` fixtures within `FD15`; strip buffers identical between the AVX2 build on the L4 and the NEON build on the Mac, and across 1, 8 and 28 threads; the pattern generator takes the 3D sample positions as input.
  - **`K5.b` — GPU:** the resolve through the RHI on both backends within `FD15` of the mirror, zero backend errors; the output of `Y5` from the overlay section of a `FrameSnapshot`; the answer to whether wide-tile width changes any bit; `W-math` replayed through production Tier 0 (a PDL importer under `perf/tools/pdl/`) with CPU strip time, GPU time and pipelined rate reported on the L4 and the mini, per mode and tile width (`FD16`).
- **Edges:** `blocked-by: K0, K4.a`; `K5.b` after `K1.a`, `K2.a`; `blocks: K6, K9`.
- **Contracts:** owns `Y5`; consumes `Y3`, `Y4`.
- **Design inheritance:** `FD9`; root `I4` (Tier 0); `S1`.
- **Required:** required.
- **Status:** `not-dispatched (blocked-by K0, K4.a)`.

### K6: Tier 1 and the frame pipeline — `spec`

- **Purpose:** The minimal 3D pass, the first two variants of a pass, and everything between rendered layers and an output frame, thin: the seam `C4` and `C5` both build on.
- **Acceptance:**
  - **`K6.a` — the shared path on both backends:** opaque forward, the per-pixel A-buffer with the fused compute resolve (registered as the variant `abuf_px_cs` at `K6.b`, once `K2.c`'s registry is on trunk), the 3D resolve with the unresolved-sample store, the composite of `FD10` over Tier 0's output (runs, the encoded overlay composite, both identities), with the half-opacity fixture of `FD15` over the background and over a Tier-1 surface; `f12`, `tm-mean` and the swap pairs pass through `K4.b`'s runner on both backends within `FD15`; the composite recomputed in `float64` from the GPU's intermediates; a node pool too small for the frame ends in an exact result or an error, never a truncated frame; a grey card of 18% under a known illuminance at a known EV lands on its expected code within 1; frames agree across backends within `FD15`.
  - **`K6.b` — the tile variant, text, colour, entity ids:** both variants registered and chosen by the preset; `tile` on the native seam under derived synchronisation with 3 frames in flight, passing the same fixtures and within one code of `abuf_px_cs` on the same Mac; the Slug card from typeset outlines within `FD15` of its CPU oracle; the view transform within `FD15` of OpenColorIO's CPU processor, with both half-opacity fixtures of `FD15`; the entity-id buffer of `FD5` from both passes, identical between variants; `W-3d` replayed through production Tier 1 (an importer under `perf/tools/w3d/`) with the measurements of `FD16` on the L4 and the mini.
- **Edges:** `blocked-by: K1.a, K2.a, K4.b, K5.b`; `K6.b` after `K2.c`, `K3.a`; `blocks: K9`.
- **Contracts:** owns `Y10`; registers variants under `Y4`; consumes `Y3`, `Y5`, `Y6`.
- **Design inheritance:** `FD8`, `FD10`; root `I4`; `S3` sections 3, 7 and F1, F3, F4.
- **Required:** required.
- **Status:** `not-dispatched (blocked-by K1.a, K2.a, K4.b, K5.b)`.

### K7: Media — `direct`

- **Purpose:** The path from the final render target to an encoded file on both platforms, zero-copy for hardware encoders and by readback for software ones, with the check that makes a silent hand-off fault loud.
- **Acceptance:**
  - `FrameSink` with the hardware sinks of `FD12` (VideoToolbox on macOS, NVENC through CUDA on Linux, each fed by a GPU conversion into its 4:2:0 layout), the readback sink into FFV1, and the raw-frame sink; a counter shows no frame bytes cross to the CPU on the hardware path.
  - HEVC in MP4 that `ffprobe` reads with the right frame count, rate and tags; the lossless path decodes to the raw frames bit for bit.
  - The `encode-check` job of `FD12` passes on the M1 Max, the mini and the L4 with one and three frames in flight, and catches every negative control of `FD12`.
  - Encode and end-to-end throughput, and CPU time per frame on the hardware and readback paths, reported on the L4 and the mini (`FD16`).
- **Edges:** `blocked-by: K2.b, K2.c, K4.a` (the decode-and-compare measures); `blocks: K9.c`.
- **Contracts:** owns `Y11`; consumes `Y4`.
- **Design inheritance:** `FD12`; root `I5` (media); `S3` F5.
- **Required:** required.
- **Status:** `not-dispatched (blocked-by K2.b, K2.c)`.

### K8: Expression kernels — `direct`

- **Purpose:** The two ways an `ExprIR` expression reaches the GPU, as `S5` selected them, behind the preset's evaluator field.
- **Acceptance:**
  - The tape compiler with loop instructions and the fixed interpreter kernel; direct SPIR-V and MSL emitters with hoisted constants and pipelines keyed by structure; the compute pre-pass writing position, derivatives and normal into vertex buffers (`Y7`); the lowering table of `FD4` with the joined test against `K1`'s operation table.
  - Both evaluators on both backends within `S5`'s registered tolerance on its 20 expressions; a 200-term epicycle curve expressed as a loop compiles and matches; a surface drawn from the pre-pass's buffers under derived synchronisation is bit-identical to oracle mode.
  - The evaluator comes from the resolved preset and enters the preset key; while kernels are still compiling, a `kernel`-preset render waits and never substitutes the interpreter; a constant-only edit compiles nothing.
  - A non-finite derivative normal is replaced by a flagged fallback rather than written as NaN.
  - Edit latency (a never-seen edit to its first dispatch, warm) and frame cost per 2²⁰ samples reported for both evaluators on the L4 and the mini (`FD16`).
- **Edges:** `blocked-by: K1.b, K2.a`; lands after `K2.c` (preset resolution); `blocks: K9.b`.
- **Contracts:** owns the tape format, the pre-pass ABI and the lowering table of `Y7`; consumes `Y3`, `Y4`.
- **Design inheritance:** `FD4` (operation table), `FD11`; `S5`.
- **Required:** required.
- **Status:** `not-dispatched (blocked-by K1.b, K2.a)`.

### K9: Integration — the fixture through every seam — `spec`

- **Purpose:** Integration is work with an owner. This child joins the others into the path an agent actually uses, writes the fixture and the first examples, and produces the evidence for `G4`, `G6` and `G7`.
- **Acceptance:**
  - **`K9.a` — walking skeleton, 2D only:** the `RenderDelegate` interface with its Tier-0 half; the daemon's `build`, `sheet`, `render` and `keys` jobs, raw frames leaving by readback; `palladion.run` and the native `palladion` binary; a scene with one equation and one shape goes from `python3` through the daemon to a contact sheet and raw frames on both backends, and replays from its `.pldn` bit-identically in an environment with no Python, with a counter showing that rendering made no call into the typesetting library (`FD3`).
  - **`K9.b` — the fixture:** the delegate's Tier-1 half; the `lint` and `dump` jobs; the SDK vocabulary the fixture needs and no more (`MathTex`, `Text`, flex and grid containers, axes with a plotted `ExprIR` function and a build-time-sampled function, narration cues from the scene's lock directory, a spring follower, a parametric surface with a material, an in-world text card, a screen label); `examples/foundation_seams/` on both backends with every element of `G4`: zero lint errors, with a seeded off-frame element reported at its `file:line`; contact sheet; layout dump; entity ids that map known pixels to their nodes and source lines; the reference harness passing on its frames (`G5`); both expression evaluators by preset; the two builds of `FD3` as `C6` will drive them: with the lock directory absent the build writes the manifest naming the speech request and stops, reporting it unbound, and with it present the build uses only `trust: cue` words; `palladion blobs` on the package lists exactly the blobs it names, the narration audio among them. The speech asset is `C6`'s fixture (`python/palladion_materializer/fixtures/s4-narration/`: lock directory `riemann.lock/`, manifest `riemann.requests.json`, asset `narr/seg1`, 56.5 s, 167 words with provider timestamps), read through `palladion_materializer.formats`, whose `check_speech_drift` the SDK calls. `C6` fixes that a scene's id is its script's stem, a lowercase id segment, with the lock directory `<stem>.lock/` beside the script; the fixture's script name is settled against that in `K9`'s execution file, and `G4`'s command follows it. The fixture's blobs are not in git: the hosts that build it have them in their blob stores first, and no job on a hosted runner depends on them.
  - **`K9.c` — keys, encode, examples, measurements:** the frame cache by render key with the properties of `G6` (cached against `--no-cache`, a hold rendered once, a beat shifted by whole frames served from a warm cache); the `encode` and `frame` jobs; the fixture's MP4 through the hardware sink on both platforms and through the readback sink; the `replay` job (every same-host row of `FD15`) and this child's member of `xbackend`, over `examples/SUPPORTED`, to which it adds three scenes: `foundation_seams`; a 2D scene that re-authors a fragment of the owner's `precalc-unit-circle` chapter, the first `A1` topic, chosen to fit this child's vocabulary, so its look is judged beside the owner's Manim render of the same brief (the chapter's source and renders are read from `~/.local/share/palladion-manim-ref/precalc-unit-circle/` and never copied into the repository; the re-authored scene is new code); and a 3D-forward scene of an animated `ExprIR` surface; edit-loop time by phase (builder, protocol, build stages, lint, twelve cells, write), warm, with and without an `ExprIR` edit, on the M1 Max, the mini and the L4; three clips of about eight seconds at 1080p60 from each backend.
- **Edges:** `blocked-by: K1.d, K3.c, K5.b`; `K9.b` after `K6.b`, `K8`, and `external: C6 M1 on trunk` (the speech fixture and `palladion_materializer.formats`; a provisional lock directory stands in until then); `K9.c` after `K7`; `blocks: C6 M4 (external)`.
- **Contracts:** consumes `Y1`–`Y11`; extends `Y8` with jobs.
- **Design inheritance:** `FD3`, `FD5`, `FD6`, `FD14`; root `I1` (timing idiom, no `play`-shaped sugar), `I3`, `I5`.
- **Required:** required.
- **Status:** `not-dispatched (blocked-by K1.d, K3.c, K5.b)`.

## Cross-Child Contracts

A contract's owner lands its shape at the gate named; a consumer that needs a change asks this document's writer. Those marked † are also consumed by Phase 1 siblings and are entered in the interface ledger.

- **`Y1` † — schema, container, hashes, ids** (`FD4`, `FD5`). Owner `K1`, at `K1.a`. Binds every child.
- **`Y2` † — diagnostics registry** (`FD5`). Owner `K1`, at `K1.a`; each child adds its codes in its own file.
- **`Y3` † — `FrameSnapshot`, keys, delegate purity** (`FD6`). Owner `K1`: the section tables at `K1.a`, evaluation and keys at `K1.d`. Consumers `K4`–`K9`.
- **`Y4` † — RHI, variants and the preset record** (`FD7`, `FD8`). Owner `K2`: the interface at `K2.a`, synchronisation and submission at `K2.b`, variants, native seam and hand-off primitives at `K2.c`. `K6` and `K8` register variants and evaluators. The preset tables are schema (`K1.a`), their resolution is `K2`'s.
- **`Y5` † — Tier-0 output** (`FD9`). Owner `K5`, at `K5.b`. Consumer `K6`.
- **`Y6` — typesetting C interface and outline arrays** (`FD13`). Owner `K3`, at `K3.a`. The library returns plain path arrays in em units; `K9`'s build job turns them into package resources, and `K6` reads those.
- **`Y7` † — operation table, lowering table, tape and kernel ABI** (`FD4`, `FD11`). The operation table is `K1`'s (`K1.b`); the lowering table, the tape format and the pre-pass ABI are `K8`'s.
- **`Y8` † — daemon protocol and job registration** (`FD14`). Owner `K3`, at `K3.c`. `K9` adds jobs; `K3` owns the Python client.
- **`Y9` † — gate job names, landing protocol, dependency prefix, path ownership** (`FD1`, `FD2`). Owner `K0`.
- **`Y10` † — the 3D pass's buffers for the composite** (`FD10`: resolved `(O3, W3)` and `S3`, the unresolved-sample store and its index, entity index, depth). Owner `K6`, at `K6.a`. `C4` and `C5` take it over through the interface ledger.
- **`Y11` † — `FrameSink` and the hand-off contract** (`FD12`). Owner `K7`; the RHI primitives are `K2.c`'s. Consumer `K9`.

## Ordering & Dependency Map

```
K0 ─┬─► K1 (a → b → c → d) ───────────────┬──────────────► K9.a ─► K9.b ─► K9.c
    ├─► K2 (a → b → c) ─┬─► K5.b ─► K6.a ─► K6.b ──────────┘         ▲       ▲
    │                   ├─► K8 (needs K1.b) ─────────────────────────┘       │
    │                   └─► K7 (needs K2.b, K2.c) ───────────────────────────┘
    ├─► K3 (a → c; b beside) ─────────────► K6.b (outlines), K9.a
    └─► K4.a ─► K5.a        K4.b (needs K1.a) ─► K6.a
C6 M1 (external) ─► K9.b
```

- **Not drawn:** `K2.a` and `K7` wait for `K4.a`'s comparator; `K2.c` waits for `K1.a`'s preset tables; `K8` lands after `K2.c`.
- **Concurrency follows the machines, not the graph.** At most four executors run at once, and at most two of them build on the Mac continuously. Wave 1 is `K1` (on the L4), `K2` (the Mac for Metal, the L4 for Vulkan), `K3` (Linux on the L4, macOS at its gates) and `K4` (on the L4); `K5` takes `K4`'s slot. Wave 2 is `K6`, `K7` and `K8` as their gates open. `K9` runs last, its skeleton starting as soon as `K1.d`, `K3.c` and `K5.b` are on trunk.
- **`K1.a` and `K2.a` go first within their children** because six other children code against the tables and the interface they land.
- **Recomposition** belongs to this document's writer: the gates of Parent-Level Acceptance on both machines, the rows of `FD16`, the integration review, the lineage check of each child against this document's revisions, and the clips for `G7`.

## Verification

- **This composite:** self-review, then one buildability review by `doperpowers:adversarial-reviewer` scoped to binding commitments, cross-child contracts, gate seams and invalid intermediate states; surviving findings folded in one commit.
- **Children:** each milestone is reviewed before a consumer builds on it (`doperpowers:subagent-driven-execution`). Each child's branch ends with `doperpowers:review-code` at `high` (`K0` at `medium`) over its base to its head, limited to the paths it owns, since a branch that lands by milestones has merged `main` many times. The parent's "whole-branch review at `high` for `C1`" is met child by child and by the integration review below.
- **Recomposition:** an integration review at `high` scoped to the contracts `Y1`–`Y11` and the code on both sides of each, because unrelated work (`C6`) lands on `main` in between and a single range cannot isolate `C1`; then Parent-Level Acceptance on both machines.

## Risks & Mitigations

| Risk | Mitigation |
|---|---|
| The Metal tile pass does not hold under derived synchronisation or with frames in flight | `K2.c` proves the declaration form on a small tile-memory variant before `K6.b` ports the transparency pass onto it; `abuf_px_cs` is second in every Metal preset's list, so the fixture never depends on `tile` |
| Ten children collide on shared files or on trunk | path ownership, per-child job and diagnostic files, `tools/land` under one lock, stub build files from `K0` (`FD2`) |
| This Mac stalls under several builds | one dependency prefix and shared compiler cache; Linux and CPU work on the L4; the concurrency cap above |
| Four executors' `premerge` runs queue on the mini and the L4 | packages cached by recipe hash and a compiler cache; a run is asked for at a gate, not per push; `K0` settles whether runs on one host queue or overlap; if the queue hurts, the Phase 1 composite's session is told |
| Metal started from an ssh session fails on the mini (no console session) | `K0` proves a Metal pass over `tools/on mini` before it lands and states the state the mini must be in; the gate reports that state when it is missing |
| Something private is published through a commit, a log or an artifact | `FD2`'s rule on what may appear; owner material is read where it lies and measured locally, with only numbers committed (`K3.b`) |
| The L4's prepaid balance runs out mid-child | told to the Phase 1 composite's session, never paused from here; its jobs are owed as `FD2` says |
| The L4 is down or its driver changes mid-child | KosmicKrisp pre-flight lets a milestone land with the L4 run owed; layout tracking and descriptors are backend-internal; `FD16`'s Linux rows are retaken after the driver settles |
| A consumer codes against a contract that then moves | `K1.a` and `K2.a` land the shapes before consumers start; a change after that goes through this document's writer to every consumer |
| An integration fault appears only in `K9` | fixtures are hand-built snapshots from `K4.b` onward, so `K5`, `K6` and `K8` already meet the snapshot; `K9.a` starts as a skeleton before `K6` and `K7` close |
| The layout bar is missed | `K3.b` is its own gate and reports the failing classes as parent impact without holding the rest of `C1` |
| A silent synchronisation fault ships | identity against oracle mode is a standing gate for every path that leaves it, and `encode-check` carries negative controls |

## Deferred / Out of Scope

- **Deferred to the Phase 1 sibling the parent names:** gradients, layers, filters, clips, SVG and image layers (`C2`); the authoring vocabulary beyond the fixture, the Manim-parity theme and animation set, the full `float()`/`bool()` matrix (`C3`); output transforms beyond sRGB, the video convention, motion blur in scenes (`C4`); OpenPBR, lights, image-based lighting, shadows, depth of field, glTF, the composite inside the tile pass, layer caps and `PEEL_CAP_EXCEEDED` (`C5`); chunks, closed GOPs, other codecs, the bounded frame cache, narration mux, captions, `--frame-range` workers (`C7`); lint breadth and the published layout-dump schema (`C8`); the full reference suite, fuzzing, the CPU Vulkan executor (`C9`); the performance record and tracking (`C11`).
- **Out of scope:** a WebGPU backend or WGSL output (Phase 5); Vulkan Video; DirectX; a preview window; sandboxing of any kind (root).

## Tracking Map

> **Approved baseline commit:** `485c999`, read and approved by the Phase 1 composite's session on 2026-12-07. The section's split was pre-authorised by the parent; the owner gates nothing here.

| Child | Grain | Base SHA | Artifact | Status | Notes |
|---|---|---|---|---|---|
| `K0` | `direct` | `0686495` | this document, `K0`; branch `c1/k0-skeleton`; report `docs/doperpowers/ledgers/2026-12-05-p1-c1-k0-report.md` | in-flight | L4 back 2026-12-07 on driver 615.71.10; scope extended by the code-host ruling (hosted workflow, statuses from the ssh-driven gate, `tools/land` over pull requests) |
| `K1` | `spec` | — | `docs/doperpowers/plans/2026-12-05-p1-c1-k1-ir-eval.md` | not-dispatched | — |
| `K2` | `spec` | — | `docs/doperpowers/plans/2026-12-05-p1-c1-k2-gpu-substrate.md` | not-dispatched | — |
| `K3` | `spec` | — | `docs/doperpowers/plans/2026-12-05-p1-c1-k3-typeset-daemon.md` | not-dispatched | — |
| `K4` | `direct` | — | this document, `K4` | not-dispatched | — |
| `K5` | `spec` | — | `docs/doperpowers/plans/2026-12-05-p1-c1-k5-tier0.md` | not-dispatched | — |
| `K6` | `spec` | — | `docs/doperpowers/plans/2026-12-05-p1-c1-k6-tier1-frame.md` | not-dispatched | — |
| `K7` | `direct` | — | this document, `K7` | not-dispatched | — |
| `K8` | `direct` | — | this document, `K8` | not-dispatched | — |
| `K9` | `spec` | — | `docs/doperpowers/plans/2026-12-05-p1-c1-k9-integration.md` | not-dispatched | — |

## Outcomes & Retrospective

Pending — written after Recomposition verifies Parent-Level Acceptance.
