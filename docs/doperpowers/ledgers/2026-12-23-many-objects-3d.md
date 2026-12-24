# Many objects in one 3D scene: what it costs, and how a package should state a repeated object

Measured on 2026-12-23 at the closed 47th (c904f6461) on `palladion-l4`, a Tesla L4 beside 16 processors. **From about 4,000 moving objects on, the processors limit the video and not the GPU. Their work is done for each object in each frame, so drawing copies together saves less than a tenth of it. A repeated object needs a node of its own, whose copies are rows of a table and whose places the GPU can compute.**

## The answer

- **The GPU hardly cares.** 64,000 moving rocks of one mesh and 1.28 million triangles take 1.0 ms of GPU a frame at 1080p, and 17 ms with the owner's motion blur (eight shutter steps), when they are drawn in one call. 4,000 rocks of the same triangles take 0.9 and 14.9.
- **The processors do.** Each moving object costs 3.2–3.9 µs of processor time a frame, sharp, and 13–22 µs with blur; one that stands still costs 2.1 and 7.5, because every object is described, hashed and written again in every frame.
- **An author feels it first.** After an edit to one rock the preview shows a picture in 1.0 s with 4,000 rocks, 3.5 s with 16,000 and 14.7 s with 64,000. Of the 3.5 s the script takes 1.4, the build 0.95 and the picture 1.3.
- **Recommended: a second node, for a field of copies** (below). One node per object stays right for up to a thousand or two (1,577 give a picture 0.35 s after an edit), or for objects that differ in more than numbers. For those, two repairs that change no format are worth having: an unchanged object keeps its record from the frame before, and consecutive draws of one mesh share a call.

## What was measured

`perf/workloads/debris/scene.py` makes a field of rocks: `KIND:COUNT[,NAME=VALUE…]`. All fields have 1.28 million triangles and, by construction, cover the same share of the picture (68.3%), so two of them differ by one thing: the count (`copies:16000`), different meshes (`distinct:16000`), what moves, glass, one mesh of two million triangles among small ones (`mixed:`), or a cloud all round the camera, of which most is unseen (`view=inside`). They are eight seconds at 30 frames a second.

```
cmake --build --preset release --target palladion palladiond pld-ir pld-scene pld-frame-stages palladion_expr palladion_wire palladion_solve
tools/env python3 perf/workloads/debris/measure.py --out DIR            # every row, 12 minutes of the machine at a time
tools/env python3 perf/workloads/debris/measure.py --out DIR --table    # the tables at the end of this page
```

It resumes where it stopped, and `--fields SPEC… --rows REGEX --takes N` take a part. A row beside another program's work (over half a processor, or any on the GPU) is discarded. Run it again once `L3`, the new form of shading, has landed.

