# The camera travels into a painting (C2)

Child of `C2`, on `C4`'s [planes in the world](2026-12-24-c4-leaning-layers-design.md), beside [a drawing's ground](2026-12-26-c2-ground.md) and [light between drawings in depth](2026-12-28-c2-plane-light.md). Built on `c2/into-painting`. **No schema change, no shader.**

## Purpose

One painting, made in perspective from one place, becomes a space that the camera moves through: the street's walls pass by, its floor runs under us, the lamp post stands free of the house behind it. Studios paint nearly all of their backgrounds this way (camera projection). With generated pictures it is the shortest way there is from one good image to a shot.

**The primitive: a painter's eye, and surfaces found by what is drawn on them.** A picture made in perspective says of each of its places in which direction it was seen. It doesn't say how far away it was. That is all an author adds: this is level ground, there a wall has its foot, this stands upright on the ground. Each place of the picture so has one place in the world, and *the frame seen from the painter's eye is the painting*, whatever was said. A wrong word is seen only as the camera moves.

Half of it was there. `C4`'s layers "as seen" are laid on a plane by the rays of the first camera, which is the projection. What it lacked: the camera at the painter's eye, planes by drawn places in place of distances that nobody can read off a painting, one picture cut into surfaces without seams, and what was behind what is taken out.

## Scripts

```python
street = P.Painting("street.png", horizon=(.4, .8), below=1.6, behind="street_empty.png")
scene.camera.stand_where_painted(street)

ground = street.ground                                       # 1.6 under the eye: the scale of all
road  = street.cut(P.Polygon(...)).at_distance(on=ground)
left  = street.cut(P.Polygon(...)).at_distance(on=ground.wall((-3.1, -2.4), to=(-.6, .1)))
cart  = street.take_out(P.Polygon(...)).stand_on(ground)     # it was before all that; behind it the empty street
sky   = street.cut(P.Rectangle(...)).at_distance(500)
scene.add(sky, left, road, cart)

poster.lay_on(ground.wall((-3.1, -2.4), to=(-.6, .1)))       # drawn face on, in units along the wall's foot and up
girl.stand_on(ground, at=(.6, 7))                            # who wasn't painted, in her own size
road.set_light(lamp, casts=[cart, girl])                     # the light of drawings in depth, unchanged
scene.play(scene.camera.animate.travel(6))
```

A painting in code, or an imported SVG, whose parts are drawn whole, needs no `P.Painting`: `ground = P.Ground(below=1.6, horizon=.8)`, `scene.camera.stand_where_painted(ground)`, `art["houses"].at_distance(on=ground.wall(...))`.

## The words

- **`P.Ground(below=1.6, horizon=(x, y), eye=10)`**, a ground both painted and in the world. Its places are those of the picture (`wall`, `level`, `through`, `stand_on(ground)`), its plan is counted in units from under the camera (`at=(3, 12)`, `lay_on`). `eye` is how far before the picture the painter stood, in the units it is drawn in, as on a painted ground; `eye=(-9, 12)` says it by the two places of the horizon towards which the sides of a house run, for lines at right angles meet there: `eye² = (x − x₁)(x₂ − x)`.
- **`ground.wall(a, to=b)`**: upright, over the line from `a` to `b` in which it is seen to stand on the ground. `ground.level(at=p, on=wall)`: level, through what is drawn at `p` on another surface: a ceiling, a balcony. `ground.through(p, q, r)`: through any three, each a place of the ground or `surface.place(x, y)` of another surface: a roof, a stair, a ramp, a hillside. Surfaces are so found one from the other, as one constructs in perspective, and a camera that stands elsewhere moves none of them against the rest.
- **`camera.stand_where_painted(it)`**, or `(horizon=, eye=)`: where the camera first stands, the picture is seen as painted. It is the lens's shift and its angle, so upright walls stay upright. A piece on such a ground under another camera is refused with that line to write.
- **`P.Painting(picture, horizon=, below=, eye=, height=8, behind=)`**: a picture file, an array, or a drawing. `.cut(outline)` is what is painted there. `.take_out(outline)` lifts a thing off: it gives the thing, and wherever it was, all that is cut shows `behind`. `outline` is a shape in the scene's places, `street.at(px, py)` gives one for a pixel, or a picture as large as the painting, light where the thing is.
- **`behind`** is the painting without what is taken out: a second picture of the same size, or a `P.Painting`, from which more may be taken: near, middle, far. **Nothing is invented there.** `take_out` without it is refused by name. What neither picture has and no surface covers is open, and the scene's background shows: a hole is seen at once, a smear is not.

## How it holds

- **The home frame is the painting.** At an outline the pixel of the painting is itself a mixture, `C = aF + (1 − a)B`, of the thing and of what is behind it. With `B` painted, `F` follows. So a thing that is taken out carries no fringe of its old background when it moves, and laid back on `B` it is `C` again. In light, as layers mix.
- **No seams.** Two surfaces that meet, floor and wall, are each cut .015 of a unit wider (two pixels of 1080), and carry the same painting there. In space each goes on behind the other. Edges that a thing has against what is behind it are in its own pixels, and are not widened.
- **What lies on a plane is read as `C4`'s planes read any drawing:** averaged in light, over the ellipse of the pixel where it is seen aslant. Where the camera comes near, a pixel of the painting grows; a finer picture of the place, `at_distance(on=wall)` over it, is the cure.

## What it opens

Any painting as a set: a street, a hall, a valley; a generated picture as the first frame of a shot whose camera is ours and exact; people and 2D figures who walk about in it, in its light, casting shadows over its walls; an insert into a wall of it, a screen that runs, a sign that is redrawn. `through` and `place` serve drawings in code as well.

**On 3D geometry** the same primitive is a paint: *colour at a world point `p` is the picture at `Q p`*, `Q` the 3 × 4 matrix of the painter's eye, divided for each pixel, and `behind` where the point is hidden from that eye. It asks two things of a material: a picture read by a projective place in the world in place of `uv`, and one depth map from the eye, made once. `Eye.rows` in `ground.py` is `Q` already; `P.Painting` holds the pictures. So `P.Mesh(color=street)` can come with `C5`'s and `C12`'s materials, a projected form for what planes don't tell: rocks, a carriage, terrain. Not built here.

## Where it caps reach

- Flat surfaces only. What is round is a card until the 3D paint is there, or a bent picture.
- One painter's eye for each scene, and the camera first stands there. Two paintings with one horizon stand in one world; a painting that hangs in a room and is then entered, or a second eye for more detail, needs `Stand`'s layout by another eye than the first camera's: a record of nine numbers in `WorldLayer`.
- The painting's upright lines are parallel (one or two vanishing places). A third, for a look up a tower, is the camera's `elevation`; the ground then goes by the drawn horizon as before, and `horizon=` says where level is drawn.
- The painting's own light and shadows are in it. Light added is over it.
- Standing things face the camera, as all cards do; a turn of more than some 20 degrees shows it.
- What an author marks is as good as the outlines and the second picture. An engine that finds them by itself is not part of this.

## What must be true at the end

- From the painter's eye the frame is the painting: within 1 code in flat places, and no line at any seam.
- As the camera moves, every surface's drawing is where rays traced from the painter's eye have it, within a tenth of a pixel; no seam opens, no fringe shows.
- A street, a landscape and an interior, judged in motion. Film times beside those of the same layers that are not cut from one picture.
