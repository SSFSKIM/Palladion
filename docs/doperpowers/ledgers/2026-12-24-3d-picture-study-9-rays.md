# Study 9 of the 3D picture: one view, and rays for what it doesn't show

The question, from [the design](../specs/2026-12-24-c12-3d-picture-design.md) (sections 4 and 9): a blurred frame is drawn at a quarter of the shutter, and in the tiles where things move against each other again at three quarters. Every moment between is looked up in those two views. Can rays give those tiles what they need, so that the second view, the second glass slab and the layer beneath the first surface go?

**Yes: draw one view, in the middle of the shutter.** Each thing is looked up by its own pose, and at most four rays a pixel take the instants that the view doesn't show. With exact areas at edges (study 4) beside it:

- **It is nearer to the exact picture than today's frame** in nearly every frame measured. At the worst hundredth (OKLab times 100, in the tiles that open the second view today) the films' frames are at 1.0 to 4.0 where today is at 2.1 to 5.8. It is worse in four: a metal panel made to turn 22 degrees while the shutter is open (3.3 against 2.2; 2.6 if it is lit at each instant), `ripple`, whose surface bends (5.1 against 4.1, in 0.7% of its tiles; its whole frame is better, 0.24 against 1.05), and two moves made to break it (3.2 against 2.9, 1.6 against 1.5). A polished wheel that turns 22 to 90 degrees is far nearer than today, if it is lit at each instant.
- **It is as fast or faster.** Unlit, 30% less in `forces`, 20% in `kirchhoff`, 16% in `classroom`, 2% in `hub_gear`. Lit, about a quarter less in `hub_gear` and `classroom`.
- **It isn't free.** Two views with the same good edges and the same search would be nearer still, most of all in `forces` (2.0 against 3.7). One view goes twice as far for each moment, and whatever is wrong at an edge goes that far with it.
- **Rays for whole tiles are not the way.** At today's error they cost more than the second view everywhere but in very fast small movers.
- **For edges, areas win over rays** (study 4). Rays only at pixels whose four samples differ never find what those samples miss.

## One view against two

1080p, solids alone, unlit light of the engine. The exact picture has 128 moments with 16 places each. In each cell: RMS in steps of 255 / where the worst hundredth of the pixels begins. "Today" is the engine as it is, with four places. The other forms have 64 places a pixel in their views, which stands for study 4's areas. "Rays" are at most four a pixel at hidden instants; "filled" takes the nearest thing behind from the view instead.

| Frame, share of the tiles that need both views | Today | **One view, rays** | One view, filled | Two views, today's search | Two views, search by pose |
|---|---|---|---|---|---|
| `kirchhoff` 400, 22.7% | 1.53 / 2.80 | **1.58 / 1.70** | the same | 0.75 / 1.27 | 0.70 / 1.24 |
| `kirchhoff` 1800, 5.8% | 3.43 / 4.97 | **1.73 / 2.12** | 1.74 / 2.12 | 1.23 / 1.68 | 1.13 / 1.52 |
| `kirchhoff` 2515, 0.4% | 3.48 / 5.84 | **2.96 / 4.03** | the same | 2.33 / 3.63 | 1.61 / 2.75 |
| `kirchhoff` 3200, 61% | 0.92 / 0.55 | **0.80 / 0.40** | the same | 0.37 / 0.23 | 0.36 / 0.22 |
| `hub_gear` 1700, 50.8% | 2.58 / 4.03 | **2.13 / 2.77** | 2.13 / 2.78 | 1.87 / 2.91 | 1.63 / 2.52 |
| `hub_gear` 1701, 50.5% | 2.46 / 3.90 | **2.16 / 2.74** | the same | 1.94 / 2.88 | 1.75 / 2.52 |
| `forces` 180, 19.4% | 3.32 / 4.72 | **2.83 / 3.66** | 2.85 / 3.69 | 1.51 / 1.78 | 1.57 / 2.00 |
| `forces` 181, 19.3% | 3.32 / 4.64 | **3.01 / 3.77** | 3.05 / 3.83 | 1.61 / 1.82 | 1.58 / 2.02 |
| `classroom` 90, 0.2% | 1.77 / 2.10 | **0.83 / 1.05** | the same | 0.47 / 0.63 | 0.47 / 0.63 |
| `volume` 390, 2.8% | 6.00 / 24.6 | **3.46 / 15.4** | the same | – | – |
| `flight` 14, a cube passing | 0.84 / 1.24 | **0.72 / 0.86** | 0.74 / 0.92 | 0.71 / 1.00 | 0.61 / 0.76 |
| `flight` 18, the same, fast | 1.04 / 1.28 | **1.10 / 1.08** | 4.39 / 4.42 | 0.68 / 0.80 | 0.91 / 1.03 |
| `flight` 19 | 1.99 / 2.90 | **2.02 / 3.19** | 2.03 / 3.16 | 1.98 / 3.35 | 2.05 / 2.93 |
| `flight` 44, metal turning 22° | 1.13 / 2.17 | **1.26 / 2.08** | 1.27 / 2.11 | 1.39 / 2.78 | 0.54 / 1.03 |
| `flight` 45, the same | 1.22 / 2.24 | **2.57 / 3.33** | 2.55 / 3.33 | 1.20 / 2.13 | 0.69 / 1.15 |
| `flight` 104, a table with thin legs | 0.96 / 1.47 | **2.37 / 1.63** | 3.69 / 4.98 | 0.72 / 1.03 | 1.71 / 1.12 |

