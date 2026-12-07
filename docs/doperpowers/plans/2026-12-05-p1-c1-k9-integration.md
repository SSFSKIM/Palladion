# C1.K9 — Integration, the fixture through every seam: execution (2026-12-05)

> **Cites:** `docs/doperpowers/plans/2026-12-05-p1-c1-foundation.md`, child `K9`. That section, with `FD3`, `FD5`, `FD6`, `FD14`–`FD16` and the gates `G4`–`G7` there, is the design and the acceptance; this file is their execution and is kept current by `K9`'s executor. The composite has one writer, the `C1` design session. `K9` consumes every contract `Y1`–`Y11` and owns none of them: a contract that does not fit is a finding to bring to that session, not a seam to build around.

## Purpose

When `K9` is on trunk, an agent's scene script travels the path Phase 1 is built around. Python builds a package through the daemon; the daemon lints it, cuts a contact sheet, dumps its layout, renders it on either backend and encodes it; and the package alone, in an environment with no Python, renders the same frames. `examples/foundation_seams/` crosses every seam `C1` built, and three example scenes are what the owner looks at for `G7`. Integration is this child's product: the other children proved their parts against hand-built inputs, and this is where an input made by the real producer meets every consumer.

## Progress

- [ ] M1 — the walking skeleton, 2D only (gate `K9.a`).
- [ ] M2 — the fixture (gate `K9.b`).
- [ ] M3 — keys, encode, examples, measurements (gate `K9.c`); whole-branch review at `high`.

## Plan of Work

### M1 — the walking skeleton (gate `K9.a`)

- **Goal and observable result:** a scene of one equation and one shape, run as `python3 examples/<dir>/scene.py --sheet --render --out <dir>` on the mini and on the L4, leaves a `.pldn`, a contact sheet and raw frames. `palladion render` on that `.pldn`, in an environment with no Python on its path, gives raw frames bit-identical to the first run's. A counter in the daemon shows that rendering and replay made no call into the typesetting library (`FD3`'s closure). The frames come from `K6.a`'s entry point through the delegate, so the scene's pixels are the composite's.
- **Interfaces it exposes:** the `RenderDelegate` interface with its Tier-0 half: what turns an `EvaluatedScene` at a time into a `FrameSnapshot` and hands it, with the resolved preset and the package's resources, to the frame entry point, and nothing else (`FD6`: a frame is a function of the snapshot, the preset and the resources it names). The daemon's `build`, `sheet`, `render` and `keys` jobs, registered through `K3.c`'s job registration (`Y8`). `palladion.run(scene)` with `FD14`'s flags, and the native `palladion` binary as a client of the daemon.
- **Interfaces it consumes:** `K1.c`'s build stages as library calls (`PackageBuild`, `palladion/ir/build.h`), with `K3`'s typesetting and layout placed between them where that header marks; `K1.d`'s evaluation, snapshot and keys (`Y3`); `Y6` at ABI version 3; `Y8` and the Python client as `K3.c` lands them; `K6.a`'s frame entry point and `Y5`; `K2.c`'s preset resolution and built-in presets.
- **Scope boundary:** no Tier-1 content, no `lint` or `dump`, no frame cache, no encoder: frames leave by readback. The SDK surface is what one equation and one shape need.

### M2 — the fixture (gate `K9.b`)

