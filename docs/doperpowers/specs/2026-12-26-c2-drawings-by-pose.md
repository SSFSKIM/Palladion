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

scene.play(P.Act(hedda, {.2: HANGS, .75: "sit", 1.1: hedda.pose("sit") | {"head": .3}}))
```

- **`figure.drawn(name, places, **values)`** says how the figure stands in the drawings of that name: a place for each joint and mark that they show, in the figure's own coordinates and in one size with its first drawing. A joint that has no place there is where the ones that have one carry it. `places` may be a layer of dots, as `joints=` may.
- **`on="neck chest hips lap hem"`**, several names in one string: the part lies along a way through these joints and marks, whatever chain they are of. A coat goes from the neck down the back and on along the thighs; a glove from the wrist over the fingers.
- **`P.Drawings({"stand": coat, "sit": coat_seated})`** as before. A drawing called as a stance is bent from that stance; the others from the figure's own (`joints=`). Hands that are "open" or a "fist" are no stances, and are said as before.
- **`hedda.pose("sit")`**, and `"sit"` in an act: the pose in which these drawings were drawn, joint by joint. In it a drawing is seen exactly as it was drawn.
- **Which drawing is seen follows from how the figure stands**, by how far it is from one stance to the next. `{"coat": "sit"}` in a pose says it for a part and `{"drawing": "sit"}` for all of them, and wins; `{"coat": None}` lets go. `(2.0, 2.1): {"coat": "sit"}` says when.
- **`by=`**, `hedda.drawn("sit", {...}, by="right knee")`: which joints decide it, where not all that are elsewhere should.
- **`turn=`**: from which side the figure is seen there, as a head's: 0 at us, 1.57 to positive x.
- **`P.Drawings(..., marks=...)`** that are no part of a figure, a scholar at his desk, go over in the same way by their marks.
- **`hedda.farthest(act)`**: the moments at which the figure is farthest from any of its drawings, and how it stands there: which picture to have drawn next.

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

What a pose and a walk say of a figure seen from the side goes on in the plane in which it walks, and is seen turned: a leg that swings forward comes towards us and is shorter. The depth of its joints is known from the views: what lies before the back from the side lies beside it from the front.

### The scholar with his three drawings

Nothing in his script changes.

## The rules

1. **Every drawing of a part is bent by the same joints, from its own stance.** In any pose the joints of all of them are in one place, and what a figure does to a body's drawing by itself (`trunk`) it does to each of them. In its own stance a drawing is as it was drawn, bit for bit.
2. **How far the figure is on the way from one stance to another** is one number, told by the bones that are not alike in the two, each by how unlike it is there: 0 in the one, 1 in the other. What is alike in both, a head that turns, an arm that waves, doesn't count. Only neighbours are on a way: a third stance that lies between two parts them.
3. **On the way two drawings become one shape.** Halfway both are bent to the same outline, by the joints and by what is left between them, found by laying the one on the other (`meets`). There the paint of the one goes over into the other's, within a quarter of a second at the most and at once in a fast move: the upper one comes on over the lower one and then that goes, so nothing is ever seen through.
4. **It doesn't hover.** The change is made past the middle, on the side to which the figure goes, and isn't made back before the figure is as far past the middle the other way. One that stops near the middle shows one of the two.
5. **All parts of one stance change together**, for they go by one number.
6. **What only one of two drawings shows goes behind an edge of the other**, a lap, a sleeve, an outline. It is never dissolved in the open and never folded.
7. **Which drawing is seen changes nothing of the pose.** Joints never read it.
8. **What the build can't do well it says**: two drawings too far apart to become one shape are named, with the pose halfway in which a drawing is missing.

## Where it ends

Two drawings show nothing that neither has: a coat's back can't be made up from its front, and a large turn of a body in depth needs a drawing every 45 degrees or a solid figure in a drawing's paint. Folds that come and go are drawn into the stances. What moves by weight, a hem that swings, is `c2/carriage`'s and `c2/lies`', and holds in every drawing alike.

## Kept replaceable

How two drawings are found to be alike, how far a figure is told to be between two stances, when exactly the change is made, and where the light's relief and grain of the two are joined. No new record is needed in the package so far: an outline is a `LinearPath`, a picture's net a `RestMesh`, and which is seen a value that is stepped.

With the solid figures ("correctives", shapes that belong to a pose) this shares the words `drawn` and `by=`: a shape that is added in a pose is a drawing with the same points, and is mixed, not exchanged.
