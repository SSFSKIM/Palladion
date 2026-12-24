# Many objects in one 3D scene: what it costs, and how a package should state a repeated object

Measured on 2026-12-24 on the 48th (459b41c0f), and on 2026-12-23 on the 47th (c904f6461), both on `palladion-l4`, a Tesla L4 beside 16 processors. **Drawing many copies no longer costs the GPU more than drawing few: at 4K with blur the raster takes 10 ms for 4,000, 16,000 or 64,000. The processors limit the video, sharp from about 4,000 moving objects on and with the blur that finished videos now have from about 2,000, because their work is done for each object in each frame. A repeated object needs a node of its own, whose copies are rows of a table that the GPU evaluates.** That node's format is settled in [A table of rows](../specs/2026-12-24-table-of-rows.md).

## The answer

- **The GPU hardly cares about the count.** The growth at 4K with blur is gone: eight steps of the raster took 27, 42 and 58 ms for 4,000, 16,000 and 64,000 copies on the 47th, and take 9.7, 9.8 and 10.7 now that solids are drawn as triangle numbers.
- **The processors do.** Each moving object costs 3.4–4.0 µs of processor time a frame, sharp, and each still one 2.2, as before. With a finished video's blur it is **30 µs** for a moving object, more than half as much again as plain steps cost (19).
- **The next limit is one function of the new blur.** To draw it from two views, the engine works out how far each object moves in the picture, 8.6 µs an object and frame, as much as all of describing it. So 16,000 blurred rocks take 35.7 ms a frame, of which the GPU needs 4.1, and are slower than with eight plain steps (21.9). Up to a few thousand objects the new blur is much faster.
- **An author feels the count first.** After an edit to one rock the picture comes in 0.85 s with 4,000 rocks, 3.1 s with 16,000 and 13.8 s with 64,000 (1.0, 3.5 and 14.7 on the 47th). First videos are 1.5 to 2.7 times as fast as they were, by the plan's smaller blocks.
- **Recommended, as before: a second node, for a field of copies.** Nothing measured now speaks against it, and the blur's cost for each object is one more that it removes. One node per object stays right for up to a thousand or two, or for objects that differ in more than numbers.

## What was measured

`perf/workloads/debris/scene.py` makes a field of rocks: `KIND:COUNT[,NAME=VALUE…]`. All fields have 1.28 million triangles and, by construction, cover the same share of the picture (68.3%), so two of them differ by one thing: the count (`copies:16000`), different meshes (`distinct:16000`), what moves, glass, one mesh of two million triangles among small ones (`mixed:`), or a cloud all round the camera, of which most is unseen (`view=inside`). They are eight seconds at 30 frames a second.

```
cmake --build --preset release --target palladion palladiond pld-ir pld-scene pld-frame-stages palladion_expr palladion_wire palladion_solve
tools/env python3 perf/workloads/debris/measure.py --out DIR            # every row, one at a time under the machine's lock
tools/env python3 perf/workloads/debris/measure.py --out DIR --table    # the tables at the end of this page
```

It resumes where it stopped, and `--fields SPEC… --rows REGEX --takes N` take a part. A row beside another program's work (over half a processor, or any on the GPU) is discarded; only the GPU's time of each pass is taken beside a build.

**Three shutters.** *Sharp* is one step. *Eight steps* draws the whole scene eight times and is the "blur" of the 47th's rows. *Two views* (`8v` in the rows) is what a finished video has since the 48th when nothing is said: two pictures of the scene, and each pixel's motion between them. Above 30,720 objects it isn't used, and the frame is drawn in eight steps.

**A cell is one take unless it says otherwise.** On the 47th, 32 pairs of values that time the same work twice agreed within 7%, and mostly within 3%. Both days' rows are from one boot of the machine; its GPU driver was loaded again between them. No row of the 47th was repeated on the second day: what the 48th didn't change (describing, sharp) came out up to 11% higher, so differences of that size say nothing.

## Which stage limits each scene

