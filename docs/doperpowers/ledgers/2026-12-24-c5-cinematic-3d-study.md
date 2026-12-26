# What cinematic 3D asks of the engine and of its authors

A study for `C5` and the 3D half of `C12` (study 12 of `docs/doperpowers/specs/2026-12-24-c12-3d-picture-design.md`), made on 2026-12-24 and 25. The owner had named four kinds of film that 3D is held up beside: Pixar interiors, stylized 3D, nature and effects, 3D explainers. The pattern is the 2D study, `2026-12-23-c2-cinematic-2d-study.md`.

**Status (2026-12-25):** complete: seven shots, two of them kept back as fresh tests. The owner judged the first shot on 2026-12-24: "This is a good sample of what we can make", and: "I don't want to overfit to a specific instance. What we make have to be able to express broad ranges of visualization, in finest quality." So the ranking counts over all shots and says where each thing is *not* missed.

## In short

1. **With the same models, motion and simulation given, the engine of the fiftieth landing draws all five shots so near their path-traced targets that they pass for the same film** at arm's length: a storm at sea, a girl who acts by candlelight, the inside of a clock, the Earth, a painted bay. The renderer is no longer the largest gap in any of them.
2. **What carried them there was brought from outside or painted by hand.** A character with an artist's rig, simulated water and cloth, grown hair, all of it handed over as arrays frame by frame; and inside shaders of the author's own: what brass mirrors, light under skin, lamps for one person only, the lens. An expert agent did that in 25 minutes to a first picture and 2 to 3 hours to the last, for each shot alone. An ordinary author doesn't get there.
3. **No ingredient leads in all shots.** What is seen first is each time the light or the surface that the shot is *about*: light through the crest of a wave, what polished metal mirrors, air round a planet, the colour chosen for shadow. The engine has to be wide before it is deep.
4. **Three things that everybody puts first came late:** light thrown back by a room, brush marks, soft scattering in skin. Where a lighter has placed the lamps by hand, bounced light changed the frame by 5 %. One of the two shots kept back says the opposite, on purpose: there it is 55 to 66 % of all light in the picture; in the other it is under 2 %.
5. **It is quick.** The painted bay's seven seconds are drawn in 1.3 s; the target took 17 to 26 s a frame.

## What was made

One film of about 40 s, "The clock that found the ships", 1920 x 1080 at 24 frames a second, and two more shots that are kept back as fresh tests (named to Palladion-advisor alone). Everything lies in `~/.local/share/palladion-cinematic-3d/` on the MacBook, the pairs of target and engine in `set/`; scripts and records are beside this page in `2026-12-24-cinematic-3d/`.

| Shot | Held up beside | What it tests | In the engine |
|---|---|---|---|
| 1. The storm, 8 s | nature and effects | a wave of 60 m, foam, spray, cloud, light through water | 3 stills, 2 s in motion |
| 2. The apprentice, 9 s | Pixar interiors | a face that acts; skin, eyes, hair, cloth, a candle | 3 stills, 2 s in motion |
| 3. Inside the clock, 7 s | photographed macro | polished metal, ruby, a short focus, timing | whole, on `main` and on `c5/clean-set` |
| 4. The Earth becomes a clock face, 9 s | explainers | real winds and clouds, 84,000 threads of light, one continuous change into a diagram with true numbers | whole, on `c5/copies` |
| 5. The painted landfall, 7 s | stylized 3D | colour chosen and not computed, 25,000 brush marks on surfaces, light that arrives by place | whole, on the fiftieth's line |

Each shot exists as the *target* (Blender's path tracer, everything from scripts); as *planned* and *today* (first emulated by the engine's rules, then drawn by the engine itself); and once without each ingredient, with the best stand-in that is left, so that nothing is flattered by a careless omission.

## What a viewer misses, over all shots

By eye, by each shot's maker and by me, on stills and on runs of consecutive frames of some 60 clips from which one ingredient was taken; the owner alone has judged at playing speed. A number is the place in that shot's own order (1 is seen first), a dash means it isn't missed there or isn't there, a dot that it wasn't tried. "Kept 1" and "Kept 2" are the shots kept back, without their names.