**A cell is one take unless it says otherwise.** In 32 pairs of values that time the same work twice (the trial's descriptions, a camera that moves or not) the two agree within 7%, and mostly within 3%. "Sharp" is one shutter step; "blur" is `--shutter-angle 180`, eight steps.

## Which stage limits each scene

A frame of the video at 1080p, everything moving. "Without its description" is the same run with every frame described and prepared before the clock starts: the test of the claim that describing limits it.

| scene | a frame, ms: sharp / blur | of it GPU | without its description | limited by |
|---|---|---|---|---|
| 10 copies | 1.02 / 12.7 | 0.80 / 12.9 | – | the GPU |
| 1,000 copies | 1.13 / 13.7 | 1.07 / 13.9 | – | the GPU |
| 4,000 copies | 1.17 / 14.4 | 0.96 / 14.7 | 1.02 / 14.9 | both alike / the GPU |
| 4,000 different meshes | 1.38 / 16.1 | 1.09 / 16.2 | 1.23 / 16.4 | the processors, a little / the GPU |
| 16,000 copies | 3.89 / 20.8 | 1.00 / 15.5 | 1.10 / 15.7 | the processors |
| 16,000 different meshes | 4.66 / 27.6 | 1.16 / 16.3 | 1.25 / 17.0 | the processors |
| 16,000 copies that stand still, the camera moves | 2.29 / 15.2 | 0.98 / 15.1 | 1.09 / 15.1 | the processors / the GPU |
| 64,000 copies | 17.0 / 97.4 | 1.75 / 20.8 | 2.27 / 25.3 | the processors |
| 64,000 different meshes | 22.2 / – | 1.68 / 23.0 | – / 34.6 | the processors |
| 16,000 copies, three in ten of glass | 4.05 / 22.9 | 2.92 / 23.8 | – | the processors / the GPU |
| 1,000 around one mesh of 2 million triangles | 2.42 / 25.0 | 2.36 / 25.1 | – | the GPU |
| 64,000 copies, one call a mesh (trial) | 15.8 / 93.8 | 1.04 / 16.9 | 1.20 / 17.9 | the processors |

- **The video's plan comes first.** `palladion master` describes every frame before it draws one (`describe_frames`, `cpp/daemon/jobs/src/frame_keys.cpp`), and did it in blocks of 128 frames, so on two threads for a video of 240. For 16,000 rocks that is 5.3 of 7.0 s sharp and 20.1 of 26.6 s with blur. The blocks of the 48th (f773b24bd), on the same machine: 1.4 of 3.0 s, and 3.8 of 10.2 s. The processor time of the plan is the same as a frame's description, 45–200 ms a frame for 16,000 over all threads: the repair spreads the work, and does not remove it.
- **Different meshes cost more than copies, but not much**: 4.7 against 3.9 ms a frame at 16,000, for 111 MB of meshes on the GPU. The first video is another 3 s later (10.7 s against 7.0), and that time is neither the plan nor drawing; it was not traced.
- **What moves**: 16,000 rocks with one of them moving are described in 10 ms on one thread, as with a moving camera alone, though moving that one takes 0.005 ms. Everything else is rebuilding and hashing records that did not change (`Writer::tier1_first`, `draw3d` and `tier1`, `cpp/scene/src/writer.cpp`). One rock in ten moving: 13 ms. All: 34.
- **4K with blur is limited by the GPU at 4,000 and 16,000, and the count shows on the GPU**: 48.5 ms for 4,000 rocks, 64.8 for 16,000, 83.7 for 64,000 (the last with one call a mesh). The cause is that the raster writes colours and draw numbers together (`view.cpp`, the pipeline `view3d.opaque`), as runs with one of the two masked show. Its eight steps take:

  | raster, 4K, blur, ms | 4,000 | 16,000 | 64,000 |
  |---|---|---|---|
  | both targets | 27 | 42 | 58 |
  | colours alone | 15 | 16 | 17 |
  | draw numbers alone | 9.8 | 9.9 | 8.5 |

  Neither grows with the count; the pair does. Why the hardware does that I have not found. `L3` writes numbers alone (`id_step::pipeline` on its branch), so it should remove the growth and most of the time: the first thing to look at when these rows are run again. One call a mesh changes nothing here (64.6 against 64.8 ms).

### What is not seen

16,000 rocks all round the camera, all moving: 13,296 are never in the picture, 1,127 more are always behind others, and 1,577 are seen (from the entity ids of 21 frames at 4K). Taking the first two groups out of the package changes no pixel of the three frames compared, and gives the most that skipping them could ever win:

| 1080p, sharp / blur | all 16,000 | without what is outside | without what is hidden too |
|---|---|---|---|
| a frame, ms | 3.84 / 21.3 | 0.63 / 6.8 | 0.46 / 6.3 |
| processors, ms | 56 / 293 | 8.9 / 35 | 5.5 / 20 |
| GPU, ms | 0.64 / 6.9 | 0.41 / 6.2 | 0.38 / 5.8 |
| first video, s | 6.6 / 26.0 | 1.0 / 4.2 | 0.77 / 3.0 |
| edit to picture, s | 3.1 | 0.57 | 0.35 |

- **Nothing is skipped today.** No code tests an object against the picture, and with the camera turned away from all 16,000 rocks every one is still described and recorded, at 3.96 ms a frame.
- **Skipping is worth having only before the description.** Done after it, on the draws, it can save the encoding and 0.2–0.7 ms of GPU, and leaves most of the processors' time. For a field of copies the GPU can do it in the same dispatch that finds the places.
- **What is hidden is worth little**: 0.03 ms of GPU sharp and 0.4 with blur.

## What each form would cost

Processor time for each object in each frame, in µs, everything moving, measured in the frame loop at 1080p. The two columns are 16,000 and 64,000 objects.

| stage | today, sharp | today, blur | (a) nodes, grouped by the engine | (b) a field of copies |
|---|---|---|---|---|
| finding its place at every step | 0.82, 0.94 | 4.8, 6.5 | the same | none, on the GPU; 0.012 a step from a table on a processor |
| the rest of describing: its record, bounds, hash | 1.3, 1.6 | 4.1, 4.4 | the same; for an object that stands still, none if its record is kept | none |
| the renderer's records, and finding its mesh | 0.28, 0.38 | 1.7, 3.1 | the same | none |
| writing what the shaders read | 0.08, 0.05 | 0.31, 0.31 | the same | none, on the GPU |
| placing and encoding the draw | 0.33, 0.24 | 2.0, 1.8 | 0.03, 0.02 sharp; 0.17, 0.10 blur | none |
| **all threads together, in the loop** | **3.6, 3.9** | **18, 22** | **3.3, 3.7** sharp; **16, 20** blur (trial) | a constant for the field |

(The stages are one thread's time alone; in the loop, on all threads, the same work costs up to 1.4 times as much.)

Before the first frame, for each object: 125–170 µs of the script (nodes and wire), 55–65 µs of the build, 30 µs of opening, 1,310 bytes of package. (b) replaces them by one numpy array for each property: about 13 numbers a copy, 52 bytes.

**(a) removes the calls and nothing else.** Built as a trial (`scratch/heavy-3d-grouped`: consecutive draws of one mesh in one instanced call), it takes a frame of 16,000 from 3.89 to 3.62 ms sharp and from 20.8 to 18.9 with blur; of 64,000 from 17.0 to 15.8 and from 97 to 94. It does help the GPU at 64,000, where so many calls had begun to cost it 0.7 ms sharp and 4 with blur.

**(b) removes them all**, since a field is one record in the description and one node in the graph, whatever its count. What is left is to find the copies' places. On a processor, from a table of 12 columns, moving as the debris does: 0.8 ms for 64,000 copies sharp and 6.4 with blur, on one thread (`pld-frame-stages table 64000 8`), against 250 and 1,390 ms today. On the GPU, by the engine's compiled expressions (0.13 ms for 2^20 evaluations that write 32 bytes each, [spike S5](2026-12-05-p1-s5-findings.md)), 64,000 copies at eight steps are 0.1–0.2 ms. That is an estimate from another kernel's rate: no kernel was built for it.

What a user waits for at 1080p, 16,000 and 64,000 rocks, all moving. Cells marked ~ are estimates: the plan from its measured time on 16 threads, (b) from the trial's frames that were described before and what the scene of ten rocks needs besides (0.27 s for an edit, 0.59 and 3.6 s for the first video).

| | today | with the 48th's blocks | and (a) | (b) |
|---|---|---|---|---|
| first video of 240 frames, sharp, s | 7.0, 33 | 3.0, ~10 | ~3.0, ~9.6 | ~0.6, ~0.7 |
| the same with blur, s | 27, 127 | 10.2, ~50 | ~9.8, ~47 | ~4.3, ~4.8 |
| the same video again, sharp / blur, s | 1.6 / 6.2, 6.3 / 28 | the same | 1.6 / 5.7, 5.9 / 26 | ~0.4 / 3.9, ~0.4 / 4.5 |
| edit to picture, s | 3.5, 14.7 | the same | the same | ~0.3 |
| package, MB | 21, 84 | the same | the same | ~1, ~3.5 |
| the daemon's memory, sharp / blur, GB | 2.0 / 3.6, 5.2 / 9.9 | the same | the same | ~1 |

**At 100,000 copies** the trial draws a frame that was described before in 1.6 ms sharp and 22.7 with blur (2 million triangles): what a field of that size would take. As nodes, the same 100,000 take 200 s for the first video with blur, and 45 of 55 s of the sharp one are the plan.

## The form that I recommend

**A node for a field of copies** (`Copies` here; the name is open):

- **What is copied**: a list of subtrees, and for each copy which of them. A subtree may hold several meshes and surfaces, and may move or deform as one: all copies are then in the same pose. A copy with a phase of its own in a deforming subtree is refused by name at first.
- **Which copy it is**: a whole number the author gives (the row number if none). Picking, seeds and matching from frame to frame use it, never the row. The entity buffer gets a range of ids for the field.
- **Its place**: position, turn, size and whether it is shown, as separate columns, so that only what moves is stated again. Each column is one of three things: constants; samples per frame, which is what a simulation writes; or a formula (`ExprIR`) of the copy's number, its columns and time. The formula covers motion without a byte a frame, and every shutter step by itself.
- **Its look**: named columns of a stated width (colour, opacity, metalness, roughness, emission) that the material reads at the surface point, as it reads the texture coordinates. `casts_shadows` and the range of `color_by` stay the surface's, so all copies share them unless a column says otherwise.
- **Reading one copy**: `field[i].position` gives the expression of that copy, for a label or a camera.

**Why it serves what comes later:**
- *Rays and paths.* The acceleration structure takes one matrix a copy, which is the same table; the subtree's own structure is built once. A path tracer reads the same columns at a hit.
- *Simulation.* The solver's output is the samples per frame, one resource by hash for each step; ids that come and go are the copies' numbers with "shown".
- *Data with attributes.* A column is a name, a width and one of three sources, keyed by an author's number. That is the crossings map's row "attributed, time-sampled data" for instances, and points and curves should use the same definition when they come, so it belongs in the schema once and not inside this node.
- *Film scale.* Two million triangles stay one mesh and never enter a frame's description again.
- It is OpenUSD's `PointInstancer` in all but the formula: prototypes as subtrees, `protoIndices`, 64-bit ids, positions, orientations and scales apart (32 bytes against 64 for a matrix, for their reason: sampling only what moves), visibility by id, and primvars a copy. So an import is a copy of columns. What USD has and I leave out at first: velocities, since blur evaluates the formula at the shutter's steps, or interpolates samples of the same number.

**The GPU must be able to find the places itself**, and most of what that needs exists. `engine.expr_surface` (`cpp/render/exprnodes`) already evaluates an `ExprIR` graph over a grid as a graph node of its own, keyed by the kernel, the constants of the frame and nothing else, for every shutter step, on both backends, and `view3d` reads its product in the vertex stage. Three things are missing: (1) its inputs are two grid coordinates and constants of the frame, and the copies' columns are neither, so a leaf "column k of this copy" is needed, in the evaluator for the processor too (`Sampled`, which reads a resource, is refused on the GPU today); (2) it writes exactly three outputs with their derivatives, and a place is seven to ten without any; (3) it computes in 32 bits, so the field's copies must be placed in the field's own space, and the way from there to the camera stays in 64 as today. A formula of long times (a fast turn after an hour) loses a fraction of a milliradian; that is the author's to wrap.

**What the engine decides on the processor from an object's place today** needs an answer for each copy, and I have not designed them: the bounds that fit a shadow map to the scene, the area-weighted base colour of the automatic fill light (each copy counts with its own size), and the tiles that a view resolves. Intervals of the formula over its columns give a bound for the first and the last.

**3D alone:** the place as a 3D transform, the subtree of meshes, the ray structure. **The same for 2D:** the columns, the numbers, the three sources of a column, the formula on the GPU. Ten thousand flat shapes are said to take 288 ms today (palladion-architecture-design's figure, not measured here), so the 2D child should take the same table and not make another; its paint order is the copies' order, which 3D does not have.

**Order.** (1) In any case and soon: the 48th's blocks; an object that did not change keeps its record and its hash (16,000 still objects: 2.1 µs each a frame to nearly none); and `L3`, for the two targets at 4K. (2) The field with constant columns and samples per frame, evaluated on the processor: it already removes the script's, the build's and the description's cost. (3) The formula on the GPU. (4) Draws that the GPU issues are not needed for this: one call a mesh is 0.7–5.9 ms of encoding at 64,000 nodes and a constant for a field.

**When one node per object stops being comfortable:** for an edit, at about 4,000 objects (1.0 s to a picture; 3.5 s at 16,000). For a finished video at 1080p, at about 4,000 sharp, and somewhere between 4,000 and 16,000 with blur, where the processors pass the GPU. Above 65,535 it stops altogether.

## Faults and limits met

- **The plan's blocks** (above): repaired in the 48th.
- **Unchanged objects are described again in every frame**, 2.1 µs each sharp: `Writer::tier1_first`, `draw3d` and `tier1`, `cpp/scene/src/writer.cpp`.
- **More than 65,535 objects are refused**, `cpp/render/view3d/src/prepare.cpp:382`: "tier1: more than 65535 mesh and card draws". The refusal is clear but late: the package builds and opens, and it does not say how many there are. The limit is a transparent fragment's 16 bits; opaque objects need none (the trial drew 100,000 of them with the check moved).
- **Different meshes delay the first video** by about 0.2 ms each beyond the plan and the drawing: 3 s for 16,000, 14 s for 64,000. Not traced; the loop alone (`pld-frame-stages`) does not show it.
- **An object costs more where there are more of them**: describing takes 2.1 µs each at 16,000 and 2.5 at 64,000, sharp, and 8.8 and 10.9 with blur; the records with blur 1.7 and 3.1.
- **Memory**: at 64,000 with blur the daemon holds 9.9 GB, and the GPU 12 GB, or 16 GB with different meshes. Nothing failed for it.
- **Colours and draw numbers together at 4K** (above).

## Beside other work

From 3d-light, on the same machine at 1080p, one view: building the ray structure over 16,000 moving rocks takes 0.7 ms, tracing 5 ms for a sun and 15 for three large lamps, since nearly every tile holds an edge. A shadow map costs by moving triangles and not by objects: a sun is 2 ms with 128,000 moving triangles and 10 with 1.28 million. So for 16,000 rocks the lights cost several times the picture itself (1.0 ms), on the GPU, and none of that depends on how the copies are stated.

## Not measured

- **Metal**: nothing. The programs are built on the mini, and the job still waited behind a landing when this was written.
- **One mesh of two million triangles among more than a thousand small objects** (`mixed:4000`, `16000`). By `L3`'s code, a triangle's number is counted in chunks as large as the largest mesh needs, 2^21 for that body, so beside more than 2,046 small objects the chunk must shrink: 1,000, which was run, lies below that, 4,000 and 16,000 above. They wait for `L3` in any case: today's form has no such numbers.
- The two-view form of blur on both sides of its 30,720 draws; 16,000 objects with a quarter and four times the triangles; the cloud with 64,000 rocks. The rows are in the plan.
- The field itself: no form of (b) was built. Its GPU evaluation is an estimate, and what the shadow fit and the fill light need of the copies' places is not designed.
- The covered share is equal by construction. In the pictures it was measured for one field only, the cloud (69.4%).
- `--takes` was 1: beyond the 32 pairs above, a cell stands alone.

## All rows

The raw rows are beside this page, in [`2026-12-23-many-objects-3d/`](2026-12-23-many-objects-3d/): `rows.jsonl` at the 47th, `trial.jsonl` with one call a mesh, `blocks.jsonl` with the 48th's blocks, `targets.jsonl` with one of the two targets masked.

### Before the first frame

| field | nodes, s | wire, s | script MB | wire MB | build, s | package MB | open, ms |
|---|---|---|---|---|---|---|---|
| copies:4000,moving=1 | 0.428 | 0.236 | 144 | 4.6 | 0.219 | 5.26 | 114 |
| distinct:4000,moving=1 | 0.432 | 0.383 | 239 | 36.2 | 0.391 | 36.9 | 170 |
| copies:16000,moving=1 | 1.97 | 0.745 | 321 | 18.4 | 0.887 | 21 | 486 |
| distinct:16000,moving=1 | 1.95 | 1 | 435 | 52.7 | 1.1 | 55.4 | 573 |
| copies:16000,moving=0,camera=moves | 0.96 | 0.383 | 162 | 5.06 | 0.312 | 7.56 | 196 |
| copies:16000,moving=one | 0.964 | 0.39 | 161 | 5.06 | 0.314 | 7.56 | 195 |
| copies:16000,moving=0.1 | 1.06 | 0.444 | 175 | 6.39 | 0.38 | 8.9 | 222 |
| copies:16000,moving=1,camera=moves | 2 | 0.745 | 324 | 18.4 | 0.873 | 21 | 487 |
| copies:64000,moving=1 | 7.97 | 3.26 | 1,041 | 73.5 | 4.18 | 84 | 1,985 |
| distinct:64000,moving=1 | 8.14 | 3.66 | 1,158 | 117 | 4.45 | 127 | 2,108 |
| copies:16000,moving=1,view=inside | 1.75 | 0.671 | 731 | 14.9 | 0.746 | 17.5 | 433 |
| copies:16000,moving=1,view=inside,drop=outside | 0.27 | 0.102 | 731 | 2.52 | 0.124 | 2.97 | 66.6 |
| copies:16000,moving=1,view=inside,drop=unseen | 0.145 | 0.0595 | 731 | 1.47 | 0.0682 | 1.73 | 38.8 |
| copies:16000,moving=1,camera=away | – | – | – | – | 0.898 | 21 | 490 |
| copies:16000,moving=1,glass=0.3 | – | – | – | – | 0.883 | 21.2 | 486 |
| mixed:1000,moving=1 | – | – | – | – | 0.289 | 49.3 | – |

### A frame on one thread, ms (no GPU)

| field | steps | describe | of it sealing | graph | frame data | motions of two views | records MB | description MB | a worker's MB |
|---|---|---|---|---|---|---|---|---|---|
| copies:4000,moving=1 | 1 | 6.08 | 1.21 | 0.0667 | 1.13 | – | 0.96 | 1.28 | 6.94 |
| copies:4000,moving=1 | 8 | 25.4 | 2.96 | 0.217 | 5.93 | – | 7.68 | 3.07 | 10.3 |
| distinct:4000,moving=1 | 1 | 7.13 | 1.14 | 0.0732 | 25 | – | 0.96 | 1.28 | 6.94 |
| distinct:4000,moving=1 | 8 | 27.2 | 2.98 | 0.222 | 30.3 | – | 7.68 | 3.07 | 10.3 |
| copies:16000,moving=1 | 1 | 34.3 | 5.67 | 0.236 | 4.48 | – | 3.84 | 5.12 | 27.8 |
| copies:16000,moving=1 | 8 | 141 | 11.9 | 1.65 | 26.5 | – | 30.7 | 12.3 | 41 |
| distinct:16000,moving=1 | 1 | 35.9 | 4.68 | 0.22 | 48.9 | – | 3.84 | 5.12 | 27.8 |
| distinct:16000,moving=1 | 8 | 146 | 11.8 | 1.68 | 69.9 | – | 30.7 | 12.3 | 41 |
| copies:16000,moving=0,camera=moves | 1 | 11.1 | 4.59 | 0.207 | 4 | – | 3.84 | 5.12 | 0.00664 |
| copies:16000,moving=0,camera=moves | 8 | 21.1 | 4.58 | 0.219 | 25.1 | – | 30.7 | 12.3 | 0.00986 |
| copies:16000,moving=one | 1 | 11.3 | 4.66 | 0.192 | 4.09 | – | 3.84 | 5.12 | 0.00664 |
| copies:16000,moving=one | 8 | 21.1 | 4.75 | 0.224 | 26.2 | – | 30.7 | 12.3 | 0.00999 |
| copies:16000,moving=0.1 | 1 | 14.1 | 4.64 | 0.196 | 4.01 | – | 3.84 | 5.12 | 2.79 |
| copies:16000,moving=0.1 | 8 | 34.3 | 5.62 | 0.407 | 25.2 | – | 30.7 | 12.3 | 4.18 |
| copies:16000,moving=1,camera=moves | 1 | 34.4 | 5.45 | 0.243 | 4.59 | – | 3.84 | 5.12 | 27.8 |
| copies:16000,moving=1,camera=moves | 8 | 144 | 11.9 | 1.7 | 26.3 | – | 30.7 | 12.3 | 41 |
| copies:64000,moving=1 | 1 | 162 | 23.4 | 0.953 | 24.4 | – | 15.4 | 20.5 | 111 |
| copies:64000,moving=1 | 8 | 700 | 47.6 | 6.52 | 196 | – | 123 | 49.1 | 164 |
| distinct:64000,moving=1 | 1 | 153 | 18.6 | 1.05 | 157 | – | 15.4 | 20.5 | 111 |
| distinct:64000,moving=1 | 8 | 676 | 47.6 | 3.55 | 343 | – | 123 | 49.1 | 164 |
| copies:16000,moving=1,view=inside | 1 | 32.9 | 5.6 | 0.225 | 4.52 | – | 3.84 | 5.12 | 27.8 |
| copies:16000,moving=1,view=inside | 8 | 140 | 11.8 | 1.68 | 27.3 | – | 30.7 | 12.3 | 41 |
| copies:16000,moving=1,view=inside,drop=outside | 1 | 3.43 | 0.802 | 0.0338 | 0.706 | – | 0.649 | 0.865 | 4.68 |
| copies:16000,moving=1,view=inside,drop=outside | 8 | 15.9 | 1.98 | 0.136 | 3.86 | – | 5.19 | 2.08 | 6.86 |
| copies:16000,moving=1,view=inside,drop=unseen | 1 | 1.86 | 0.46 | 0.0246 | 0.4 | – | 0.379 | 0.505 | 2.75 |
| copies:16000,moving=1,view=inside,drop=unseen | 8 | 8.11 | 1.15 | 0.0751 | 2.19 | – | 3.03 | 1.21 | 4.13 |
| copies:16000,moving=1,camera=away | 1 | 36.2 | 5.67 | 0.23 | 4.62 | – | 3.84 | 5.12 | 27.8 |
| copies:16000,moving=1,camera=away | 8 | 139 | 11.9 | 1.65 | 26.7 | – | 30.7 | 12.3 | 41 |
| copies:16000,moving=1,glass=0.3 | 1 | 34.5 | 5.5 | 0.239 | 4.58 | – | 3.84 | 5.12 | 27.8 |
| copies:16000,moving=1,glass=0.3 | 8 | 142 | 11.8 | 1.65 | 26.3 | – | 30.7 | 12.3 | 41 |

### Describing every frame of the shot before the first is drawn (the plan of a video), ms of a frame

| field | steps | CPU, 1 thread | of it moving the objects | CPU, 2 threads | CPU, all threads | wall, 2 threads | wall, all threads |
|---|---|---|---|---|---|---|---|
| copies:4000,moving=1 | 1 | 5.28 | 1.88 | 4.98 | 9.8 | 2.83 | 0.782 |
| copies:4000,moving=1 | 8 | 23.7 | 11.7 | 24.4 | 46 | 13.3 | 3.24 |
| distinct:4000,moving=1 | 1 | 5.3 | 1.91 | 4.89 | 9.73 | 2.75 | 0.774 |
| distinct:4000,moving=1 | 8 | 23.6 | 11.8 | 24.1 | 44.9 | 13.1 | 3.2 |
| copies:16000,moving=1 | 1 | 33.8 | 13.1 | 30.5 | 44.5 | 17.5 | 3.51 |
| copies:16000,moving=1 | 8 | 139 | 76 | 139 | 196 | 75.9 | 13.8 |
| distinct:16000,moving=1 | 1 | 32.2 | 12.8 | 29.2 | 44.6 | 16.8 | 3.59 |
| distinct:16000,moving=1 | 8 | 137 | 74.5 | 140 | 191 | 76.7 | 13.8 |
| copies:16000,moving=0,camera=moves | 1 | 10.2 | 0.0051 | 11 | 21.1 | 5.84 | 1.5 |
| copies:16000,moving=0,camera=moves | 8 | 18.5 | 0.0148 | 21.4 | 40.2 | 11.4 | 2.81 |
| copies:16000,moving=one | 1 | 10 | 0.0046 | 11.1 | 21.2 | 5.91 | 1.5 |
| copies:16000,moving=one | 8 | 19.3 | 0.0162 | 21.5 | 39.8 | 11.3 | 2.78 |
| copies:16000,moving=0.1 | 1 | 13 | 1.12 | 13.7 | 24.7 | 7.32 | 1.76 |
| copies:16000,moving=0.1 | 8 | 30.8 | 6.27 | 35.9 | 59.2 | 19.1 | 4.11 |
| copies:16000,moving=1,camera=moves | 1 | 32.8 | 13 | 29.8 | 44.3 | 16.9 | 3.49 |
| copies:16000,moving=1,camera=moves | 8 | 143 | 79 | 140 | 198 | 76.3 | 14 |
| copies:64000,moving=1 | 1 | 167 | 60.1 | 142 | 190 | 82.2 | 15.1 |
| copies:64000,moving=1 | 8 | 755 | 414 | 738 | 1,085 | 385 | 86.9 |
| distinct:64000,moving=1 | 1 | 181 | 72.7 | 153 | 257 | 89.3 | 30.1 |
| distinct:64000,moving=1 | 8 | 720 | 380 | 707 | 1,063 | 369 | 84.6 |
| copies:16000,moving=1,view=inside | 1 | 32.4 | 12.4 | 29.6 | 43.7 | 16.3 | 3.32 |
| copies:16000,moving=1,view=inside | 8 | 137 | 74.7 | 136 | 194 | 69.9 | 13.7 |
| copies:16000,moving=1,view=inside,drop=outside | 1 | 3.37 | 1.2 | 3.1 | 6.22 | 1.65 | 0.479 |
| copies:16000,moving=1,view=inside,drop=outside | 8 | 14.8 | 7.44 | 15 | 28.9 | 7.65 | 2.06 |
| copies:16000,moving=1,view=inside,drop=unseen | 1 | 1.91 | 0.703 | 1.79 | 3.44 | 0.928 | 0.266 |
| copies:16000,moving=1,view=inside,drop=unseen | 8 | 8.29 | 4.52 | 8.35 | 15.7 | 4.23 | 1.1 |

### A frame in the loop, ms

| field | size | steps | a frame | described before | pool's CPU | write | place + encode | GPU | of it raster | GPU MHz | frames' GPU MB | meshes' GPU MB |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| copies:4000,moving=1 | 1080p | 1 | 1.17 | 1.02 | 12.9 | 0.251 | 1.48 | 0.942 | 0.664 | 1,500 | 2,339 | 0.0269 |
| copies:4000,moving=1 | 1080p | 8 | 14.4 | 14.9 | 50.5 | 1.12 | 7.12 | 14.9 | 7.51 | 1,185 | 11,530 | 0.0269 |
| copies:4000,moving=1 | 4k | 1 | 3.08 | – | 10.5 | 0.219 | 1.99 | 2.51 | 1.52 | 1,237 | 9,689 | 0.0269 |
| copies:4000,moving=1 | 4k | 8 | 45.8 | – | 49 | 1.05 | 7.02 | 48.5 | 27.4 | 1,275 | 10,290 | 0.0269 |
| distinct:4000,moving=1 | 1080p | 1 | 1.38 | 1.23 | 15.2 | 0.201 | 2.54 | 1.07 | 0.77 | 1,590 | 2,441 | 108 |
| distinct:4000,moving=1 | 1080p | 8 | 16.1 | 16.4 | 57.5 | 1.15 | 11.7 | 16.3 | 8.79 | 1,095 | 11,530 | 108 |
| copies:16000,moving=1 | 1080p | 1 | 3.89 | 1.1 | 57.2 | 1.26 | 5.31 | 0.986 | 0.687 | 2,017 | 2,406 | 0.00691 |
| copies:16000,moving=1 | 1080p | 8 | 20.8 | 15.7 | 293 | 4.93 | 31.3 | 15.6 | 7.39 | 1,537 | 11,390 | 0.00691 |
| copies:16000,moving=1 | 4k | 1 | 4.02 | – | 55.7 | 0.918 | 6.03 | 2.65 | 1.59 | 1,485 | 9,758 | 0.00691 |
| copies:16000,moving=1 | 4k | 8 | 60.5 | – | 236 | 3.59 | 25.3 | 64.8 | 42 | 1,455 | 10,970 | 0.00691 |
| distinct:16000,moving=1 | 1080p | 1 | 4.66 | 1.25 | 68.4 | 0.939 | 10.1 | 1.13 | 0.824 | 2,010 | 1,883 | 111 |
| distinct:16000,moving=1 | 1080p | 8 | 27.6 | 17 | 361 | 7.71 | 77.7 | 16 | 7.82 | 1,755 | 11,390 | 111 |
| copies:16000,moving=0,camera=moves | 1080p | 1 | 2.29 | 1.09 | 32.9 | 1.1 | 5.16 | 0.962 | 0.667 | 1,957 | 2,406 | 0.00691 |
| copies:16000,moving=0,camera=moves | 1080p | 8 | 15.2 | 15.1 | 120 | 4.4 | 25.4 | 15.2 | 7.16 | 1,170 | 11,050 | 0.00691 |
| copies:16000,moving=one | 1080p | 1 | 2.38 | 1.09 | 33.4 | 1.13 | 5.9 | 0.992 | 0.693 | 1,875 | 2,719 | 0.00691 |
| copies:16000,moving=one | 1080p | 8 | 16.7 | 16.4 | 115 | 4.22 | 24.4 | 16.1 | 7.78 | 1,110 | 11,390 | 0.00691 |
| copies:16000,moving=0.1 | 1080p | 1 | 2.51 | 1.1 | 35.5 | 0.976 | 5.15 | 0.997 | 0.695 | 1,950 | 2,615 | 0.00691 |
| copies:16000,moving=0.1 | 1080p | 8 | 16.3 | 15.6 | 138 | 4.23 | 26.3 | 15.9 | 7.55 | 1,155 | 11,390 | 0.00691 |
| copies:16000,moving=1,camera=moves | 1080p | 1 | 3.88 | 1.05 | 55.7 | 1.06 | 4.4 | 0.963 | 0.667 | 2,025 | 1,987 | 0.00691 |
| copies:16000,moving=1,camera=moves | 1080p | 8 | 21.2 | 15.5 | 293 | 4.85 | 31 | 15.3 | 7.21 | 1,477 | 11,050 | 0.00691 |
| copies:64000,moving=1 | 1080p | 1 | 16.9 | 2.27 | 249 | 3.15 | 15.1 | 1.47 | 1.18 | 757 | 2,095 | 0.00179 |
| copies:64000,moving=1 | 1080p | 8 | 97.4 | 25.3 | 1,391 | 19.8 | 116 | 19 | 9.69 | 1,920 | 12,000 | 0.00179 |
| distinct:64000,moving=1 | 1080p | 1 | 22.2 | – | 321 | 4.25 | 46.1 | 1.59 | 1.28 | 435 | 2,095 | 115 |
| copies:16000,moving=1,view=inside | 1080p | 1 | 3.84 | 0.628 | 56.2 | 1.11 | 5.38 | 0.546 | 0.375 | 2,040 | 2,406 | 0.00691 |
| copies:16000,moving=1,view=inside | 1080p | 8 | 21.3 | 7.72 | 293 | 6.51 | 31.2 | 6.39 | 3.3 | 1,995 | 11,910 | 0.00691 |
| copies:16000,moving=1,view=inside,drop=outside | 1080p | 1 | 0.629 | 0.424 | 8.94 | 0.19 | 1.19 | 0.395 | 0.207 | 1,650 | 2,543 | 0.00691 |
| copies:16000,moving=1,view=inside,drop=outside | 1080p | 8 | 6.78 | 6.57 | 35.4 | 0.919 | 6.77 | 6.1 | 2.96 | 1,245 | 11,500 | 0.00691 |
| copies:16000,moving=1,view=inside,drop=unseen | 1080p | 1 | 0.463 | 0.395 | 5.48 | 0.0885 | 0.734 | 0.365 | 0.182 | 1,665 | 2,429 | 0.00691 |
| copies:16000,moving=1,view=inside,drop=unseen | 1080p | 8 | 6.29 | 6.16 | 19.8 | 0.598 | 4.05 | 5.69 | 2.58 | 1,260 | 11,460 | 0.00691 |
| copies:16000,moving=1,camera=away | 1080p | 1 | 3.96 | – | 55.8 | 0.876 | 4.59 | 0.427 | 0.336 | 2,040 | 2,092 | 0.00691 |
| copies:16000,moving=1,camera=away | 1080p | 8 | 20.6 | – | 295 | 7.03 | 34.1 | 3.6 | 2.6 | 1,455 | 11,940 | 0.00691 |
| copies:10,moving=1 | 1080p | 1 | 1.02 | – | 0.543 | 0.0731 | 0.252 | 0.781 | 0.594 | 1,230 | 2,621 | 10.8 |
| copies:10,moving=1 | 1080p | 8 | 12.7 | – | 2.75 | 0.496 | 1.46 | 12.5 | 5.97 | 1,290 | 11,070 | 10.8 |
| copies:10,moving=1 | 4k | 1 | 2.52 | – | 0.627 | 0.14 | 0.651 | 1.96 | 1.24 | 1,140 | 10,470 | 10.8 |
| copies:10,moving=1 | 4k | 8 | 34.6 | – | 5.18 | 0.0746 | 2.66 | 35.6 | 16.7 | 1,260 | 9,865 | 10.8 |
| copies:1000,moving=1 | 1080p | 1 | 1.13 | – | 2.85 | 0.0825 | 0.449 | – | – | 1,260 | 2,631 | 0.107 |
| copies:1000,moving=1 | 1080p | 8 | 13.7 | – | 12.2 | 0.309 | 2.48 | – | – | 1,200 | 11,100 | 0.107 |
| copies:16000,moving=1,glass=0.3 | 1080p | 1 | 4.04 | – | 56.3 | 0.819 | 6.12 | 2.8 | 0.531 | 1,755 | 9,758 | 0.00691 |
| copies:16000,moving=1,glass=0.3 | 1080p | 8 | 22.9 | – | 289 | 4.21 | 31.8 | 23.5 | 4.92 | 1,245 | 11,760 | 0.00691 |
| mixed:1000,moving=1 | 1080p | 1 | 2.42 | – | 2.57 | 0.0677 | 0.485 | – | – | 1,245 | 2,530 | 168 |
| mixed:1000,moving=1 | 1080p | 8 | 25 | – | 12.6 | 0.317 | 2.57 | – | – | 1,185 | 11,090 | 168 |

### What a user waits for, s

| field | size | steps | video (240 frames), first | of it the plan | again | renderer | daemon MB | GPU MB | first picture | after a colour edit | after a move |
|---|---|---|---|---|---|---|---|---|---|---|---|
| copies:4000,moving=1 | 1080p | 1 | 1.92 | – | 1.01 | loop | 1,148 | 3,091 | 1.01 | 0.959 | 0.963 |
| copies:4000,moving=1 | 1080p | 8 | 7.71 | – | 3.98 | loop | 1,671 | 12,077 | – | – | – |
| copies:4000,moving=1 | 4k | 1 | 2.54 | 0.888 | 1.68 | loop | 1,986 | 11,480 | – | – | – |
| copies:4000,moving=1 | 4k | 8 | 15.7 | 3.55 | 11.6 | loop | 1,861 | 12,903 | – | – | – |
| distinct:4000,moving=1 | 1080p | 1 | 2.9 | 0.959 | 1.16 | loop | 1,175 | 3,343 | 3.85 | 2.22 | 2.22 |
| distinct:4000,moving=1 | 1080p | 8 | 9.09 | 3.57 | 4.49 | loop | 1,663 | 12,264 | – | – | – |
| copies:16000,moving=1 | 1080p | 1 | 7.01 | 5.35 | 1.61 | loop | 2,043 | 3,150 | 3.8 | 3.5 | 3.46 |
| copies:16000,moving=1 | 1080p | 8 | 26.6 | 20.1 | 6.21 | loop | 3,635 | 12,077 | – | – | – |
| copies:16000,moving=1 | 4k | 1 | 8 | 5.54 | 2.46 | loop | 2,995 | 11,530 | 3.85 | 3.5 | 3.44 |
| copies:16000,moving=1 | 4k | 8 | 37.1 | 20.4 | 17.5 | loop | 4,133 | 12,930 | – | – | – |
| distinct:16000,moving=1 | 1080p | 1 | 10.7 | 5.38 | 2.13 | loop | 2,078 | 4,150 | 12.7 | 6.74 | 6.61 |
| distinct:16000,moving=1 | 1080p | 8 | 32 | 20.1 | 7.96 | loop | 3,617 | 13,011 | – | – | – |
| copies:16000,moving=0,camera=moves | 1080p | 1 | 2.76 | 1.63 | 1.11 | loop | 1,373 | 3,143 | 1.98 | 1.82 | 1.82 |
| copies:16000,moving=0,camera=moves | 1080p | 8 | 7.63 | 3.1 | 4.21 | loop | 3,248 | 12,077 | – | – | – |
| copies:16000,moving=one | 1080p | 1 | 2.42 | 1.66 | 0.729 | loop | 1,272 | 3,146 | 1.99 | 1.84 | 1.83 |
| copies:16000,moving=one | 1080p | 8 | 7.73 | 2.96 | 4.44 | loop | 3,198 | 12,077 | – | – | – |
| copies:16000,moving=0.1 | 1080p | 1 | 3.24 | 2.38 | 0.84 | loop | 1,314 | 3,143 | 2.2 | 2.02 | 2.06 |
| copies:16000,moving=0.1 | 1080p | 8 | 9.46 | 4.69 | 4.45 | loop | 3,374 | 12,077 | – | – | – |
| copies:16000,moving=1,camera=moves | 1080p | 1 | 6.88 | 5.24 | 1.59 | loop | 2,038 | 3,146 | 3.73 | 3.44 | 3.47 |
| copies:16000,moving=1,camera=moves | 1080p | 8 | 26.6 | 20.2 | 6.08 | loop | 3,550 | 12,077 | – | – | – |
| copies:64000,moving=1 | 1080p | 1 | 33 | 26.7 | 6.29 | loop | 5,181 | 3,383 | 15.1 | 14.7 | 14.6 |
| copies:64000,moving=1 | 1080p | 8 | 127 | 97.9 | 28.4 | loop | 9,884 | 12,077 | – | – | – |
| distinct:64000,moving=1 | 1080p | 1 | 47.2 | 26.3 | 7.77 | loop | 5,547 | 7,323 | – | – | – |
| distinct:64000,moving=1 | 1080p | 8 | 148 | 97.1 | 36.8 | loop | 10,716 | 16,016 | – | – | – |
| copies:16000,moving=1,view=inside | 1080p | 1 | 6.63 | 5.26 | 1.31 | loop | 1,825 | 3,150 | 3.39 | 3.08 | 3.06 |
| copies:16000,moving=1,view=inside | 1080p | 8 | 26 | 19.9 | 5.89 | loop | 3,475 | 12,077 | – | – | – |
| copies:16000,moving=1,view=inside,drop=outside | 1080p | 1 | 1.02 | 0.54 | 0.474 | loop | 923 | 3,088 | 0.584 | 0.565 | 0.555 |
| copies:16000,moving=1,view=inside,drop=outside | 1080p | 8 | 4.21 | 2.17 | 1.84 | loop | 1,189 | 12,077 | – | – | – |
| copies:16000,moving=1,view=inside,drop=unseen | 1080p | 1 | 0.767 | 0.306 | 0.455 | loop | 828 | 3,081 | 0.381 | 0.354 | 0.357 |
| copies:16000,moving=1,view=inside,drop=unseen | 1080p | 8 | 3.05 | 1.18 | 1.67 | loop | 983 | 12,077 | – | – | – |
| copies:10,moving=1 | 1080p | 1 | 0.594 | 0.011 | 0.375 | loop | 658 | 9,181 | 0.293 | 0.272 | 0.272 |
| copies:10,moving=1 | 1080p | 8 | 3.57 | 0.0153 | 3.21 | loop | 524 | 15,039 | – | – | – |

### Fields all round the camera: rocks

| field | outside the picture | hidden by others | seen | share of the picture covered | pixels that differ without the first | without both |
|---|---|---|---|---|---|---|
| copies:16000,moving=1,view=inside | 13,296 | 1,127 | 1,577 | 0.694 | 0 | 0 |
