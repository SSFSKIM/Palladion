# The body between the limbs answers them

A drawn figure's hands and feet do what a pose says, and between them it stands as a plank: chest, shoulders and hips go as one piece, no force goes from the feet to the hands, it turns round as a whole. An author leaves the body out and always will. So the figure works out what nobody said.

**Where this stands (28 December 2026).** Built on branch `c2/answers`, which stands by itself: it holds `c2/figures-55` as of 83f19b8df4 and is in no landing. Push, pull and lift with the way between the poses are done, and with them what gives way, a throw, a back or a shoulder against a thing, feet that step, standing. What is written down only, each with its first step, is at the end ("What comes next").

## The words

```python
porter = P.Rig(..., answers=1)                                            # how much of it there is; 0 unless said, and then no film is other than it was
hands = lambda **k: {f"{s} hand": {"at": (x.value, 2.7), **k} for s in ("left", "right")}
P.Act(porter, {1.0: hands(pushes=.3),                                     # a polite push
               2.2: hands(pushes=1),                                      # all he has: a foot goes far back, hips low, one line from the foot to the shoulders
               3.4: hands(pushes=1, gives=1),                             # and here it gives way: he falls after it, and a foot catches him
               (4.0, 4.6): {"left hand": {"at": None}, "right hand": {"at": None}},
               5.6: {"right hand": {"at": shelf}},                        # up to it, with that side of him
               6.4: {"turn": -1.57},                                      # head, chest, hips, and the feet step round
               7.6: {"body": {"against": wall, "pushes": 1}},             # with his back against it: the feet go away from it
               9.0: {"body": {"against": None}, "stands": "tired"}})
```

- **`pushes`, `pulls`, `lifts`** beside a hand's `at`: how hard it works there, 1 as hard as somebody can; or a way, `{"pushes": "up"}`, `{"pushes": {"forward": .6, "up": .3}}`, or `(x, y)`. Two hands that work at one moment share it: 1 and 1 is one push. `pushes` stands beside `against` too, for what of the body lies on a thing.
- **`gives`**, 0 to 1: what that hand (or that part) works against gives way at this pose, by so much. Nothing works against it any more until a pose says so again.
- **`answers`** is the one number: of a figure (`P.Rig(answers=)`), of an act (`P.Act(..., answers=)`), of a pose. Above 1 is louder than life.
- **`stands`**: a way of standing by name or some of several, `"easy"`, `"stiff"`, `"tired"`, `"eager"`, `"proud"`, `"shy"`, as a walk has moods.
- **`None`** for a part, `{"hips": None}`, leaves it to the body again, which a pose before had said something of; a hand or a foot is put nowhere any more then, and does no work.
- Everything else is said as before, and **what is said of a part stays as it is said**: hips that a pose shifts are shifted by that, and only what isn't said is worked out round it.

## What it is made of

**1. A body in space that is in balance** (`rig/balance.py`). Seventeen numbers say how a body stands: hips (place and three turns), chest on hips (three turns), each shoulder (forward, up), each foot (over the ground). Of all that bring hands and feet to their places the least troublesome is taken, by least squares. What makes it act is that **what hands push against pushes back, and all of it comes down to the ground under the feet**: who pushes hard needs a foot far behind and leans, who pulls hangs back in the rope, who lifts gets his hips over his heels. Beside that: arms and legs stay out of their last tenth; the back stays out of the way of the force; the shares of arm, chest and hips in a reach, and of neck, chest and hips in a look, are people's (`rig/people.py`). It knows some lengths and nothing of drawings or bones, so solid figures can ask it too.

**2. Worked out while the script is built** (`rig/answering.py`, `rig/moving.py`). The drawn joints and, of a figure of several sides, their place across (`Views.forward`, `Views.across`) give the body its measures. At each pose of an act it is told where hands and feet are, with what force, what of the body lies on something, and what is said of the body: from that come the places of the feet. Then the body goes through the whole stretch at once, sixteen moments a second, balance and bends and all, with what it weighs in motion: what gathers speed is held by the ground too, so nobody is flung about. Seen from the figure's side the result is hips' shift, turns of hips and back, twist, shoulders, feet: **values of their own, added to the pose's as a walk's are**. So a pose is still what the author said and can be named, saved and blended; a frame reads values and nothing is solved in it.

**3. In the order of its cause.** Between two poses each part has its own time. What works goes from the ground up: foot, hips, chest, shoulder, hand, the more so the harder it is; a light reach, a point and a look go from the eyes and the hand down; a turn goes head, chest, hips, feet. An act's anticipation and its settling hold for these ways too.

