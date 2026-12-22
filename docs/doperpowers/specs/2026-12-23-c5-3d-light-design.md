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
- [ ] `L3`'s two numbers: the classroom at 4K with one lamp and with ten, today's form against the new one, no shadows. They come before `L3`'s form is fixed.
- [ ] Architectural review, once.

## Acceptance

1. **The four scenes are drawn by the engine.** The classroom, the ripple, the diorama and the gearbox are scenes under `examples/`, written on the SDK, and `palladion master` draws them moving, at 1080p60 and 4K60 with the default motion blur. Beside `png/first-step.png` an agent and then the owner accept them. Where the middle column was made with something this step does not have (its shadows and occlusion are path-traced), the picture may differ and must not look worse at normal size.
2. **It holds still, and it blurs together.** No frame reads another frame, so nothing hides grain. On a slow camera move and on a slow lamp move through each scene, matte surfaces do not shimmer, shadow edges do not crawl or step, and occlusion does not pop when a blocker leaves the picture; a still shot repeats its bytes. Stated as a number per scene (the change between neighbouring frames beyond what the motion explains) and looked at in motion. The shadow of a thing that moves within the shutter is blurred as the thing is: against 64 moments of the shutter, a spinning part's shadow on a still floor shows no double edge.
3. **Looks are a choice.** `film`, `vivid` and `soft` are named looks of a video, `film` by default; one command draws the same scene in another. Flat 2D colours are the same bytes in all three.
4. **A 3D scene with no lamps is lit well.** It gets the clean set of panel B in `strips/c-maths.png`: lit, on black, with no floor, no staging and no glow. A surface given by a formula and no colour is coloured by its height. An author who states a lamp or a colour gets what they state.
5. **Speed in finished files**, on the L4 with motion blur at its default. The classroom under one sun reaches at least 300 frames a second at 1080p and 75 at 4K; under three large lamps at least 200 and 50. These come from the estimate the owner approved (a five-minute 1080p60 video in about a minute) and are reported beside the measured time of each part. A scene that uses nothing of this step is no slower than before it. A 2D scene pays nothing. A row that misses is explained, not gated (`P1-D8`).
6. **On the Mac.** The same scenes come out of the M2 Pro and look the same at normal size; the two GPUs may use different means. How far apart they are is stated per scene as a mean and a worst distance in OKLab, because an author reviews on the Mac what the L4 finishes. The time of a finished frame and of a quick look there is measured and stated; the preview target of `docs/doperpowers/specs/2026-12-22-edit-preview-design.md` (0.1 s from an edit to a picture) is held for the ripple and the gearbox, and reported for the other two.
7. **Same results.** A frame is the same bytes on one host whatever draws beside it, on however many workers, and whether a shadow, a sky or a fill was read from what was kept or made afresh.
8. **By name.** A lamp, a material or a combination outside this step is refused at build by name, never drawn otherwise.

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

