# Study 3 of the 3D picture: densities and round things as layers

The question, from [the design](../specs/2026-12-24-c12-3d-picture-design.md) (sections 3 and 9): can glows, haze, light shafts, clouds, balls, tubes and cones be drawn from a formula, asked at any pixel and any moment in the last compute pass, instead of from see-through triangles?

**Yes, for all of them. Densities should come first, and it isn't close.** On an L4 at 1080p a soft glow over the whole picture costs 0.02 to 0.03 ms, and 0.23 ms with eight moments of blur. Authors build that look today from nested shells or discs: twelve shells cost 54 ms with see-through triangles by number and 63 with today's lists. A glass ball over the whole picture, lit by one lamp, costs 0.09 ms against 2.3 and 4.1. With blur it is 0.7 against 10 and 13.

Pictures: `~/.local/share/palladion-3d-picture/round-layers/` on the MacBook, five sheets numbered 1 to 5. Probe: `spikes/round-layers/` on the branch `scratch/3d-round-layers` (f0c15c02b), outside the engine.

## What becomes a layer

| Kind | Verdict | Why |
|---|---|---|
| Soft ball, also stretched | **Layer, first** | The cheapest, exact, and the part that clouds are built from |
| Lamp's halo, cone of light, height haze, window's shaft | **Layer, first** | Each looks right as it is (sheet 1), and authors have no other means |
| Beam (a tube of light) | Layer | The same code as the cone. Not shown in a picture of its own |
| Cloud | **Layer: many soft balls of one colour, with noise on their outlines** | Without the noise it looks like fog. With it, it looks like a cloud (sheet 2) |
| Ball, ellipsoid | Layer, after the densities | Outlines better than 16 samples. `forces` is the one shot that has them |
| Tube, cone with flat ends | Layer, last | Cheap, but at their ends the outline is only as good as 8 samples. `kirchhoff` has two glass tubes |
| `forces`' skin: a smooth hull round several balls | Triangles | No closed form. A soft density in its place is another look, which the author must choose |
| Specks smaller than a pixel (`forces`' electrons, 620 a molecule) | Triangles | Too many for a tile's list, and at half a pixel a ball comes out a third too large |

## The forms

Each layer has a space of its own in which it is simple: the unit ball, the tube of radius 1, the cone r = z, a box. One affine map puts it into the world. A pixel's ray enters that space with the view's depth as its parameter, so where it goes in and out comes out as a depth, ready to compare with a solid. Every density gives its integral **between any two depths**, which is the question the design asks.

| Density | Closed form | Error against 20,000 steps, share of the largest: RMS, worst |
|---|---|---|
| Soft ball, (1 - r²)² | a polynomial of degree 5 | 4e-10, 5e-9 |
| Halo, 1/(r² + a²) less its value at the rim | an arctangent | 5e-10, 1e-8 |
| Beam, (1 - r²)² that fades along its way | three places along the ray are exact, since the degree is 5 | 2e-5, 2e-4 |
| Cone, the light falling as the square of the distance | in 1/z a polynomial of degree 4: three places set in perspective are exact | 2e-6, 2e-5 |
| The same, ended softly | the same three places | 2e-3, 5e-2 |
| Height haze | exponential, level rays included | 6e-10, 8e-9 |
| Window's shaft: a box with soft sides that fades | up, level, down: the level part exact, three places for each slope | 5e-4, 1e-2 |

- In 32-bit floats they lose at most 1e-5 more, if the ray starts at the layer's own depth. Started at a camera 300 radii away, the cone is useless and the others lose 1e-4. So the record states the ray at the layer's depth.
- On the GPU, single densities differ from pictures made in 8,000 steps by at most 0.2 of a code of 255, the cone by 1.2.
- A Gaussian needs the error function and has no end. The soft ball looks the same and ends, so that a tile can know that it misses it.

**A cloud's noise.** The noise is read once for each ball and ray, near the front of what the ray sees, and takes something off the ball's radius. The integral stays the ball's. It keeps its place on the cloud while the camera goes round by 20 degrees, in stills. I did not look at it in motion.

**Outlines.** How far a pixel's middle is from the outline follows from the formula and its slope. Error of the coverage at outline pixels, against 256 rays a pixel:

| Outline | The layer's own | 4 samples | 8 | 16 |
|---|---:|---:|---:|---:|
| Ball of 30 px, ellipsoid, disc | 0.018 to 0.019 | 0.094 to 0.102 | 0.067 to 0.072 | 0.040 to 0.043 |
| Pane | 0.010 | 0.093 | 0.068 | 0.036 |
| Ball of 1 px radius | 0.046 | 0.084 | 0.071 | 0.057 |
| Ball of 0.5 px radius | 0.090 | 0.059 | 0.033 | 0.034 |
| Tube, cone, with an end in view | 0.059, 0.074 | 0.084, 0.080 | 0.065, 0.077 | 0.045, 0.040 |

Densities have no outline: they reach nothing smoothly.

## What it costs

palladion-l4-spot, 2026-12-24, under the lock. All rows of a table are of one boot, unless it says otherwise. The GPU ran at its power limit during the layers' rows (72 W; core 795 to 2025 MHz, memory 6251), so the clock is not held.

**A layer that covers every pixel,** in picoseconds for a layer, pixel and moment, over the same pass without layers. At 1080p, 10 ps are 0.02 ms a picture.

| | 1080p, 1 to 16 layers | with 8 moments | 4K, sharp |
|---|---:|---:|---:|
| Height haze | 5 to 8 | 7 to 8 | 1 to 12 |
| Pane | 9 to 13 | 11 to 13 | 9 to 18 |
| Soft ball | 12 to 13 | 13 to 14 | 14 to 22 |
| Beam | 13 to 16 | 16 | 16 to 25 |
| Halo | 16 to 17 | 17 | 19 to 23 |
| Ball, two shells, no lamp | 14 to 17 | 18 | 12 to 20 |
| Cone of light | 20 to 22 | 22 to 23 | 23 to 33 |
| Window's shaft | 17 to 24 | 23 to 24 | 25 to 33 |
| Tube, cone, two shells | 22 to 26 | 24 to 26 | 26 to 42 |
| Ball lit by one lamp, by three | 42, 54 to 56 | 43 to 44, 54 to 58 | 53 to 61, 63 |
| Soft ball that a lamp shines into, 1, 2 or 3 places | 26, 33, 37 | 26, 32, 38 | 32 to 46 |

Colours in what is let through (tinted glass, smoke) add a fifth to a third. The cost for a layer stays the same up to 16.

**What order costs.** The figures above take the layers as the list has them. Where layers lie in one another:

| | 2 | 4 | 8 |
|---|---:|---:|---:|
| Densities that cross, one kind | 24 to 40 | 35 to 49 | – |
| Panes sorted at the pixel | 26 | 38 | 64 |
| Balls sorted at the pixel | 48 | 67 | 113 |
| Four densities of four kinds that cross | – | 92 | – |
| Densities cut by glass, any kind, one kernel | – | 121 | 193 |

The last row is dear: at 1080p with eight moments and eight such layers in every pixel, 26 ms. It has not been tuned. It must stay a class of its own for the few tiles that need it.

**Against triangles.** Whole frames less the wall behind them, GPU ms. "By number" is gpu-driven-rendering's trial (`scratch/n4-numbers`, e401630ca), which `c12/n4-see-through` has since replaced. "Lists" is its base, the closed 48th. Both give the same pictures of these scenes within one code. The layers are lit by one lamp, as the triangles are; their lists' making is included for the drifting balls.

| | Lists | By number | Layers |
|---|---:|---:|---:|
| 1080p: one glass ball over the picture | 4.05 | 2.33 | **0.09** |
| – with blur | 13.4 | 10.3 | **0.74** |
| 1080p: 100 drifting balls, 1.1 a tile | 4.11 | 2.76 | **0.18** |
| – with blur | 10.3 | 8.0 | **1.2** |
| 1080p: 400 drifting balls, 4.6 a tile | 26.6 | 21.7 | **0.98** |
| – with blur | 50.4 | 42.4 | **7.2** |
| 1080p: one glow, twelve shells against one soft ball | 62.8 | 54.4 | **0.03** |
| – with blur | 134 | 118 | **0.23** |
| 4K: one glass ball | 16.4 | 9.3 | **0.50** |
| – with blur | 54.8 | 40.1 | **3.5** |
| 4K: 100 drifting balls | 14.5 | 9.4 | **0.52** |
| – with blur | 41.5 | 30 | **4.6** |

The 4K triangle rows and the 100 balls beside them are from a second boot; the glass ball's layer is from the first. The bar was that triangles as quick, blur included, end the idea. The nearest they come is a sixth.

- **Lists:** every tile asks every layer whether it can touch it. 0.015 ms for 100 layers and 0.054 for 400 at 1080p, 0.073 at 4K.
- **The cloud** of 34 balls, which lies in 28% of the tiles, up to 16 deep: 0.05 ms as a glow, 0.11 lit, 0.18 lit and with noise. With eight moments 0.30, 0.81 and 1.36.

**Fewer moments for soft things.** What eight moments buy depends on how far a thing moves against its own size. The error, as a share of a soft ball's brightness:

| Moved, in radii | 1 moment | 2 | 4 | 8 |
|---|---:|---:|---:|---:|
| 0.1 | 0.2% | 0.05% | – | – |
| 0.25 | 1.3% | 0.3% | 0.1% | – |
| 0.5 | 5% | 1.2% | 0.3% | 0.1% |
| 1 | 19% | 3.7% | 0.9% | 0.2% |
| 2 | 51% | 6.9% | 1.1% | 0.2% |

Most glows in a moving camera need one or two, so a density's blur costs a fraction of the figures above. Glass outlines need all eight, and at 190 pixels of motion eight show as steps, as they do on solids (sheet 5).

**Where the time went.** The first form of the kernel kept each pixel's layers in arrays reached by a running number. The driver put them into memory: sixteen soft balls with eight moments took 34 ms, now 3.7. Whoever builds the fold: carry the sum along where the list's order will do, and write the loops out where it won't.

## How a layer meets the rest

**One rule, in two parts.**
1. *Flat things cut the ray:* shells, panes, fragments, the solid. They are met in the order of their depth.
2. *Between two cuts, each density asks how much of the others lies before it,* at two places of the part of it that is seen. Together they take exactly what the stretch takes. No density has a place in any order, so nothing jumps when two pass through one another (sheet 4).

Random colours, codes of 255, RMS and 99%, against 3,000 steps:

| Thick through the middle | By the depth of their middles | Asked at 1 place | **Asked at 2** | Cut at every beginning and end, and mixed |
|---|---:|---:|---:|---:|
| 2 densities, 0.3 | 0.9 / 4 | 0.2 / 1 | **0.0 / 0** | 0.5 / 2 |
| 2 densities, 1.5 | 6.5 / 27 | 1.8 / 7 | **0.3 / 1** | 3.4 / 12 |
| 6 densities, 1.5 | 12 / 35 | 3.6 / 12 | **0.7 / 2** | 3.6 / 12 |
| 6 densities, 5 | 29 / 91 | 8.9 / 33 | **1.6 / 6** | 8.0 / 26 |

So a cut at every density's edge, as the fifth draft has it, is both dearer and worse than asking. **The case the design asked for** (a haze over the view, a tinted pane in it, a glass ball half in a small cloud, a solid behind): 0.16 codes RMS, 1.5 at 99.9% and 3.3 at worst, against small steps on the processor that share no code with the kernel (sheet 3). In the order of their middles: 3.2 RMS, 16 at worst.

- **Many balls of one colour are one density.** Unlit, order among them does not matter, so any number of them add up without asking. `forces`' two clouds are two such groups.
- **Balls that don't touch** need no sort at a pixel. Sorted once by the eye's distance squared less the radius squared, they are in order on every ray (50,000 random pairs, none wrong). A tile is marked if two of its balls touch.
- **Fog on the glass behind it** follows from the rule: what lies before the pane dims it, what lies behind is dimmed by it.
- **Root `I4`** holds as it is, if a glow dims what is behind it as much as it covers: it then has a weight, and stands right over the bare background too. A glow that only adds light has no weight there, and by `I4`'s own rule vanishes. The draft's "adding" needs this settled.
- **Four densities a tile are too few,** counted one by one. By the loose bounds used here, my room (six panes, two lamps, a haze) lists 5.7 a tile and 9 at most, and 72% of its tiles more than four. The street lists 2.5, and 12 at most far down the road. Counted by colour, the room's six panes are one, which leaves six. So the limit should be on groups, and nearer eight. Six that ask one another were checked for their error (table above), but only four were timed. The pictures' kernel keeps eight at a pixel and drops the rest.

**Light.**
- *On glass:* both shells take the lamps with the engine's own shading, 25 ps for the first lamp and 6 for each further one. With blur, lighting them once for all moments saves a quarter to a half.
- *In a cloud:* a ball's own shade toward the lamp is closed. At three places along the ray the light is within 0.6% RMS of 2,000 steps, at two within 1.2%, at one within 4.3%. Through all the 34 balls of the cloud it costs 0.5 ms for one place and 1.3 for three at 1080p, too much for a pixel. It is smooth, so it belongs on cells of 8 x 8 pixels or into the air's grid. The cloud on sheet 2 was lit at the pixel.
- *From the air's grid* (tile by depth, how much of each lamp arrives): the formula should read **every slice that the density crosses**, and take the closed form between the slices' borders. With 32 slices that is within 0.6% RMS of the light in a soft ball of thickness 5, with 16 within 2.1%. Reading the grid at two places misses by 4 to 20%.
- A shaft or a cone knows only its window or its lamp. What stands in its way casts no shadow into it without that grid.

## The record

- **What it is, about 48 bytes:** kind; flags (light or display colour, lit, group); entity; colour; opacity, or optical depth for a world unit; tint; four numbers of its shape (core, softness of the sides, near end, depth of the noise).
- **Where it is, 48 bytes each for the shutter's opening and close:** the affine map from the world to its unit space, the camera apart.
- **For the frame, 64 bytes a layer and moment, written by a small pass:** the ray in the unit space at the layer's own depth: a point, what a step in x and in y adds, the direction. This row is all that moves. The normal for lighting follows from it too.
- **For a tile of 16 x 16:** a count and a start, the layers' numbers with the nearest first, and its class: thin or apart; densities that cross; glass among densities.
- The answer to the design's question (from this depth to that one): light added and light let through. For the fold also where the density begins and ends, since that is what the others ask for.

## For the SDK (proposal to C5-3d-content, not built)

- `Glow(at, radius, color, strength, core)`: the halo.
- `Haze(color, density, floor, height)`: the height haze, one or two a scene.
- `LightCone(at, to, radius, color, strength)`, better as a lamp's own property: this lamp is seen in the air.
- `WindowLight(corners, direction, length, softness, color, strength)`: the shaft. `reading_room` would need it for each pane, or later for a picture of the window.
- `Cloud(points, radii, color, density, detail)`: the group, with noise from `detail`.
- Strength as **the opacity through the middle**, which an author can guess, and not as a density.
- `Sphere`, `Cylinder` and `Cone` exist and become meshes. The package has to say that they are a ball, a tube, a cone; then a see-through one is a layer without anything new to learn.

## What is not known

- **Metal.** Nothing was run on the mini.
- **Whole shots.** `forces` was not redrawn with layers. With its see-through clouds in view it takes 1.8 to 1.9 ms a frame, elsewhere 0.7 to 0.9 (causes ledger). By the figures above eleven soft balls a molecule would cost about 0.05 ms. That is a calculation.
- **`reading_room`'s half-round window.** The shaft is a box. Its panes are parts of rings, and need a form of their own or a picture that is read in a few places.
- **Two halos that cross** are up to 10 codes off in single pixels, since they borrow the soft ball's curve for the order.
- **Smooth dark glows in 8-bit video** may show bands. The engine has no dithering that I could find.
- **Glass and the grid's shadow, a layer in a mirror or as a caster of shadow.** The forms take any ray; only the pixel's was tried.
- **Films blended by the raster** were not timed against halos. A disc that faces the camera costs less there than anything here, but cuts hard where it meets a table.

## How it was measured

- `spikes/round-layers/layers.slang` is the kernel, `probe.cpp` a Vulkan program of its own round it, `probe.py` drives both, `forms.py` holds the formulas in numpy against brute force, `pictures.py` the pictures, `triangles.py` the same balls through the engine (`pld-frame-stages held`, 120 frames, every frame described beforehand). `rows/` holds all rows.
- The layers' pass reads a solid's depth and colour, tone-maps and writes ten bits a channel. It stands in for the fold and isn't it.
- On sheet 1 the left pictures are frames of the engine, the right ones are my own scenes over solids traced in numpy. They compare looks, not scenes.
- A repeat of the layers' rows on palladion-l4 came out 7% slower in the middle, nine rows in ten within 20%.
