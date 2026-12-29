# Light between drawings that stand apart in the world (C2)

Child of `C2`, beside [a drawing's ground](2026-12-26-c2-ground.md) (light in the space that a painter's eye sees) and `C4`'s [layers](2026-12-24-c4-world-layers-engine-design.md) and [planes](2026-12-24-c4-leaning-layers-design.md) in the world. Built on `c2/plane-light`.

## Purpose

A drawn world has a floor under the camera, people at their distances, a wall behind them, lamps among them, and a camera that travels through. Until now light knew two spaces and never both: the picture's own plane, or the room that a painter's eye sees. A shadow in a multiplane shot was a shape that its author laid on the floor and moved by hand, frame after frame, and a lamp between two figures lit both from the front.

**The primitive: a layer is a plane in the world, for light as for the camera.** What is lit takes a lamp from where that stands for its plane, whichever way the two face. What throws a shadow stands in the plane that it is drawn on, and whoever it falls on, a floor, a wall, a figure, looks through that plane to the lamp. A shadow so goes over the floor, up the wall and over whoever stands between, and moves with whoever walks, by nothing that an author says and with no number that follows the camera.

What it opens: any multiplane shot in one light, with its shadows; a street under lamps through which the camera goes; a door that opens before a lamp and lets its light over the floor; a forest at evening whose trunks throw their bars towards us; a stage of paper with light behind it; a room of drawn walls, table and ceiling round a lamp. The next things to build on it have their place now: light that a bright floor gives back to who stands there, and light that a window of the picture throws into the room.

## Scripts

```python
floor.lay_flat(below=1.6)                                  # drawn from above
ground = P.Ground(below=1.6)
girl.stand_on(ground, at=(-1.2, 6)), boy.stand_on(ground, at=(1.2, 11))
wall.stand_on(ground, at=(0, 14))
post.stand_on(ground, at=(0, 8.5))
lamp = P.Lamp(post["bulb"], reach=5)                       # it burns where the bulb is

floor.set_light(lamp, casts=[girl, boy])
wall.set_light(lamp, form=P.Flat(), casts=[girl, boy])
girl.set_light(lamp), boy.set_light(lamp)                  # it is behind her and before him
scene.play(camera.animate.travel(4), girl.animate.stand_on(ground, at=(2, 9)))

road.at_distance(below=1.6)                                # painted in perspective: the same words
road.set_light(sun, casts=girl)

room = P.VGroup(floor, girl).at_distance(12)               # a painting with a horizon of its own, `form=P.Ground(-2.6, horizon=.9)`
```

No word is new.

- **What lies on a plane is level there**, `lay_flat`, `lay_on`, `at_distance(below=...)` and its sisters, without `form=`. A wall that stands says `form=P.Flat()`, as before. `form=P.Ground(below=1.6)` may be said of what lies on that ground and is refused elsewhere.
- **A lamp is where it burns.** `P.Lamp(bulb)` is in the plane of a bulb that stands in the world, and goes with it, as soon as it lights something in another layer, on a ground or at a plain distance; it needn't be added to the scene; `lamp.stand_on(ground, at=(3, 12), above=2.4)` and `lamp.at_distance(12)` place one that is not drawn. `front=` is 0 there unless said: the 1.5 that a lamp of a flat picture stands before it is for lighting what is drawn in its own plane. A lamp that has no place is refused where it lights a floor.
- **A direction is said of the picture** in which the camera first stands, `x` to the right, `y` up, `z` towards us, for all that it lights, the floor too.
- **Shadows gain .015 of a unit for each unit they come** where nobody said `soft=`, and not the .04 of a painted ground: a wall is there many times as far off as a painter puts one, and at .04 a man three metres before it was a cloud on it.
- **A wall that stands on a ground of the world is even**, without brush marks, unless its `stuff` is said: marks are laid as one looks at a picture, and tore the soft edge of a shadow to blocks.
- **`casts=`** names what throws its shadow, as on a painted ground. Walls don't stop light by themselves; `casts=wall` has one do it, and an opening cut in it lets light through, with glass in it by `clear`.