**The way between two poses under load** is where it comes apart first (the first three films, watched frame by frame: single poses good, the way between them not), so it has rules of its own:

- *A force has a course.* It comes on after the foot has landed and the hands are there, holds, and ends when the thing gives or he lets go. The hips lead it; the hands are the last to leave, when he stands without it. Who works neither goes back before he goes nor past where he stops: that is for what is free.
- *A thing that gives way takes him along.* The body still leans into what is gone: pushing he falls after it, pulling he goes backwards, and a foot catches him, all from the balance without the force while the hips have their speed. It gives when it goes off faster than one follows by pushing, or where a pose says so (`"gives": 1`).
- *A hand on a thing that moves stays on it*: its place is the thing's on each frame, and only the approach has a time of its own. So what else plays is known where the body is worked out.
- *Weight takes time*, by how deep it goes: half a leg is .4 to .6 s. The body has its shortest time, and the hands wait for it.
- *A load is taken* in this order: hands close, arms go straight, hips and back take it, the thing leaves the ground, the later the heavier. A hoist: the knees dip, the body drives, the arms finish.
- *A heel* is up on the frame as far as the leg needs it, so that a leg that drives stays straight.

**4. Feet** that stand elsewhere at the next pose go there one after the other, each lifted when the hips are over the other one. They stay as long as one stands well where they are, also from one act to the next and where a pose has put them. A step takes the time that a step takes: where a pose leaves none for it, the foot lands after it. What he goes to finds them on the ground: before a push has all its force, before he is down at what he lifts; and they, the knees and the heels keep out of what he works against. A turn has them step round as far as the hips are ahead of them.

**5. A head that looks round takes chest and hips along** as far as people do (`people.LOOKS`), also where only the head has an act; and eyes that are on something keep the head up while the back goes down. A hand that is put somewhere holds them back, for it would go with them.

**6. Standing** (`rig/waiting.py`). Who has nothing to do has his weight on one leg, hip up there, shoulders against it, now and then goes over to the other, and is never quite still, by people's own numbers for that.

## Why not the two ways first thought of

- *A rule on the drawn skeleton (A)* has no depth: no twist from a one-handed push, no turn, no weight on a leg aside; each would be a rule by itself.
- *The solid figures' own solver under the drawing (B)*, tried on the push with a hidden body of the porter's measures: it works, 30 ms an act. But its answer to a force is a table (`WORK`), taken from people's proportions and pushes of up to about half the body's weight: at full force it has the hips half a leg ahead of the foot he pushes off from, where balance wants eight tenths; nothing in it knows whether a figure would fall; and what it says goes to bones, so what an author said of a drawn hip would have to be guessed back.
- This is B's idea with a smaller body that has the balance B lacks. **Footage?** It has no memory of anybody's motion: poses are the author's, timing is `P.Act`'s with its pushing, and the number goes above 1.

## With what is there

- **Contact** (`against`): this gives the pose at the build, contact's own small answer is the frame's last word for what can't be avoided. What `_pushing` does there (hips down and ahead, a foot back) comes from here where the figure answers: a shoulder against a door is one more place where a force is.
- **Views** (`heads-next`): turns of one part are `chest turn` and `hips turn`, radians more than the figure's `turn`; this writes them.
- **A walk** has the legs and hips while it walks; what the chest does for a hand or a look goes on over it.
- `answer` in `stance.py` (a raised arm's lean) is this, smaller: with `answers` it is left out.

## Where it ends

- It is for what stands on two legs and has a back; of any other figure nothing answers, and nothing is harmed. Who isn't on his feet (he falls, sits, lies as posed) isn't balanced; his back still goes with his hands.
- It doesn't plan: it keeps off no furniture, walks no farther than some steps, and a fall that no foot catches is a pose.
- What is told by values that change goes with them where it is a hand's or a foot's place, or something played beside the act; all else is taken as it is at the act's line of the script.
- A figure of several sides is worked out in the plane of its side view and seen turned. Depth is seen by the hips' way aside, the contrapposto and the turns, not by hands that work to its side.
- It costs a build .7 to 1.3 s for an act, 1.6 to 4 s where a part of the body lies on something, and a frame nothing.

## How it was judged

Films of a drawn figure that only says hands (`one.py` of the porter: push, pull, lift, what gives way), looked at frame by frame, and stick figures for the rest. `rig/tests/test_answering.py` holds what they taught: weight and work over the feet for long legs and short ones, a push from the ground up, no foot that slides, one foot set before going down, one step that catches him, what a pose says stays, the engine's film as the script reads it and a walk after it. Twenty-one films without the word (faces, heads, looks, walks, turns, contact, life, hands that hold) have the bytes they had on 83f19b8df4. Some hundreds of acts put together at random, one after another, show no part that starts elsewhere than it was left and none that jumps (`tries/fuzz.py` in the notes' folder of this work). An independent review found what single acts don't show, and that is mended: feet that jumped between acts and after a walk, steps in no time, hands drawn off their places by a look, shoulders thrown about for a balance that a pose denies.

