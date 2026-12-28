# What cinematic 2D asks of the engine

A study for `C2` in `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`, made on 2026-12-23 after the owner raised the bar from "Kurzgesagt-class" to "how cinematic 2D animations would need". The owner had just named four kinds of film to hold it up beside: lit and painterly (Klaus), living hand-drawn line (Wolfwalkers, Ghibli), bold graphic action (Spider-Verse, Arcane's 2D effects), refined design in motion.

**Status:** the owner judged the clips on 2026-12-24: all four shots reach the bar (last section). They are reference samples: they show what is missing and whether a thing works, and the goal is the range of cinematic 2D as a whole, not these shots (the owner, 2026-12-25; `CLAUDE.md`, "Prior art and reference samples"). Where this page says "the target" of a clip, it means the finished version of that shot, beside its versions with something left out.

## In short

1. **The largest gap is not in the renderer.** With the same drawings and the same motion, flat fills and even strokes come close to the target in three of the four shots. What an author lacks is a way to get drawings in, to bend them, and to time them.
2. **The lit, painterly look is the exception.** There the renderer is the gap: painted pictures, light laid on the figure in shapes, a room that answers the lamp.
3. **Painted backgrounds, faces, hands and crowds come from an image model, and everything that acts comes from code.** The whole study used 49 generated pictures for $2.28. Code alone kept the light, the staging and the acting and lost the faces, the hands and the richness.
4. **It is affordable.** Today's engine draws these frames in 1 to 2 ms of GPU time at 1080p and 3 to 5 ms at 4K on the L4. What is missing adds an estimated 1 to 5 ms at 1080p, most of it the lens.

## What was made

One sequence of about 35 seconds, "how a stick and a shadow measured the Earth", at 1920 x 1080 and 24 frames a second. Everything is in `~/.local/share/palladion-cinematic-2d/` on the MacBook; no picture is in the repository.

| Shot | Look | What it tests |
|---|---|---|
| 1. Storm at the lighthouse, 7 s | bold graphic | drawn effects: water, fire, smoke, spray, an impact |
| 2. The scholar by lamplight, 7.5 s | lit and painterly | acting with the whole body, a key light that moves |
| 3. Noon in Syene, 8 s | living line and wash | a camera through depth, a crowd, painted and coded figures in one hand |
| 4. The shadow becomes the diagram, 11 s | refined design | teaching: one continuous change, true geometry (the angle is 7.200 degrees in every frame) |

Shot 2's man was also drawn in the other three looks on the same rig and motion. Shot 3's camera, lens, shutter and finish are `C4`'s, from its prototype.

Each shot exists as the target; as *today* (flat fills in one colour, even strokes, plain opacity, any motion); as *planned* (what this week's work adds: gradients, blend modes, groups, one-width blurs, shadows and glows); as *code* (every painted asset replaced by what code draws); and once without each ingredient. All of it is drawn by a kit in Python (`src/kit.py`), not by the engine.

**The word "today" was checked.** Eight frames were drawn again by the real engine through the SDK: at full size they are hard to tell apart (mean difference 0.3 to 2.6 codes of 255, almost all on one-pixel edges). Two clips held small things the engine cannot do and were corrected. The drawings themselves reach today's engine only by hand-written tracing: no such command is on `main`.

## What a viewer misses, most seen first

By eye, on the moving clips, by whoever made each shot and by me on stills and frame sequences. Nobody but the owner has judged them at playing speed.

| | Ingredient | Where it decides | Hardly seen in |
|---|---|---|---|
| 1 | **The drawing itself:** designed silhouettes for waves, fire, figures. Soft particles in their place look like another, cheaper film | 1, 2, 3 | |
| 2 | **Light laid on the form,** and the room that answers the lamp | 2: without it he is a sticker on a painting, and lifting the lamp means nothing | the other looks do without it |
| 3 | **Depth and a camera that moves through it,** with focus | 3: without it the child shrinks into a flat crowd | 1, 4 |
| 4 | **Timing:** holds, rush, parts that start one after another, drag | all four; without it the man rises like a lift, the wave has no threat | stills show none of this |
| 5 | **Gradients with grain** | 4: they are its light, air and depth | 1 |
| 6 | **One continuous change** where shapes become other shapes | 4: it is the argument | |
| 7 | **Drawn views** of a head, exchanged as it turns | 2 | |
| 8 | **Life at the edges:** a crowd that breathes, birds, awnings | 3 | |
| 9 | **Washes, paper, painted texture** | 3, 2 | 1, 4 |
| 10 | **Glow, dust, air** | 2 | 3 |
| 11 | **Shade edges hard in one place and soft in another** | 2: all soft looks airbrushed, all hard looks like cut paper | |
| 12 | **Halftone, hatching, plates out of register** | 1 | |
| 13 | **Line of varying weight** | large figures in 3 | 1, where black shapes do its work; figures far away |
| 14 | **Motion blur** | the scenery in 3 | 4; it harms drawn figures |
| 15 | **Drawing on twos against ones; a line redrawn as it stands** | least seen of all | |

Two beliefs did not hold. The varying line and the boiling line, which every account of hand-drawn film puts first, came near the end once the drawing was good. And Klaus's light is not computed from form: its makers tried that and dropped it for shapes drawn by hand, few of them, with edges that are hard and soft in turn (sources in `research/making-of.md`).

**The scholar's light, taken apart** (added 2026-12-24). The share of the picture's pixels that change by more than 12 codes of 255 when one thing is left out, mean of frames 20, 72, 96, 120 and 150. The share measures area, not importance; the order by eye is the maker's, on sequences of frames, but for the two last rows, which this session judged on the five stills.

| Left out | Pixels changed | By eye |
|---|---|---|
| Light on the form | 15.9% | first: he becomes a sticker on a painting |
| His shadow on the shelves | 13.2% | less depth and drama |
| Edges varied in softness: all soft / all hard | 9.3% / 3.2% | airbrushed / cut paper, still attractive |
| Brush marks | 4.2% | smooth digital cloth beside a painted room |
| Rim, light through thin parts, bounce | 1.6% | few would name it |
| Hard shadow of one part on another | 1.9% | he is a little flatter, the beard stands off less; ranked between brush marks and rim |
| Dark where parts touch | 0.1% | not seen |

## What the engine lacks

Ranked by what a viewer sees. Costs are GPU milliseconds a frame on an L4, 1080p / 4K. **B**: measured by itself on an L4 for this study, without held clocks. **C**: `C4`'s estimate, right within a factor of two. **G**: a guess from published work.

| | Lacking | Belongs to | Cost | What it needs of code written now |
|---|---|---|---|---|
| 1 | **Drawings in:** `trace(picture)` into areas and centre lines; parts by name | `C2` import, SDK | build time only | parts readable at build, a little overlap where they abut (both on `C2-shapes-svg`'s branch) |
| 2 | **Bending a drawing through marks;** drawings exchanged by number; a picture on the same marks | `C2` rigs, evaluator | under 0.1 on the CPU as one matrix product | a path source that is a constant matrix times changing values (`C2-rigs`' request) |
| 3 | **Painted pictures as layers,** several times the frame's size, mixed by a mask that moves | paints | 40 whole-frame layers 0.3 / 1.8, with the sharper filter 1.3 / 6.4; two pictures and a pool of light 0.1 / 0.9 (B) | the picture paint (on `light-transport`'s branch) and a mask in one scene |
| 4 | **Depth, camera, focus** | `C4` | average 5 / 20, of which the lens 2 to 3 at 1080p; busiest frame 10 to 15 / 40 to 60 (C) | layers that can be drawn once and read again |
| 5 | **Light shapes on a part:** a shape whose edge is soft by a width that changes along it, clipped to the part, in the part's own coordinates | paints, rigs | 40 shapes of 64 points, each over 2% of the frame, 0.65 / 3.3 with no tile lists at all (B) | the place at rest for every draw; the width may fall to nothing, which a kept blur cannot hold |
| 6 | **Times for parts:** a lateness for each part, holds as a list, a clock for figures, effects and camera each | rigs, the language | none | names of kept pictures and motion blur go by the held moment |
| 7 | **Joining shapes with rounded inner corners** (foam, fire) | shape operations | build time; 650 outlines take 0.75 s a drawing on palladion-cpu | done on `C2-shapes-svg`'s branch as `Union(inner_radius=)` |
| 8 | **One layer's outline as another's shadow or mask;** a lamp as a thing in the scene | paints, camera | one more read of a kept picture | layer distances (`C4`) |
| 9 | **Paper, washes that stop short of the line, grain that dissolves an edge** | package paints | halftone and paper over the whole frame 0.05 / 1.2 (B) | pattern paints fixed to the screen or to the object; a short path for a repeating picture over the whole frame |
| 10 | **Light above white inside a layer** | paints, `C4` | none in time; it fixes the format of kept pictures | decided before that format is |
| 11 | **Textured lines of varying width** | the 2D function | 300 lines of 150 points 0.15 / 0.6, 1,500 lines 3.3 / 4.7 (B); the lists of which piece touches which tile were made beforehand and are not in it | a stroke that stays one down to the pixel: width along it, place along and across. An outline, made on the processor or on the GPU, loses both |
| 12 | **Halftone and hatching from a tone** | a layer filter | see 9 | the filter knows both the layer's place and the frame's |

**A cheaper form where the price is high.** The lens is the one dear item, above all at 4K. Three cheaper forms: a layer past 10 pixels of blur drawn at half size; focus that stands still, so that each blurred layer is made once; colours shifted apart instead of blurred, as Spider-Verse and Wolfwalkers do.

**What today's engine pays for these drawings** (the `today` variants, measured on palladion-l4 with `coverage2d`):

| Frames | Shapes, points | GPU ms | Delivered ms | CPU ms, all threads |
|---|---|---|---|---|
| Storm, drawing changes every second frame | 316, 165,000 | 1.9 / 4.7 | 2.7 / 6.6 | 22 / 25 |
| Scholar, redrawn every frame | 887, 47,000 | 1.2 / 3.8 | 1.9 / 5.3 | 10 / 12 |
| Syene | 1,044, 296,000 | 2.0 / 4.8 | 4.0 / 7.6 | 37 / 37 |
| Diagram | 77, 21,000 | 1.0 / 3.2 | 1.5 / 4.6 | 4 / 6 |

Changing drawings cost the CPU and the package, not the GPU: two seconds of Syene make a package of 119 MB, because every changed drawing is stored whole. That, rather than drawing speed, is the first thing a longer cinematic scene runs into. C2's rigs work is building the remedy (2026-12-24; its first scene, a head turning through five traced drawings for five seconds, makes a package of 1.3 MB by its author's count, and the Syene shot is still to be measured on it): a bent drawing is one constant matrix with only its marks' places changing per frame, and a held or looped drawing is stored once and chosen by a number per frame. Drawings that are new on every frame are still stored one by one.

Where the 6.2 million points of those two seconds of Syene are:

| | Points |
|---|---|
| Looping and swaying layers, every drawing stored whole | 4.8 M |
| The same, each different shape stored once | 4.2 M |
| The same, each outline stored once and only its places changing | about 1.2 M |
| Ground, projected again on every frame because the camera moves | 1.0 M |
| The ground as two drawings lying on the plane | 0.1 M |
| Well, drawn again on every frame | 0.4 M |

So storing a loop once saves little in a short shot; bending saves the most, and a flat drawing placed in depth removes the ground's share. Nearly every segment is a straight piece, because the recorder traced pictures: an author's drawing in curves holds far fewer points, and 119 MB is a worst case.

The same scene gave a rule for bending: a drawing must leave out the marks it does not show. In profile the far eye stands behind the near one, and a mark there pulled the near eye wide.

## How much can be drawn once and only read again

| Shot | Only slides, scales or turns | Changes inside |
|---|---|---|
| 1 | the tower and rock (a quarter of the frame, all 168 frames), rain and drops one by one | nearly everything else, on twos |
| 2 | five painted pictures, over the whole frame and all 180 frames, each multiplied by light that changes | the figure on twos (ones while he moves fast), his shadow, glow and dust |
| 3 | sky, river, houses, stalls, ground: some 50 layers read a frame, about five screens | some 12 new drawings a frame, small ones, in loops of 8 to 25 drawings |
| 4 | sticks, type, the angle, each wedge | sky and ground, which are one gradient that changes with the camera |

`render-research` measures that a kept layer pays after 8 to 10 frames, so holding a figure for two frames gains nothing there: the gain is in scenery and in loops.

## What only an asset can bring

| | Agents draw it in code | An image model brings it | Neither |
|---|---|---|---|
| Good | the great wave, fire, smoke, rain; the light, shadow, lamp and dust; a child who runs, jumps and leans over a well; palms, a well, water; the whole of shot 4 | painted rooms and the same room under another light, in register; standing people; a figure's parts as flat shapes; one head from five sides | |
| Weak | faces, hands, a crowd of different people, a splash (three designs, all like plants), a tower with character | the same figure in a new pose needs a new picture; 1536 pixels wide, so large plates are enlarged | the ease of a pose, where the eye goes, when to hold: chosen by looking, many times |

So the language must take three things as equals: shapes written in code, drawings traced into shapes, and painted pictures. The third must not be made to look like the first by a filter: that failed here, while tracing the painted lines and inking them with the author's own pen worked.

## What an author would have to say

Names are proposals; `C3` settles them.

- Drawings: `trace("crowd.png", ink=..., wash=...)`, `head.views({0: reading, 1: front, 3: right}, marks=...)`, `drawing("burst").bend(...)`
- Light: `man.light(lamp, palette=skin)`, `arm.shade(shape)` to overrule it, `room.mix(moonlit, lamplit, by=lamp.pool(3))`, `man.cast(on=shelves, from_=lamp)`
- Time: `man.on(2, except_=(79, 146))`, `sleeve.follow(arm, late=3)`, `stagger(wedges, ...)`
- Depth: a depth for each layer and one camera (`docs/doperpowers/specs/2026-12-23-c4-one-camera-design.md`)
- Surface: `Radial(..., dissolve=.05)`, `Wash("#eabf7e", short_of_line=3)`, `Ink(width=2, pressure=...)`, `screen.paper("cold-pressed")`

## Limits

- Motion was judged on sequences of frames by the makers and by this session, never at playing speed.
- The makers' first versions with an ingredient left out flattered the target in places; six of shot 3's were corrected. The order in the table is by eye.
- The counts of what a frame is made of are complete for shots 1, 2 and 4, and for shot 3 only for lines, new drawings and layers.
- These four shots are development scenes from now on. Whatever is tuned on them is judged on others.

## How far beyond these four shots

Asked by the owner on 2026-12-24: "To what extent is what we're building specific to the scholar or few references, or are we building general cinematic 2D?"

The mechanisms are general, and their priority and first defaults come from 33 seconds of film. So the plans were read against kinds of moment that the four shots don't hold. This is a reading of the design pages, not a trial: nothing here was drawn.

| Kind of moment | What carries it | Missing |
|---|---|---|
| Two figures who touch, or hand something over | One figure's part before or behind another's for a time; a hand that reaches another's mark | Little. Whether two figures share the heights that throw shadows is not said |
| **Wind in leaves, grass, a flock** | A table of rows and `Copies` of a child, 2D and 3D in one form: place, turn, size, tint, which child, paint order (`2026-12-24-table-of-rows.md`; the author's words are `P.Rows` and `P.Copies`) | Nothing in the plan; not built yet. A copy's own time, so that they don't all move alike, is settled (below). Drawing them in 2D is `render-research`'s, after layers in the world |
| **A crowd that acts** | Loops of drawings, as in shot 3 | The same, for a rig at many moments. The boy of `C2`'s rigs takes 0.61 ms a frame to describe on a loaded machine, so fifty of him would take about 30 (multiplied, not measured) |
| **A cape, a curtain, a sail, a wide skirt** | Loose chains for strips; drawn keys | No plan for a sheet with folds in 2D |
| **One character through many cuts** | The same rig again; a new angle is a new picture | Nothing keeps a design the same from picture to picture, or says where a character's drawings live between scenes |
| Water, glass, heat, a reflection that ripples | Displacement is in `C2`'s acceptance | Set aside there as "a node of their own"; not designed yet |
| Wet wash that spreads, ink that runs | The paint from mixed fields, on a picture of when each place is reached | Built since for a wash that stands still: edges that go soft by place, a darker rim, grain (`set_edge`, `c2/joined`). For one that spreads an author has no word yet |
| Smears and other drawn speed | Drawings exchanged | Nothing derived from the motion; small |
| Painted daylight, several lights, dappled shade | Any number of lights on a form; pictures as masks | Not tried; the only painterly sample is one lamp at night. Shadows of one part on another are built (`c2/joined`, 2026-12-26), which dappled shade waited for |
| A camera round a thing | Leaning layers, paintings on surfaces in 3D | Designed, not built |
| Animals | A walk's table with more feet; forms and bends as for people | Built since for four legs, wings and tails (`c2/joined`, 2026-12-26) |
| Speech | | Later, by the owner's choice |

**Settled the same day: a copy's own time.** Since built for a layer (`delay=`, `speed=`, `loop=`, `drawings=`, `frames_held=`; `c2/joined`, 2026-12-26), not yet for copies in 2D. The first reading of this section said that many copies of one drawing had no plan in 2D. That was wrong: the table of rows holds for 2D as it stands. What it lacked for wind, a flock or a crowd that acts was a time of its own for each copy. The interface ledger now reserves it, in the row "Time of its own", as one record for a layer and for a copy: which frame's moment something is drawn at (holds), and which second (a delay, a loop, slower, backwards); a copy's columns may stand in both. Copies that differ in place, turn, size and tint cost a map each on the GPU. Copies that differ in shape cost an outline each, but copies whose times are equal share one, so a loop held to twelve drawings costs twelve outlines however large the crowd is. An animator works that way too. `C2-rigs` builds the record, `C3` its words, `render-research` the drawing. The other gaps can be closed behind what is being built.

**Judging.** One held-out shot, with one in reserve, shows that the tools hold for another figure under another light. It can't show that they are general. That takes a set of short shots, each unlike the four, made from the documentation alone by sessions that built none of it.

## The owner's answers

On 2026-12-24, by choosing among options. The options' wording is the study's; the owner's own words are in quotation marks where there are any.

| Asked | Chosen |
|---|---|
| Which shots reach the bar | All four. The scholar was first left out and then restored, in the owner's words: "scholar in [...] 0-the-film.mp4 is great. this does reach the bar. this is what I'd call good. [...] first version well met the bar (as an instance)" |
| Which look is finished first; all four will be built | "Painterly light" |
| The style of Phase 1's illustrated video, planned as "Kurzgesagt-like" | "Painterly + design": scenes lit and painted, explanations like the diagram shot |
| Whether the engine gets the camera and finish shown on shots 2 and 3, at about 5 ms a frame at 1080p and 20 ms at 4K on an L4 where a shot uses it | "All four": camera and lens first, then motion blur, then light above white and the finish. Drawn figures stay sharp while scenery blurs, a default the owner did not object to |

**What follows:**

- All four shots are reference samples of a level that is good enough, not goals. Whatever is tuned on them is judged on others. Each thing built for one of them should be a general part, and say what else it opens.
- **The painterly look, which comes first, has the scholar as its reference sample,** and with him the way he is lit. A remake in another manner (light painted by hand for each place of the lamp) was begun while his shot stood as refused, and dropped on the owner's word: "the reamke is much more wierd [...] original one was great".
- **His light is computed, and that is good enough for the bar.** Each part has a rough form of balls and tapered capsules between the rig's marks; the lamp's place against it gives one value a pixel; that value reads a palette of shade, warm seam, light and hot light, through an edge of grain that is wide on round forms and narrow on tight ones; brush marks stick to the part, and what stands in front throws a hard shadow (`src/s2_light.py`). This study had taken Klaus's makers' word that such light must be drawn by hand. For an author the computed way is also the shorter one: a lamp and the marks a rig has anyway, with no second painting.
- Row 5 of the table of what the engine lacks should be read so: the light's *value* may come from a form and a lamp as well as from a drawn shape; what both need is the palette read through a grained edge, and the part's own coordinates.

## The kept shot, and why its acting is awkward (2026-12-26)

An agent that had built none of the tools made an 18-second shot of a new character from the guide alone ([diary](2026-12-26-c2-kept-shot-diary.md)). The owner: "nearly. charector acting and cloth is still what's awkward". The day before, of the painted boy: "rigging is still awkward". Two figures by two authors, one complaint. Read from rows of frames, never at playing speed:

| What is seen | Where it comes from | On a plan? |
|---|---|---|
| **The body is a board.** From second 4 to 10 she glares, spits and hangs from a rope with all her weight, and her coat keeps one shape: it tilts, and only the face acts. | Two causes. The coat hangs from the back's chain, whose first joint is the hips, at 1.25 of her height of 4.3; the coat goes on down to .52. What lies below the hips, about a third of it, is past the end of the chain and follows the hips rigidly: they turn by 15 to 24 degrees while she hangs, so one side of the hem lifts and the other digs down (found by the Phase 1 coordination, checked in the maker's file). And above the hips it is one drawing for every pose. The scholar, whose acting the owner accepted, has three drawings of his body, bent by 22 marks, and exchanged on the fastest frames | No. The research for the rigs says it (`2026-12-23-c2-rigs-needs.md`: "corrections drawn at a pose stay on top"), and `LinearPath` can carry it. No author's word does it and the guide doesn't ask for it |
| **She sits down in one frame,** behind two frames of blur | Two drawings with nothing between them, and nothing that says which pose each belongs to | No |
| Hands lie on the rope more than round it | A thing from outside has no place between two parts of a figure; a hand closed on nothing without a word | Being built by `C2-rigs` |
| **The scarf is a pendulum.** It swings for seconds, never lies on her or on the floor, and is exchanged for another drawing to cover her face | A loose chain knows its own weight and where it is fixed, and nothing it could rest on | Taken up on 2026-12-26 |
| The coat's hem and folds don't answer | No sheet with folds in 2D | No. `P3`'s cloth is being built for solids; its design doesn't speak of drawn figures |

**What is missing for the body, as a general part:** a drawing that belongs to a pose. An author gives a part several drawings, each with the pose it was drawn in; the figure shows the nearest, bends it by its marks toward the next and exchanges them where the movement is fastest. That is what `P.Head` does along one turn, for any pose of any part. With one drawing alone the default has to be softer than a board. First, a drawing can hang from a joint in its middle: what lies past that joint is a loose end with its own weight, pushed out by the thighs. That needs no new drawing, and also gives skirts, capes, coat tails and wide sleeves. Then a back that curves under load, and a body that keeps its volume as it is pressed and pulled. `C2-rigs` started both halves on 2026-12-26 and remakes this shot's pull and fall as the proof.

**Now or later** (this study's recommendation, told to the owner): the body now, since every film with a character meets it and rigs, light and themes stand on it. Cloth in two halves: what hangs can land and stay, now; a wide cloth with folds comes from `P3`'s solver, for which nothing is to be built twice, if its run may take a drawn figure's form as the body in the way and be drawn in its paint.

**Made again, and what comes next (2026-12-27).** `C2-rigs` made the shot again with the body that has a drawing for each pose, the coat that hangs from the hips and a scarf that lands. The owner judged that film on 2026-12-27: asked whether acting and cloth hold, they picked "Both hold" of three offered answers and wrote nothing beside it (`docs/doperpowers/plans/2026-12-24-p1-c2-rigs-themes.md`). The same agents built the rigs and made this film, on the shot they had been given as a sample, so it doesn't yet say that the rigs carry another figure. The next shot asks that: another character, in a bold graphic look. By the owner's ruling of the same day (Phase 1's rulings, "Defer authoring-guide work and limit blind-author trials") its maker is no newcomer who knows only the guide: this study makes it, with everything open to it. Eight more briefs stay unread by the builders, for the audit at a major milestone.

## Another character in another look (2026-12-28)

"The night porter", 18 seconds: a very tall, thin young man in flat shapes and hard slabs of moonlight has to move a crate, politely, desperately and cleverly, and finds a claw in it. This study made it, with the engine's code open to it ([diary](2026-12-28-c2-night-porter-diary.md)); the engine drew every frame.

**The owner, 2026-12-28:** "visually good, rigging still needs work, but I'm not sure if this is what we can or should defer for later of work now. I know that advanced rigging is for later deliberately." They named no moment.

So the bold graphic look is carried, and the rigs are not through: this is the third figure of which the owner says it (the painted boy, "rigging is still awkward"; Hedda, "nearly"). What the maker had to do by hand is the best evidence of why there is:

| What | How it was done here | Whose |
|---|---|---|
| Back and cheek on the crate | His measures typed in, a distance tried for each pose, and nothing that says when it is wrong. The first version leaned on the hips with an upright back and read as pushing with the head | `C2-rigs`: contact of any part of a body |
| He takes hold of the keys on his belt | A second drawing of the hand with the keys in it, the hanging ones hidden meanwhile | `C2-rigs`: a hand that takes what hangs from its own figure |
| Turns of head and body | A mirrored side drawn and typed by hand; an ear and the cap's band went missing in quick turns until the drawings were changed | `C2-rigs`: like parts by more than a fixed colour, the other half of a body |
| Weight between the poses | 58 body poses, each placed by numbers read off the picture | Partly contact. Whether a body that finds its own balance is needed too shows when the pushes are written again |

**Watched, not only stepped through (added the same day).** A model that looks at video (`mcp__astra-media__watch`) was asked the same question of this film and, as a control, of the shutter made again, which the owner had accepted. It samples frames and is not the owner. It found one weakness near the top in both: **the body between the limbs doesn't answer them.** Chest, shoulders and hips go as one piece while arms and legs act, and force doesn't travel from the feet to the hands (here 5.6-6.9 s and 10.3-11.6 s; there 3.2-4.1 s and 7.8-10.5 s). In the script the chest is never turned about the back, and in most pushes it has no angle of its own; the rig turns it by itself in a walk and for a raised arm, and nothing was found that does so in an act with hands and feet at places. Being in the accepted film too, it need not be what the owner saw here. It also reported loaded feet that slide, in both. Confirmed in the frames of this film: the far arm stands clear of the jacket in the walk (frames 31-36), and by a slip of the script the keys are missing in frame 324 and there twice in 337.

So the table above lacked its first row: **in an act, hips and chest answer by themselves what hands and feet are told**, by load and reach, with a number for how much. How far a turn of the chest written by hand gets is to be tried when the pushes are written again.

**Now or later** (this study's recommendation, told to the owner on their question): that and the three first rows now. Phase 1's Rigs line promises a character that acts with its whole body, and the solid figures are built on the same words, so a change of those costs more with every scene. Later, as the specs have it: motion that is generated or captured, subtle acting of the face, lips that speak (`PC`, `PA`), and wide cloth (`P3`'s solver).

**Next:** the two pushes and the keys are written again in the new words as soon as these stand on a branch, on this same shot: a before and after for the builders. Then another new character is judged. This film is a development sample from now on.
