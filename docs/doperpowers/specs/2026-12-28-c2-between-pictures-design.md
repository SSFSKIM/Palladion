# The way between two pictures of one thing

*2026-12-28. **Put off, not dropped, by the owner's judgement of the films (under "Times"). Held drawings stay the default, and nothing of this is built.** The trials behind it, with their films, are in [the ledger](../ledgers/2026-12-27-between-paintings/README.md). What is measured is given with its number; "not tried" means that.*

A figure painted as a row of whole paintings stands in one and then in the next. This page makes the way from one to the next a thing of its own: found once, kept, and gone along at any rate.

**The general primitive: a way.** Two pictures of one thing, and for each bit of either where it is at every share of the way, when it is handed over to the other picture, and what comes to light that neither shows. It knows nothing of limbs or of painting. `lay` (`morph/laid`) already gives the simplest of these, one smooth map with no steps between; this is the same primitive for what moves in several pieces, crosses itself, or uncovers something.

**What it opens** (none tried but the first): figures and creatures in rows of paintings; faces between painted expressions; a turnaround that turns; drapery, flames, smoke and splashes; one place in two lights or seasons; a storyboard that moves; a morph of two artworks whose parts cross.

## What an author writes

```python
smith = P.Drawings("art/smith/*.png", height=8, ways=True)          # the paintings, and the ways between neighbours
scene.play(P.Act(smith, {0: "rag", .9: "wipes", 2.4: "looks"}))     # in motion all the time, through the paintings between
scene.play(P.Act(smith, {1: 6.5}))                                  # half way between two, and he stays there
smith.set(frames_held=5)                                            # 12 drawings a second, in a film of 60
smith.way("w3", "w4", guide=clip)                                   # this one by a clip; guide=None holds the two drawings
```

- **One value says where he is in the row**, as `along=` has it today. So acts, springs, voices and other values move it; it runs backwards and stops anywhere, and an act mixes two places on it. It ends at the first and the last painting: nothing swings past them.
- **`frames_held`** is the word that every layer has for drawn timing. The camera and the light stay at 60 beside it.
- **The default is `ways=False`: drawings are held.** So no film that is there changes.
- **The build names the gaps where its guide was unsure** and writes a strip of each new way. The author looks, as at everything they build, and refuses one in the script by `guide=None`, or paints a drawing more.

## What is kept: a small field

Two forms were tried on the same two gaps. **The field is chosen, because its picture is plainly better**: pieces on nets tear at sleeves, shoulders and fingers however they are cut, and the field doesn't where it is kept. It is also the simpler one: no pieces to find, no triangles, and nothing new in the engine. It takes more bytes. The table is in the ledger.

- **Steps.** A few places along the way, set by how far the fastest things go (no more than 24 pixels from one to the next, in a picture about 1000 wide), not by the guide's time. 8 and 12 in the two gaps.
- **Cells of 4 to 6 pixels at each step.** Each says where in two of three sources its paint lies (this painting, that painting, patches), how much either counts, what colour is to be there, how it goes on to the next step, and what else passes over it meanwhile. 20 bytes. Tiles where nothing moves are left out.
- **Patches**: what neither painting shows, cut from the guide and laid side by side in one picture.

A pixel asks its four cells. Where they differ it takes the paint that is nearest the colour that is to be there, so edges don't follow the cells. There are no finished pictures between, so the paint is the paintings' own at any size.

| Of one gap | The arm coming down | The girl going down |
|---|---|---|
| Field, cells of 4 | 4.1 MB, packed .6 | 4.3 MB, packed 1.1 |
| Field, cells of 6, nearly as good | 2.1 MB, packed .33 | 2.0 MB, packed .57 |
| Patches, as much as so many paintings | 1.3 | 2.7 |
| Off from what the maps would give in full, at a kept step | .5 to 1.2 of 255 | .8 to 2.4 |

**Open, to be settled before it is built:**

- **Between two kept steps a fast hand breaks into blocks**, and a forearm that is seen from the front. More steps there, or a better answer to what covers what.
- **Its time on a card isn't measured.** Two pictures take .18 ms of an L4 at 1080p, and on nets .68. By count a pixel of the field reads some 40 times where its cells agree and over 200 at a moving edge.
- **Patches are too large** for what little of them is seen.
- **What it needs of the package.** Since the 54th a package names a picture's file (`ImageData.file`) instead of holding its pixels, but not of pictures in shaders and not of arrays, and the field is read by a package shader (`ShaderPaint`). So a picture that a script gives a shader by its path would have to go in as `ImageData.file` too. The field and its patches are then written as lossless pictures, whose bytes must come back exact, alpha included, and a painting that is held in one place and moving in another is one blob. The shader takes colours as the file has them and multiplies them by their alpha itself.
- **A figure cut out of its ground** was not tried in this form: both gaps were whole pictures.

## When the way is wrong

What an eye wouldn't pass is found by an eye. Three measures were tried for finding a bad gap by numbers. One, how much of the figure the interpolator shows half clear, finds a lost arm or a body that changes as a whole, and is used to choose the guide and to name doubtful gaps. **None finds a third leg.** A vision model does: over 58 gaps, twice, it named all 13 that I hold for wrong, and two or three needlessly, at 1 cent a gap. That is two figures of one film, so no proof for others.