## How it is found

- *Where.* The evaluator has a plane for every layer (`laid_plane`), by the layout and `Distance` and not by the camera since. `lamp_in` takes a lamp into the plane of what is lit; that was there.
- *The shadow.* `FormCaster.stands` was a sheet in the coordinates of what is lit, written for each surface. It may now lie in another layer: it is then the plane `z = 0` of the thing's own layer, its places drawn where they are, one Form for each lamp whatever the shadow falls on. The evaluator takes its rows through the way between the two planes (`space_between`) into the numbers that the renderer had already. So CPU and GPU read what they read before: no shader, no kernel and no word of a table is new.
- *At the foot.* The picture by which a thing throws its shadow has an edge as soft as three of its at most 1024 cells, and light came in under a wall by half of that, a bright line along its foot. The lowest place of what stands so goes four thousandths of its size into the ground, and its highest stays.
- *As a painter saw it.* What is painted in perspective lies on its plane as a floor of `P.Ground` does, by the eye of its layout: `FormShape.Plane`, whose numbers follow from the plane and the first camera. It may be lit and may throw a shadow.
- *Two sides.* A plan is lit on the side that its layout's eye sees: a ceiling from below, a door on its front until it has opened past its edge, and then on its back.
- *Where another layer's thing falls on what has shadows within its own drawing,* the picture of the thing alone counts there and not its round limbs, which would take over the other shadows' reach.

## Where the light of a whole scene joins

A lamp over a whole layered scene (`scene.set_light(lamp, ...)`, `C4`) lights drawings that nobody called `set_light` on. They take these shadows by the same records, for nothing about a caster is of who receives it: one Form of its plane for each lamp, one row of blurred pictures.

- *Whole:* a drawing without a light of its own is given one as the compile begins, a FormPaint over its own colours whose form is the plane it is on, with the scene's casters in `Lit.named`; `light/depth.py` does the rest. The spread of its stops and how much a near one takes more are the word's to say.
- *As a pass over a layer's finished picture* (text, images, whole groups): the question "how much of this lamp reaches this place" is `lamp_in` and `caster_of` for a node whose form is the plane `z = 0`, then `onSheet` and the sheet's read (`ground.h`, `FormReader.sheet`), which need a place, a way and the casters' table. What is missing is that table written for a layer instead of for a draw.

## How a shadow is made fast

A sheet between a lamp and what it lights is read through a row of blurred pictures of it. Three things about that row follow from where the lamp, the sheet and what is lit stand, and the frame now knows them before it draws. The first two leave out what gives nothing, so they change no bit. The third changes a shadow by less than a step of 8 bits: over random scenes with several shadows on one another at most .46 of a step, and against a blur worked out in closed form it is off by at most .53 where a picture drawn for itself is off by .72.

- **What a shadow can reach** (`reach.h`). From a pixel through the plane it shows, along the way to the lamp, to the sheet and into its picture is one projective map, so a cell of pixels goes to the hull of where its corners go; the blur there lies between two bounds of the same kind. With the picture's own bounds, its blur's reach and a pixel's footprint, a quadtree over what the draw covers gives for each lamp the cells where the sheet can be read at all, and the least and the largest blur that any of them asks for. A cell's list names its sheets as it names the capsules (`LIGHT_CAST`: capsules in the lower half of the count, flat things in the upper), so where no shadow can fall a pixel is lit and nothing more; and of the row only the pictures between those two blurs are made. A shadow that falls outside the frame makes none.
- **A plane's drawing is like another.** A layer on a plane of the world was drawn by the general kernel as soon as a shadow fell on it, and carried its casters' pictures to the card with every frame, made by the processor where the figure moves. It is now lit by the kernel that lights a flat wall, whose place is found through the plane; and its pictures lie where all others do: `DrawnCards::keep` puts those that stand into the card's memory once, and those that change are drawn there (`engine.cards2d` reads `engine.soft2d`).
- **A softer picture is made from a sharper one** (`CellsJob::sharper`, `engine.soften2d`). A Gaussian of a Gaussian is one, so what the sharper one's blur leaves to do is all there is: no content is drawn again, and no path is binned. Its cells are 2, 4 or 8 of the sharper one's along each side, on the same grid; the sharper one is so smooth over a cell (its blur is three of them wide) that the mean over every third cell is the whole integral to 5 parts in 10 million. The first with cells of its own space is the root for the next three octaves, those are for the three after them, so a row of twelve takes two rounds. Integers all through and one rule for processor and card, so the two agree to the bit.

