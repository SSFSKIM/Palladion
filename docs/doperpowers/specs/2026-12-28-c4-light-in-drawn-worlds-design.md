# A lamp in a drawn world: light on everything that stands there

> **Parent:** [one camera for everything](2026-12-23-c4-one-camera-design.md) (`C4`). It joins three pieces: [layers](2026-12-24-c4-world-layers-engine-design.md) and [planes](2026-12-24-c4-leaning-layers-design.md) in the world (`C4`), [light between drawings that stand apart](2026-12-28-c2-plane-light.md) (`C2`, on `c2/plane-light`) and [drawings in the light](2026-12-26-c12-drawings-in-the-light.md) (`C12-cards`). Status, 2026-12-29: steps 1 and 2 are built on `c4/world-light` (a lamp that is added lights the drawn world, with shadows by means of covers), not reviewed and on no landing; [what the engine draws and costs](#what-the-engine-draws-and-what-it-costs). Work pauses there by the owner's word. An independent architectural read changed the design before (what it changed stands at the end). Binding: the meaning, the question and its answer, what must belong together. The passes are provisional.

## What it is for

A drawn world has a floor, walls, a ceiling, people at their distances, a camera and a lens. It has no light. Whoever draws a room at night paints the light into it: the clockmaker's room has 25 painted shades, four sheets that darken a wall each, nine shadows laid on the boards by hand, and rims on the cat. The moment the lamp moves, or the cat gets up, all of that is wrong, so in such films the lamp doesn't move and nobody walks past it.

With this an author adds a lamp, and it lights what stands round it: near things more than far ones, a table throws its shadow over the floor and up the wall, the moon lays the window on the boards and over whoever crosses it.

**The primitive: how much of this lamp reaches this place of the world,** one function, asked by whatever is drawn there. A floor, a wall, a figure, a sheet of a 3D scene and a painter's lit face ask it alike, and each makes its own of the answer.

What it opens: day, dusk and night on one drawn set, by its lamps alone; a lantern through a market, a torch through a forest of thirty layers, a campfire with people round it; a stage with its spots, a theatre of paper, a comic's hard black shadows; headlights over a street; a door that opens and lets a bar of light in; the sun wandering over a room in a time lapse; a paper, a map or a chart that lies under a desk lamp, with its curves and letters standing off it; a sundial. Animated drawings are lit as drawings at rest are.

**What caps it:** a drawing is thin and has one light over all of its body until its author gives it a form; light goes one way, from a lamp to what it meets. [More on both](#where-its-structure-caps-a-film).

## The stills

The clockmaker's room at 4 s, drawn by the engine with the film's camera, lens, shutter and finish. For the lit ones every painted light, shadow and rim was taken out of the script and each thing given the plain colour it has by day. The light was worked out exactly on each plane, by rays through the other drawings' cover (`examples/clockmaker/light.py`, `share.cpp`, branch `c4/world-light`), and laid on the drawings before the engine took them.

![The room as its script paints it](../ledgers/c4-light-in-drawn-worlds/painted.jpg)

*Painted by hand, as the film has it.*

![One lamp and a moon, nothing else](../ledgers/c4-light-in-drawn-worlds/plain.jpg)

*Plain: one lamp, one moon. The bench's shadow goes over the floor and across the cat, whose lower half is dark: the bench's far corner lets the lamp by only a hand's breadth above the floor there. The window's bars lie on the boards and the rug; the crossbar is faint, since it is seen at a slant, 4 pixels high before the lens softens it by 14. The wall behind the lamp is dark, as it is 4 m away.*

![The same room, directed](../ledgers/c4-light-in-drawn-worlds/directed.jpg)

*Directed: the lamp and the moon, and three helpers that only name what they light. Four things here are in the trial alone and in a later step of the engine or none: the forms of cat, cup and clock, the stand-in under the lamp, a little sheen of the moon on the boards, and the glow in the air, which is a drawing.*

![The directed room with a faint and with a strong flame](../ledgers/c4-light-in-drawn-worlds/faint-strong.jpg)

*One number apart: the flame's `strength`, .23 and 3.*

In motion (`examples/clockmaker/swing.py`, 6 s, by the first draft's law, which holds each lamp's light below white): the lamp hangs from a beam and swings, its flame burns up from an ember and goes three times as strong at the end. The bench's shadow slides over the boards, the walls take turns, the lamp's own shadow runs over the plan on the bench, and nobody drew any of it.

The words that the directed one uses, all of them the 3D scene's:

```python
key = P.Lamp(flame, color="#ffbf7c", reach=1.7, exclude=cat)                          # it burns where the flame stands
moon = P.Lamp(direction=(-.5, 1, -1.25), color="#5989ff", strength=1.6)                # through the window, past its bars
scene.add(key, moon,
          P.Lamp(flame, color="#ffbf7c", reach=1.7, only=[cat, bench_front], casts_shadows=False),   # else the bench's shadow cuts the cat in two
          P.Lamp((-1.5, 1.35, 5.9), color="#ffbf7c", reach=.95, only=[back, left], casts_shadows=False),   # warmth on the wall behind
          P.Lamp(direction=(-.35, 1, -1.5), color="#89bcff", strength=1.9, only=cat, casts_shadows=False))   # the rim on its back
scene.light["fill"].set(color="#26345f", strength=1)
key.animate.set(strength=.23)                                                          # the faint one; 3 the strong
```

## What is there already, and serves as it is

| | what it does | here |
|---|---|---|
| `C4`'s layers and planes | each drawing's plane in the world, its order, its blur, the shutter; kept pictures | says where a place of a drawing stands; stays as it is |
| `C2`'s lit drawings (`fox.set_light(lamp)`) | a painter's light on one figure: form, borders, brush marks, shade in its own colours | stays, for whom an author asks it. It takes the scene's lamps where it is given one, and nothing plain on top |
| `C2`'s light between layers (`c2/plane-light`) | that figure's lamp and its shadows go by the planes in the world; casters are pictures of a drawing at several blurs | the arithmetic between two planes (`space_between`), and the rule for a caster, are used as they are |
| `C12-cards`' sheets (`c12/lit-drawings`) | the light on a flat drawing in a 3D scene: asked at the corners of 8 x 8 tiles, by rays; pixels ask for themselves where that isn't enough | the same question and answer (below), the same places; another way to answer, since here no rays and perhaps no solids are |
| `engine.map` (views; `C12-cards`' step 4) | a drawing as a texture with smaller copies and its cover | what a caster is read from |
| `P.Lamp` | one lamp for solids and drawings | the word |

## The words (`C3`, 2026-12-28)

1. **`scene.add(lamp)` lights the world of the scene, solid or drawn.** A lamp that is only given (`fox.set_light(lamp)`) lights that drawing. A drawing with a light of its own keeps that. No script of the set or of the authors' adds a lamp to a drawn scene today, so no film changes.
2. **Where it stands is said by the drawn world's words:** `lamp.stand_on(ground, at=, above=)`, `lamp.at_distance(4)`, or `P.Lamp(bulb)` for a bulb that stands there. A far one needs none. A lamp at a place without a distance, added where there is a drawn world and given to nobody, is refused with these words.
3. **What no lamp reaches is the scene's `fill_light`,** 1 for as painted, 0 for black; its colour is `scene.light["fill"]`'s. What it is when nobody says one is chosen by looking at a room, a street at night and a day scene: about a quarter to a third.
4. **`strength=1` is a well exposed picture:** where the lamp lights fully, a drawing looks as it is painted.
5. **`only=`, `exclude=`, `casts_shadows=False`, `diffuse=`** as in 3D. A lamp at a place without a size refuses these four today, since it lit only what it was given to; a lamp that is added takes them. For what gives light itself, a flame, a screen, a window's view, `unlit=True`.
6. What is flat, a title, a caption, is no part of the world and is never lit.

7. **`reach` of an added lamp when nobody says it:** the way from the lamp to what it is aimed at, else to the middle of what the camera sees as it comes on; measured once, and a number of its own from then on (`lamp.reach`, read and animated).
8. **How large it is,** which says how soft its shadows are: `radius=` where it is said, then `soft=`, then the size of the drawing it was made from. Both said on a lamp without a cone are refused by name.
9. **What a drawing's form is, belongs to the drawing** and not to how it stands: `wall.set(form=P.Flat())`, or where it is made. `set_light(lamp)` without a `form=` takes it too. What is laid on a plane, and what leans by `at_distance(left=, right=)`, is that plane by itself; everything else is round. A wall is never guessed from its outline.

## What the light is (binding)

At a place `P` of a drawing whose plane has the normal `n` on the side that is seen:

    seen = c · (fill + Σ lamps  E · face · share)

- `c` is the drawing's own colour there in linear light, its layer finished: text, pictures, blends and groups are mixed first, as they are flat, and lit once. **Paths never multiply the work of light** (`C12-cards`' rule 2).
- **`E` is `C2`'s lamp,** `colour · strength / (1 + (|L − P| / reach)²)`, of a far lamp `colour · strength`. A plain wall and a figure with a form of its own (`fox.set_light(lamp)`) so have the same light from one lamp side by side. It has an end at the lamp itself (the reach is how wide the bright place about it is), falls off with the square of the distance from there, and lamps add up. A lamp that burns twice as strong gives twice the light everywhere, so its share is kept while it flickers.
- **There is no exposure for drawings.** What comes out brighter than white goes the way that every bright drawing goes: into the finish's glow and its bend towards the screen's peak ([the camera page](2026-12-23-c4-one-camera-design.md), "How light above white reaches a screen"). The first stills held each lamp's light below white by itself. That made two lamps at one place weaker than one of twice the strength, and a drawing darker than a solid beside it. Drawn again by the law above, the room is as good at strength 1, and at 3 nothing burns out.
- *In a scene with solids* a drawing that is lit is paper among them: the solids' lamps in their units, one exposure and one look, which is `C12-cards`' rule and stays theirs.
- **`face`: a surface and a picture of a body are not the same.** A surface has its plane's normal, `max(n · l, 0)`. A drawing that stands upright is a picture of something round and takes `(1 + n · l) / 2`, which is what a round thing shows of such a lamp on the average: a lamp beside it lights it by half, one straight behind it not at all. By the plane's normal alone everything beside a lamp is black, and a figure goes out as it walks past one. **Nobody has a form without being given one:** this average is all that a plain drawing gets.
- **Which of the two it is, is said or follows from the words by which it was placed, once for the whole film,** and never from how it stands at a moment: words 9 above. So a door that opens, and a card that begins to turn, don't change what they are made of.
- *The plane and the side.* What faces the camera keeps for light, and for the shadow that it throws, the plane it was laid down on, on the side that its layout's camera saw (`C2`'s `laid_plane`): a camera that goes round it turns the picture and moves no light. What lies on a plane has that plane, and is lit on the side that is seen now, so a door that has swung round is lit on its back.
- `share` is how much of the lamp is seen from `P` past the other drawings: of the disc of a near lamp, or the angle of a far one. One number for all colours; coloured glass waits for an answer of three, on this way and on `C12-cards`' alike.
- The product is taken in linear sRGB, where `C2` takes it, so that a drawing with a light of its own and a plain one beside it have one colour under one lamp.
- *Later, a sheen:* a lacquered floor that takes a little of the lamp in the lamp's own colour, `+ a · sheen · Σ E · share` with `a` the drawing's cover. Without it moonlight on red boards is grey, as in the first still. The light picture below then holds a second colour.

**One drawing, one light.** What is lit is a run of the picture with one answer to three questions: is it lit, by which lamps, and is it a surface or a body. A layer in which these differ (a lamp post with an `unlit` bulb, a figure that has a light of its own among plain things) is so many runs, laid on one another at one distance in the order they are painted. What can't be taken apart, since a blend, a clip or a fade makes one picture of it, has one answer, and naming a part of it is refused by name.

**The order.** A drawing's picture is kept *without* the lamps' light, for layers, planes and planes kept from a key eye alike. The frame multiplies: picture, light, **then the lens**, then the layer's own brightness and opacity, then what lies over it. So a lamp that flickers, a caster that walks and a sun that wanders cost the light, and of plain drawings no path is drawn again. (A drawing with a form of its own has its lamp in its paint, and is drawn again as today.) The light is never in a content's name.

**What belongs together** (`C12-cards`' rule 8, and the lens's): the drawing's place, the light there and what stands before the lamp are of one place in the world and one instant. A pixel is the mean of their product over the lens and the shutter, and never the product of their means, but where one of them is even.

## The question and its answer (binding, with `C12-cards` and `C2`)

*Asked:* a list of places, each with its position, its two sides (the piece of the plane that it stands for), the thing's number and the moment (`light_places.v1`). *Answered:* each lamp's share, and the width of the narrowest shadow's edge that was met (`placed_light.v1`). Who asked doesn't know who answered.

**The share is the mean over the lamp of what all casters together let through.** Not the product of what each lets through: two edges that hide the same half of a lamp leave a half, two that hide one half each leave nothing, and a product says a quarter to both. It would let light in through a closed shutter whose two leaves overlap.

**Two ways to answer:**

1. **By rays** (`C12-cards`, `engine.placed_light`; step 4 of [their page](2026-12-26-c12-drawings-in-the-light.md)): every drawing that casts is a quad that no camera sees, with the drawing's map on it. All casters are met by the same ray, solids too, so the mean is the joint one by itself. It has grain, 32 rays a corner and 16 a pixel. It is the way for scenes with solids, and what the other is judged by.
2. **By means of a drawing's cover** (`C4`), without rays and without grain. From `P`, a piece of the lamp covers a piece of a caster's plane. What that lets through is a filtered read of the caster's cover, from the copy whose blur is as wide as the piece. The copies are the ones by which `C2` throws a figure's shadow (six for each drawing, on `c2/plane-light`). *The joint mean:*
   - One read of each caster for the whole lamp comes first. Where none takes a part of it, or one alone does while the others take nothing or everything, that is the exact answer. It is nearly all of a picture.
   - Where two or more take a part, the lamp is taken in `N` pieces of equal area. In each the casters' shares are multiplied, and the mean over the pieces is the answer. In the room against rays through everything at once, by the room's floor, with 1, 4, 8 and 16 pieces: .0039, .0020, .0015 and .0011 of the lamp off on average, and .25, .15, .10 and .06 at the 99.9th percentile. How many are taken, 8 or 16, the time decides; a contact of two edges is where it shows.
   - A caster's plane can cut the way to the lamp: a lamp that hangs in a card's own plane has half of itself behind the card. So whether the plane lies between is asked of each piece, by its middle, and of the place's own middle, and never once for the lamp.

**For both:**

- *The narrowest edge* is said only where a caster takes a part of the lamp. "No edge was met" (0) and "an edge as sharp as a knife" (1) are two answers; `C12-cards`' code has them apart already.
- *A drawing doesn't shade itself*, nor what lies in its own plane. What stands on a plane begins its shadow at its foot (`C2`'s `_sunk`: its cover is held on a little below its lowest row).
- *What holds the lamp* lets it by: the glass, the hand, the post that the bulb belongs to. That is said by `P.Lamp(bulb)` and is no matter of where planes lie.
- *A card is thin from the side.* A lamp straight above a figure, or beside it in its own plane, sees an edge and gives no shadow. A figure that is drawn round throws one all the same, by a stand-in that no camera sees: `C2`'s few round limbs, or one disc for a jar. The dark under the lamp's own belly in the directed still is such a disc. Until there is a word for it, an author paints a contact shadow as today, a soft shape by `lay_on(bench)`, and it stays under whatever lamp.

