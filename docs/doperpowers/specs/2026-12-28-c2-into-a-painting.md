# The camera travels into a painting (C2)

Child of `C2`, on `C4`'s [planes in the world](2026-12-24-c4-leaning-layers-design.md), beside [a drawing's ground](2026-12-26-c2-ground.md) and [light between drawings in depth](2026-12-28-c2-plane-light.md). Built on `c2/into-painting` (`python/palladion/painting.py`, `ground.py`). **No schema change and no shader.** The engine learned one thing: the pictures of planes stay in the card's memory (below, *Times*).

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
- **`P.Painting(picture, horizon=, below=, eye=, height=8, behind=)`**: a picture file, an array, or a drawing. `.cut(outline)` is what is painted there. `.take_out(outline)` lifts a thing off: it gives the thing, and wherever it was, all that is cut shows `behind`, whichever of the lines was written first. An outline is a shape or corners in the scene's places, or a picture as large as the painting, light where the thing is; `street.at_pixel(x, y)` gives a pixel's place. `house.cut(front)` cuts a part again, for a thing with two sides, and one that isn't flat towards us gets a plane of its own, `cart.at_distance(on=ground.wall(p, to=q))`.
- **Which of two is nearer.** Where two things of one painting are both said to have a pixel, that has it which stands lower in the picture. A thing that hid part of another needs a picture between the two: `P.Painting("no_cart.png", behind=P.Painting("empty.png"))`, from which the second is taken whole.
- **What is refused**, as the film is compiled and with the author's line: a thing that is laid behind what it was painted before, or past the horizon of its surface, both distances said; a thing of which nothing is seen; one that something else hides in the nearer painting. At the line itself: paintings of one stack that differ in size, place or eye, or that are see-through, for by the colours of those nobody can tell what is the thing's.
- **`behind`** is the painting without what is taken out: a second picture of the same size, or a `P.Painting`, from which more may be taken: near, middle, far. **Nothing is invented there.** `take_out` without it is refused by name. What neither picture has and no surface covers is open, and the scene's background shows: a hole is seen at once, a smear is not.

## How it holds

- **The lines of a script are one description, in any order.** `cut`, `take_out` and `behind=` only write down what was said. What each thing's pixels are, what is left, and how far each surface goes on past its outline is worked out once for the whole stack of paintings, from the nearest to the farthest, when the film is compiled. Worked out call by call, a script whose lines were swapped showed another film: a part cut before a thing was taken out kept that thing in it. So the answer is computed from the whole, and no call mends what an earlier one did.
- **The home frame is the painting.** At an outline the pixel of the painting is itself a mixture, `C = aF + (1 − a)B`, of the thing and of what is behind it. With `B` painted, `F` follows. So a thing that is taken out carries no fringe of its old background when it moves, and laid back on `B` it is `C` again, whatever was found for `a` and `F`. The share `a` is looked for within three pixels of the outline, as the way the pixel has gone from `B` to the colour of the thing's solid pixels beside it. What is left over goes to the thing where that has most of the pixel and to the rest where it hasn't: nothing is divided by a small share, so nothing is blown up.
- **No seams.** Where a surface goes on behind another, a floor under a wall, it is cut .015 of a unit wider there (two pixels of 1080), and shows the same painting. Where it would lie *before* the other, at the corner of a house that comes towards us, or where nothing is beside it, it ends with its outline: widened there it would stand out past the corner as a thin fin when we pass. Which of the two holds is told for each side from all the planes together.
- **What lies on a plane is read as `C4`'s planes read any drawing:** averaged in light, over the ellipse of the pixel where it is seen aslant.
- **Light is that of [drawings in depth](2026-12-28-c2-plane-light.md)**, unchanged: a wall of a painting takes a lamp and the shadows of who walks there. A thing that is one shape gets a group round it when `casts=` names it, for its picture can't be of a layer.

### Measured

Three paintings of 3840 × 2160 made for this by a program (a street, a valley with trees, a hall with a ceiling), and a house corner that comes towards us; codes of 255.

