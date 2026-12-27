# What science animation asks of the engine and of its authors

A study for Phase 1 (`docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`), made on 2026-12-24 and 25 after the owner named what science films are held up beside: crowded living molecules (Drew Berry, WEHI), clear moving diagrams of fields and waves (Veritasium, 3Blue1Brown's physics), feature-film space (Cosmos, Interstellar). It does for science what [the study of 2D](2026-12-23-c2-cinematic-2d-study.md) did for illustration.

**Status:** the owner judged the four shots on 2026-12-25: they stand, as samples and not as an aim, and architecture matters more (last section). So the section on structure is the one to build from, and the shots are what it was tried on.

## In short

1. **Structure first.** Six general forms carry nearly all that science films show: rows, fields, a function along a ray, a picture as a value, a derived step, and how a thing is seen as numbers. The last three were in pieces. The dearest gap was a picture of a space, taken with a camera at a moment, that can stand wherever an image can. All five caps found have a place in the specs since 2026-12-25.
2. **The owner's three kinds are 23% of what science films show.** What they leave out is mostly staging: names on parts, a picture put together as it is told, one part lit and the rest dimmed, things cut open, maps, footage.
3. **What a viewer misses first is what the picture says:** the words, enough of the thing, and one visible thing that turns into another. Then whether the material is true, then where to look. The finer points of rendering come last, and all of them gone at once (the engine of the 48th landing) cost three of the four shots 3.5 to 5.5 of 10, less than a missing change or missing words. In the star they come first: there light and dust are what the picture says.
4. **An author comes near two of the four shots this week with words alone,** a third with a shader of their own. Out of reach is torn, moving gas. Both of our flat stand-ins for "today" undersold the engine.
5. **Eight moments drawn by lot in the engine all teach what they should,** by authors who had only its guide, in 20 to 45 minutes each. What they missed was matter inside bodies and one rule said once for many things, and hardly ever a lamp or a look.
6. **It is affordable.** Each thing that is lacking costs 0.2 to 8 ms of an L4 at 1080p, timed by itself; gas is the dearest.
7. **Nothing was painted by an image model.** Measured data that is free to take and a few simulations of minutes brought what code can't.
8. **A careful fake is believed.** Nobody watching tells an invented spectrum from the Sun's, so the record of what is claimed is the only guard. It has a page of its own now.

## What was made

One silent film of 58 seconds, "Where the iron in your blood comes from", at 1920 x 1080 and 24 frames a second. Everything is in `~/.local/share/palladion-science-animation/` on the MacBook; no picture is in the repository.

| Shot | What it shows | What it tests |
|---|---|---|
| 1. The star gives it up, 11 s | a white dwarf that takes gas from a giant, the explosion, a flight into its threads down to grains of metal | feature-film space: gas, dust, light above white, scale |
| 2. How we know, 17 s | sunlight goes through iron atoms; one colour dies; the dark line in the measured spectrum matches the lamp's | a moving diagram: waves, data, words, one argument |
| 3. What it does here, 14 s | 100,000 filings answer a magnet, become the Earth's field, and the Sun's wind bends it | law in motion; one thing turned into another |
| 4. In your blood, 16 s | through a crowd of 7,700 molecules to one, whose four irons take up oxygen and redden | crowded living molecules |

Each shot exists as the *reference sample*, as *planned* (what two to four weeks of the running work bring), as *today* (the engine of the 48th landing), and once without each ingredient: 45 further clips. All of these were drawn by programs of our own, in Python and on the GPU, not by the engine.

**What "today" can do was checked in the engine itself.** Authors who knew nothing of the study drew moments of shots 2, 3 and 4 through the SDK.

- *The engine of the 48th* does far more than the flat stand-ins the study began with: a page of 22,277 measured colours in one picture, 357,585 balls lit in the script, 100,000 filings with their shadows. What it lacked: lamps' shadows, blur by a lens, light above white, anything of gas. The *today* clips were drawn anew after that.
- *This week's engine* (the fiftieth's line with copies, lamps, bloom) reaches the end of shot 3 and the crowd of shot 4 with words alone, near enough that a viewer would take them for the sample; 0.4 to 0.8 s a frame on an L4 that others were using. With 32 to 72 lines of shader the rest of the two comes close.
- *Shot 2* stood within 3 of 255 of the sample in two stretches, but by 424 lines of shader that leave everything of the engine behind but text, clock and camera. That is what [a shader that draws in space](../specs/2026-12-25-shader-in-space.md) was written from. Two landings later the whole shot took 167, on things in the scene (below).
- *Shot 1* was never drawn in the engine. Its *today* puts down only marks that the 48th has, up to 30,000 a frame, and may flatter it.

