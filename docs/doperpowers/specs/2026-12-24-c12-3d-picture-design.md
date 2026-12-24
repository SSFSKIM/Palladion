# The 3D picture, designed as one

Asked for by the owner on 2026-12-24 ([below-package design](2026-12-11-below-package-design.md), end of 4.8): from the surfaces on screen to the encoder's input, one design that follows from speed and quality alone. Held by Palladion-advisor, with 3d-light for the light.

**Status: section 2 is settled (2026-12-24) and binds: what the parts hand each other, in which form.** Whoever finds it wrong brings the case to Palladion-advisor, and it changes here before it changes in a branch. Sections 3 to 8 are the proposal it carries; section 9 says which measurements decide them, section 10 in which order it is built and by whom.

## Progress

- [x] (2026-12-24) First draft, from what was measured up to this day.
- [x] (2026-12-24) Second draft, after gpu-driven-rendering, 3d-light and cinematic-rendering: glass that moves is handed on as slabs, a sixth thing for rays, shares of a fixed size, the still view kept for later frames, meshes in clusters.
- [x] (2026-12-24) Third draft, after C12-cards, render-research, light-transport and progress-explainer: the lens and the finish, layers with samples and an order in one plane, the overlay as a record for each tile, the number of moments by tile.
- [x] (2026-12-24) incremental-animation's reading: views at a quarter and three quarters of the shutter, one finished picture where a tile moves as one, the order of the first passes.
- [x] (2026-12-24) Fourth draft, after C4-frame-output, C12-package-shaders and N3's lead: where the tone map stands under a finish, what a layer lets through, what lies behind a soft solid, the graph's rules. Fragments settled by measurement: depth, slopes and colour from the raster, four places, thin films blended (`reading_room` as delivered 19.9 to 7.8 and 15.8 to 6.2 ms).
- [x] (2026-12-24) Fifth draft, after the frame loop's lead (what has to be known before a frame is drawn, and what a retry may cost) and an independent critic's first round: light that doesn't move with its surface, what a layer answers when it has depth, bloom from a small picture of its own, a budget that has to add up, fusing as a choice of the plan, rays for what the views lack (study 9). Taken out: the cone of normals, slabs cut at a layer.
- [x] (2026-12-24) The critic's second round, C4 and 3d-light on the fifth draft: which light bypasses the look, the number of sample places, how the pixel's share is asked, where bloom's level and the exposure act. The critic has no objection left that would force a format to be redone. **Section 2 settled.**
- [x] (2026-12-24) Study 3 answered; study 1 in its main point; study 4: areas at visible edges.
- [x] (2026-12-24) Rewritten to levels, the highest first, after the owner's three priorities; studies 11 and 12 begun; one view in place of two as the direction.
- [x] (2026-12-24) Study 9: **one view, in the middle of the shutter. Section 2 changed accordingly and binds** (solids, fragments, tiles, what is stored).
- [ ] The other studies of section 9.

## 1. What it is for

An author writes a lit scene with glass, glows, drawings on cards and labels, and the camera and the things move. The finished frame should look like film: soft shadows, clean edges, blur without ghosts, metal that mirrors the room, water that bends light, air that shows it.

**The highest level comes first, and every level is made fast** (the owner, 2026-12-24: visual expression, picture quality and speed are pushed together). So a time budget says how fast a level is to come and never whether it is built. The levels are those of the [below-package design](2026-12-11-below-package-design.md), section 5: *lit*; *with lens and finish*; *rich*; *path traced*. A scene pays for what it holds and for nothing else.

**What the level *rich* holds, and who brings it:**

