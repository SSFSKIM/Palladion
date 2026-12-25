# What cinematic 3D asks of the engine and of its authors

A study for `C5` and the 3D half of `C12` (study 12 of `docs/doperpowers/specs/2026-12-24-c12-3d-picture-design.md`), made on 2026-12-24 and 25. The owner had named four kinds of film that 3D is held up beside: Pixar interiors, stylized 3D, nature and effects, 3D explainers. The pattern is the 2D study, `2026-12-23-c2-cinematic-2d-study.md`.

**Status:** the owner judged the first shot on 2026-12-24: "This is a good sample of what we can make", and: "I don't want to overfit to a specific instance. What we make have to be able to express broad ranges of visualization, in finest quality." So the ranking below counts over all shots and says where each thing is *not* missed. The other shots are with the owner.

## In short

1. **With the same models, motion and simulation given, the engine of the fiftieth landing draws all five shots so near their path-traced targets that they pass for the same film** at arm's length: a storm at sea, a girl who acts by candlelight, the inside of a clock, the Earth, a painted bay. The renderer is no longer the largest gap in any of them.
2. **What carried them there was brought from outside or painted by hand.** A character with an artist's rig, simulated water and cloth, grown hair, all of it handed over as arrays frame by frame; and inside shaders of the author's own: what brass mirrors, light under skin, lamps for one person only, the lens. An expert agent did that in 25 minutes to a first picture and 2 to 3 hours to the last, for each shot alone. An ordinary author doesn't get there.
3. **No ingredient leads in all shots.** What is seen first is each time the light or the surface that the shot is *about*: light through the crest of a wave, what polished metal mirrors, air round a planet, the colour chosen for shadow. The engine has to be wide before it is deep.
4. **Three things that everybody puts first came late:** light thrown back by a room, brush marks, soft scattering in skin. Where a lighter has placed the lamps by hand, bounced light changed the frame by 5 %. (One of the two shots kept back says the opposite, on purpose: a white room lives from it.)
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

By eye, by each shot's maker and by me, on stills and runs of consecutive frames; the owner alone has judged at playing speed. A number is the place in that shot's own order (1 is seen first), a dash means it isn't missed there or isn't there.

| Ingredient | Storm | Apprentice | Clock | Earth | Bay | Not missed in | Where the gap lies, and what closes it |
|---|:-:|:-:|:-:|:-:|:-:|---|---|
| **The light the shot is about, placed where the maker wants it** (a glow behind the wave, a candle and a cold window, a window for the metal, a sun beside the headland) | 1 | 3 | 3 | – | 2 | the Earth: its sun is where it is | authoring first; then the engine: lamps for named things only, a lamp's gloss apart, a sky that is seen but doesn't light |
| **The surface's own answer to light:** what metal mirrors, light through water, colour of its own for shadow | 1 | 6, 8 | 1, 4 | – | 1 | the Earth | renderer: mirrors that see their neighbours (two steps, then a fill, are enough), clear solids, a surface's own formula with the lamps' shares in it |
| **The drawing of things:** foam, a designed wave, hair, cloth's folds, a painted forest | 2, 3 | 2, 4 | – | – | 5, 8 | clock, Earth: simple solids do | models, simulation, authoring. Seen before any fine light |
| **Acting and timing** | 6 | 1 | (moving clip) | 5 | 4 | in stills never seen | authoring; an artist's rig; words for order, holds, pace |
| **Air:** haze, mist, sky round a planet, layers of distance | 4 | 5 | – | 1 | 7 | clock | renderer: densities, and an author's own formula along a ray |
| **Things that move in thousands:** threads of wind, spray, birds, strokes | 5 | – | – | 2 | 3, 5 | clock, apprentice | renderer: done with copies; next a material that knows its copy |
| **The lens:** focus, and a camera with a reason | 7 | 7 | 2 | – | – | bay, Earth, storm nearly | renderer (being built); authoring for the camera |
| **Words and numbers in the picture** | – | – | – | 3 | – | all others | there |
| **One continuous change** instead of a cut | – | – | – | 4 | (light by place, 4) | | an own material as a formula of place and time |
| **Motion blur** | 10 | – | (moving clip) | 6 | – | bay (drawn on twos), apprentice | there; thin bright lines still comb |
| **Light scattered inside** skin and wax | – | 6 | – | – | – | wherever nobody is near a flame | renderer: a study has begun |
| **Pictures on surfaces, bevels, dust** | – | 9 | last | – | – | nearly everywhere at these distances | there |
| **Light thrown back by the room** | – | 10 | last | – | – | all five; it leads in one shot kept back | renderer: measured fill, then kept light |

TO BE COMPLETED: the moving variants (area changed, order in motion), the two kept shots as a column without a name.

## What did not hold

