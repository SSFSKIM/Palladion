# `--light plain`: fast 3D previews on a Mac (C12 N4)

The owner approved a trial on 2027-01-01 ("yes try one fast 3D preview option for mac"), for Manim-like scenes, as an option beside `full` and `quick`. Full quality and every default stay as they are.

**A Mac spends most of a simple 3D frame on going over the picture again: samples go to memory, then are shaded, composed and coded, and shadows are asked of rays. Under `--light plain` a view is drawn forward in one pass whose samples never leave the tile, finished, composed and coded there, with a map for a sun's shadow.** That takes a seventh to a half of the GPU's time, and a half to nine tenths of a whole film's:

| | linked rings | planets | a lecture's see-through box | orbit |
|---|---:|---:|---:|---:|
| GPU ms a frame, M2 Pro, 1080p: full, plain | 7.36, 1.13 | 2.57, .70 | 4.61, 2.21 | 5.56, 3.03 |
| launch to finished MP4 by x264 with the film finish, s, M1 Max: full, plain | 1.80, .72 | 1.06, .69 | 3.19, 2.83 | 3.83, 1.89 |
| the same without the finish: full, plain; ManimGX 0.1.1 | 1.49, .65; .76 | .81, .63; .47 | | 2.76, 1.64; 1.93 |

## What was tried, and what it says

Before it was built. Figures: GPU ms a frame, M1 Max, 1080p.

| | orbit | linked rings | planets |
|---|---:|---:|---:|
| today: surfaces, light, rays, output | 3.61 | 5.03 | 1.59 |
| colours to memory, then one compute pass (`view3d.raster.planes.metal`, which exists), no shadows | 2.62 | .85 | .93 |
| one pass, the look at its end | 3.13 | .65 | .77 |
| **one pass, the look in the fragment** | **1.76** | **.32** | **.49** |
| the same with a shadow map | | **.36** | |
| geometry, clearing and coding alone | .8 | .48 (an older end) | .47 (an older end) |

- **The look belongs in the fragment on Apple.** In the tile's kernel it costs 1.3 ms of orbit, in the fragment little that can be measured. What a sample then holds is what it shows, so sRGB bytes do for it: 4 bytes a sample.
- **The end reads each colour of a pixel once** (`get_num_colors`, `imageblock_data_rate::color`). Reading four samples of every pixel cost .2 ms of each frame.
- **A kernel with a thread for each 2x2 block** needs a pipeline that says its thread group isn't the tile's size (`threadgroupSizeMatchesTileSize`). Said otherwise it runs all the same, with places that count pixels between tiles and threads inside one; only Metal's validation tells.
- **See-through things decide whether it is worth having.** The one real lecture scene with 3D (`volume`: a see-through box, lines, text) gains nothing from a form for solid things alone. There lists take 2.20 ms a frame, `tile.cpp`'s layers in tile memory 1.63, and .55 of either is the output's pass. That member is exact and exists; the daemon doesn't ask for it (`Parts::tile_layers`). So the form for layers was built too.
- Whole films are bound by the start (some .4 s) and by the encoder from here on: three scenes together 2.7 s, 4.9 today, ManimGX 3.3 on the same machine.

## What an author gets

`--light plain` on any command that draws. It gives up: shadows soft by their distance (they have one softness), the dark where things stand close together and shut out the sky, what polished things mirror, and of the finish its glow, veil and grain. Exposure, grade and dark corners stay. Shapes, materials, pictures and lines on surfaces, the order of see-through things, text, and the frame's times are those of the full light. On Linux it is refused by name: `quick` is that machine's.

A scene doesn't change its look from one frame to the next because something see-through came in: what a lamp's shadow is drawn by is decided by the option, never by what else is in a frame.

## How

`cpp/render/view3d/include/.../plain.h` says what it is, and `plain.cpp`, `sun_step.cpp` and `shaders/view3d/{plain_draw,plain_end,sun_map,sun_arrives,sun_fit}` are all of it.

1. **A view of plain light is a kind of its own, `engine.plain3d`,** that no member draws by itself. As `engine.view3d` it was kept between frames, and the chain then drew it from what was kept, without its shadow and without a word. So it is drawn in one pass with what reads it, or the job fails by name.
2. **Twelve fused forms**, each view with the picture that reads it alone (two frames of a passage may have the same 3D): to the two planes of a video, those with the finish between, and to the composite's picture for every other output (10 bits, PNG); each for solid things alone and for layers; each with its samples in tile memory alone or, past some 5 million triangles, with memory.
3. **Solid things** keep what they show, 4 bytes a sample in sRGB, which hold 0 to 1: under a finish's exposure below 1 they hold it as exposed, and videos in PQ and Display P3 are refused. **With layers** a sample keeps its light too, since light goes through the look mixed: the draws are `tile.cpp`'s, one kernel a pixel orders and mixes, and one for each 2x2 block codes.
4. **The sun's map is passes inside the forms**, not a node: a compute pass finds the box of what is in sight and casts, and 1024 to 4096 texels a side, by the picture's size, lie over that, held still in the world. What a formula places is found by a pass over its corners. What the lamp's `casts` leaves out, as the default lamps do the walls round a scene, is in neither; and where a sun casts, the list of copies has those out of sight too, since their shadows may be in it.
5. **A tent of three texels, with two texels deeper for each one that a tap lies away.** Without that, what stands in the light on a floor has a dark line at its foot. A fragment's place and normal are taken where it is covered (`centroid`): at the pixel's middle a round thing's edge had dark dots that crawl.
6. **A scene is drawn by it whole or not at all** (`beyond_plain`), decided from the package, so its look is one from end to end. What it doesn't draw has the full light, and the job says what was found first. Which of the two it is stands in each frame's key: an edit at a scene's end can change it, and then no earlier part of a video is used again.
7. **The finish under it** keeps what needs no other pixel. Bloom, halation and veil are 0 and so is the grain.
8. **The registry** is the daemon's own with the forms added (`source::add_plain`), and the option's name is in the render key where `quick` is.

## Accepted by

- **Full and quick light are unchanged.** 78 contact sheets and films of 31 scenes by this branch and by `main` on an M2 Pro, each by both lights and the frame loop: 77 have the same bytes, and the last, a film, the same 600 decoded frames.
- **Its picture beside the full light's**, looked at scene by scene: shapes, images, marks, cuts, glass, labels, views and fades are in place, and what differs is what it is said to leave out. Planets and the lecture's box are 70 dB and more from the full light's, the rings 49, orbit 42.
- **No swimming**: with a still camera nothing that rests changes, and nothing was seen to crawl while one turns.
- `plain_gpu_test.cpp`, under Metal's validation: every form's picture beside the full light's, the planes beside the picture, shadows by what is in the sun's way (out of sight, left out by the lamp, square to it), a low exposure, and a passage between two pictures of the same 3D. `jobs_gpu_test.cpp`: its frames' names, and what it refuses.
- Orbit misses the goal of half the GPU's time by a little: on an M1 Max .8 of its 1.88 ms is geometry, clearing and coding, which no light changes.

## Not now, with what each would bring

- **Drawings that lie in the world** (`P.InWorld`), which scenes of planes in space have: their strokes and paints are read as pictures, which the pass would sample in its card's fragment.
- **A second map, or six sides, for a panel's or a ball's shadow**, and a softness that follows the lamp's size: the lamps of a scene that states none are large, so their shadows are far softer in the full light.
- **Less light where things stand close**, for rooms. What is in sight isn't known before the pass ends, so it takes a depth pass first.
- **The start of a film** (.4 s), and the film finish at full quality on a Mac (its glow alone 2.2 ms on an M2 Pro).
