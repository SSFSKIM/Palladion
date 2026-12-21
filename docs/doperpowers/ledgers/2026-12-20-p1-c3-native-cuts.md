# C3 — native revision and replay evidence, 2026-12-20

[Acceptance](../plans/2026-12-05-p1-c3-authoring-math-charts.md#parent-level-acceptance) asks what survives an edit. A matching frame hash can show that an edit was local. It cannot tell us whether we drew the right tangent or kept the right term.

## Revision cost

#587 at e04b26e6d, Linux release on palladion-eng2. For each row, a private daemon and cache, a private bytecode directory warmed by importing NumPy, the SDK, runner and charts, and a fresh Python process for each `scene.py --build`. Start once on the original, then alternate the edit and the original five times each. Only the arguments to `build` change, not the path to the script. Values are original → edit. Wall time includes process startup, authoring, measurement, serialization and exit. The build job in the report is only the native part. Neither includes rendering.

| Scene and edit | Frames | Package bytes | Warm wall ms (median) | Native build ms (median) |
|---|---:|---:|---:|---:|
| live_tangent: duration 3, coefficient .55, follow .14, capture_at 2 | 207 → 177 | 185472 → 185472 | 449 → 443 | 8.6 → 8.5 |
| like_terms: repeat m, stable n, sweep 1.25 | 269 → 257 | 168672 → 179576 | 427 → 436 | 23.4 → 23.5 |
| matrix_slot: entries 24, 8, 7 and row shift .34 | 220 → 220 | 114888 → 98248 | 382 → 365 | 16.2 → 13.6 |
| ranked_dice: reverse the observations to 4, 3, 2 | 274 → 274 | 241488 → 241496 | 427 → 432 | 8.4 → 8.1 |
| odd_sum: six layers, formula size 100 | 183 → 210 | 131208 → 155456 | 455 → 492 | 6.6 → 7.7 |

The first invocation per original took 631–754 ms. Each version produced one package hash across its runs. All ten had zero StepClips. The separate [recurrence check](../../../python/palladion/timeline/tests/test_live_tangent.py) adds one stepped control, checks all its samples against the scalar recurrence and checks its resource hash across independent camera and formula edits.

On this shared host, starting each edit from source without a warm SDK bytecode cache took 1051–1152 ms (row medians). A separate CPython 3.12 import trace put `import palladion` alone at 733 ms from source versus 199–201 ms with warm bytecode. Measure edit latency with the actual authoring process; a change to the native build alone cannot recover most of this time. These are development measurements, not timed C11 results.

### Where the edit time goes

These Linux development probes share the same release engine and private runtime. Times are medians in milliseconds, not GPU times or official C11 measurements.

**Starting Python.** On b55312b77, just starting a fresh process, importing the SDK, runner and charts and exiting took 262 ms with the default 16 threads, 245 ms with single-threaded numerical libraries (five warm launches). To separate import cost from doing the work, compare launching a script normally with a private Linux experiment: import only the SDK, runner, charts and timeline compiler once in a clean parent, check that it has exactly one thread, then fork a fresh child per invocation. The child reads the current source from disk into a new `__main__`; neither scene code nor client connections run in the parent. Both arms use single-threaded numerical libraries. Importing the parent cost 222 ms once. After warming each arm, take six alternating pairs for each version of the same edits above, timing to process exit. The complete package SHA-256 was identical between arms on every run of each version.

| Script | Original, normal → child | Edit, normal → child |
|---|---:|---:|
| live_tangent | 443 → 255 | 446 → 245 |
| like_terms | 438 → 239 | 438 → 240 |
| matrix_slot | 384 → 192 | 377 → 183 |
| ranked_dice | 432 → 234 | 434 → 232 |

This measures the opportunity, **not a shipping runner**. Do not fork the normal multithreaded process. The probe says nothing about macOS safety, edits to the preloaded SDK, arbitrary user import side effects or interactive process management. It doesn't justify changing benchmark launch semantics.

**Measuring and arranging a grid.** Compare b55312b77 with ef14811c0, fresh normal Python processes with warm bytecode, one private daemon and cache. Build an n×n Matrix or Table, 12 pt cells spaced .4 in each direction, and move the first row up .1 between two .1 s waits at 30 fps. Cell strings are either `(i+j) % 3` or `i*n+j` for zero-based indices. Warm each arm once, then alternate order over six pairs. Count client measure calls in both arms, including the two brackets for a matrix. All 12 packages per row had one SHA-256 of the complete file.

| Grid | Measure jobs before → after | Full build wall ms before → after |
|---|---:|---:|
| Matrix 3×3, repeated | 11 → 3 | 300.1 → 296.2 |
| Matrix 3×3, distinct | 11 → 3 | 300.4 → 293.8 |
| Table 8×8, repeated | 64 → 1 | 428.2 → 388.5 |
| Table 8×8, distinct | 64 → 1 | 428.6 → 392.3 |
| Matrix 16×16, repeated | 258 → 3 | 647.4 → 541.3 |
| Matrix 16×16, distinct | 258 → 6 | 646.3 → 556.2 |
| Table 16×16, repeated | 256 → 1 | 865.8 → 696.5 |
| Table 16×16, distinct | 256 → 4 | 852.3 → 708.1 |
| Matrix 24×24, repeated | 578 → 3 | 1079.8 → 846.9 |
| Matrix 24×24, distinct | 578 → 11 | 1091.8 → 876.8 |

For small matrices the difference is a few milliseconds. At 24×24, construction including the first-row animation fell from 677.5 to 445.5 ms on repeated data and 686.5 to 474.5 ms on distinct data. Table construction includes a second saving: attaching the dividers by axis rather than copying the entire table for every divider. The daemon already caches content; sharing a job removes round trips even when **no** cells repeat.

### Reading a finished layout

The SDK asks the same layout stage as a build. In a nested, reordered grid with a rotated path, a scaled column, wrapped text and an equation, the [production check](../../../python/palladion/runner/tests/test_layout_measure.py) compares all seven doubles per child with the final package. It does not infer text ink from the allocated box. In the [column revision](../../authoring.md#read-a-finished-layout) the only change was width 9 → 4.4. At 1920×1080 on Metal the rule followed one line then two; endpoints went from x = −4.49…4.05 at y = .37 to x = −2.19…2.15 at y = .086. Both renders had clean lint.

A repeated scalar read checks the whole tree for edits even on a cache hit. For a batch of annotations, take one explicit snapshot rather than assuming nothing can change across arbitrary Python calls. Before reusing a serialization (e313f23b0), macOS release, six alternating warm samples per size, medians in ms for **all** positions:

| Squares | Individual `get_center()` | Single `base_slots()` |
|---:|---:|---:|
| 16 | 26.80 | 1.52 |
| 64 | 326.44 | 4.67 |
| 144 | 1495.53 | 10.13 |

Side .2, square grid, gaps .1, first read of grid width before timing. Compared the ordered (handle, x, y) triples exactly every run. Here the centered squares have no extra transforms, so slot origins equal world centers; they need not do so in general. This is an authoring measurement, not scene build or render throughput.

On 592d40bd2 with a Linux release daemon on palladion-eng2, the same probe with three variants in alternating order isolates one optimization. In the first column only the reuse of the serialized question was disabled; the daemon answer was cached in all three. Six samples per size, medians in ms; every ordered triple matched.

| Squares | Re-serialize per read | Individual reads, reuse serialization | Single snapshot |
|---:|---:|---:|---:|
| 16 | 40.19 | 11.16 | 0.58 |
| 64 | 451.39 | 118.63 | 2.07 |
| 144 | 2089.17 | 535.10 | 4.30 |

Serialization reuse covers simple trees. Groups, locked TeX and declared glyphs still go through the full serializer. Even the fast scalar path checks the inputs again on each read: only the explicit snapshot removes that repeated walk.

## Timing edits and clock migration

On the same Linux build, wrap each original timeline above in a sequence with a preceding wait of 7 frames, then separately 31 frames, at 30 fps. Rebuild and compare the single-step frame keys starting at that offset. All **2,306 of 2,306** positions retained their keys. Each cut grew by exactly the wait and no more.

A clock change is different from a whole-frame shift. In private copies of the eleven C11 library originals with an explicit legacy clock, remove only that selection and the legacy `frozen_frame` wait arguments. Both versions of every shot built and verified, but **all eleven durations changed** (−8 to +8 frames). Of 20,570 old positions, only 9,928 had the same key at the same index in the 20,594 new positions. The small net difference hides more than a shifted origin: formula and row_swap retained every distinct old key, whereas mvt retained only 268 of 1,766. This measures keys, not picture quality or device time. Keep the historical recordings pinned. C11 owns versioning the replacements; check cue windows and sampled trajectories before retiring the explicit clock.

## Playback and seeking

- The #553 paired run on 16310286f compared all 207 live_tangent frames across Metal and Vulkan: 196 identical and all 207 passing, no isolation. This was before the K3 glyph repertoire update, not a paired result on #587.
- On Metal, compare a 640×360 preview rendered in order against a fresh daemon per scene, with no Python on its path, no frame cache or reuse, validation enabled. Request a middle frame first, then every other frame in a shuffled order (Python Random seed 734). Compare frame and render keys, raw-frame BLAKE3 and the full RGBA bytes against the decompressed sequential frames.
- like_terms (first 95), matrix_slot (46) and ranked_dice (168) used the #585 scene packages. live_tangent (81) and odd_sum (75) were rebuilt from #587 sources. All used the same local #584 release engine, not a claim about the integrated device build. All 1,153 frames were identical to their respective sequential renders; zero typesetting calls or backend errors during seeking.

The Linux build, unit and C3 SDK jobs passed on e04b26e6d. The 17-scene Metal/Vulkan sweep passed twice: b7ffdc068 and 71142d5c1, the latter landed in f5bcfa4c1 (#607). Both passed 6,087/6,087 positions with 480 byte-identical frames. The profile excepted 66 isolated pixels beyond eight codes, all in `expr_surface`.

The first premerge failed the separate examples artifact cap. Lossless sheet compression brought each host's kept output down from 85.0 to 9.2 MiB under the 64 MiB cap. The rerun (`20261221-141017-thirty-eighth-landing-71142d5-51166`, `cross/examples-xbackend`) passed all 55 jobs. Neither run includes #622’s new scene and unit labels.

The 18-scene sweep passed at 793133054, landed in 3cea7ff97 (#623): 6,411/6,411 positions, 480 byte-identical, premerge 55/55 (`20261221-194721-thirty-ninth-landing-7931330-61181`, `cross/examples-xbackend`). `routes` (324) and the numbered `tangent_zoom` (216) never differ by more than one 8-bit code. The same 66 excepted pixels fall in 60 frames of `expr_surface`. Each host kept 9.8 MiB of example output. Motion review of integrated revisions and final recomposition remain separate checks.

## Startup and parallel builds (2026-12-21)

On the 16-vCPU Linux host palladion-eng2 under a host hold, compare `OPENBLAS_NUM_THREADS=1` with the variable unset at b6bff0ed1. Each run starts a fresh Python 3.12.13 process (NumPy 2.5.5, scipy-openblas), with warm bytecode and the same private release daemon and cache. Run `python3 examples/live_tangent/scene.py --build --out <scratch>` with the matching `PALLADION_PLD_IR` available. Warm both arms twice, then alternate which goes first across ten pairs.

| OpenBLAS setting | Median wall | Median child CPU (user + system) |
|---|---:|---:|
| Unset | 436.72 ms | 2,073.28 ms |
| One thread | 422.60 ms | 413.82 ms |

One thread finished sooner in all ten pairs. CPU is the fresh process and its waited-for children, not total system or GPU work. All twenty builds produced one package digest. Separately, both presence modes gave unchanged versionless wire digests for all six scenes supported on that base. For a batch of similarly small scenes sharing Linux cores, try `OPENBLAS_NUM_THREADS=1 tools/env python3 examples/live_tangent/scene.py --build --out preview`. Do not infer a default for large matrix products, other BLAS implementations or a speedup in the renderer.

A separate experiment deferred NumPy random initialization. Median paired wall saving was only 7.41 ms in 16 pairs on the same shot. Discarded: first use inside process-wide bake and updater guards widened a [concurrency hazard](https://github.com/SSFSKIM/Palladion/issues/2#issuecomment-7910592694). Keep simultaneous builds in separate processes.