- **"Global illumination makes it cinematic."** In five shots of five the light that a room throws back came last, once lamps stood where a lighter would put them and a fitted fill stood in. What does count is that dark places aren't black and have a colour. It matters where the world is pale and the lamp is one: a white room.
- **"A painting is made of brush marks."** Shade with a colour of its own for each kind of thing came first, light that stands where the painter wants it second, marks after that. The same bay with marks and with shade as darker light is a brown render with a texture.
- **"Skin needs scattering."** She reads as alive by her eyes, her timing and her hair. Without scattering the candle turns to plaster and her skin hardly changes; it shows where a hard shadow falls on her.
- **"One mirrored step is enough."** Inside a mechanism steel then mirrors black. Two, ended in a fill, are where the eye stops.
- **"More samples cure it."** The fault that cost the storm three hours looked like bad foam and was a grid with too few rows where the camera looks. No eye can tell the two apart; the engine should divide by the picture.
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

Lessons that returned in several shots: plan camera, staging and timing in a sketch that draws in seconds, before any light; say the camera's pace as how fast the *picture* moves; light metal by placing what it mirrors; look at runs of consecutive frames, and at the same frame from two processes; a stand-in has to be measured or it flatters the target. Image models cost 43 cents over all shots.

## What stopped them in the engine

About 80 walls over the five shots, each with its exact message, minutes and owner, in `2026-12-24-cinematic-3d/notes/` (`engine`, `shot1-engine`, `shot2-engine`, `shot4-engine`, `shot5-engine`; words asked for: `missing-words`). By how many shots met them and what they cost:

| | Wall | Met in | Now |
|---|---|---|---|
| 1 | **Lamps:** none in `P`; each shines on everything, gloss and light together; none that shines all round | all | `P.Lamp`, a lamp's list of things, its gloss as a word: being built |
| 2 | **No lens, no light before the look, no depth for an effect:** focus, glow and air were made by hand | all | lens and finish: `C4`, `C12-lens-3d`; densities: `C12-densities` |
| 3 | **Shapes that change by data:** sails, sea, sleeves, face, leaves. Two ways work and no page names them: a formula surface that reads a table (with true motion blur, 134 MB a frame), a mesh for each frame (61 MB). Skeletons and shape keys are refused by name | storm, apprentice, clock, bay | `C5-3d-content` |
| 4 | **Metal, wet eyes and water mirror nothing near them** | clock, apprentice, storm, bay | mirrored rays: `3d-light` |
| 5 | **A material of one's own** can't sit on copies, has no opacity or holes, gets no values from vertices, can't ask how much of a lamp arrives | bay, storm | `C12-package-shaders`, `C5-3d-content`, `3d-light`: agreed and begun |
| 6 | **No say over the white gloss** that every material carries: dark hair by a candle turns blond | apprentice, storm | `specular=`, then a hair surface |
| 7 | Small words: a font from a file, a line n pixels wide, `look=None`, exposure whose sign is guessed wrong | all | `C3-Manim-Advisor`, `C4` |

What needed no word: every solid of the clock; 84,000 lit threads by one table and fifteen lines; the air by 45 lines of shader; 311 lines of Slang for the whole painted look, right at the first package. The messages were praised more often than cursed; the best one named the line in which a vector of length 0 is normalized.

## What it costs

Milliseconds of GPU a frame on an L4 at 1080p with blur unless said otherwise. **M**: measured by the lead named. **A**: what the design aims at. **S**: measured here on cards that others used at the same time, so upper bounds.

| | Now | Aim |
|---|---|---|
| A lit frame, one sun / three large lamps, shadows and sky | 8.1 / 18.4 at 1200 MHz (M, `3d-light`) | 3.3 / 5.0 (A) |
| A glow or haze over the whole picture | .03, .23 at eight moments (M, study 3) | |
| Finish: glow, grade, grain | .15 (M, `C4`) | .5 with bloom (A) |
| Lens over solids | | 1 (A) |
| Every light path followed, with samples shared between frames | 155: 46 min for a five-minute film (M, `C12-film-light`) | |
| **The bay in the engine**, job with encoding, L40S, shutter closed | 5.9 (S) | |
| **The Earth**, one call a frame | under 1 s, 45 to 160 ms of it drawing, L40S (S) | |
| **The clock**, `main` / with soft shadows | 212 / 177 to 254 (S) | |
| **The apprentice**, 5 M triangles of hair and cloth | 600, L40S (S) | |
| **The storm**, 3.8 M triangles anew each frame | 6,300, of which the eight shutter steps nearly all; 900 with one, L40S (S) | |
| The same five as targets in Cycles, L40S | 8,000 to 50,000 (S) | |

## What to build, in this order

1. **Lamps as a lighter uses them:** a list of what each reaches, its gloss apart, all-round lamps, a sky that is seen and doesn't light.
2. **Mirrors with two steps and a fill,** the sky's picture in them; clear solids after that (the clock's rubies are what tells `planned` from its target at once).
3. **A material of the author's on copies, with opacity and the lamps' shares:** paint, leaves, snow, sparks, crowds, cells.
4. **Shapes by frame as a word,** 32 bits, then skins and shape keys. Everything that lives needs it.
5. **Light before the look, with depth:** lens, glow, an author's own air.
6. **Division by the picture** for any surface that is a formula or a height.
7. Hair, coat, scattering: for characters near a lamp.

Outside the engine, and worth as much: a shelf of characters whose rigs an agent can drive, simulation as a step of the build (water, cloth, smoke), and a sketch mode in which camera and timing are found in seconds.
