# Palladion

Automated AI-studio 2D/3D/math/generative-media animation engine producing 3Blue1Brown-class mathematics, Kurzgesagt-class 2D illustration, Blender-class and beyond-Blender 3D, and conditioned AI video/image cuts from declarative Python authored primarily by AI agents. Standing root specification: `docs/doperpowers/specs/2026-12-05-palladion-design.md`.

## Layout

- `docs/doperpowers/specs/` — composite living specs (root 5-phase architecture and active phase cuts).
- `docs/doperpowers/plans/` — standalone execution plans for leaf children of composite specs.
- `docs/doperpowers/ledgers/` — execution ledgers and spike findings.

## Core Invariants

- **Three processes, none a trust boundary:** (1) short-lived CPU-only Python builder that emits IR; (2) crash-only `palladiond`, which keeps the GPU warm and links the Rust `palladion_typeset` library (`taffy`/`typst`/`mitex_parser`/`usvg`); (3) `palladion-materializer`, which makes provider calls outside the frame loop and owns the machine-local SQLite WAL spend/crash-journal ledger (`palladion.budget.db`) so a paid result is paid for once, while committed `palladion.lock.json` is the source of truth for approved asset bindings. Agent Python is not sandboxed and no new mechanical checker is added without an observed miss (root spec, assumptions).
- **Closed post-materialization IR:** Three public binding times (`Constant < RuntimeInput < Time`) with transitive `{has_runtime_input, has_time}` sink checks; concrete Python float/bool reads allowed on `Constant` and in-daemon intrinsic static geometry, banned on `Time`, `RuntimeInput`, unresolved container placements, unmaterialized speech cues, and cold-cache external `engine="tex"`; post-materialization `ScenePackage` is 100% Python-free.
- **Coordinates, time & rendering contract:** Right-handed Z-up 3D (1 unit = 1 m; glTF converted at import), pure `int64_t` Flicks time (`1/705,600,000 s`), `-ffp-contract=off -fno-fast-math` on C++23 evaluator, build-once `ScenePackage` for cross-host portability, orthogonal 2D-in-3D + dual-domain OCIO (built-in ACES 2.1 + bundled AgX), and correlated uncovered-HDR resolve (`mean(O) + W_bg * TM(L_uncovered)`).
- **Tiered RHI (Vulkan 1.3/1.4 & Metal 4, no DX12):** Tier 0/1 Slang shaders obey standard WGSL core limits (`<= 4 ParameterBlock`s, no optional extensions, proved in Phase 1 CI by a CI-only WebGPU backend that creates and draws the pipelines on a core device, since compiling WGSL cannot see format and limit constraints) so Phase 5 Web is a third thin RHI backend sharing the exact Tier 0/1 renderer; "zero WebGPU compromises" applies strictly to Tier 1.5+. `Slang -> SPIR-V (supported) -> SPIRV-Cross (MSL) / Naga (WGSL)` is the backup path if Slang's experimental Metal/WGSL backends hit bugs.