- **What the study showed about which parts belong together.** A shadow alone gives flat grey patches, because the light under it has no shape. Occlusion alone gives a grey clay model. Sky and occlusion indoors without a fill give a black room, the largest error of all. Large lamps, smooth normals and something to reflect only pay together. The maths scene gains nothing visible from occlusion, bounced light or reflections.
- Apple: compute without rays takes about 3.7 times the L4's time. Rays are out of reach there per frame: an estimate gives 25 to 50 ms for one a pixel at 1080p.
- A finished 3D frame is two views of four samples by default (the owner's ruling on motion blur), a quarter of a frame apart. Between them the blur node looks a pixel's surface up along its motion, and where a tile holds still it takes the first view's pixel. Without care every cost above is paid twice, and a shadow sweeping over a still floor would come out sharp, and early, under a blurred thing.

## Design

### Binding

- **`[binding — one material, both stages]`** What a surface does with light is one function of a surface-point record with its footprint passed in, called from compute (root `C5`, `C12`'s `B14`). This step's shading is its first real caller, and whatever draws transparent layers calls the same function. A second copy of the shading would be what Phase 2's path tracer has to replace.
- **`[binding — a frame is a pure function of its time]`** Nothing reads an earlier or a later frame. What is made once for a shot (the shadow map of what stands still, a fill's colour, a blurred sky) is a product under a key of its inputs, and dropping it changes no byte (root `I3`, `C12`'s `NX6`).
- **`[binding — how much light arrives is kept apart from the light]`** What each lamp would give without a blocker, and how much of it arrives, stay two values until the pixel's picture is formed. A shadow does not move with the surface it lies on, so it cannot be carried along with that surface's finished colour. Where a caster, a lamp or the receiver changes within the shutter, how much arrives is asked at several moments of it (a ray does this by itself; a shadow map needs one a moment, for the movers alone). The frame's description bounds where that can be, and everywhere else one answer serves the whole frame. For motion blur a pixel is still only when its surface, its lamps, its material and what can shade it all are. A filter against grain works on how much arrives, surface by surface, never on the finished picture, so ink over 3D keeps its exact rule (`C12`'s item 6a).
- **`[binding — lamps have units and shapes]`** A sun has an angle, a lamp a size and a power, a sky a direction, all in the physical units of root `I4`, so that Phase 2's path tracer lights the same package. A fill is an artist's light: a colour stated per scene, darkened by occlusion. It is a node of its own and never disguised as a physical lamp, because a path tracer leaves it out where it computes bounced light itself.
- **`[binding — looks]`** The look is part of the package, by name, constant over a scene, and in the render key. `film` is the engine's AgX with a contrast and a saturation after its curve; the study used powers of 1.12 to 1.25 and saturations of 1.15 to 1.30, and one pair is chosen for all scenes. `soft` is AgX as it is today. `vivid` keeps a surface's own colour (the study used Khronos PBR Neutral, exposure lowered so that middle grey agrees). The three agree on middle grey, so changing the look does not ask for a new exposure. A look applies to scene light only: display-referred ink bypasses it as it bypasses AgX.
- **`[binding — what casts]`** Opaque and translucent scene-referred surfaces cast. A translucent one lets through what its alpha lets through, multiplied over the layers, so the order never matters. Ink (display-referred content: axes, grids, labels, cards of text) neither casts nor receives, by default. Casting is stated per surface and per lamp.

### Advisory: the shape of the work

**Shade once a surface in a pixel, after the drawing.** The drawing pass would write only depth, the draw and the triangle at each sample. A compute kernel would then fetch the triangle, find the surface point, and shade each distinct surface of the pixel once, for all the samples it covers. Why, against keeping it in the fragment stage:

- A fragment stage shades once per triangle a pixel, with helper lanes, and once more for each surface that is later covered. That is free with one lamp; with shadow, occlusion and three large lamps the shading is ten times today's.
- Occlusion needs the finished depth picture, so shading has to come after it, or the depth has to be drawn first and the geometry processed twice.
- Rays are asked in compute (`C12` 4.13), and `B14`'s compute form of a material is then the main path, not a second one.
- Targets shrink from 16 bytes a sample to 12 or fewer, and motion blur's resolve, which is limited by memory traffic, reads half of what it reads now.

*A surface in a pixel* is at first a triangle, shaded once at the pixel's centre. That is today's rule, so with one lamp the first member draws today's picture, which is how it is proved. A mesh with triangles near a pixel's size gains nothing that way but what is covered later, so the second member joins triangles of one draw whose normals and positions agree inside the pixel; a crease or a jump in depth makes two. A draw alone is too coarse (a cube has six normals).

*How it goes in* (gpu-driven-rendering). The number of the draw and of the triangle share one 32-bit word, with the split chosen per frame and a second word where they do not fit: 4 bytes a sample for the colour targets instead of 12. The vertex shader pulls its vertices, so the triangle's number is a flat value and needs no device capability. A shading pass writes the opaque view in today's stored form (one value a pixel, four where the samples differ), and the kernels that fold the lists end on that instead of on the raster, so the material code is in one place. The tile lists carry over: under a fixed camera only the tiles a frame needs are shaded, where the raster shades the whole box today. A fetch is three indices, three vertices and the draw's record. The kernel needs every mesh's address in a table filled at recording; `N4`'s resident store pins the set there (palladion-e4).

The shading is a function that a kernel calls (a surface in, light out), not a pass, because motion blur's resolve and the few tiles that shade a second layer call it too.

What could speak against all this is the triangle fetch on very dense meshes, and Apple's tile memory. A view with one lamp and nothing else of this step may keep today's member if it is the faster one there; the chooser picks per view.

**Light once for both views of a blurred frame.** The two views are 1/240 s apart at 60 pictures a second, and unblocked light hardly changes at a surface point in that time. The blur node already knows where a point lies in the other view, so the second view can read the first one's shading there and shade only what the first did not see, edge pixels (which hold several surfaces already averaged), and places whose four neighbours are not the same surface. The first view is then shaded whole, which turns round the order the node draws in today. The matte part is safe to share; highlights and later reflections depend on the view, and a picture of moving metal decides whether they are shaded twice. In the classroom 7 to 11% of the picture lies in tiles that need a search, so most of the second view should be readable; count it before building on it.

**Three ways to a soft shadow, to be drawn and timed before one is chosen**, on the L4, in the finished moving picture: a shadow map of what stands still kept for the shot, joined with a small one a frame for what moves, and a filter whose width grows with the distance to the blocker; one ray a pixel over the lamp's disc and a filter guided by the blocker's distance; four rays and a small filter. Apple needs the first in any case. If it also wins on the L4 there is one mechanism, and hardware ray query stays with Phase 2. Rays win where a map shows a gap under feet or steps at grazing light. With motion blur each ray also takes its own moment of the shutter, which is what a moving thing's shadow needs. A map on both machines has one more thing for it: the author sees on the Mac what the L4 will finish.

**Large lamps** by linearly transformed cosines, unshadowed and exact, times a shadow ratio found separately, so that noise enters only where a shadow edge is.

**Occlusion** from the depth picture (GTAO) on both machines first. Its known faults are the pop at the picture's edge (draw a margin round the picture, or fade there) and halos round thin things. Two rays against the scene have neither and cost three times as much on the L4.

**The fill's colour**: what an author states; else the average of a small picture of the scene lit once, made at build or once per shot, so that nobody has to guess it. The study's good result used the right average.

**Glass is shaded where its layers are folded.** A translucent fragment is shaded where it is drawn today. `cube_shell` at 4K shades some 10 million of them a frame against 8.3 million pixels, so at ten times the shading glass would cost more than everything opaque. A link that keeps the draw, the triangle and the depth instead of a colour and its slopes is 12 to 16 bytes instead of 32, and writing links is what the drawing of glass waits for (4.1 ms a frame there, 0.74 without them). The fold then shades a layer from the same function. It comes as `L3`'s second member. Until it lands, a translucent fragment shades where it is drawn, with shadowed lamps. Water and glass that reflect and tint, a later step, need this form: only the layers near the eye deserve the dear shading.

**Acceleration structures**, if rays are chosen: products of the frame graph like any other, built once for what stands still and every frame for what deforms, in a new device capability of `cpp/gpu/` that Phase 2 takes over.

## Parts, and who starts on what

Each part lands on its own. The first two touch none of the others' files.

| Part | What | Owner | Waits for |
|---|---|---|---|
| `L1` Looks | the three looks through the view transform, the schema field, the SDK's and the command's option | `3d-light` | — |
| `L2` Surfaces | normals and a colour per corner through `Surface`; colour by value (height, or a formula) with a few named palettes; the default colour of a formula's surface | `3d-light` | — |
| `L3` Shading after the drawing | the member described above, first drawing today's lighting: same picture, timed at one lamp and at ten on the classroom and on a mesh with several triangles a pixel, on both GPUs; then glass at the fold | gpu-driven-rendering, after its glass products for motion blur | its two numbers |
| `L4` Shadow, occlusion, sky, fill | the sun's shadow chosen by the comparison above; the default lights of a scene that states none | `3d-light` | the comparison runs at once beside today's renderer; the code waits for `L3`'s first member |
| `L5` Large lamps | lamps with a size, their shadows | `3d-light` | `L4` |
| `L6` The four scenes | written for the SDK from the study's sources; they follow the parts as they land and are the pictures every part is judged by | `3d-light` | — |

After this step, in the study's order: reflections by ray, water and glass, light kept for a room; then textures, depth of field, haze and shafts when a scene asks for them. Each gets a design of its own; none is promised here.

## Contracts this touches

- **Schema 41**, one change if it can be: new lamp kinds and their members, what casts, the sky and the fill, the look, a mesh's colours. Its shape goes to the ledger of Phase 1's interfaces (palladion-architecture-design) when it settles, and in through the schema owner (palladion-e4), after `P`'s schema 40. What needs no schema change (normals of a mesh, which the form already carries) does not wait for it.
- **`NX6`.** The view's products keep their form: overlay ink, coverage, scene light, edges, entity, depth. `L3` changes who writes them. Occlusion and motion blur read depth and, new, a normal.
- **Motion blur** (`engine.view_blur`, incremental-animation): its resolve calls the shading; "still" takes lamps, materials and casters into account; the first view's shading, and how much light arrives, are products it may read.
- **Root.** `I4`'s Tier 1 becomes a drawing of what is visible with the shading in compute, translucent layers following at the fold. `I6` and the Tier 1.5 bullet: hardware ray query may come forward from Phase 2 for shadows on Vulkan alone; the check of Metal's, the wavefront form and the rule on acceleration structures stay as written.
- **Look.** Baked light (`fill` from a small picture), a film of shots (each shot states its look; a film gives the default), and cached frames all carry it in their keys.
- **Names** an author writes go past C3-Manim-Advisor before they land. The Manim-named 3D classes stay where they are: they wait for `C12` by the owner's ruling, and they take this step's defaults when they come.

## Risks

- **Grain and crawl** are what a renderer that may not read earlier frames is worst at, and nobody has looked at this step in motion. So the shadow comparison is judged on moving pictures before anything is built on it.
- **`L3` could be slower for simple scenes**, above all on Apple. It is timed first with today's lighting, and it is a member beside the present one, not a replacement.
- **Defaults change how existing 3D videos look.** Intended, and stated in the landing's note: `look="soft"` and a stated lamp without shadow give today's picture.

## Decision log

- (2026-12-22, owner) Start now; film contrast by default with vivid and soft as options; maths clean on black.
- (2026-12-22, `C5`'s dispatcher) The look is constant over a scene. A look that moves inside a scene is a grade, which belongs to the compositing of Phase 2.
- (2026-12-22, `C5`'s dispatcher) Hardware ray query may come forward from Phase 2 for shadows on Vulkan, only if it beats a shadow map in the comparison.

## Outcomes & Retrospective

To be written when the parts have landed.