A frame of the video at 1080p, in ms, everything moving; 47th → 48th. "GPU" is the sum of its passes at the highest clocks. Two views have no figure for the 47th.

| scene | sharp | of it GPU | eight steps | of it GPU | two views | of it GPU | limited by (sharp / two views) |
|---|---|---|---|---|---|---|---|
| 1,000 copies | 1.13 → 1.21 | – | 13.7 → – | – | 4.06 | 4.0¹ | the GPU / the GPU |
| 2,560 copies | 1.21 | – | – | – | 5.35 | 3.8¹ | the GPU / the processors |
| 4,000 copies | 1.17 → 1.22 | 0.94 → 1.01 | 14.4 → 13.5 | 14.9 → 13.8 | 8.6 | 4.2 | both alike / the processors |
| 4,000 different meshes | 1.38 → 1.63 | 1.07 → 1.29 | 16.1 → 15.8 | 16.3 → 15.6 | 8.7 | 4.6 | the processors, a little / the processors |
| 16,000 copies | 3.89 → 4.05 | 0.99 → 1.05 | 20.8 → 21.9² | 15.6 → 14.7 | 35.7² | 4.1 | the processors |
| 16,000 different meshes | 4.66 → 5.62 | 1.13 → 1.50 | 27.6 → 39.2² | 16.0 → 16.2 | 38.3² | 4.5 | the processors |
| 16,000 still copies, the camera moves | 2.29 → 2.54 | 0.96 → 1.02 | 15.2 → 14.8 | 15.2 → 14.2 | 24.4 | 4.0 | the processors |
| 16,000 copies of which one moves, the camera still | 2.38 → 2.58 | 0.99 → 1.1¹ | 16.7 → – | 16.1 → – | 9.0 | 3.3¹ | the processors |
| 64,000 copies | 16.9 → 18.1 | 1.47 → 1.91 | 97.4 → 95.1 | 19.0 → 19.7 | as eight steps | | the processors |
| 4,000 around one mesh of 2 million triangles | 2.25 | 1.92 | 21.6 | 21.8 | 8.8 | 8.2 | the GPU, both |
| 16,000 around one mesh of 2 million triangles | 3.99 | 2.00 | 22.9 | 22.9 | 36.1 | 7.6 | the processors |

¹ From the running video, at the clocks it had. ² Two takes.

With every frame described and prepared before the clock starts, 16,000 copies take 1.16 ms sharp, 14.9 in eight steps and 5.1 from two views, and 4,000 take 1.13, 13.8 and 4.6. So the processors' work, and nothing else, makes up the difference.

At 4K, blurred:

| | eight steps, a frame | of it GPU | of it raster | two views, a frame | of it GPU |
|---|---|---|---|---|---|
| 4,000 copies | 45.8 → 41.4 | 48.5 → 36.4 | 27.4 → **9.7** | 12.4 | 12.6 |
| 16,000 copies | 60.5 → 37.3 | 64.8 → 38.2 | 42.0 → **9.8** | 37.6 | 14.9 |
| 64,000 copies | – | 83.7³ → 37.6 | 57.6³ → **10.7** | as eight steps | |

³ On the 47th with one call a mesh, the only form taken; at 16,000 that changed nothing (64.6 against 64.8 ms).

