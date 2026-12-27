# C2: two drawings laid on each other

*2026-12-26. Asked for by the owner's word on the judged shot (the body and the cloth are awkward) through C2-rigs' page [a drawing that belongs to a pose](2026-12-26-c2-drawings-by-pose.md), whose rules 3, 6 and 8 rest on it. What it gives and what it promises come first; how it finds it may be replaced.*

**What it is for.** Drawn animation has another drawing where a body is another shape. For nobody to see one take the other's place, both must have one outline at that moment, and what only one of them shows must have gone out of sight. This module finds, for any two drawings, which places are the same, what has no partner, and whether there is a way at all.

**The general primitive: two drawings with one map between them.** No word of joints, heads or cloth is in it. A figure's stances and a head's views call it with drawings already bent toward each other by a skeleton; a morph of any two artworks calls it with the drawings as they are.

## What it gives

```python
from palladion.morph.laid import lay

laid = lay(first, second, marks=[((x, y), (x, y)), ...])

laid.same(points, 0)        # the places of the second that are the same as these of the first (1: the other way)
laid.way(points, 0, .5)     # where these places of the first are, half of the way to the second
laid.sure(points, 0)        # 0..1: how sure it is there; 0 is "nothing like it here"
laid.outline                # the outline both have halfway: closed lines
laid.alone                  # the parts that only one of them shows
laid.apart                  # how far the two are from being one shape, 0..1, and the place where it is worst
```

- **A drawing** is anything that can say its colour and cover on squares: `drawing(low, cell, size) -> rows x columns x 4`, premultiplied, rows upward, with `.box`. A picture, an artwork, and a stack of either are given as such; a caller with its own way of bending gives a function.
- **`Alone`**, one part: `of` (0 or 1, whose it is), `line` (its outline, closed, in its own drawing), `edge` (the stretch of `line` that lies on what both show: the edge behind which it goes), `holes` (its own), `away` and `small` (how far it goes until halfway, and how much smaller it gets about `root`, to be out of sight), `size` (as a share of what both show).
- **`lay(..., whole=True)`**: all of the one becomes all of the other, however far that pulls it, and nothing goes behind: for a morph of two things that have little in common.
- **`laid.common(0)`**: the outline halfway as it lies in the first drawing. Along this a caller cuts the drawing into what stays and its parts alone.
- **`laid.back(places, 0)`**: the places of the first that lie there halfway.

## What it promises