## What comes next

Nothing here is begun unless it says so. Each has what is known and the first step.

- **Standing on one leg and its manners** are built and on with `answers`. Open: feelings. Agreed with their author (`2026-12-28-c2-feelings-in-the-body-design.md` on `c2/feels-body`): a feeling is an offset to a `Manner`, and the order is pose, this, how he stands with what he feels, breath. Known limit: what a part rests on goes by the turn of the whole figure and not of a chest turned by itself. *First step:* `stands()` takes a sum of such offsets. Whether a figure with `alive` stands so without `answers` is the owner of the rigs' to say.
- **The later `c2/figures-55`.** Merged is 83f19b8df4. From d24d67d979 on it has `c2/holds-next` (7f4215cd95) in it, so that one merge is enough. What is met there: `_placing(hand)` gives four numbers where a figure is posed otherwise than it is seen, the last two of them the place as it is seen; `misses` gives `Short(off, long, sure)`; `places.Against` says what a part of a drawn figure rests on; and `{"hips": {"at": (x, y)}}` works, so what the body does for its hips must be scaled by one less that reach at the root, or the two add. Hands of a figure that faces us are then told in the picture, so the body needs the frontal frame (`_Frame` has one for a figure drawn only from the front; one of several sides that is turned to us uses the side's). *First step:* merge, run `test_answering.py`, then a stick figure of two sides at turn 0 with a hand put to the side.
- **A turn.** It is thought to become a module of its own, also for figures that don't answer, with `_turns`, `_Turned`, `_Sways`, `_Less` and the hips' `aside` from here. What is wrong in it: feet pivot more than they step, the head's and chest's lead is the same for a slow turn and a quick one, no dip and no push off, arms hang on as if fixed, half a turn passes the front evenly instead of quickly, a hand at work doesn't hold the shoulder back, and from .45 radians on there is a step at once where there was none. *First step:* the plan of a turn (who leads by how much, how many steps, the dip) as one function of angle and time, looked at in sticks. The guide's "A body turns one part after another" changes with it.
- **Hedda** (rope good, throw modest). The throw's keys let go too early and too slowly. *First step:* let go farther on, where the hand is fastest, and a key for the follow-through, before anything in the code; then look whether the wind-up is large enough.
- **The boy at the root.** When it gives he should sit down; the body can't sit on the ground. *First step:* the seat as one more place that bears weight in `balance.edges`, and a fall that no step catches ends there.
- **The porter's moments** by ends only: a draft of the whole shot is `films-src/porter/night.py` in the notes' folder of this work. Never built to the end: it takes more than 8 minutes, two thirds of them for making the figure, near a third in `against._face_to` at its first read. *First step:* that first read, then one moment at a time beside the old film.
- **Older scenes before and after, and the default of `answers`.** Untouched. *First step:* `answers=1` in the examples that have figures, two films side by side each; the default follows from what they show.
- **An error where a word does nothing:** `stands` with `answers=0`, or of a figure without two legs, says nothing now. *First step:* a warning where the act is made.
- **Small things known and left.** A foot put where its ankle is while its heel is up, `{"at": figure["right foot"].get_center()}` in the middle of a push, counts as held half up: say the place on the ground. `"answers": 0` while he still works brings him down into his knees for a moment before he stands. How he stirs by himself is in the film and not in what a script reads, so a foot is found up to a tenth of a unit from where `get_center()` has it.
- **Arms** that are free don't help him balance, and a thing gives way only where a pose says so, not by itself when it runs from the hands.
- **Four legs**: another body between two pairs of legs. *First step:* a `Body` with two pairs of sockets; `balance` counts feet already by how much they bear.
- **The guide** has nothing on it yet; it comes with the landing that brings this.
