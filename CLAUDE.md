# Palladion

Automated AI-studio 2D/3D/math/generative-media animation engine: agents write declarative Python, and the engine renders narrated video mixing 3Blue1Brown-class mathematics, Kurzgesagt-class 2D illustration, Blender-class 3D, and conditioned AI video/image cuts. Priorities, in order: rendering speed (measured and pushed, with no pass/fail number), visual richness, visual correctness. The API ships with a guide that is enough for an agent that has never seen it. Standing root specification: `docs/doperpowers/specs/2026-12-05-palladion-design.md`.

## Layout

- `docs/doperpowers/specs/` — composite living specs (root 5-phase architecture and active phase cuts).
- `docs/doperpowers/plans/` — standalone execution plans for leaf children of composite specs.
- `docs/doperpowers/ledgers/` — execution ledgers and spike findings.

## Core Invariants

The root spec states each one exactly, as `I1`–`I6`; these lines name them and the reason.

- **A video is a program of sections.** Each section builds, lints, hashes and caches independently in local time; program offsets never enter a section hash, so one edit never invalidates the rest.
- **Closed IR.** Three binding times (`Constant < RuntimeInput < Time`) with transitive sink checks; a built `ScenePackage` is Python-free, so render nodes and the web player never run Python. Concrete `float`/`bool` reads are allowed only on constants; the five forbidden cases are listed in `I1`.
- **Coordinates and time.** Right-handed Z-up, 1 unit = 1 m (glTF converted at import); integer Flicks, with visual events on the section's frame grid; any frame is a pure function of `(ScenePackage, t, settings)`, so anything stateful is baked at build.
- **Rendering contract.** 2D embedding is independent of radiometric domain; overlays composite in display-linear light of the output's primaries; the shutter resolve keeps overlay coverage and backdrop radiance correlated per shutter step and per 3D sample inside a pixel (`mean(O) + W_bg * TM(L_uncovered)`); Tier-1 transparency is order-independent.
- **Trust and spend.** Only the materializer holds provider keys, and it never runs agent Python. Each section's committed lockfile is the truth for its asset bindings, and the blob store for every external byte a package reads. A hard spend cap, when the owner sets one, lives outside the authoring agent's principal, because an agent with a shell can edit any local file; on a one-user machine the roles are accident containment, not isolation.
- **GPU scope.** Hand-written Vulkan 1.3/1.4 (Linux) and Metal 4 (macOS Apple Silicon) backends behind our own RHI; no DirectX 12 or Windows. Tier 0/1 uses no optional WebGPU feature, and CI proves it by creating the pipelines from validated WGSL on a core device, since validating shader text cannot see format or limit violations. Tier 1.5+ is native-only.
- **Acceptance is properties.** A mechanism named in a spec is advisory unless marked binding: replace it with evidence and report the replacement.