## The structure, not the shots

The owner took the four shots as samples and named architecture as what can matter more (last section). So the plans were read once more, by me and by a fresh reader set against my list: which general forms carry what science films show, and where does the structure itself cap them?

**Six forms carry nearly all of the census.** Three stand: *rows* (things with identity), *fields* (numbers over space and time), *a function along a ray* (whatever has no kind of its own). Three were in pieces: *a picture as a value*, *a derived step*, and *how a thing is seen, as numbers* (lit or shown, bright, grey, its share of the shutter).

**Where they capped, dearest to change first.** Judgement, not measurement. The schema's owner placed all five the same day.

| | Cap | What it closed off | What it is now |
|---|---|---|---|
| 1 | A picture of a space was three partial forms: a second camera on this scene, another shot's frames as footage, a kept group | An earlier picture that comes back (16% of moments), pictures inside pictures (12%), cases side by side (11%), a dive through scales | [A view](../specs/2026-12-25-views.md): a set of things, a camera, a moment, asked as a function wherever a picture can stand; views in views; a `Space` that the main picture doesn't draw |
| 2 | Lit or shown was a constant kind | The strongest moments of all (next section): a lit thing that becomes a mark. Rows kept its place, its colour jumped | A share from 0 to 1, animated (root `I4`, "from lit to shown") |
| 3 | Data made from data was promised in three places | A density from a crowd, a histogram from falling balls, a field from moving charges, smoke that dims its own light, a field line that follows a live value | [One maker](../specs/2026-12-25-data-from-data.md), an author's shader or one of a few of the engine's own; its result lies where data already lies |
| 4 | What shines lights nothing matte | Embers, glowing lines, explosions that belong to their surroundings | What gives light as light lights its surroundings through the light kept in the scene; what is shown as written doesn't. With `3d-light` |
| 5 | A mesh that changes has a record beside the table | One set of things that goes from solid to points to lines | [Shapes by samples](../specs/2026-12-25-shapes-by-samples.md) stay a record of their own, since millions of points go from disk to card as they lie; their posed points can be read as rows |

**Still asked of a view:** the same things *with one value different*. Of cases side by side many are one machine, orbit or population at another setting, and a view is already the scene worked out once more at its own moment.

**A reader for one form and not for another:** another moment (a field's leaf takes one, a table's doesn't, so no trail and no comet's tail from one table); uneven moments; the lens over solids; one scale from value to colour, shared by surface, copies, chart and legend; a 3D group that fades as one picture. The first is with `C5-3d-content`, the last two with `C3` and the 3D builders.

**What I had thought missing and isn't:** identity across kinds of drawing (rows carry it, but for caps 2 and 5), a recipe for computed data (`@P.cached` keeps it), a state of standing back (settled, not built), a shutter and a time for each thing.

## Eight moments drawn by lot

The structure above was read from plans. To test it, eight moments were drawn by lot from four kinds that the shots don't hold: something opened, a diagram put together as it is told, cases side by side, two views tied to one value. Four authors made two each in the engine (the 51st landing with the finish's words), with the guide and nothing else, on the evening of 2026-12-25. Films, scenes and notes are in the study's folder under `lot/`.

**All eight teach what they should,** 12 to 15 seconds each, made in 38 to 88 minutes for two. The thread that ran the trial gives the pictures 6.5 to 8 of 10; I agree from sheets and frames. The best is a square of 81 small double pendulums that split until they are a picture of all of them, with two taken out that part: 101 lines of shader. The strips under a curve needed neither shader nor 3D. "Hardly anybody missed looks or lamps. They missed matter, and relations between things."

