# Up to how many things of a kind a frame stays cheap

Measured on 2026-12-24 on the 49th's branch (8e655609e), on an NVIDIA L4 beside 16 processors, at 1080p. It is the first table of principle 6 (`B21`) in [the design below the package](../specs/2026-12-11-below-package-design.md).

**A frame of thousands of flat shapes, letters or solid objects holds its budget. What breaks it at a handful are see-through things, drawings on cards, and curves whose formula changes.** Past a thousand moving things of any kind, describing the frame on the processors is what climbs, not the GPU.

The budget comes from the owner's aims by subject: 1.67 ms a frame for a sharp picture (18,000 frames in 30 s) and 3.33 ms with a film's motion blur (60 s). A frame's cost is what it adds to a long video: `palladion master` describes every frame once for its plan, and the frame loop then describes and draws it.

## Where each kind breaks

"Moving": each thing moves in its own way. "Standing": all but one stand. The count is where a frame passes the budget, read between two measured counts.

| kind | sharp: moving, standing | blurred: moving, standing | what climbs | the cause | who is on it |
|---|---|---|---|---|---|
| flat shapes | 3,500; over 4,096 | flat pictures have no blur | describing, 0.7 µs a shape on one processor | each moving shape is described and written again | #914 (what stands for a while), the table of rows (#909) |
| letters that move | 3,600; over 4,096 | – | describing, 0.8 µs | the same | the same |
| curves with a formula | **under 4**; 170 | – | describing, 1.2 to 3.5 ms of one processor for each curve | the outline is sampled from the formula on the processor in every frame, and for the plan once more | `c3/curves`; for the standing ones see 3 below |
| cards with a drawing | 10; 14 | **under 4**; **under 4** | the GPU: `engine.view3d.build`, blurred `engine.shutter.glass.build` | each path of a card is a see-through layer that every pixel sorts | #912, read as one picture; merged into `c12/n5-kept-layers`, switched off |
| see-through films, two deep | **under 4**; **under 4** | **under 4**; **under 4** | the GPU: 2.4 ms sharp and 6.3 to 8.5 blurred for the first ones; the count hardly matters | the lists of see-through layers by pixel | see-through by number (gpu-driven-rendering) |
| layers of film over one pixel | **under 1** | **under 1** | the GPU: 1.1 to 1.6 ms more for a layer, 2.4 blurred | the same | the same |
| formula surfaces | 930; over 2,048 | 320; over 2,048 | describing, 3 µs a surface and 18 blurred | the values of each formula are worked out on the processor for each of the 8 steps | #914 for those that stand a while; #909 for many of one formula; nobody for many different moving ones |
| suns | 8; 8 | 8; 8 | nothing up to 8 (0.02 ms each); a ninth is refused | `kMaxLights`, [prepare.h](../../../cpp/render/view3d/include/palladion/render/view3d/prepare.h#L16) | many lamps (`c5/lamps-study`) |
| bright panels | none | none | the build refuses them | not drawn yet | soft shadows (#890) draws them |
| labels over 3D | over 256 | **16 to 60 are over it**, 64 and more are not; standing over 256 | the loop's own threads | few labels are drawn by the processors: see 1 below | nobody |
| solid objects | 1,500; 7,900 | under 1,000; 1,000 | describing, 2 µs an object and 19 blurred; standing ones cost nothing to describe since #870 | each is an object of its own for the processor | the table of rows (#909) and copies on the GPU |

What an author waits for before there is a package:

| kind | the script takes 1 s at | one more costs | who is on it |
|---|---|---|---|
| cards | **30** | 16 ms | nobody: see 2 below |
| standing curves written with `palladion.expr` | **under 4** | 108 ms | nobody: see 2 below |
| flat shapes | 1,000 | 0.7 ms | – |
| letters that move | 2,700 | 0.24 ms | – |
| everything else here | more than the table has | up to 2 ms | – |

A build is never what one waits for (0.8 s for 16,000 moving objects, 0.2 for 1,024 cards), and a package opens in 0.35 s at worst.

## What nobody works on

**1. A few moving labels over 3D cost more than many.** With blur, 16 names that move with a globe cost 2.7 ms a frame and 32 cost 4.9, for which the loop's threads work 64 ms a frame; 64 names cost 2.0. The cause: in a frame that has 3D, a step of 2D drawing with fewer than 12,000 path points is left to the processors ([package.cpp](../../../cpp/render/source/src/package.cpp#L257), [front.cpp](../../../cpp/render/coverage2d/src/front.cpp#L204), the threshold in [node_cost.cpp](../../../cpp/render/coverage2d/src/node_cost.cpp#L40)), since the GPU was taken to be busy with the 3D view. With blur there are eight such steps in a frame. A trial that leaves every step to the GPU drew 32 names in 2.1 to 2.3 ms a frame against 5.9 to 6.0 beside it, with 7 ms of the threads' time for 72; 16 in 2.0 to 2.2 against 4.0; 8 in the same time; and 4 in 2.4 against 1.7 to 1.9. So the threshold should count the blur's steps and what the processors need for such a step (9 ms for 32 names, where the note beside the threshold expects 0.2 to 0.6), or go.

**2. Two things in the script.**
- *A rounded rectangle* costs about 8 ms. [`round_corners`](../../../python/palladion/geometry/polygram.py#L93) makes four whole `ArcBetweenPoints` objects and four `Line`s for each, and every arc is placed by [`put_start_and_end_on`](../../../python/palladion/geometry/arc.py#L470); of 256 cards' 5.4 s that is 4.2 s. The eight curves can be computed as points directly.
- *A standing curve whose function uses `palladion.expr`* costs 108 ms. The function gives an expression of constants for each of its 1,321 points, and each is walked in Python twice: once to ask whether it varies and once for its number ([functions.py](../../../python/palladion/plot/functions.py#L590), [`_evaluate`](../../../python/palladion/expr/__init__.py#L1049)). A quarter of the time is the smoothing's test of each joint, one `np.allclose` a point ([vmobject.py](../../../python/palladion/mobject/vmobject.py#L1063)), and that part every sampled curve pays. An operation on constants alone could give a constant at once, and the joints can be tested together.

**3. The first frames of a video each outline every stroke.** An outline is kept for later frames ([`PathStore`](../../../cpp/render/coverage2d/src/paths.cpp#L383)), but the loop starts 26 frames at once, and none of them finds the others' work: each outlines all strokes itself. With 128 and 192 standing curves the start takes 0.7 and 1.5 s of the threads' time, and each frame after it only 4 to 5 ms. In a video of 4 s that is what the ladder sees (37 ms a frame for 256 curves), and in every edit's first pictures it is there again. A frame could wait for an outline that another has begun.

What is left for each frame is the laying out of all that the 2D function reads, before it is known who draws it: the question whether the GPU's passes fit ([`fits`](../../../cpp/render/coverage2d/src/front.cpp#L198), asked from [the graph's choice](../../../cpp/graph/src/instance.cpp#L1232)) builds the whole input ([`build`](../../../cpp/render/coverage2d/src/bin.cpp#L909)), and then every path is copied to the frame's memory ([`write_paths`](../../../cpp/render/coverage2d/src/bin.cpp#L888)). 4,096 standing shapes take 5.6 ms of the threads' time that way, which nobody notices. The kept layers of `c12/n5-kept-layers` lay nothing out for what stands.

**4. A card is described in full in every frame, also one that stands**: its drawing is written again ([`Writer::card`](../../../cpp/scene/src/writer.cpp#L2887)), and each of its paths gets the inverse of its projection in doubled precision for each of the eight steps ([prepare.cpp](../../../cpp/render/view3d/src/prepare.cpp#L396), [card.cpp](../../../cpp/render/view3d/src/card.cpp#L139)). 1,024 standing cards take 24 ms of the threads' time a frame, and 142 with blur. #912 takes the paths out of the 3D view; whether it also spares a standing card its description is for its owner to say.

Under way: **the plan describes every frame a second time** ([`describe_frames`](../../../cpp/daemon/jobs/src/frame_keys.cpp#L99)). For what the processors limit it is a third to a half of the video. palladion-e4 is building a master that is drawn while it is planned (#910 is its first part).

Smaller finds: a stroke on a card is refused by the frame loop ([prepare.cpp](../../../cpp/render/view3d/src/prepare.cpp#L250)), so one outlined card takes a whole video to the slower renderer; the ladder's cards have a rim shape in its place. A ninth sun is refused only when the video is made, not at the build. The loop's 13 threads describe at 1.6 to 2.5 times the time one thread alone needs, so more threads won't help there. A video costs 0.15 to 0.3 s beyond its frames, which counts in one of 4 s.

## Taking it again

```
cmake --build --preset release --target palladion palladiond pld-ir pld-scene pld-frame-stages palladion_expr palladion_wire palladion_solve
tools/env python3 perf/workloads/counts/ladder.py --out DIR            # everything: about nine minutes of the machine
tools/env python3 perf/workloads/counts/ladder.py --out DIR --quick    # three counts a kind, sharp: about four
tools/env python3 perf/workloads/counts/ladder.py --out DIR --kinds cards --ways moving --steps 1 --counts 16 64
```

The scenes are in `perf/workloads/counts/scenes.py`, one function a kind, written as an author writes them; the solid objects are those of `perf/workloads/debris`. As the count goes up the things get smaller, so that a kind covers about the same share of the picture. `films_deep` holds the count and raises how many lie over one another. A run goes on where it stopped and takes the machine's lock for `--minutes` at a time.

Before a row counts, the program looks that its frame holds as many things as the row says and that its picture is not empty; it ends with an error otherwise.

**The whole table**, a page of every clock for each kind: [table.md](2026-12-24-count-ladder/table.md). One lap a point. Of two runs of the ladder a few hours apart, on two states of the branch, the frame times over 0.5 ms agree within 12%, but for moving curves (a fifth slower the second time) and what #870 made faster in between.

## What it leaves out

- **The Mac.** Nothing was measured there.
- **The larger counts** (`--long`): 16,384 shapes and letters, 1,024 curves, 4,096 cards, 8,192 films and surfaces, 64,000 objects.
- **Kinds the design will want**: groups with masks or blurs, gradients and pictures as paint, characters, shadows, author's own shaders, and scenes that mix kinds.
- **An edit's first picture.** The clocks are the script, the build and a video, not the preview.
- **Quality.** A picture is only looked at for being there.
