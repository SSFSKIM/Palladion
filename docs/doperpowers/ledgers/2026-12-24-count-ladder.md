# Up to how many things of a kind a frame stays cheap

Measured on 2026-12-24 on the 49th's branch (8e655609e), on an NVIDIA L4 beside 16 processors, at 1080p. What has gone into that branch since is not in the figures: #914, the format of #909, and the kept layers with #912, which are switched off. The links go to the code as it stood when this page went in. It is the first table of principle 6 (`B21`) in [the design below the package](../specs/2026-12-11-below-package-design.md).

**Sharp, a frame of 4,000 flat shapes, letters or solid objects holds its budget, all of them moving. What breaks it at a handful are see-through things, drawings on cards, and curves whose formula changes; and with a film's motion blur, which 3D has by default, a few hundred moving surfaces or a thousand objects.** For the see-through things it is the GPU. For curves, and for thousands of moving things of any kind, it is describing the frame on the processors.

The budget comes from the owner's aims by subject: 1.67 ms a frame for a sharp picture (18,000 frames in 30 s) and 3.33 ms with a film's blur (60 s). A frame's cost is what it adds to a long video: `palladion master` describes every frame once for its plan, and the frame loop then describes and draws it. The plan's part is worked out from one thread's time, since the plan of a shot of 4 s is mostly its start.

## Where each kind breaks

"Moving": each thing moves in its own way. "Standing": all but one stand. The count is where a frame passes the budget, read between two measured counts; "over" means that the largest count measured still holds it.

