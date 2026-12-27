# C2, rigs: a drawing that belongs to a pose, and views of anything

*2026-12-26. A part of the rigs' plan ("Next: what the rigs still take for granted"). The names and the rules come first, since scripts are written with them; what is behind them may be replaced.*

**What it is for.** In the shot that judged the rigs the owner found the acting of the body awkward ("nearly"). Her coat was one painting, tilted like a board, and when she fell and sat a second painting took its place in one frame. Drawn animation has another drawing where a body is another shape, and nobody sees one take the place of the other. This page says how a figure has several drawings, each bent from the pose it was drawn in, and how one goes over into the next.

**The general thing it adds: a stance.** A stance is one way in which a figure was drawn: where its joints and marks are on that paper, and what else is said of it there, such as from which side it is seen. A pose and a view are the same kind of thing. All that is drawn in one stance has its name.

## What an author writes

```python
hedda = P.Rig(joints=STANDING, chains={...}, sides=("arm", "leg"), profile="right")
hedda.mark({"lap": (.05, .74), "hem": (.05, .5)}, on={"right knee": .5, "left knee": .5})

hedda.drawn("sit", {"hips": (-.4, .45), "chest": (-.3, 1.5), "neck": (-.25, 2.05), "right knee": (.6, .5), "lap": (.6, .5), "hem": (1.2, .3), ...})
hedda.add(P.Drawings({"stand": coat, "sit": coat_seated}), on="neck chest hips lap hem", name="coat")
hedda.add(leg, on="right leg")                                      # one drawing serves both: the coat lies over it

scene.play(P.Act(hedda, {.2: HANGS, .75: "sit", 1.1: hedda.pose("sit", {"head": .3})}))
```

- **`figure.drawn(name, places, made_for=, good=, turn=)`** says how the figure stands in the drawings of that name: a place for each joint and mark that they show, in the figure's own coordinates and in one size with its first drawing. A joint or mark that has no place there is where the ones that have one carry it. `places` may be a layer of dots, as `joints=` may. What was said is kept, and how the whole figure stands there follows from it when it is asked for, so a mark may be added afterwards.
- **`on="neck chest hips lap hem"`**, several names in one string: the part lies along a way through these joints and marks, whatever chain they are of. A coat goes from the neck down the back and on along the thighs; a glove from the wrist over the fingers.
- **`P.Drawings({"stand": coat, "sit": coat_seated})`** as before. A drawing called as a stance is bent from that stance; the others from the figure's own (`joints=`). Hands that are "open" or a "fist" are no stances, and are said as before.
- **`hedda.pose("sit")`**, and `"sit"` in an act: the pose in which these drawings were drawn, joint by joint; `hedda.pose("sit", {...})` is that pose with something changed. In it a drawing is seen exactly as it was drawn. Every stance's pose says all that any other one says, so a paw that one of them puts elsewhere comes back in the next. A foot that stands elsewhere there is put on the ground and steps, one foot after the other; it slides in a move of under .3 seconds.
- **Which drawing is seen follows from how the figure stands**, by how far it is from one stance to the next. `{"coat": "sit"}` in a pose says it for a part and `{"drawing": "sit"}` for all of them, and wins; `{"coat": None}` lets go. `(2.0, 2.1): {"coat": "sit"}` says when.
- **`made_for=`**: the pose the drawings were made for. `hedda.drawn("bent", made_for={"right elbow": 1.8})` needs no places, for the whole figure stands as that pose has it, and only the joints it moves decide when the drawing is seen. Beside places it is the names of those joints alone, `made_for="right knee"`. The word is the same for a solid figure's corrective shapes.
- **`good=`**, half unless said: up to which share of the way to the next stance its drawings are good. Somebody pressed on a chair is good for less, and a view of a face may be. It isn't inferred: a contact with the ground alone doesn't tell a seat from a step.
- **`turn=`**: from which side the figure is seen there, as a head's: 0 at us, 1.57 to positive x.
- **`P.Drawings(..., marks=...)`** that are no part of a figure, a scholar at his desk, go over in the same way by their marks.
- **`hedda.farthest(act)`**: the moments at which the figure is farthest from any of its drawings, the farthest first, each with its second, the nearest stance, where its joints are, as `drawn` takes them, and its turn: which picture to have drawn next.
- **A mark that both of two drawings show is one thing**: a button, a pocket, an eye, given a place in each stance, stays itself through the change.