## How the frame does it (provisional)

One node, `engine.world_light`, makes **a light picture for each lit run**, on the frame's pixels as the middle of the shutter shows them, as far around the frame as the lens and the shutter look. It is read by one function, `lightAt(run, q)`, for any place `q`, also between pixels. How it is stored is the node's own affair.

1. **Corners** of tiles of 8 x 8 pixels in which the run has cover, margins included. Each takes `E · face` in closed form, asks for the shares, and keeps `fill + Σ E · face · share`: three numbers, however many lamps there are.
2. **Pixels** of a tile ask for themselves where its corners can't answer: they differ by a quarter in a share, or met an edge narrower than twice the tile (`C12-cards`' rule; their trial had no pixel off by more than 5 codes in 17 scenes); or a lamp is so near the tile's plane that its light bends within a tile, which is known from `reach`, the lamp's height over the plane and the tile's size. That last test asks no corner: a bright pool can lie between four dark ones.
3. **The light joins where a picture becomes light,** at three places and one line in each:

| what | where | |
|---|---|---|
| a sharp layer | where the laying reads it (`world_read.slang`, `throughLens`) | |
| a layer that the lens blurs | as its copy is made, before the gather (`lens2d.slang`, `lensLight`) | the copy belongs to the light then |
| a sheet on a plane | as the sheets are laid on one another, before the plane is blurred (`planes2d.slang`, `plane`) | each sheet has its own light |

