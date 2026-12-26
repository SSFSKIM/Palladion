# Characters that move: six scripts

What an author writes, agreed with `C3-Manim-Advisor` on 2026-12-23, before it is built. Child of `C2`'s Rigs and Themes in `2026-12-05-phase1-studio-visual-core.md`.

## 1. A girl drawn in code waves

```python
import palladion as P

COAT, SKIN, NAVY, HAIR = "#d8573c", "#f2c3a0", "#27304f", "#3a2030"

girl = P.Rig(
    joints={"hips": (0, 1.9), "chest": (0, 2.8), "neck": (0, 3.25), "head": (0, 3.8),
            "shoulder": (.4, 3.0), "elbow": (.8, 2.4), "hand": (.95, 1.7),
            "hip": (.2, 1.8), "knee": (.24, 1.0), "foot": (.22, .12)},
    chains={"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"},
    sides=("arm", "leg"))                                   # "left arm" and "right arm", "left hand" and "right hand"

for side in ("left", "right"):
    girl.add(P.Limb(width=(.34, .27, .2), color=NAVY), on=f"{side} leg")
    girl.add(P.Limb(width=(.28, .23, .17), color=COAT), P.Circle(.13, color=SKIN).move_to(girl[f"{side} hand"]),
             on=f"{side} arm")
girl.add(P.Limb(width=(.85, .75, .3), color=COAT), on="body")
girl.add(P.Circle(.5, color=SKIN).move_to((0, 3.9, 0)), hair, on="head")

UP = girl.pose({"right shoulder": 115*P.DEGREES, "right elbow": 50*P.DEGREES, "body": -5*P.DEGREES})
OUT = UP | {"right elbow": 15*P.DEGREES, "head": 6*P.DEGREES}

scene = P.Scene(fps=30)
scene.add(girl)
scene.play(P.Act(girl, {.5: UP, .8: OUT, 1.1: UP, 1.4: OUT, 2.1: girl.rest}))
```

- `on=` a joint, and the part turns with it. `on=` a chain, and it bends along it: a sleeve with its folds as well as a plain limb. What is added later lies on top.
- Left and right are hers. She faces us, so the joints typed at positive x are her left ones, and `sides=` makes the right ones from them.
- `P.Act` goes through its poses at those seconds without stopping at each. The hand comes a little after the elbow, and the elbow after the shoulder: `overlap=.06`, or `0`.
- A key of `P.Act` may be a spoken word: `{voice.cue("hello"): UP, voice.cue("bye") + .3: girl.rest}`.
- A pose names only what it moves, so another play can move the other arm. `P.mix(UP, OUT, .3)`, `UP.mirrored()`, `UP.only("right arm")`, `girl.get_pose()` are poses too.
- One joint: `girl["right elbow"].animate.rotate(40*P.DEGREES)`. `girl.animate.set_pose(UP)` is the plain move to one pose.

## 2. She walks to the door and takes the handle

```python
walk = P.Walk(girl, to=door.get_left() + .7*P.LEFT)
scene.play(walk)
scene.play(girl["right hand"].animate.reach(handle.live.get_center()))
scene.play(P.Rotate(door, -70*P.DEGREES, about_point=hinge))          # the hand stays on the handle
scene.play(girl["right hand"].animate.release(), P.Walk(girl, to=9*P.RIGHT, mood="tired"))
```

- A foot on the ground does not slide, whatever the distance, the time or the ease. `stride=`, `bounce=`, `lean=`, `swing=`; `mood="tired"`, `"proud"`, `"sneaky"` are sets of them, which an author can write too. `ground=hill` walks over a curve.
- `reach` bends the elbow by itself. The other way: `girl["right elbow"].bend = -1`. Out of reach, the arm goes nearly straight, without a snap, and the body leans if `lean=` allows it.
- `girl["left foot"].always.reach(step)` holds from the start.

## 3. An imported fox, whose tail follows

```python
art = P.SVGMobject("art/fox.svg", height=3)
fox = P.Rig(art, joints=art["joints"],                       # a layer of dots, named in the drawing
            chains={"back": "hips chest head", "tail": "hips t1 t2 t3 t4", "ear": "head ear1 ear2"},
            parts={"back": ["body", "chest-fur"], "tail": "tail", "ear": "ear", "head": "head"},
            loose={"tail": P.Spring(frequency=1.6, damping_ratio=.25), "ear": P.Spring(frequency=5, damping_ratio=.4)})

fox.set(frames_held=2)                                        # drawn on twos; the camera stays on ones
scene.play(P.Act(fox, {.3: CROUCH, .55: LEAP, 1.0: LAND, 1.2: SQUASH, 1.6: fox.rest}),
           fox.animate(run_time=.7, path_arc=-P.PI/2).shift(4*P.RIGHT).at(.3))
scene.wait(1)                                                 # the tail goes on swinging, and settles
flag = P.Dot(P.Spring(frequency=2, damping_ratio=.3).follow(x.value))   # the same spring, for anything
```

- The parts stay where they are in the file's tree. `parts=` may be left out where parts and chains have one name.
- `SQUASH = fox.pose({"back": {"stretch": .7}})` makes the back shorter and as much wider.

## 4. A face, a hand and a head that turns

```python
head = P.Drawings({"front": front, "three-quarter": quarter, "side": side}, along="turn")   # three drawings of one head
mouth = P.Drawings({"smile": smile, "oh": oh, "sad": sad})
hand = P.Drawings({"open": open_hand, "point": pointing, "fist": fist})

scene.play(head.animate.set(turn=.8), mouth.animate.set(oh=.6))      # between the drawings
scene.play(hand.animate(run_time=0).set(drawing="fist").at(.4))      # another drawing, from one frame to the next
girl["right elbow"].correct({110*P.DEGREES: sharp_elbow})            # her own drawing of the bent elbow
```