What it opens beside shadows: any picture that is blurred by several widths, a glow in rings, depth of field over a kept layer, a mist, can name a sharper one of the same content; and what a cell can reach is asked of the map alone, so light through a window or a stained glass, and any later thing that is looked up through a plane, is left out by the same few lines.

**Where it caps reach, and the next gains.**

- **A lit figure between two poses** (`Transform(as_one=True)`) is the dearest thing left: about 10 ms a frame as a film at 1080p and 15 to 18 at 4K. Frame by frame from the package, a figure of some ninety lit shapes takes 77 ms at 1080p and 245 at 4K while it changes, 2.5 and 8.3 while it stands, and 2.3 and 9.0 while it changes unlit. Nearly all of that is the pictures that its light is read from: each lit part has its own row of them, and every row is made anew in every frame (4.8 ms of the card for the levels, 1.8 for the covers and 1.1 for each blur's pass at 4K, and most of the processor's time). What it would take: the light's pictures of a moving body asked for once for the body and not for each part; then the softer ones from the sharper, as for shadows; and the outline of a part that only moves with the body kept as a picture and moved. Expected: a third of the time or less. Not built, and why a part that only moves counts as changed was not looked into.
- What is lit must be a plane, or the page: on a figure's own round form a sheet is still read by every pixel, for its places aren't one projective map. Bounds of the form's height would do, with a cell's hull grown by it.
- The sharpest picture of a row is always drawn from its content, since its cells follow the frame's pixels.
- Colours that are blurred in linear light are drawn anew for each width.
- `DrawnCards::keep` copies the lists of a layer's draws when its pictures move into the card's memory, in each frame that draws it.

## What it costs

Measured on an L4 with nothing beside it: films of 300 frames by the frame loop, from the package to the finished video, sharp, warm. The camera travels; a floor from above and a wall fill the frame, and the figures stand in it. Milliseconds a frame, the median of six runs in three processes, before shadows were made fast and after, by turns on the same card:

| | 1080p before | after | 4K before | after |
|---|---:|---:|---:|---:|
| nothing is lit | 1.24 | 1.25 | 3.66 | 3.66 |
| floor and wall lit by a near lamp | 1.57 | 1.62 | 5.29 | 5.28 |
| and one figure's shadow on both | 2.04 | 1.70 | 7.15 | 5.58 |
| and both figures' | 2.15 | 1.79 | 7.54 | 5.94 |
| and both figures' drawings change in every frame | 9.06 | 3.12 | 16.7 | 8.04 |
| four figures round a lamp, themselves lit, and all change in every frame | 13.5 | 4.37 | 27.8 | 9.78 |
| light through a window over a painted room, and one who walks in it | 2.56 | 2.61 | 6.15 | 5.57 |

So a shadow on floor and wall costs a tenth of a millisecond at 1080p and .3 at 4K, where it cost .5 and 1.9; and a figure whose drawing changes about .7 at 1080p and 1 at 4K, where it cost 3.5 and 4.6. What is left of 4K is mostly the light of the ground itself, 1.6 ms.