- **So the lens is exact:** the mean over its disc is of what is lit. In the first draft light was blurred by itself and multiplied in after the lens; a disc half black and half white, lit on the black half alone, came out a quarter bright instead of black, and the room's floor was off by up to 8 codes at the 99.9th percentile. The price is that a blurred layer's copy is made again in frames in which its light changes on it, which costs what a changing figure's copy costs today and draws no path.
- *Later gain:* a light picture on the layer's own coordinates instead of the frame's, and the copy with it, holds while the camera travels and lamps and casters rest. It is behind `lightAt`. Drawings on planes need a level for each distance then, which is why the frame's pixels come first.
- **The shutter.** What is sharp stands still for a frame, in the middle of the shutter: a drawn figure that walks, by the default, and so its shadow too, which keeps them together. Three things are left to move:
  - *the camera:* light, lamps and casters rest in the world, and the light picture is read where the picture is, along its way. Exact.
  - *a lamp, or a caster with `motion_blur=True`:* the light is asked at 2, 4 or 8 moments, as many as keep a shadow's way between two under a quarter of its edge's width. On what rests in the picture their mean is exact.
  - *a run that itself is smeared over the world, or by the camera while a lamp moves:* it needs the light of each instant at each read. The shared sums along the way (`world_shutter.slang`) know no time, so such a run is read by the pixels' own reads, each with its moment's light. Until step 4 it takes the middle's, and that is said here as a miss.