| kind | sharp: moving, standing | blurred: moving, standing | what climbs | the cause | who is on it |
|---|---|---|---|---|---|
| flat shapes | over 4,096; over 4,096 | flat pictures have no blur | describing: 2 µs of the loop's threads for a shape | each moving shape is described and written again | #914 (what stands for a while), the table of rows (#909, so far without a renderer) |
| letters that move | over 4,096; over 4,096 | – | the same | the same | the same |
| curves with a formula | **under 4**; 180 | – | describing: 1.2 to 3.5 ms of one processor for each curve | the outline is sampled from the formula on the processor in every frame, and for the plan once more | `c3/curves`, whose author reports a seventh to a twentieth of a frame's time on three shots; not in this table |
| cards with a drawing | 12; 16 | **under 4**; **under 4** | the GPU: `engine.view3d.build`, blurred `engine.shutter.glass.build` | each path of a card is a see-through layer that every pixel sorts | #912, a card read as one picture, switched off |
| see-through films, two deep | **under 4**; **under 4** | **under 4**; **under 4** | the GPU: 2.4 ms sharp and 6.3 to 8.5 blurred for the first ones; 2,048 cost 4.0 and 11 | the lists of see-through layers by pixel | see-through by number (gpu-driven-rendering) |
| layers of film over one pixel | **under 1** | **under 1** | the GPU: 1.1 to 1.6 ms more for a layer, 2.4 blurred | the same | the same |
| formula surfaces | 1,600; over 2,048 | 400; over 2,048 | describing: 4 µs a surface, 27 blurred | the values of each formula are worked out on the processor, blurred for each of the 8 steps | #914 for those that stand a while, #909 for many of one formula; many different moving ones: nobody known |
| suns | 8; 8 | 8; 8 | nothing up to 8 (0.02 ms each, blurred 0.04); a ninth is refused | `kMaxLights`, [prepare.h](../../../cpp/render/view3d/include/palladion/render/view3d/prepare.h#L19) | many lamps (`c5/lamps-study`) |
| bright panels | none | none | the build refuses them | not drawn yet | soft shadows (#890) |
| labels over 3D | over 256; over 256 | **20, and good again at 64**; over 256 | the loop's threads | few labels are drawn by the processors: see 1 below | the 2D lead, for the 50th |
| solid objects | 4,000; over 16,000 | under 1,000; 1,200 | moving: describing (2.4 µs an object, blurred 12) and preparing what is drawn (0.3, blurred 17); standing and blurred: the GPU | each is an object of its own for the processor; since #870 one that stands is described no more | the table of rows (#909) and copies on the GPU |

What an author waits for before there is a package:

| kind | the script takes 1 s at | one more costs | who is on it |
|---|---|---|---|
| standing curves | **5** | 108 ms | edit-preview, for the 50th: see 2 below |
| cards | **37** | 16 ms | the same |
| flat shapes | 1,000 | 0.7 ms | – |
| letters that move | 2,900 | 0.2 ms | – |
| solid objects that move | 7,200 | 0.1 ms | – |
| everything else here | more than the table has | up to 6 ms (a sun) | – |

A build is never what one waits for (0.8 s for 16,000 moving objects, 0.2 for 1,024 cards), and a package opens in 0.4 s at worst.

## Four finds that had no owner

All four were taken for the 50th on the day this was written.

**1. A few moving labels over 3D cost more than many.** With blur, 16 names that move with a globe cost 2.7 ms a frame and 32 cost 4.9, for which the loop's threads work 64 ms a frame; 64 names cost 2.0. The cause: in a frame that has 3D, a step of 2D drawing with fewer than 12,000 path points is left to the processors ([package.cpp](../../../cpp/render/source/src/package.cpp#L278), [front.cpp](../../../cpp/render/coverage2d/src/front.cpp#L262), the threshold in [node_cost.cpp](../../../cpp/render/coverage2d/src/node_cost.cpp#L40)), since the GPU was taken to be busy with the 3D view. With blur there are eight such steps in a frame. A trial that leaves every step to the GPU, two laps on a busy L4: 32 names in 2.1 to 2.3 ms a frame against 5.9 to 6.0 beside it, with 7 ms of the threads' time for 72; 16 in 2.0 to 2.2 against 4.0; 8 in the same time; and 4 in 2.4 or more against 1.7 to 1.9. So the threshold should count the blur's steps and what the processors need for such a step (9 ms for 32 names, where the note beside the threshold expects 0.2 to 0.6), or go. **Done for the 50th** (#930, #947): the steps count together, the bound is 1,500 points, and the GPU takes the eight steps side by side. 1 to 64 moving names cost 0.97 to 1.59 ms blurred and 0.27 to 0.42 sharp, on the same kind of machine with nothing else running, and more never cost less than fewer ([the figures](2026-12-22-n5/g-dispatch.md#names-over-a-3d-view)).

**2. Two things in the script.**
- *A rounded rectangle* costs about 8 ms. [`round_corners`](../../../python/palladion/geometry/polygram.py#L93) makes four whole `ArcBetweenPoints` objects for each. An arc by itself is cheap; an `ArcBetweenPoints` costs 18 times as much, in what it does once the arc is there: [`put_start_and_end_on`](../../../python/palladion/geometry/arc.py#L470), and then reading its centre.
- *A standing curve* costs 108 ms where its function uses `palladion.expr`, for 1,321 points. Each point's expression is walked in Python twice: once to ask whether it varies and once for its number ([functions.py](../../../python/palladion/plot/functions.py#L591), [`_evaluate`](../../../python/palladion/expr/__init__.py#L1053)). A quarter of the time is the smoothing's test of each joint, one `np.allclose` a point ([vmobject.py](../../../python/palladion/mobject/vmobject.py#L1070)). The same curve written with numpy takes about half as long, so it is slow too.

**3. The first frames of a video each outline every stroke.** An outline is kept for later frames ([`PathStore`](../../../cpp/render/coverage2d/src/paths.cpp#L383)), but the loop starts 26 frames at once, and none of them finds the others' work. With 128 and 192 standing curves the start takes about 0.7 and 1.5 s of the threads' time, and each frame after it 4 to 5 ms. With 256 a later frame takes 16 to 29 ms; probably one frame's outlines no longer fit half of the 128 MB in which they are kept ([bin.h](../../../cpp/render/coverage2d/include/palladion/render/coverage2d/bin.h#L59), [`keep`](../../../cpp/render/coverage2d/src/paths.cpp#L411)), which was not tested by itself.

What is left for each frame is the laying out of all that the 2D function reads, before it is known who draws it: the question whether the GPU's passes fit ([`fits`](../../../cpp/render/coverage2d/src/front.cpp#L256), asked from [the graph's choice](../../../cpp/graph/src/instance.cpp#L1253)) builds the whole input ([`build`](../../../cpp/render/coverage2d/src/bin.cpp#L938)), and then every path is copied to the frame's memory ([`write_paths`](../../../cpp/render/coverage2d/src/bin.cpp#L917)). 4,096 standing shapes take 5.6 ms of the threads' time that way, which costs a frame nothing yet. The kept layers, switched off so far, lay nothing out for what stands.

**4. A card is described in full in every frame, also one that stands**: its drawing is written again ([`Writer::card`](../../../cpp/scene/src/writer.cpp#L2959)), and each of its paths gets the inverse of its projection in doubled precision for each of the eight steps ([prepare.cpp](../../../cpp/render/view3d/src/prepare.cpp#L427), [card.cpp](../../../cpp/render/view3d/src/card.cpp#L139)). 1,024 standing cards take 24 ms of the threads' time a frame, and 142 with blur. #912 saves the drawing of a card and not this.

Under way before: **the plan describes every frame a second time** ([`describe_frames`](../../../cpp/daemon/jobs/src/frame_keys.cpp#L99)). Where the processors set the pace that is a quarter to two fifths of a frame's cost. palladion-e4 is building a master that is drawn while it is planned (#910 is its first part).

Smaller finds:
- A stroke on a card is refused by the frame loop ([prepare.cpp](../../../cpp/render/view3d/src/prepare.cpp#L256)), so one outlined card takes a whole video to the slower renderer. The ladder's cards have a rim shape in its place.
- A ninth sun is refused only when the video is made, not at the build.
- The loop's 13 threads describe at up to 2.5 times the time one thread alone needs, so more threads won't help there.
- A shot costs about 0.25 s beyond its frames, and 1 s with 16,000 moving objects. In a film of short shots that is more than the frames themselves.

## Taking it again

```
cmake --build --preset release --target palladion palladiond pld-ir pld-scene pld-frame-stages palladion_expr palladion_wire palladion_solve
tools/env python3 perf/workloads/counts/ladder.py --out DIR            # everything: about ten minutes of the machine
tools/env python3 perf/workloads/counts/ladder.py --out DIR --quick    # three counts a kind, sharp: about four
tools/env python3 perf/workloads/counts/ladder.py --out DIR --kinds cards --ways moving --steps 1 --counts 16 64
```

The scenes are in `perf/workloads/counts/scenes.py`, one function a kind, written as an author writes them; the solid objects are those of `perf/workloads/debris`. As the count goes up the things get smaller, so that a kind covers about the same share of the picture. `films_deep` holds the count and raises how many lie over one another. A run goes on where it stopped and takes the machine's lock for `--minutes` at a time.

Each row is checked: that the frame's description holds as many things as the row says, and that a picture of the scene is not empty. A row that fails says nothing in the summary, and the program ends with an error. What the check doesn't see is a thing that is described and then not drawn.

## The table

[Every clock for each kind](2026-12-24-count-ladder/table.md). One lap a point, all on one machine in 8.6 minutes of its time. The scripts' times are the shortest of two to five takes, since they were timed four at once; the program now times them one at a time. Of two runs of the ladder a few hours apart, on two states of the branch, the frame times over 0.5 ms agree within 12%, but for moving curves (a fifth slower the second time) and what #870 made faster in between.

## What it leaves out

- **The Mac.** Nothing was measured there.
- **The larger counts** (`--long`): 16,384 shapes and letters, 1,024 curves, 4,096 cards, 8,192 films and surfaces, 64,000 objects.
- **Kinds the design will want**: groups with masks or blurs, gradients and pictures as paint, characters, shadows, an author's own shaders, and scenes that mix kinds.
- **An edit's first picture.** The clocks are the script, the build and a video, not the preview.
- **Quality.** A picture is only looked at for being there.
