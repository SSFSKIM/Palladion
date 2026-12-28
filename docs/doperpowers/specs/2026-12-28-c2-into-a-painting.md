# The camera travels into a painting (C2)

Child of `C2`, on `C4`'s [planes in the world](2026-12-24-c4-leaning-layers-design.md), beside [a drawing's ground](2026-12-26-c2-ground.md) and [light between drawings in depth](2026-12-28-c2-plane-light.md). Built on `c2/into-painting` (`python/palladion/painting.py`, `ground.py`). **No schema change, no shader, no C++.**

## Purpose

One painting, made in perspective from one place, becomes a space that the camera moves through: the street's walls pass by, its floor runs under us, the lamp post stands free of the house behind it. Studios paint nearly all of their backgrounds this way (camera projection). With generated pictures it is the shortest way there is from one good image to a shot.

**The primitive: a painter's eye, and surfaces found by what is drawn on them.** A picture made in perspective says of each of its places in which direction it was seen. It doesn't say how far away it was. That is all an author adds: this is level ground, there a wall has its foot, this stands upright on the ground. Each place of the picture so has one place in the world, and *the frame seen from the painter's eye is the painting*, whatever was said. A wrong word is seen only as the camera moves.

Half of it was there. `C4`'s layers "as seen" are laid on a plane by the rays of the first camera, which is the projection. What it lacked: the camera at the painter's eye, planes by drawn places in place of distances that nobody can read off a painting, one picture cut into surfaces without seams, and what was behind what is taken out.

## Scripts

```python
street = P.Painting("street.png", horizon=(.4, .8), below=1.6, eye=9, behind="street_empty.png")
scene.camera.stand_where_painted(street)

ground = street.ground                                       # 1.6 under the eye: the scale of all
road  = street.cut(P.Polygon(...)).at_distance(on=ground)
left  = street.cut(P.Polygon(...)).at_distance(on=ground.wall((-3.1, -2.4), to=(-.6, .1)))
cart  = street.take_out("cart_outline.png").stand_on(ground) # it was before all that; behind it the empty street
sky   = street.cut().at_distance(on=ground.backdrop())
scene.add(sky, left, road, cart)

poster.lay_on(ground.wall((-3.1, -2.4), to=(-.6, .1)))       # drawn face on, in units along the wall's foot and up
girl.stand_on(ground, at=(.6, 7))                            # who wasn't painted, in her own size
road.set_light(lamp, casts=[cart, girl])                     # the light of drawings in depth, unchanged
scene.play(scene.camera.animate.travel(6))
```

A painting in code, or an imported SVG, whose parts are drawn whole, needs no `P.Painting`: `ground = P.Ground(below=1.6, horizon=.8)`, `scene.camera.stand_where_painted(ground)`, `art["houses"].at_distance(on=ground.wall(...))`.

## The words

- **`P.Ground(below=1.6, horizon=(x, y), eye=10)`**, a ground both painted and in the world. Its places are those of the picture (`wall`, `level`, `through`, `stand_on(ground)`), its plan is counted in units from under the camera (`at=(3, 12)`, `lay_on`). `eye` is how far before the picture the painter stood, in the units it is drawn in, as on a painted ground; `eye=(x₁, x₂)` says it by the two places of the horizon towards which the sides of a house run, for lines at right angles meet there: `eye² = (x − x₁)(x₂ − x)`.
- **`ground.wall(a, to=b)`**: upright, over the line from `a` to `b` in which it is seen to stand on the ground. `ground.level(at=p, on=wall)`: level, through what is drawn at `p` on another surface: a ceiling, a balcony. `ground.through(p, q, r)`: through any three, each a place of the ground or `surface.place(x, y)` of another surface: a roof, a stair, a ramp, a hillside. `ground.backdrop(distance=1000)`: across the view, too far to move. Surfaces are so found one from the other, as one constructs in perspective, and a camera that stands elsewhere moves none of them against the rest.
- **`camera.stand_where_painted(it)`**, or `(horizon=, eye=)`: where the camera first stands, the picture is seen as painted. It is the lens's shift and its angle, so upright walls stay upright. A piece on such a ground under another camera is refused with that line to write.
- **`P.Painting(picture, horizon=, below=, eye=, height=8, behind=)`**: a picture file, an array, or a drawing. `.cut(outline)` is what is painted there. `.take_out(outline)` lifts a thing off: it gives the thing, and wherever it was, all that is cut shows `behind`. An outline is a shape or corners in the scene's places, or a picture as large as the painting, light where the thing is; `street.at_pixel(x, y)` gives a pixel's place. `house.cut(front)` cuts a part again, for a thing with two sides, and one that isn't flat towards us gets a plane of its own, `cart.at_distance(on=ground.wall(p, to=q))`.
- **What is nearest is taken first.** A thing that hid part of another needs a picture between the two: `P.Painting("no_cart.png", behind=P.Painting("empty.png"))`, from which the second is taken. What is laid otherwise than it was painted, farther than what it stood before or past the horizon of its surface, is refused with both distances.
- **`behind`** is the painting without what is taken out: a second picture of the same size, or a `P.Painting`, from which more may be taken: near, middle, far. **Nothing is invented there.** `take_out` without it is refused by name. What neither picture has and no surface covers is open, and the scene's background shows: a hole is seen at once, a smear is not.