| Ingredient | Storm | Apprentice | Clock | Earth | Bay | Kept 1 | Kept 2 | Not missed in | Where the gap lies, and what closes it |
|---|:-:|:-:|:-:|:-:|:-:|:-:|:-:|---|---|
| **The surface's own answer to light:** what metal mirrors, light through water or a thin thing, a colour of its own for shadow | 1 | 6, 8 | 1 | – | 1 | 1, 3 | – | the Earth, kept 2 | renderer: mirrors that see their neighbours (two steps, then a fill, are enough), clear and thin solids, a surface's own formula with the lamps' shares in it |
| **The light the shot is about, placed where the maker wants it, and moving when its cause moves** (a glow behind the wave, a candle against a cold window, a large window for the metal, a sun beside the headland) | 1 | 3 | 3 | – | 2 | · | 2 | the Earth: its sun is where it is | authoring first; then the engine: lamps for named things only, a lamp's gloss apart, a sky that is seen but doesn't light, **a glowing surface that is itself the lamp** |
| **Acting and timing:** order, holds, pace, light that arrives by place | 7 | 1 | 5 | 5 | 3 | 2 | 4 | in stills never seen | authoring; an artist's rig; words for order, holds, pace |
| **The drawing of things:** foam, a designed wave, hair, cloth's folds, a painted forest, a fluid | 2, 3 | 2, 4 | – | – | 4 | · | 6 | clock, Earth: simple solids do | models, simulation, authoring. Seen before any fine light |
| **What explains:** words, numbers, lines, a thing cut open | – | – | – | 3 | – | 4 | 1 | the four that only show | there; cut solids: being built |
| **A camera with a reason** | 8 | · | 4 | · | · | · | · | – | authoring, in a sketch that draws in seconds |
| **Air:** haze, mist, smoke, sky round a planet, layers of distance | 5 | 5 | – | 1 | 6 | 8 | 5 | clock, kept 1 (nearly) | renderer: densities, and an author's own formula along a ray |
| **Things that move in thousands:** threads of wind, spray, sparks, birds, strokes | 6 | – | – | 2 | 5, 11 | – | 3 | clock, apprentice, kept 1 | renderer: done with copies; next a material that knows its copy |
| **The lens**, and the glow round bright things | 9 | 7 | 2 | – | – | 6 | 7 (glow) | bay, Earth, storm nearly | renderer: being built; glow: there with the finish |
| **One continuous change** instead of a cut | – | – | – | 4 | – | · | · | the others | an own material as a formula of place and time |
| **Motion blur** | 10 | – | 7 | 6 | – | · | · | bay (drawn on twos), apprentice | there; the comb on thin bright lines is mended for the 52nd (#1014) |
| **Fine grain of a surface:** small waves, brushing, dust, prints, bevels | 4 | 9 | 6 | – | – | 7 | – | Earth, bay; bevels nowhere missed at these distances | there |
| **Light scattered inside** skin and wax | – | 6 | – | – | – | – | – | wherever nobody is near a flame | renderer: a study has begun |
| **Light thrown back by the room** | – | 10 | last | – | – | 5 | last | six of seven; in kept 1 more than half of all light is this, and beside a fill fitted to the finished picture its lack is seen fifth | renderer: measured fill, then kept light |

**What motion changed against the stills.** Storm: without its small waves the water is oil, and the wave shrinks with it, since nothing tells its size. Clock: the brushed grain of the steel went from last to sixth, since the same arm and disc turn from bright to black while they move when they are clean mirrors. Bay: haze and forest rose, because the ship has to part from the land while both move; shade in shapes, loose edges and the birds stayed small. Earth: the quiet pale sun on the sea is missed only by who knows it; warm and cold threads for a leading storm not at all. Apprentice: without the cold window the picture loses half of its colour in the first glance; without wet eyes one looks twice. Bounce and bevels: nobody would find them, in motion either. Kept 1: timing went from fourth to second, since without it the main event happens behind something.

**How much of the picture changes** (share of the pixels more than 12 of 255 codes away; mean distance in OKLab x 100; 8 to 12 frames of each clip). It says how large a thing is, not how much it matters: her whole acting is 19 %, a wrong grade would be 100.

| Storm | Apprentice | Clock | Earth | Bay |
|---|---|---|---|---|
| light through the crest 27 %, 5.5 | cold window 25 %, 5.4 | camera 78 %, 19.7 | air 62 %, 8.4 | painter's filter for paint 67 %, 9.0 |
| small waves 23 %, 3.4 | textures 22 %, 2.5 | mirrored neighbours 74 %, 19.1 | order 33 %, 8.0 | shadow's own colour 54 %, 7.1 |
| foam 22 %, 3.9 | acting 19 %, 2.8 | large lamps 45 %, 6.4 | relief of the clouds 21 %, 2.3 | light that arrives by place 54 %, 5.6 |
| | hair 12 %, 2.3 | grain of the metal 42 %, 5.0 | one continuous change 18 %, 3.5 | forest 45 %, 5.1 |
| | scattering 11 %, 2.0 | timing 24 %, 4.4 | wind 16 %, 2.9 | marks 38 %, 3.7 |
| | focus 10 %, 1.8; cloth 10 %, 2.0 | blur 22 %, 3.5 | blur 16 %, 2.6 | haze 37 %, 3.2 |
| | thrown-back light 8 %, 1.6 | bevels 20 %, 2.9 | sun on the sea 8 %, 1.4 | shade in shapes 20 %, 1.8; water in strokes 18 %, 2.1 |
| | wet eyes 5 %, 1.3 | | words and numbers 1 %, 0.6 | edges 12 %, 1.6; birds and wind 12 %, 1.4 |
| *planned, emulated* 62 %, 8.4 | *planned* 41 %, 6.1 | *planned* 54 %, 5.4 | | *photo* 100 %, 18.1 |

Words and numbers change one pixel in a hundred and are third in their shot; her wet eyes one in twenty.

The same clip drawn again at half size differs by 5 % and 1.0: that is the measure's floor.

## What did not hold

- **"Global illumination makes it cinematic."** In five shots of five the light that a room throws back came last, once lamps stood where a lighter would put them and a fitted fill stood in. What does count is that dark places aren't black and have a colour. It matters where the world is pale and the lamp is one. Measured there: 55 to 66 % of all light arrives by bouncing, up to five times and more. A fill of one colour a frame, fitted to the finished picture and darkened by near surfaces (reach: a sixth of the room's width), takes away 70 % of the error and passes at the size of a thumbnail; large, every fold is outlined in the same grey and nothing is lit from a side. The fill that is wanted changes by a factor of two within the shot, so one number a scene is wrong somewhere.
- **"A painting is made of brush marks."** Shade with a colour of its own for each kind of thing came first, light that stands where the painter wants it second, marks after that. The same bay with marks and with shade as darker light is a brown render with a texture.
- **"Round lamps can stand for what glows."** Lamps that follow a glowing body of changing shape, matched to it in amount, pass where the body is small in the picture. Where it fills it, they fail at once: what lies right beside it goes black, a hard shadow appears that nothing explains, and the light no longer creeps from the body's edge over what it touches. The surface itself has to be the lamp. Beside that, one thing must be able to show one brightness and throw another (up to twelve times as much was wanted), as a film's lighter hides lamps behind a fire.
- **"Smoke needs its own shadow."** It needs to be lit by the fire, by distance and from behind; without its shadow on itself hardly a difference is seen.
- **"Skin needs scattering."** She reads as alive by her eyes, her timing and her hair. Without scattering the candle turns to plaster and her skin hardly changes; it shows where a hard shadow falls on her.
- **"One mirrored step is enough."** Inside a mechanism steel then mirrors black. Two, ended in a fill, are where the eye stops.
- **"More samples cure it."** The fault that cost the storm three hours looked like bad foam and was a grid with too few rows where the camera looks. No eye can tell the two apart; the engine should divide by the picture.
- **"Clean metal is the more beautiful metal."** Without brushing and dust the steel is a perfect mirror and mostly mirrors black. The grain carries the window's light over the face.
- **"A mesh faces the right way because it looks right."** Half of the closed meshes of one shot had shown their insides from the first picture on; path tracing hid it, a variant with an even fill showed it at once. The engine should say it: "this closed mesh faces inwards".
- **"A photographic model can be painted."** The galleon's ropes, furled sails and plank pictures had to go before she could be a painted ship.