- **Goal and observable result:** `examples/foundation_seams/scene.py` on both backends produces every element of `G4` except the MP4: the package; a lint report with zero errors, and with one seeded off-frame element reported at its `file:line`; the contact sheet; the layout dump; entity ids that map known pixels to their nodes and source lines; the reference harness passing on its frames (`G5`); the lit surface rendered under each expression evaluator, chosen by preset. The two builds of `FD3` behave as `C6` will drive them: with the lock directory absent the build writes the request manifest and stops, reporting the speech request unbound, with its own exit status; with it present the build uses only words whose trust is `cue`. `palladion blobs` on the package lists exactly the blobs it names, the narration audio among them.
- **Interfaces it exposes:** the delegate's Tier-1 half; the `lint` and `dump` jobs; the layout dump `palladion.layout/0`; the swept check `OFF_FRAME`; the entity-id query; and the SDK vocabulary the fixture needs and no more (`MathTex`, `Text`, flex and grid containers, axes with a plotted `ExprIR` function and a build-time-sampled one, narration cues, a spring follower, a parametric surface with a material, an in-world text card, a screen label).
- **Interfaces it consumes:** `K6.b` (both transparency variants, in-world text, the baked view transforms, entity ids, kernel geometry); `K8` through `K6.b`; `palladion_materializer.formats` and `C6`'s speech fixture; the gate's blob carrying (`FD2`).
- **Scope boundary:** the vocabulary is the fixture's, written so `C3` can take it over: no theme, no animation set beyond what the fixture plays, no sugar shaped like `play` (root `I1`). No encode, no cache.

### M3 — keys, encode, examples, measurements (gate `K9.c`)

- **Goal and observable result:** the frame cache by render key with `G6`'s properties (cached frames bit-identical to `--no-cache`; a hold rendered once; a beat shifted by whole frames served from a warm cache with nothing re-rendered). The `encode` and `frame` jobs; the fixture's MP4 through the hardware sink on each platform and through the readback sink. The `replay` job covers every same-host row of `FD15`, and this child's member of `xbackend` runs over `examples/SUPPORTED`, which gains three scenes: `foundation_seams`; a 2D scene re-authoring a fragment of the owner's `precalc-unit-circle` chapter; a 3D-forward scene of an animated `ExprIR` surface. Edit-loop time by phase (builder, protocol, build stages, lint, twelve cells, write), warm, with and without an `ExprIR` edit, on the M1 Max, the mini and the L4. Three clips of about eight seconds at 1080p60 from each backend.
- **Interfaces it exposes:** `palladion keys` and `palladion frame` with the output `FD14` fixes (the interface ledger names `C6` as their consumer); the cache's layout under the cache root.
- **Interfaces it consumes:** `Y11` and the sinks (`K7`); `K1.d`'s keys; `FD15`'s same-host rows.
- **Scope boundary:** an unbounded cache directory (`C7` bounds it); one codec configuration per sink; no narration mux.

## Notes and pitfalls (advisory, provisional)