| Part | Form in this design | Who | Now |
|---|---|---|---|
| Polished metal mirrors what is around it | rays along the mirrored lobe, only for surfaces that need them, as a loop that goes on while the thing met is itself polished: two steps ended by the fill by default, one as the faster option, three if the third costs under a tenth of the clock's frame ([definition](2026-12-24-3d-light-definition.md), which follows the chain to its end). In the inside of a clock 59, 29 and 11% of the pixels are then visibly off with one, two and three steps (study 12); against eight steps, two are off by 0.4 of a code in the worst block of `gearbox`, 1.3 in `classroom` and 5.5 in `hub_gear`, four there by 1.4 (`C9`). **To be tried as the default:** a stop by what is left of the light, the product of the mirrored weights, with a cap of four, so that only steel facing steel pays for a third step. The light at the point a ray meets is taken from the picture where depth and draw agree, and shaded anew elsewhere | 3d-light; `C9` draws the exact pictures first | rays being built; the owner sees the look before the engine has it |
| Many local lamps | lamps chosen by what they would bring | 3d-light | being built |
| Images on surfaces, authors' own materials | the material as a description of scattering, a class of tiles of its own: colour, opacity and light as a formula of place, time and images, which the engine's lamps light | C5-3d-content (#899, #900, #902), C12-package-shaders (#974) | offered for the 50th |
| **Painted and drawn 3D: a material that reads the light** and answers with colours of its own | called once for each surface of a pixel *after* the shares, with the arriving light of up to four lamps that it names and of the rest together, shadow in it and without. Its pixels are a list of their own. The author gives the edge between two tones a width, or the grain of the shares shows. In a blurred frame it is asked once, and its colour moves with the surface. *Proposed:* its colours are shown colours (`O`), as a layer's in the world, so no look touches them: AgX with film contrast shows 73% of sRGB's colours exactly and none of the purest; scene light by a word | C12-package-shaders, with 3d-light | begins; first in study 12's painted bay: shadow with a colour of its own for each kind of thing makes the painting, before any brush |
| Light that is staged | a lamp that lights only the things it names; a sun or sky that is seen and doesn't light: a mask on the draw | 3d-light | asked for |
| Glows, haze, clouds, shafts of light | densities as layers (section 3); the lamps' light in the air on a coarse grid | C12-densities, the grid with 3d-light | halos, cones, shafts, haze and mist drawn from the author's Python; 0.01 to 0.43 of a step RMS from an integral by small steps; offered for the 51st (#982). On an L4 at 1080p, sharp: the first thing in the air over the whole picture 0.31 ms (the tile's long path, not the formula), each further glow 0.05, 24 lamps' halos 0.30. **Next: clouds that hold up beside a photograph,** marched, with light that scatters inside; their place in the frame serves authors' shaders in space and fields as well; then balls by formula |
| Lens and finish; drawings on floors, walls and turned cards | section 5a | C4-frame-output, C12-cards | finish measured; planes designed |
| Solids cut open | [a cutter takes part of them away](2026-12-24-solids-cut-open.md) and the face is filled. The face goes by its cutter's pose; a point found on a cut body is asked against the cutters at its instant. *Proposed:* on a plane the face is a drawing, its outline the segments that the crossing triangles leave there, filled by winding and lit as a solid, so its rim is exact | C5-3d-content, the rays 3d-light | record written |
| Water and glass that bend light | a ray through the solid, a class of tiles of its own | open | waits for study 11, after things that move |
| Light thrown back by a room | **light kept in the scene:** cells on the surfaces (10 cm in the first form) that hold the light arriving from all round, made once from the package where nothing moves; frames read it, and so may the end of a mirrored chain, haze and glass | C12-film-light, with 3d-light; who builds it is decided when the form with movers stands | first figure (study 11): the matte part for a five-minute 1080p60 film in 2 to 4 minutes on an L4 where only the camera moves, blotches in the dark at 0.23 to 0.53 of a code by size; samples shared over 27 frames alone cost 10 to 20 times that. Each frame asking the cells by itself, without a window over frames, is out (32 rays 1.1 codes). *With things that move* the time between two askings has to follow them: at 1.2 m/s every 32nd frame still does, at 6 m/s every fourth to eighth |

**Two studies stand above the parts.** Study 11 measures what one path-traced estimator for all light costs on an L4, with samples shared between neighbouring frames; if that is minutes for a five-minute film, several rows above become one. Study 12 finds what a viewer misses first beside the films that 3D is held up to, in the renderer and outside it; the order of the rows follows it.

| At 1080p60 on an L4, with blur | Aim for five minutes | A frame may take | The closed 48th, new authors' shots |
|---|---:|---:|---:|
| 3D under one sun | 60 s | 3.3 ms | 12 ms, without shadows |
| 3D under three large lamps | 90 s | 5.0 ms | – |
| illustrated film with cards | 30 s | 1.7 ms | 26 ms |
| science, half of it 3D | 10 s | 0.55 ms, about what two encoder sessions take | 3.4 ms |

**These frames have no lens blur and no finish.** `C4` asks for up to 4 screens of layers laid down in an average frame, 2 of them blurred by the lens, and estimates 5 ms at 1080p for that and 10 to 15 for the busiest. What this design aims at, not measured: at most 1 ms for the lens and 0.5 for bloom, grade and grain in an average frame. Not in that: smearing layers over the shutter (about 0.15 ms a screen for each read, by estimate, and a streak of 20 pixels wants 20 to 40 of them if done plainly) and drawing the layers that change (1 to 2 ms for 20 to 30 figures). Study 8 measures the whole, and the owner gets the figures. *First of them* (`C4`, L4 at a held clock): the whole finish takes 0.15 ms at 1080p and 0.40 at 4K, and bloom's small picture 0.08 and 0.29 more where the fold doesn't write it.

**The budget for the first two rows, the level *lit*.** Every row has to come down to its figure, or that level's aim isn't met; each study reports against its row. What the level *rich* adds is not in it and is stated on top, part by part. Light is the largest item, and nothing is left over: what one row misses, another has to find.

| ms of GPU a frame, 1080p, blurred | One sun | Three large lamps | Measured so far, parts timed apart |
|---|---:|---:|---|
| Ids and depth, first view whole, second in its tiles | 0.4 | 0.4 | first view 0.21 `classroom`, 0.42 `container_port`, 0.70 `saddle` |
| Corners, normals and unshadowed light | 0.5 | 0.5 | about 0.8 for the light, and 0.45 a view for what the shadows' rays read, if it is a pass of its own |
| The structure for rays | 0.15 | 0.15 | 0.13 with rigid movers; 0.17 to 0.53 a moment for a large mesh that bends, which alone breaks the sum |
| Lamps' shares | 0.8 | 2.0 | 1.13 + 0.26 one sun, 2.36 + 0.26 three lamps |
| Sky and fill | 0.5 | 0.8 | 0.6 to 0.85 `classroom`; 1.6 `gearbox`, whose key views have the full side: half is tried first |
| Layers, fragments, overlay | 0.35 | 0.45 | with glass that asks for light, far more today: `forces`, `hub_gear` and `reading_room` pay 7 to 10 ms for light, sharp |
| The fold: blur, look, codes | 0.6 | 0.7 | the trial 0.42 `classroom`, 0.52 `kirchhoff`, 1.05 `container_port`; light in two parts 0 to 0.09 more |
| **Sum** | **3.3** | **5.0** | about 4.65 and 7 or more |

**Whole lit frames, measured** (3d-light, `c5/sky-line` 1836e68ee, L4 held at 1200 MHz, so about a third slower than in use; median GPU ms at 1080p with blur; `diorama` and `gearbox` have glass):

| | `classroom`, one sun | `diorama` | `gearbox`, three large lamps |
|---|---:|---:|---:|
| Whole frame | 8.1 | 21.6 | 18.4 |
| Lamps' shares | 2.4 | 6.1 | 4.2 |
| Sky and fill | 1.5 | 5.6 | 5.6 |
| The surfaces of both views, from ids to normals | 1.2 | 1.3 | 1.4 |
| Their light | 1.2 | 1.1 | 1.2 |
| What lies under the first surface; surfaces of glass, for its light | 0.2 | 1.2 | 1.2 |
| Motion, tiles, lookup | 0.9 | 2.2 | 1.6 |
| Glass over the shutter | – | 1.7 | 2.1 |
| *The same scene without light, one fused node* | 1.6 | 4.0 | 3.6 |

About half of what light adds is not light: its surfaces, shading and lookup are nodes of their own. They cost far more than what they compute or move (about 4,000 cycles a pixel for 1.2 ms), so lean kernels by tile class come first, then the light made where the triangle is fetched (gpu-driven-rendering). *First timing of the lean kernels* (L4 at about 1,965 MHz, 1080p, `classroom` / `gearbox`; kernels cut by hand, so only the times count, without what the list below costs):

| ms of the pass | today | lean |
|---|---:|---:|
| Find the surfaces | 0.52 / 0.57 | 0.20 / 0.21, a pixel's one triangle alone |
| Their light | 0.83 / 0.82 | 0.56 / 0.59, one surface a pixel; 0.46 without rectangle lamps |

*Form:* one plain kernel over the whole picture files the pixels it can't do in a list, and the general kernel runs over that list. So here the classes are **pixels and not tiles**, and no sorting pass is needed. Rectangle lamps are a choice of pipeline for the view; colours by formula and images stay in the plain kernel, since cutting them out saves nothing.

**The picture has a floor beside this budget (the owner, 2026-12-24).** Speed and quality are improved together, by better engineering, and neither is bought with the other: a form that is faster because the picture gets visibly worse isn't an improvement. So no row reaches its time by going below its floor. **The floor: at normal size and in motion, nobody notices a difference from the exact picture.**

| Row | Judged against | Known today |
|---|---|---|
| Ids and depth: edges | `C9`'s exact picture | 3.2 to 6.1 steps of 255 at edges, all from the four places. Seen (below): 9.66 to 9.75 at the worst place; bright spokes a pixel wide on black 9.24 (`hub_gear` at 480 by 270) |
| Lamps' shares | 1,024 rays a surface; 64 moments where things move | mean 0.02 to 0.10, worst hundredth 0.5 to 2.4 (OKLab times 100, 2 being just visible; #890, 4 shared rays without blur). At two rays with blur: to be stated |
| Sky and fill | the exact light | 0.36 with key views of half the side, 0.28 with the full side |
| Layers and fragments | sorted compositing; an integral by many steps | thin films blended out of order: 1 to 3 steps at the very worst |
| The fold: blur | 64 to 128 moments | two views 2.5 codes RMS where scene and labels both move, eight plain steps 4.1 |
| The whole frame, with every accepted error in it, in motion | the same, and looked at | first stretches, 480 by 270 with blur, on a trial head with the sky's cure (dfcfb2201): `gearbox` 8.73, worst place 7.28; `classroom` 7.43, 4.96. What flickers or crawls, by itself: 8.96 and 5.84 at the worst place, from thin bright edges in the dark that go on and off, polished metal, and the edge of a soft shadow; matte surfaces are clean in both |

- *The first value* (`C11`, 2026-12-24): **9.75 of 10 at the worst place of the picture, in motion.** The viewer is ColorVideoVDP, a model of the eye fitted to people's judgements of videos beside their originals; at 9.75 about 57 of 100 would pick the original, where 50 is guessing. It looks at a 24-inch 1080p screen from 0.6 m, and a place is 90 by 90 pixels, seen with the eye at rest and going along. [How it is taken, and the worst places](../../../perf/c11/stretch.md).
- *It takes the place of "the worst hundredth of a frame's pixels under 2",* for kinds of error lie ten times apart on that scale. What is just seen, in steps of 255, RMS: brightness that jumps once 0.9 or flickers 1.1; blotches or grain that stand still or travel with the surface 1.2 to 1.3; new noise in every frame 1.8 to 1.9; edges from four places 2.2; a shade that is off on part of a surface 2.4. **In a dark picture in a dark room blotches are seen at a third of a step.** The numbers taken at a pixel stay useful for finding a cause.
- *It is asked of the drawn pictures.* A finished 1080p file halves the colour's size, and that alone takes the worst place of thin coloured detail to 9.02 to 9.7 in nine of thirteen shots (`C11`). What the file takes has a column of its own and is render-delivery's: sharpened colour (#963), then a file with colour at full size as an option.
- *A row's own floor* is that value with everything else exact. The whole frame is held to it too, so the rows together have to stay under it: a study says how much of it its row uses up.
- *When time and floor can't both be held,* the default keeps the picture and takes longer. The faster form stays as an option of the preset, and the owner gets both with pictures and figures.
- *No new gate:* each study and each offer for a landing gives its row's error beside its time, and the second set of unseen shots is judged for both.

*The illustrated film* has 1.7 ms: 0.3 for the drawings that change, 1.0 for laying down cards at all their moments, 0.1 for the overlay, 0.3 for the codes. A see-through card over the whole picture costs 0.13 ms at 1080p where the processor knows the order and 0.2 where each pixel finds it, up to eight of them; from 16 on more. So eight moments of `branch`, 2.6 cards a pixel, are about 2.7 ms, and only tiles that need one or two moments bring this row to its figure (study 2). With blur and #912's cards `branch` stands at 6.3 ms, from 33.2.

The sums hold for a GPU that never waits. What counts is the finished file, so processors have to describe a frame in less than its GPU time.

An L4 has a second limit beside its memory: 72 W. The shadow study's rays ran against it. So every row is reported with clock and power beside it, and work saved can count twice.

An L4 moves about 300 bytes a nanosecond. At 1080p, 3.3 ms are 480 bytes for each pixel, for everything. Storing a picture of 16 bytes a pixel and reading it once costs 7% of that, and today's frame does so many times over. At 4K the same holds for four times the time.

**Where the time goes today**, by the measurements in the [causes ledger](../ledgers/2026-12-23-unseen-shots-causes.md):
- See-through things as lists: 27 of about 30 ms in the film, twice that with blur.
- The second view that blur needs: everything is drawn, lit and layered twice.
- Two passes that touch every pixel for blur: 2.3 ms in `kirchhoff`, more than its whole sharp frame.
- The picture stored between the 3D view, the composite and the output: 4.2 against 1.76 ms for an opaque 4K frame.
- Processors that describe eight moments of every object and label.

## 2. What the parts hand each other

**The rule: hand on what can still be asked at any place and any moment. Store a picture only where a later step reads its neighbours, another moment or another frame's.** Today every part hands on finished pixels at fixed moments, so each later part has to redo or reread them.

**This section binds what is handed on, in which form and with which rounding. It doesn't bind what is fused.** Whether steps run as one kernel, one after another over the whole picture, or one after another in bands of a few rows of tiles is the plan's choice for each GPU and size, and the result equals the unfused form's, as `B10` asks. A chain in bands ran 1.3 to 3.9 times faster than over the whole frame at 1440p and 4K on an L4, with lean kernels and mostly without memory traffic. **Study 1's answer for the last step on an L4:** light, look and codes in one kernel; two or three lean kernels in a row take 1.1 to 2.2 times as long at 4K, and bands gain nothing. What pays is what a kernel *carries*: one that merely contains code for overlays is 1.4 to 1.9 times slower on tiles without any, though that code never runs there. So a tile is sorted by what it has (an overlay first), and code for what it lacks is left out of the pipeline; a flag is not enough.

The last step, **the fold**, makes the frame. For each pixel, at each moment and sample that this pixel needs, it lays the see-through things and the overlay over the solid surface, applies the look and averages in the order that this section gives below, and writes the encoder's codes. It is a family of lean kernels, one for each kind of tile, since a pixel pays for the dearest path of the kernel it runs in: splitting 2D's kernels by content made single passes 1.5 to 4 times and the whole 2D node 1.1 to 1.25 times faster on the L4 (#904; there the limit was the memory a group shares). What it reads:

| | What it holds | Asked at | Stored |
|---|---|---|---|
| **Solids** | Which triangle each sample sees and its depth. For each surface in a pixel (two or three at an edge) its light **without shadow**, matte and mirrored apart | the middle of the shutter. Each moment finds a thing by its own pose | ids and depth, 8 bytes a sample; the light, 8 bytes a surface; motion: one for a tile that moves as one; else a table of poses, one entry a draw and moment; 4 bytes a pixel only for surfaces that change their shape. *In tiles that the lens reaches* also the next thing that faces the eye behind the first, light and depth, 12 bytes |
| **Shares** | For each surface that crosses the pixel within the shutter, how much of the light arrives: of all lamps together, a colour for the matte part and a number for the mirrored; four numbers for sky and fill | averaged over the shutter **for the pixel, not for the surface** | inside the shares' own passes about 16 bytes a surface, whatever the number of lamps, in every lit tile, since a share is found with its neighbours' help. *Handed on:* for each surface where shares go in before the picture is put together; one number in red, green and blue for the pixel where they don't |
| **Layers** | Every see-through thing whose place and colour a formula gives: a record each, and for each tile the list of those that touch it. The question: a ray, a moment, **from this depth to that one**. The answer: which samples it covers, the light it adds and the light it lets through, three channels each and not clamped, so adding, multiplying and tinted glass are one form. A flat thing has no thickness and cuts the ray; air and clouds are asked between one cut and the next, and there each asks how much of the others lies before it | any place, any moment, any point of the lens, exactly | records (turn, shift and scale over the shutter, the camera apart) and tile lists, no pixels |
| **Fragments** | See-through triangles that are no layer | *still tiles:* raw, four places a pixel in the tiles that have any, and an overflow. *Moving tiles and long lists:* folded beforehand into **slabs** | raw 16 bytes a place: depth, slopes, colour, the draw and its samples; a slab 16 to 20 bytes: colour, what it lets through, its nearest depth and its motion; 8 more where it holds both kinds of light |
| **Overlay** | A small record for each tile: nothing; one colour and alpha for all moments; or an address of drawn pixels, with a shift for each moment. A drawn pixel has the colour, and its alpha at the raster's sample places (four today) | *still:* one answer for all moments, today's stored picture, kept from frame to frame. *Moving as one:* one drawing read at each moment's place. *Changing:* colour and alpha for each moment | the drawn tiles alone, 5 to 20% of a picture; those that change within themselves are under 5% |

**Every colour says which light it is.** Root `I4` tone-maps the scene's light and leaves alone what an author gave a colour as shown: cards, axes and text in the world. So each colour handed on is *scene light* (`S`, with its weight `W`), *shown light* (`O`), or both; a layer's answer, a fragment and a slab carry it. The finished picture of a moving tile, and the kept still view, therefore hold:

| Finished picture, binary16 | Bytes a pixel |
|---|---:|
| No shown light in the world: `S`, `W` | 8 |
| With it, or with see-through surfaces before a bare background: `S`, `W`, `O` and `C` | 16 |
| Its light doesn't move along: the part that the share multiplies | 8 more |
| Something tints or multiplies shown light: `W` in three channels | 4 more |

`C` is the cover times the light's luminance, from which the formula below takes `o = C / Y(S)`; without see-through surfaces it is `Y(S)` and isn't stored. All parts are plain sums, so blur and lens spread them with the same weights.

Which of these a frame has follows from its description, for the whole frame.

**Light is averaged over the shutter and the lens, the picture over the pixel's area** (root `I4`, as written on 2026-12-24 after `C4`, `C9` and this page; `C4` builds it into today's composite for the 51st).
- *Over time and lens light comes first:* what reaches one place of the pixel while the shutter is open, through the whole lens, is averaged as light, and the look is applied to that, as in a camera. So a lamp's streak and its disc out of focus stay bright.
- *Each place has its own mean over time and lens,* never the pixel's: a lamp smaller than a pixel and out of focus would else be a grey disc.
- *Over the pixel the look comes first:* each place, or each surface weighted by its area, is developed by itself, and then the pixel is averaged with the overlay's shares. Averaged as light, a bright thing before a wall has a staircase for an edge with any number of places, since a twentieth of a lamp is white already; four places this way are cleaner than 256 the other way. It also makes a picture the smaller copy of the same picture drawn larger. A still edge needs one more look-up of the look for each of its surfaces, at 1 to 7% of the pixels. In moving tiles, which read whole pixels, an edge pixel hands on the mean of its light weighted by `1 / (1 + largest channel)`: 5 codes from the picture's mean over random pairs where the plain mean is 20 off (AgX; for PBR Neutral 13 and 23).
- *Something shown behind it:* where scene light shares a pixel, by time or lens, with a shown colour `b` (the bare background, a card, a painted sky), the pixel is `r = O + (1 − k)·o·TM(S/o) + k·W·TM(S/W)`, by channel, with `k` the colour `b` held to 0 to 1 (`C9`'s form). `O` is the shown colour's own part and stays as it is, `S` the light, `W` the share that it covers, `o` its opacity where it is present, the mean of `w` weighted by luminance: 1 for a solid and for a density's light. Over black this is what a black wall would give; over white, what covers the page for its share of the time. A thing that stands still keeps today's formula, and a half-opaque surface over black Manim's look. *Not the background taken into light by the look's inverse,* this page's first form: it eats dark things on a pale page.
- *Grain of rays isn't a place.* Where light is found by chance, its noise is averaged away before the look, or bright chances would be dimmed.

**The number of sample places is a value of the preset,** four today, and every record that holds something for each place is sized by it, since studies 4 and 9 may change it. If rays give an edge more places, they correct *how much of each surface* is visible; the overlay still meets the pixel at the raster's places.

**Two more things are handed on where a tile has them.** Nothing builds them yet; the places are kept.
- *Reflections:* the light that a mirror-like surface shows, apart from the solid's own light, and **four numbers for where it stands** (8 bytes, study 8): the matrix that says how what is mirrored shifts over the picture when the eye moves across the lens. A flat plate is sharp while the room in it is soft; a round shaft blurs it along its length and not across. It is made from the length of the mirrored ray and the normals beside it, and the same four numbers move a reflection when the camera moves within the shutter. A rough surface's highlight stays with its light.
- *Air:* how much of the lamps' light reaches the air, on a coarse grid of tile by depth, filled by shadow rays. It is what lets a thing stand in a shaft of light and shade it. A density's own form stays a formula; it reads every slice that it crosses (32 slices: 0.6% off; read at two places alone, 4 to 20%).

**The scene for rays stands beside them** and the fold doesn't read it: all solids, also those the camera never sees, movers at every moment of the shutter, and layers as things that a ray can ask. Shares are made from it, later reflections and refraction too. So a layer's contract is *its opacity and colour along a ray, at a moment*, and the pixel's ray is only the commonest one. Likewise the solids' colour is a function of thing, triangle, place and moment that can be called where a ray hits.

**One order for things that share a plane.** Authors stack drawings on one plane, and rounding would then decide who is in front. The processor finds what shares a plane, puts it in the scene's order and moves each depth by a step (#912). Solids, layers, fragments and rays all read that one moved depth.

**Two layers that meet along an edge leave no seam**, because each says which samples it covers, 8 or 16 where solids have 4. An averaged edge is right inside one drawing only. A label's edge that lies on a 3D edge isn't correlated within the pixel; that is accepted.

**The overlay is drawn by the 2D function before the fold,** not in it. From the opening's and the close's description the GPU places a drawing whose outline keeps its shape; one whose shape changes (a graph being drawn, a morph) brings its outline for each moment.

**Why glass in motion becomes slabs.** At each of eight moments a pixel looks up a displaced place in the view. Raw, that is up to 512 bytes a pixel, more than the whole frame may use. So the glass of the one view is folded into one slab, which moves along its own motion. It is laid among the layers by its nearest depth, whole. Cutting it at a layer's depth would serve the 5% of see-through tiles that don't move as one, and change from tile to tile; if the error can be seen there, rays (study 9) are tried before a cut. Long lists take the same way: a pixel with more than about eight fragments is folded by a group of threads of its own, which cannot also write the video's codes.

**A tile where all moves as one reads one finished picture.** Its layers, fragments and solid are put together once, light and coverage, and the moments are read along one path. That holds for 95% and more of the see-through tiles in `cats` and `reading_room`. Whether the *light* moves along decides what the picture holds:
- *It does* when lamp, what casts and what receives rest towards one another, which is every camera move over a scene at rest. The shares go in before surfaces, glass and layers are put together, each surface with its own. One picture, 8 bytes a pixel.
- *It doesn't* when a thing moves under a lamp, or a shadow over a thing. Then the picture has two parts: what the pixel's share still has to multiply, already dimmed by all that lies over it, and the rest (what glows, layers with their own light). The share is the pixel's, over all surfaces that cross it in the shutter: the mean of light times share over the mean of light, by what is visible of each, so the product is exact. Two pictures, 16 bytes.
  - *The neighbours' help comes first, for each surface,* among points of one plane, as today; the pixel's share is formed last, with the pixel's own weights. The pixel's share itself is never filtered: its mixture is this pixel's alone.
  - *A ray's surface and moment are chosen in proportion to the light they would bring.* Chosen by area, a bright surface in shadow that no ray happens to hit makes a pixel 40 times too bright; that would be half of such pixels at two rays. Chosen by light, the estimate is a mean of numbers between 0 and 1.
  - *A surface that crosses the pixel and doesn't show in the view there* takes its share from the nearest pixel that shows it, along its path.
  - *Accepted:* lit glass goes into the rest with its own share inside, so a shadow that slides over moving glass travels with the glass.

The description tells the two apart, by the light design's rule of what rests towards what. Where a lamp or a thing starts or stops moving, one way of asking takes over from the other between two frames, and no step may be seen (study 6). Layers are asked at every moment only where things move against each other, 5% of the tiles or fewer in most shots.

**Tiles carry the decisions.** The picture's tiles are sorted before anything dear is drawn, in this order: the view's ids and depth, each tile's motion, the classes, and only then colour, shares and layers. The motion of layers and fragments comes from a box for each record, so none is built for it; a box errs towards both views. Each class has its own kernel and its own dispatch, and a tile without glass pays nothing for glass elsewhere.
- *Motion:* still, moving as one with its light, moving as one under a light that doesn't, several motions; and **how many moments** the tile needs, from how far its things move in pixels, each read widened along its interval's motion. Eight moments of `branch`'s cards would be about 2.7 ms, so eight everywhere is no plan. Overlay and layers take the tile's number: a label at eight instants over light at more was three times as wrong as one at all of them. Of the new authors' shots with blur, still 12 to 90% of the tiles, moving as one 5 to 83, both views 0.2 to 25.
- *See-through:* none, layers alone, raw fragments, slabs.
- *Overlay:* absent, still, moving.
- *From frame to frame:* the whole 3D view is in the store under its key, or it is drawn. No tile looks at the frame before, which may belong to another part of the video or not be drawn yet.
- *Focus:* sharp, or softened by the lens (section 5a).
- Later, *bending glass:* a tile whose picture behind the glass is read at another place.

The classes come from bounds. The processor has them for meshes, cards and layers. A surface given by a formula has none, and one that moves would open the whole picture; its node writes every corner already, so it also gives a box for each part, and so does the pass that places copies from a table. The number of moments, the width of a read and the way to the codes change at a tile's border, so every picture check gives the error beside such borders and the error inside as two numbers.

**When a picture is stored after all:**
1. *Another moment reads it:* in moving tiles, the finished picture where all moves as one; where a tile has several motions, the solids' light and the slab, with nearness. A read along a path touches 16 pixels, so these are resolved pixels, without the list for edges.
2. *Its neighbours are read:* shares.
3. *Another frame reads it:* the 3D rests while a label writes itself on. Then `I4`'s triple, light over and under and the coverage, for each sample at edges, is the stored form of a still 3D view, and those frames draw no 3D. Where a drawing in the world multiplies or tints what lies behind it, the coverage has three channels.

4. *A finish, an author's effect or a dissolve reads it:* then the fold does everything up to the overlay and ends in **the composed light**: display-linear, white at 1, not clamped, four numbers a pixel in binary16, without what is fixed to the frame. With a bloom it also writes bloom's small picture. The finish's exposure is one factor a frame that reaches the fold: on the scene's light before the look, on shown light as a factor, not on what is fixed to the frame; at 1 it changes no byte. A second half makes the finish, lays on what is fixed to the frame and writes the codes (section 5a). While only a finish or an effect moves over a scene that rests, that picture is kept and the second half alone is drawn.

In a tile that is still within the shutter and new in this frame, nothing after the shares is stored: the solids are shaded in the fold.

**In the graph** (from N3's lead, read against the 49th):
- *One node where the 3D moves,* from the solids to the fold, since a fused form can skip storing only what has one reader, and Apple's tile lives in one pass. Its inputs are what doesn't depend on this frame's pixels: formula surfaces, pictures of cards and layers, the overlay's records. *Where the 3D rests, the solids are a product* and are kept. The description decides between the two on the processor.
- *All classes in one pass,* each with its own indirect dispatch. A tile's class follows from the frame's data and the preset alone, never from the size of a pool or what a run has learned, or a frame drawn again could change bytes. A list that is too short has the frame drawn again; it doesn't turn fragments into slabs. A tuning field sends every tile to the general class: where a class claims to be exact its bytes must equal the general one's, and where it is a shortcut its error is stated.
- *Endings:* the codes of each output, and the composed light. Eight classes by five endings are 40 pipelines, 97 ms when nothing is cached, while an author waits for a first picture. So a kernel is split off only where a measurement shows the gain, and what a package can't contain isn't compiled.
- *Sizes learned from earlier frames* for the layers' tile lists, the overflow and the fragments' pages; a bound from the processor is the first guess. Four places for every pixel would be 531 MB a view at 4K. Every true need is reported in one place near the frame's start, also of a list that is filled from another that was full, and all later dispatches are written as zero if one doesn't fit. A lost frame then costs its count and not its picture. This lives in the shutter's node as a module of its own, with the graph's check right behind it, and each need is counted from what fills the list, never from a list that may have been cut short. *It is there for sizes and safety, not for speed* (study 1): sorting the tiles takes 0.01 to 0.03 ms with one atomic counter a class, all lists together 0.1 to 0.3, and a separate pass that counts first would only add to that. So a list is filled by the pass that knows the class, in one form for everybody: four words a class (groups, 1, 1, first place), then the tiles.
- *An own slot that is absent for a frame,* so that glass, blur, layers, shares and an overlay don't double the members each time: to be built.

**In the loop** (from its lead):
- *Named when the frame is described:* every stored product and every mesh it may read, for rays also those that the camera doesn't see. The GPU decides how much of each is used, never which.
- *A stored product has one size for its key.* A still view with samples at edges only, or shares that are finer where a shadow's edge crosses, is therefore a product of fixed size and a second one whose size follows from the content.
- *What many frames read is made before them, as work of its own:* a card's picture, a mesh's clusters and its structure for rays, shares kept on a card. Making it reads the thing itself and nothing of a frame. Today the first frame that needs it makes it, and the later ones wait (`trick`: 4 to 5 ms a frame for 1.5 of GPU work).
- *Every dispatch has a bound on its time.* An author's picture waits for what is running, and the processor can't cut a dispatch whose count the GPU writes. So each class states its dearest tile, dear classes go out over fixed parts of the tile list, and the counts by class come back with the frame's verdict, since a frame's time no longer follows from its plan.
- *Less memory, the same bytes:* the frame can be drawn in bands of tiles. It replaces the stepping planned for small Macs.

**Who else asks:** a pick wants an entity and a depth for a pixel, without the fold.

*What this asks of root `I4`:* overlay, layers and solids meet in one place at one sample and one moment, so the correlation it wants is kept by construction.

## 3. See-through things by kind

A list entry per pixel and surface is the last resort, not the first form.

| Kind | Form | Known |
|---|---|---|
| Drawings on cards | A layer: a plane, and the drawing kept as a picture in the plane's coordinates | `branch` 13.96 → 1.75 ms, sharp (#912); 31.3 → 6.0 with blur, cards still drawn into the two views. **Next: read at the shutter's moments, outside the views,** each 8-pixel tile at as many moments as its cards move by pixels: 0.43 ms for all cards of the shot, against 1.55 at eight moments everywhere (a timing trial, no picture yet) |
| Flat shapes in the world: panes, discs, bars | One more kind of record in the same walk: a conic or a few straight edges, a colour or a gradient, tested at the pixel | After the cards, and only if unseen shots ask for it. Of five shots only `hub_gear`'s road (0.36 a pixel) would use it: the others' see-through things are curved meshes, or flat ones whose light is baked in corner by corner |
| Drawings at an angle: floors, walls, turned cards, layers in perspective | **Drawn for the frame,** the paths sent through the plane's projective map onto the frame's own pixels (C12-cards, 2026-12-24). A straight line stays one, so coverage is the exact area as in a flat drawing, with one cell a pixel and one fetch. The other moments read it through the map from their pixel to the drawn one, with the filter of the fold's lookup. Where plane, drawing and camera rest, it is a stored product like any other. *Far away many shapes share a pixel.* Areas laid over one another as if they were independent let the joints through (stones that cover 95% of a pixel come out at 61%, `C4`); that holds for paths in lists, while the front passes keep 64 places of each edge that meets another. The rows near the horizon take 2 to 64 cells a pixel, across the horizon alone, for the sampling and for the 512 draws a tile holds, and cells and shapes in a pixel are averaged in light. First pictures (C12-cards, 192 by 108, against 8 by 8 finer): chequered planes at 30 to 85 degrees 1.1 to 1.6 steps RMS, today 1.5 to 2.7; a paved floor of 6,400 stones to the horizon 3.3, today 12.5. *Kept cells in the plane's coordinates* stay for what rays ask, and for a still drawing so heavy that drawing it costs more | A floor to the horizon would want 45 pairs of cell sizes, 330 to 470 million cells and 17 to 37 cells a pixel (counted); the frame has 2 million pixels. *To watch:* what lies behind the eye is cut before the map; near the horizon many paths share one tile |
| Text, outlines of many edges, groups on one plane that move as one | The same layer *as a kept picture,* mixed as light, where a card's drawing mixes in encoded values | `hub_gear`'s road is 56 rings edge to edge at one opacity, one layer in truth. Its author had no gradient for a flat surface; the SDK should have one |
| Films under 1/64 opacity | Added by the hardware's blending, no order, where the pixel has no other see-through thing; otherwise a fragment. Two in the wrong order differ by at most the product of their opacities times the difference of their colours, 0.06 of a step of 255; ten over one another are 45 pairs, 1 to 3 steps with opposite colours at the very worst | `reading_room`: 2.73 → 0.11 see-through surfaces a pixel at 4K |
| Glows, halos, cones of light, haze, window shafts, clouds | A density with a closed integral between two depths of a ray. Clouds are many soft balls of one colour with noise on their outlines. **Study 3: yes, and first** ([page](../ledgers/2026-12-24-3d-picture-study-3-round-layers.md)) | A glow over the whole picture: 0.03 ms at 1080p, 0.23 at eight moments; as twelve shells of triangles 63 and 134. Off by at most 0.2 of a step from small steps, a cone by 1.2. Most glows need one or two moments |
| Balls, ellipsoids; tubes and cones after them | The ray's entry and exit in closed form; exact outlines, no triangles | One lit glass ball over the picture 0.09 ms against 4.1 (blurred 0.74 against 13.4); 100 drifting ones 0.18 against 4.1. Outlines better than 16 samples from a radius of one pixel on. Smooth skins and specks under a pixel stay triangles |
| **Thin lines in space:** threads of wind, field lines, trajectories, arcs, rain | *Proposed, C12-lines-3d answers first with a page:* a record for each straight piece, asked in closed form. A piece that moves straight across a pixel covers it for a share of the shutter that is the overlap of two intervals over its speed, so one evaluation is the exact smear at any speed, and a line thinner than a pixel is a pixel wide and as much fainter. Open: joints that neither double nor gap, a solid that hides part of a piece, light and shadow, where a line becomes a tube | Tubes of triangles today: broken into dots under a pixel, and combed in a fast camera, since a tile with several motions is read at moments 2.5 px apart and what is narrower is missed between two (incremental-animation). Study 12's Earth, 84,000 pieces of thread; aim: 10,000 threads under 1 ms with blur |
| Curved meshes and formula surfaces | Fragments at four fixed places. The raster writes depth, slopes and colour. A number that the fold fetches and shades was tried and lost where many overlap (3.2 of 8.4 ms). Four places cost 2 to 5% more time than eight and half the memory | `reading_room` 200: 5.48 → 3.65, `hub_gear` 300: 3.27 → 2.59, whole frames, first form |

**Densities have no place in any order.** Flat things (shells, panes, fragments, the solid) cut the ray, in the order of their depth. Between two cuts each density asks, at two places, how much of the others lies before it: 0.3 to 0.7 of a step off where cutting at every density's edge is 3.5, and nothing jumps when two pass through each other. Densities of one colour are one group and add up without asking. The limit is eight groups a tile, the farthest joined beyond that. Glass among densities is the dear class (up to 193 ps a layer and pixel) and gets a kernel of its own.

**An author may write a density,** as they write a material: a function of a ray, the depth where it begins and the one where it ends, and the moment, which gives the light added and the light let through; a box or a ball as its bound gives the tiles. So air round a planet, an aurora or a dusty beam lies before and behind things, works on light before the look and is blurred with the rest, and no effect on the finished picture has to read depth (C12-package-shaders and C12-densities, after their present branches; test: the Earth of study 12, 45 lines).

**A density over the bare background is light beside it and not opacity over it** (C12-densities, 2026-12-24; it takes the place of the sentence in root `I4` by which a halo steps in brightness where it crosses from the background onto a solid). It takes the formula of section 2 with `o = 1`: `O + (1 − k)·TM(S) + k·W·TM(S/W)`, with `S` the density's light and `W` what it takes away. A glow is then added to the background, a dark smoke covers a pale page, and where there is none the background keeps its bytes. An output with alpha keeps a weight: what the density covers or, if that is more, the light it adds.

**A glow ends softly in the encoded picture.** Light that falls slower than the power 2.4 towards its end shows a rim after encoding; it is 3.5 for halos, cones and shafts, in the same closed form.

**The order between the flat ones** is by depth at the pixel, for the few that are there; up to 8 a pixel is the normal range (`cats` has 1.5 to 2.8 on average, 8 at most), and above it what shares a plane is joined before anything is sorted. A layer that the engine doesn't know as one goes to the fragments, so nothing is refused.

## 4. Blur

- **Layers need no second view.** They are asked at as many moments as their motion in the tile needs. A card whose *drawing* changes has one drawing for the shutter, as today; only its place is exact.
- **Solids and fragments are drawn once, in the middle of the shutter** ([study 9](../ledgers/2026-12-24-3d-picture-study-9-rays.md)). No second view, no layer under the first surface, no second slab.
  - *In tiles with several motions* each moment finds what a pixel shows by each thing's own pose at that moment, exactly, also where it turns fast; the depth is found by secant steps. A surface that changes its shape has a motion for each pixel instead.
  - *Instants that the view doesn't show* are queued by pixel and take at most four rays, for solids alone. Without rays they take the nearest thing behind that the view shows; that is seen where a thing passes fast over still ones.
  - *Exact areas at edges (section 6) are its condition.* With four places alone it is up to 60% worse than two views in slow moves.
  - *Against today,* worst hundredth in the tiles that open the second view: `kirchhoff` 1.7 to 4.0 for 2.8 to 5.8, `hub_gear` 2.8 for 4.0, `forces` 3.7 for 4.7, `classroom` 1.1 for 2.1. Nothing switches between neighbouring frames in the films' scenes. Lit `hub_gear` about 9.4 ms for 12.3, `classroom` 2.05 for 2.68, by passes measured apart.
  - *A polished thing that turns more than about ten degrees while the shutter is open is lit at each instant,* in place of the view's light, since its highlight stands still while the metal turns under it. Told by the draw's number of poses, which lie at most 4.5 degrees apart. A polished wheel is then at 11 to 27 where today is at 28 to 53 (22 to 90 degrees a shutter), and nearer than eight plain steps up to a whole turn, so the rule that sends fast turns to eight steps goes. It stays an exception: half a picture lit at every instant costs 1.6 ms more, without shadows. *Not good yet:* glints a pixel wide on such a wheel score 2.7 to 5.7 at the worst place.
  - *The number of views is a value that stays open.* One is the default. The search takes any number of whole views, and more are nearer still (`forces` 2.0 with two): the highest preset may ask for them.
- **Today's two views** (a quarter, and three quarters in the tiles that need them) stay in the engine until this stands. Labels and layers are placed and not looked up, so they are described at the opening and the close.
- **The lookup reads columns, not moments** (study 1): one filtered read for each column of texels that the path crosses, with the exact weight that the cubic filter has along the path. The weights pass into the plain pixel as the path shrinks, so nothing changes over, and no number of moments has to be chosen for a tile that moves as one. It costs 20% less than eight reads for paths under a pixel and 58% less at 1.3 to 3.6 pixels, at the same error.
- **Moments lie in the middle of their intervals.** Eight are then as near to the exact picture as sixteen are today ([page](../ledgers/2026-12-24-speed-kept-back-for-old-pictures.md)).
- **Light's shares stay with the pixel** where the light doesn't move with the surface (section 2). The solids' light of all lamps without shadow is one colour, looked up along the motion, and the pixel's share is one ratio in red, green and blue, light with shadows over light without, worked out over all lamps at once. One pass of rays serves both views, since each ray has its own moment. For a pixel that one surface covers through the shutter, each ray starts at the point of the surface that is under the pixel at that ray's moment. A still shadow then stays sharp on a thing that passes through it, and a shadow that moves blurs. Today's shares travel with the surface and smear. It is wrong only where the mix of lamps changes over a pixel within the shutter; such pixels can be told (a share neither 0 nor 1 on a surface that turns) and are shaded anew at the place found.
- **Labels** are described at the opening and the close; the GPU places them between.

## 5. Light

3d-light's design stands: a surface is shaded once in a pixel, in compute, from the point that the solids give; shadows and sky by rays; shares apart from the light. Under one sun it costs about 1.7 ms of a blurred frame at 1080p today (sun 1.0, sky 0.7). This design adds:

- **The automatic fill is measured at the build** (3d-light, for the 51st). The guessed one, from lux and areas, was twice too strong by day and too grey, the largest fault that `classroom` shows beside its converged picture. One traced colour for each lamp and the sky brings the median to 1.07 of the truth and eight of nine places within 0.64 to 1.3, and no frame costs more. *Proposed next:* keep the arriving light by direction, four numbers a colour read with the normal; then a few such points through the scene. That is the smallest form of the light kept in cells (section 1) and stays as its fast form.
- A share is asked once for the frame, and a lamp that casts on nothing visible costs nothing.
- **What light a layer needs.** *A plane* (card, pane, disc): lamps without shadow are smooth over it, so only the shadow is fine; its shares are asked in the plane's own coordinates, on cells of about 4 x 4 pixels and finer where a shadow's edge crosses, and kept from frame to frame while card, lamps and casters rest. *A small round thing:* one answer for sky and fill, and a few cells for the lamps; `forces` paid 25 ms a frame for one a pixel. *A glow* only sends light out: none. *A cloud:* its own shade in closed form toward the lamp, others' shadow by one ray, a share for each cell of 8 x 8.
- Only a layer through which the eye still sees a noticeable part asks at all.
- **Raster and rays must agree.** A chunk that the camera skips stays in the scene for rays, and a mesh drawn in fewer triangles is the same mesh for both, or it shadows itself.

## 5a. The lens and the finish

From `C4`'s [one camera](2026-12-23-c4-one-camera-design.md): the shutter first, then the lens, layer by layer, so that what a sharp layer hides is still there when the one before it goes soft; then bloom and halation, grade, an author's effects, grain, what is fixed to the frame, the output. Effects read and return light that is not clamped.

- **A flat layer out of focus is a picture too:** its drawing softened by the lens at a ladder of widths, steps of the fourth root of 2, two of them read and mixed. A new width is made every few frames while the camera moves in depth. One that leans has a disc that changes over the picture and weights that are uneven, so it isn't read from a ladder: tile by tile it is gathered over an ellipse from its own picture on the frame's pixels, drawn past the frame's edge by the disc.
- **Solids out of focus: the lens is more places to ask the one view from** ([study 8](../ledgers/2026-12-25-3d-picture-study-8-lens.md), C12-lens-3d). Seen from a point of the lens, what a pixel meets lies on a straight line over the view. The line is walked by cells, large ones first, until a cell holds what it meets, about five steps; behind a half-covered pixel it goes on to the next thing. Eight places a pixel, a moment and a point of the lens together in each, so shutter and lens are one mean; 4 x 4 pixels share theirs where all is soft, 2 x 2 where it is a little soft.
  - *Error,* RMS in steps of 255 over means of 4 x 4 pixels: 5.6 and 5.6 in two frames of the clock and 2.5 in `gearbox`; four ranges of depth with 512 places each 7.4, 11.0 and 2.7. **No ranges, then, and no cuts:** a thing that crosses a cut is torn, and two things in one range don't hide each other.
  - *A layer between solids* (a drawing, a pane) is asked by each place where its line crosses the layer's plane, in the tiles that the plane crosses. So a solid that crosses a blurred plane needs no rule. *A solid that its author stands on a ground* still comes before that ground, by a mark on its draw.
  - *The view is drawn past the frame's rim* by the width of the discs that reach in.
  - *Time so far:* 6.0, 6.9 and 3.2 ms at 1080p on an L4, for a first kernel that walks every pixel; three to six times too much. Next: tiles by class (sharp ones copied, smooth ones read without a walk), half the places where nothing is nearly sharp, mirrored light looked up only where its matrix matters.
  - *Seen in its first pictures:* grain and streaks where something small and very bright goes soft. To be tried: such lights taken out of the view and laid as discs, a layer by formula with an exact rim; and more places only where the block's pixels disagree.
  - *Rays through the lens* cost about 1.4 ms for each a pixel: for the highest preset, and for what neither depth shows.
- **A glow** softens in closed form.
- **With a finish the fold ends in the composed light** (the fourth reason to store).
  - *The tone map stays in the fold.* By `I4` only the 3D's radiance goes through a look, before overlays and layers are laid on it; a label is mixed in encoded values over the finished scene. A tone map after the overlay would change a white label's colour as soon as any effect is on.
  - *The look doesn't change under a finish,* and a finish at strength zero gives the bytes of no finish. Colours up to white pass the last step unchanged, so a look that lifts 3D higher for the bloom could never be brought back, and a bloom that fades in would jump.
  - *Bloom has its own small picture.* The fold also writes, for each 4 x 4 pixels, the light that bloom starts from: 3D as the look would show it with a higher peak, drawings as they are, by what is visible of each. The peak is one constant, 100 times white, the same for every output, or a scene would glow differently in HDR. (At a screen's 4.9 a flame 90 times white keeps a twelfth of its light and hardly glows; at 100 four tenths, and 400 looks the same.) The level above which light glows acts inside the fold, on each class of samples and before the mean over the 16 pixels: `colour · max(0, m − level) / m`, with `m` the largest channel. Otherwise a light of one pixel wouldn't glow, and a larger one would by how it falls on the cells. The level is one number a frame, and 0 means all light. Four numbers in binary16; the fourth is where halation starts, the same mean of `max(0, m − max(level, 1))`, since halation comes only from what is above white, also when bloom takes all light. Both are added to the composed light. Beside them stands one more word for each cell: the light's centre in the cell and its spread, weighted by the largest channel of the four. A plain mean forgets where in its cell a small light sat, and its glow would move in steps (`C4`'s model: 13 to 23 of 255 for a 3-pixel light at 70 times white, 0.6 to 1.2 with the word). A word of 0 means the plain mean. `C4` supplies the function that takes 16 values and gives both. A frame without 3D writes the same picture by the same formula.
  - *The grade* covers drawings too, so it is a table on the composed light, before the author's effects.
  - *An author's effect* reads this one picture and no depth or motion until one declares it needs them (`B11`). It is stored whole and not by tiles, since effects read neighbours.
  - *Light above white is bent to the output's peak* after bloom, grade and an author's effects, and before grain and what is fixed to the frame, or a half-transparent caption over a flame would vanish.
- **The instant of sharp layers** is the middle of the shutter, which is the solids' too. Whether the shutter smears a layer is a choice on its record.
- A shot without a finish, an effect or a lens takes the one-step fold and pays nothing.

## 6. Edges

**First the order of look and mean** (section 2): today's engine averages a pixel's places as light, so part of what four places seemed to lack is that. The figures below were taken against a truth averaged the same way and are being taken anew.

**Settled by study 4** ([page](../ledgers/2026-12-24-3d-picture-study-4-edges.md)): **the raster keeps its four places, and exact areas are laid over them where the picture around a pixel differs visibly.**

- *Which pixels:* after the light, a pixel whose 3 x 3 neighbourhood differs by more than a threshold, 1 to 7% of the picture. The threshold is a value of the preset: 16 (OKLab times 100) by default, every edge at the highest. Asked of the finished light, so a shadow's edge on a surface's edge counts too.
- *How:* the triangles that the tile's samples and a ring round it name, with their neighbours; each side a mask of 64 places from a table; the nearer wins; each surface is shaded once inside its own piece, however small.
- *What it buys:* the visible error at edges falls from 3.7 to 1.6 in `classroom`, 8.3 to 1.6 in `kirchhoff`, 6.5 to 2.2 in `hub_gear`, and an outline no longer crawls. As good as sixteen places for 40 to 70% of their time, with no more memory.
- *What it costs* at 1080p on an L4: 0.12 to 0.19 ms in `kirchhoff`, 0.28 in `classroom`, 0.47 to 0.65 in the densest frames; at every edge 0.28 to 1.3. Most of it waits for the slowest tile, so it is laid beside other passes, and a tile's named triangles are capped.
- *Eight places are out* (as dear, 1.3 to 3 times the error left), and so are rays for edges (two to three times as dear, and they can't find what the four places miss).
- *The overlay hands over its own mask of 64 places,* 8 bytes, at pixels where a label's edge meets a cleaned one, or those get twice as bad as today.
- *Open in the build:* two surfaces in one plane are decided as the raster did; crowded pixels get their second kernel at small picture sizes; lit frames; `C11`'s score of the thresholds.

**What an eye sees of it** (`C11`, a model of viewers' judgement on exact light with N places at edges, a paused frame; 10 is no difference, 9.75 the floor's first value): at the worst place of the picture four places score 9.66 to 9.75, eight 9.80 to 9.89, sixteen 9.82 to 9.95; everywhere else four are enough. `hub_gear`'s spokes, a pixel wide and bright on near-black, score 9.24 with four. So the light came before edges in the order of work, and edges come before the lens.

## 7. Geometry before the pixels

**Study 7's answer (gpu-driven-rendering, 2026-12-24): no clusters now.** Ids and depth at 1080p on an L4, a small program outside the engine with the films' own triangles, ms: today's vertices pulled three a triangle, then clusters with a mesh shader that culls for itself, then the same if the frame knew beforehand what is hidden.

| | `classroom`, 104 k triangles | `reading_room`, 742 k | `container_port`, 1,251 k |
|---|---:|---:|---:|
| Today's form | 0.16 | 0.28 | 0.41 |
| Clusters | 0.17 | 0.20 | 0.31 |
| Clusters, what is hidden known | 0.16 | 0.14 | 0.22 |

Indices gain nothing either. So the raster isn't where these films lose time, and what the engine spends above it (2.6 ms was measured in `container_port`) lies in drawing more than once a view and in a heavier vertex shader, which its next frame by pass has to show. **In this order instead:** the lean kernels, one raster a view for all who read it (`engine.lit3d` draws its own again today, 0.54 ms in `saddle`), see-through things against that raster's depth, a vertex shader that reads one record a chunk with the clip matrix multiplied in. *Clusters come back* for scenes of several million triangles, for dense meshes in fewer triangles, or if the structure for rays wants them. What they'd be then:

- **Meshes in clusters** of at most 64 corners and 128 triangles, with 8-bit corners and a box each, made once when a mesh is first opened and kept by its hash, so the package doesn't change. A formula surface is clustered by its grid. A triangle's number stays cluster times 128 plus triangle, and a copy is a cluster with a row. Today each triangle fetches its three corners, about 2 ns a triangle: `container_port`'s 1.25 million take 2.6 ms, most of its frame.
- **Chosen on the GPU:** outside the picture, hidden behind what the same frame has drawn.
- **The same clusters make the structure for rays** if the driver's cluster structures hold up (`VK_NV_cluster_acceleration_structure`, in the L4's driver 615), so raster and rays agree by construction, with fewer triangles too.
- **Not for back faces:** leaving all of them out, even where wrong, saves 0.05 to 0.19 ms a view at 1080p.
- **Later without another format:** mesh shaders on both GPUs, a raster in compute for triangles under a pixel, dense meshes in fewer triangles.
- **Copies from a table** ([format](2026-12-24-table-of-rows.md)), placed on the GPU. The processor's work doesn't grow with the count (`B21`).

## 8. The two GPUs

- **Vulkan:** ids and depth from the raster; all else in compute, by tile class, with counts from the GPU. Ids and depth are 265 MB at 4K.
- **Apple** (cinematic-rendering's design, being built): one render pass a view holds the solids, the see-through things and the films, and a tile kernel orders, blends and ends it. Storage is for each sample, 32 bytes: the solid's colour and draw, the head of an overflow list in memory, one layer at first and two if that is faster.
  - The hardware already shades only the visible opaque surface, so ids gain little there, until shares come from rays: then a first small pass stores the points, the rays run, and the pass in the tile reads the shares.
  - The fold can end in the tile and write the codes there. The overlay's input is finished before the pass begins.
  - Metal ends a pass part-way if the geometry outgrows its buffer, and what lives in the tile alone is lost. A bound on the triangles is being probed; above it, lists in memory stay.
  - On see-through scenes the mini is about half as fast with today's loop as with the old renderer, which works in the tile.

## 9. What decides it

Each study answers one question, on a branch, against the closed 48th and the exact picture where there is one.

| | Question | Measure | Falls if |
|---|---|---|---|
| 0 | **Light within its budget:** lean kernels for its passes by tile class, the unshadowed light made with the surfaces; what the shadows' rays read made in the pass that fetches the corners, fewer rays of a surface's own, one set of rays for both views, key views of half the side; and glass, where light is dearest today (3d-light) | `classroom` and `gearbox`, then the unseen shots, by pass, with clock, power and the error beside the time | the lamps' and the sky's rows stay above their figures with the picture at its floor (section 1). Then the owner hears what the aim costs; fewer rays below the floor are no answer |
| 1 | **The last steps by tile class, in three forms:** one fused kernel, lean kernels over the whole picture, lean kernels in bands; against today's chain. **Answered** ([page](../ledgers/2026-12-24-3d-picture-study-1-fold.md)): one kernel, and the pixel stored where the raster is read. 35% less than the passes it replaces; `classroom` 0.42 ms and `kirchhoff` 0.52 within the row's 0.6, `container_port` 1.05 not, and `hub_gear` gains only 3%, since half its tiles need the general kernel: that frame is won by one view and by layers | `kirchhoff`, `container_port`, `classroom`, then `hub_gear` with slabs, as delivered, 1080p and 4K | the fold's row stays above its figure |
| 2 | **Cards at the shutter's moments,** within their 1.0 ms; flat shapes by formula (first answer: hardly anything to do) | `branch` with blur; `hub_gear`, `saddle`, `kirchhoff`, against fragments; time by layers a tile and by layers a pixel, apart | fragments are as quick at the counts films have. Else: the count at which a tile falls back to the raster |
| 3 | **Round things and densities as layers. Answered: yes** | `forces`; a cloud and a glow beside an integral by many steps | triangles are as quick, blur included |
| 4 | **Edges:** samples or areas. **Answered: areas where the contrast is visible** (section 6) | 3D frames against the same drawn finer, then against `C9`; ms and bytes | the error at edges doesn't halve for 0.3 ms at 1080p |
| 5 | **Apple's tile memory** | the ten scenes on the mini, against the old renderer | a scene stays slower than both of today's forms |
| 6 | **Shares kept to the pixel** | the sliding panes, against 64 moments: today's, the one ratio, the ratio with shading anew; a bright surface in shadow that moves over a dark one in light, at 2, 4 and 16 rays, chosen by area and by light; a lamp that starts to move from rest | the rays that miss their surface at edges cost more than the smear, or a striped thing turning under a shadow's edge looks wrong |
| 8 | **The lens and the finish.** First half **answered** (section 5a): the lens as more places to ask the one view from, with a second depth and a place of its own for what a mirror shows. Second half, the finish: `C4`'s figures (0.15 ms at 1080p); together with the lens in one lit shot with a focus pull, bloom and captions | the clock of study 12 and an unseen scene, beside exact frames; a score in motion is still to come | the lens doesn't come down to about 1 ms in an average frame and 3 in one that is soft all over |
| 9 | **Rays for what the views lack:** at edges, and in the tiles that need both views. **Answered: one view, by pose, with a few rays; not for edges** (section 4) | edges as in 4; `kirchhoff`, `forces` and a fast mover against 128 moments. Moments by masks (8) against the driver's structures that move with time | they cost more than eight samples at edges, or than the second view in its tiles, at the same error |
| 7 | **Clusters. Answered: not now** (section 7) | `container_port`, `reading_room`: in the ordinary raster first, then mesh shaders | the raster of `container_port` doesn't halve: 0.41 to 0.31 |
| 11 | **The highest level of light, in minutes or hours:** one path-traced estimator for what a room throws back, mirrors, water and glass, shafts, lens and shutter; samples shared with neighbouring frames at stated offsets, as root `I3` allows; a denoiser; and mixed forms, with the raster's first hit and today's shares (`C12-film-light`) | the four lit scenes, water, shafts, and a shot of study 12, against a converged picture, scored in motion. *First figures for whole pictures* (`classroom` at dusk, only the camera moves; whole / worst place): a path traced through every sample reaches 8.71 / 4.77 with 16 a pixel in half an hour for a five-minute film and 9.31 / 7.09 with 256 in about 8 hours. **Light found apart from the picture's samples,** a few mirrored rays a pixel shared with 8 frames around, and 16 samples that only see, ask a lamp and look the rest up, reaches 9.68 / 8.73 in 46 minutes (timed on an L4, 154.6 ms a frame: the kept views 59, mirrored light 60, the samples 21), 9.73 / 8.77 in 88 with 64 samples. *With things that move* the interval between two askings belongs to the cell: every fourth frame the cells are lit again by the same 64 rays and only the difference is added, and pixels where the light doesn't run evenly between two views are mended: a lectern at 6 m/s scores 9.52 / 9.05, what the room at rest gets, and 8.97 / 5.30 with one interval for all cells. A quarter to a third of the places want it. **What these minutes buy over the engine's coming form,** a few milliseconds a frame (kept cells, two shadow rays, the mirrored loop within one frame; by the averaging rule of section 2): 9.62 / 8.97 against 8.90 / 7.82, and against 9.27 / 8.71 once that form also takes the mirrored light of one to three frames to each side, about 3 ms. So that goes into the engine, the frames around being products of their own, and the film level is for what the engine's form can't draw: metal facing metal, glass, water, sharp light from polished things. *Being asked:* a denoiser on the card over 16 plain samples and the frames around, which may take the place of most of this level's parts if it doesn't boil in motion. Sharp light thrown by polished things is smoothed away; water and glass need a part of their own for it | nothing falls: the answer orders the rows of the level *rich* and tells the owner what pulling that part of `P2` forward would bring |
| 12 | **What cinematic 3D asks of the engine and of authors** (`C5-cinematic-3d`), as the 2D study did | four or five moving shots, each as target, as today, as planned, and once without each ingredient; the owner judges. *First answers:* the inside of a clock: mirrored neighbours first, then the lens. The Earth, 216 frames in the engine itself beside the target: glow, a smooth shutter for thin bright lines, cloud with body, the sky's light at night; most of what stopped the author were words that `P` lacks and the core has. A painted bay: colours of its own for shadow, light that is staged, marks on surfaces and not a filter | the same |
| 10 | **Light only as fine as the eye can see it:** in tiles where the shutter or the lens spreads things over several pixels, shares, sky and unshadowed light are asked on coarser cells, as games do with variable shading rates. The dearest shots would gain most, with nothing lost that shows. Proposed by progress-explainer, nothing measured; after study 0's lean kernels | a fast mover, `hub_gear` and study 8's focus pull, against the full rate and against the exact picture, in motion | the picture goes below its floor, a step shows at a tile's border, or sorting the tiles costs what the rays save |

## 10. In which order it is built

Every step leaves a renderer that works and is faster or better than before. A step waits only for what is named.

| | Step | Who | Waits for |
|---|---|---|---|
| 1 | What is ready, in today's frame: glass by numbers with four places (`c12/n4-see-through`), the second view in tiles, cards as pictures with blur (#912), soft shadows (#890) | their owners | the 49th and 50th |
| 2 | **The classes:** one form of tile list; one plain function from a tile's facts (motions, see-through, overlay, cards) to its class, with "which tiles of another view" and "which pixels want what lies hidden" as separate parts that can be taken out; all needs in one place, later dispatches at zero when one doesn't fit | study 1's agent (`c12/tile-classes`), as a module that the shutter's node calls | absent slots (N3), for the needs alone |
| 3 | **The finished picture** in its forms (`S`, `W`, `O`; with and without the part that the share multiplies), read at all moments in tiles that move as one | incremental-animation | 2 |
| 4 | **The pixel's share** | 3d-light | study 6; 3 |
| 5 | **The fold by class:** the pixel stored in the pass that reads the raster (35% less than the passes it replaces, at 1080p and 4K alike), with the codes as its ending; then the composed light and bloom's small picture | study 1's agent; C4 for the second half | 2; who writes which kernel is settled with 3 |
| 6 | **Cards at the shutter's moments;** then cards at an angle, which are one object with `C4`'s [drawings on planes](2026-12-24-c4-leaning-layers-design.md): one record in `scene::Card`, one reader, the drawing made for the frame through its map (section 3); then shapes by formula if they are asked for | C12-cards; the lens over them C4 | 2 |
| 6a | **Densities:** nodes for authors, the record, the tile lists, the kernels; glass balls after them; the air's grid last, with 3d-light | a lead of its own | 6 for the way layers meet the shutter |
| 7 | **Lean kernels for surfaces and light; one raster a view; a lighter vertex shader** (in place of clusters) | gpu-driven-rendering | #953 |
| 8 | **Exact areas at visible edges,** as a pass over the finished picture that reads the ids; the overlay's mask of 64 places | study 4's agent (`c12/edge-areas`) | nothing for the sharp frame; 3 for the blurred one |
| 8a | **One view in the middle of the shutter:** search by pose, rays where nothing shows, the second view taken out. **First among the steps that change blur** | study 9's agent, with incremental-animation | 2, 8, the table of poses |
| 9 | **The lens** over 3D. **Moved up on 2026-12-24:** in the first moving shot of study 12, the inside of a clock, nine tenths of a frame are soft, and after mirrored neighbours the missing lens is what one sees most | C12-lens-3d; over drawn layers C4-frame-output | 8a; its time (study 8) |

Apple's form of the same (section 8) is cinematic-rendering's and follows step by step.

#907's store of kept 2D layers becomes the one store of drawn pictures, for cards too: a picture's name is its content, its size and its grid. #843, shading once for each surface, is the solids' colour and is built.

## 11. What may go to the owner

- If rays that move with time win study 9 on the L4: they exist only in ray-tracing pipelines, and root `I6` asks for ray queries from compute alone, so that a material is called in one way. A pipeline that returns hits and shades nothing keeps that reason.
- **Root `I4`: what is averaged as light and what as picture** (section 2), and densities over the bare background. It makes bright moving and bright small things brighter and their edges clean, and nothing else visibly different. Both sentences came from the Phase 1 session, and both can be turned back, so it is built and shown to the owner with pairs, not asked beforehand.
- Root `I4` says that transparency **equals** sorted compositing. Films under 1/64 are within a stated error of it and not equal. If that stands in the way once measured, it is brought with the gain.
- The look of a drawing on a card at the edges between its own colours, as in flat 2D: pictures with #912.