1. **One outline halfway.** Where a stretch of outline has a partner, both drawings' outlines are on one line halfway: half of its places within a tenth of a square of 512, 95 in 100 within half a square. What still stands past that line, at a corner that is sharp in one and round in the other, is cut on it, a little of it from the beginning of the way on; what stands past it by more than 2.5 squares, or is thin and reaches out by more than 5, is a part alone. So after its parts have gone, each drawing covers the same, to a fraction of a pixel at 4K.
2. **Never folded.** The map and the way to it can be undone at every place, at every share of the way. `same` of `same` is where one began.
3. **It may say no.** A place with nothing like it in the other pulls nothing: it goes where its surroundings take it. No part is drawn out of shape to meet one that only resembles it.
4. **Neither drawing is the first.** Given the other way round it finds the same.
5. **It is found once.** Two drawings with the same bytes and marks give the same answer, with any number of threads, and it is kept between runs, so that building again costs next to nothing (see [what it costs](#what-it-costs)).

## How it is found

What is known best leads: marks, then outlines, then what is painted inside.

1. **Outlines on outlines.** The outlines where something is half there are walked along together, and the cheapest pairing of the two walks is taken (dynamic programming over both, closed). A pair costs by how far apart its places are, how unlike the directions and the bends around them (how much of a disc of three sizes the drawing covers), and how much one is stretched against the other. A walk may **jump**: from one side of a lock's root to the other, for a price by itself, by how much is left out and by how wide the root is against that. What it leaves out ends there rounded, not in a straight cut. What it jumps over has no partner, and pulls nothing. A dense flow cannot do this: it meets every lock with some other. To jump is dear at first, so that what can bend is bent (a neck comes up out of a collar, an arm that lay on a table hangs down); where that has pulled a drawing out of shape, walking on gets dearer and jumping cheaper, and the outlines are walked along again. A gap is dearer to leave out than a part that stands out: a part goes behind an edge, a gap opens in the other drawing's paint.
2. **A smooth way between.** The pairs are the ends of one steady flow `v` over the plane: the way is `v` followed for a while, from one drawing for half of the time and from the other backwards. A flow that is followed never folds and is undone by following it back. It is as stiff as the pairs allow: found on coarse squares first, bending costing more than turning.
   Before that, the outlines without what is thin (hair, fingers) are walked along, so that the large is right first; then places are only looked for near where the flow takes them.
3. **What is painted inside** has a say where it is clearly alike: small windows of the two are compared by the structure of their edges, without their sign and with the mean light taken away, since light in a mirrored picture comes from the other side. How sure a pair is follows from how much better it is than the best of windows that have nothing to do with each other, and from how sharply it is the best: an edge says nothing of the way along it, and counts only across.
4. **The last fraction.** What is left between the partnered stretches is measured along the outline at fine squares, and flowed away, until nothing is left that can be pulled without being bent out of shape.
5. **What only one shows** is what is left of the two shapes when what both show is taken away, on the squares of the halfway picture. Where it goes is the shortest move that hides it, looked for over all moves at once.

`apart` is the share of the two shapes that is alone or must be pressed or pulled past twice its size. On the samples: .00 the boy's hair from late to side, the scholar's two upright bodies, an arm with a loose hand and a fist; .06 the scholar bent over his table against sitting up; .08 the boy's skin from front to three-quarter, with nose and chin as marks; .09 his hair there (a long lock and small ends go); .16 an open hand and a fist (the fingers go); .19 the hair against the mirrored one; .27 a cape against a hand. A lying bar against a standing one is over .4: there another drawing is needed.

## What it costs

An author runs the script after every edit, and one film lays ten or twelve pairs. A pair takes about .9 s of one processor thread the first time (.5 to 1.4 on the samples; 3.3 before 2026-12-27), and .01 s when it is kept.

- **What is kept** lies in the folder `laid/` under the cache root (`$PALLADION_CACHE_DIR`, else `.palladion-cache/` in the project), beside the results of `@P.cached`, one file of about .7 MB for each pair. A pair is found by the bytes of both drawings as they were looked at, the marks, and the text of the module itself: another word in it, and all is laid again. A file is there whole or not at all; one that is damaged is as good as none. The folder holds at most a quarter of `$PALLADION_RESULTS_GB` (1 GB), and what was used longest ago goes first. With `--no-cache`, outside a script, or where nothing can be written, nothing is kept and every run lays again.
- **What makes the first time short** may be replaced, but these are where the time went. A steady flow's way for a whole drawing is made by doubling: the way for an eighth of the time gone twice is the way for a quarter. The walks look at a jump only where it could still be cheaper than walking on. Paintings are compared on squares as large as what is asked of them. One factoring serves several solutions that differ little.
- **One thread, whatever there are.** The library that multiplies matrices shares large ones out among its threads, and rounds the last digits by where it cuts: one pair in five came out otherwise with 4 threads than with 1, and so did the film's bytes. It is also slow for matrices of this size: with 48 threads on a busy machine a pair took 11 s, and now 1.4. So whatever is multiplied or factored goes through `laid/dense.py`, in pieces too small to share out. Another kind of processor may still give other last digits.
- **How far that moved the answer**, in squares of 512, against the slower way of the day before: the outline halfway by less than .2 for 95 places in 100. Places along the outlines by less than .4 (.65 on one made hand), and inside, where only paint tells, by up to 2; single places on a lock by up to 5. A cape stretched whole into a hand moved farthest: 1 along its outline, .4 halfway, and 25 at single places. That is no more than what the drawings leave open: when their pictures are shaken by less than one step of 8 bits, the slower way's own answer moves by 5 squares along the mirrored hair, by 2.6 on the boy's skin and by 1 on the scholar.

## What an author writes

Nothing for a figure: C2-rigs' `P.Drawings` and `P.Head` use it by themselves. For any two artworks:

```python
cloud, ship = P.SVGMobject("cloud.svg"), P.ImageMobject("ship.png")
scene.play(P.Transform(cloud, ship, as_one=True))                                   # the whole of the one becomes the whole of the other
scene.play(P.Transform(cloud, ship, as_one={"the peak": ((0, 2), (.3, 2.4))}))      # with places known to be the same
```

`as_one=True` lays the two on each other, whatever they are made of, in place of pairing their parts by number as Manim does. Both are bent along the way, the paint goes over from one to the other in the middle, and what only one shows slips behind it. Between two drawings with little in common (`apart` over .4) the paint goes over during the whole way, and the outline is stretched as far as it takes: a cloud has no part that could go behind a ship. A logo into another, a map into a country's flag, a hand-drawn key pose into the next, a letter into an animal are the same call.

Two that don't lie on one another at all, or whose marks turn the one by more than a third of a right angle against the other, are first turned, sized and shifted together, and that way is a part of `way`. The marks are kept as nearly as a bend allows; one that can't be is counted in `apart`.

## What a caller has to do

- **Hold the one shape while the paint goes over.** Both drawings stay halfway, bent alike by whatever else moves them, from before the first of the new paint is seen until the old is gone, and their parts alone are out of sight all that time, also when the figure turns back slowly.
- **Mix the paint under one cover.** Two drawings with the same soft edge laid over each other cover three quarters where each covers half, so the outline swells for a moment. The two are mixed first, colour with colour, and cover once.
- **A part alone lies behind the rest of its own drawing** from the first moment it moves, with a little of it kept past its edge, so that no seam opens.
- **Straight ways between two moments are not the flow.** Between the drawn shape and halfway a caller may move places in a straight line only where the bend between is small; the flow gives the places at any share (`way(places, 0, share)`), so a large one gets shapes in between.

## Why a flow and not a net

An outside reading advised a net of triangles that both drawings share, bent with as little strain as can be. It would put the outlines on one line exactly. The flow was kept because it is smooth: a drawing's own curves are bent with their handles, which needs slopes, each caller has nets of its own, and a net's edges would show in the paint. What the net would give for nothing, that no triangle turns over, a caller checks on what it hands over.

## What it opens, and where it caps reach

- It opens: stances of figures and animals, views of anything that turns, in-betweens of two key drawings, morphs of artworks, and carrying what belongs to a surface (grain, relief of light, a pattern) from one drawing to another by the same map.
- It is a map of the plane. What passes in front of something else within one drawing (an arm across a chest in one, beside it in the other) is no such map; the arm must be a layer of its own, as a caller with a skeleton has it. `apart` says where.
- It finds what looks alike, it doesn't know what a thing is. A nose in profile and a nose from the front are laid on each other by marks, not by looks.
- A learned matcher would find more of what looks unlike and means the same. It is left out: it would make a build depend on a model and a card, while the callers have skeletons and marks for just these places. It can take step 3's place, which only gives pairs and how sure they are.

## Order of work

1. `lay` with outlines, flow, parts alone and `apart`, tested on made shapes with a known answer and on the samples: the boy's head (hair with locks, mirrored front and three-quarter), the scholar's drawings, a hand open and a fist, a dog standing and lying.
2. What is painted inside.
3. C2-rigs calls it in place of `met`; the cut along `common` and the parts alone are theirs for a figure.
4. `as_one=` on `P.Transform`, with the guide.
