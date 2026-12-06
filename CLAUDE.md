# Palladion

Automated AI-studio 2D/3D/math/generative-media animation engine producing 3Blue1Brown-class mathematics, Kurzgesagt-class 2D illustration, Blender-class and beyond-Blender 3D, and conditioned AI video/image cuts from declarative Python authored primarily by AI agents. Standing root specification: `docs/doperpowers/specs/2026-12-05-palladion-design.md`.

## Layout

- `docs/doperpowers/specs/` — composite living specs (root 5-phase architecture and active phase cuts).
- `docs/doperpowers/plans/` — standalone execution plans for leaf children of composite specs.
- `docs/doperpowers/ledgers/` — execution ledgers for brief children.

## Binding Invariants

- **Three-role trust isolation:** Three trust roles separate execution: (1) untrusted CPU-only Python builder (zero GPU device, zero provider secrets); (2) `palladiond` trust domain owning `palladion_rs` (in-process or via an internal daemon-owned recyclable helper per `P1.S3`), evaluator, linter, GPU, and caches inside declared project roots; (3) privileged `palladion-materializer` owning provider secrets and the SQLite WAL transactional spend/binding ledger (`palladion.budget.db`), never executing agent Python.
- **Closed post-materialization IR & transitive runtime-input tracking:** Three public binding times (`Constant < RuntimeInput < Time`) with transitive `{has_runtime_input, has_time}` dependency checking across all DAG sinks; concrete float/bool reads allowed on `Constant` and in-daemon intrinsic static geometry, banned on `Time`, `RuntimeInput`, unresolved container placements, unmaterialized speech durations, and cold-cache external `engine="tex"` equations; post-materialization `ScenePackage` is 100% Python-free.
- **Determinism & coordinates:** Right-handed Z-up 3D (1 unit = 1 m), pure Flicks time (`1/705,600,000 s`), C++23 evaluator compiled with `-ffp-contract=off -fno-fast-math` + deterministic parallel reductions for same-architecture bit-exact raw-frame shard parity. Conditioning keys hash exact canonical IEEE-754 values in the transitive Active-at-`t` Canonical Input Slice (no lossy quantization); build-once `ScenePackage` distribution is authoritative for cross-architecture portability.
- **Native Vulkan 1.3/1.4 & Metal 4 (no DX12); WebGPU-expressible Tier 0/1, uncompromised Tier 1.5+:** Tier 0/1 shaders stay inside the WebGPU-expressible `ParameterBlock` Slang subset (verified by a Phase-1 `slangc -target wgsl` + `tint`/`naga` CI gate) so Phase 5 Web is a third thin RHI backend sharing the exact Tier 0/1 renderer over closed `ScenePackage`s; "zero WebGPU compromises" applies strictly to Tier 1.5+ (hardware `RayQuery`, unbounded `DescriptorHandle<T>`, `VK_EXT_descriptor_heap`, GPU solvers, zero-copy codecs).
- **Fork safety on macOS:** Any pre-forked Python worker zygote must never execute BLAS/Accelerate compute before `fork()`.
