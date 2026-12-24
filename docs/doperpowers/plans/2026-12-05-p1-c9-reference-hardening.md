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
| `A4`, same host | replay from the `.pldn`, cache on against off, reuse on against off (`replay`); 16 frames of one package shuffled in process (`delegate_gpu_test.cpp`) | uneven shards; a baked rig; one daemon that serves other projects between two renders, which is how it is always used (it keeps two renderers across jobs) |
| `A4`, across hosts | a package built on one host and rendered on another (`examples-xbackend`) | seams within one backend; a machine without Python, network or checkout |
| Crash and restart | kills at random instants and at each cache-publication step, for `measure`; a hanging test job; malformed frames (`test_daemon.py`) | a kill during a render or a build; a hang in a build; damaged files other than frame-cache entries (`frame_cache_test.cpp` has those) |
| Fuzzing | the GPU layers' synchronisation | every parser and the evaluator |
| Capability manifest | checked at device creation on both backends | a check that the refusal works, and a record from the L4 |

## Milestones

Ordered by the chance of a defect a user would meet. `M1` and `M2` run side by side: `M1` needs only the CPU machine.

### M1 — Bad input never takes the daemon down

Coverage-guided fuzz targets under address and undefined-behaviour sanitizers, on Linux (clang's libFuzzer; Apple's toolchain has none), in `tests/fuzz/`:

1. **`package`**, first: a wire package through the stages the daemon's build runs (container, validation, solve, bakes, layout, typesetting), then evaluation of several frames. Mutations are made on the decoded package through the schema's reflection (a number replaced by a limit, NaN or a neighbour's value; an index, count or enum changed; a list shortened, repeated or swapped), so inputs still verify and reach the evaluator instead of dying at the verifier. Seeds are the wires of every scene in `examples/` plus small packages from the SDK's tests. This stands for a script that says something nobody anticipated, which is the commonest way a real author reaches this code. It also covers `ExprIR`.
2. **`typeset`**: LaTeX, text and layout requests through the C interface, from a grammar over the supported commands and byte mutations.
3. **`pldn` and `ipc`**: raw bytes into `parse_container`, the snapshot check, frame headers, `verify_message` and each job's request table. These writers are ours, so the yield is expected to be low; the targets are small.
4. **The Python readers of outside files** on main: done 2026-12-22 with no test kept. 32,000 damaged dvisvgm pages each gave an error or a page within 0.6 s; the only odd results need bytes dvisvgm does not write (a damaged encoding name, numbers of 300 digits). A provider's image that cannot be read parks the paid row for another try and loses nothing (`core.py`, `_fetch`). Video goes to `ffmpeg` in its own process, and the fonts are the bundled ones.
5. Native importers: a target lands with each (`C2`'s SVG, `C5`'s glTF, `C7`'s media decoding).

**Failure** means: a crash, a sanitizer report, an abort or uncaught exception, more than 10 s on one input, or more than 2 GB of memory for an input under 64 KiB. Any diagnostic is a pass.

**Kept:** each target replays its committed corpus (seeds, and every reproduction) as an ordinary test in the sanitizer build, budget 30 s in total, so premerge replays it. The search itself is the job `c9-fuzz`, outside premerge, run by hand at landings that touch the parsers or the evaluator. **Done** when `package` and `typeset` have run 8 CPU-hours, and the two raw targets 4, without a new finding after the last fix, and coverage of the code it aims at has been read for parts it never reaches.

### M2 — One render, however it is cut, interrupted or resumed

One check, `tests/reference/portability/`, over three scenes: `foundation_seams` (2D and 3D), a scene with a moving baked rig (added there if no example bakes one), and a long hold with reuse. Raw frames at 640x360; bit identity throughout.

1. **Order, shards and neighbours:** the frames in a shuffled order, and as three uneven shards (`A4`'s `0:137`, `137:419`, `419:600`, scaled to the scene) on fresh daemons, equal the monolithic render; and so do the frames of package A rendered before and after package B, an edit of A under another project root, in one daemon. No cache, every frame counted as rendered.
2. **A kill during a render:** the daemon killed at random points of a cached render. Both clients replay a render once by design, so the same command says what it lost, completes, takes every entry committed before the kill from the cache, and equals the uncached render. A second kill ends in an error that says how to go on, and the next command completes.
3. **A hang and a crash in a build:** the same through a build whose typesetting never returns. Confirmed on 2026-12-22 (first finding below). The test's own time limit ending the script counts as the failure, not as recovery.
4. **Damaged caches:** each kind of file under the cache root (typesetting; one frame, end to end; the daemon keeps no pipeline or colour-table files) and the blob store truncated, zero-filled at full size (what a machine lost mid-write leaves) and with a flipped bit. The next run draws the right frames or refuses with a message. The typeset cache's missing digest is a known exposure (tech-debt issue #2) shipped because no such corruption had been met; a flipped bit there is reported, not failed.

Part 1 joins premerge if it takes under a minute on the GPU host. The rest runs by hand at landings that touch the daemon, the client or a cache.

### M3 — Pictures judged against the definition, on inputs nobody chose

1. **Generated 2D geometry** against the exact-area reference. Every defect `K5`'s reviews found in Tier 0 had passed the fixtures. The generator aims at what authored art does at its worst: hairlines, cusps and near-tangent curves, self-crossing paths under both fill rules, slivers, shapes far larger than the frame and far smaller than a pixel, shapes sharing edges and shapes overlapping. It writes a package and takes the reference's display list from the engine's own exporter (`overlay_pdl`), so the renderer sees what an author's scene gives it, on today's path and on `C12`'s. The exporter expands strokes with the renderer's own stroker, so a wrong cap or join would be in both pictures: strokes get cases of their own, a segment and a corner at every cap and join, whose outlines are written down independently. A failing case is reduced automatically and kept.
2. **`A3`'s edge fixtures** in the closed-form registry: a 2D edge along a bright 3D outline; an opaque overlay exactly over a 3D shape filling 90% of a pixel; a label riding a moving emissive object.
3. **Analytic 3D:** white furnace (a constant environment light) and a lit sphere. Tier 1's dielectric always carries a specular lobe, so the sphere is judged against the closed form of the shading model as it stands; a true Lambert material is `C5`'s.

2 and 3 join the `reference` job and its comparison across backends. Of 1, a fixed list of cases (every reduced failure and a chosen sample, 30 s at most) runs on both backends and is compared across them; the random search runs by hand.

### M4 — Other machines

By hand, recorded here, repeated when the renderer changes and at `C9`'s close:

1. **Seams:** the `M2` scenes on two machines of one backend (M1 Max and M2 Pro; L4 and `l40s`), the frames around each shard boundary compared as raw frames now, and as a decoded master of mixed chunks against a one-machine master once `C7` has chunks.
2. **A bare machine:** a `.pldn` and its blobs, rendered with an empty cache, no Python on the path, the network off and the checkout unreadable. The frame count and the cue schedule equal the origin's, and the frames pass the comparison across machines. The captioned master waits for `C7`.
3. **The manifest on the L4:** the device's record kept as an artifact, and a device made to lack a required entry refused by name.

## Progress

- [ ] (2026-12-24) **The exact renderer for whole scenes, ahead of the rest of this plan** (the owner's order; root `I4`, reference strategy 9). Its design, builders and progress are in [a plan of its own](2026-12-24-p1-c9-exact-renderer.md).
- **M1: done 2026-12-22** (item 5 waits for the importers). Clean search after the last fix: `package` 24 CPU-hours, `typeset` 8, `pldn` and `ipc` 4 each. `package`'s corpus reaches 74% of the lines of the IR, the evaluator, the build stages and the curve library; what it never reaches is the external step, whose values come from the builder's Python, and the stroker, which only a renderer calls.
- **M2: done 2026-12-22.** In #716. The hang and the damaged caches pass on Linux; order, kills and damage on Metal and on the L4. The order check takes 43 s on either and joins premerge.
- **M3: done 2026-12-22.** In #716. The fixed list (252 cases, 20 s at most, in premerge) and the five closed-form fixtures pass on both backends, and every pixel agrees between them within 1 code. About 85,000 random cases on the CPU mirror show no wrong picture.
- **M3 on `C12`'s frame loop: 2D done 2026-12-22**, in #792 and again on the forty-sixth landing's tree, whose default is `N5`'s 2D function. With either 2D function 72,000 random cases on Mesa's CPU driver show no wrong picture, and the fixed list passes on the L4 (today's 2D function; `N5`'s runs in the landing's premerge) and on the mini (`N5`'s). Drawn again on 2026-12-23 with new seeds on the forty-eighth landing's tree (ecfe571db), whose stroke outlines are quadratics: no wrong picture; seven cases just outside a tolerance, logged in tech-debt issue #2. The closed-form fixtures and `M2`'s order check follow once `palladion render` or `frame` runs on the loop.
- **M4:** 2 and 3 done 2026-12-22. On a machine without the checkout, Python, the network or a cache, `foundation_seams` renders the origin's 1,696 frames and render keys. Every premerge keeps the L4's device record (`rhi-battery`, `manifest.json`), and a driver without 4-sample targets is refused by name. 1 waits for `C7`'s chunks: no render uses two machines before then.

## Evidence that closes this child

The Phase 1 rule "What counts as evidence" (the owner, 2026-12-23): most checks here are properties over random inputs, formulas or public suites, which it leaves out. `M2`'s and `M4`'s scenes (`foundation_seams`, `rig`, `hold`) were picked and looked at while the checks were built, so they are regression tests. At `C9`'s close, on the frozen engine, `M2`'s order and kill checks and `M4`'s bare machine run once on three scenes new to `C9`, made by other sessions and named only then: the video that decides `A1`, one scene with a moving baked rig, and one mostly 2D with long holds. The random searches run on seeds not drawn before.

## Tolerances, registered 2026-12-22 before any run

| Comparison | Tolerance |
|---|---|
| Metal against Vulkan, every fixture | `FD15`'s two rows as they stand: within 1 code for 2D and closed-form fixtures; `xbackend-3d` with Tier-1 content |
| Same host: shuffled, sharded, resumed, after damage | bit-identical raw frames |
| Two machines of one backend, the frames on both sides of a shard boundary | root `I5`'s perceptual comparison, with `C6`'s calibrated threshold, on the same frame rendered on both |
| Generated 2D geometry, one draw alone: coverage against the exact area | ordinary shapes at `FD15`'s 0.12 for any pixel and 0.025 RMS over edge pixels; cases built to put many edges in a pixel at 0.25 and 0.05, since 64 samples estimate those and the defects sought (a missing span, a wrong winding, a leak) are errors near 1. Pixels wholly inside or outside exact to 1 code. *Loosened after the first run (43,000 cases, 2026-12-22), each for a cause that was measured:* 0.05 RMS for shapes made only of curves, whose chords lie up to 0.05 px inside them (with a tenth of that tolerance the cases tried fall below 0.02), and for strokes, since on a thin line at exactly 45 degrees every pixel repeats one 64-sample error, up to 0.04; for the latter 0.13 in one pixel. 0.30 in one pixel for fans, where counting the 64 samples by hand gives the renderer's value. The 1-code check leaves out pixels the chords' band around a curve reaches |
| Generated 2D geometry, several draws: colour against the exact reference | at least 48 dB, and no background showing between shapes that share an edge (`FD15`'s `F-abut-white` measure) |
| 2D edge along a 3D outline; overlay over 90% of a pixel | within 1 code of the resolve worked out by hand from the four sample positions the renderer uses, with cases where a sample is exposed and where none is. `A3` also asks that the error against the true area fall as samples are added; the renderer has 4 samples and no 8-sample preset (Phase 1's own decision), so that half is computed from the sample patterns, not rendered |
| Label on a moving emissive object | within 1 code of the closed form; no pixel outside the label and the trail differs from the background |
| White furnace | every pixel of the object within 1 code of the environment |
| Lit sphere | within 1 code of the shading model's closed form for pixels wholly inside the silhouette |
| resvg's tests in `C2`'s scope | at least 95% pass (`C2`'s bar) and each failure is listed with its reason. A test passes when, position by position, pixels with no edge in either image agree within 4 codes, and the mean colour over every 8x8 block agrees within 6 codes. Calibrated before the first run on made failures: a hairline removed, a pattern shifted by a pixel, stripes turned grey |
| Khronos glTF models in `C5`'s scope | set with `C5` before the first run, on the same two measures plus silhouette overlap, and calibrated on a missing decal |

## Waiting

- **For `C12`:** comparisons between implementations of a pass; random pass graphs; every pass on a CPU Vulkan driver; the integer coverage function as a second oracle for `M3`; a kill during a render resumed as `NA5` describes. `M2`'s and `M3`'s checks are written against the command line and the package, which survive the switch.
- **For `C7`:** resuming from encoded chunks, chunk concatenation, the mixed-machine and captioned masters of `M4`, its decoder's fuzz target.
- **For `C2`, `C4`, `C5`:** the resvg and glTF suites, those parsers' fuzz targets, and their fixtures for output transforms, bokeh and transmission as they land.

## Cost

Premerge gains at most 2 minutes in all, and a check that cannot fit stays out of it. Fuzzing uses at most 16 jobs on `palladion-cpu` at nice 10. GPU work is booked with the Phase 1 writer; anything that can hang a GPU runs on the mini.

## Findings

Each goes to the owner of the code with its reproduction; this list keeps the outcome.

| Found | Where | Outcome |
|---|---|---|
| A build whose typesetting never returns: the script waits for ever, and every other session's builds and lints wait behind it | `python/palladion/runner/__init__.py`, `cpp/daemon/` | Fixed in #661: 60 s for each typesetting call and 30 minutes for a build, an error that names the request, a daemon restart that keeps the caches |
| `\newcommand` and its relatives given a name that cannot be defined, and `\limits` in a script's place, panic in the LaTeX parser | `rust/palladion_typeset/vendor/mitex` | Fixed in #663: conversion errors that name the input |
| One flipped bit in a typesetting cache entry: 2,664 of 6,660 answers wrong with no message (864 in a size), and the bad entry is never replaced. Truncated and zero-filled entries were always misses | `TypesetCache::load` in `cpp/daemon/core/src/measure.cpp` | Shipped with, as registered (tech-debt issue #2): no such corruption has been met outside the test |
| A job lost to two crashes names both processes and the log but not how to go on | `python/palladion/client/client.py`, `cpp/daemon/cli/src/client.cpp` | Shipped with: wording only |
| The runner's other jobs (lint, dump, sheet, render, encode) and the native client have no deadline | the same files | Shipped with: only typesetting has been seen able to hang, and its own limit now covers it in every job |
| A topology morph between outlines of many thousand contours: nesting them compares every pair, so 2^20 dashes never finish | `align_topology` in `cpp/curve/src/morph.cpp` | Fixed in #686: at most 8192 contours a side, and an error that says so |
| A GPU that lacks a required feature is reported by the render command as no GPU found | `cpp/daemon/jobs/src/jobs.cpp` | Fixed in #716: the message says the host's devices were refused and where the reasons are |
| Very many dashes on one shared morph end, or on a long dense curve, can take several GiB | `cpp/curve/src/morph.cpp`, `cpp/eval/src/path_ops.cpp` | Shipped with (tech-debt issue #2): no scene an author would write reaches it |
| Plots that never settle: each spends its whole sampling budget and is then refused by name, about a dozen in a scene costing seconds a frame | `sample_curve` in `cpp/eval/src/plot.cpp` | Not a defect: the answer is right and the scene has to change |
| One random curve shape 3 px across: RMS 0.0262 against the tolerance's 0.025 | the geometry search, `curves:5700` | Shipped with: 5% over, no pixel far off, in one of about 85,000 cases |
