# C5, light half, first step: shadows, fill, large lamps, looks and colour on surfaces

Child of `C5` in `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`, built on `C12`'s `N4` (`docs/doperpowers/specs/2026-12-11-below-package-design.md`, 4.8 and `N4`'s second part). It covers how the renderer lights a 3D scene and what an author states for it on the core nodes. The rest of `C5` (glTF import, textures, depth of field, point clouds and curves, the Manim-named 3D classes) is not in it.

## Purpose

A 3D scene drawn by Palladion looks like a drawing of a model: grey shade, no shadows, parts that seem to float, metal that looks like plastic. After this step things stand on the ground, a room or a table model has depth, metal reads as metal, and a mathematical surface shows its values as colour. `~/.local/share/palladion-3d-target/png/first-step.png` shows four scenes as they are drawn today, after this step, and the target of the steps that follow it. The study behind it (`features.md` there) ranked what a viewer sees; this step holds the first two ranks whole, and the lamps, normals and colour-by-value of the third and fourth.

It is also where the engine's shading gets the form that later steps need: reflections, water and glass, and light kept for a room.

## Progress

- [x] (2026-12-22) The study: four target scenes, each feature left out and added in turn, rays timed on the L4.
- [x] (2026-12-22) The owner's answers. Start: "Yes, start now (Recommended)", to the middle column of `png/first-step.png` with the right one as the direction. Look: "Film contrast (Recommended)", with "i feel like vivid is great too; can we allow options?". Maths: "Clean on black (Recommended)", panel B of `strips/c-maths.png`.
- [x] (2026-12-22) Read by motion blur (incremental-animation) and by the stewards of the root and Phase 1 specs (palladion-architecture-design); both folded in: visibility is kept apart from light, a moving thing's shadow is blurred with it, what "a surface in a pixel" is, how far apart the two GPUs may look.
- [x] (2026-12-22) Read by the 3D view's owner (gpu-driven-rendering), who takes `L3`: how the change goes into the lists and the tile resolve, what a triangle's fetch is, and glass shaded where its layers are folded.
- [x] (2026-12-23) `L3`'s two numbers (gpu-driven-rendering, `scratch/n4-id-raster`): the classroom's stored opaque view at 4K on the L4, today's form against ids and compute shading: 2.73 to 2.12 ms with one lamp, 2.92 to 2.65 with eight, 12.0 to 7.6 with 64, and never slower down to triangles cut in 256. The drawing alone falls from 1.89 to 0.83 ms, because it writes a third of the bytes. The picture is today's but for 1 to 3 bytes in 150,000, by one code. First member for the 48th landing. Today's member stays only until a frame of one step is timed with the output kernel reading the ids and shading in place; shadow lookups, glass, formula surfaces and Apple are not timed yet.
- [x] (2026-12-23) `L3`'s form decided (gpu-driven-rendering): the drawing of triangle numbers with the shading in compute is the only form on the L4. For finished videos (stored views) it is 18 to 20 % faster than the drawing that shades. Fused into the output for one step without blur it is level under a sun with a width, a sky and a fill (4K: 2.85 to 2.78 ms), and loses 0.3 ms at 4K under one lamp without a shadow, taken as the cost of one form. Next: one pass that fetches each triangle once and writes the two buffers the shadow passes and the lighting read. That fused kernel, which has shared memory and a barrier, gains 0.36 ms at 4K from groups of 16 x 16 pixels; kernels without them gain or lose, so each is timed.
- [x] (2026-12-23) Schema 41 for the 48th (#821; it contains #810), frozen at 58a64e1d9. Drawn by it: colour by value, the three looks as the package states them, and lamps that change within the shutter, a still picture under a dimming lamp by the mean of its light. Written but refused until drawn: rectangles, a sky with a direction, a fill, a sun of another width, lines, values and colours for each vertex. `casts_shadows` is accepted and shows nothing yet; the landing that draws shadows moves the render epoch. A picture under the mean light is drawn only where the overlay holds still within the shutter, as root `I4` asks.
- [x] (2026-12-23) Acceleration structures and ray queries in `cpp/gpu/`, Vulkan (#829, `c5/gpu-rays`), a capability a device is opened for. On the L4: 0.5 ms to build 100 thousand triangles, 0.10 to refit, 0.15 for a top structure over 4,096 objects, 0.3 for one shadow ray a pixel at 1080p.
- [x] (2026-12-23) The scene as a ray structure in the frame graph (`c5/ray-scene`), reviewed once; its hits agree with a CPU's in the four scenes and in a field of 16,000 moving rocks.
- [ ] Soft lamp shadows in the engine (`c5/soft-shadows`): the first pictures of the classroom and the diorama cannot be told from 1,024 rays by eye. In progress: through the lit view (`engine.lit3d`, gpu-driven-rendering), as films, with speed; the diorama's speed counts as the classroom's does (Palladion-advisor).
- [x] (2026-12-23) On `main` with the 47th landing (c590f888a): the looks with film by default, a mesh's normals, the stand-in lamps, the four scenes.
- [ ] The sky and the fill from key views in the engine (`c5/sky-key-views`), with things that move, glass, holes and the automatic fill. All four scenes of the middle column are drawn by the frame loop under their true lamps and accepted as stills (2026-12-24). Against the exact pictures two faults were left in them, both cured on the branch: metal mirrored a sky that things in the way should have hidden (gearbox, away from edges: 4.5 to 1.55 codes), and blotches on dark walls (classroom's board: about 1 code at 1080p). Open: the same in motion, and thin lines of sun where wall and ceiling meet.
- [ ] The parts joined with the 49th on `c5/soft-shadows` (51e78f2a6); a row of the 50th once its tests on the card, the exact stretch and the table of speeds are there.
- [x] (2026-12-23) `L6`'s first form: the four scenes on the SDK, moving, with today's light (draft #805). 1080p / 4K frames a second as whole files without blur: classroom 814 / 336, ripple 886 / 391, diorama 468 / 149, gearbox 478 / 123 (the last to be taken again).
- [x] (2026-12-23) Architectural review, once: sound, ten places of the text changed (what a kept product covers, lamps per shutter step, the blur's own part, the defaults as a table, the material as a description of scattering).
- [x] (2026-12-23) `L1`'s first half: the three looks through the preset and `--look`, film by default (#806, frozen at 004ed50f6). Every look is within one 8-bit code of its reference on the L4; Metal is run with the landing's tree.
- [x] (2026-12-23) `L5`'s functions, before their use: `shaders/light/lamps.slang` on `c5/lamps` holds the scattering, a sun with a width and rectangle lamps, with today's lamps to the same bits. Beside a brute-force picture the rectangles cannot be told apart by eye. Three rectangles cost about 0.25 ms at 1080p on an L4 that others were using, to be timed again on a quiet one. A review then found faults (a rectangle with an edge in the surface's plane went black at some points; a sun with a width was wrong at low views), all fixed at 4d97cca70 (#813, for the 48th). On an M2 Pro three rectangles cost 2.3 ms at 1080p, where the study had assumed 0.9; the reason is not known yet.
- [ ] `L2`: a mesh's own or smooth normals and the stand-in lamps (#803); colour by value, with height as a formula surface's default (#810, on schema 40's branch). Both reviewed once and fixed; #803 is on `main`, #810 is the base of schema 41. Not begun: the thin lines, a formula as the value, values and colours for each vertex.
- [x] (2026-12-23) The shadow comparison: shared rays on the L4 and, since 2026-12-24, on the Mac (below).
- [x] (2026-12-23) The sky and the fill from key views (below).

## Acceptance

1. **The four scenes are drawn by the engine.** The classroom, the ripple, the diorama and the gearbox are scenes under `examples/`, written on the SDK, and `palladion master` draws them moving, at 1080p60 and 4K60 with motion blur at its two-view form (which still waits for glass, cards and changing shapes; until it draws them, a scene that has them takes plain steps). Beside `png/first-step.png` an agent and then the owner accept them. Where the middle column was made with something this step does not have (its shadows and occlusion are path-traced), the picture may differ and must not look worse at normal size. The clear coat on the ripple's surface is not in this step and is an allowed difference; its parameter lines are.
2. **It holds still, and it blurs together.** No frame reads another frame, so nothing hides grain. On a slow camera move and on a slow lamp move through each scene, matte surfaces do not shimmer, shadow edges do not crawl or step, and occlusion does not pop when a blocker leaves the picture; a still shot repeats its bytes. Stated as a number per scene (the change between neighbouring frames beyond what the motion explains) and looked at in motion. The shadow of a thing that moves within the shutter is blurred as the thing is: against 64 moments of the shutter, a spinning part's shadow on a still floor shows no double edge, and neither does its contact darkness. Nothing steps when a thing starts or stops moving. The bar is the owner's (2026-12-24): at normal size and in motion nobody notices a difference from the exact picture. It is told by two numbers over 24 neighbouring frames that `C9` draws exactly: the difference, and how much that difference changes from one frame to the next. Rays or key views are saved only where neither moves.
3. **Looks are a choice.** `film`, `vivid` and `soft` are named looks of a video, `film` by default; one command draws the same scene in another. Flat 2D colours are the same bytes in all three.
4. **A 3D scene with no lamps is lit well.** It gets the clean set of panel B in `strips/c-maths.png`: lit, on black, with no floor, no staging and no glow. Those are three large lamps, so the set is finished with `L5`; until then the nearest set of plain directional lamps stands in, for scenes that are black today. A surface given by a formula and no colour is coloured by its height and carries thin parameter lines. An author who states a lamp or a colour gets what they state.
5. **Speed in finished files**, on the L4 with motion blur at its default. The classroom under one sun reaches at least 300 frames a second at 1080p and 75 at 4K; under three large lamps at least 200 and 50. These come from the estimate the owner approved (a five-minute 1080p60 video in about a minute) and are reported beside the measured time of each part. A scene that uses nothing of this step is no slower than before it. A 2D scene pays nothing. The figures are at the two-view form, and the three-lamp ones hold only where shadow and occlusion, too, serve both views (table below). The other three scenes' speeds are reported beside the classroom's, with no target. A row that misses is explained, not gated (`P1-D8`).
6. **On the Mac.** The same scenes come out of the M2 Pro and look the same at normal size; the two GPUs may use different means. How far apart they are is stated per scene as a mean and a worst distance in OKLab, because an author reviews on the Mac what the L4 finishes. The time of a finished frame and of a quick look there is measured and stated; the preview target of `docs/doperpowers/specs/2026-12-22-edit-preview-design.md` (0.1 s from an edit to a picture) is held for the ripple and the gearbox, and reported for the other two.
7. **Same results.** A frame is the same bytes on one host whatever draws beside it, on however many workers, whether it was drawn alone, in a shard or in the whole job, and whether a shadow, a sky or a fill was read from what was kept or made afresh. A caster that passes from still to moving changes no byte of the lamps' light on others, and no visible step in the sky's.
8. **By name.** A lamp, a material or a combination outside this step is refused at build by name, never drawn otherwise.
9. **The units are true.** Light under a rectangle lamp, the width of a sun's soft edge at a known distance and a grey card at a known exposure agree with their closed forms.
10. **New scenes decide.** The four scenes choose and tune, so by Phase 1's rule on evidence they close nothing by themselves. Once the step is frozen, scenes that nobody who built it has seen are drawn and held to 1, 2 and 5: at least one interior, one outdoor scene and one object or mathematics scene, made by someone else. One that forces a change of the engine becomes a regression scene, and another takes its place.

### How far from the exact picture, place by place

`benchmark-evidence-audit` scores the frames beside `C9`'s exact ones as a fitted model of people's sight would (ColorVideoVDP; 10 is no difference, 9.75 the first floor at the worst place, a tile of 90 pixels). This table gives the order of work: what is lowest is cured next, before any speed in the same part. Twelve stills of four frames a scene and two of `hub_gear`, 480 x 270, sharp; the line before the sky's cure (70b9ef0e7) and with it (`c5/sky-key-views` dfcfb2201, a trial head).

| Place | Before | Now | Cause | Who |
|---|---:|---:|---|---|
| `classroom`, tubes of the front chairs | 5.8 to 6.8 | 6.5 to 7.2 | polished metal: whether the mirrored direction is open changes sharply, eight numbers about the normal give an even grey | rays along the mirrored lobe, being built |
| `classroom`, board and wall | 6.8 to 7.1 | 7.9 | blotches, cured to 1 or 2 codes; a rim along the frame about 5 codes too bright | the sky's branch |
| `gearbox`, ring, axles, wheels behind the glass | 7.7 | 8.2 to 8.6 | the same polished metal | rays along the mirrored lobe |
| `gearbox`, spare gear | 6.1 to 6.5 | 9.4 | cured: the mirrored sky was darkened by what is open about the normal | |
| `hub_gear`, bright spokes on near-black | | 9.2 to 9.4 | edges; its light alone scores 9.99 | study 4 of the 3D picture |
| `diorama` | 9.5 | 9.6 | edges; its light alone scores 9.96 | study 4 |

Not in it yet: films with blur, 1080p, and what the exact picture leaves out itself (a mirror shows black where something stands, not that thing).

## Grounding

- Today `fsOpaque` (`shaders/tier1/tier1_geometry.slang`) shades in the fragment stage: one material by value, up to eight directional lamps, one constant colour of ambient light. It writes a 16-bit float colour, the draw's number and depth at four samples a pixel; compute then resolves the four samples with the sorted transparent lists. The classroom costs 0.41 ms at 1080p and 1.91 ms at 4K on the L4 this way.
- Nothing casts a shadow. AgX without a look is meant to be low in contrast, which is the grey veil of today's pictures. `Surface` accepts positions and indices only, so an imported mesh is drawn with facets, although the package's mesh form and the renderer carry normals.
- A scene with no lamp is black: neither the SDK nor the build adds one.
- **What the parts cost on the L4** (added ms a frame, 1080p / 4K; the study's `features.md` says which are measured there and which are estimates):

| | ms |
|---|---|
| A look, in the table the view transform already reads | 0 / 0 |
| Normals and a colour between corners (estimate) | 0.02 / 0.05 |
| Sun, hard edge, one ray a pixel | 0.31 / 1.31 |
| Sun, soft, four rays, no filter | 0.85 / 3.7 |
| Sun, soft, from a shadow map kept for the shot (estimate) | 0.15 / 0.6 |
| Occlusion from the depth picture (published, scaled) | 0.3 / 1.3 |
| Sky with a direction (estimate) | 0.05 / 0.2 |
| Three large lamps without shadow (published, scaled) | 0.25 / 1.0 |
| Their shadows, one ray each and a filter | 1.6 / 6.6 |

- **With motion blur**, which alone brings the classroom to 1.5 to 1.65 ms at 1080p and 6.8 at 4K, frames a second by adding the above (estimates, 1080p / 4K):

| | Aim | Light paid once for both views | Paid twice |
|---|---|---|---|
| Sun, a kept map | 300 / 75 | 465 / 112 | 377 / 91 |
| Sun, four rays | 300 / 75 | 351 / 83 | 247 / 58 |
| Three large lamps | 200 / 50 | 260 / 63 | 165 / 40 |

  Sharing the unblocked light alone and paying shadow and occlusion twice gives about 175 / 42 for the three lamps.

- **What the study showed about which parts belong together.** A shadow alone gives flat grey patches, because the light under it has no shape. Occlusion alone gives a grey clay model. Sky and occlusion indoors without a fill give a black room, the largest error of all. Large lamps, smooth normals and something to reflect only pay together. The maths scene gains nothing visible from occlusion, bounced light or reflections.
- **Earlier CPU studies of light** (the light-transport session, 12-16 to 12-22) are 24 rows in [an index](../ledgers/2026-12-22-c12-advisor-research-index/lighting.md); its README says how to open a note. They are CPU models of toy scenes or reasoning, none timed on a GPU, so they say what to test and settle nothing. Three meet choices made here:
  - *Where the points on a lamp lie* (`1b6f9f2ab6`, 64 shadow queries through a moving slatted screen, RMS in 0–255 codes). With stratified points kept the same in every frame the slow pass erred by 2.86 a frame and .94 from frame to frame; the same points changed every frame gave 2.86 and 3.97, and 3.48 on a picture that should hold still. An evenly spaced grid that fell in step with the slats was wrong by 54 to 66, and in one arm wrong in nearly the same way on every frame. So a set of fixed points needs a test against regular blockers (blinds, a fence, a grating), and a number for the change between frames needs one for the lasting error beside it.
  - *A blurred sky read by reflection direction and roughness* (`ad8472491c`, two made-up skies, roughness .35). Any such table misses by at least 35 to 48 codes at an incidence cosine of .12 and by nothing facing the viewer, since at a grazing angle the answer also depends on how the sky is turned about the reflection. It concerns the glossy part only.
  - *Depth of field, a later step* (`4ce836b75c`, one plane, roughness .06). A blur gathered from the finished colour and depth cannot focus a sharp reflection: at least 38 codes on one of two scenes it cannot tell apart. At roughness .35 the loss on the axis is .11.
- Apple: compute without rays takes about 3.7 times the L4's time. Rays are out of reach there per frame: an estimate gives 25 to 50 ms for one a pixel at 1080p.
- A finished 3D frame is two views of four samples by default (the owner's ruling on motion blur), a quarter of a frame apart. Between them the blur node looks a pixel's surface up along its motion, and where a tile holds still it takes the first view's pixel. Without care every cost above is paid twice, and a shadow sweeping over a still floor would come out sharp, and early, under a blurred thing.

## Design

The integral that all of this approximates is on [a page of its own](2026-12-24-3d-light-definition.md).

### Binding

- **`[binding — one material, both stages]`** A material returns a description of scattering and of emission at a surface point, with its footprint passed in. One engine function evaluates that description for one lamp or for the sky, and every caller loops over the lamps with it: the shading kernel, the fold of glass, motion blur's resolve (root `C5`, `C12`'s `B14`). A function that returned the light of all lamps could not serve Phase 2's path tracer, which has to sample and weigh the scattering, and a second copy of the shading would be what that tracer has to replace.
- **`[binding — a frame is a pure function of its time]`** Nothing reads an earlier or a later frame. What is made once and kept (shadow depth of still things, a blurred sky, a fill's colour) is a product under a key of its inputs, and dropping it changes no byte (root `I3`, `C12`'s `NX6`). What such a product covers follows from the package alone, never from the frames a job asked for, and its inputs are parameters of the node in each frame that reads it. A shadow map's grid does not depend on which things are still or on what a shot shows, and a caster that starts to move changes no byte of the others' shadows. A fill's colour is found at build.
- **`[binding — a shadow does not travel with a surface]`** Light that has met its shadow is never looked up along a surface's motion, unless the frame's description shows that no lamp, caster or receiver concerned changes relative to the others within the shutter. Where it shows that, the product may be formed at once and the lamps summed. Elsewhere what a lamp would give and how much of it arrives stay separable, stored or computed again, and how much arrives is asked at several moments of the shutter. The same holds for sky and fill with their occlusion. For motion blur a pixel is still only when its surface, its lamps, its material and what can shade it all are. A filter against grain works on how much arrives, surface by surface, never on the finished picture, so ink over 3D keeps its exact rule (`C12`'s item 6a).
- **`[binding — how much arrives is a mean over the pixel]`** Multisampling smooths the edges of triangles only. A shadow's edge that crosses a flat floor would get one yes or no a pixel, and would step and crawl. So the shading passes the surface point's change per pixel to the function that asks how much arrives, and that function averages over at least a pixel's footprint, whatever the mechanism.
- **`[binding — lamps have units and shapes]`** A sun has an angle, a lamp a size and a power, a sky a direction, all in the physical units of root `I4`, so that Phase 2's path tracer lights the same package. A fill is an artist's light: a colour stated per scene, darkened by occlusion. It is a node of its own and never disguised as a physical lamp, because a path tracer leaves it out where it computes bounced light itself.
- **`[binding — looks]`** The look is a value of the package's view, by name, constant over a scene, and so in the frame key. It names the whole transform of scene light and replaces the preset's `view_transform` there. A command's `--look` is an override of the render and in the render key. Until schema 41 brings the author's field, the preset alone carries it. `film` is the engine's AgX with a contrast and a saturation after its curve; a power of 1.2 and a saturation of 1.18 for all scenes, turned about middle grey, so that 0.18 shows where `soft` shows it and a scene keeps its brightness. `soft` is AgX as it is today. `vivid` keeps a surface's own colour: Khronos PBR Neutral, under which a matte surface in white light of unit strength is shown in the colour it was given. It has no long shoulder, so at `soft`'s middle grey its highlights would burn out: it is left where colours are as written, which is a little darker over the three rendered scenes (0.02 to 0.08 of OKLab lightness). No look asks for a new exposure. A look applies to scene light only: display-referred ink bypasses it as it bypasses AgX.
- **`[binding — what casts]`** Opaque and translucent scene-referred surfaces cast. A translucent one dims by its alpha, multiplied over the layers, exact for a receiver behind all of them; for a receiver between layers it may count them all. Ink (display-referred content: axes, grids, labels, cards of text) neither casts nor receives, by default. Casting is stated per surface and per lamp.

- **`[binding — defaults]`** What a scene gets for what it states:

| The author states | Light | Shadow and fill |
|---|---|---|
| No lamp | the clean set: three rectangles fitted to what the camera first sees, and a weak fill from all round | the key lamp alone casts; the fill is darkened by occlusion (`fill_light=0` leaves it out) |
| A lamp | that lamp | it casts; an automatic fill, darkened by occlusion (`fill_light=0` turns it off) |
| A lamp and `Light(kind="environment")` | both; the environment is a sky equal on all sides | the lamp casts, occlusion darkens the sky, and what shuts it out sends half of it on; no automatic fill |
| `Light(kind="environment")` alone | that sky | occlusion darkens it |
| A sky with a direction, or a fill | what is stated | occlusion darkens it; no automatic fill |

  Today's picture comes back with `look="soft"`, a lamp that does not cast, occlusion off, `fill_light=0`, and a stated colour without lines on a formula surface. Film contrast ships first, by the owner's ruling. Every other default changes with the part that brings it, named in that landing's note.

### Advisory: the shape of the work

**Shade once a surface in a pixel, after the drawing.** The drawing pass would write only depth, the draw and the triangle at each sample. A compute kernel would then fetch the triangle, find the surface point, and shade each distinct surface of the pixel once, for all the samples it covers. Why, against keeping it in the fragment stage:

- A fragment stage shades once per triangle a pixel, with helper lanes, and once more for each surface that is later covered. That is free with one lamp; with shadow, occlusion and three large lamps the shading is ten times today's.
- Occlusion needs the finished depth picture, so shading has to come after it, or the depth has to be drawn first and the geometry processed twice.
- Rays are asked in compute (`C12` 4.13), and `B14`'s compute form of a material is then the main path, not a second one.
- Targets shrink from 16 bytes a sample to 12 or fewer, and motion blur's resolve, which is limited by memory traffic, reads half of what it reads now.

*A surface in a pixel* is at first a triangle, shaded once at the pixel's centre. That is today's rule, so with one lamp the first member draws today's picture, which is how it is proved. A mesh with triangles near a pixel's size gains nothing that way but what is covered later, so the second member joins triangles of one draw whose normals and positions agree inside the pixel; a crease or a jump in depth makes two. A draw alone is too coarse (a cube has six normals).

*How it goes in* (gpu-driven-rendering). The number of the draw and of the triangle share one 32-bit word, with the split chosen per frame and a second word where they do not fit: 4 bytes a sample for the colour targets instead of 12. The vertex shader pulls its vertices, so the triangle's number is a flat value and needs no device capability. A shading pass writes the opaque view in today's stored form (one value a pixel, four where the samples differ), and the kernels that fold the lists end on that instead of on the raster, so the material code is in one place. The tile lists carry over: under a fixed camera only the tiles a frame needs are shaded, where the raster shades the whole box today. A fetch is three indices, three vertices and the draw's record. The kernel needs every mesh's address in a table filled at recording; `N4`'s resident store pins the set there (palladion-e4).

How much of each lamp arrives, and what the surface does with it, are functions that a kernel calls, not passes. They use no derivatives and no shared memory, because glass calls them in a fragment stage at first, and because motion blur's resolve and the few tiles that shade a second layer call it too.

What could speak against all this is the triangle fetch on very dense meshes, and Apple's tile memory. A view with one lamp and nothing else of this step may keep today's member if it is the faster one there; the chooser picks per view.

**Light once for both views of a blurred frame.** The two views are 1/240 s apart at 60 pictures a second, and unblocked light hardly changes at a surface point in that time. The blur node already knows where a point lies in the other view, so the second view can read the first one's shading there and shade only what the first did not see, edge pixels (which hold several surfaces already averaged), and places whose four neighbours are not the same surface. The first view is then shaded whole, which turns round the order the node draws in today. The matte part is safe to share; highlights and later reflections depend on the view, and a picture of moving metal decides whether they are shaded twice. In the classroom 7 to 11% of the picture lies in tiles that need a search, so most of the second view should be readable; count it before building on it.

**Shadows: shared rays, on the L4 and on the Mac** (decided 2026-12-23 on moving pictures of the four scenes, a room behind blinds, and thin wires; the Mac's half changed on 2026-12-24, when both ways had been timed there). The code, the layout for the engine's kernels and all numbers are in `perf/tools/shadows` on `c5/shadow-study` (`LAYOUT.md`, `RESULTS.md`), which joins `main` with `L4`.

*What both share.* A lamp is sampled at 64 fixed points (256 where an edge is wide). A pixel asks for a few of them, its neighbours for the others, and a small filter along the surface joins them. The pattern never changes with the frame number, so nothing boils and no frame reads another. Each surface in a pixel has its own light, up to four. A neighbour counts by its plane and normal, never by depth.

*On the L4: rays.* One ray a surface and lamp everywhere, the others only in tiles where first rays disagree, 16 of its own where a surface has too few neighbours. 2 rays a pixel for each view of a blurred frame, 4 for a frame without blur. The second view takes the first one's light where it finds its surfaces, which costs a quarter.

| Lamps' light, quiet L4, ms | 1080p | 4K |
|---|---|---|
| classroom, one sun: first view | 1.13 | 2.77 |
| gearbox, three large lamps: first view | 2.36 | 8.0 |
| second view | 0.26 | 0.8 to 0.9 |

The keys (0.45 and 1.74 a view) come on top unless they are one pass with `L3`'s fetch of the triangle, so they must be. Rigid things that move cost 0.13 a frame; a mesh that bends, 0.17 (92 thousand triangles) to 0.53 (827 thousand) a moment of the shutter to refit.

*On the Mac: the same rays*, through Metal's own ray queries, by the same kernels (`c5/rays-metal`). An M2 Pro at 1080p, ms, one run each on a machine that was not quiet:

| | classroom, one sun | gearbox, three large lamps |
|---|---|---|
| kept maps, 16 a sun and 64 a lamp with an area: reading | 3.5 | 6.1 |
| kept maps: what moves, drawn each frame | none | 36.8 |
| rays, 2 a pixel | 7.1 | 26.6 |

*Why not maps there.* They win only where nothing moves, they take 134 MB a lamp, and they cannot give the light that fills corners, so the sky needs rays in any case. One way means the same picture on both GPUs, one set of code to keep right, and tracing in hardware on newer chips. On the L4 maps run out of cache besides: three lamps with their moving things take ten times what rays take. Also tried and dropped: one map with a searched blocker, which had the wrong shape wherever two edges meet, and rays without sharing, which left a grain that moves with the camera. So `cpp/gpu/` gains acceleration structures and ray queries in compute now, on both backends, as a device capability that Phase 2 takes over.

*The sky and the fill: from key views* (decided 2026-12-23). How much sky a still surface sees doesn't change while the camera moves. So the still scene is lit fully, 4 rays at every pixel, at a few times fixed by the scene: where the camera starts, where it stops, and between them by how far it has gone (12 to 42 frames apart in the four scenes). A frame reads the key view before and the one after, by plane and normal, and blends them by time. What neither shows asks for itself (5 % of the picture in the classroom's dolly, 17 % in the worst frame of a fast sideways move). A moving thing's own surfaces ask for themselves each frame, and what it takes from the still ones near it is traced and subtracted. This is nearer to the exact picture than 4 rays at every pixel in every frame, and crawls a third as much. A key view depends on the scene and its own time alone, so a frame has the same bytes whoever draws it and in any order, and all frames of a hold are equal.

| The sky in a blurred frame, quiet L4, ms | 1080p | 4K |
|---|---|---|
| classroom, key views of half the side | 0.6 to 0.85 | 2.1 to 2.7 |
| diorama | 0.95 (full side) | 2.6 (half) |
| gearbox | 1.6 (full side) | 6.4 (full side) |
| everything moves: rays at every pixel | 3.4 | 12.7 |

*Still over a stretch, not over the scene* (2026-12-23). In an explainer most things fade in, move once and rest within one scene, so a rule that calls a thing moving for the whole scene if it ever changes would leave nothing still. The scene's time is therefore cut where things start and stop changing, stretches that would be too short are joined, and a key view belongs to one stretch. At such a cut the light on other things passes from one estimate to another: the rule there is that no step can be seen, not that no byte changes.

The key views' side is a value of the preset, half by default: the error grows from 0.28 to 0.36 (OKLab times 100, 2 being just visible) and the crawl stays. What is stored is one number each for the three sky colours and the fill, as 16-bit floats, so that the colours can change for nothing. On an M2 Pro a key view takes 68 ms at 1080p, so a preview there takes fewer lines. A machine without rays draws the lamps and the fill undarkened, with a note to the author.

*What the classroom under one sun and a sky should then reach* (corrected 2026-12-23; the first estimate, 260 to 290 and 76 to 79, was too high). With today's lamp and no shadow it leaves `palladion master` blurred at 454 frames a second at 1080p and 119 at 4K (incremental-animation, a quiet Spot L4), so 2.2 and 8.4 ms a frame. On top come two lit views in place of today's (0.8 and 2.4), the lamp's shadow in both views (about 1.0 and 2.9) and the sky (0.7 and 2.4). That makes about 215 and 62, against the aims of 300 and 75; again a sum of parts timed apart and not a file. The diorama starts at 191 and 61 without any of this. So the light needs a further quarter to a third off its cost, or the views under it do; what to try is in the order: the second view's light from the first (built), fewer reads in the lit view.

*Tried and dropped: lamp rays left out by the key views* (2026-12-24, `RESULTS.md` on `c5/shadow-study`). A key view can keep whether a still lamp reaches a surface wholly, not at all or partly. In the classroom and the diorama 60 to 72 % of the rays go, but they are the cheap first ones, and reading the key views costs as much: the classroom's shadow goes from 0.72 to 0.58 ms at 1080p, the diorama's and the gearbox's get dearer. Edges and lone surfaces hold the rest of the time.

*Shadows over a shutter* (2026-12-24). In a blurred frame what stands still is the mean of the two views, so a moving thing's shadow on it must be a mean over the whole shutter in both. Each ray therefore has its own moment out of eight: a rigid mover stands in the scene for rays once a moment, told apart by the instance mask, and a ray starts where its surface is at that moment. It takes no more rays. A caster that changes shape stands there in each moment's shape, so the shadow it casts is blurred in full. A surface that changes shape and *receives* one is asked at its view's own moment alone, or it would shade itself: within a view, a shadow that falls on it is not blurred, and a blurred frame shows it at the two views' moments where other surfaces have eight. The true form (the ray's start fetched from that moment's vertices) needs every formula's corners in the shadow kernels; it waits until somebody sees a doubled edge on such a surface. *A known limit*: each point of a surface holds the mean of its light over the shutter, so a shadow that stands still smears on a fast thing that passes through it, by as much as the thing moves; eight plain steps keep it sharp (incremental-animation's test of sliding panes, 2026-12-24). Accepted: it takes a fast mover under a sharp shadow. The cure, if a film ever shows it, is to ask a mover's light for each half of the shutter by itself.

*New films were slow at first* (2026-12-24). Our four scenes hardly fade and hold mostly still things. Seven shots by authors who knew nothing of this light do not: `forces`, molecules that move all the time, went from 5.6 to 34.7 ms a blurred frame at 1080p, 25 of them for the sky's light on what moves and on what is seen through. So what turns the light on lands only with those seven timed beside it: none slower than half its speed before, and nothing to pay where no lamp casts on anything seen. The first cure (`engine.sky_now`, `c5/lit-film-speed`): what moving things take from the sky, and the sky on moving things, is asked once a frame at half the side and read by both views and all classes. Passes added up, blurred: `forces` 29 to 19 ms, `container_port` 60 to 31, `saddle` 38 to 26; the sky's part falls to between a third and a fifth.

*With thousands of moving things* (`perf/workloads/debris`, 1.28 million triangles, 1080p, one view): the structure over 16,000 moving rocks at 8 moments builds in 0.7 ms, and it is the tracing that costs, 5 ms for a sun and 15 for three large lamps, because nearly every tile holds an edge. Maps draw every moving triangle again: 10 ms for a sun with all moving, 2 with a tenth, and 100 for three lamps, on the L4.

**Large lamps** by linearly transformed cosines, unshadowed and exact, times a shadow ratio found separately, so that noise enters only where a shadow edge is.

**Occlusion.** The sky's light needs true visibility (above). The fill's darkening near other things may come from the depth picture (GTAO) where rays are slow. Its known faults are the pop at the picture's edge (draw a margin round the picture, or fade there) and halos round thin things.

**The fill's colour**: what an author states; else a closed form over the lamps and the base colours (schema 41 below says when each is read), so that nobody has to guess it. Seen on the four scenes (2026-12-24), its amount is right and its hue is not: it takes a quarter of its own hue and white for the rest, or the shade of a warm sun goes orange; and the surfaces' mean brightness has a floor of 0.35, or a dark scene's shade goes black: with it the ripple's dark slope reads as blue, and the classroom, the diorama and the gearbox keep their shade. The two numbers are `kFillHue` and `kFillLeast` in `cpp/eval/src/frame_light.h`. An even fill shows no shape, though: a slope in shade is one flat colour. So an automatic fill leans the way the lamps' light travels, as light thrown back by lit surfaces does, by a factor `max(0, 1 + 0.5 (n·t))` (decided on the four scenes, 2026-12-24; 1 made the classroom's ceiling glow, 0 left its walls flat). *What dims it*: along a direction, from the surface outwards, each thing met gives `t/(2R)` where its distance `t` is under the reach `R` of 1.2 m, and all of it past that, in the share in which it is seen: its opacity times what the things before it let by. What passes them all counts whole. An opaque thing is the case of opacity 1, so a thing that fades in, closed ones with two sides included, darkens its surroundings smoothly up to what it takes once opaque.

**What shuts a sky out sends half of it on** (2026-12-24). An author who lights an interior today states an even environment, and means the room's own light by it. Shut out by the walls it left the classroom black but for its sun patches (palladion-e4's comparison of the 49th with the 50th). So half of a sky's mean counts as a fill, which near things darken and a room does not shut out, and the rest is as open as the sky is; in the open the two are what was stated. Chosen at 0, 0.35, 0.5 and 0.65 on the classroom, the diorama, the gearbox and a closed room: at 0.5 the sun patches are still the brightest thing in the room, at 0.65 its far wall and its window side come together. It needs no pass, since the kernels give both shares. The surfaces' mean colour could take the number's place, as it does in an automatic fill; the light that a room really throws back takes the place of both when it is built, and must not be added to them.

**Glass is shaded where its layers are folded.** A translucent fragment is shaded where it is drawn today. `cube_shell` at 4K shades some 10 million of them a frame against 8.3 million pixels, so at ten times the shading glass would cost more than everything opaque. A link that keeps the draw, the triangle and the depth instead of a colour and its slopes is 12 to 16 bytes instead of 32, and writing links is what the drawing of glass waits for (4.1 ms a frame there, 0.74 without them). The fold then shades a layer from the same function. It comes as `L3`'s second member. Until it lands, a translucent fragment shades where it is drawn, with shadowed lamps. Water and glass that reflect and tint, a later step, need this form: only the layers near the eye deserve the dear shading.

**Acceleration structures**, if rays are chosen: products of the frame graph like any other, built once for what stands still and every frame for what deforms, in a new device capability of `cpp/gpu/` that Phase 2 takes over.

## Parts, and who starts on what

Each part lands on its own. The first two touch none of the others' files.

| Part | What | Owner | Waits for |
|---|---|---|---|
| `L1` Looks | the three looks through the view transform, the schema field, the SDK's and the command's option | `3d-light` | — |
| `L2` Surfaces | normals and a colour per corner through `Surface`; colour by value (height, or a formula) with a few named palettes; the default colour and parameter lines of a formula's surface; the stand-in lamps for a scene without any | `3d-light` | — |
| `L3` Shading after the drawing | the member described above, first drawing today's lighting: same picture, timed at one lamp and at eight on the classroom and on a mesh with several triangles a pixel, on both GPUs; then glass at the fold | gpu-driven-rendering, after its glass products for motion blur | its two numbers |
| `L4` Shadow, occlusion, sky, fill | the sun's shadow chosen by the comparison above | `3d-light` | the comparison runs at once beside today's renderer; the code waits for `L3`'s first member |
| `L5` Large lamps | lamps with a size, their shadows; the final default lights | `3d-light` | `L4` |
| `L6` The four scenes | written for the SDK from the study's sources; they follow the parts as they land and are the pictures every part is judged by | `3d-light` | — |
| `L7` Blur with shadows | how much arrives asked at several moments, the wider meaning of "still", light shared between the two views | incremental-animation | lands with or before `L4`; until then a frame with a shadow and motion takes plain steps |

After this step the order follows what authors reach for, not the study's order. Thirteen new authors wrote a shot each with the guide alone (`perf/c11/unseen/1` on `c11/unseen-1`, 2026-12-23). What they missed most was shadows and local lamps. One lit a reading room at night by 27 desk lamps that go on and off, by baking each lamp's light into the normals of see-through films; two more baked shadow and occlusion into normals or into some 3,000 meshes of one colour each; such packages have 90 to 220 MB, and theirs are the slowest films of the set. So:

1. **Local lamps, and many of them** (below).
2. **Reflections by ray**: one mirrored its scene under the road by hand, another its ceiling in a polished floor.
3. **Water and glass; light kept for a room.** The reading room's author also baked what the tables throw back.

Textures and depth of field are C5-3d-content's. Haze, glows, clouds and shafts of light are built as densities (`C12`'s [3D picture](2026-12-24-c12-3d-picture-design.md), step 6a), the shadows in lit air with `3d-light`; the owner names shafts of light among what a video must be able to show (2026-12-24).

### Local lamps: what is wanted, and what is open

- **Kinds.** A lamp in a place, with a radius and a power in lumens (`lamps.slang` has its function already, as `kLampSphere`), and the same held to a cone with a soft rim, which is also what a glTF file's point and spot lamps become. A radius gives soft shadows by the same shared rays; radius 0 is a sharp one.
- **The limit of eight goes.** A room, a street or a port has tens of lamps, each with a level of its own over time. The aim is 64 at the price of a few.
- **The cost to beat.** A shadow ray for each lamp at each pixel is about 0.3 to 0.5 ms a lamp at 1080p, so 27 lamps would take about 10 ms. Most of them are weak at most pixels.
- **The first idea to try: weak lamps from key views.** How much of a still lamp arrives at a still surface doesn't change with the camera, as with the sky, and it is one 8-bit number a lamp, which leaves a lamp's level and colour free to change for nothing. Near and strong lamps get rays in the frame, where their shadow edges are sharp; the others are read from the key views, which are half the side. A list for each tile says which is which, by how much a lamp gives there against all the light there, faded over so that nothing steps. Picking a few lamps by chance in each pixel is the other candidate; without earlier frames to lean on it would crawl.
- **It needs a change of the schema**: the two kinds, a cone, a radius, and the bound on their number.

**What the next change of the schema gathers from this design:** the local lamps above; a rectangle that carries a picture, its brightness from place to place, so that a window with its bars, a softbox with a falling edge or a screen is one lamp (asked for by the clock shot of C5-cinematic-3d, 2026-12-24: twelve panes in the metal make its picture): the matte light and the shadow weigh the panel by the picture, the highlight reads copies of it as blurred as the metal is rough, by the means of the picture as the sky; the picture may change over time (a flame, a passing cloud), and a blurred copy keeps its energy, or rough brass goes darker than the polished steel beside it; whether a lamp shows in what mirrors, for an artist who puts something else there, waits until a scene needs it; the reach of the fill, 1.2 m until then whatever the scene's size, which is wrong inside a clock or a cell; a reach for a lamp's shadow, unlimited unless stated: what blocks from further off fades out over the last part of it (asked for by science-animation, whose packed molecules go black under honest shadows, and it keeps the rays short); `Card.casts_shadows`, false when absent, with a card's picture for light made at a size that follows from the card alone (C12-cards, rule 10 of its design); in the render preset, the rays, the side of the key views and their spacing, which are constants of the engine until then.

### A picture as the sky

Asked for on 2026-12-24 (palladion-architecture-design): C5-3d-content takes the record, the picture in 16-bit floats, its import and what the camera sees; the light from it is `3d-light`'s. To be agreed between the two and written into the light's definition for `C9`:

- **What it is.** The radiance from each direction, by latitude and longitude, turned as its node is turned, about any axis, times a strength and a tint; all of them may change over time. It is blocked by what stands in the way as today's sky is, and it takes that sky's place.
- **What is bright and small becomes a lamp.** A real sky's sun gives most of the light from some 0.2 % of the picture; as a part of a sky it would be noise and have no shadow worth the name. So the import finds such spots, takes them out of the light's picture and states each as a sun with a direction, a width and a strength, which cast soft shadows by the way there is. They are ordinary directional lamps, children of the sky's node, so they turn with it and an author can dim or remove one. No light counts twice: the camera sees the whole picture; the matte light and every mirrored part read the picture without the spots, and the lamp's own highlight is the sun in the mirror. The author can turn the splitting off.
- **The matte part** from the rest, by a few numbers a colour (spherical harmonics up to the second or third order), each multiplied by what is open there. The openness that the sky keeps today is by three bands of height, so it has to tell sides too; its eight numbers for the mirrored part are the first candidate.
- **The mirrored part** from smaller copies of the picture, one for each width of the lobe, times what the lobe finds open; polished metal by the rays along the mirrored lobe, which read the picture where they meet nothing.
- The numbers and the smaller copies follow from the picture alone, so they stand in the build's part of the package, or are made as the picture is loaded if that is quick; a frame pays for reads alone.

Settled on 2026-12-24 on C5-3d-content's proposal (the record is its format page's):

- **Units.** A picture that is 1 everywhere, under an `Illuminance`, is the even environment of colour 1 under it, and the camera sees the very radiance that lights: a white matte surface under an even picture can't be told from the picture behind it. Pictures from different sources differ by orders of magnitude, so the import measures the light on an open level floor, suns included, and writes an `Illuminance` that makes it about 4 lux, what the clean set gives there; `strength` multiplies that. An author can ask for the file's own units.
- **The spots stand in the sky's record**, not in the lamps': for each a direction, a half angle and a luminance, its *cap*. The caps follow from the picture, so a sun that an author removes, dims or turns leaves its cap filled, and its light doesn't come back as light without a shadow.
- **A cap is filled by the lesser** of the picture and the cap's own luminance, each pixel scaled as a colour. That luminance is the median of the ring round the cap, found once by the import and written down, so that a smaller copy of the picture or its halves can't move it and the exact renderer needs no rule for a ring. The lamp gives the integral of what is taken off: never negative, and sum and picture are equal. The lamp's `angular_size` is the disc of even brightness that has its half of that light within the same angle, and is not the cap.
- **One rule for what is reflected, whatever the roughness:** the picture with its caps filled, and the lamp's highlight as the sun in the mirror. Only the camera, and what it sees straight through, reads the whole picture. Then nothing changes where traced rays begin, the exact picture needs no knowledge of which lobes an engine traces, and a sun taken out of the light is gone from the mirrors as well.
- **What counts as a spot** is told by its share of the light, not by brightness alone: a cap of at most 10 degrees half angle that gives a surface facing it 4 % of its light or more, from where a sharp shadow is seen. What is wider, a window or a large softbox, stays in the picture. The function is `core/sky_suns.py` (`c5/sky-suns`). Over seven photographs it finds the real suns (43, 22 and 3 degrees up) at .53 degrees across, the 5.4 degree softbox of a studio and the four strongest lamps of a street at night, and none in an overcast square or a room with windows; under 1 s at 4096 wide.
- **Only the turn** of the node's transform counts; a mirror or a shear is refused. Several pictures add up as several environments do, so that one can be faded into another; a build may refuse the second until it is drawn.

It comes after the mirrored rays, which it needs, and beside the local lamps.

## Contracts this touches

- **Schema 41**, one change if it can be: new lamp kinds and their members, what casts, the sky and the fill, the look, a mesh's colours. Its shape goes to the ledger of Phase 1's interfaces (palladion-architecture-design) when it settles, and in through the schema owner (palladion-e4), after `P`'s schema 40. What needs no schema change (normals of a mesh, which the form already carries) does not wait for it.
- **`NX1`.** Lamps, sky and fill are recorded per shutter step in the frame's description. This replaces the opening-only rule of the below-package design's 4.14.
- **`NX6`.** The view's products keep their form: overlay ink, coverage, scene light, edges, entity, depth. `L3` changes who writes them. Occlusion and motion blur read depth and, new, a normal.
- **Motion blur** (`engine.view_blur`, incremental-animation): its resolve calls the shading; "still" takes lamps, materials and casters into account; the first view's shading, and how much light arrives, are products it may read.
- **Root.** `I4`'s Tier 1 becomes a drawing of what is visible with the shading in compute, translucent layers following at the fold. `I6` and the Tier 1.5 bullet: hardware ray query may come forward from Phase 2 for shadows and the sky, on both backends (asked of the root on 2026-12-24; it says Vulkan alone so far); the check of Metal's, the wavefront form and the rule on acceleration structures stay as written.
- **Look.** Baked light (`fill` from a small picture), a film of shots (each shot states its look; a film gives the default), and cached frames all carry it in their keys.
- **Names** an author writes go past C3-Manim-Advisor before they land. The Manim-named 3D classes stay where they are: they wait for `C12` by the owner's ruling, and they take this step's defaults when they come.

## Schema 41: the proposed shape

Proposed by `3d-light`, 2026-12-23; read by palladion-e4, incremental-animation and palladion-architecture-design, whose remarks are in it; the names are settled with C3-Manim-Advisor. It follows schemas 39 (motion blur's options) and 40 (2D paints). The surfaces' half is below, from `L2`.

**In the package.** `LightKind` gains `Rectangle`, `Sky` and `Fill`.

| Kind | Animated properties | Constant fields | What it is |
|---|---|---|---|
| `Directional` (today's) | direction by its rotation, colour, illuminance in lux | `angular_size`, the disc's width in radians, 0.0093 (the real sun) when absent | a sun |
| `Environment` (today's) | colour, scale | | a sky equal on all sides |
| `Rectangle` | place, direction and size by its transform (its scale counts), colour, `Power` in lumens (a property of its own; `Illuminance` stays lux) | `width`, `height` in metres; `two_sided` | a softbox: it shines along its local -Z, with the same luminance everywhere on it. The power is the whole lamp's, so `two_sided` splits it |
| `Sky` | the colours overhead, at the horizon and below it, and a scale | | light that depends on height above the horizon alone, so that what a matte or a rough surface gets from it is a function of one number and needs no cube map |
| `Fill` | colour, scale | | an artist's light, equal on all sides, darkened by near occlusion only; a path tracer leaves it out |

- `Light.casts_shadows` and `Surface.casts_shadows`: true unless stated.
- `Composition` gains `look`, an enum (`Film` when absent).
- An environment is held in the frame as a sky of three equal colours; several add up, and one beside a sky is refused. What gives no light in a frame is not in it.
- An automatic fill has two halves. The surfaces' half is constant over the scene: the area-weighted mean of their base colours and their area, taken at build from the whole scene as it stands at its start, and stored with the `Fill`. The lamps' half is read in each frame: the evaluator multiplies the stored half by the light the lamps give at that instant, so that the fill dims with a lamp that dims and is gone when the last one is off. The frame's description holds the resulting colour as a plain `Fill`. The surfaces' half is found before a build of one frame leaves anything out, so a frame drawn alone has the film's fill. A colour found from a picture would make every frame depend on that picture's instant, and an edit there would leave stale frames under unchanged keys. If the closed form looks wrong on the four scenes, the author's stated colour is the way out, not a picture.
- Suns and rectangles count towards the limit of eight; the sky and the fill do not. At most one sky or one environment, not both, and one fill. A picture as a sky comes with textures.
- Bounds, refused by name: width and height finite and above 0, a sun's angle at least 0, a rectangle under a transform with shear. Its size follows its transform's scale, a parent's included.
- A look at an output with high dynamic range is refused by name until `C4` defines it there: Khronos PBR Neutral is a curve for ordinary screens.
- A kind that no renderer draws yet is refused by name until its part lands. The landing that starts to draw shadows moves the render epoch, since `casts_shadows` is true by default and the keys would otherwise serve frames without shadows.

**In the frame description** (`NX1`; palladion-e4 read it on 2026-12-23).

- Each lamp, sky and fill holds its distinct values within the shutter in order of first appearance, and each step names one of them for each lamp. A lamp with one entry is still, so motion blur can tell which lamp of eight moved. A step's hash covers the values it names, never their index, so two steps are equal exactly when their lamps are, and a still view is still drawn once a frame. An entry has the transform as a whole matrix (a rectangle can turn within the shutter), the colour and the power. Kind and constants (`angular_size`, `width`, `height`, `two_sided`, `casts_shadows`) stand once, outside the sets.
- What an author left out is resolved before anything is hashed: the sun's width, `casts_shadows`, the look, the automatic fill. That a fill is automatic is kept in the package for tools and left out of the description.
- The look is a value of the view section that the composite alone reads. It is in the frame key and not in the 3D scene's section or the view node's hash, so another look costs one composite and draws no view again.
- What a frame cannot show holds one value: without scene-referred 3D the look is a fixed one, and there are no lamps, no sky and no fill; ink's `casts_shadows` is fixed too. So another look keys no 2D frame again.
- Whether a surface casts is a value of its draw. It leaves the camera view's hash once shadows are products of their own.

**The surfaces' half** (`L2`; built on `c5/surface-value`, #810, with a provisional number). The exact fields and rules are in that branch's plan, `docs/doperpowers/plans/2026-12-23-p1-c5-l2-colour-by-value.md`; in short:

- `Surface.color_by`: which value colours the surface (its own x, y or z before its transform, later a formula or a number for each vertex), a palette of placed colours mixed in OKLab, and the range, stated or automatic. The animated property `ColorByShare` says how much of the colour comes from it, so that an animation can end on one plain colour.
- An automatic range is one for the whole scene, found at build over the frames that show the surface, and stored in the package. A range for each frame would make the colours pump. A build of one frame therefore keeps the surface's whole motion, and when it and its parents are shown.
- `MeshData.values` and `MeshData.colors`: a number, or a linear colour, for each vertex. `color_by` beside `colors` is refused. Colours for each vertex replace the base colour, and the frame then holds zero for it.
- `Surface.lines`: thin lines of constant u and v, with their counts, colour (sRGB, straight alpha) and width in frame units, as a stroke's is, because the picture the owner chose has them. They are drawn once the shading after the drawing (`L3`) gives a pixel its (u, v). Until then the SDK writes none by default, or every plain formula surface would be refused.
- What is not drawn yet (a formula as the value, values and colours for each vertex, the lines) is refused by name. Manim's checkerboard is not in this schema and comes with the Manim-named classes.

**Which look wins.** The command's `--look`, then the shot's own, then its film's, then `film`. A film's look is written at build into each shot that states none, so a shot drawn alone looks as it does in the film. The preset's `view_transform` is then empty unless somebody asks for another, or it would beat every package.

**What an author writes** (names settled with C3-Manim-Advisor, 2026-12-23): `Light(kind="rectangle", size=(3, 2))`; `Light(kind="directional", angular_size=...)`; `lamp.aim(point, illuminance=3)`, which turns a lamp to the point and, for a rectangle, finds the power that gives 3 lux there, once, for where both stand at that call (a live point is refused by name); `Light(kind="sky", color=..., horizon=..., ground=...)`, where `color` is the colour overhead and the other two follow from it when left out; `Light(kind="fill", color=...)`; `Scene(look="vivid", fill_light=0)`; `casts_shadows=False` on a surface or a lamp; `Surface(normals="smooth" | "flat" | an array, crease=...)`, which replaces the `smooth=` of the 47th. A lamp's colour takes what every colour in the SDK takes and is converted to linear light.

## Risks

- **Grain and crawl** are what a renderer that may not read earlier frames is worst at, and nobody has looked at this step in motion. So the shadow comparison is judged on moving pictures before anything is built on it.
- **`L3` could be slower for simple scenes**, above all on Apple. It is timed first with today's lighting, and it is a member beside the present one, not a replacement.
- **Defaults change how existing 3D videos look.** Intended, and stated in the landing's note: `look="soft"` and a stated lamp without shadow give today's picture.

## Decision log

- (2026-12-22, owner) Start now; film contrast by default with vivid and soft as options; maths clean on black.
- (2026-12-22, `C5`'s dispatcher) The look is constant over a scene. A look that moves inside a scene is a grade, which belongs to the compositing of Phase 2.
- (2026-12-22, `C5`'s dispatcher) Hardware ray query may come forward from Phase 2 for shadows on Vulkan, only if it beats a shadow map in the comparison.
- (2026-12-23, `3d-light`) Many kept maps join the shadow comparison; how much light arrives is averaged over the pixel; one film pair (1.2, 1.18) turned about middle grey; vivid stays at exposure 0.
- (2026-12-23, `3d-light`) Shadows by shared rays on the L4 and by kept maps on the Mac, against my own preference for one way on both: on the L4 maps cost up to ten times the rays, and the two pictures look the same at normal size.
- (2026-12-24, `3d-light`) Surfaces mirror light from all round by angle and roughness, and what bounces more than once between a rough surface's slopes is counted for every lamp. Found by C5-3d-content's comparison of 33 Khronos samples with three.js: glossy dark things lost their rim, rough coloured metal had the wrong hue. It changes today's pictures of metals, so it lands with the shadows' change of the epoch (`c5/surface-light`).
- (2026-12-24, `3d-light` with `C9`) What 3D light is exactly has a page of its own, `2026-12-24-3d-light-definition.md`, which the exact renderer draws. The matte part gets what the first bounce of the mirrored part leaves, under every light alike; the lamps' own Fresnel for it goes.
- (2026-12-24, `3d-light`) First rays asked at every other pixel: tried and dropped, no time saved (classroom 1.16 to 1.17 ms at 1080p, 3.32 to 3.22 at 4K).
- (2026-12-24, `3d-light`) A Rectangle lamp stays refused at the build until the lit view draws on Metal, because a package that builds must draw on both hosts.
- (2026-12-24, `3d-light`) The Mac asks rays too, in place of the kept maps decided a day before: timed there, the maps' own moving things cost more than all rays, and the sky needs rays anyway. This asks the root to let ray queries come forward on Metal as well.
- (2026-12-23, `3d-light`) The sky from key views of the still scene. Asking at fewer pixels each frame left streaks on flat walls and cost more; a grid in the world, the other candidate, was not needed.
- (2026-12-23, `3d-light`, C12-package-shaders, gpu-driven-rendering and C5-3d-content) A package's material returns less than `Scattering`: an opaque `Material`, from which the engine makes the `Scattering`. Its signature is in `N6`'s plan. It runs as a kernel of its own that writes one small record a surface, between the pass that finds the surfaces and the lighting, and only surfaces with such a material pay. Where the triangle's plane does not decide it, light and shadow may not rely on the engine's shading normal for them, since a package may bend it later.
- (2026-12-23, the same) A surface that cuts holes does it by a texture over its (u, v) and a threshold, which the engine samples: a shadow ray and the drawing of triangle numbers must know the hole inside their own kernels, where no package can be asked. Occlusion that an imported file brings darkens sky and fill alone, by the darker of it and the engine's own; to be looked at in pictures.
- (2026-12-23, `3d-light`) After this step local lamps come before reflections, water and kept light, because five of the seven new authors who used 3D missed shadows or lamps, and one more drew flat for want of them.
- (2026-12-23, `3d-light` and Palladion-advisor) The review's ten changes, each as the sections above now read.
- (2026-12-24, `3d-light`) After two reviews of the merged line: a surface that changes shape within the shutter must ask for its shadow from its own place at the ray's moment (it shaded itself); the filter of the sky's light never lends between a thing that moves and one that stands still. Both are properties to test, not only faults cured.
- (2026-12-24, `3d-light`) For the new design of the whole 3D picture (`2026-12-24-c12-3d-picture-design.md`): shares of a fixed size a surface whatever the number of lamps, kept to the pixel and multiplied onto light stored without shadow; layers answer along any ray.
- (2026-12-24, `3d-light`) The clean set has a fill from all round of 0.2 lux beside its three lamps. Without it, what faced away from all three was pure black and read as a hole. A fourth lamp from below was tried and left a dark band.
- (2026-12-24, `3d-light`) An automatic fill counts of a rectangle's light only what reaches the surfaces: near or among them its lumens over their area, far off a quarter of what a facing surface in their middle gets (as for a sun), and evenly from one to the other between one and two radii of their bounds. All its lumens were counted before, and small things under panels went pale. The bounds are stored beside the surfaces' colour and area.
- (2026-12-24, `3d-light`) A surface asks rays of its own only where less than half of its filter's window is open or too few neighbours lie on it. The rule before, that light through a slit always asks 64, is gone: over 24 frames of the classroom and the gearbox neither number moved by more than 0.002 on average (OKLab times 100), in a made-up scene of wires the difference went from 0.008 to 0.014, and a surface's own rays, with a better sharing of threads, take between an eighth and a third of the time.
- (2026-12-24, `3d-light`) Up to eight lamps in a view keep today's form. The form for many lamps (which remembers what may arrive, and picks among lamps) is for more than eight: with `hub_gear`'s eight suns it took half the time at four to six times the error, with 27 and 61 lamps it takes a third and a fifth of the time.
- (2026-12-24, `3d-light`) A preview on a Mac makes its key views at a quarter of the side (0.18 codes off on average against 0.11), which takes about an eighth of the time; finished videos keep the full side.
- (2026-12-24, `3d-light`) A kernel that only contains the code for glass pays for it in registers at every pixel, so glass and holes get passes of their own over the tiles whose rays can meet them.

## Outcomes & Retrospective

To be written when the parts have landed.
