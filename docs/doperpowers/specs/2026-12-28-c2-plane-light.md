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
- **A lamp is where it burns.** `P.Lamp(bulb)` is in the plane of a bulb that stands in the world, and goes with it; `lamp.stand_on(ground, at=(3, 12), above=2.4)` and `lamp.at_distance(12)` place one that is not drawn. `front=` is 0 there unless said: the 1.5 that a lamp of a flat picture stands before it is for lighting what is drawn in its own plane. A lamp that has no place is refused where it lights a floor.
- **A direction is said of the picture** in which the camera first stands, `x` to the right, `y` up, `z` towards us, for all that it lights, the floor too.
- **`casts=`** names what throws its shadow, as on a painted ground. Walls don't stop light by themselves; `casts=wall` has one do it, and an opening cut in it lets light through, with glass in it by `clear`.

## How it is found

- *Where.* The evaluator has a plane for every layer (`laid_plane`), by the layout and `Distance` and not by the camera since. `lamp_in` takes a lamp into the plane of what is lit; that was there.
- *The shadow.* `FormCaster.stands` was a sheet in the coordinates of what is lit, written for each surface. It may now lie in another layer: it is then the plane `z = 0` of the thing's own layer, its places drawn where they are, one Form for each lamp whatever the shadow falls on. The evaluator takes its rows through the way between the two planes (`space_between`) into the numbers that the renderer had already. So CPU and GPU read what they read before: no shader, no kernel and no word of a table is new.
- *As a painter saw it.* What is painted in perspective lies on its plane as a floor of `P.Ground` does, by the eye of its layout: `FormShape.Plane`, whose numbers follow from the plane and the first camera. It may be lit and may throw a shadow.
- *Two sides.* A plan is lit on the side that its layout's eye sees: a ceiling from below, a door on its front until it has opened past its edge, and then on its back.
- *Where another layer's thing falls on what has shadows within its own drawing,* the picture of the thing alone counts there and not its round limbs, which would take over the other shadows' reach.

## Where the light of a whole scene joins

A lamp over a whole layered scene (`scene.set_light(lamp, ...)`, `C4`) lights drawings that nobody called `set_light` on. They take these shadows by the same records, for nothing about a caster is of who receives it: one Form of its plane for each lamp, one row of blurred pictures.

- *Whole:* a drawing without a light of its own is given one as the compile begins, a FormPaint over its own colours whose form is the plane it is on, with the scene's casters in `Lit.named`; `light/depth.py` does the rest. The spread of its stops and how much a near one takes more are the word's to say.
- *As a pass over a layer's finished picture* (text, images, whole groups): the question "how much of this lamp reaches this place" is `lamp_in` and `caster_of` for a node whose form is the plane `z = 0`, then `onSheet` and the sheet's read (`ground.h`, `FormReader.sheet`), which need a place, a way and the casters' table. What is missing is that table written for a layer instead of for a draw.

## What it costs

PENDING

## Where it caps reach

- A figure is a sheet. Light along it sees the few round limbs that stand for it, as on a painted ground, and those have no profile.
- A layer that faces the camera keeps for the light the plane it was laid down on. Under a camera that goes round it, it turns to face that and its shadow doesn't.
- A plan is lit by the side that is seen from where the camera first stands. A camera that flies round a wall to its other side sees it lit as from the front.
- What moves in a floor painted as seen is refused: its light goes by where it was drawn.
- `through=` and `behind=` of a lamp are of the picture, and refused where it lights a plane: cut the opening into the wall.
- A painted room (`P.Ground(y, horizon=...)`) is one layer with all in it. What stands in another layer and it don't light one another.
- Cards of a 3D scene (`P.InWorld`) get light and shadow from its lamps as surfaces do ([drawings in the light](2026-12-26-c12-drawings-in-the-light.md)), so nothing is built for them here.
- No light is thrown back by what is lit.

## What must be true at the end

- Each script draws, on both GPUs and on the CPU alike, and each frame alone is the film's.
- Against rays traced in numpy through the same planes, the borders of light on a floor, a wall and a painted road are within a pixel, as the camera moves and as a figure walks.
- A shadow begins at the feet, and has no step where the floor meets the wall.
- Nothing jumps as a figure passes a lamp or the camera passes a layer.
- A film without light between layers has the bytes it had.