**So nothing is held back for approval, and no lock file keeps one.** A way is drawn when it is asked for; the strips and the named gaps are what the author looks at. A look by a vision model is an option of the build that has to be asked for.

**When a drawing is missing.** Where a limb passes another like it, or crosses the body, by more than about its own width between two drawings. In the girl's run three drawings more ($0.05 each) left about two frames with a soft foot where about six had a broken one. Between drawings no more than three frames apart nothing need be found.

## Light

`set_light` works as on a painted figure. Each painting has its form, which is moved by the same field, and the lamps stay where they are. Both are lit as they lie there and then handed over by the same border, so in a painting's own moment it is lit as today. The thrown shadow is that of the cover of both together. Light that is painted in goes with the paint. *Not tried;* where the two forms differ at the border, a line may show.

## A row and a rig on one figure

- **A row is a part** (`on="chest"`), with a bend from the joints on top of its ways.
- **What the rig does itself is left out of the paintings**: `without="head"` leaves out what the rig's own head covers. A neck must be painted, or covered, beneath it.
- **A place in the row goes along**: `smith.mark({"right hand": {"rag": (x, y)}})` says it in one painting and the ways carry it. A tool is held by it, a rig's arm can reach for it, and a spark comes from it.

## Where a guide comes from

| | For | Needs |
|---|---|---|
| `lay`, as now | one shape into another, near poses | a processor, .9 s a pair |
| Interpolation, and a dense match | the usual step | small models in the build; tried on a card only: 20 to 45 s a gap, others' jobs beside it |
| A video model | a limb across the body, a body going down | a request to the materializer. The clip is a blob that the lock file names, and nothing of it is asked for at a frame. LTX-2.3 took about 15 s a gap on an L40S; no paid one was tried |

An author without a large card has the first two, and otherwise a paid clip or one more painting, which was the surer of the two for legs. The match on a processor has not been timed.

## Times

**The owner on the two films** (28 December; as it is above, going on smoothly at 60 a second below): "Not good enough yet." "smooth is still awkward. I'm not sure if this is what we should work on now, or defer to later rigging, but because smooth feels awkward drawing feels comparably natural."

**What we take it to mean** (our reading, from the frames). The pictures between are mostly right, so it is the motion. Every part of the body goes from painting to painting at the same share of the way: hips, chest, arm, cloth and hair start together and stop together. Nothing leads and nothing drags. Where the guide is interpolated, everything goes the straightest way, with no arc. And the paintings were timed to be held: they stand for half a second and change in a tenth. In held drawings an eye fills that in; at 60 a second it sees that it isn't there. This is the matter of acting and rigs, and more work on the pictures doesn't mend it.

**So before this comes back:**

1. **Each part has its own timing**: what leads, what follows and by how much, what overshoots and settles. The single share of the way becomes one for each part.
2. **Arcs**: a hand or a head goes through the painting in the middle on a curve and doesn't turn a corner there.
3. **Tried on one move**, the smith's arm, **and judged as motion**, played at speed beside the held film, by the owner. Only then more on the pictures.

A field with one share for all parts can't do the first. It has to know which part a cell belongs to, or be read at a share that differs from place to place, and what then uncovers has to be there. **So the form chosen above is chosen for one share, and the first trial has to ask it again.**

What was tried of times: a part of the standing given to each move, up to .26 s before and .14 s after, stops the darting, and wasn't enough.

**Pictures added to the held film** is the other use, and it needs none of this: in a large step one to three pictures between, each held for a twelfth of a second. Tried on both figures: better for the girl going down, not for the smith, who lost the rests that were his acting. It is worth it where the film gives those pictures time of their own and one that isn't right is repainted. The ledger has it picture by picture.

## Where it ends

- He does only what was painted. For long acting, and for what a script directs freely, a rig stays the better way.
- **Sharpness**: the paint is as fine as the paintings, a patch as fine as its guide (about 1024 pixels wide). In a close-up a patch looks softer; the cure is a drawing there.
- A hand that crosses the picture in four frames is soft.
- Water and flames were not tried in this form.

## Acceptance

- **First, and before any more on pictures: one move in which the parts have their own timing and go on arcs, played at speed beside the held film, and the owner finds it the more natural of the two.**
- At each painting's moment the frame has the bytes that the painting has alone.
- Any frame alone, a shard and the film backwards are the same; nothing learned runs at a frame.
- The smith's wipe and the girl's kneeling at 4K, and one figure of another film, seen as films: no edge torn, nothing half clear, no border seen to move.
- Under 1.5 ms of an L4 at 1080p for a figure that fills the frame.
- A film that says nothing of ways has the bytes it had.

## Order

Nothing until acting and rigs come to it. Then:

1. The one move of "Times", on the trial's own scripts, judged as motion. If it isn't better than held drawings, this ends there.
2. The field in the package for that move: between its steps, patches, time on a card, pictures by file in a shader.
3. The row: times, `frames_held`, strips; interpolation and match in the build; the clip through the materializer.
4. Light. 5. Marks, and a row on a rig. Each step ends with its film.
