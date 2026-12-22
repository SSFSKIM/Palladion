# C9 — Reference suite, parity gates and hardening

> **Parent:** [Phase 1](../specs/2026-12-05-phase1-studio-visual-core.md), child `C9`, read at 452bdb181 with the [root spec](../specs/2026-12-05-palladion-design.md)'s `I3`–`I6`, acceptance `A3`–`A5` and the [interface ledger](phase1-interface-ledger.md). Dispatched 2026-12-22 for the parts that do not depend on `C12`. This plan binds nothing outside `C9`'s paths: `tests/reference/` (shared; changed only compatibly), `tests/fuzz/`, `ci/jobs.d/c9.toml`.

## What this is for

Two promises to whoever makes a film with Palladion: the picture is right, and a bad input or a crash costs one error message or one restart, never a wrong frame, a hung script or lost work. The first full-length video renders about 28,800 frames through one daemon that every session on the machine shares, so a leaked state between frames, a crash halfway or a build that never returns is met there first. `C9` finds such defects before the video does and keeps the checks that found something.

A check stays only if a failure would change what an author or a viewer gets and nothing already on main would show it. Defects go to the child that owns the code, with a reproduction; the reproduction becomes the regression test.

## What main already has

| Part | On main | Missing |
|---|---|---|
| Reference strategy 1–3 | exact-area 2D reference, closed-form fixtures, OpenColorIO comparison (`tests/reference/`, jobs `reference`, `tier0-*`) | geometry other than `S1`'s four fixtures; `A3`'s edge-against-3D fixtures |
| 4, analytic 3D | the grey card (`k6-grey-card`) | white furnace, Lambert sphere |
| 5, external suites | layout against LaTeX, the typesetting corpus, discontinuous plots | resvg (needs `C2`'s SVG import), glTF (needs `C5`'s) |
| 6, cross-backend | `frame-xbackend`, `tier0-xbackend`, `examples-xbackend`, `card-xbackend` | — on today's path |
| 7, 8 | `C3`'s sequences; the self-checks (`PALLADION_SELF_CHECK`) | `C12`'s oracles |
| `A4`, same host | replay from the `.pldn`, cache on against off, reuse on against off (`replay`) | shuffled order and uneven shards, which `FD15` lists and no job runs |
| `A4`, across hosts | a package built on one host and rendered on another (`examples-xbackend`) | seams within one backend; a machine without Python, network or checkout |
| Crash and restart | kills at random instants and at each cache-publication step, for `measure`; a hanging test job; malformed frames (`test_daemon.py`) | a kill during a render or a build; a hang in a build; damaged cache files |
| Fuzzing | the GPU layers' synchronisation | every parser and the evaluator |
| Capability manifest | checked at device creation on both backends | a check that the refusal works, and a record from the L4 |

## Milestones

Ordered by the chance of a defect a user would meet. `M1` and `M2` run side by side: `M1` needs only the CPU machine.

### M1 — Bad input never takes the daemon down

Coverage-guided fuzz targets under address and undefined-behaviour sanitizers, on Linux (clang's libFuzzer; Apple's toolchain has none), in `tests/fuzz/`:

1. **`package`**, first: a wire package through the stages the daemon's build runs (container, validation, solve, bakes, layout, typesetting), then evaluation of several frames. Mutations are made on the decoded package through the schema's reflection (a number replaced by a limit, NaN or a neighbour's value; an index, count or enum changed; a list shortened, repeated or swapped), so inputs still verify and reach the evaluator instead of dying at the verifier. Seeds are the wires of every scene in `examples/` plus small packages from the SDK's tests. This stands for a script that says something nobody anticipated, which is the commonest way a real author reaches this code. It also covers `ExprIR`.
2. **`typeset`**: LaTeX, text and layout requests through the C interface, from a grammar over the supported commands and byte mutations.
3. **`pldn` and `ipc`**: raw bytes into `parse_container`, the snapshot check, frame headers, `verify_message` and each job's request table. These writers are ours, so the yield is expected to be low; the targets are small.
4. SVG, glTF, fonts and images: a target lands with each importer (`C2`, `C5`). No such parser is on main today. The media bytes `C6` takes in go to `ffmpeg` in a separate process; its Python readers get malformed files in their own tests, and nothing more unless one is seen to fail.

**Failure** means: a crash, a sanitizer report, an abort or uncaught exception, more than 10 s on one input, or more than 2 GB of memory for an input under 64 KiB. Any diagnostic is a pass.

**Kept:** each target replays its committed corpus (seeds, and every reproduction) as an ordinary test in the sanitizer build, budget 30 s in total, so premerge replays it. The search itself is the job `c9-fuzz`, outside premerge, run by hand at landings that touch the parsers or the evaluator. **Done** when each target has run 8 CPU-hours without a new finding after its last fix, and coverage of the code it aims at has been read for parts it never reaches.

### M2 — One render, however it is cut, interrupted or resumed

One check, `tests/reference/portability/`, over three scenes: `foundation_seams` (2D and 3D), a scene with a moving baked rig (added there if no example bakes one), and a long hold with reuse. Raw frames at 640x360; bit identity throughout.

1. **Order and shards:** the frames in a shuffled order and as three uneven shards (`A4`'s `0:137`, `137:419`, `419:600`, scaled to the scene), each on a fresh daemon with no cache and every frame counted as rendered, equal the monolithic render.
2. **A kill during a render:** the daemon killed at random points of a cached render, and once while it publishes a frame. The client gets an error that says what happened, the next run completes, reuses every frame published before the kill, and equals the uncached render.
3. **A hang and a crash in a build:** the same through a build whose typesetting never returns. *Read from the code, not yet run:* the runner sends `build` with no deadline (`python/palladion/runner/__init__.py`, `_job`), so such a script would wait for ever and hold every other session's jobs behind it. If the run confirms it, this goes to `C1` at once.
4. **Damaged caches:** each kind of file under the cache root (frames, typesetting, pipelines, colour tables) and the blob store truncated, zero-filled at full size (what a machine lost mid-write leaves) and with a flipped bit. The next run draws the right frames or refuses with a message. The typeset cache's missing digest is a known exposure (tech-debt issue #2) shipped because no such corruption had been met; a flipped bit there is reported, not failed.

Parts 1 and 2 join premerge if they take under two minutes on the GPU host together; otherwise 1 joins and the rest run at landings that touch the daemon.

### M3 — Pictures judged against the definition, on inputs nobody chose

1. **Generated 2D geometry** against the exact-area reference. Every defect `K5`'s reviews found in Tier 0 had passed the fixtures. The generator aims at what authored art does at its worst: shapes sharing edges, hairlines, cusps and near-tangent curves, self-crossing paths under both fill rules, strokes at every join and cap, slivers, shapes far larger than the frame and far smaller than a pixel. It writes the existing display-list format, so `C12`'s 2D executors are judged by the same cases when `N5` lands. A failing case is reduced automatically and kept.
2. **`A3`'s edge fixtures** in the closed-form registry: a 2D edge along a bright 3D outline; an opaque overlay exactly over a 3D shape filling 90% of a pixel; a label riding a moving emissive object.
3. **Analytic 3D:** white furnace (a constant environment light), Lambert sphere.

2 and 3 join the existing `reference` job. 1 runs a fixed 60 s sample there and a long run by hand.

### M4 — Other machines

By hand, recorded here, repeated when the renderer changes and at `C9`'s close:

1. **Seams:** shards of the `M2` scenes rendered on two machines of one backend (M1 Max and M2 Pro; L4 and `l40s`), both sides rendering the frames around each boundary.
2. **A bare machine:** a `.pldn` and its blobs, rendered with an empty cache, no Python on the path, the network off and the checkout unreadable. Frames, their count and the cue schedule equal the origin's. The captioned master waits for `C7`.
3. **The manifest on the L4:** the device's record kept as an artifact, and a device made to lack a required entry refused by name.

## Tolerances, registered 2026-12-22 before any run

| Comparison | Tolerance |
|---|---|
| Metal against Vulkan, every fixture | `FD15`'s two rows as they stand: within 1 code for 2D and closed-form fixtures; `xbackend-3d` with Tier-1 content |
| Same host: shuffled, sharded, resumed, after damage | bit-identical raw frames |
| Two machines of one backend, the frames on both sides of a shard boundary | root `I5`'s perceptual comparison, with `C6`'s calibrated threshold, on the same frame rendered on both |
| Generated 2D geometry, coverage error against the exact area | any pixel at most 0.25; RMS over a case's edge pixels at most 0.05; interior and exterior pixels exact to 1 code. Looser than `FD15`'s 0.12 and 0.025, which are for ordinary shapes: a pixel crossed by many edges is estimated from 64 samples, and the defects sought here (a missing span, a wrong winding, a leak) are errors near 1 |
| 2D edge along a 3D outline; overlay over 90% of a pixel | the error the 3D sample pattern itself must make, computed exactly from the device's sample positions for that edge, plus 1 code; and over a sweep of edge positions the RMS error at 8 samples below that at 4 |
| Label on a moving emissive object | within 1 code of the closed form; no pixel outside the label and the trail differs from the background |
| White furnace | every pixel of the object within 1 code of the environment |
| Lambert sphere | within 1 code of the closed form for pixels wholly inside the silhouette |
| resvg's tests in `C2`'s scope | each pixel's value lies within 16 codes of the range of the other image's 3x3 neighbourhood, checked both ways, so antialiasing rules may differ and a missing or misplaced feature may not. Every in-scope test passes or is listed with its reason |
| Khronos glTF models in `C5`'s scope | against Khronos's sample renderer with the same camera and light and no tone map: silhouettes overlap by at least 99.5% (intersection over union); ΔE2000 inside them at most 2 at the median and 5 at the 95th percentile. May be revised with `C5`, only before the first run |

## Waiting

- **For `C12`:** comparisons between implementations of a pass; random pass graphs; every pass on a CPU Vulkan driver; the integer coverage function as a second oracle for `M3`; a kill during a render resumed as `NA5` describes. `M2`'s and `M3`'s checks are written against the command line, the package and the display list, which survive the switch.
- **For `C7`:** resuming from encoded chunks, chunk concatenation, the captioned master of `M4`.
- **For `C2`, `C5`:** the resvg and glTF suites and those parsers' fuzz targets.

## Cost

Premerge gains at most 3 minutes in all. Fuzzing uses at most 16 jobs on `palladion-cpu` at nice 10. GPU work is booked with the Phase 1 writer; anything that can hang a GPU runs on the mini.

## Findings

None yet.
