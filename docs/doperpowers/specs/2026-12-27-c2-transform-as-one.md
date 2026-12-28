# C2: one drawing becomes another as one shape

> **Parents:** [two drawings laid on each other](2026-12-26-c2-two-drawings-as-one.md) says how alike two drawings are and where they are the same; [a change of shape inside the object](2026-12-24-c3-change-of-shape.md) is where a `Transform` is written. Status: built; two poses of one figure go part by part since `c2/as-one-poses`.

**What it is for.** An author has two drawings that aren't made of matching parts, an imported cloud and a painted ship, a logo and an animal, two key drawings of one figure, and wants the one to become the other as a film studio's in-between artist would draw it: one shape under way, bent smoothly, its paint going over under one cover, what only one of them shows slipping behind it. Nobody sees a double edge, an outline that swells, a seam, a pop at either end, or two things faded through one another.

## What an author writes

```python
scene.play(P.Transform(cloud, ship, as_one=True))                          # cloud now looks like the ship
scene.play(P.ReplacementTransform(cloud, ship, as_one=True, path_arc=1))   # the ship is there in its place
scene.play(P.Transform(photo, painting))                                   # a picture has no parts to go by: as one without a word
scene.play(P.Transform(fox, owl, same=[((-.4, 1.1), (-.3, 1.4)), "tail"])) # places, or a part's name in both, known to be the same
```