- **The raster's growth is gone**, and as the 47th's runs with one target masked had shown: writing colours and draw numbers together cost 27 to 58 ms, and either alone 9 to 17. Now it writes triangle numbers alone. The colour is worked out afterwards in compute, which takes 5 ms more than before in the pass that resolves (12.8 → 18.4 ms at 4,000, 13.9 → 19.2 at 16,000).
- **At 1080p the GPU gained little**: 7% less in eight steps, and sharp none (1.01 ms against 0.94 at 4,000).
- **One huge mesh among many small ones draws as it should.** A triangle's number is counted in chunks, which must shrink beside more than 2,046 small objects; 4,000 and 16,000 show no loss from it.
- **The new blur's cost for each object** is in `ShutterData` (`cpp/render/view3d/src/shutter.cpp`): on one thread 138 ms a frame for 16,000 moving rocks, where describing them takes 141. For still rocks and a moving camera it is 126, though those need no matrix of their own, so most of it is `longest_motion`, which clips the six faces of each object's box in turn to find the longest motion in the picture. That one number only sets the margin round the two views. A cheap bound for each object first, and clipping only for the few that could be the longest, should remove most of it; that is not tried. Where the camera and the object both stand still it is skipped, and 16,000 rocks take 9.0 ms.
- **16,000 different meshes in eight steps became slower**, 27.6 → 39.2 ms (37.2 and 41.2). The GPU's time is the same, and it is as slow with the frames described before: writing what the shaders read takes 28 ms a frame over all threads (7.7) and the draws' commands 115 (78). Not traced; the addresses of all meshes, which each step now writes for the shading, are where I would look. A finished video doesn't draw so unless it has more than 30,720 objects or asks for steps.
- **The video's plan comes first.** `palladion master` describes every frame before it draws one. The 48th's smaller blocks let all threads work at it: for 16,000 rocks 1.4 s of 3.0 sharp (5.3 of 7.0) and 3.8 of 14.0 with two views. The work itself is the same.
- **What moves**: everything that does not change is still rebuilt and hashed in each frame (`Writer::tier1_first`, `draw3d` and `tier1`, `cpp/scene/src/writer.cpp`): 16,000 still rocks are 11.7 ms on one thread, moving ones 36.7. `c12/n4-many-objects` works on objects that stand in runs which frames share.

### What is not seen

Measured on the 47th alone. 16,000 rocks all round the camera, all moving: 13,296 are never in the picture, 1,127 more are always behind others, and 1,577 are seen (from the entity ids of 21 frames at 4K). Taking the first two groups out of the package changes no pixel of the three frames compared, and gives the most that skipping them could ever win:

| 1080p, sharp / eight steps | all 16,000 | without what is outside | without what is hidden too |
|---|---|---|---|
| a frame, ms | 3.84 / 21.3 | 0.63 / 6.8 | 0.46 / 6.3 |
| processors, ms | 56 / 293 | 8.9 / 35 | 5.5 / 20 |
| GPU, ms | 0.64 / 6.9 | 0.41 / 6.2 | 0.38 / 5.8 |
| edit to picture, s | 3.1 | 0.57 | 0.35 |

- **Nothing is skipped.** With the camera turned away from all 16,000 rocks every one was still described and recorded, at 3.96 ms a frame.
- **Skipping is worth having only before the description.** Done after it, on the draws, it can save the encoding and 0.2–0.7 ms of GPU, and leaves most of the processors' time. For a field of copies the GPU can do it in the same dispatch that finds the places.
- **What is hidden is worth little**: 0.03 ms of GPU sharp and 0.4 in eight steps.

## What each form would cost

Processor time for each object in each frame, in µs, everything moving, at 1080p, for 16,000 objects on the 48th.

| stage | nodes, sharp | eight steps | two views | a field of copies |
|---|---|---|---|---|
| finding its place at every step | 0.81 | 4.4 | 4.4 | none, on the GPU; 0.012 a step from a table on a processor |
| the rest of describing: its record, bounds, hash | 1.5 | 4.3 | 4.4 | none |
| the renderer's records, and finding its mesh | 0.33 | 1.7 | 1.7 | none |
| how far it moves in the picture | – | – | **8.6** | none, on the GPU⁴ |
| writing what the shaders read | 0.09 | 0.42 | 0.20 | none, on the GPU |
| placing and encoding the draw | 0.33 | 2.0 | 0.84 | none |
| **all threads together, in the loop** | **3.8** | **19** | **31** | a constant for the field |
| the same for 4,000 | 3.4 | 13 | 30 | |
| the same for 16,000 that stand still, the camera moving | 2.3 | 8.1 | 21 | |
| the same, the camera still too⁵ | 2.2 | – | 8.1 | |

⁴ Not built: the margin needs a bound for the whole field, as the shadow fit does. ⁵ One rock of 16,000 moves.

