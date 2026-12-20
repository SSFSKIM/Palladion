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

## Timing edits and clock migration

On the same Linux build, wrap each original timeline above in a sequence with a preceding wait of 7 frames, then separately 31 frames, at 30 fps. Rebuild and compare the single-step frame keys starting at that offset. All **2,306 of 2,306** positions retained their keys. Each cut grew by exactly the wait and no more.

A clock change is different from a whole-frame shift. In private copies of the eleven C11 library originals with an explicit legacy clock, remove only that selection and the legacy `frozen_frame` wait arguments. Both versions of every shot built and verified, but **all eleven durations changed** (−8 to +8 frames). Of 20,570 old positions, only 9,928 had the same key at the same index in the 20,594 new positions. The small net difference hides more than a shifted origin: formula and row_swap retained every distinct old key, whereas mvt retained only 268 of 1,766. This measures keys, not picture quality or device time. Keep the historical recordings pinned. C11 owns versioning the replacements; check cue windows and sampled trajectories before retiring the explicit clock.

## Playback and seeking

- The #553 paired run on 16310286f compared all 207 live_tangent frames across Metal and Vulkan: 196 identical and all 207 passing, no isolation. This was before the K3 glyph repertoire update, not a paired result on #587.
- On Metal, compare a 640×360 preview rendered in order against a fresh daemon per scene, with no Python on its path, no frame cache or reuse, validation enabled. Request a middle frame first, then every other frame in a shuffled order (Python Random seed 734). Compare frame and render keys, raw-frame BLAKE3 and the full RGBA bytes against the decompressed sequential frames.
- like_terms (first 95), matrix_slot (46) and ranked_dice (168) used the #585 scene packages. live_tangent (81) and odd_sum (75) were rebuilt from #587 sources. All used the same local #584 release engine, not a claim about the integrated device build. All 1,153 frames were identical to their respective sequential renders; zero typesetting calls or backend errors during seeking.

The Linux build, unit and C3 SDK jobs passed on e04b26e6d. The all-scene paired sweep, motion review of the integrated revisions and final recomposition remain separate checks.
