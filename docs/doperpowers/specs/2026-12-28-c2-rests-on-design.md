# A body that rests on something

A shoulder against a door, a back that slides down a wall, a cheek on a window, a head on a pillow, one asleep against another, an elbow on a table. Until now a pose puts a hand, a foot or a mark on a *point*, and only loose chains lie on anything (`rig/landing.py`). What is missing is **contact between two outlines**, a part's and a thing's, that the body behind the part answers.

## The word

```python
P.Act(ben, {1.2: {"left shoulder": {"against": door}},                 # his shoulder lies on the door; hips and back bring it there, his feet stay
            1.8: {"left shoulder": {"against": door, "pushes": .8}},   # he works at it: hips first, the trunk after, a foot set back
            3.4: {"left shoulder": {"against": None}}})                # and he stands by himself again
P.Act(mia, {(0, 2.5): {"back": {"against": wall}, "hips": {"shift": (0, -1.1)}}})                # slides down it
P.Act(tom, {1: {"head": {"against": mia["left shoulder"], "press": .5}, "eyes": "shut"}})        # and goes with her breath
```

- **`"against": thing`**: the part's own outline lies on the thing's face and not in it, wherever the thing goes. The thing is any object, or a part of another figure. `None` leaves. It is a control like `at`: named, mixed, come to and left in an act or by `.animate`.
- **`"at"`, `"by"`** beside it say where on the face, and it then goes along with that place. Without them it is free to slide: the pose and the body say where along the face it is.
- **`"press"`**, 0 to 1, .3 unless said: how far a soft part gives, and how much of the body's weight is there.
- **`"pushes"`**, 0 to 1: how hard it works at a thing that is to move, the word and the measure of a solid figure's hand.
- **The part** is a joint (`"left shoulder"`, `"hips"`, `"head"`, `"right elbow"`), a chain, which lies along the face with all its joints (`"back"`), or a mark (`"left cheek"`). An inside corner is two parts: `{"hips": {"against": seat}, "back": {"against": rest}}`.
- **`soft=`** where a part is added (`ben.add(coat, on="body", soft=.12)`): what share of its thickness can be pressed in. Flesh and cloth have a usual one, `soft=0` is wood.

`at` stays a place, `hold` a hand's grip on what it does not carry, `over` what a chain hangs over; `lands` says of what is loose that it *may* come to lie on things, `against` of what is not loose that it *does*. Solid figures take the same words (agreed with `PC-characters-3d`, 2026-12-28, who builds them there).

## What it is made of

1. **Skin** (of a part): some two dozen places along the outermost outline of the drawings there, on the side that can touch, as expressions that go with the figure's bending. For a joint those around it, for a chain those along it.
2. **Face** (of a thing): for a place, how deep it is inside the thing's outline, which way is out, and which place of the face that is. A wall, a door or a cushion keeps its shape, so its own outline is known beforehand and goes by its matrix; what bends, another figure's shoulder, goes by the places that ride on it.
3. **The body answers.** Of all ways to bring the skin to the face, the one that costs least, worked out in closed form (weighted least squares, two steps): to lean from the feet is cheap, to shift the hips without leaning dear, to bend back and neck dearer; each contact one condition, across the face only. Then the legs are taken as now, so feet stay, and what they move is made good once more along the face. A limb (elbow, knee, hand) turns first and the body gives the rest. The pose is what the body wants, the contact what it can't avoid.
4. **What is soft gives.** Where the skin is still in the face, by `press` of what the part can give, it is laid onto it, and what is pressed away comes out beside it along the face. These are columns more in the bending that a drawing has anyway (`skin.Added`, as a jaw's), so vector, painted and imported parts, their light, brush marks and shadows follow, and the engine needs nothing new.
5. **When the support goes away** it stays with the thing as far as its feet let it, and past that stands by itself again as the pose has it, over a stretch of the way and not at once. It doesn't fall: a fall is a pose.

Everything is a formula of the frame, without memory: any frame alone, a shard and `to_wire(at=)` are the same by construction, and a script reads it by the formula that draws it.

**Tried in numbers:** a soft round part with 24 places comes out flat to .3 % of its size on a wall and .6 % on a round face, wider beside it, with 97 to 99 % of its area; a shoulder .7 from a wall comes to it in two steps to within 1e-5 of a unit, by a lean of 13°.

## Acceptance

- On every frame with the contact whole, skin and face are within a pixel at 1080p (inside the give of a soft part, on it where it is hard); the feet stay; nothing jumps as it comes, slides or goes.
- A film that says no `against` has the bytes it had.
- It costs less than .1 ms of a frame for each contact.
- Films to look at: a shoulder pushes a door open; a back slides down a wall until she sits; one sleeps against another whose chest breathes. After these an elbow on a table with the head in the hand, a cheek on a window, a cushion that gives.

## Where it ends

- **Nothing is moved by being leaned on.** The door is opened by the author, or by a value that both read; he stays on it.
- **Two who hold each other up** are a circle: one of them leans, the other stands as posed. Said both ways it is refused, with that remedy.
- **Only what a pose names touches.** A body does not keep off the furniture by itself.
- **It is the picture's outlines that touch.** A cheek pressed to a pane that lies between us and the face has no outline there; that flattening is a drawing's.
- What a pose sends farther than the body gets stops short and says by how much, as a hand does (`ReachWarning`).

## With what is there

`contact.py` becomes the one place for skins and faces. `landing` takes its faces from there where that is simpler: the floor is a straight face and no longer a capsule forty chains thick. It keeps its steps, since what falls has a memory and this has none. A hand on a cup stays `at`; `{"right hand": {"against": wall}}` is the new one. A strip over a rail reads the rail's face if that helps it.

## Order

1. Skin and face, straight and outlined; one contact of a body part; `pushes`; the door. 2. A chain along a face, sitting down; the wall. 3. Faces that bend and breathe; the sleepers. 4. The give, on all kinds of drawing. 5. Limbs; the elbow; things that give. Each step ends with its film.