(The stages are one thread's time alone; in the loop, on all threads, the same work costs up to 1.4 times as much. The 47th's figures: 3.6 sharp and 18 in eight steps for moving objects, 2.1 and 7.5 for still ones.)

Before the first frame, on the 47th, for each object: 125–170 µs of the script (nodes and wire), 55–65 µs of the build, 30 µs of opening, 1,310 bytes of package. A field replaces them by one numpy array for each property: about 13 numbers a copy, 52 bytes.

**Nodes that the engine draws together** remove the calls and nothing else. Built as a trial on the 47th (`scratch/heavy-3d-grouped`: consecutive draws of one mesh in one instanced call), it took a frame of 16,000 from 3.89 to 3.62 ms sharp and from 20.8 to 18.9 in eight steps; of 64,000 from 17.0 to 15.8 and from 97 to 94.

**A field removes them all**, since it is one record in the description and one node in the graph, whatever its count. What is left is to find the copies' places. On a processor, from a table of 12 columns, moving as the debris does: 0.8 ms for 64,000 copies sharp and 6.4 in eight steps, on one thread (`pld-frame-stages table 64000 8`), against 250 and 1,360 ms as nodes. On the GPU, by the engine's compiled expressions (0.13 ms for 2^20 evaluations that write 32 bytes each, [spike S5](2026-12-05-p1-s5-findings.md)), 64,000 copies at eight steps are 0.1–0.2 ms. That is an estimate from another kernel's rate: no kernel was built for it.

What a user waits for at 1080p, everything moving. Cells marked ~ are estimates: from the trial's frames that were described before and what the scene of ten rocks needs besides.

| | 4,000 | 16,000 | 64,000 | a field of 16,000, 64,000 |
|---|---|---|---|---|
| first video of 240 frames, sharp, s | 1.9 → 1.3 | 7.0 → 3.0 | 33 → 12.7 | ~0.6, ~0.7 |
| the same in eight steps, s | 7.7 → 4.8 | 26.6 → 10.5 | 127 → 47.7 | ~4.3, ~4.8 |
| **the same as a user gets it** (two views; 64,000 in steps), s | 3.4 | 14.0 | 47.7 | not estimated |
| the same video again, sharp / as a user gets it, s | 0.97 / 2.5 | 1.6 / 10.1 | 6.0 / 27.9 | |
| at 4K as a user gets it, first, s | 4.6 | 14.7 | – | |
| edit to picture, s | 0.96 → 0.85 | 3.5 → 3.1 | 14.7 → 13.8 | ~0.3 |
| the daemon's memory, sharp / blurred, GB | 1.4 / 1.7 | 2.5 / 3.7 | 5.6 / 10.5 | ~1 |

Of the 3.1 s after an edit with 16,000 rocks the script takes 1.0 (1.4 on the 47th), the build 0.7 (0.95), and the picture 1.35 (1.3).

## The form that I recommend

