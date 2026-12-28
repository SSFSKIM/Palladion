# The body between the limbs answers them

A drawn figure's hands and feet do what a pose says, and between them it stands as a plank: chest, shoulders and hips go as one piece, no force goes from the feet to the hands, it turns round as a whole. An author leaves the body out and always will. So the figure works out what nobody said.

## The words

```python
porter = P.Rig(..., answers=1)                                                    # how much of it there is; 0, as today, unless said (see "Until it is on by itself")
P.Act(porter, {1.0: {"hands": {"at": crate, "pushes": .3}},                       # a polite push
               2.2: {"hands": {"at": crate, "pushes": 1}},                        # all he has: a foot goes far back, hips low, one line from the foot to the shoulders
               3.4: {"right hand": {"at": shelf}, "left hand": None},             # up to it, with that side of him
               4.4: {"turn": -1.57},                                              # head, chest, hips, and the feet step round
               5.6: {"left foot": {"at": (2, 0)}, "answers": .4},                 # the weight goes to the other one, then this one is lifted and set down
               6.8: {"stands": "tired"}})
```

- **`pushes`, `pulls`, `lifts`** beside a hand's `at`: how hard it works there, 1 as hard as somebody can; or a way, `{"pushes": "up"}`, `{"pushes": {"forward": .6, "up": .3}}`. The first two are a solid figure's words with its meanings. `lifts` is `pulls` up.
- **`answers`** is the one number: of a figure (`P.Rig(answers=)`), of an act (`P.Act(..., answers=)`), of a pose. Above 1 is louder than life.
- **`stands`**: a way of standing by name or some of several, `"easy"`, `"stiff"`, `"tired"`, `"eager"`, `"proud"`, `"shy"`, as a walk has moods.
- Everything else is said as before, and **what is said of a part stays as it is said**: hips that a pose shifts are shifted by that, and only what isn't said is worked out round it.

## What it is made of

**1. A body in space that is in balance** (`rig/balance.py`). Seventeen numbers say how a body stands: hips (place and three turns), chest on hips (three turns), each shoulder (forward, up), each foot (over the ground). Of all that bring hands and feet to their places the least troublesome is taken, by least squares. What makes it act is that **what hands push against pushes back, and all of it comes down to the ground under the feet**: who pushes hard needs a foot far behind and leans, who pulls hangs back in the rope, who lifts gets his hips over his heels. Beside that: arms and legs stay out of their last tenth; the back stays out of the way of the force; the shares of arm, chest and hips in a reach, and of neck, chest and hips in a look, are people's (`rig/people.py`). It knows some lengths and nothing of drawings or bones, so solid figures can ask it too.

**2. Asked at the poses, while the script is built.** The drawn joints and, of a figure of several sides, their place across (`Views.forward`, `Views.across`) give the body its measures. At each pose of an act it is told where hands and feet are, with what force, where the figure looks and what is said of the body; feet that nobody put anywhere may step if the pose asks for it. Seen from the figure's side the result is hips' shift, turns of hips and back, twist, shoulders, feet: **values of their own, added to the pose's as a walk's are**. So a pose is still what the author said and can be named, saved and blended; a frame reads values and nothing is solved in it.

**3. In the order of its cause.** Between two poses each part has its own time. What works goes from the ground up: foot, hips, chest, shoulder, hand, the more so the harder it is; a light reach, a point and a look go from the eyes and the hand down; a turn goes head, chest, hips, feet. An act's anticipation and its settling hold for these ways too.

**The way between two poses under load** is where it comes apart first (the first three films, watched frame by frame: single poses good, the way between them not), so it has rules of its own:

- *A force has a course.* It comes on after the foot has landed and the hands are there, holds, and ends when the thing gives or he lets go. The hips lead it; the hands are the last to leave, when he stands without it. Who works neither goes back before he goes nor past where he stops: that is for what is free.
- *A thing that gives way takes him along.* The body still leans into what is gone: pushing he falls after it, pulling he goes backwards, and a foot catches him, all from the balance without the force while the hips have their speed. It gives when it goes off faster than one follows by pushing, or where a pose says so (`"gives": 1`).
- *A hand on a thing that moves stays on it*: its place is the thing's on each frame, and only the approach has a time of its own. So what else plays is known where the body is worked out.
- *Weight takes time*, by how deep it goes: half a leg is .4 to .6 s. The body has its shortest time, and the hands wait for it.
- *A load is taken* in this order: hands close, arms go straight, hips and back take it, the thing leaves the ground, the later the heavier. A hoist: the knees dip, the body drives, the arms finish.
- *A heel* is up on the frame as far as the leg needs it, so that a leg that drives stays straight.

**4. Feet** that stand elsewhere at the next pose go there one after the other, each lifted when the hips are over the other one. A turn has them step round as far as the hips are ahead of them.

**5. Standing.** Who has nothing to do has its weight on one leg, hip up there, shoulders against it, now and then goes over to the other, and is never quite still, by people's own numbers for that.

## Why not the two ways first thought of

- *A rule on the drawn skeleton (A)* has no depth: no twist from a one-handed push, no turn, no weight on a leg aside; each would be a rule by itself.
- *The solid figures' own solver under the drawing (B)*, tried on the push with a hidden body of the porter's measures: it works, 30 ms an act. But its answer to a force is a table (`WORK`), taken from people's proportions and pushes of up to about half the body's weight: at full force it has the hips half a leg ahead of the foot he pushes off from, where balance wants eight tenths; nothing in it knows whether a figure would fall; and what it says goes to bones, so what an author said of a drawn hip would have to be guessed back.
- This is B's idea with a smaller body that has the balance B lacks. **Footage?** It has no memory of anybody's motion: poses are the author's, timing is `P.Act`'s with its pushing, and the number goes above 1.

## With what is there

- **Contact** (`against`): this gives the pose at the build, contact's own small answer is the frame's last word for what can't be avoided. What `_pushing` does there (hips down and ahead, a foot back) comes here: a shoulder against a door is one more place where a force is.
- **Views** (`heads-next`): turns of one part are `chest turn` and `hips turn`, radians more than the figure's `turn`; this writes them.
- **A walk** has the legs and hips while it walks; what the chest does for a hand or a look goes on over it.
- `answer` in `stance.py` (a raised arm's lean) is this, smaller: with `answers` it is left out.

## Where it ends

- It is for what stands on two legs and has a back. On four legs nothing answers yet (a body between two pairs of legs is another body); no figure that isn't on its feet is balanced (it falls, sits, lies as posed), its back still goes with its hands.
- It doesn't plan: it keeps off no furniture, walks no farther than some steps, and a fall is a pose.
- What is told by values that change during an act is taken as it is at the pose's line of the script.

## Until it is on by itself

`answers` is 0 and a film without the word has the bytes it had. Films of the older scenes before and after decide whether it becomes 1.

## Order

1. Balance at the poses, the words of force, timing, the way between under load, what gives way: *the porter pushes, pulls, lifts*. 2. Feet: *a foot set back, two steps, back again*. 3. The turn: *he turns round, talking*. 4. Standing and its ways: *five who wait*. 5. Two acts at once, hand over hand, a throw: *Hedda and the boy*. 6. The porter's moments again; the older scenes before and after.
