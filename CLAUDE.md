# Palladion

Automated AI-studio 2D/3D/math/generative-media animation engine producing 3Blue1Brown-class mathematics, Kurzgesagt-class 2D illustration, Blender-class and beyond-Blender 3D, and conditioned AI video/image cuts from declarative Python authored primarily by AI agents. Standing root specification: `docs/doperpowers/specs/2026-12-05-palladion-design.md`.

## Layout

- `docs/doperpowers/specs/` — composite living specs (root 5-phase architecture and active phase cuts).
- `docs/doperpowers/plans/` — standalone execution plans for leaf children of composite specs.
- `docs/doperpowers/ledgers/` — execution ledgers for brief children.

## Binding Invariants

- **Three-role process isolation:** Agent-authored Python runs CPU-only with zero GPU device and zero provider secrets; `palladiond` owns `palladion_rs` (typesetter + `taffy` box layout), evaluator, linter, GPU, and caches inside declared project roots; `palladion-materializer` owns provider secrets, durable spend reservations, and atomic lock publication, and never executes agent Python.
- **Closed post-materialization IR & transitive runtime-input tracking:** Three public binding times (`Constant < RuntimeInput < Time`) with transitive `{has_runtime_input, has_time}` dependency checking across all DAG sinks; concrete float/bool reads allowed on `Constant` and intrinsic static geometry, banned on `Time`, `RuntimeInput`, unresolved container placements, and unmaterialized speech durations; post-materialization `ScenePackage` is 100% Python-free.
- **Determinism & coordinates:** Right-handed Z-up 3D (1 unit = 1 m), pure Flicks time (`1/705,600,000 s`), C++23 evaluator compiled with `-ffp-contract=off -fno-fast-math` + deterministic parallel reductions for same-architecture bit-exact raw-frame shard parity. Conditioning keys hash the transitive Active-at-`t` Canonical Input Slice; build-once `ScenePackage` distribution is authoritative whenever a script branches on host-computed floats.
- **Native Vulkan 1.3/1.4 & Metal 4 only (no DX12, no WebGPU compromises on native RHI/shaders):** Keep IR, layout, and typesetting behind the `RenderDelegate` seam for Phase 5's separate Tier-0/1 WASM+WebGPU delegate.
- **Fork safety on macOS:** Any pre-forked Python worker zygote must never execute BLAS/Accelerate compute before `fork()`.
