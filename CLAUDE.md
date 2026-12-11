# Palladion

Automated AI-studio 2D/3D/math/generative-media animation engine: agents write declarative Python, and the engine renders narrated video mixing 3Blue1Brown-class mathematics, Kurzgesagt-class 2D illustration, Blender-class 3D, and conditioned AI video/image cuts. Priorities, in order: rendering speed (measured and pushed, with no pass/fail number), visual richness, visual correctness. Standing root specification: `docs/doperpowers/specs/2026-12-05-palladion-design.md`.

## Layout

- `docs/doperpowers/specs/` — composite living specs (root 5-phase architecture and active phase cuts).
- `docs/doperpowers/plans/` — standalone execution plans for leaf children of composite specs.
- `docs/doperpowers/ledgers/` — execution ledgers and spike findings.
- `cpp/` — the engine in C++23: `ir/`, `eval/` (IR, evaluation, keys), `curve/` (2D geometry), `rhi/` (RHI with Vulkan and Metal 4 backends), `render/{tier0,tier1,frame,expr,delegate}/`, `media/`, `daemon/{core,ipc,jobs,lint,cli}/`. Each directory builds a library and its tests.
- `rust/palladion_typeset/` — the typesetting and layout library the daemon links. `shaders/` — single-source Slang. `tools/shaders/` — the shader toolchain.
- `python/palladion/` — the authoring SDK; `python/palladion_materializer/` — the materializer (its own package and tests).
- `tests/reference/` — the reference harness; `tests/deps/`, `tests/gpu/` — probes of the dependency install and the GPU. `examples/` — real scenes (`examples/SUPPORTED` is what the gate runs). `perf/` — workloads and the performance record.
- `tools/` — `bootstrap`, `env`, `on`, `gate`, `land` (commands in `.doperpowers/repo-facts.md`); `cmake/`, `CMakePresets.json`, `deps.lock`, `ci/` — the build, the dependency lock, the gate's hosts and job files. Path ownership between children is in the C1 composite's `FD2`.

## Traps

- The repository is public: no session approves a fork's workflow run (the fork controls its own copy of the workflow), and nothing posted or uploaded names the owner's machines beyond the aliases `mini`, `palladion-l4`, `l40s` and `palladion-cpu`.
- The owner's videos are public, so what is derived from them (their Manim scripts and strings, scene and series names, counts over them, captures) may be committed and gets no guarding (owner's ruling, 2026-12-10: "these are all public videos anyway. don't put too much effort into guarding Manim scripts going public"); the reference set itself (`~/.local/share/palladion-manim-ref/`) is not copied into the repository. Licences constrain no choice for now (owner's ruling, 2026-12-07): third-party code, fonts and data are chosen on engineering merit, a vendored or ported work keeps its licence text beside it, and a case that is unclear goes to the owner.
- The MacBook (not the mini) drives the owner's display: a GPU program runs on it only through `tools/env`, under the load guard that file sets (start below a one-minute load of 30, stop above 60; `.doperpowers/repo-facts.md`), and anything that can hang the GPU runs on the mini. A reviewer's test run is GPU work like any other.
- Every machine, the MacBook included, is shared by many sessions at once: stop a process only by its pid or task id, and delete only under a path that names your own checkout or directory. A pattern on a command name (`pkill -f "sleep 7200"`, `rm -rf /dev/shm/tmp*`) reaches every session's. So does `palladion daemon stop`: every checkout whose `palladiond` has the same bytes shares one daemon through the user's runtime directory, so a smoke or a timed run sets its own `PALLADION_RUNTIME_DIR`.
- Code reaches `main` only through `tools/land`; every writer to `main`, documents included, holds `.git/palladion-land.lock` while it commits and pushes (`.doperpowers/repo-facts.md`).

## Core Invariants

The root spec states each one exactly, as `I1`–`I6`; these lines name them and the reason.

- **Two assumptions about the authoring agents.** They write expert code, so agent Python is not sandboxed and no mechanism exists only to distrust it. They see well, so a new mechanical checker is added only for a defect class agents looking at frames are observed to miss, or for one no frame can show (a read outside what was declared, a fault only on the other backend, a hang).
- **Closed IR.** Three binding times (`Constant < RuntimeInput < Time`) with transitive sink checks; a built `ScenePackage` is Python-free, so render nodes and the web player never run Python. Concrete `float`/`bool` reads are allowed only on constants; the five forbidden cases are listed in `I1`.
- **Coordinates and time.** Right-handed Z-up, 1 unit = 1 m (glTF converted at import); integer Flicks, with visual events on the scene's frame grid; any frame is a pure function of `(ScenePackage, t, settings)`, so anything stateful is baked at build. Frames are cached by render key (values, not timestamps).
- **Rendering contract.** 2D embedding is independent of radiometric domain; overlays blend among themselves and over the scene in sRGB-encoded values (Manim CE parity), decoded to display-linear before a pixel's samples and shutter steps are averaged; the resolve keeps overlay coverage and backdrop radiance correlated per shutter step and per 3D sample inside a pixel, tone-mapping backdrop radiance once per class of steps that share an overlay state; Tier-1 transparency is order-independent.
- **Three processes, none a trust boundary.** Short-lived Python builder; crash-only `palladiond` that keeps the GPU warm and links the Rust typesetting library; the materializer, which makes provider calls outside the frame loop. The committed lockfile is the truth for asset bindings and the blob store for every external byte a package reads; the ledger makes a paid result paid for once. A hard spend cap, when the owner sets one, lives where the agent cannot edit it.
- **GPU scope.** Hand-written Vulkan 1.3/1.4 (Linux) and Metal 4 (macOS Apple Silicon) backends behind our own GPU layer (today the RHI in `cpp/rhi/`, which `C12` replaces); no DirectX 12 or Windows. Native first, speed first (owner's ruling): no WebGPU constraint binds the renderer; a pass may have per-capability implementations, and the render preset fixes which one a render uses so same-host bit identity holds. The web player is a Phase 5 port.
- **Acceptance is properties.** A mechanism named in a spec is advisory unless marked binding: replace it with evidence and report the replacement.
- **Question constraints that cap performance.** You over-attach to written requirements and rulings, whether you wrote them or not. When any constraint or bar — even a spec invariant, such as byte-identity with prior renders or making a GPU pass match a CPU algorithm — caps the rendering speed ceiling, do not treat it as fixed: actively challenge it, measure what lifting or narrowing it buys, and propose lifting it (escalating to the owner when it is a standing invariant or ruling).