## What the authors had to bring

| Thing | How it was come by | Time and tries |
|---|---|---|
| Ship, palms' bark, rocks | library (Poly Haven); braces, sails, men and light added in code | 5 min to choose, an hour to make it belong |
| The girl | a free film rig (Blender Studio's Rain): 2,166 bones, 529 drivers. No script could make her face | 45 min to learn the signs of its controls from picture sheets |
| Her acting | a table of keys, judged on consecutive frames: stillness, eyes, lips, brows, hand | 3 rounds; numbers alone read as fright |
| Hair, shirt | 30,000 strands by code; cloth simulated | 3 tries; 5 simulations of 11 min |
| Clock | code: outline with rounded edge, turned profile, ribbon along a curve; the escapement's geometry worked out on paper | 22 min to a first moving picture |
| Sea, foam, spray | a wave spectrum by code, foam where it folds, spray as a closed formula for 1.1 million drops | the shot's largest cost: the grid |
| Storm clouds and lightning | an image model: one plate, edited twice "one instant later" | one try each, 12 cents, the best value in the film |
| Earth | one real day of winds, clouds and temperatures from public archives | 40 min; choosing the day with a storm made the shot |
| Bay | code for land, village and forest; brushes and sky from an image model | 2 h 20 min in all |

Lessons that returned in several shots: plan camera, staging and timing in a sketch that draws in seconds, before any light; say the camera's pace as how fast the *picture* moves; light metal by placing what it mirrors; look at runs of consecutive frames, and at the same frame from two processes; a stand-in has to be measured or it flatters the target. Image models cost 43 cents over all shots; nothing was rented for the study. Its makers were agents of one model: 2 h 20 min (bay) to 8 hours (apprentice) by the clock for a target, in those two about half of it waiting for shared machines; 2 to 4 hours for the same shot in the engine.

## What stopped them in the engine

About 80 walls over the five shots, each with its exact message, minutes and owner, in `2026-12-24-cinematic-3d/notes/` (`engine`, `shot1-engine`, `shot2-engine`, `shot4-engine`, `shot5-engine`; words asked for: `missing-words`). By how many shots met them and what they cost:

| | Wall | Met in | Now |
|---|---|---|---|
| 1 | **Lamps:** none in `P`; each shines on everything, gloss and light together; none that shines all round | all | `P.Lamp(only=, exclude=, specular=)`, all-round lamps: named and being built, 51st and 52nd |
| 2 | **No lens, no light before the look, no depth for an effect:** focus, glow and air were made by hand | all | lens and finish: `C4`, `C12-lens-3d`; densities: with the 51st (`C12-densities`) |
| 3 | **Shapes that change by data:** sails, sea, sleeves, face, leaves. Two ways work and no page names them: a formula surface that reads a table (with true motion blur, 134 MB a frame), a mesh for each frame (61 MB). Skeletons and shape keys are refused by name | storm, apprentice, clock, bay | [shapes by samples](../specs/2026-12-25-shapes-by-samples.md), `P.Mesh.from_samples`: 23 MB a frame for the storm; to be built |
| 4 | **Metal, wet eyes and water mirror nothing near them** | clock, apprentice, storm, bay | mirrored rays: `3d-light` |
| 5 | **A material of one's own** couldn't sit on copies, had no opacity or holes, got no values from vertices, couldn't ask how much of a lamp arrives | bay, storm | **All of it is there on the head for the 52nd** (`c12/n6-light-at-place`), down to a brush mark that is lit as a whole at its own place: [the bay, the second time](#the-bay-the-second-time) |
| 6 | **No say over the white gloss** that every material carries: dark hair by a candle turns blond | apprentice, storm | `specular=`, then a hair surface |
| 7 | Small words: a font from a file, a line n pixels wide, `look=None`, exposure whose sign is guessed wrong | all | `C3-Manim-Advisor`, `C4` |

What needed no word: every solid of the clock; 84,000 lit threads by one table and fifteen lines; the air by 45 lines of shader; 311 lines of Slang for the whole painted look, right at the first package. The messages were praised more often than cursed; the best one named the line in which a vector of length 0 is normalized.

## The bay, the second time

![Frame 84. Left: the reference picture. Middle: the engine, every stroke lit by the scene's own lamp. Right: the same script with the lamp moved 240 m to the left](2026-12-24-cinematic-3d/bay-lit-at-place.jpg)

*Frame 84. Left the reference, in the middle the engine on the head for the 52nd, right the same script with the lamp moved 240 m to the left.*

2026-12-26. The first time (December 24) the engine got the bay's light and the colour of every stroke worked out beforehand, frame by frame, since a material couldn't ask for either. Now nothing is baked but the mirror's four pictures. A stroke is a copy of a card: its row says what it lies on and how thick its paint is, its material picks the colour, and it asks the scene's lamp once, at its own place on the cliff or the leaf. Two things follow:

- **It is nearer to the reference than before:** feathered strokes in the sky, leaves of the right green, a softer mirror. What is left is small: glints a little sharp, far palms that stand still.
- **The painting answers.** Move the lamp, and 15,000 strokes choose their colours anew, each as a whole, none flickering. That was the point of the exercise: a painted look that is a way of *drawing a scene*, not a picture of one moment.

What it asked of an author, and what became of it: [notes](2026-12-24-cinematic-3d/notes/shot5-placed.md). The build tried a stroke's material with zeros in place of its row (mended the same day); three sentences the guide now has; one limit: 19,000 soft strokes with the shutter's eight steps want 19 GB, more than an L4 gives a frame, so blur is held to four steps for now; and one thing missing from the engine altogether, which four of the wide set's twelve films had written by hand too: **strewing many things over a surface so that they stay on it when it bends** (`P.Rows.on(surface, count)`, agreed with `C3` and `C5-3d-content`, to be built).

## What it costs

Milliseconds of GPU a frame on an L4 at 1080p with blur unless said otherwise. **M**: measured by the lead named. **A**: what the design aims at. **S**: measured here on cards that others used at the same time, so upper bounds.

| | Now | Aim |
|---|---|---|
| A lit frame, one sun / three large lamps, shadows and sky | 8.1 / 18.4 at 1200 MHz (M, `3d-light`) | 3.3 / 5.0 (A) |
| A glow or haze over the whole picture | .03, .23 at eight moments (M, study 3) | |
| Finish: glow, grade, grain | .15 (M, `C4`) | .5 with bloom (A) |
| Lens over solids | 3.2 to 6.9, a first kernel that walks every pixel (M, `C12-lens-3d`) | 1 (A) |
| Mirrored neighbours, two to four steps with a fill | | not measured yet (`3d-light`) |
| Every light path followed, with samples shared between frames | 155: 46 min for a five-minute film (M, `C12-film-light`) | |
| **The bay in the engine**, job with encoding, L40S, shutter closed | 5.9 (S) | |
| **The bay, the second time**, L4, shutter closed: without strokes / with 19,000 soft strokes that work out their own colour and light | 14 / 54 (S) | |
| **The Earth**, one call a frame | under 1 s, 45 to 160 ms of it drawing, L40S (S) | |
| **The clock**, `main` / with soft shadows | 212 / 177 to 254 (S) | |
| **The apprentice**, 5 M triangles of hair and cloth | 600, L40S (S) | |
| **The storm**, 3.8 M triangles anew each frame | 6,300; 900 with one shutter step, L40S (S). Found since: the processor read whole tables to bound the shape, and eight copies didn't fit the card. A stand-in with 8.3 M triangles then takes 49 with the shutter open (`gpu-driven-rendering`, `c12/n4-dense-shapes`). The storm itself is drawn there with two moments in place of eight: in motion they can't be told apart. On an L4 with nothing beside it (M), 1080p: **253 for the large still, 194 a frame in the clip with the shutter open, 130 and 99 with one step**; of the 253 the lamps take 136, the sky's light 44, the sea's shape 27 | 30 (A) |
| The same five as targets in Cycles, L40S | 8,000 to 50,000 (S) | |

## What to build, in this order

1. **Lamps as a lighter uses them:** a list of what each reaches and of what stops it, its gloss apart, all-round lamps, a sky that is seen and doesn't light, and a glowing surface that is itself a lamp, with what it shows and what it throws apart.
2. **Mirrors with two steps and a fill,** the sky's picture in them; clear solids after that (the clock's rubies are what tells `planned` from its target at once).
3. **A material of the author's on copies, with opacity and the lamps' shares:** paint, leaves, snow, sparks, crowds, cells.
4. **Shapes by frame as a word,** then skins and shape keys. Everything that lives needs it. An author must be able to say whether a point is the same piece of the thing in the next frame (cloth, skin) or only a place in a grid that is laid anew (a sea divided by the picture); what lies between two samples differs.
5. **Light before the look, with depth:** lens, glow, an author's own air.
6. **Division by the picture** for any surface that is a formula or a height.
7. Hair, coat, scattering: for characters near a lamp.

**What the two shots kept back add:** coloured shadow from things that let light through, as part of the lamp's shadow and not as an effect; points as arrays over time with checks of their own (lengths kept, faces outwards, "here the body is outside its clothes"); exposure and a fill that are keyed over time (the eye opens by one to one and a half stops within a shot); a camera path that holds a chosen point at a chosen place of the picture; one file of named numbers on which simulation, men, lamps and camera hang; and, dearest for its size, **"this has no effect"** said aloud: a lamp outside its list, an attribute under a name that the renderer reads as its own, a missing folder. Each cost its maker a search that one line would have saved.

Outside the engine, and worth as much: a shelf of characters whose rigs an agent can drive, simulation as a step of the build (water, cloth, smoke), and a sketch mode in which camera and timing are found in seconds.