### A dog that lies down, and one that is seen from before

```python
dog = P.Rig(joints=STANDS, chains={...}, sides=("foreleg", "hindleg"), profile="right")
dog.drawn("lie", LIES)
dog.add(P.Drawings({"stand": body, "lie": body_lying}), on="back", name="body")
scene.play(P.Act(dog, {.4: {"head": -.3}, 1.6: "lie"}))
```

### A boy who turns round while he walks

```python
boy = P.Rig(joints=SIDE, chains={...}, sides=("arm", "leg"), profile="right")
boy.drawn("quarter", QUARTER, turn=.8)
boy.drawn("front", FRONT, turn=0)
boy.add(P.Drawings({"side": tunic, "quarter": tunic_quarter, "front": tunic_front}), on="back", name="tunic")
scene.play(P.Walk(boy, by=5), P.Act(boy, {1: {"turn": 1.57}, 2: {"turn": 0}}))
```

What a pose and a walk say of a figure seen from the side goes on in the plane in which it walks, and is seen turned: a leg that swings forward comes towards us and is shorter. The depth of its joints is known from the views: what lies before the back from the side lies beside it from the front. Of two limbs the nearer one is painted over the body, whichever that is just then. A hand told to be `at` a place of the scene is there only while the figure is seen from the side.

### The scholar with his three drawings

Nothing in his script changes.

## The rules