- Drawings of one part that pair up blend, as many as are wanted at once; others only swap, and `set` says which paths did not pair.
- On a rig, `turn`, `oh` and `hand="fist"` are in a pose like an angle: `girl.pose({"mouth": {"oh": .6}, "right hand": "fist"})`.

## 5. The same scene at night

```python
DAY = P.Theme(ink="#2b1d2f", skin="#f2c3a0", coat="#d8573c", sky=("#8fd0ee", "#fdf3da"), line=3, corner=.12, font="fonts/Fraunces.ttf",
              color="ink", stroke_width="line", background="#fdf3da", shadow=P.Shadow(color="ink", opacity=.25))
NIGHT = DAY.but(skin="#7f7fb0", coat="#6a3357", sky=("#0b1030", "#3b2a5e"), background="#0b1030")

scene = P.Scene(theme=DAY)
coat = P.Limb(width=(.85, .75, .3), color="coat", stroke_color="ink", stroke_width="line")
card = P.RoundedRectangle(corner_radius="corner", fill_color=P.LinearGradient("sky"), shadow=True)
scene.play(scene.animate.set_theme(NIGHT), run_time=4)               # dusk falls over everything that names a token
```

- An unknown token stops at its line and names the nearest tokens and colours. A theme can't name a token as a colour is named. `P.token("line") * 2` is for arithmetic, and a token may be a function of the others, `edge=lambda theme: theme["coat"].darker(.3)`.
- In a scene whose theme has tokens, what is told no colour has the theme's and goes with it.
- `P.set_theme` changes what is made afterwards; `scene.set_theme` the scene, from its first frame or, after a play, from that line on; `scene.animate.set_theme` takes it there over a time.
- `boy.recolor({"#e46b40": "coat"}, near=.3)` lets a drawing with plain colours follow the theme, the shades of each colour with it.

`python3 scene.py --theme NIGHT` draws the whole scene in the other.

## 6. Drawn keys that code bends: a splash, and the scholar's head

```python
splash = P.Drawings("art/splash/*.png", trace=True, height=2.4)      # nine drawings of one splash, as shapes
splash.mark(foot="foot", left="tip-left", crown="crown", right="tip-right")    # places named in the drawings
splash.set(frames_held=2)
scene.play(splash.animate(run_time=.75, rate_func=P.linear).set(drawing=8),
           splash["crown"].animate(run_time=.75).shift(wind.value * P.RIGHT))    # the wind bends whichever one shows

head = P.Drawings({"reading": reading, "rising": rising, "front": front}, marks=HEAD_MARKS)    # the same names in each
scene.play(P.Act(scholar, {0: READING, .5: LIFTED, .9: LOOKING}))      # the marks go smoothly, the drawing changes once
```

- The files stand in a row by the numbers in their names. Without `trace=True` they are pictures, which bend as well, by what is painted of them.
- A drawing is bent by its marks, and what lies between follows smoothly; it needs no bones. A mark is a named part like a joint: it moves, follows a value, is in a pose, springs.
- Between two poses with different drawings the marks go from one to the other, and the drawing changes at the fastest frame; `P.Act(..., change="blink")` waits for the eyes.
- `palladion parts` draws a sheet of the bends between two drawings and says where one folds. The answer to a fold is another drawing between them.

## The same words for a solid figure

Settled 2026-12-25 by `C2-rigs` and the root's writer, for `PC-characters-3d`: a film's drawn girl and its solid one are directed with one vocabulary. Angles are radians (`20*P.DEGREES`), as everywhere in the SDK.

**Words of the figure,** the same for both: `P.Act(who, {second: pose})` with `push`, `overlap` and `times`; a pose as a value (`|`, `P.mix`, `.mirrored()`, `.only()`); expressions by name with amounts (`{"happy": 1, "surprised": .6}`); `blink`; `look_at(thing, head=.8)`; `turn`, `nod`, `tilt`; `alive` (breathes, shifts its weight, blinks); `P.Walk(who, to=, mood=, stride=, bounce=, lean=)`; `hand.reach(point)` and `.release()`, `{"right hand": {"at": "mouth"}}`; `P.Spring` for what hangs. To come for both: holding a thing with named fingers, a breath that is directed (a sigh, a held one), and speech, which follows bodies, faces and animals.

**Words of the drawing,** which a solid figure has no use for: `P.Drawings`, `along=`, `marks=`, `over=`, `behind=`, `ink=`, `view=`, and `eyes=`, `brows=`, `mouth=` as places read off a picture.

**Where a drawn figure's word doesn't fit a solid one.** Today's words stay; the figure's own come beside them, and no scene breaks:

| Written today | What it means | The figure's word |
|---|---|---|
| `{"right shoulder": 110*D}` | a turn in the picture's plane from how it was drawn | where the limb points, in the body's own directions: forward, up, aside |
| `{"right arm": {"stretch": .7}}` | drawn shorter, so that it comes towards us | the same word: a part of the arm's direction is forward. A drawing seen from the front shows that part as shortening, so one word may give both of these two |
| `elbow.bend = -1` | a side of the picture | where the elbow points, in the same directions |
| `turn` of a `P.Face`, from how it was drawn; of a `P.Head`, from facing us | | from the body's own front; towards us is a target, `look_at(camera)` |

`look=(.5, .1)`, a share of the eye's travel, stays as an amount; `look_at` is the word to teach.