| What an author wanted to say | Authors, moments | Did instead | Where it stands |
|---|---|---|---|
| *This is full of liquid, warm here and cold there; this is rock in layers; there is a path of light inside* | 4, 5 | 12,919 balls, two tinted sheets, flat lines laid over a brain, a shader for the whole frame | [inside a body](../specs/2026-12-25-inside-a-body.md), form 1 below |
| *All of this bends together* | 1, 1 | one displacement written into each of 16 sheets, the land, the trees, the houses, the labels | form 2 |
| *The same rule moves the picture and the thing taken out of it* | 4, 4 | said twice, in Python and in Slang or numpy; the largest work of the trial | form 3 |
| *Light runs along it; it leaves its way behind it, fading; lines grow out of the tip* | 3, 5 | second wires, 18 short curves a trail, curves of time | [lines in space](2026-12-25-3d-picture-study-lines.md), whose points have colour, light and share; a round tube tells its material no place along itself: asked of `C5-3d-content` |
| *This picture, made by my rule, is a thing on the stage* | 3, 3 | an effect on the whole frame, with marks let through by their brightness | a shader as a paint, built the same day (`C3-maps`), for flat shapes |
| *Many, each fading or shining by itself; many small drawings* | 4, 4 | shrinking in place of fading, shaders, loops of polygons | materials and opacity by row (`C5-3d-content`), drawings in rows (`C3`), both being built; a glow by row: asked of `C12-densities` |
| *Cut it open* | 3, 3 | everything built as already cut, or a shader | [solids cut open](../specs/2026-12-24-solids-cut-open.md), being built |
| *They push each other, are drawn to it, hang from it* | 2, 3 | 25 to 91 lines of numpy | rows from samples took them at the first try; the solver is `P3`'s |

**Three forms that were on no page.** The schema's owner gave each a place the same day.

