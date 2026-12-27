# C2: one drawing becomes another as one shape

> **Parents:** [two drawings laid on each other](2026-12-26-c2-two-drawings-as-one.md) finds the map; [a change of shape inside the object](2026-12-24-c3-change-of-shape.md) is where a `Transform` is written. Status: in work on `c2/as-one`.

**What it is for.** An author has two drawings that aren't made of matching parts, an imported cloud and a painted ship, a logo and an animal, two key drawings of one figure, and wants the one to become the other as a film studio's in-between artist would draw it: one shape under way, bent by one smooth flow, its paint going over under one cover, what only one of them shows slipping behind it. Nobody sees a double edge, an outline that swells, a seam, a pop at either end, or two things faded through one another.

## What an author writes

```python
scene.play(P.Transform(cloud, ship, as_one=True))                          # cloud now looks like the ship
scene.play(P.ReplacementTransform(cloud, ship, as_one=True, path_arc=1))   # the ship is there in its place
scene.play(P.Transform(photo, painting))                                   # a picture has no parts to go by: as one without a word
scene.play(P.Transform(fox, owl, same=[((-.4, 1.1), (-.3, 1.4)), "tail"])) # places, or a part's name in both, known to be the same
```

- Two drawings made of parts go part by part, as Manim does. `as_one=True` asks for the other way. Where either side is, or holds, a picture there are no parts to go by, so it is the way without being asked.
- `same=`: pairs of places, the first where it is seen on the one as the change begins, the second on the other; or the name of a part that both have (`fox["tail"]`, `owl["tail"]`), whose middles go together. It implies `as_one`.
- `path_arc=` bends the way of the whole. `rate_func`, `run_time` and a play beside others are as in any `Transform`; `lag_ratio` has no parts to go by and is refused.
- `saved = a.copy()` and later `Transform(a, saved, as_one=True)` brings `a` back (Manim's `Restore` and `become` are written so in this SDK).

## What it promises

1. **As it was drawn at both ends.** The first frame of the change shows the first drawing and the last frame the second, to a rounding of a pixel's colour; after it the object draws the second one's own nodes.
2. **One outline at every moment.** Both drawings are bent along the one flow, so at each share of the way they have the same outline, and they are seen within that same outline. There is no moment at which it has to stand still.
3. **One cover.** The shares of all that is laid over one another add up to one at every moment, and are added, colour with colour: half transparent stays half transparent, an edge as wide as it is.
4. **No cross-fade of two things.** Where what is painted inside the two is the same, the paint goes over at once in the middle of the way. Where it isn't, it goes by way of what each drawing is *from far*: the eyes melt into the fur, the fur turns into the colour of the hull, the portholes come up in that. At the middle no drawing's detail is seen, so there is never a pair of eyes on a hull.
5. **What only one shows** goes behind the edge of what both show and is cut there: it is seen outside of that outline alone, so it lies under nothing and shows through nothing. A hole that the other one hasn't closes on one place.
6. **Inside the object.** It moves, turns, grows, fades and is tinted meanwhile, stands in its place in the order, and a second change may begin before the first is over. A frame computed alone is the film's.

## How it is put into the package

**No new record.** All of it is what the engine has: outlines that are a sum (`LinearPath`), paint at rest on a net (`RestMesh`), clips, and groups that blend among themselves.

- **The flow in five columns.** A place's way is told at the shares 0, ¼, ½, ¾ and 1, and the one curve through these five (Lagrange's) gives it between: a constant matrix times ten values, all of them functions of one number, the progress. So every frame is computed alone, and a rate that overshoots goes on past the end smoothly. Curves are cut, once, where they need it to follow the flow within a tenth of a pixel at 4K, and their handles follow its slope (`rig.bend`).
- **The stage**, one group that blends among itself alone, drawn inside the object: 1. what each drawing is from far, two small smooth pictures in the one outline; 2. each drawing bent, within that outline; 3. each part alone, on its way out of sight, outside of it. Their shares are `LayerOpacity`, and they are added (`PlusLighter`). What has share 0 is not visible, and costs nothing.
- **The one outline** is the same path for all of them. A drawing stands a little past what both have, a corner that is sharp in it and round in the other; so until the middle of the way the outline is the first one's own, closing in on the common one, and from there on it goes out to the second's.
- **When it begins** the object's own leaves show nothing (`Choice`), the stage shows; when it is over the stage shows nothing and the object draws the second drawing: for a `ReplacementTransform` its own, for a `Transform` a copy inside the object. That copy is what the object is made of from then on, for whatever comes later.
- **How far the way goes** is the object's own move, as for every change of shape (`Shapes._way`); how much larger the second is, is in the columns.
- **The paint is read, not copied**, where something changes it: a tint, a fade or a colour given to the object while it changes goes on in the bent copies.

## Hard cases

| case | what happens |
| --- | --- |
| vector to vector, picture to picture, one of each | the same; a picture is a path painted with an image at rest |
| strokes | the line is bent; its width goes with the size of the one shape |
| opacity, holes | shares are added, so nothing doubles; a hole that has none facing it closes or opens |
| a large difference of size | taken out before the two are laid on each other, and put back evenly in the exponent along the way |
| little in common (`apart` over .4) | all of the one becomes all of the other; the gaps a drawing has are not looked at |
| a second change midway | begins with the picture of that moment: what was bent and mixed by then is bent on by the second flow |
| groups and copies | a group is one drawing. A copy made at the script's line after the change is a copy of what the object then draws |
| a shadow, a glow or a blur that the object casts | is of whatever it draws, so it follows by itself; the two objects' own go over into one another as in any change of shape |

**Cost**, on the samples (cloud, ship, cat, figure; 4 to 10 shapes each): see [Measured](#measured).

## Refused by name

Each with the form that does it: light on a drawing (its form would have to change too); a text or formula that isn't outlines yet; a drawing whose points or places inside it go by a value or a play while it changes; a video; a shader as paint; an object out of the plane; `lag_ratio`; `same=` with a name that one of the two hasn't; an act on one part of an object that a `Transform(..., as_one=True)` has made into another drawing (`ReplacementTransform` leaves an object with parts).

## The general primitive, and where it caps reach

**A drawing, whatever it is made of, bent along a flow whose way is told in time** (`Drawn`, `Along`). It opens: any warp of a whole artwork by a map that Python can sample, a drawing that breathes or ripples, a page that curls flat, in-betweens for any two poses.

- It bends what has an outline. A leaf with a light, a text by its own node or a video each need their own answer here. The means that would take all of them at once is a **picture of any node, laid at rest on a net**: `SoftPicture` with the unit `Rest`, which the package refuses today. It would also make a drawing of a thousand shapes cost one picture while it changes. It costs sharpness (a picture is resampled) and a pass; so it belongs beside this and not in its place. Not built.
- It is a map of the plane, with the limits of the page on `lay`: an arm that is raised from the hip over the head is no small bend, and is shown as one arm going and another coming unless `same=` says that the hand is the hand. A figure is for that.