- **Nothing is made where nothing is said:** a scene without an added lamp has no such node, and its bytes and time.

## What the engine draws, and what it costs

*Steps 1 and 2, 2026-12-29.* `examples/clockmaker/lit.py` is the room by an author's words alone: its plain drawings by day, `scene.add(P.Lamp(flame, reach=1.7), P.Lamp(direction=...))`, and with `--directed` the second lamps of the still. `--swing` hangs the lamp from a beam.

**It is the law's picture.** One lamp and the moon at 4 s, beside the same drawings lit by rays (`light.py --flame 1`): .65 of 255 off on average, 8 at the 99th percentile, 27 at the 99.9th. What is off lies on edges of the lamp itself, which has no light and is drawn sharper here; on the snow and the moth, which that script draws another way; and in a thin strip where the bench's shadow ends on the cat, where the lamp of that script stands .007 higher. On test pictures (`LightGpu`), against sums at every pixel: .02 on average on a layer, .005 on a floor, .1 to .2 where hard edges throw shadows, all within one sharp edge's width.

**How the shadows are made.** Every run that is lit is a caster for the lamps that light it; what shines itself, and what a lamp leaves out, throws none.

- *A cover* (`engine.cover2d`, kept as long as the drawing rests; `engine.cover2d.drawn` for one that changes): how much light the drawing stops, by at most 1024 cells along its longer side, each level halved from the one before, and beside the means the least and the most of each cell from the second level on. It is made on the card of the parts that the layer has kept already, so no path is drawn for it. This took the place of `C2`'s six blurred copies.
- *One read* is a parabola through the cells of two levels whose spread is the lamp's piece's: .1 of an edge's step off a disc at the most, and that only where an edge is a pixel or two wide.
- *A tile asks by the pixel* where the least and the most of a caster before it differ and its edge there is narrower than two tiles. So a thin bar between four bright corners isn't missed, which corners alone can't tell.
- *Two edges* before one lamp: 16 pieces of it, as above.
- *What holds the lamp:* a caster in whose own plane the lamp stands lets it by. That follows from where planes lie, and not from what `P.Lamp(bulb)` was given, as this page has it above: a wall in which a bulb is set, and anything else in the plane of the lamp, throws no shadow of it either. It is right for a card, which is thin from the side.
- *What stands on a ground* goes in by four of its cells, so no light comes through under its foot.