**A node for a field of copies, whose copies are rows of a table.** Its format is [A table of rows with columns](../specs/2026-12-24-table-of-rows.md), which took over and extended what this page proposed (a copy's own number, columns that are constant, sampled or a formula, the same table for 2D, letters and labels). What this measurement says to it:

- **Evaluate the columns on the GPU from the first version on**, as the format asks. Blur makes that more pressing: the shutter's two views want each copy's place at several moments and its motion between them, which as nodes is now the largest part of an object's cost.
- **What the engine decides on the processor from an object's place** needs an answer for the whole field: the bounds that fit a shadow map to the scene, the mean base colour of the automatic fill light, the tiles that a view resolves, and since the 48th the margin round the two views, which needs a bound on the longest motion.
- **A field needs no share of the limits on nodes**: 30,720 draws for the two views and 65,535 for a frame at all.
- **Draws that the GPU issues are not needed for this**: one call a mesh is 0.7–5.9 ms of encoding at 64,000 nodes and a constant for a field.

**Order.** (1) The cheap bound in `longest_motion`, which needs no format and helps every blurred scene of more than about 2,000 objects. (2) An object that did not change keeps its record and its hash (2.2 µs each a frame to nearly none). (3) The field. The first two stay worth having beside it, for objects that differ in more than numbers.

**When one node per object stops being comfortable:** for an edit, at about 4,000 objects (0.85 s to a picture; 3.1 s at 16,000). For a finished video at 1080p, at about 4,000 sharp and about 2,000 blurred, where the processors pass the GPU: 1,000 blurred objects take 4.1 ms a frame, all of it the GPU's, and 2,560 take 5.4, of which it needs 3.8. Above 30,720 a finished video falls back to eight steps, and above 65,535 it stops altogether.

## Faults and limits met

- **The two views' motions**, 8.6 µs an object and frame (above): new in the 48th.
- **16,000 different meshes in eight steps**, 27.6 → 39.2 ms (above): new in the 48th, not traced.
- **Unchanged objects are described again in every frame**, about 2.2 µs each sharp.
- **More than 65,535 objects are refused**, `cpp/render/view3d/src/prepare.cpp:444`: "tier1: more than 65535 mesh and card draws". The refusal is clear but late: the package builds and opens, and it does not say how many there are.
- **Different meshes delay the first video** beyond the plan and the drawing: 16,000 of them take 7.0 s sharp where copies take 3.0, and only 0.5 of the 4 s is drawing. Not traced.
- **An object costs more where there are more of them**: 3.1 µs a frame sharp at 1,000, 3.4 at 4,000, 3.8 at 16,000 and 4.0 at 64,000.
- **Memory**: at 64,000 in eight steps the daemon holds 10.5 GB, and the GPU 12 GB. Two views take 9 GB of the GPU at 1080p, and 13 at 4K. Nothing failed for it.
- Repaired since the first measurement: the plan's blocks, and colours and draw numbers written together at 4K.

## Beside other work

From 3d-light, on the same machine at 1080p, one view, on the 47th: building the ray structure over 16,000 moving rocks takes 0.7 ms, tracing 5 ms for a sun and 15 for three large lamps, since nearly every tile holds an edge. A shadow map costs by moving triangles and not by objects: a sun is 2 ms with 128,000 moving triangles and 10 with 1.28 million. So for 16,000 rocks the lights cost several times the picture itself (1.0 ms), on the GPU, and none of that depends on how the copies are stated.

## Not measured

- **Metal**: nothing.
- On the 48th: the cloud all round the camera, glass, one rock in ten moving, 64,000 different meshes, ten rocks. Their rows are the 47th's.
- Two views just below 30,720 objects, and the step from them to eight steps: the fallback above that count is read from the code (`shutter_draws`).
- 16,000 objects with a quarter and four times the triangles; the cloud with 64,000 rocks.
- The field itself: nothing of it was built. Its GPU evaluation is an estimate, and what the shadow fit, the fill light and the margin need of the copies' places is not designed.
- The covered share is equal by construction. In the pictures it was measured for one field only, the cloud (69.4%).

## All rows

The raw rows are beside this page, in [`2026-12-23-many-objects-3d/`](2026-12-23-many-objects-3d/). Of the 48th: `48th.jsonl`, whose tables follow (steps `8v`: two views). Of the 47th: `rows.jsonl`, `trial.jsonl` with one call a mesh, `blocks.jsonl` with the 48th's blocks, `targets.jsonl` with one of the two targets masked; `measure.py --out DIR --table` prints theirs from a directory that holds one of them as `rows.jsonl`.

### Before the first frame

| field | nodes, s | wire, s | script MB | wire MB | build, s | package MB | open, ms |
|---|---|---|---|---|---|---|---|
| copies:16000,moving=1 | – | – | – | – | – | – | 436 |
| copies:16000,moving=0,camera=moves | – | – | – | – | – | – | 192 |

### A frame on one thread, ms (no GPU)

| field | steps | describe | of it sealing | graph | frame data | motions of two views | records MB | description MB | a worker's MB |
|---|---|---|---|---|---|---|---|---|---|
| copies:4000,moving=1 | 8v | 26.4 | 3.01 | 0.333 | 6.28 | 34.3 | 7.68 | 3.26 | 11.1 |
| copies:16000,moving=1 | 1 | 36.7 | 5.37 | 0.29 | 5.27 | – | 3.84 | 5.89 | 30.8 |
| copies:16000,moving=1 | 8 | 138 | 11.9 | 2.29 | 27.7 | – | 30.7 | 13.1 | 44.1 |
| copies:16000,moving=1 | 8v | 141 | 11.8 | 1.65 | 27.9 | 138 | 30.7 | 13.1 | 44.1 |
| copies:16000,moving=0,camera=moves | 1 | 11.7 | 4.56 | 0.28 | 4.5 | – | 3.84 | 5.89 | 0.0108 |
| copies:16000,moving=0,camera=moves | 8 | 22.5 | 4.63 | 0.423 | 27.4 | – | 30.7 | 13.1 | 0.014 |
| copies:16000,moving=0,camera=moves | 8v | 23 | 4.67 | 0.404 | 27.7 | 126 | 30.7 | 13.1 | 0.014 |

### Describing every frame of the shot before the first is drawn (the plan of a video), ms of a frame

| field | steps | CPU, 1 thread | of it moving the objects | CPU, 2 threads | CPU, all threads | wall, 2 threads | wall, all threads |
|---|---|---|---|---|---|---|---|
| copies:16000,moving=1 | 1 | 36.3 | 13 | 31.3 | 45.3 | 17.4 | 3.56 |
| copies:16000,moving=1 | 8 | 133 | 70.3 | 135 | 191 | 68.8 | 13.8 |
| copies:16000,moving=0,camera=moves | 1 | 10.8 | 0.0049 | 12.2 | 22.7 | 6.16 | 1.6 |
| copies:16000,moving=0,camera=moves | 8 | 18.7 | 0.0158 | 22 | 41.4 | 11 | 2.89 |

### A frame in the loop, ms

| field | size | steps | a frame | described before | pool's CPU | write | place + encode | GPU | of it raster | GPU MHz | frames' GPU MB | meshes' GPU MB |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| copies:4000,moving=1 | 1080p | 1 | 1.22 | 1.13 | 13.7 | 0.266 | 1.39 | 1.01 | 0.444 | 1,515 | 1,572 | 0.0269 |
| copies:4000,moving=1 | 1080p | 8 | 13.5 | 13.8 | 50.9 | 1.43 | 7.88 | 13.8 | 5.09 | 1,290 | 11,780 | 0.0269 |
| copies:4000,moving=1 | 1080p | 8v | 8.64 | 4.55 | 120 | 0.755 | 3.77 | 4.16 | 2.09 | 1,785 | 5,382 | 0.0269 |
| copies:4000,moving=1 | 4k | 8 | 41.4 | – | 47.3 | 1.4 | 7.2 | 36.4 | 9.73 | 1,185 | 9,086 | 0.0269 |
| copies:4000,moving=1 | 4k | 8v | 12.4 | – | 94.4 | 0.675 | 3.19 | 12.6 | 4.31 | 1,365 | 12,030 | 0.0269 |
| copies:16000,moving=1 | 1080p | 1 | 4.05 | 1.16 | 60.1 | 1.41 | 5.35 | 1.05 | 0.463 | 1,987 | 1,570 | 0.00691 |
| copies:16000,moving=1 | 1080p | 8 | 21.9 | 14.9 | 303 | 6.79 | 32 | 14.7 | 5.32 | 1,698 | 11,810 | 0.00691 |
| copies:16000,moving=1 | 1080p | 8v | 35.7 | 5.07 | 503 | 3.22 | 13.5 | 4.11 | 1.95 | 975 | 5,520 | 0.00691 |
| copies:16000,moving=1 | 4k | 8 | 37.3 | – | 255 | 5.54 | 24.4 | 38.2 | 9.76 | 1,155 | 9,765 | 0.00691 |
| copies:16000,moving=1 | 4k | 8v | 37.6 | – | 512 | 3.03 | 14.4 | 14.9 | 4.98 | 1,897 | 10,900 | 0.00691 |
| copies:64000,moving=1 | 1080p | 1 | 18.1 | – | 254 | 3.67 | 15.1 | 1.91 | 1.27 | 855 | 1,343 | 0.00179 |
| copies:64000,moving=1 | 1080p | 8 | 95.1 | – | 1,362 | 24.9 | 119 | 19.7 | 10.1 | 2,025 | 11,480 | 0.00179 |
| copies:16000,moving=0,camera=moves | 1080p | 1 | 2.54 | 1.16 | 36.3 | 1.5 | 4.95 | 1.02 | 0.448 | 1,860 | 1,641 | 0.00691 |
| copies:16000,moving=0,camera=moves | 1080p | 8 | 14.8 | 14.6 | 130 | 6.02 | 27.3 | 14.2 | 5.11 | 1,275 | 11,440 | 0.00691 |
| copies:16000,moving=0,camera=moves | 1080p | 8v | 24.4 | 4.95 | 341 | 3.42 | 11 | 3.98 | 1.92 | 1,245 | 5,520 | 0.00691 |
| mixed:4000,moving=1 | 1080p | 1 | 2.25 | – | 11.4 | 0.222 | 1.25 | 1.92 | 1.24 | 1,320 | 1,641 | 168 |
| mixed:4000,moving=1 | 1080p | 8 | 21.6 | – | 50 | 1.42 | 7.04 | 21.8 | 11.7 | 1,245 | 11,540 | 168 |
| mixed:4000,moving=1 | 1080p | 8v | 8.76 | – | 118 | 0.707 | 3.73 | 8.24 | 5.93 | 1,410 | 5,382 | 168 |
| mixed:16000,moving=1 | 1080p | 1 | 3.99 | – | 59.5 | 1.04 | 4.36 | 2 | 1.29 | 1,770 | 1,356 | 168 |
| mixed:16000,moving=1 | 1080p | 8 | 22.9 | – | 294 | 6.02 | 29.6 | 22.9 | 12.1 | 1,215 | 11,740 | 168 |
| mixed:16000,moving=1 | 1080p | 8v | 36.1 | – | 507 | 3.07 | 13 | 7.6 | 5.12 | 1,710 | 5,175 | 168 |
| distinct:16000,moving=1 | 1080p | 1 | 5.62 | 1.71 | 77.9 | 1.12 | 14.6 | 1.5 | 0.653 | 1,995 | 1,358 | 111 |
| distinct:16000,moving=1 | 1080p | 8 | 39.2 | 35.7 | 416 | 27.6 | 115 | 16.2 | 5.69 | 1,800 | 11,810 | 111 |
| distinct:16000,moving=1 | 1080p | 8v | 38.3 | – | 540 | 3.16 | 28.1 | 4.5 | 2.28 | 818 | 5,520 | 111 |
| distinct:4000,moving=1 | 1080p | 1 | 1.63 | 1.44 | 16.1 | 0.281 | 3.29 | 1.29 | 0.609 | 1,552 | 1,641 | 108 |
| distinct:4000,moving=1 | 1080p | 8 | 15.8 | 15.8 | 69.5 | 4.38 | 18.8 | 15.6 | 5.64 | 1,155 | 11,780 | 108 |
| distinct:4000,moving=1 | 1080p | 8v | 8.71 | – | 123 | 0.744 | 6.69 | 4.56 | 2.3 | 1,837 | 5,382 | 108 |
| copies:16000,moving=one | 1080p | 1 | 2.58 | – | 35.6 | 1.41 | 5.22 | – | – | 1,890 | 1,641 | 0.00691 |
| copies:16000,moving=one | 1080p | 8v | 8.97 | – | 130 | 4.65 | 17.7 | – | – | 1,995 | 7,935 | 0.00691 |
| copies:1000,moving=1 | 1080p | 1 | 1.21 | – | 3.06 | 0.108 | 0.51 | – | – | 1,522 | 1,692 | 0.107 |
| copies:1000,moving=1 | 1080p | 8v | 4.06 | – | 22.1 | 0.21 | 1.33 | – | – | 1,350 | 8,029 | 0.107 |
| copies:2560,moving=1 | 1080p | 1 | 1.21 | – | 7.93 | 0.188 | 0.948 | – | – | 1,485 | 1,637 | 0.0422 |
| copies:2560,moving=1 | 1080p | 8v | 5.35 | – | 74.6 | 0.519 | 3.18 | – | – | 1,515 | 7,377 | 0.0422 |

### What a user waits for, s

| field | size | steps | video (240 frames), first | of it the plan | again | renderer | daemon MB | GPU MB | first picture | after a colour edit | after a move |
|---|---|---|---|---|---|---|---|---|---|---|---|
| copies:4000,moving=1 | 1080p | 1 | 1.28 | 0.301 | 0.972 | loop | 1,378 | 2,482 | 0.915 | 0.854 | 0.856 |
| copies:4000,moving=1 | 1080p | 8 | 4.78 | 0.899 | 3.65 | loop | 1,962 | 12,306 | – | – | – |
| copies:4000,moving=1 | 1080p | 8v | 3.42 | 0.902 | 2.5 | loop | 1,724 | 9,113 | – | – | – |
| copies:4000,moving=1 | 4k | 8 | 10.3 | 0.905 | 9.97 | loop | 2,429 | 13,108 | – | – | – |
| copies:4000,moving=1 | 4k | 8v | 4.64 | 0.92 | 3.72 | loop | 2,232 | 13,144 | – | – | – |
| copies:16000,moving=1 | 1080p | 1 | 3.03 | 1.38 | 1.63 | loop | 2,454 | 2,545 | 3.43 | 3.11 | 3.09 |
| copies:16000,moving=1 | 1080p | 8 | 10.5 | 3.95 | 6.2 | loop | 4,185 | 12,306 | – | – | – |
| copies:16000,moving=1 | 1080p | 8v | 14 | 3.82 | 10.1 | loop | 3,684 | 9,240 | – | – | – |
| copies:16000,moving=1 | 4k | 8 | 14.7 | 4 | 11.3 | loop | 4,392 | 13,120 | – | – | – |
| copies:16000,moving=1 | 4k | 8v | 14.7 | 3.93 | 10.7 | loop | 4,070 | 13,128 | – | – | – |
| copies:64000,moving=1 | 1080p | 1 | 12.7 | 6.45 | 6.02 | loop | 5,610 | 2,749 | 14 | 13.8 | 13.9 |
| copies:64000,moving=1 | 1080p | 8 | 47.7 | 18.3 | 27.9 | loop | 10,456 | 12,306 | – | – | – |
| copies:16000,moving=0,camera=moves | 1080p | 1 | 1.66 | 0.562 | 1.09 | loop | 1,668 | 2,529 | 1.6 | 1.51 | 1.5 |
| copies:16000,moving=0,camera=moves | 1080p | 8v | 7.59 | 0.895 | 6.71 | loop | 3,024 | 9,240 | – | – | – |
| distinct:16000,moving=1 | 1080p | 1 | 6.98 | 1.45 | 2.09 | loop | 2,545 | 3,564 | – | – | – |
| distinct:16000,moving=1 | 1080p | 8v | 18.4 | 3.89 | 11 | loop | 3,843 | 10,295 | – | – | – |
| distinct:4000,moving=1 | 1080p | 1 | 2.28 | 0.346 | 1.07 | loop | 1,440 | 2,740 | – | – | – |
| distinct:4000,moving=1 | 1080p | 8v | 4.52 | 0.965 | 2.66 | loop | 1,729 | 9,366 | – | – | – |
| copies:16000,moving=one | 1080p | 1 | 1.52 | 0.567 | 0.747 | loop | 1,628 | 2,593 | 1.58 | 1.53 | 1.49 |
| copies:16000,moving=one | 1080p | 8v | 3.67 | 0.883 | 2.55 | loop | 2,976 | 9,358 | – | – | – |