The pictures by the two, still by still (five scenes and a window's light, three moments each, both sizes): no channel of any pixel is off by more than one of 255, and in the most crowded frame one pixel in 2700 is off at all; under the window's soft light one in 200.

A layered film without light costs what it did: 1.21 ms before and after at 1080p and 3.45 at 4K, by turns on the same card, each engine in a process of its own. (A process of either engine is by chance one that takes .8 ms more for every frame, before this change as after.)

## Where it caps reach

- A figure is a sheet. Light along it sees the few round limbs that stand for it, as on a painted ground, and those have no profile.
- A layer keeps its kind for the whole film: one that is in the world for a time and flat for another (`at_distance(None)`), or whose painted perspective moves as a whole, is refused where it is lit on a plane or throws a shadow into another layer.
- A layer that faces the camera keeps for the light the plane it was laid down on. Under a camera that goes round it, it turns to face that and its shadow doesn't.
- A plan is lit by the side that is seen from where the camera first stands, so a camera that flies round a wall to its other side sees the front's light there, which is a wrong picture. **The next gain:** the side by where the camera is now. In `lying` that is the eye now for the eye then; what it asks for is that the light of a plan waits for the camera (`reads.cpp`, `lies`), and then a floor whose light stands still would be lit anew in each frame of a travelling shot. So only a layer through whose plane the camera's way leads should wait, which is known as a package is opened.
- The edge of a shadow is at least .3% of its thing's size soft: 5 cm for a wall that is 16 wide. A door that just fills its opening so lets a faint seam of light through at its sides; let it overlap by that much.
- A crisp shadow of what is round-limbed swells a little over its limbs, for these have a thickness, as on a painted ground.
- A frame of `coverage2d` holds 16384 pictures, and each lit shape counts its casters' for itself: a floor of about a thousand separate stones in one lamp with two casters is refused by the frame loop. One shape for each colour of stone is drawn, and faster.
- What several things let through is multiplied. Where the soft edges of two of them fall on one another that is too dark, in `C4`'s room by up to a quarter of the lamp; its [light over a whole scene](https://github.com/SSFSKIM/Palladion/blob/c4/world-light/docs/doperpowers/specs/2026-12-28-c4-light-in-drawn-worlds-design.md) asks a lamp in pieces there, and the same cure would do here.
- One light is read for a pixel: where the foot of a wall covers half of one, the other half is the floor's light in its middle.
- What moves in a floor painted as seen is refused: its light goes by where it was drawn.
- `through=` and `behind=` of a lamp are of the picture, and refused where it lights a plane, what stands on a ground of the world or what takes a shadow from another layer: cut the opening into the wall.
- A painted room (`P.Ground(y, horizon=...)`) is one layer with all in it. What stands in another layer and it don't light one another.
- Cards of a 3D scene (`P.InWorld`) get light and shadow from its lamps as surfaces do ([drawings in the light](2026-12-26-c12-drawings-in-the-light.md)), so nothing is built for them here.
- No light is thrown back by what is lit in the world. A painted room at a distance keeps [the light that its surfaces, its screens and its sky give](2026-12-27-c2-given-light.md), within its one layer; a picture that shines at another distance, and a picture or a sky over what lies on a plane, are refused by name. **The next gain** is one WideLight for the whole layered world. The engine's sum asks no more of a sheet than its plane, where its places are drawn and its picture, and `space_between` has these for any two layers already; so what it takes is the room's space in the world, its sheets named by their layers (`WideGiver.on_layer` and `WideStopper.on_layer`, reserved in the package), a field that is kept while only the camera moves, and in the SDK rooms that go by a ground of the world. A sky over a floor there comes first: its light is one colour but for what stands on it.

## What must be true at the end

- Each script draws, on both GPUs and on the CPU alike, and each frame alone is the film's.
- Against rays traced in numpy through the same planes, the borders of light on a floor, a wall and a painted road are within a pixel, as the camera moves and as a figure walks. (Drawn at 960 x 540 for a floor from above and one painted as seen, with a lamp far away and one near, at three moments each: no place of a border is a pixel off in ten of the twelve, and in the two where a near lamp enlarges a man two and a half times on the wall it is under two, within the softness of that edge. The thrower was a flat outline without its round limbs, which would give it a thickness, and the traced one goes as far into its ground as the engine's does; its own pixels and two round them were left out. Drawn before the review's changes and the merges with the landing, none of which touch that arithmetic.)
- A shadow begins at the feet, and has no step where the floor meets the wall.
- Nothing jumps as a figure passes a lamp or the camera passes a layer.
- A film without light between layers has the bytes it had.