| | mean | 99 of 100 | 999 of 1000 |
|---|---|---|---|
| first frame against the flat painting, all three, 1280 wide | .35 | 3 | 8 |
| after a travel, hall, 1920 wide, against rays traced to the painting | .83 | 3.1 | 5.2 |
| … house corner | 1.60 | 22 | 37 |

- **Where the frame has the painting's own pixels it is the painting:** at 3200 × 1800, of 5.8 million pixels 24 (hall), 5 (valley) and 371 (street) are off by more than one code, the last where three outlines meet.
- What differs at other sizes lies at the edges of brush strokes everywhere alike, none of it along a seam: it is the two ways in which a picture is made smaller, of which the next section says more.
- Places after a travel are off by .015 of a pixel at the median and .09 at the 99th of 100, at the corner by .03 and .33. The corner's larger numbers are fine lines painted aslant, where the plane's filter and the check's rays average differently.

### Times

Films of 144 frames on an L4 alone, warm, the middle of three, µs a frame:

| | street | valley | hall | street by night |
|---|---|---|---|---|
| 1080p | 9 570 | 5 940 | 5 970 | 11 840 |
| … its pieces as upright cards | 4 420 | 2 910 | 2 990 | |
| … before the mend below | 148 900 | 67 400 | 134 800 | 115 600 |
| 4K | 18 880 | 10 930 | 10 900 | 30 090 |
| … upright | 6 590 | 4 920 | 4 850 | |
| … before the mend | 202 000 | 84 000 | 157 000 | 154 600 |

A travel into a painting so costs about two to three times what the same pieces cost as cards that face us. (The street at 1080p went between 7.4 and 9.7 ms from round to round.)

**The mend.** Nearly all of the time was copying: the picture that paints what lies on a plane went to the card with every frame, 88 MB of it for a painting of 4K, for what changes with the camera was taken to change with its picture. Now it lies in the card's memory as an overlay's pictures do (`DrawnCards::keep`), written once for as long as it is the same, and one that is another in each frame goes with the frame as before. The pixels are the same to the byte (seven stills of five scenes). It holds for every drawing on a plane and for cards in 3D that are drawn anew in each frame.

### Flat pictures made smaller are averaged in encoded values: offered as a change of the default

A picture that is drawn smaller than it is takes, for each pixel of the frame, the mean of several of its own. For a flat picture the engine takes that mean of the *encoded* values (`imageMean` in `shaders/coverage2d/coverage2d_image.slang`, and the same reader for processors in `cpp/render/coverage2d/src/image.cpp`), for one that lies on a plane or stands in 3D of the *light* (`imageLean`). Half black and half white is 128 by the first and 188 by the second, and 188 is what an eye sees from afar. So a flat picture loses brightness wherever fine bright detail lies on dark: stars, sparks, thin lit strokes, white lettering. Measured on the three paintings, drawn at 1280 from 3840: a plane is .74 of a code from the true mean in light (4.2 at the 99th of 100), the flat reader .73 from the mean of the codes (3.9). Each does what it says, and the two are not the same picture. The mean in light should be what the engine does everywhere. It is not changed here, for it changes every film that shows a photograph or a painting made smaller: where detail is soft nothing that is seen, where it is fine and contrasty some codes brighter. Such films get new keys and are drawn again, and exact expectations of the image tests are renewed. An `ImagePaint(..., mean="codes")` could keep an old film as it was. **Backlog: the mean in light as the default for flat pictures**, with a look at line art and screenshots of text, whose dark thin strokes on white get lighter by it.

## What it opens

Any painting as a set: a street, a hall, a valley; a generated picture as the first frame of a shot whose camera is ours and exact; people and 2D figures who walk about in it, in its light, casting shadows over its walls; an insert into a wall of it, a screen that runs, a sign that is redrawn. `through` and `place` serve drawings in code as well.

**On 3D geometry** the same primitive is a paint: *colour at a world point `p` is the picture at `Q p`*, `Q` the 3 × 4 matrix of the painter's eye, divided for each pixel, and `behind` where the point is hidden from that eye. It asks two things of a material: a picture read by a projective place in the world in place of `uv`, and one depth map from the eye, made once. `Eye.rows` in `ground.py` is `Q` already; `P.Painting` holds the pictures. So `P.Mesh(color=street)` can come with `C5`'s and `C12`'s materials, a projected form for what planes don't tell: rocks, a carriage, terrain. Not built here.

