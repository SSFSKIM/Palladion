# A body that rests on something

A shoulder against a door, a back that slides down a wall, a cheek on a window, a head on a pillow, one asleep against another, an elbow on a table. A pose puts a hand, a foot or a mark on a *point*, and only loose chains lie on anything (`rig/landing.py`). This is **contact between two outlines**, a part's and a thing's, that the body behind the part answers. Built in `rig/against.py`, `bodies.py` (another figure) and `shoved.py` (what goes along); what is not built yet is said at the end.

## The word

```python
P.Act(ben, {1.2: {"left shoulder": {"against": door}},                 # his shoulder lies on the door; hips and back bring it there, his feet stay
            1.8: {"left shoulder": {"against": door, "pushes": .8}},   # he works at it: hips first, the trunk after, a foot set back
            3.4: {"left shoulder": {"against": None}}})                # and he stands by himself again
P.Act(mia, {(0, 2.5): {"back": {"against": wall}, "hips": {"shift": (0, -1.1)}}})                # slides down it
P.Act(tom, {1: {"head": {"against": mia["left shoulder"]}, "eyes": "shut"}})                     # and goes with her breath
P.Act(eve, {2: {"back": {"against": crate, "pushes": .9, "moves": True}}})                       # the crate goes before her
```

- **`"against": thing`**: the part's own outline lies on the thing's face and not in it, wherever the thing goes. The thing is any object with a straight side there, or a joint of another figure. `None` leaves. It is a control like `at`: named, mixed, come to and left in an act or by `.animate`. The pose and the body say where along the face the part is, so it is free to slide.
- **`"pushes"`**, 0 to 1: how hard it works at a thing that is to move, the word and the measure of a solid figure's hand. It changes how he stands, not the thing.
- **`"moves"`**: the thing goes before the part. How far he leans to it when he has come to it is kept; what his body does from there toward the thing takes that along.
- **`"rubs"`**, 0 to 1, .4 unless said: what slides along there takes longer, comes late out of its place and catches a little. On what looks up (a seat, a shoulder under a head) it also keeps the part from sliding for what another part does.
- **`"press"`**, 0 to 1: how hard it lies there. Told and kept; the give that shows it is not built.
- **The part** is a joint (`"left shoulder"`, `"hips"`, `"head"`) or a chain, which lies along the face with its hips and its shoulders (`"back"`). An inside corner is two parts: `{"hips": {"against": seat}, "back": {"against": rest}}`.

`at` stays a place, `hold` a hand's grip on what it does not carry, `over` what a chain hangs over; `lands` says of what is loose that it *may* come to lie on things, `against` of what is not loose that it *does*. Solid figures take the same words (`PC-characters-3d`, 2026-12-28, builds them in `figures/leaning.py`).

## What it is made of

1. **Skin** (of a part): some two dozen places round the drawings there, as expressions that go with the figure's bending, so that the farthest of them one way is as far as the outline goes there. A **head** that turns shows another outline from each side: its skin is a table over its turn (`Round`), read by the turn and the tilt that a pose says. The body of a figure drawn from several sides has the skin of its side drawing, foreshortened as it is turned, and lies on nothing as it faces us.
2. **Face** (of a thing): the straight side that is toward the part where the contact begins, found again each time it comes there (`_sides_come_to`), so who walks round a wall lies on its other side; an act looks for it
   where it will have the part by then, not where that is as the act begins. An edit of the thing before the first play goes into its outline, and the side goes with it (`_as_edited`).
3. **The face between two figures** is a line found anew on every frame: of the ways in which the two parts lie to each other the one in which most is between them. One who leans on somebody that leans on nobody goes by where that one is. Two backs that lean on each other both come to the line in the middle, as their poses alone would have them. His head on her shoulder and hers on his head: he, whose support is nearer to its own hips, goes by her as she would be without him, and she by him as he is.
4. **The body answers.** Of all ways to bring the skin to the face the one that costs least, in closed form (weighted least squares, looked at three times): to lean from the feet is cheap, to shift the hips without leaning dear, to bend back and neck dearer; each contact one condition, across the face only. The feet stay, the hips go no farther from them than the legs reach, what stands on the back beyond the part rights itself by seven tenths. The pose is what the body wants, the contact what it can't avoid.
5. **What else would go into the thing keeps off it**: the arms, and a head that has no contact of its own just then, for each thing it rests on. An arm that is raised past the straight way to a wall can't be kept out of it all
   the while by any turn: it goes past before the wall in some frames (`_goes_past`, by the pose alone), and so does one that a pose has point straight at it.
6. **When the support goes away** the part stays with it as far as the legs let it, and past that stands by itself again as the pose has it, over a stretch of the way. It doesn't fall: a fall is a pose.

**The contact has the last word over the way of moving**: a pushed act that goes past its stop, a lagging chain, a breath may slide or press and never go through, for all of them are in the place that is mended.

Everything is a formula of the frame, without memory, but what `moves`, whose way is worked out frame by frame when the film is compiled: any frame alone, a shard and `to_wire(at=)` are the same by construction, and a script reads it by the formula that draws it.