- Two drawings made of parts go part by part, as Manim does. `as_one=True` asks for the other way. Where either side is, or holds, a picture there are no parts to go by, so it is the way without being asked.
- `same=`: pairs of places, the first where it is seen on the one as the change begins, the second on the other; or the name of a part that both have (`fox["tail"]`, `owl["tail"]`), whose middles go together. It implies `as_one`.
- Two poses of one figure need no `same=`: which part is which is found by form, paint, place and what each is joined to. Where it isn't found, `same=["left arm"]` settles it.
- A pair with nothing alike to go by is drawn as well as it can be and warned of (`WeakPairWarning`, once, at the author's line), with the place and what mends it: `same=`, or one more key drawing between the two.
- `path_arc=` bends the way of the whole. `rate_func`, `run_time` and a play beside others are as in any `Transform`; `lag_ratio` has no parts to go by and is refused.
- `saved = a.copy()` and later `Transform(a, saved, as_one=True)` brings `a` back (Manim's `Restore` and `become` are written so in this SDK, and their refusals name both ways).

## What it promises

1. **As it was drawn at both ends.** The first frame of the change shows the first drawing and the last frame the second, to a rounding of a pixel's colour; after it the object draws the second one's own nodes.
2. **Two poses of one figure are a figure all the way.** Every part that both show is that part at every moment, as sharp and in its own colours: a head stays round and has its eyes, a limb turns where it is joined and keeps its length and its thickness, the gap between two legs stays open. A leg that one of the two hides comes out from behind its twin; an arm that is behind in the one and in front in the other comes forward while it lies over the least.
3. **Between two things, one outline at every moment.** The edge of what is on its way is one closed curve, a function of the share of the way alone. Both drawings fill that same curve at every share, whatever they have in them. No contour appears or vanishes, the curve is never longer than the longer of its two ends by more than a little, and has no turn sharper than theirs: a limb comes out of the body as a swelling with a round tip, and a notch opens as softly, neither ever narrower than it is itself.
4. **One cover.** The shares of all that is laid over one another add up to one at every moment, and are added, colour with colour: half transparent stays half transparent, an edge as wide as it is.
5. **No cross-fade of two things.** Between a cloud and a ship no detail of the one is seen together with a detail of the other: the first grows soft, then is what it looks like from far, that goes over into the second's, and that grows clear. What clearly has a counterpart, an eye for an eye, doesn't fade: it goes to the other's place and takes its form and colour. Between two drawings of one thing the paint of the two is brought onto one place before it goes over.
6. **A gap closes, and nothing is seen through it that isn't there.** A hole or a slit closes on its own place, in the paint beside it, onto what stands in it; the other drawing's opens in the same way. A limb that both have turns and keeps its length.
7. **Inside the object.** It moves, turns, grows, fades and is tinted meanwhile, stands in its place in the order, and a second change may begin before the first is over. A frame computed alone is the film's.

## Two poses of one figure: part by part

The first form had one curve for everything. Two poses of a boy then melted into one blot halfway, for two reasons. Whether two drawings are of one thing was asked of the whole at once (`lay` lays the one on the other as one smooth map), and a raised arm is no smooth map of a lowered one, so the poses were "far" and were melted as a cloud and a ship are. And where marks forced them to be one thing, there was still a single silhouette, in which an arm before a chest or two legs side by side have no line of their own. `same=` only pulled the outline to three places; it never said that the hand is a thing. No setting of that form mends either, so a drawing that has parts is now taken by its parts. `stage.between` tries `figure.Figure` first and takes the one curve where that finds no figure.

- **Which part is which** (`parts.py`). Every shape is a part (a group that shows only as one, a clip and what it cuts, is one part). A pair of parts costs little where they are alike by what a turn and a bend leave alone: size, length of the edge, paint, form when laid on each other, and a little by place and order. What touches a part in the one drawing should touch its partner in the other, at the same place of it; this is passed on along everything that touches, over and over, and then each part gets one partner at most. Two guesses are followed, that the parts have hardly gone and that they have gone far, and the one that agrees better with itself is taken. Afterwards: a pair that nothing beside it holds is let go; a limb bent too much to be known by its form is known by its very paint and size; what only one drawing shows and is like a limb beside it is behind that limb in the other; and two unlike things painted at one place of a part, a smile and an open mouth, are one.
- **When it is a figure.** Half or more of what is seen in either drawing has to be parts of both, and what is painted on a part must stay where it is on it. Traced art fails the second: its shapes are patches of light, shade and line and no parts, and the one curve does well by it. A drawing with more than 1200 shapes, one held in a clip with a hole or in a mask, or one painted into what lies behind it (`multiply`), is taken by the one curve too.
- **How they move** (`limbs.py`). Each pair is a mesh over the part, both ways round and either end up being tried and the way taken by which its joints hold. Every triangle turns by its share of its own turn and is stretched by what is left (as-rigid-as-possible interpolation, Alexa and others 2000), so an elbow bends at the elbow. Where two parts touch in both drawings they are joined at the place that moves least from the one to the other, and where all of an edge stays together, all along it. All parts and joints are one sum of squares with one factorisation, solved at 3 to 9 shares of the way by how far the furthest turns; one curve through those is the way of each place. The figure as a whole goes straight by what turns least in it, the body.
- **How it is drawn** (`figure.py`), back to front: each part once, one outline with the paint of both going over in it. A part that has a gradient, a clip or a pattern is drawn as in either, bent alike, their shares adding to one. What only one drawing has is carried by the part that it lies on, and has drawn back into where it is joined by the middle. An eye that closes keeps its white till the lid is down. A limb that changes its place in the order is drawn at both for a seventh of the way.

- **What can't be bent by its outlines**, light, soft edges, shadows, letters, a film (`Figure._pictured`), goes part by part as well. Each part that has such is [a picture of itself on a net](2026-12-27-c2-bent-pictures.md), and its source turns and goes as that part does, so an arm that is raised turns its lit side to the lamp all the way, and the room of [given light](2026-12-27-c2-given-light.md) or the painted ground that it stands on lights it where it is. All sources of one drawing are lit as one: an arm still throws its shadow on the chest. It costs a picture for each part and each of the two drawings. A shadow or a glow within a group makes that group one part; one of the whole drawing makes the drawing one part, and so no figure: give it to the object that is transformed, and it follows the stage.

**Exception for writing and other thin islands.** Without explicit matches they travel as [whole blocks](2026-12-27-c2-bent-pictures.md), not by one curve. Keeping strokes legible takes priority over matching their outlines: they cross over briefly. A figure drawn in thin lines alone is still a figure; only where letters are in it are the blocks asked first.

## Two things: the one curve

The first plan bent both drawings along `lay`'s flow and hid behind the common outline what only one shows. On two things that have little in common that gave rags: an outline drawn in as a flag, a hole that ran out to the edge, islands. An in-between artist does something else: he keeps the silhouette simple while a thing is on its way. So the outline is built and not found (`morph/as_one/contour.py`):

- **Each drawing's silhouette** without its gaps, closed lines round each of its pieces (one for each pair of pieces; by where they lie and how large they are, and first those in which a mark of `same=` lies; a piece with none facing it grows out of, or into, the largest).
- **Each melts** (`_melted`): a flow in which every place of the line goes inward as fast as the line is bent there. A limb draws back into the body from its tip, as wide as it is and round at its end; a notch fills from its ground; corners go first. A line that doesn't cross itself never comes to do so. The first drawing has melted for the most part before the middle, the second is that backward. This replaced the split into a large and a small part of the line, in which a new limb began as a tiny copy of itself, a nick on the outline.
- **But no further than they must.** A wing has a wing to become, a finger a lobe of the leaf. So little melting is tried first, and it is enough where the two lines, walked along together, go nearly the same ways at nearly the same places and don't cross themselves halfway (`_kin`). Then the gaps between fingers aren't closed either. A cloud and a ship melt all the way, as before.
- **The two are walked along together**, as they are when melted, each place of the one with one of the other, in order and without a jump, by where they lie, how the line runs there and what colour is beside it. Places of `same=` are met on the way.
- **Two things**: what is left of the one bends into what is left of the other, each stretch of the line turning and growing from its one direction and length to the other, so its curvature stays between the two's; and to that is added what the first still has (weighed by `1 - r`) and what the second has already (by `r`).
- **One thing that is no figure of parts**, a silhouette in one shape or traced art (`lay` finds the two close and their paint alike, or fairly alike and there are marks): each stretch of the line turns and grows from its one direction and length to the other, told at five shares of the way, with the one curve through these five between.
- **What lies inside goes along** by mean value coordinates of the line: a constant matrix times functions of one number, the share. At both ends that is where it was drawn.
- **Gaps**, holes and slits, are closed early for the first drawing and opened late for the second. Where something stands in one (a cat's ear in a ring, an arm before a sky) the edge moves in until it meets that, along the lines of a potential between the two, so it closes as an iris onto it.
- **Details that both have** (`inside.details`), between any two drawings: an inner piece of plain colour, a filled shape or a line, that is seen whole and has a counterpart near the same place, of about the same size, form and colour, better than any other. It is drawn once, in front, on its way from the one to the other, with what only one has on it (a glint) fading on it. Of two alike, as eyes are, both go or none. All else melts. Pictures have no pieces, so theirs melt.
- **One thing, inside** (`inside.py`): the two, bent to halfway, are looked at as pictures and what is alike in them is brought together, each going half of the way. What can't be is measured, and is what the warning speaks of.

## How it is put into the package

**No new record.** All of it is what the engine has: outlines that are a sum (`LinearPath`), paint at rest on a net (`RestMesh`), clips, and groups that blend among themselves. So every frame is computed alone, and a rate that overshoots goes on past the end smoothly.

- **The stage**, one group that blends among itself alone, drawn inside the object: the ground, which is the curve painted with soft pictures of the two; then each drawing bent. Their shares are `LayerOpacity`, and they are added (`PlusLighter`). What has share 0 is not visible, and costs nothing.
- **When it begins** the object's own leaves show nothing (`Choice`), the stage shows; when it is over the stage shows nothing and the object draws the second drawing: for a `ReplacementTransform` its own, for a `Transform` a copy inside the object. That copy is what the object is made of from then on, for whatever comes later. A leaf that is only shown or not is a `PathSwitch` with one alternate (`core.nodes`, `switched`).
- **For the script, too, it is one thing from then on** (`timeline.makeup.Makeup.take_over`, the one record that the film and the lines go by): a line reads, copies, moves and changes the whole as it is drawn, and may add to it. One of the parts it had is none any more: a read of it, an act on it (on all of them in a group of their own as well), taking it out or off the screen and a change into or out of it are refused by name.
- **How far the way goes** is the object's own move, as for every change of shape (`Shapes._way`); how much larger the second is, is in the shares. The box of the object goes from the one's to the other's, so what follows it doesn't jump.
- **The paint is read, not copied**, where something changes it: a tint, a fade or a colour given to the object while it changes goes on in the bent copies, in the soft pictures (which are then painted twice, as before and as after) and in what it lands as.
- **A second change midway** takes the stage of the first, as it is bent and mixed at that moment, as its first drawing, and goes on moving what was moving in it.
- **What takes long is kept**: the coordinates and the meeting of one thing's paint, by the looks of the two, their marks and this code, on the disk where `lay` keeps its own.

## Hard cases

| case | what happens |
| --- | --- |
| vector to vector, picture to picture, one of each | the same; a picture is a path painted with an image at rest |
| strokes | the line is bent; its width goes with the size of the one shape. A wide stroke is bent as a shape |
| opacity | shares are added, so nothing doubles |
| a large difference of size | taken out before the two are laid on each other, and put back evenly in the exponent along the way |
| a second change midway | begins with the picture of that moment. `as_one` inside a change that goes part by part, or the other way round, is refused |
| groups and copies | a group is one drawing. A copy made at the script's line after the change is a copy of what the object then draws |
| a shadow, a glow or a blur that the object casts | is of whatever it draws, so it follows by itself. One that a part casts by itself is refused |
| a limb that passes before the body in one of the two poses | comes forward, softly within a seventh of the way, when it lies over the least |
| a part that one pose hides | is behind its twin there if it has one, a leg behind a leg; else it draws back into where it is joined |
| a mirrored pose | parts go to the parts on the same side of the body; the figure narrows a little halfway, and a limb that swings across turns through its own thickness |
| a limb that turns by half round or more | which way round is told by what it is joined to, and else the shorter way |
| two figures that are alike only in build, a man and a wolf | are two things: one outline, which melts |
| a drawing that is cut at the edge of its page | nothing under way is cut there; the page's own edge cuts the drawing again when it stands |

**Cost**, on the samples (cloud, ship, cat, figure; 4 to 10 shapes each): see [Measured](#measured).

## Refused by name

Each with the form that does it: a curve that is still computed; a drawing whose points or places inside it go by a value or a play where the change begins; one drawn in part only; a shader as paint; an end of which nothing is seen; an object out of the plane; casting on another drawing by `casts=`; a change that begins inside, or goes on from, a `Transform` part by part; `lag_ratio`; `same=` with a name that one of the two hasn't, or that is no part; an act on one part of an object while it is one shape, and after a `Transform(..., as_one=True)` from then on (`ReplacementTransform` leaves an object with parts).

## The general primitive, and where it caps reach

**A drawing, whatever it is made of, bent along a map whose way is told in time** (`drawn.Drawn`, `stage.Way`, `stage._Bent`). It opens: any warp of a whole artwork by a map that Python can sample, a drawing that breathes or ripples, a page that curls flat, in-betweens for any two poses. And **one closed curve between any two outlines** (`contour.pair`), for whatever needs a silhouette under way.

- Where bending just the paths won't carry the paint, that end, or that part of a figure, goes as [a picture of the drawing laid at rest on a net](2026-12-27-c2-bent-pictures.md).
- **Parts that are met and moved together** (`parts.met`, `limbs.Moved`) are a second primitive: any two drawings of one build, whoever drew them, become limbs with joints and a way. It opens in-betweens for hand-drawn key poses, a pose of an imported figure without a rig, a machine that unfolds, a map whose pieces move apart. It knows two drawings and nothing between or beyond them: no weight, no arc of a swing, no bone that stays as long when it points at the viewer. That is what a rig, or one more key drawing, says.
- What turns out of the plane is no turn in it: a head from the front to the side goes over by its outline, and its features slide.
- The one curve is a map of the plane, so between two things an arm in front of a chest has no line of its own.
- Pieces that `same=` sends across each other pass through one another, with the paint of the one over the other up to a straight edge while they overlap.
- A curve may in principle touch itself for a moment on its way. Nothing in the samples does, a letter R into a g included.

## Measured

**Two poses of one figure**, 2026-12-28, on shared build machines, whose load varies by half; the package of one change, when the pair is first met and when it is built again. Before: the one curve for all.

| what | shapes | before, first and again | now, first and again | package before and now |
| --- | --- | --- | --- | --- |
| a man by a fence, from waving to folding an arm | 100 | 249 and 17 s | 4.0 and 3.4 s | 1.54 and .59 MB |
| a man, five pairs of poses (waves, folds an arm, falls over, sits up and jumps, mirrored) | 74 | 18 to 27 and 10 to 11 s | 1.9 to 3.2 and 1.9 to 3.5 s | 1.5 to 7.6 and .5 to .8 MB |
| a drawn boy in a tunic, from standing to stepping out with a hand up | 188 | 75 and 28 s | 13 and 16 s | 4.0 and 2.6 MB |
| the boy of the first trials | 7 | 5.2 and 1.4 s | .5 and .5 s | 2.2 and .06 MB |
| a fox, a dog, a gull, a carp, from their rigs | 4 to 15 | 3 to 13 and 1.3 to 2.3 s | .2 to .6 and .2 to .6 s | .4 to 1.7 and .07 to .23 MB |

No frame differs from its neighbours by more than 1.05 times what the frames round it do, in fifteen pairs of poses at 24 a second, and by 1.24 in six pairs of two things (at the frame from which the first melts into what it looks like from far).

**Two things.** On shared build machines, by the CPU path; not yet on a GPU. The drawings were made for the trials: a cloud, a ship, a ring with a star, a cat, a boy in two poses, of 1 to 10 shapes each.

| what | how much |
| --- | --- |
| last frame of a change against a still of the target, 1280 wide (cloud to ship, ring to cat, cloud to a painted ship, both ends turned and stretched) | the same bytes |
| first frame at which the stage draws, against a still of the first drawing | at most 5 to 9 of 255, on pixels of an edge |
| the smallest radius of the outline under way, at 17 shares and over a stretch of .02, but for corners the nearer end has there; in sizes of the drawing | .037 to .058 in six pairs of two things; .003 to .016 with the line split into large and small |
| a frame 1920 wide with the process that draws it, best of six: cloud still, a quarter, half, three quarters of the way, ship still | .27, .59, .52, .49, .19 s; with the line split in two .24, .55, .54, .39, .19 s |
| bending a pair when it is first met, and again, on that machine | cloud and ship 10.3 and 2.1 s; two poses of the boy 23.5 and 2.6 s. On an idler one the split took 2.0 and 12.3 s where it took 7.1 and 24.3 s there |
| a film's package with one change, as `to_wire` gives it | 2.5 to 3.5 MB between two things (.8 to 1.0 with the split), .4 MB between two of one; 3 MB more with a picture of 900 pixels |
