# Shot 5, landfall, in Palladion itself: what stops a painter, word by word

Engine: `c12/on-50th` 5eb2e90372, with `P.ShaderMaterial` (`ISurfaceMaterial`), `P.Copies` and `P.Rows.from_samples`. The scene is `src/shot5_engine.py`, the painter's formulas are `src/shot5_engine.slang`. All colours, light rules, mist, camera, sails and stroke places are the target's own (`shot5_paint.cpp`, `shot5_paint.py`), carried over formula by formula.

**Look at:** `clips/shot5-engine-e.mp4` (the nearest one), `frames/shot5_engine/target-beside-e.jpg` (target left, engine right, frames 0, 48, 80, 124), `frames/shot5_engine/versions-abcde-target-124.jpg` (a, b / c, d / e, target).

| Version | What it adds | Switches |
|---|---|---|
| a | the painter's colours; light by a surface's facing alone, no cast shadow; the mirror is the bay turned over | `BAKED=0` |
| b | cast shadow and openness, baked by my own rays, a number a vertex | `BAKED=1` |
| c | 25,000 brush strokes as triangles with the painter's material; rigging, birds, glints | `MARKS=1 WATER=0` |
| d | the water as strokes that look a little too high or too low into the mirror | `MARKS=1` |
| e | strokes of land, leaves, flowers and water as soft copies with dry edges; the dark of the near stones in the water | `MARKS=1 SOFT=1` |

All five are whole: 168 frames, 1920 x 1080, 24 a second.

**How near, by my eye.** At arm's length e and the target are the same picture, at every one of the four frames and in motion. Put close beside each other at full size, one sees which is which by the sky's and the ship's strokes (cut, not feathered). b against the target's own still without strokes (`no-marks`, frame 124) is practically the same picture.

## The walls

Minutes are read from the clock between the versions and rounded; they count what the way round cost me, thinking and writing included.