## Acceptance

- On every frame with the contact whole, skin and face are within a pixel at 1080p; the feet stay; nothing jumps as it comes, slides or goes.
- A film that says no `against` has the bytes it had.
- It costs less than .1 ms of a frame for each contact. **Not met**: 2 ms (2026-12-28, eight figures by `pld-scene cost`, 19.3 ms of values against 2.9 without a contact).
- Films to look at: a shoulder pushes a door open; a back slides down a wall until she sits; one sleeps against another whose chest breathes; the night porter's cheek on the crate and his back that pushes it. In light as well as flat: where two drawings lie on each other the lamp on each stays its own, and it needed no hint of the contact so far.

## Where it ends

- **What a script reads of a thing that `moves`** is right after acts, poses set at once and plays that go one way. One that goes there and back within one play (`there_and_back`) has shoved it farther in the film than a line
  after it reads. A motion of the thing's own comes into the shove a frame late. A thing that shrinks to nothing under a contact isn't provided for.
- **Which side of a thing is found from where the poses of the act have the part.** Who walks round it in the same play as the contact begins is on the side where the play began.
- **A thing doesn't answer unless `moves` is said.** The door is opened by the author, or by a value that both read; he stays on it. What belongs to another figure goes by that one's feet and poses.
- **Only what a pose names lies on a thing**, and what keeps off it does so from that thing alone. A body does not keep off the furniture by itself.
- **It is the picture's outlines that touch.** A cheek pressed to a pane that lies between us and the face has no outline there; that flattening is a drawing's.
- What a pose sends farther than the body gets stops short and says by how much, as a hand does (`ReachWarning`).
- **One answer of the body, not two.** What nobody asked for and a body does by itself (weight over the feet, shoulders against hips) is worked out before this and is what "the pose wants" here; this has the last word. `_pushing` moves to where that is built as soon as it knows load.

## Not built yet, in this order

Work stands still from 2026-12-28 at the owner's word. Each item has its first step, so that it can be taken up from here.

1. **What a contact costs**, twenty times too much. Some 30,000 expressions a contact, most of them the two dozen places of every skin, placed anew in each of the three looks. *First step:* a part that a joint carries whole
   needs no places: how far it goes each way, and where that is, is a table over the way (its support and the slope of it), one look-up in the joint's own turn, as `Round` is one over a head's turn. A part that bends by one joint
   takes a second row for that bend. `_touch`, `_clears` and `between` ask nothing else of a skin.
2. **`lands` for a figure drawn from several sides** (his keys lie on the stone while he does). `Rig.lands` and `Stages.drawn` refuse it, since a chain swings in the plane in which the figure is posed and lies on things
   where it is seen. *First step:* in `Rig._write_out`, where the `hung` chains get their steps, give `steps_of` the stage and the linear part of the picture in place of the figure's: about the seen place of the joint
   the chain hangs from, x of the posed plane times `aside` (not nearer to 0 than `SIDEWAYS`, with its sign), the tilt with that sign too. Then drop both refusals. The test: the same strap over the same box, seen from the
   right and from the left, is its mirror picture.
3. **Faces that aren't straight**: a round thing, a cushion, a hill; today it is refused with the reason. *First step:* `face_of` gives, for a bent outline, places with their ways out, and `_deepest` asks each skin place for its own
   nearest one; `_Contact.face` is then the plane at the deepest, and all after that stays.
4. **The give**: where the skin is still in the face, by `press` of what the part can give (`soft=` where it is added, a share of its thickness), it is laid onto it and comes out beside it along the face. These are columns more in
   the bending that a drawing has anyway (`skin.Added`, as a jaw's), so vector, painted and imported parts, their light, brush marks and shadows follow, and the engine needs nothing new. In numbers: a soft round part with 24 places
   comes out flat to .3 % of its size on a wall and .6 % on a round face, with 97 to 99 % of its area. *First step:* `_comes_to_rest` leaves a soft part in the face by its give, and what it left is the depth those columns read.
5. **Limbs**: an elbow on a table, a chin in a hand, a palm that leans. The limb turns first and the body gives the rest; an elbow is held at the table's height and not at a place on it. *First step:* `_joints_of` and `ways` take a
   joint of a limb, whose own two turns come before the back's and cost a tenth.
6. **What a raised hand does to the body**, measured by `PC-characters-3d` from people (`pc/raised`), for the limbs' step and the body's own answers: at the shoulder's height the chest tilts 1.5° away, at the head's 5 to 6, at the
   arm's end 11 to 14, the hips 5 of that, and the head goes along with three quarters of it; with both hands up it doesn't tilt, the chest goes back by 7 to 14 and the hips by 1 to 6.
7. **A body's skin from each of its drawings.** It is taken from the drawings of the figure as it was made; one that is drawn from the front too comes off a wall beside it as it turns to us, and one drawn sitting (`stances`) has the
   standing one's outline. *First step:* `_skin_of` no longer leaves out what is `laid.elsewhere` but gives each stance its own places, mixed by `Chooser.share_of`; then `_from_the_side` can go.