Over the whole frame, still tiles included, one view is at 0.04 to 2.05 where today is at 0.13 to 3.06, but for `flight` 44 and 45 (0.33 and 0.77 against 0.20 and 0.30). `gearbox` 300 and `classroom` 400 have no tile that needs both views. `flight` is this study's own scene, made of the moves that break lookups.

**With four places at edges** one view is worse than today in slow moves, by up to 60% (`kirchhoff` 400: 4.55 against 2.80; `forces` 6.23 against 4.72; `hub_gear` equal). Two views give an edge eight places there and one view four. So one view waits for study 4's areas, or takes eight places until then.

**As a viewer sees it** (ColorVideoVDP on a paused frame, the lowest tile of 90 pixels; 9.75 is the design's floor, 10 no difference):

| | Today | One view, rays | Two views, search by pose, same edges |
|---|---|---|---|
| `kirchhoff` 400, 1800, 2515 | 9.74, 9.76, 9.79 | 9.92, 9.78, 9.86 | 9.98, 9.94, 9.93 |
| `classroom` 90 | 9.81 | 9.89 | 9.99 |
| `hub_gear` 1700 | 9.03 | 9.67 | 9.53 |
| `hub_gear` 1701 | 9.43 | 8.85, next 9.66 | 9.07, next 9.81 |
| `forces` 180 | 9.53 | 9.72 | 9.84 |
| `flight` 18, 44, 45, 104 | 9.87, 9.39, 9.50, 9.68 | 9.84, 9.62, 9.34, 9.29 | 9.87, 9.85, 9.89, 9.46 |

The 8.85 in `hub_gear` 1701 is a bar where two surfaces lie in one plane. The raster picks one or the other at random, a view shows that one draw, and more views average it. The remedy is the scene's, or the areas'.

By eye at three times the size I can tell one view from the exact picture in none of the scenes. In `flight` 45 the side that turns into view is grainy.

## Between neighbouring frames

An error that switches on and off is seen about ten times sooner than one that stays. So: how much does a form's error change from one frame to the next? Worst hundredth in the tiles above, then the largest change of the mean of a tile of 90 pixels, which is seen from 0.4 to 0.5.

| Pair | Today | One view, rays | One view, filled | Two views, search by pose |
|---|---|---|---|---|
| `kirchhoff` 1800, 1801 | 4.45, 0.07 | 2.75, 0.04 | 2.76, 0.03 | 1.66, 0.01 |
| `forces` 180, 181 | 5.50, 0.05 | 5.69, 0.16 | 5.75, 0.20 | 2.73, 0.04 |
| `hub_gear` 1700, 1701 | 4.76, 0.53 | 3.48, 0.70 | 3.49, 0.70 | 3.14, 0.35 |
| the same without the bar in one plane | 0.11 | 0.12 | 0.12 | 0.06 |
| `flight` 18, 19 | 2.20, 0.16 | 1.87, 0.09 | 4.28, **0.68** | 1.93, 0.12 |
| `flight` 44, 45 | 2.69, 0.23 | 3.25, **1.19** | 3.27, 1.16 | 1.25, 0.20 |
| a waving cloth, 100, 101 | 3.35, 0.27 | – | 3.11, 0.38 | – |
| `ripple` 200, 201 | 7.83, 0.05 | – | 8.69, 0.04 | – |

- **Nothing switches in the scenes.** Hidden instants change over smoothly, because the number a pixel has changes by one at a time.
- **The fill switches where it is used much:** 0.68 with a fast cube over still boxes, 0.09 with rays. That is the reason to have the rays.
- **Metal that turns 22 degrees jumps by 1.19.** See the light, below.

## Time

palladion-l4, 1080p, 2026-12-24, under the lock and the guard. The engine's rows are medians of three runs of 40 frames at about 2,025 MHz. **One view as a whole hasn't been timed in the engine**: the figures are today's passes less those that go, plus the longer search from this study's own kernels.

| ms | Today | Only for the second view | Only for the layer beneath | The search by pose adds | One view |
|---|---:|---:|---:|---:|---:|
| `forces` 180, unlit | 3.22 | 0.93 | 0.37 | 0.33 | 2.25 |
| `hub_gear` 1700, unlit | 4.88 | 0.93 | 0.23 | 1.04 | 4.8 |
| `kirchhoff` 1800, unlit | 0.72 | 0.18 | 0.03 | 0.08 | 0.58 |
| `classroom` 90, unlit | 1.31 | 0.17 | 0.06 | 0.01 | 1.1 |
| `hub_gear` 1700, whole and lit | 12.3 | 3.6 | 0.37 | 1.04 | 9.4 |
| `classroom` 90, whole and lit | 2.68 | 0.39 | 0.25 | 0.01 | 2.05 |
| `kirchhoff` 1800, whole (it has no light) | 1.82 | 0.37 | 0.03 | 0.08 | 1.5 |

- **What goes in lit `hub_gear`:** surfaces of the second view 0.97, their light 0.75, its motion and search 1.15, the second slab 0.7; the layer's surfaces 0.19 and light 0.15.
- **What goes in lit `classroom`:** the second view's light 0.14, surfaces 0.15, motion and lists 0.11; the layer's surfaces 0.13 and light 0.12. That is a quarter of the frame, although only 0.2% of its tiles need the second view: a second view costs its passes even where nearly nothing asks for it.
- **"Lit" here is without shadows and sky,** which this branch's base doesn't have as nodes. In the design's `classroom` of 8.1 ms (held at 1,200 MHz) the same shares are 0.7 to 0.8 ms, about a tenth.
- **Rays for light: my figures assume two shared rays a pixel, as today, and four in the tiles that read both views today.** Averaging two views averages two draws of the light's noise, and one view has to make up for that. Those tiles trace as many rays as now, the others no more, so nothing is added.
- **The hidden rays are too few to see in the times.** On average 0.001 a pixel of those tiles in `kirchhoff`, 0.004 in `forces`, 0.07 in `hub_gear`, 0.5 in `flight` 44. They ask the structure that the shadows build, with its eight moments: 1.36 instead of 1.08 in `flight` 18, 2.2 instead of 1.6 in `flight` 104, the same in `hub_gear`.

**What the search costs, and why.** In `hub_gear` half the picture needs it, with two things a tile and 7.5 instants a pixel. Of 1.75 tries an instant 0.76 miss: a gear that reaches the tile is asked first, and the pixel shows what lies behind it. Each try needs 1.0 steps, so the secant steps cost nothing there. Only `flight` 44 needs them (3.8 tries, 5.9 steps, 5 things a tile). Reading four pixels at once and leaving the tile's list where it is took the search from 5.5 to 3.0 ms in this study's kernels and today's search from 3.7 to 1.5. The next saving is to know for each thing at which moments it reaches the tile. Tiles that move as one never come here: they have one motion and read by columns.

## Where one view goes wrong

- **The path.** A straight line from the view fails when something turns: 4.9 in `flight` 44 with the engine's search. What turns needs its pose about every 4 degrees, with straight ways between two of them. Three poses, at 0, 1/2 and 1, are enough up to 22 degrees and wrong beyond ([the wheel](#fast-turns-a-polished-wheel)).
- **The depth.** The pose says where a pixel was only if its depth is known. The search guesses it, reads what stands there, and corrects. On a surface seen aslant that doesn't converge without steps that take the last two into account.
- **Lists of a tile's things.** Every pixel has to count. A wall that enters a tile by one column was missing from the list, and the tile lost it.
- **Hidden behind two layers:** not once in what I looked at.
- **Edges, and this is what is left.** The colour of an edge's pixel contains what stood behind it in the view, and it takes that along. In 5% of the lookups in `forces`, with one view or two, the thing in front is found where a ray through the pixel's middle meets the one behind. From one view that goes twice as far. I tried two remedies with what four samples know, giving a pixel to the thing that most of its samples see, and putting an edge together from what is in front and what is behind at the moment. Both made it worse. Study 4's areas know each surface's share and colour, so there it can be done right.

**Light that doesn't travel with its surface.** A highlight stands still while a thing turns under it, and one view carries it along.

- *Gears don't show it.* No gear in `gearbox`, `hub_gear` or `diorama` turns more than 1.4 degrees a shutter. With `gearbox` eight times as fast (up to 10.8 degrees) one view is at 0.27 and two at 0.22, and the viewer's score of the lowest tile 9.64 against 9.77. What differs there is the teeth and not the light. At sixteen times (21.6 degrees) it is 9.00 against 9.51.
- *A flat metal face that tumbles does,* in `flight` 45: the whole face has another brightness from one frame to the next.
- *Lighting the found point again, at its pose of that instant,* cures it: 3.33 to 2.57 at the worst hundredth of its tiles, today 2.24; on average 0.57 to 0.16, today 0.28; over the frame 0.77 to 0.14, today 0.30. (The jump between two frames went from 1.19 to 0.42 in an earlier form that added the light as a difference; I haven't measured it again.) *Looking the mirrored part up by its place* can't do better than that, since it would at best find the light that is computed here exactly; and it can't help a flat face at all, whose normal at that instant is nowhere in the view.
- *It has to stay an exception.* In `forces`, whose molecules turn by 3 degrees and some by 28, a rule "from 5 degrees on" lights a third of all instants again and changes nothing (3.66, 3.68). In `hub_gear`, lighting every instant of half the picture again takes 1.6 ms more at 1,500 MHz, without shadows (palladion-l4).

### Fast turns: a polished wheel

From a real shot (C5-cinematic-3d's clock): a polished bar with a bevel, a screw and a ring turn 40 to 58 degrees while the shutter is open. Today its screws come out as polygons. Here it turns 22 to 360 degrees. The exact picture has 512 moments with 4 places each, so from 180 degrees on they lie 3 to 6 pixels apart at the rim and the exact picture is itself a little coarse. Error over all tiles that move: RMS in steps of 255 / worst hundredth; below it the viewer's score of the whole picture, then of its lowest tile. "One view" has 64 places, at most four rays, 64 instants a pixel.

| Turn while the shutter is open | 22° | 58° | 90° | 180° | 360° |
|---|---|---|---|---|---|
| Today | 15.0 / 27.9 | 30.4 / 49.4 | 31.6 / 52.9 | not drawn | not drawn |
| | 8.63, 3.99 | 7.44, 2.86 | 7.06, 3.17 | | |
| Eight plain steps | 18.4 / 39.7 | 17.4 / 36.1 | 8.3 / 17.6 | 9.2 / 20.5 | 9.6 / 24.2 |
| | 8.54, 3.68 | 8.13, 3.46 | 8.14, 4.17 | 7.54, 3.36 | 7.41, 3.14 |
| One view, three poses | – | 36.5 / 55.7 | 33.7 / 61.9 | 20.6 / 39.4 | 14.2 / 27.3 |
| One view, as many poses as the turn needs | – | 23.3 / 39.8 | 19.2 / 37.1 | 18.4 / 36.5 | 16.6 / 33.9 |
| **The same, with the light of each instant** | **6.3 / 11.4** | **12.1 / 27.4** | **6.5 / 16.0** | **8.5 / 20.0** | **8.7 / 19.7** |
| | **9.48, 5.67** | **8.90, 4.87** | **9.09, 5.73** | **7.92, 2.75** | **7.94, 3.31** |
| With 256 instants | 6.0 / 10.7 | 8.9 / 20.0 | 5.5 / 14.2 | 7.8 / 18.5 | 8.3 / 18.2 |
| | 9.48, 5.60 | 9.16, 5.66 | 9.29, 6.01 | 8.14, 2.89 | 8.03, 3.39 |

The rows with three poses and with as many as needed were made with my first tile lists, which compared a thing's depths at the shutter's ends only; from 180 degrees on part of their error is that. "Not drawn": on the software driver today's engine ran past its watchdog at these two speeds. I didn't look into why, nor try it on an L4.

- **Poses 3.6 degrees apart are enough.** At 58 degrees they give the same picture as one pose for each instant, to the second digit. Three are worse than today.
- **The rest is light.** Without light the same view is at 13 where it is at 40 with it. A glint sweeps along the bevel, and at the middle of the shutter no edge has it, so no lookup in the view can find it.
- **The light of the instant takes the place of the view's; it isn't added to it as a difference.** Added, as I had it first, 22 degrees stayed at 33.0. Put in its place, with each of the pixel's surfaces lit by itself, it is at 11.4. The turning panel of `flight` 45 goes from 3.33 to 2.57 by it, today 2.24, and has half of today's error on average and over the frame; `flight` 44 from 2.08 to 1.65, today 2.17.
- **It beats eight plain steps at every speed,** so the rule that more than a quarter turn takes eight steps can go. By eye it is a clean fan where the steps show eight spokes.
- **It isn't good yet at the worst place,** far below the design's 9.75: glints a pixel wide on the bevel. 64 instants stand 7 pixels apart there and show as a comb; 256 help and cost as many lookups. Beyond half a turn the ring's far side is wrong in places.

## Surfaces without a pose

`saddle`'s bending surface moves too little to open any tile, and `volume`'s solids are sheared by matrices, so they have a pose. I measured `ripple` and a cloth of my own that waves by up to 28 pixels a shutter. The search takes the motion stored for each pixel, at 0 and 1.

| | Today | One view, filled | One view, rays |
|---|---|---|---|
| Cloth, 100, 12.6% | 1.89 / 2.76 | **2.08 / 2.43** | 3.99 / 7.09 |
| Cloth, 101, 14.2% | 1.72 / 2.52 | **1.90 / 2.18** | 3.77 / 6.86 |
| `ripple` 200, 0.7% | 2.57 / 4.07 | 1.64 / 5.13 | the same |
| `ripple` 200, whole frame | 1.22 / 1.05 | **0.43 / 0.24** | the same |

- **No structure for a bending mesh.** The fill is enough. Rays against its triangles as they stand in the middle of the shutter are worse than no rays, for they find the cloth where it isn't. So a hidden instant takes the fill where something that bends is near.
- **Its tile needs finer starts:** 0.7 pixels apart instead of 2, or its outline loses the outermost instants.

**How the fill works.** Go back from the pixel, against the way of what the view shows there, until the view shows something else. If that is farther, it is what gets uncovered: take it from just past the edge. If it is nearer, the surface comes out from behind it: take the surface itself, just before that edge. My first rule knew only the first case, and smeared a box over the cloth behind it.

**Axes, cards and ink.** The axes in `kirchhoff` and `saddle` are solids and are in these figures. `kirchhoff`'s five cards aren't; they leave the views. No frame I used has ink among the solids.

## Glass

The engine with one slab at the middle against two, solids included, four places, today's search, against 64 plain steps. Worst hundredth:

| Tiles | `hub_gear` 1700 | `gearbox` 300 | `kirchhoff` 3200 |
|---|---|---|---|
| Glass, everything moves as one | 3.12, one slab 3.14 | 0.33, 0.33 | 2.96, 2.94 |
| Glass, several motions | 4.47, 5.89 | 0.58, 0.68 | 2.63, 5.01 |

The worst places I looked at were edges of solids and not glass. In my own form a ray asks for solids alone, and the glass comes from its slab, laid over. **That isn't measured:** this study's kernels leave see-through things out.

## Rays for whole tiles

The original question. Each ray has its own place in the pixel and its own moment; movers stand in the structure once for each of 8 or 32 moments, told apart by masks.

| Tiles that need both views | Today: error; its second view and layer | 8 rays | 32 rays | 64 rays |
|---|---|---|---|---|
| `kirchhoff` 1800 | 3.4 / 5.0; 0.22 ms | 3.2 / 4.8; 0.29 ms | 1.2 / 1.8; 0.88 ms | 0.7 / 1.1 |
| `kirchhoff` 2515 | 3.5 / 5.8; 0.19 | 4.7 / 8.8; 0.10 | 1.8 / 3.3; 0.22 | 1.0 / 1.9 |
| `forces` 180 | 3.3 / 4.7; 1.25 | 3.8 / 4.9; 1.35 | 1.5 / 2.0; 5.14 | 0.9 / 1.2 |
| `flight` 18 | 1.0 / 1.3; 0.17 | 3.2 / 4.9; 0.10 | 0.9 / 1.3; 0.22 | 0.6 / 0.7 |
| `flight` 44 | 1.1 / 2.2; 0.24 | 2.9 / 8.7; 0.11 | 0.9 / 2.2; 0.28 | 0.7 / 1.6 |

Times from palladion-l4-spot at 2,040 MHz, the structure's build included. Eight rays everywhere and the rest only where these met several things brings the 32 and 64 down to 15 to 26 and 25 to 51, at the same error. **I see no use left for them.** The one case was a small mover so fast that one view fails, as in `flight` 45, about 0.3 ms for 3% of the picture at 32 rays; the light of each instant now does that (above).

- **The driver's own structures that move with time** build slower (up to 7.8 ms) and trace no faster. They are out, and root `I6` stays as it is.
- **Colour from the first view** at a hit costs more than shading there (0.100 against 0.083 ms), before the light has shadows.
- **Clusters** exist on the L4 (revision 4). A mover already shares one structure among all its moments, so they gain nothing here; they belong to the raster's study. **Linear swept spheres** don't exist on the L4.

## Edges: rays against areas

Together with [study 4](2026-12-24-3d-picture-study-4-edges.md), whose page has the areas in full. palladion-l4, 1080p, ms over four places (my rays at 1,500 to 1,750 MHz); errors as study 4 takes them where they are its own.

| | `kirchhoff` 1800 | `classroom` 90 | `forces` 180 |
|---|---|---|---|
| Four rays more at every edge pixel | 0.15 | 0.22 | 0.16 |
| Twelve rays more | 0.29 | 0.56 | 0.44 |
| **Areas where the picture differs by more than 16** | **0.19** | **0.28** | **0.65** |
| *Worst hundredth of the frame:* four places, four rays more, twelve more | 1.01, 0.75, 0.61 | 1.01, 0.85, 0.71 | 2.14, 1.75, 1.46 |
| Areas, the same measure, over study 4's four places (its agent's figures, from the form before its last) | 0.95 to 0.60 | 0.95 to 0.75 | – |
| *At edge pixels alone:* four places, areas | 8.7, 1.7 | 3.7, 1.6 | 14.6, 3.6 |

Over the whole frame the areas show little, because they treat only 1 to 6% of the pixels, the worst ones; the last line is the one to compare.

**Areas are the form.** Four rays cost about the same in light scenes and less in `forces`, but they only make better what the four samples have found. Half of the error at edges is surfaces that none of the pixel's own samples meet, and a rule that asks the finished picture finds those. A test by contrast on the pixel's own samples lost more time than it saved.

## What I would build, and what it replaces

One view at the middle of the shutter. Four parts, all of them in the tiles where things move against each other; still tiles and those that move as one don't change.

1. **The tile's list names things, not motions:** which thing, its depth along its way, and its nearest depth. Nearest first, at most eight. Two starts of one thing are one if they lead to the same place within 2 pixels at several moments; the shutter's two ends alone don't tell, for after a whole turn they are the same. Any pixel of the tile counts.
2. **The search by pose,** nearest thing first, and the rest left out once something nearer is found. It needs the way from a moment back to the view, so the inverse of what the description gives. The table of poses is built by incremental-animation (`prepare_poses()` on `c12/n4-moments`): for each draw as many as its turn needs, at most 4.5 degrees apart, two for what only goes straight on. `forces`, the largest here, has 223 things.
3. **The queue of hidden instants:** the pixel and which of its instants nothing shows. At most four rays each into the shadows' structure, for solids alone. The fill where something bends, where the device or the preset has no rays, and for whatever comes late.
4. **Light at each instant for polished things that turn by more than about 10 degrees,** in place of the view's, told by the draw's code, with the angle measured along the way. One view was still good at 11 degrees without it and no longer at 22. The rule that more than a quarter turn takes eight plain steps can go.

**It takes out** the second view's raster, corners, normals, light and motion; its lists and the choice of its tiles; the layer beneath the first view, with its surfaces and light; the second glass slab; and the search in two views.

**Two things change for others.** The picture's margin has to be twice as wide for what comes in from outside, because each moment is up to half a shutter away and not a quarter. And study 4's areas have to be there first, or eight places for as long as they aren't.

### How I would cut it

I'd stand on `c12/tile-classes`, once its module with "which tiles of another view" and "which pixels want what lies hidden" is there, and merge incremental-animation's table of poses when it lands. Both are there now, so the branch is `c12/one-view`.

1. **One view and the search by pose, unlit and lit, behind a switch**, with the fill for hidden instants. Judged by this page's frames. From here on both forms can be timed in one engine.
2. **The queue and its rays.** After it the switch can go over to one view, if study 4's areas are in.
3. **Glass from one slab,** solids and slab looked up apart. First the measurement that is missing here.
4. **Out with the second view,** and only then the savings in memory and in the number of passes.

Steps 1 and 2 are mine alone. In 3 I touch `glass`, in 4 the views' nodes, so those two wait for whoever has them open.

## What stays open

- **One view as a whole in the engine,** timed. Everything above is the sum of passes measured apart. Not at 4K either.
- **The search in `hub_gear`** eats what it saves in an unlit frame. Moments in which a thing doesn't reach the tile should go before the pixels ask.
- **Shadows and sky on what turns.** My light is the engine's without shadows. A hidden ray's hit needs light of its own, and which share it takes isn't decided; the nearest pixel of the same surface would be my first try.
- **Edges that take along what stood behind them** (`forces`; a blue line over the table in `flight` 104). To be solved with the areas, which know the shares.
- **How many instants.** Today's cap is 64 a pixel. Over 450 pixels they lie 7 apart and show as a comb on a thin glint. Giving each pixel its instants at a shifted place turns the comb into grain and leaves the error as it is.
- **What the light of each instant costs with shadows.** The 1.6 ms are without them.
- **Glass over what a ray finds,** and glass that turns fast.
- **Motion, not paused frames, in the viewer's score.** The pairs above are only a stand-in.

## Where everything is

- Code: branch `scratch/3d-rays`, `spikes/3d-rays/`. `rays.cpp` and `rays.slang` are the study's own renderer (each command is described at the top of `rays.cpp`), `moments.cpp` writes a frame's solids at every moment, `look.py`, `flicker.py` and `seen.py` are the measures. The engine's changes on the branch are switches for this trial and not for landing.
- Scenes: `kirchhoff`, `hub_gear` and `forces` from `perf/c11/unseen/1`, `classroom`, `gearbox`, `diorama` and `ripple` from `examples`, `volume` from `perf/c11/library`, `flight` and the cloth from `spikes/3d-rays/scenes.py`.
- Pictures: `~/.local/share/palladion-3d-picture/rays/` on the MacBook, side by side, the exact one always last.
- Checks: rays and raster see the same triangle in all but 0.0012% of the samples, on the software driver and on the L4. All kernels ran with the validation layer and no message. Errors come from the software driver, times from the L4.
