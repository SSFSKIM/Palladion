# The way between two pictures of one thing

*2026-12-28. A proposal, before anything is built. The trials behind it, with their films, are in [the ledger](../ledgers/2026-12-27-between-paintings/README.md). What is measured is given with its number; "not tried" means that.*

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
- **`ways=True` or not is the owner's question.** If the default changes, films that hold their drawings must say so to keep their look.

## What is kept

For each of the two paintings:

1. **Its pieces**, those bits that move alike: 6 to 10 were enough. Each lies on a net whose corners go by a few columns with a weight for every step: `RestMesh` and `LinearTerm`, as a painted arm bends today.
2. **One number for each place: when it is handed over.** Read against the value, it is a border that moves over the painting. It is not a dissolve.
3. **Patches**: what neither painting shows, cut once from the guide where most of it is seen, on nets of their own.

There are no finished pictures between, so the paint is the paintings' own at any size.

| Six gaps, tried | |
|---|---|
| Nets, edges and hand-over numbers of one gap | 22 to 65 KB, packed |
| Its patches | 21 to 204 KB, as WebP |
| A painting, for comparison | 3.5 MB: the package keeps pictures unpacked today. So do its numbers, and a gap is then nearer 1 MB |
| Left over, that three patches did not cover | up to .1 to .8 % of the picture in four of the gaps, 3.4 % and 5.9 % in the two hardest, where the trial still used the guide's frame |

**What a frame costs.** Two paintings over the whole frame on nets, in 24 pieces, take .68 ms of an L4 at 1080p and 2.4 ms at 4K; without nets .18 and .68. (The whole 2D node, the least of 80, other jobs beside it. The nets are a figure's, not real ways; hand-over and patches come on top.) On the processor a net costs some 185 ns a triangle at 4K. The trial's even nets have about 18,000, which would be 3.3 ms, so they have to be fine only where something bends.

**With what is there.** Nets, columns, light at rest and the sum that lets nothing be seen through (`P.Head`'s views) are in the engine. The border that moves is what a `FieldPaint` does with its offset. I expect no new record in the package; step 1 shows whether that holds.

## No third leg

What an eye wouldn't pass is not drawn. Three measures were tried for finding a bad gap by numbers. One, how much of the figure the interpolator shows half clear, finds a lost arm or a body that changes as a whole, and is used to choose the guide. **None finds a third leg.**

An eye does. A vision model looked at eight moments of each of 58 gaps, twice: it named all 13 that I hold for wrong both times, every third leg among them, and two or three needlessly. A strip cost 1 cent; a model at a fifteenth of that missed several. That is two figures of one film, so no proof for others.

So the rule doesn't rest on a measure:

- **A way is drawn only after it was looked at.** The build writes a strip of each new way. The author's agent, or a vision model if asked, passes or refuses it, and the lock file keeps that by the way's content.
- **Until then, and when refused, the two drawings are held** as they are today, and the build names the gap. The worst case is the film as it now is.

**When a drawing is missing.** Where a limb passes another like it, or crosses the body, by more than about its own width between two drawings. In the girl's run three drawings more ($0.05 each) left about two frames with a soft foot where about six had a broken one. Two of the six gaps there are now held; of the other four the eye passes two, so by the rule above two more would be held, for two or three frames each. Between drawings no more than three frames apart nothing need be found.

## Light

`set_light` works as on a painted figure. Each painting has its form, which lies on the same nets, and the lamps stay where they are. Both are lit as they lie there and then handed over by the same border, so in a painting's own moment it is lit as today. The thrown shadow is that of the cover of both together. Light that is painted in goes with the paint. *Not tried;* where the two forms differ at the border, a line may show.

## A row and a rig on one figure

- **A row is a part** (`on="chest"`), with a bend from the joints on top of its ways.
- **What the rig does itself is left out of the paintings**: `without="head"` takes the pieces of the head out and leaves what the rig's own head covers. A neck must be painted, or covered, beneath it.
- **A place in the row goes along**: `smith.mark({"right hand": {"rag": (x, y)}})` says it in one painting and the ways carry it. A tool is held by it, a rig's arm can reach for it, and a spark comes from it.

## Where a guide comes from

| | For | Needs |
|---|---|---|
| `lay`, as now | one shape into another, near poses | a processor, .9 s a pair |
| Interpolation, and a dense match | the usual step | small models in the build; tried on a card only: 15 to 60 s a gap with cutting it into pieces, others' jobs beside it |
| A video model | a limb across the body, a body going down | a request to the materializer. The clip is a blob that the lock file names, and nothing of it is asked for at a frame. LTX-2.3 took about 15 s a gap on an L40S; no paid one was tried |

An author without a large card has the first two, and otherwise a paid clip or one more painting, which was the surer of the two for legs. The match on a processor has not been timed.

## Times

The film's paintings stand for half a second and change in a tenth, and going on smoothly at those moments he darts. So a row goes as poses do: the author gives moments to the paintings that matter; those between get theirs by how far things move; the pace is smooth through a painting and comes to rest only where he is told to stay or turns back. `within=` says how much of a stay the move may take.

## Where it ends

- He does only what was painted. For long acting, and for what a script directs freely, a rig stays the better way.
- **Sharpness**: the paint is as fine as the paintings, a patch as fine as its guide (about 1024 pixels wide). In a close-up a patch looks softer; the cure is a drawing there.
- **Edges**: in the trial thin ragged bits stood at the edge of a sleeve where two pieces part. This is the largest open question, and step 1 has to settle it.
- A hand that crosses the picture in four frames is soft.
- Water and flames may have no pieces. If so, they get more drawings or a clip.

## Acceptance

- At each painting's moment the frame has the bytes that the painting has alone.
- Any frame alone, a shard and the film backwards are the same; nothing learned runs at a frame.
- The smith's wipe and the girl's kneeling at 4K, and one figure of another film, seen as films: no edge torn, nothing half clear, no border seen to move.
- Under 1.5 ms of an L4 at 1080p for a figure that fills the frame.
- A film that says nothing of ways has the bytes it had.

## Order

1. The way of one gap in the package, from guides that are there: the smith's arm. Edges, nets, size, time on a card. If the edges stay torn, small fields in place of pieces are the other form, and that needs a paint of its own in the engine.
2. The row: times, `frames_held`, strips and the lock file; the wipe and the run.
3. Interpolation and match in the build; the clip through the materializer.
4. Light. 5. Marks, and a row on a rig. Each step ends with its film.