**Its time,** an L4, the card's time by pass, the least of 12 to 30 laps, beside other jobs of that machine (a run alone was not made; three runs gave the passes of light within a few percent wherever the card was not crowded). `pld-world2d times 30 1080 lit.pldn 96`:

| ms | 1080p | 2160p |
|---|---:|---:|
| light, no shadows: all of `world_light` | .02 | .03 |
| light with shadows, corners | .34 | .42 |
| which tiles ask | .10 | .28 |
| **pixels of those** (`world_light.inside`) | **2.5** | **4.3** |
| *together* | *2.9* | *5.0* |
| all covers made anew; what rests keeps its own | .84 | .82 |
| the room's drawn world by day, every blurred copy made | 10.6 | 30.7 |
| the same, lit | 14.4, added up | 36.9 |

(The first figures given out, 5.1 and 11.1 ms, were of a lamp that stood half a unit too near the viewer by a fault, since mended: the bench then shaded the cat and more of the floor.)

What it says:

- **Light alone is nothing:** .02 ms at 1080p. That is what the first word to the owner, "under 1 ms", is true of.
- **Shadows cost what `world_light.inside` costs,** the pixels of tiles in which a shadow's edge lies. By reading the code: each of them asks every caster of the scene for every lamp, and again for every piece of the lamp. The tile has just found out which of them lie before it. Handing that on, a list for each tile and lamp, is the first thing to do next; expected to bring it to about 1 ms at 1080p, not measured.
- *Blurred layers whose light changes are copied again* (gather, light and tiles of the lens): in this room as many as a camera that goes ahead has made again without any light.