1. **Every drawing of a part is bent by the same joints, from its own stance.** In any pose the joints of all of them are in one place, and what a figure does to a body's drawing by itself (`trunk`) it does to each of them. In its own stance a drawing is as it was drawn, bit for bit.
2. **How far the figure is on the way from one stance to another** is one number, told by the bones that are not alike in the two, each by how unlike it is there: 0 in the one, 1 in the other. What is alike in both, a head that turns, an arm that waves, doesn't count. A turn that no bone shows, of a head or a hand, counts where `made_for=` says it, by as much as the bone is long that carries it. A stance in which a mark is elsewhere and nothing tells how near the figure is to it is refused. Only neighbours are on a way: a third stance that lies between two parts them.
3. **How much there is of each drawing is one account** (`stances.composed`): shares of which none is less than nothing and which together are one, however far an act swings past a pose. What a pose says of the part goes before what it says of the figure, and that before what follows from how the figure stands. The shape, which one is seen and the going over all go by these shares, and the first frame of a film by the same rule as the next. Marks go by the stances too, and of these only those that say where the same joints are share one whole: what the right arm does changes nothing on the left one.
4. **On the way two drawings become one shape.** Halfway both are bent to the same outline, by the joints and by what is left between them, found by laying the one on the other (`meets`). There the paint of the one goes over into the other's, within a quarter of a second at the most and sooner in a fast move: the upper one comes on over the lower one and then that goes, so nothing is ever seen through. Only two that were laid on each other do this, and agree there: the build has to be sure of them (`SURE`), and to have each mark of the two in one place, for an eye that lies elsewhere in the two would be seen twice. The mark it misses by most says how long both may be seen: with a fiftieth of their size all of that time, with more less, and with twice as much none (`MISSES`). All others change at once, those as well that are no neighbours and come after one another by an author's word or in a fast move.
5. **It doesn't hover.** The change is made past the middle, on the side to which the figure goes, and isn't made back before the figure is as far past the middle the other way. One that stops near the middle shows one of the two. Which is seen is one choice among all of them, never between two at a time: drawings that are said to be good for different shares may each be better than the next of three, round and round, and still one is seen for as long as nothing moves.
6. **All parts of one stance change together**, for they go by one number.
7. **What only one of two drawings shows goes behind an edge of the other**, a lap, a sleeve, an outline. It is never dissolved in the open and never folded.
8. **Which drawing is seen changes nothing of the pose.** Joints never read it.
9. **What the build can't do well it says**: two drawings of which more than four tenths (`APART`) have no place in the other are named, with the `drawn(...)` line of the pose halfway, in which one is missing.
10. **Drawings with the same points are mixed** by how near the figure is to each stance, and nothing is exchanged.
11. **A figure that turns turns under its lamp, which stays where it is.** In its own view a drawing is lit by the lamp as it stands. Its light is worked out where it was drawn, so as its paint goes round towards the next view, buttons from the edge to the middle, the lamp goes round it by as much (`passing.Over.round`, measured on the two drawings, `Stages._lamp`): where they change, both are lit alike. By how far the figure is said to turn it would be too much, for a drawing's light sees a relief that faces us and no body that turns. What is painted before the coat from one side and behind it from another throws its shadow from there, and several on one side of it in the order in which the renderer paints them.
12. **The place said of a foot holds, always.** The lift of a step is added to it, also between two places of one height, and a leg that is on the way to be as long as it is drawn in a stance doesn't push its foot into the ground. That no toe goes into the ground as the foot turns is said of the ground's part alone: a foot that is put somewhere by its own word is there.
13. **What was drawn under a part stays under it** (`under`). A neck goes on behind the head it carries; when the head turns or sinks, the end that was hidden goes with the head, and doesn't stand up behind it. What goes by a value of its own has no one outline to end behind, and is carried as it is. So far of what has stances.
14. **A figure in one stance has the bytes it had** before there were several.
15. **Each drawing hangs by its own rest** (`Rig._built`, `Stages._join`). A coat's skirt hangs from the hips by threads; a drawing of another stance has threads of its own, made of where the joints and its hem are in that drawing, and lies on the legs as they are there. In its stance it moves as the coat of a figure would that was made in it and has no other drawing (to .0005 of a figure 3 high; .006 where the two drawings are mixed point by point), so a seated coat isn't spread by the rule of the standing one. On the way each takes the other's threads along by as much as it goes toward it; the two are laid on each other as they were drawn, without what the threads add. What a stance has turned over by more than 45 degrees from how the figure was made hangs not at all.

## Where it ends

Two drawings show nothing that neither has: a coat's back can't be made up from its front, and a large turn of a body in depth needs a drawing every 45 degrees or a solid figure in a drawing's paint. Folds that come and go are drawn into the stances. What moves by weight, a hem that swings, is `c2/carriage`'s and `c2/lies`'; each drawing has it by its own rest (15).

## Kept replaceable

How two drawings are found to be alike, how far a figure is told to be between two stances, when exactly the change is made, and where the light's relief and grain of the two are joined. No new record is needed in the package so far: an outline is a `LinearPath`, a picture's net a `RestMesh`, and which is seen a value that is stepped.

How two drawings go over into one another is found once and kept between runs, by the drawings and by the code that finds it.

## Tried and left

- **What only one drawing of the scholar shows, as a shape of its own at the change**: the frame at the exchange differed 2 % less from the one before (17.78 against 18.09 of 255) for 75 s more of building. He is evaluated as he was, bit for bit.
- **Twins** (`rig/twins.py`, parts that two drawings of a head each draw by themselves, paired by size, colour and place) beside the marks here: both stay. Twins are found where nobody said anything; a mark is what the author knows, a button on a coat of one painting that no outline parts.

With the solid figures ("correctives", shapes that belong to a pose) this shares the words `drawn` and `made_for=`: a shape that is added in a pose is a drawing with the same points, and is mixed, not exchanged.