| # | What I wrote or wanted to say | What the engine or the guide answered | How I got past | Lost | Whose |
|---|---|---|---|---|---|
| 1 | "Copies of a stroke, a palm, a bush, each with my material", also with the material's number from the row | `error NOT_DRAWN_YET: Sphere (node 2) wears a package's shader below Copies (node 1), and only surfaces of the engine's own material can be copied yet (Leave it out. Lights of every kind are drawn, and surfaces of one colour or coloured by their own height, x or y.)` | The forest merged into three plain meshes (3,322 of 7,209 plants, those ever seen: 1.1 M triangles). The strokes, too, are plain triangles in c and d. For e, every stroke's colour is worked out beforehand by the target's own C++ for each of the 168 frames and goes in as samples; the copy wears the engine's own material | 25 | renderer. **The wall of the shot**: a stroke is a copy that knows its own place, facing, tone and light |
| 2 | "What my material paints has a soft edge", or at least holes | The guide says it beforehand ("It cannot cut holes, move the surface or let light through"). Faded: `SHADER_INVALID ... frame 30: a surface with a shader's material ("Own") lets light through there (its opacity is 0.5), and such a material is drawn on what is opaque alone yet: bring it in without a fade, by its size or its place`. It comes at that frame, not at the build | A stroke cut into lanes along its bristles, a quad for each lane: 340,000 triangles on the land, 239,000 in the sky. Dry ends are right, soft ones are not to be had | 15 | renderer |
| 3 | "This pixel of the water shows the bay a little higher up": a material, or an effect, that reads the scene at another place than its own | No word. A material reads its own mesh and pictures; an effect reads colour only, neither depth nor what a pixel is | The bay drawn by the engine from under the water, dark and lit, land and ship apart (four pictures, `BAKE=`), a depth picture traced by my own rays, and a march through both in the material (12 steps a pixel) | 25 | renderer. The dearest single thing to write. A mirror camera whose picture (colour and depth) a material may read would do |
| 4 | "How much of the lamp arrives here, before anything is thrown over it" | No word for a material; shadow is given only to the engine's own | A ray caster of my own over the whole bay (24 rays a vertex), one number a vertex, for the light at 3.5 s. What moves keeps the shadow of that moment | 15 | renderer; agreed as the coming record |
| 5 | "And these numbers of mine at each vertex" | `SURFACE_COLOR_INVALID: Mesh: vertex_colors= beside the material 'Own', which gives all of its look Fix: Have the shader do it ...`; through the core: `SHADER_INVALID: Surface (node 1): its material reads a colour or a value of each vertex, which no surface brings to it yet`. `kReadsColor` and `kReadsValue` stand in the published module and work nowhere | Four numbers, by `uv` and `uv2`, several packed into one: what is the same over a triangle arrives exact to the bit, so 24 bits fit. (Own fault on the way: `uint(v + 0.5)` above 2^23 rounds up to the next even number and turned "fully lit" into "dark": read it with `uint(v)`. 5 of the minutes) | 12 | renderer, SDK |
| 6 | "Soft strokes over one another" | Fine as drawn here. But a mistake of mine (strokes as large as the picture) showed the limit: `the unit of product 10: node 10 (engine.lit3d.materials), implementation 'lit.surfaces' cannot be sized: transparency list exceeded its walk limit; node 3 wears a shader, which only the frame loop draws`. The smallest scene (`layers.py`): at 1080p on the L40S **60 soft cards that fill the picture are drawn, 90 are refused**; at 1,000 the message is another (`view exceeds guarded pool addressing`) | Nothing needed: this picture has a few layers a pixel. A painting laid in many full coats would meet it, and at 4K, I suppose, at a quarter of the count | 10 | renderer. The message names a limit of 4,096 that 90 layers can't reach, and a node (3) that isn't the one |
| 7 | "This flower is painted over the leaf behind it", though the leaf's strokes, being flat cards, stand out in front | No order for things in the world but their distance | The flowers and their strokes are drawn 12 % closer along the eye's lines (scaled about the camera, frame by frame): same place in the picture, in front in depth. Likewise: ship strokes and house strokes cut where they would run past the outline; strokes on the water laid flat, one over the other by a hair | 25 | SDK: "belongs on this thing" for a stroke (a decal: drawn where the thing is seen, at its depth) |
| 8 | "The plants in front sway": a mesh whose points come from data | `Mesh.__init__() got an unexpected keyword argument 'points'` | A book of 84 poses, each shown in its turn (`node.visible = X.where(...)`). It passes, because the shot is drawn on twos. The far palms' sway (2 pixels) is left out | 8 | renderer, SDK (known) |
| 9 | "Exactly this colour": `emitting(c)`, unlit | A look is always laid over it, default lamps come unless there is one, exposure stands at its own value | `look="vivid"` undone by hand in the material (its inverse, ported from the engine's source); a sun of a thousandth of a lux; `scene.camera.node.exposure` | 10 | SDK: `look=None` for a scene whose colours are chosen, and "no lamps" |
| 10 | A sky: a big ball round everything with my material | Drawn as nothing, without a word: `P.Sphere` isn't seen from inside (`walls.py inside`, `inside-plain`) | A ball made as a mesh with `double_sided=True` | 3 | SDK, guide: one sentence, or a warning when the camera is inside |
| 11 | `P.Mesh(..., uvs2=)` | `Mesh.__init__() got an unexpected keyword argument 'uvs2'`, while a material may ask for `kReadsUv2` | `palladion.core.Surface(uvs2=)` | 3 | SDK |
| 12 | A camera at a free place with roll, a lamp, a picture as light | no word in `P` | `palladion.core`, as in shot 4 | 5 | SDK (known) |
| 13 | A constructor with assignments in a row | `SHADER_ADVICE ... comma operator used in expression (may be unintended)`, 17 lines at each build | read past it | 0 | noise |
| 14 | In a row's formula of `P.Copies`: a picture read at the row's place, a noise | neither; a formula has numbers, tables and the time | worked out outside, 168 samples a stroke | in 1 | renderer |

### On the target's side
- **The target's strokes on the ship lie beside her.** Of the strokes stored for the sails the nearest is .9 to 2.3 m from any sail and most are 5 m and more away; of 269 on the hull 49 find it. They were probably thrown in a process in which she stood at another frame. In the target she shows it little, since strokes are kept to pixels of their own kind; I threw them again by the same rule (`shot5_engine_data.py`).
- **The dark patch in the target's water, bottom left** (frames 0 to 80) is not a mirror image of the near stones: from under the water, what stands before the water's surface is their sunken part, which the mirrored camera looks at (rays against stones cut at the water hit none of the 1,828 strokes; against whole stones 121 at frame 0, and the target's patch is there). It does the picture good (it gives the corner weight), so e has it too, by rays at each pose. a to d show the mirror as it would be.
- The path tracer's light on a thin leaf is half the cosine (light and see-through mixed half and half): a factor .5 for leaves, found by comparison with `no-marks`.

## What went well
- **The material itself.** 311 lines of Slang, eight materials, the target's C++ brought over nearly line for line. Compiled and drew the right picture at the first package. Mist, shafts of light, haze and the turning of the day are computed at each pixel inside the material, and nobody needs to know that the engine has no word for them.
- **Trackers and tables as a material's numbers**: the day's clock, the ship's place as three rows of a matrix, the camera: one word each.
- **No crash, no hang, no lost frame** in some 2,500 frames drawn on a card that others held at 100 %.
- **Soft copies**: 14,000 cards with 24 pictures, a place, a turn and a colour for each frame, in 12 lines of script; order right wherever cards overlap; the open shutter blurs them rightly.
- **A package is drawn anywhere**: built without a card on one machine, drawn on another; and the software device drew the four pictures from under the water.

## What a viewer sees between e and the target, most seen first
1. **Strokes of sky, far hills, ship and houses are cut, not feathered** (wall 2): crisper, a little papery. In the target their ends fade out.
2. **Leaves in front a shade bluer and darker**: mean colour over them at frame 48 is 39, 95, 103 against 44, 102, 103. The left flower shows a whole petal that lies half behind a leaf in the target (7).
3. **Glints and the wake** are sharper and a little brighter; in the target they are half transparent.
4. **The crowns of the far palms stand still** (8).
5. **Strokes on the bark** are straight; in the target they bend round the trunk.
6. From a to b (cast shadow) 9 % of the pixels change by more than 20 of 255 at frame 124: shade below bushes and palms, the far end of the cliff, the trunk's rings. It gives depth to the land; without it the picture still holds. From b to c (strokes) the whole picture changes: it stops being a cut-out and becomes a painting. That is the order in which to build.

In motion: consecutive frames compared at 36 to 40, 60 to 63 and 96 to 99, and the difference from frame to frame measured over all 168: smooth, higher at every second frame as twos should be, no jump. Strokes stay where they are on the rock; those on the water change colour on twos, as in the target.

## Milliseconds a frame
L40S, 1080p, shutter closed (`--shutter-steps 1`, as the target has it), one `palladion master` over 168 frames with 10-bit HEVC; the job's own seconds divided by the frames, second run. **Other people's path tracers used the card**; the first column is as near to "alone" as I could get it.

| | card nearly free at the reading | card held at 100 % by others | package |
|---|---|---|---|
| a | 3.8 | | 174 MB |
| b | 3.7 | 5.2 | 174 MB |
| c | | 9.0 | 327 MB |
| d | | 9.0 to 10.3 | 359 MB |
| e | 5.9 | 11.5 to 14.6 | 332 MB |
| e at 3840 x 2160 | | 36.6 | |
| e with the default shutter of 180 degrees | | 43 | |

- The whole film of e as one command: 1.3 s with the daemon warm on the freer card, 2.3 to 3.6 s otherwise. The target takes 17 to 26 s **a frame** on the same card (its maker's figure).
- One frame by one call of `palladion frame`: .3 s, nearly all of it opening the package.
- e is cheaper than d: 14,000 soft copies cost less than the same strokes as some 400,000 triangles with a long material.
- Before drawing: Blender's export 81 s, light and meshes 11 to 50 s on 20 threads, colours of the soft strokes 2 to 46 s, a package 5 to 40 s (all by the machines' load).

## My time
| | after opening the guide (19:28:40Z) |
|---|---|
| first picture from the engine (the whole bay, right in colour) | 25 min |
| whole clips a and b | 31 min |
| first strokes (c) | 36 min |
| water as strokes (d) | 49 min |
| soft copies (e), first picture | 1 h 34 min |
| all five clips, first full set | 2 h 03 min |
| near stones in the water, flowers in front, limits measured, everything redrawn | 3 h 18 min |

Of the first 25 minutes about 10 went into the export from Blender, 5 into the guide, 10 into the material and the scene.

## What to build first, for shots like this
1. **A material on copies that can read its row** (1), with **an opacity** (2). Then c, d and e are one version, no colour is worked out beforehand, strokes answer to moving lamps, and all of the difference number 1 above is gone. The two belong together: either alone leaves the way round in place.
2. **What arrives of each lamp** (4). `shot5_engine.slang` is shaped for the coming record: `painterSun(P, N, arrives)` fills `arrives`, `facing`, `toLamp`; the switch is that one line. A painter needs the bare share, 0 to 1, before colour, with a soft edge of a size he chooses (here a ball of light of 7 m radius). The lamp isn't where the sun is drawn, and reaches behind nothing it shouldn't.
3. **A mirror's picture, with depth, for a material to read** (3): a camera turned over at a plane, read at any place.
4. **Numbers at each vertex** (5), by names of the author's. `kReadsColor` and `kReadsValue` are published already.
5. **A thing painted onto another**, at its depth (7).
6. Words: `look=None`, no lamps, `uvs2=`, a ball seen from inside (9 to 12).

## The smallest scenes
In `notes/engine-repro/shot5/`: `walls.py <case>` (copies, copies-row, clear, colours, colours-core, inside, inside-plain, uvs2, points, fade), `cards.py soft` (a stroke's picture as soft copies with a light of its own, 60 of them), `layers.py <count>` (6), `tangent.py` (what a constant attribute carries). Each is run as its first line says.

## How to run it
`s5eng_export.sh` (Blender, the bay as arrays; its folder `bay/` then goes to the building machine), `s5eng_data.sh` (light, meshes, strokes), `s5eng_bake.sh` (pictures from under the water, by the engine), `s5eng_soft.sh` (colours of the soft strokes), then `s5eng_clips.sh "e:MARKS=1 SOFT=1"` (package, 168 frames, clip) or `s5eng_build.sh` and `s5l40.sh <version> <frames>` for stills. `shot5_engine_time.sh <version>` on the card's machine gives the milliseconds.

## Since then (2026-12-25)
- **Light worked out beforehand is no longer needed for the land.** `3d-light` and `C12-package-shaders` drew this bay with live cast shadow by a lamp that the painter's material names (#1000, for the 51st): every leaf, mast and bush casts, moving ones too. Beside the exact picture I can't tell the sides apart, in whole frames, crops of the land and nine frames in a row. What is left of the prepared light is one wish: ask it at the middle of a brush mark, not at the pixel, so that a mark is lit as a whole; for the 52nd.
- **A dark broken line along the headland's outline is this script's fault,** in `thing()` of `shot5_engine.slang`: `if (dot(N, E) < 0.0) N = -N;`. At an outline a mesh's smoothed normal leans a little past the viewer; turned right round it faces away from the sun. `N = normalize(N - E * dot(N, E))` lays it along the view instead; `3d-light` tried it on frame 124 and the line is gone. Not yet looked at on the leaves in front. The file here is the one that drew the clips.
- **Before it is drawn on the 51st:** a picture on a surface then lies upright, so the sky's plate, the hull's planks and the sails' baked light need `1 - v`.
