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
- **`Alone`**, one part: `of` (0 or 1, whose it is), `line` (its outline, closed), `edge` (the stretch of `line` that lies on what both show: the edge behind which it goes), `away` (how far it has to move, from where it is halfway, to be out of sight behind that, and how much smaller it must be if moving alone doesn't hide it).
- **`common`**: `laid.common(0)`, the outline halfway as it lies in the first drawing: along this a caller cuts the drawing into what stays and its parts alone.

## What it promises

1. **One outline halfway.** Where a stretch of outline has a partner, both drawings' outlines are on one line halfway, to half a pixel at 4K for a drawing that fills the frame. Elsewhere the outline halfway is the inner of the two, and what stands past it is a part alone. So after its parts have gone, each drawing covers the same.
2. **Never folded.** The map and the way to it can be undone at every place, at every share of the way. `same` of `same` is where one began.
3. **It may say no.** A place with nothing like it in the other pulls nothing: it goes where its surroundings take it. No part is drawn out of shape to meet one that only resembles it.
4. **Neither drawing is the first.** Given the other way round it finds the same.
5. **It is found once.** Two drawings with the same bytes and marks give the same answer on every machine, and it is kept, so that building again costs nothing.

## How it is found

What is known best leads: marks, then outlines, then what is painted inside.

1. **Outlines on outlines.** The outlines where something is half there are walked along together, and the cheapest pairing of the two walks is taken (dynamic programming over both, closed). A pair costs by how far apart its places are, how unlike the directions and the bends around them (how much of a disc of three sizes the drawing covers), and how much one is stretched against the other. A walk may **jump**: from one side of a lock's root to the other, for a price that grows with the width of the root against the length of what it leaves out. What it jumps over has no partner, and pulls nothing. A dense flow cannot do this: it meets every lock with some other.
2. **A smooth way between.** The pairs are the ends of one steady flow `v` over the plane: the way is `v` followed for a while, from one drawing for half of the time and from the other backwards. A flow that is followed never folds and is undone by following it back. It is as stiff as the pairs allow: found on coarse squares first, bending costing more than turning.
3. **What is painted inside** has a say where it is clearly alike: small windows of the two are compared by the structure of their edges, without their sign and with the mean light taken away, since light in a mirrored picture comes from the other side. How sure a pair is follows from how much better it is than the best of windows that have nothing to do with each other, and from finding the same pair from both sides.
4. **The last fraction.** What is left between the partnered stretches is measured along the outline at fine squares, and flowed away, until it is under a tenth of the promise.
5. **What only one shows** is what is left of the two shapes when what both show is taken away, on the squares of the halfway picture. Where it goes is the shortest move that hides it, looked for over all moves at once.

`apart` is the share of the two shapes that is alone or must be pressed or pulled past twice its size. Below about .15 a change isn't seen; from .4 on another drawing is needed there. (To be set from the samples.)

## What an author writes

Nothing for a figure: C2-rigs' `P.Drawings` and `P.Head` use it by themselves. For any two artworks:

```python
cloud, ship = P.SVGMobject("cloud.svg"), P.ImageMobject("ship.png")
scene.play(P.Transform(cloud, ship, as_one=True))                                   # the whole of the one becomes the whole of the other
scene.play(P.Transform(cloud, ship, as_one={"the peak": ((0, 2), (.3, 2.4))}))      # with places known to be the same
```

`as_one=True` lays the two on each other, whatever they are made of, in place of pairing their parts by number as Manim does. Both are bent along the way, the paint goes over from one to the other in the middle, and what only one shows slips behind it. Between two drawings with little in common (`apart` over .4) the paint goes over during the whole way, and the outline is stretched as far as it takes: a cloud has no part that could go behind a ship. A logo into another, a map into a country's flag, a hand-drawn key pose into the next, a letter into an animal are the same call.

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