## How it holds

- **The home frame is the painting.** At an outline the pixel of the painting is itself a mixture, `C = aF + (1 − a)B`, of the thing and of what is behind it. With `B` painted, `F` follows. So a thing that is taken out carries no fringe of its old background when it moves, and laid back on `B` it is `C` again, whatever was found for `a` and `F`. The share `a` is looked for within three pixels of the outline, as the way the pixel has gone from `B` to the colour of the thing's solid pixels beside it. What is left over goes to the thing where that has most of the pixel and to the rest where it hasn't: nothing is divided by a small share, so nothing is blown up.
- **No seams.** Where a surface goes on behind another, a floor under a wall, it is cut .015 of a unit wider there (two pixels of 1080), and shows the same painting. Where it would lie *before* the other, at the corner of a house that comes towards us, or where nothing is beside it, it ends with its outline: widened there it would stand out past the corner as a thin fin when we pass. Which of the two holds is told for each side from the planes, once all have their place.
- **What lies on a plane is read as `C4`'s planes read any drawing:** averaged in light, over the ellipse of the pixel where it is seen aslant.
- **Light is that of [drawings in depth](2026-12-28-c2-plane-light.md)**, unchanged: a wall of a painting takes a lamp and the shadows of who walks there. A thing that is one shape gets a group round it when `casts=` names it, for its picture can't be of a layer.

### Measured

Three paintings of 3840 × 2160 made for this by a program (a street, a valley with trees, a hall with a ceiling), and a house corner that comes towards us; codes of 255.

| | mean | 99 of 100 | 999 of 1000 |
|---|---|---|---|
| first frame against the flat painting, 1280 wide: street | .77 | 5 | 13 |
| … valley | .72 | 4 | 12 |
| … hall | .70 | 4 | 10 |
| after a travel, hall, 1920 wide, against rays traced to the painting | .83 | 3.1 | 5.2 |

- What differs in the first frame lies at the edges of brush strokes everywhere alike, none of it along a seam: the flat painting is read from halved pictures of itself (levels), and a plane reads its own between two of them. **It is the painting exactly where the frame has the painting's own pixels, and to a filter's difference elsewhere.** Levels chosen alike for both would end that.
- Places after a travel are off by .015 of a pixel at the median and .09 at the 99th of 100, at the corner by .02 and .18.
- Film times beside the same layers as upright cards: not yet taken.

## What it opens

Any painting as a set: a street, a hall, a valley; a generated picture as the first frame of a shot whose camera is ours and exact; people and 2D figures who walk about in it, in its light, casting shadows over its walls; an insert into a wall of it, a screen that runs, a sign that is redrawn. `through` and `place` serve drawings in code as well.

**On 3D geometry** the same primitive is a paint: *colour at a world point `p` is the picture at `Q p`*, `Q` the 3 × 4 matrix of the painter's eye, divided for each pixel, and `behind` where the point is hidden from that eye. It asks two things of a material: a picture read by a projective place in the world in place of `uv`, and one depth map from the eye, made once. `Eye.rows` in `ground.py` is `Q` already; `P.Painting` holds the pictures. So `P.Mesh(color=street)` can come with `C5`'s and `C12`'s materials, a projected form for what planes don't tell: rocks, a carriage, terrain. Not built here.

## Where it caps reach

- Flat surfaces only. What is round is a card until the 3D paint is there, or a bent picture.
- One painter's eye for each scene, and the camera first stands there. Nothing in the words holds to that: the eye is the `P.Ground`'s, a surface is computed from its own ground's eye, and the refusal names the case. Two paintings with one horizon stand in one world. A painting that hangs in a room and is then entered, or a second one from farther in for more detail, needs a layer that says from which eye its drawing is laid: a record of nine numbers in `WorldLayer`, read by the engine's layout of a layer, by the pictures that shadows are read from (`captures.cpp`) and by `light/depth.py`.
- **How far one painting carries.** Coming near, a pixel of the painting grows, and a wall that was painted as a sliver at the frame's edge is drawn out along its length: after 6 of the street's 40 units the nearest houses are streaks. A larger painting that goes past the frame helps the first; the second asks for a second painting from farther in. Until then: `at_distance(on=wall)` lays a finer picture of a place over it.
- Brushwork is painted on the frame and not on the wall. Projected it stretches with the wall, and what stands up from a floor, grass or stones, lies flat in it.
- The painting's upright lines are parallel (one or two vanishing places). A third, for a look up a tower, is the camera's `elevation`; the ground then goes by the drawn horizon as before, and `horizon=` says where level is drawn.
- The painting's own light and shadows are in it. Light added is over it.
- Standing things face the camera, as all cards do; a turn of more than some 20 degrees shows it.
- What an author marks is as good as the outlines and the second picture. An engine that finds them by itself is not part of this.

## What holds

- From the painter's eye the frame is the painting, no line at any seam, and as the camera moves every surface's drawing is where rays traced from the painter's eye have it, within a tenth of a pixel in 99 of 100 places away from a near corner. No seam opens and no fringe shows, judged in motion on a street, a landscape and an interior.
- `python/palladion/tests/test_painting.py`: un-mixing gives the painting back for any picture and outline; hair-thin and soft edges; the widening on the side where it belongs; what is refused.