## Where it caps reach

- Flat surfaces only. What is round is a card until the 3D paint is there, or a bent picture.
- One painter's eye for each scene, and the camera first stands there (the next gain, below, ends that). Nothing in the words holds to that: the eye is the `P.Ground`'s, a surface is computed from its own ground's eye, and the refusal names the case. Two paintings with one horizon stand in one world.
- **How far one painting carries.** Coming near, a pixel of the painting grows, and a wall that was painted as a sliver at the frame's edge is drawn out along its length: after 6 of the street's 40 units the nearest houses are streaks. A larger painting that goes past the frame helps the first; the second asks for a second painting from farther in, the next gain. Until then: `at_distance(on=wall)` lays a finer picture of a place over it.
- Brushwork is painted on the frame and not on the wall. Projected it stretches with the wall, and what stands up from a floor, grass or stones, lies flat in it.
- The painting's upright lines are parallel (one or two vanishing places). A third, for a look up a tower, is the camera's `elevation`; the ground then goes by the drawn horizon as before, and `horizon=` says where level is drawn.
- The painting's own light and shadows are in it. Light added is over it.
- Standing things face the camera, as all cards do; a turn of more than some 20 degrees shows it.
- What an author marks is as good as the outlines and the second picture. An engine that finds them by itself is not part of this.

## The next gain: several paintings of one place, from several eyes

What ends a travel today is the painting: a wall that it saw as a sliver is a streak when we face it. With a second painting of the same place, made from farther in, the travel should go on, for as long as there are paintings. **Not begun.**

A surface has a list of paintings, each with the eye that saw it, and every pixel takes the one that saw this place best, with a soft change between them. Best is the painting whose own pixel is smallest there, as seen from the camera now, among those that saw the place at all. It also gives a picture that hangs in a room and is then entered, more detail for one spot, and a thing painted from two sides.

**What the record needs.** Today a layer in the world is laid out by the camera of one moment (`WorldLayer.laid_out_at` and `as_seen`), so all its drawing comes from the one eye at which that camera stands. A painting of its own eye needs that eye said: *nine numbers*, its place (three), where it looks (three angles), its lens and the shift of its picture (three), optional beside `laid_out_at`; and a surface a *list* of (drawing, eye) in place of one drawing. Those who read where a layer's drawing lies follow: the engine's layout of a layer, the pictures that shadows are read from (`captures.cpp`) and `light/depth.py`.

**What the shader needs.** For each painting of a surface its own projective map from the frame to the picture (a 3 × 3 for each plane, eye and frame, as `C4`'s planes have now, once for each entry). `imageLean` already finds the ellipse of a pixel there, whose larger axis is how coarse that painting is at this place: the weight is a smooth step of the ratio of the two smallest of these, 0 where the place lies outside the painting or was hidden from its eye. Hidden is what the outlines say, for each painting is cut by its own; on 3D geometry it is a depth map from each eye. The cost is a second read in the band where two are mixed and one elsewhere. The colours of two paintings never agree quite, so the band is to be wide and to lie where the camera moves (a tenth to a third of the ratio), and a gain for each painting and surface, found once where both see it, takes the difference in tone out before.

## Done, and next

**Done:** the words above, their tests, five films judged in motion (a street by day and by night, a valley, a hall, the same hall with a living picture, a rug and someone who walks), and one street drawn in code. **Next, in this order, none of it begun:** several paintings from several eyes; the mean in light for flat pictures; a painting as the paint of 3D geometry.

## What holds

- From the painter's eye the frame is the painting, no line at any seam, and as the camera moves every surface's drawing is where rays traced from the painter's eye have it, within a tenth of a pixel in 99 of 100 places away from a near corner. No seam opens and no fringe shows, judged in motion on a street, a landscape and an interior.
- `python/palladion/tests/test_painting.py`: the first frame of any stack of paintings is the painting, and any order of a script's calls gives one film to the byte, a refused call between them included (both on stacks made at random); hair-thin and soft edges; the widening on the side where it belongs; what is refused.