- **The delegate is where purity is kept or lost.** Everything a frame depends on is in the snapshot, the resolved preset and the resources and blobs the snapshot names. If the delegate reads the package, the clock, an environment variable or the daemon's state while rendering, the render key stops describing the frame and the cache serves wrong frames silently. The test that a hold renders once and that replay is bit-identical is what catches it; keep both running from M1.
- **One executable renders** (`FD6`, `FD14`). The engine build id is the hash of `palladiond`'s image, and the native `palladion` binary is its client for every job. A test that renders in process uses its own build id and its own cache root. Anything that can change a frame is linked statically into the daemon or its identity enters the render epoch.
- **The build is `K1`'s library, in `K1`'s order.** `PackageBuild` runs `from_wire`, `validate_stage`, then typesetting, `solve_stage`, `resolve_stage`, then layout, `bake_stage`, the blob check and `finish`; a stage that returns false stops the build and its diagnostics carry code, node id and `file:line`. The build job adds the two stages that are `K3`'s and writes the package; it computes nothing of its own. Outlines from `Y6` become package resources here, in em units as the library returns them.
- **Python talks to the daemon twice** (`FD3`): during the script for the intrinsic measurements root `I1` allows, and at the end to hand over the IR. Python computes no hash, solves nothing and lays nothing out.
- **Timing in the fixture** (`FD6`, as `K1.c` built it): a `beat(d)` of fractional length lands on its nearer frame, so an unanchored chain drifts by up to half a frame a beat. The fixture anchors to its narration cues, which is the idiom `C3` will document; a window (`min`, `max`) stretches to fill the time before a cue and a fixed length holds. Write the scene so both cases appear.
- **Speech** (`FD3`; `C6`'s ruling on ids): a scene's id is its script's stem and its lock directory is `<stem>.lock/` beside the script. The `examples` job runs `examples/<dir>/scene.py`, so the fixture's stem is `scene` and its lock directory `examples/foundation_seams/scene.lock/`, which reuses `C6`'s entry file from `python/palladion_materializer/fixtures/s4-narration/` under the fixture's own ids (the request hash covers neither project nor scene). The SDK reads it only through `palladion_materializer.formats` and calls its `check_speech_drift`; the daemon never parses a lockfile. `C6`'s diagnostic codes are in `cpp/ir/diagnostics/c6.toml`. Every build writes `<out>/requests.json` first, before anything else can fail.
- **Blobs are not in git.** The narration audio and any other external byte are named by `ci/blobs/k9.json` and carried to the mini and the L4 by the gate (`tools/gate blobs add`, `.doperpowers/repo-facts.md`). The `examples` job runs on the two GPU hosts; add this child's entry to that job name in `ci/jobs.d/k9.toml` with its manifest. Nothing that runs on the hosted runner may need a blob.
- **Imports:** a file outside the project is brought in with `resolve_import(name, lock)`, and an import's `source_name` is relative to the scene's directory or begins with `~/`, never absolute, since the repository is public and a package's names are printed in reports.
- **Presets:** the built-in presets and how a child adds lines to them are `K2.c`'s; the `examples` job uses `preview`. The fixture needs a preset per expression evaluator and one per transparency variant on Metal; add lines, not a second mechanism.
- **Kernel geometry** is a surface with at least two samples along each axis (`validate_snapshot`), and `K6.b` draws it from `K8`'s pre-pass. The 3D-forward example is where an animated surface meets shutter steps: its leaves change per step, so the snapshot holds them per step and collapsed when they are equal.
- **Entity ids** come from the first shutter step (`FD5`); the map from an id to a node and its source line is the package's, so the entity query needs no Python.
- **Text:** the text face is Latin Modern Roman 10; text it cannot set (CJK in `\text{}`) is a build error with `PLD_TS_ERR_GLYPH`, which the fixture should not trip and one test should.
- **The owner's chapter is read, never copied.** The 2D example re-authors a fragment of `precalc-unit-circle` as new code in this child's vocabulary; its source and renders stay at `~/.local/share/palladion-manim-ref/precalc-unit-circle/`. Choose a fragment the vocabulary can carry without bending it, and say in the pull request which seconds of the chapter it corresponds to, so the owner can put the two side by side.
- **Synchronisation:** every path that leaves frames keeps a standing check that derived synchronisation matches oracle mode bit for bit, with one, two and three frames in flight, on both backends, including frames in which a pass has nothing to do (a 2D-only frame, a frame whose surface is off screen). A difference on Metal goes to the `C1` session; it is not worked around.
- **Measurements** (`FD16`) are taken under each machine's measurement lock with the load average recorded. Edit-loop time is reported by phase, because the phases belong to different children and `C11` needs to know whose time it is.
- **`K9.a` lands after `K6.a`**, `K9.b` after `K6.b`, `K8` and `C6`'s M1 (on trunk), `K9.c` after `K7`. Start each milestone's code before its predecessor lands where the interface is already stated; land in that order. Landings are serialised by the `C1` session.

## Acceptance & Verification

The gates `K9.a`, `K9.b` and `K9.c` in the composite, with jobs in `ci/jobs.d/k9.toml` (`examples`, `replay`, this child's member of `xbackend`) and blobs in `ci/blobs/k9.json`. Each milestone is reviewed before the next builds on it and lands as a pull request through `tools/land`. `G4` and `G6` are run on both machines at `K9.c`; `G7` closes on the owner's review of the three clips, which the Phase 1 composite's session records, so this child closes on producing them. The branch ends with `doperpowers:review-code` at `high` over `K9`'s base to its head, limited to `K9`'s paths.

## Outcomes & Retrospective

Pending.