**In motion** (`--swing`, 8 s at 1080p, every frame's light made anew): the edge of the bench's shadow goes over the boards evenly, the moth's shadow crosses the ceiling without a jump, no grid shows and no surface flashes. To look into: the short dark at the mug's foot comes and goes within a frame or two as the lamp passes over its plane (4.6 to 4.9 s); whether that is the light or what a card must do there isn't known.

**What still differs from the directed still, and why:**

| | what it is |
|---|---|
| the cat and the mug are flatter and paler, no rim, no light on the bench's edge | a missing step: forms (step 5) |
| no dark under the lamp's foot | a missing step: the stand-in |
| the moon's patch on the boards is greyer | a missing word: a sheen |
| the lamp moves within the shutter, and its light doesn't | a missing step: moments (step 4) |

None of these is a fault of what is built. *Known faults:* a layer that is see-through as a whole and has several runs shows one through the other; only the frame loop draws this light, as it alone draws layers in the world, and any other path of a package refuses it by name; `fill`'s colour has no word yet, only `scene.core.fill_color` (`scene.light["fill"]` is on another branch).

## What it was counted to cost

*Counted in the room,* on the exact shares: its 15 lit layers cover 1.34 screens. At 1080p that is 46,000 corners, and 128,000 pixels ask for the lamp and 74,000 for the moon; at 4K 180,000 corners, 302,000 and 185,000 pixels.

*Counted at every pixel* (`reach.py`), a caster only where the way to the lamp goes through its drawing's box, at 4 s and 1080p; priced by `C2`'s measured times, which are the first item below:

| of the directed still | screens it lights | with a caster on the way | further casters | ms at 1080p |
|---|---:|---:|---:|---:|
| the lamp | 1.33 | .39 | .14 | .80 |
| the moon | 1.34 | .73 | .40 | 1.06 |
| the lamp again on cat and bench front, no shadow | .07 | | | .03 |
| warmth on two walls, no shadow | .46 | | | .18 |
| the rim on the cat, no shadow | .01 | | | .01 |
| **all, asked at every pixel** | | | | **2.1** |

At 4K, by the same page's times there, 7.4 ms. That is what the room costs if corners save nothing, and it is an engine's time for the same reads. The corners ask at a seventh of these places. What is on top of either: the copies of blurred layers, made again as their light changes (this room has some ten), and the light picture's own passes. **So the honest word is 1 to 3 ms at 1080p until the engine has drawn it.**

*Measured, of others' work that this rests on, both on an L4:*

- `C2`'s light between planes, which asks at every pixel of what is lit, one read for each caster ([its page](2026-12-28-c2-plane-light.md)): for a frame filled once, a near lamp .4 ms at 1080p and 1.6 at 4K, the first caster .6 and 1.9, each one more .1 to .3. A caster's row of blurred copies, made anew as its drawing changes: about 1.5 ms at 1080p, processor and card together.
- `C12-cards`' rays: 483,000 pairs of place and lamp, the hardest of a view, in 2.5 ms, 16 rays each.

*Not measured, only worked out from those two* (for each pair a third of a ray place's time). The landscape of 18 layers takes, without light, 1.7 ms on an average frame at 1080p with 2.8 screens laid and 5.9 on the busiest with 7; at 4K 21.8 and 58:

| on an L4, one lamp | pairs that ask | to ask | to read while laying | together |
|---|---:|---:|---:|---:|
| the room, two lamps, 1080p | 290,000 | .5 ms | .1 | **.6 ms** |
| the room, two lamps, 4K | 850,000 | 1.5 | .4 | **1.9** |
| landscape, average frame, 1080p | 370,000 | .6 | .1 | **.7** |
| landscape, busiest, 1080p | 930,000 | 1.6 | .4 | **2.0** |
| landscape, average frame, 4K | 1,000,000 | 1.8 | .5 | **2.3** |
| landscape, busiest, 4K | 2,600,000 | 4.5 | 1.5 | **6** |

Not in it: the copies of blurred layers that are made again as light changes on them, and the lamp in pieces where two shadows' edges meet. Asked at every pixel instead, the busiest frame at 1080p would take about 7 screens times 1 ms and .2 for each caster more, some 15 ms: that is what corners are for. Steps 1 and 2 below replace this table by the engine's own times.

**Why not a light in each drawing's paint** (`C2`'s way, which needs no new node: every plain drawing gets a `FormPaint` with the plane's form). It is the right thing for a figure, and the wrong one for a whole scene: each shape carries its light, so a street of 1,700 stones under two lamps and four casters goes past the 16,384 pictures a pass takes; the light is in the content, so a flickering lamp draws every wall again; and text and pictures have no such paint.

## Where its structure caps a film

- *Flat things have flat light.* A figure has no lit and dark side unless its author asks for a form. That is the same slot as `C12-cards`' step 5 (a normal in the picture) and `C2`'s form: `cat.set_light(...)` is there today, and gives the rims in the painted room. **A form for what is lit plainly, swelled from its outline, is wanted next,** by a word of the author's: in the directed still the cat, the jar, the cup and the clock have one and the bench's front has rounded edges, and that is a good part of why it looks better than the plain one.
- *Light goes one way.* A bright floor gives nothing back to who stands on it, and a wall nothing to the next: `C2`'s given light is that, for lit drawings. The second lamps of a film's lighting artist stand in for it, as in the script above.
- *No sheen yet,* and so no gloss of a lamp on a drawn floor (above).
- *No light in the air.* The glow round the flame is a drawing (`glow=True`). A shaft of light through a window needs the lamp's share along the camera's ray, which this question answers for a place in the air as well; not planned here.
- *A shadow is as sharp as the caster's map,* 1024 cells along its longer side to begin with. So the edge of a wall 16 wide is soft by 5 cm, and light would come through as a line along its foot: what stands on a ground has its cover held on below its lowest row (`C2`'s `_sunk`).
- *Cards have no thickness.* Light from straight beside or above, and contact, come from a form or a stand-in that somebody gives, or from nothing.
- *A drawing that is painted in light* (the market's paintings, with their sun) takes a lamp badly: a lantern may add to it, but its painted shadows stay.

## Does the 3D scene's word serve as it is?

| what the painted room has | word | serves? |
|---|---|---|
| warmth on a wall far behind the lamp | a second lamp, `casts_shadows=False, only=[wall]` | as it is |
| the cat taken out of the bench's shadow | `exclude=cat`, and a lamp for it alone | as it is |
| the glow in the air round the flame | `glow=True` on the drawing; the finish's bloom. `P.Halo` and `P.Haze` are 3D's | drawings have their own |
| the moon's rim on the cat's back, the light on the bench's edge | a form on a flat drawing | `set_light`'s for one figure; for the plain light open, above |
| the dark under the lamp's foot | rays give it for a round belly, none for the flat card | a stand-in: open |

## Order, and who builds what

1. **The frame's factor, without shadows** (`C4`). The lamps, the fill and each run's answers in the frame's description; `engine.world_light`; the three places where light joins; `scene.add(lamp)` in a drawn scene. Judged against the same sum worked out at every pixel, sharp, blurred by the lens and on planes; timed on an L4 with the landscape of 18 layers. The room without shadows is its first picture.
2. **Shadows by means of cover** (`C4`, on `C2`'s blurred copies from `c2/plane-light`), first with one read for each caster, then with the lamp in pieces. Judged against `share.cpp`'s rays in the room, at a shutter of two leaves that opens, and beside a lamp in a card's own plane. The first engine frame is laid beside the directed still, and three beside the clip.
3. **Shadows by rays** (`C12-cards`, with step 4 of their page: a drawing's map, the quad that no camera sees, for a layer of a drawn world as for a card). `engine.world_light` then writes its places as `light_places.v1` and reads `placed_light.v1`; `C4` builds that reader. A preset fixes which way a render takes. This is also where solids and drawings stand in one scene.
4. **Moments** (`C4`): a lamp that moves, a caster that is smeared, and what is smeared in light that moves.
5. **Forms** (`C12-cards`' step 5 with `C2`): normals swelled from an outline, by an author's word, taken into `face` at the pixel; the stand-ins that throw a round thing's shadow.

1 begins now and waits for nobody. 2 waits for `c2/plane-light` to be on the line. For an author 1 is half a thing, so the two are landed together; 1 alone only gives the engine's first times. 3 can go on beside both.

**What must be true at the end.** A scene without an added lamp has its bytes and its time. Against rays through the same planes a still is within 2 codes of 255 on average and 6 at the 99.9th percentile, softened layers included. Nothing jumps as a figure passes a lamp, as the camera passes a layer, as a shutter closes, or where a tile's corners hand over to its pixels, looked at in motion. A shadow begins at the feet and has no step where floor meets wall. The lamp's flicker redraws no kept picture.

## What the architectural read changed (2026-12-28)

| the draft | now | because |
|---|---|---|
| each lamp's light held below white by itself | `C2`'s law, lamps add up, the finish bends what is too bright | one lamp meant two things: beside a lit figure, beside a second lamp, beside a solid |
| light blurred by itself, multiplied in after the lens | light multiplied in before the lens | the product of two means is not the mean of the product |
| casters' shares multiplied, near ones joined first | the mean over the lamp of what all let through, by pieces of the lamp or by rays | light leaked through overlapping edges, and the joining switched as two planes drew apart |
| a caster is asked once whether it is between | asked of each piece of the lamp | a lamp in a card's plane has half of itself behind it |
| one light for a finished layer | one for each run with one answer | an `unlit` bulb in a post, a rug that is excluded |
| "upright" by how it stands | said, or by the words that placed it, for the film | a door would change its stuff as it starts to move |
| corners on the frame alone, tested by their shares | margins too, and a test of how near the lamp is | an entering trail had no light, a pool between four corners none |
| a smeared run reads the middle's light | sharp things and their shadows stand together in the middle; what is smeared in moving light is a step of its own | a fixed shadow would have travelled with the figure that crosses it |
| glass by channel | left for an answer of three numbers, on both ways | `placed_light.v1` holds one |