1. **What a body is made of, by the place in it:** [inside a body](../specs/2026-12-25-inside-a-body.md). A solid here is a skin. A cut face had one colour, light inside a thing took its numbers from the skin where it came in, a clear solid was to have one colour, and what is marched was bounded by a box and never by a mesh: four partial answers, each being built. Now a body names its inside, a function of the place in it at rest and of time, and all four ask that. How deep a place lies in a body can be asked too, and a liquid's level is a cutter that stands in the scene.
2. **A bending said once, over everything below a group:** [bending](../specs/2026-12-25-bending.md). A group's transform is affine. A map that acts after whatever posed the thing bends surfaces and lines, and what stands on them rides along: a coast with its town, a beating heart with its vessels and names, a membrane that closes.
3. **One rule, read by formulas and by shaders:** ["A rule said once"](../specs/2026-12-25-data-from-data.md#a-rule-said-once). A shader's field may be a formula of the shader's own arguments. That a flat drawing or a label may read what a shader makes comes when a film needs it.

**What the trial corrects on this page.** The census table below said of diagrams put together and of two views on one value that the engine lacks nothing. That holds for flat drawings. In space, or where one of the views is a picture by rule, all of the above was missing.

**The second form was tried once it was built** (2026-12-26, `c5/bends`): the author's own plate with the bend said once over the group, in place of the sixteen formulas. In five stills and four frames in a row nobody would tell the two apart. Copies refused tables then, and compiling took 15 s; both are mended.

**What stills hide.** In a film with a shutter a number that counts showed two numbers over each other, in two films of the three that had such a counter. No still or preview has a shutter, so none shows it, and its author missed it. `incremental-animation` mends it: what changes at once is read once a frame.

## Shot 2 drawn again, whole, in the engine

On 2026-12-25 an author reached two stretches of shot 2 with 424 lines of shader that left everything of the engine behind but text, clock and camera. On 2026-12-27 another, who had the guide, the numbers and pictures of the sample, drew the whole scene on the closed head of the 52nd landing (433cf2562a, look `film`): 18.4 seconds without a cut, 204 lines of script and 167 of shader, from start to end in 3 h 50 min, more than half of it waiting for a card. It is the last trial of this study by an author who has the guide alone (the owner's ruling of that day). Film, scene and notes: `shot2-again/` in the study's folder.

**What the engine has taken over.** Every shader of 25 December covered the whole frame and brought its own camera, bloom, look and film grain. Now each sits on a thing in the scene, among solids, with the engine's camera, motion blur and finish. The measured page is one field of 648,000 numbers, read by the pixel's own width, right at the first try; places, atoms, copies, timing and labels are the engine's own words.

**What still took a shader,** five of them, and why:

| Shader, lines | Draws | For want of | Where it stands |
|---|---|---|---|
| wave, 48 | eight waves; the light and the atoms' answer | a line that is white-hot inside with its colour round it, as wide as its author says; a line through numbers that change (`NOT_DRAWN_YET` for a sampled function); the lens | `C12-lines-3d`; lens as below |
| row, 31 | the band, the 40 rows | a paint by a field, or any shader's paint, on a thing that lies in space (`PAINT_UNSUPPORTED`) | known, with what it needs, in [cards as pictures](../specs/2026-12-23-c12-card-pictures-design.md); a surface's `color_by` draws one row today |
| threads, 29 | hundreds of waves that close into the band | lines that know the distance to their neighbour | nobody's; a shader is the right place for it |
| atom, 24 | the vapour | the lens over solids | `C12-lens-3d`, being built |
| stroke, 20 | iron's 300 lines | the same hot core and glow | as the wave |

So of 167 lines about 29 are the scene's own invention. The rest stands for three forms: **the lens over everything in space, a light with a core and a halo of its own, and a paint that may lie in space.**

**The picture.** The argument is whole and in order. The thread that ran the trial gives it 7 of 10 and the sample 8.5; I agree, from frames and not at playing speed. Better than the sample is the passage from waves to a cloth to the band to the page, with the one dark line in sight all the way. Weaker: atoms as flat discs, for want of the lens; the other colours not far enough back while one is explained; the last page small and pale.

**A limit that only the film shows.** Where see-through things lie over each other in a pixel, motion blur moves them as one layer, with the nearest of them. So a wave behind a passing atom was dragged along with it. `C4-frame-output` proved it against eight plain steps of the shutter, which are right (`--shutter-steps 8`, about three times the time), and mends it next: true moments where such things move apart. It is the third fault of the shutter that no still showed.

**One cost that did not hold.** The author took a see-through page for ten times dearer than one painted black beside its light. Measured on the 54th's head (c75ec01cbe), one after the other on a card that others used too, it is 1.2 times: 66 s against 55 for 232 frames.

## What a viewer misses

Each maker ranked what their own shot loses. Then strangers judged: agents who knew nothing of the study got unnamed pairs, sample and left-out clip side by side in random order, one pair of twins among them, and said how much the weaker one loses, 0 to 10. Three saw shot 2, two each other shot, and two more saw what had been redrawn or had been unfair. They agree within a point or two nearly everywhere and gave the twins 0 every time. They are one model, and they judged sheets and runs of frames, not a film at playing speed.

| Lost | 1. The star | 2. Sunlight | 3. The magnet | 4. The blood |
|---|---|---|---|---|
| 7 to 9 | the grains it all ends on 8.5 | the words 7.3 | enough filings 8; filings that touch and link, simulated 8; the field's answer to the wind 7.5; filings that *become* the Earth's field 7 | |
| 6 to 7 | light that rises steeply with density 6.5 | waves that *become* the band 6.7; measured lines 6.7 | lines that differ in strength and colour 6.5 | the crowd 6.5; the iron's light 6 |
| 5 to 6 | light spread by the lens 5.5 | depth and a camera in it 5.7 | shadows 5 | the measured molecule 5.5; light from one side 5; the others standing back 5 |
| 4 to 5 | hair-thin threads 4.5; simulated gas 4; focus and shutter 4 | one thing at a time 4.7; the others standing back 4.3 | light that adds, and glow 4 | light that falls in one place, and air 4; trembling 4 |
| 3 to 4 | a colour for each element 3.5; dark dust 3.5; the same gas from a quarter of the bytes 3 | glow 3 | | oxygen that searches 3 |
| 1 to 3 | the true sky 2.5; the pause before the flash 2; gas mixed in place 1.5; a boiled face against painted noise 1 | measured lines against invented ones 2.3; light that adds 1.3 | depth blur 2.5 | balls against a good surface 2.5; shadows 2.5; shadows that dim with their thing 1.5 |
| 0 | | | | darkness in crevices 0.5 |
| **whole shot as the 48th draws it** | not judged | 3.5 | 5.5 | 4.5 |
| **whole shot as planned** | 6.5 | 2.5 | 3 | 1.5 |

**What the four have in common**

1. **What the picture says comes first:** the words, enough of the thing, what the shot ends on, and above all one visible thing that turns into another. The best moments that the strangers name, unasked, are of this kind: the flattened wave that turns into the black slit, the filings that catch fire and are the Earth's field, the molecule that reddens quarter by quarter.
2. **Then the truth of the material.** An even grid, a cloud of dots, a fan of specks are seen through at once. A careful fake isn't.
3. **Then where to look:** strength, dimming, light in one place. 4 to 6.5, and nothing of it costs the renderer time.
4. **The finer points of rendering come last, one by one:** 0.5 to 4. All gone at once, in the engine of the 48th landing, they cost shots 2 to 4 less than any single thing of the first row does.

**The star is the exception.** There light, dust and the lens are what the picture says, and the plans don't reach it: 6.5 with everything that was planned, for want of the veil round the flash (since then settled for the 52nd) and of the sharp torn gas on the way in.

**The makers were wrong in the same way.** Three of four put what the picture says too low: the words seventh, the change from filings to field sixth, the grains at the end seventh. Of what they had worked on hardest, the simulated filings came out as high as their maker thought, light that adds and balls and crevices far lower.

**What the strangers corrected in the samples.** They named the same weak place in each shot without being asked: spikes that hid the gaps they should prove, pale bands where fast lines were smeared by an honest shutter, an oxygen that ended as a dark lump. Those three were redrawn before the owner saw them. The star's ending, small dim grains whose size nothing tells, was not.

## What the engine lacks

Ranked by what a viewer sees. Costs are GPU milliseconds a frame on an L4, 1080p / 4K, in brackets with eight moments in the shutter. **B**: a kernel written as the engine would write it, with the shots' own data, timed by itself on `palladion-l4` at 72 W. **A**: drawn in the engine by an author's shader, not timed alone. None of it ran inside the engine's own frame, and none on Metal.

| | Lacking | Whose, and where it stands | Cost | What had to be shaped now |
|---|---|---|---|---|
| 1 | **Crowds of true molecules:** a solid ball as a mark of its own, thousands of balls to a copy, copies inside copies | `C12-densities` (balls), `C5-3d-content` (copies), being built | 7,700 molecules of 4,516 atoms by rays against boxes 1.5 / 5.9 (11 / 47 to 63); as squares with depth 3.3 / 8.7 (25 / 67). Coarser sets for far copies gain nothing with rays | a copy carries its own number for light, grey and share of the haze |
| 2 | **Light that dies in a crowd:** shadows and fill with a reach | `3d-light`, in the 51st | crevices by four short rays at half size 0.44 / 1.4 | a reach on each lamp's shadow and on the fill |
| 3 | **Standing back:** solids that dim and grey while one stays lit | root `M8`, words with C3 | none | one number a copy and a node, which the shadow it throws follows |
| 4 | **Lines, stars and sparks of light in space,** thinner than a pixel and many times white | `C12-lines-3d` | 59,000 pieces 0.24 / 0.76 (1.7 / 5.1); 124,000 0.56 / 1.9 (4.1 / 12.7); their glow in the finish 0.23 / 1.1 and 30 times that inside each piece. Lists by tile lose up to 4 times | light of its own in a record that is no density |
| 5 | **Gas over time,** by its author's rule for light and dark | sampled field, shader in space: `C12-package-shaders`, `C12-densities` | 512 cells a side at half size 7.8 / 27 to 35 (17 / 62); at 4K the two moments mixed first, 21 | flow in the field's record; the rule from numbers to light worked out after they are mixed, and between two moments as told below |
| 6 | **Measured numbers read at the width of a pixel** | sampled field: `.at` is built, `mean(from, to)` is settled | page of 648,000 samples 2.9 (A) | a running sum exact at any zoom |
| 7 | **A shader that stands in space** beside solids, with the camera, shutter, lens and look given to it | `C12-package-shaders`, settled | waves and rings 18 (A) | [settled on 2026-12-25](../specs/2026-12-25-shader-in-space.md) |
| 8 | **The finish over everything that shines:** exposure, bloom, look; light spread by the lens from sources far above white | `C4-frame-output`; the spread, a veil round very bright things, is `glare=` in the 52nd | 0.23 / 1.1 for a blur pyramid (B) | light kept above white until after the spread |
| 9 | **A field as a sum of turning tables** | sampled field and a formula | 46 terms 0.28 / 1.3; 200 at half size 0.9 / 1.7 (B) | complex numbers as two columns; eight moments fold into the factors |
| 10 | **Thin solids by the hundred thousand** with a lamp's soft shadow | `C5-3d-content`, `3d-light` | 100,000 needles 1.4 / 2.4 (6.7 / 16) (B) | a tree over copies made anew from the table each frame |
| 11 | **The lens over solids** | `C5`, `C4` | not measured here; the 2D study's 2 to 3 / 8 to 12 | – |

**Gas in the package.** Eight bits a number cannot be told from sixteen. Threads are lost with cells, and less so if a cell keeps the mean of its *light* and not of its density. Thirty-six moments with three numbers a cell are 6.3 GB at 512 cells a side, 1.6 packed; the whole ball at 256 cells with seven numbers is 2.3 GB.

**Between two moments of a gas** the flow alone doesn't serve: with 12 moments the bright web crumbled and re-formed, and viewers liked plain mixing better. Bright threads in shocked gas aren't stuff that travels; they are places where streams meet. Carried only where the flow is even, and mixed in light elsewhere, the same 12 moments hold beside the sample of 36 (change from frame to frame 1.00 of the sample's, sharpness never under .90). The rule is in [the sampled field](../specs/2026-12-24-sampled-field.md), under "Between moments".

**What did not hold.** Tile lists for lines, coarser sets of atoms, leaving out empty blocks of gas, and glow worked out inside each line were all expected to be the way. Each was measured and loses to the plainer one.

## What an author lacks: words

Taken from what the makers wrote down as they worked and from an author who knew none of it and drew shot 2 again in the engine. In order of what it cost them.

| Said in a film | Word | State |
|---|---|---|
| *Everything else stands back* | one word that dims, greys and softens all but what is named, eased in and out, for drawings and solids | the property is settled for both (`Greying`, brightness on solids); the word that names what stays is not |
| *This happens, then this* | a beat that holds the clock of the film while the clock of the physics runs on, or the other way round | `time=`, `speed=` on a thing are settled; so is `speed=0`, which holds it; one word for the physics of a whole scene is not |
| *It shines, eight times white* | `emission_strength=` on lines and solids | settled, a picture too |
| *Next to one another until they close* | lines that know the distance to their neighbour, so that a bundle closes to a sheet without beating | none; it is a formula of the row, to show in the guide |
| *This many, this dense* | copies of a list of balls with arrays of places, radii, colours; a lamp at a place inside a copy | `P.Copies`, `P.Rows` settled; the lamp is being built (`3d-light`) |
| *Numbers from an instrument* | `P.Field`, `P.Rows` with a unit and a source | settled, `source=` and `unit=` with them |
| *From a protein's file* | a reader of structure files into balls, chains and names | none; an hour's script |
| *Physics worked out beforehand* | a run of the author's own solver as a named, kept step of the build | `from_samples`; the run itself is a script by hand |

Two finds for the guide, since nothing says them today: a sum over tables is worked out by the processor curve by curve, 15 s a frame, where the same sum in a shader takes 18 ms; and a line's width on the screen is set by its light as much as by its width (30 times white makes a tube out of a hair; 8 to 12 is right).

## What no code brings

- **Measured data, all public and free:** the Sun's spectrum and iron's lines, two structures of haemoglobin, the proteins of a red cell's skin, a simulated patch of its fat, the Earth's field, 170,000 stars, a picture of the Milky Way, the Earth's face by day and night. `research/data.md` lists them with their licences.
- **A simulation of one's own** where the thing has no formula: the explosion's gas (17 minutes on an L40S), the giant's boiling face (5 minutes), 100,000 filings that touch (20 minutes on two cores), a crowd that trembles (28 s). Noise in their place is what the viewers above were asked about.
- **Nothing painted.** The 2D study needed an image model for faces and rooms. Here it drew key frames to agree on a look ($0.31 in all) and no part of a finished picture.
- **Staging.** Where to stand in the crowd, how long to hold before the flash, which line the eye follows: every maker names these as the calls no script made.

## What is true in them, and what an honest film needs

Each shot has a record of what a viewer could take as true (`notes/`): 70 entries, of which about 30 are plainly staged.

| Shot | Measured | Computed | Staged |
|---|---|---|---|
| 1. The star | places and colours of the stars, the Milky Way | the blast (an ideal gas, one supernova of this kind with its published start), the pair's shape, stream and disc | a red giant as the donor, which is one way and probably the rarer; a colour for each element; the threads we end among; time |
| 2. How we know | sunlight at 0.0005 nm, 300 lines of iron, how much light each takes | the wave through 10,819 atoms that answer it and each other | sizes, time, the band as a page |
| 3. What it does here | the Earth, the stars, the field's coefficients | the magnet's field, each filing's turn, the field in the Sun's wind | a pull cut to a seventh, so that the paper is not swept bare; the wind's arrival as a series of still states |
| 4. In your blood | both shapes of the molecule, its two colours, skin and net of the cell | how close they stand, how they tremble | the way from one shape to the other; the hollow we look through; light, since at this size nothing can be seen |

**The root's `H5` asked for units, the model and its range, evidence, and "not established".** Filled in for these shots it needed more, which is now [a page of its own](../specs/2026-12-25-what-a-film-claims.md):

1. **"Changed by" is the field used most, and it was missing.** About twenty of the 70 are altered by a known amount: time slowed 83 million times, a difference of colour drawn 1.4 times as strong, an aurora 2.5 times too high. Without it an honest film files a measured thing as staged, or keeps silent.
2. **"Kind" has five values:** measured, computed, staged, staged between two measured ends, left out.
3. A row is then: the sentence a viewer would believe; kind; source with version and licence; model, range, and whether the film stays inside it; value and unit; the check and its figure; changed by; which objects, when.
4. **Cheap now, dear later:** tables, fields and pictures take `source=` and `unit=`, kept in the package. The rest can be printed from there.

**A careful fake is believed.** In shot 2, 5,000 invented lines at random places lost 2 to 3 of 10 against the measured ones, where an even grid lost 7. No viewer said "false" of the first. So nobody watching will catch an invented spectrum, and the record is the only thing that does.

## How far beyond three kinds of film

The question was asked of the films first: 204 moments from 102 films by 84 makers over 23 sciences, the instants drawn at random before anybody looked, each looked at as frames. (All raters are one model; a blind second scoring agreed on 96% of what is present and on 57 of 96 marks for what carries a moment. YouTube, nearly all English; sound not heard.)

**The three kinds are 23% of moments (17 to 29).** Raters put another 44% within reach of nearly the same tools and 37% outside.

| Present in | Ingredient | Carries |
|---:|---|---:|
| 53% | names and leader lines | 17% |
| 30% | ten or more of one thing | 12% |
| 29% | a picture put together piece by piece, in step with the voice | 13% |
| 23% | a camera that moves in depth | 7% |
| 23% | one part lit or ringed, the rest dimmed | 4% |
| 22% | glow, haze, beams | 7% |
| 21% | moves or shapes by a formula | 13% |
| 19% | see-through solids and cutaways | 8% |
| 19% | a whole setting: land, a room, the sea | 8% |
| 19% | text or an equation is the picture | 12% |
| 18% | graphs, gauges, numbers | 8% |
| 18% | characters and hands | 11% |
| 16% | arrows and field lines | 9% |
| 12% | moves as data or a simulation | 8% |
| 10% | glowing lines or points | 3% |
| 8% | cloud, smoke, nebula | 2% |
| 6% | soft, skin-like material (a third of the medical moments) | 1% |
| 3% | a field that evolves from its own last state | 1% |

Films that people admire, placed by hand, have three times the depth camera, twice the clouds and glowing lines, and less than half the assembled diagrams. So the three kinds say how good a picture has to be, and the census says which abilities have to exist. In 26% of moments the picture hardly changes while the voice talks.

**The kinds of moment, read against the plans.** A reading of code and pages on 2026-12-24 and 25; nothing here was drawn. A day earlier cutting a solid, names in space, footage, maps, flow along a path, gas over time and a picture as the sky were on no page.

| Kind of moment, share | What carries it | What was missing, and where it is now |
|---|---|---|
| Acted scene: cartoon, host, gag, 12% | `C2`'s rigs and acting | what the 2D study says |
| Feature-film CG: space, catastrophe, extinct life, 9% | this study's findings and `C5-cinematic-3d`'s | gas over time, settled; shapes by samples; the rest is being built |
| Law in motion: field, wave, ray, orbit, 8% | 2D: all of it. 3D: formula surfaces, lines | [lines of light in space](2026-12-25-3d-picture-study-lines.md), settled |
| Page of text, sums, bullets, 8% | typesetting, `TransformMatchingTex` | nothing |
| Opened body, machine or ground at work, 8% | solids, glTF with rigid motion | [solids cut open](../specs/2026-12-24-solids-cut-open.md), being built; flow along a path, `C3`; [meshes that bend](../specs/2026-12-25-shapes-by-samples.md), a draft |
| Diagram assembled as it is told, 8% | the timeline and cues tied to words | for a flat one nothing; in space a line that knows the place along itself (above) |
| Molecules at work, 6% | copies and rows | solid balls and copies inside copies, being built; a reader of structure files, nobody's |
| Data or simulation over a map, globe or chart, 5% | charts, pictures on a sphere | [sampled field](../specs/2026-12-24-sampled-field.md); real borders and projections, `C3-maps` |
| Cases side by side, 5% | several axes or groups on one screen | two *3D* views in one frame: [views](../specs/2026-12-25-views.md), settled |
| Found pictures and footage under words, 5% | photographs | [footage](../specs/2026-12-25-footage.md), `C7` |
| Parts named on a held picture, 5% | labels that follow a point | names that know when their part is hidden and keep clear of each other: `C3-names-in-space` |
| Two views tied to one value, 4% | trackers and expressions, one of the SDK's strengths | one rule read by formulas and by shaders, where a view is a picture by rule (above) |
| Crowd of like things, 4% | rows and copies | a copy's own time, being built |
| Dive into the inside, through scales, 3% | camera, two scenes and a dissolve | a view one flies through, the last step of [views](../specs/2026-12-25-views.md); a long zoom within one space (`near` and `far` are plain numbers, distance changes evenly and not by ratio) with `C4` and `C5-3d-content` |
| Drawing locked onto the real, 2% | – | following a camera in footage: left |

**Noted by the raters without being asked,** so at least: a colour that keeps one meaning from word to curve to shape, 23%; an earlier picture that stays, shrinks to a corner or comes back, 16%; small life in a held picture, 14%; a hand-made look, 13%; pictures inside pictures, 12%; one value that drives several views, 9%. All but the second and fifth need only an author who thinks of them, so they belong in the skill for writing films. The second and fifth are views.

## Fields: what needs no solver

Any linear field over things that stay put is a sum of fixed tables, each times one number that turns or fades with time: waves, heat, light through a gas. Shot 2's wave is 42 such tables, 1.1 MB, any instant in any order. Fields that evolve from their own last state are in 3% of moments, five of those six being agency data played back, and in none of 62 from physics films. The root had put baked recurrences first in `P2` with heat, waves and reaction-diffusion as the reason; it now says that the reason holds for the last of the three.

## Limits of this study

- **Loss was judged by agents of one model** from sheets and runs of frames. Only the owner saw the clips play. The left-out clips were judged against the first version of each sample; the ends of shots 2, 3 and 4 were redrawn after that.
- **Costs are kernels by themselves** on one card at 72 W. None ran inside the engine's frame and none on Metal.
- **The two reports from the engine** are of builds of the day (the fiftieth's line), on cards that others were using: their times are upper bounds.
- **The structural reading is judgement,** tested on what 204 moments hold and on eight that were drawn. Those eight are two of each of four kinds, by authors of one model who probably carried the project's own instructions, which name none of the gaps; nobody has judged them at playing speed. Since the owner's ruling of 2026-12-27 no further trial by authors who have the guide alone is made from here: once the first three steps of *inside a body* stand, somebody who knows the engine draws moments of the same kinds beside references, and looks at them as film.
- **Two further shots exist in words and data only,** kept back for one of the rare audits at a milestone (`benchmark-evidence-audit`; `P1-D8`'s table of new samples). Nobody who builds knows what they are.
- **No sound** was made or judged.

## The owner's judgement

2026-12-25, on the whole film and each shot at playing speed: "1 3 4 all looks good. 2 seems good enough for educative purpose, one thing to note is that I don't want to limit visual ceiling to these instances -- they should be sample instances not goal and ceiling itself. What can be more important is architectural and structural design."
