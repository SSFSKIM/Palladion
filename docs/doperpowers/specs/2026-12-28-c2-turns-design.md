# A turn that goes part after part by itself (C2)

Child of `C2`, beside `2026-12-28-c2-body-answers-design.md` (a body that answers its limbs, branch `c2/answers`). **Status (2026-12-28): accepted by the coordinator of the rigs to be built as it stands; nothing of it is built, not the plan of a turn either, since the owner paused new work before it began.** The numbers under "What people do" are measured. Those under "Who leads" are proposals until a film has been looked at.

## Purpose

One told turn, `{"turn": 1.57}`, moves a whole drawn figure at once: head, chest, hips and feet over one time. On the night porter's shot the plain front drawing stood in for about five frames of a turn of 180°, "as another person". `c2/heads-next` gave the parts numbers of their own (`"chest turn"`, `"hips turn"`, one for each foot; D21 of the rigs' plan), and with those his turn reads well. But only an author who knows of them gets that. The good turn has to be what one plain line gives.

What it introduces: **the plan of a turn**, one thing that says when each part goes, how far, and which foot carries, from how far the turn is and how long it has. Drawn figures, the body that answers and heads alone take it, and solid figures could. It opens looking back, coming about in a walk, a start, a dance step. It ends at one body on its feet: a turn in the air, on a chair or carried by another wants plans of its own.

## What must be true

1. A told turn of a standing figure goes eyes, head, chest, hips, feet in steps, each with its own begin and end inside the told time; only arms, cloth and the last of the weight settle after it.
2. How far apart they are follows from the angle, the time and the act's way of moving, never from one fixed table.
3. A foot that carries doesn't slide, turn or change its drawing. It is lifted, turned, set down, and then the other. The hips are over the foot that stands.
4. A hand told to a place stays there until the chest has gone too far for it; a free arm comes after the chest. Nothing crosses the body in one frame unless it is drawn as a smear.
5. Where a pose tells a look and a turn of the head, the eyes go first. That holds for busts and heads alone too.
6. A part's own number, told by the author, wins for that part. A pose stays what its author said: what comes of the turn is added to it and is no part of `get_pose()`.
7. There is one plain way to say "all at once".

## What people do

Measured in the CMU recordings (mocap.cs.cmu.edu, free for all uses; 1346 files): 44 whole turns on the spot, with both feet, and 231 looks aside with the feet still. Middle values. Scripts and all numbers: `docs/doperpowers/ledgers/2026-12-28-c2-turns/`.

| | 60–110° | 110–215° |
|---|---|---|
| Steps | 2 | 3 to 4 |
| The head is ahead of the hips by | .03 s when slow, .07 s when quick; 5 to 18° | .17 s; 21 to 37° |
| The hips are ahead of the feet by | 13 to 20° | 19 to 27° |

- A step turns a foot by 60 to 75°. The first foot is off as the hips begin. In slow quarter turns that is the foot on the side he turns to (.88 of them), in quick ones mostly the other (.73).
- The chest goes nearly with the hips: 2 to 6° ahead.
- Looks aside with the feet still: a head that goes 20 to 35° takes the chest 25° and the hips 16° along, one that goes 35 to 55° takes them 37° and 23°. These are only looks in which the hips went 12° or more; in most looks the head goes farther alone (`people.LOOKS` on `c2/answers` has the middle of all moments).
- The hips sink by 1 to 2 % of a leg, by 5 % in quick quarter turns.

There were no turns under 60° that both feet made, so nothing is known of those from here. Some of the recordings are acted walks and dance, and the quarter turns are of six people.

## Who leads, and by how much

The order is that of the recordings, and of how animators turn a figure; they pull it apart. Here by about 1.4, as the walks are pushed (the owner, 2026-12-24), the chest most, for a flat drawing shows it least. **How far is the owner's taste: to be shown at 1.0, 1.4 and 1.8 of what the recordings have, side by side.** The numbers below are for 1.4.

One lag `d` in seconds, from the head to the hips, sets the rest: `d = .12 sqrt(angle x seconds)`, radians and seconds, and never more than a quarter of the told time, nor so much that the head is more than 50° ahead of the chest or the chest more than 20° ahead of the hips. The eyes set out `.35 d` before the head and the chest goes `.55 d` after it. The head begins with the told time, the hips and the last foot end with it.

| Turn | Seconds | `d` | Feet |
|---|---|---|---|
| 20° | .44, not told | 1 frame of 24 | none moves; hips and chest are round, and the feet come along with the next turn that takes them farther |
| 90° | .74, not told | 3 frames | 2 steps |
| 180° | 1.14, not told | 4 to 5 frames | 3 steps |
| The porter's 180° | .52, told | 3 frames | 2 steps |
| 180° | .25, told | 1 to 2 frames | 2, nearly one |

- **Not told how long**: `.35 s + .25 s` for each radian, before the pose's moment. Today every turn takes .60 (`setting_out.OTHER`).
- **The way of moving** is what an act already has. `push` is how far he winds up the other way, how far he sinks and how far he goes past. `overlap` pulls the parts apart or together, `overlap=0` is all at once, and `overlap={"turn": 0}` the turn alone.
- **Two told turns the same way with no rest between them are one movement.** That is the porter's plain front: he told 0 at one moment and −1.57 from two hundredths of a second later, and each turn came to rest.
- **It lingers at both ends and goes fast through the middle**, so that the front drawing passes by.
- **Forces lead otherwise.** A figure that is thrown, that starts to flee or that goes over into a walk within some .3 s has hips and first foot go with the chest, and the head hardly before them; its last step is the walk's first.

## The feet

- One foot carries. The free one goes first; where neither is free, the one on the side he turns to.
- Lift and way over the ground grow from nothing with the angle that the step turns, so that 25° and 27° don't look like two people. (`c2/answers` has an edge at .45 radians today.)
- A step goes over the ground, round the body's middle, and comes down under the hip as that will stand. On `c2/answers` each foot turns about its own ankle today, and in 180° the feet cross.
- The hips go over the foot that stands and sink a little with each step: a simple shift for `answers=0`, and where the body answers, `balance` gets the steps' times and who carries, and does it.

## Arms, eyes

- A free arm trails the chest by about `d` and swings out by how fast the chest goes; it comes to rest after the turn.
- A hand told to a place of the picture keeps to it until the chest is some 35° past it or the arm is too short, and lets go in an arc. Now such a place counts in the plane in which he is posed, so as he turns it is pressed together towards the body; that is thought to be why the pointing arm swings across the belly in one frame at 9.83 s, which is still to be looked into.
- A look told with a turn sets out before the head leaves, by 1 to 2 frames, and not before the look before it. Now the head sets out up to .60 s before its moment (`sees.TURNS`) and the eyes only .04 to .12 s before theirs (`looks.Look.begins`): two watchers found it in the film of feelings (`feels_film.py`, made on `c2/figures-55`; at 0.58, 3.67 and 6.58 s). Where only a look is told the order is right.
- Where no look is told, the eyes go ahead to the side he turns to and are back in the middle as the head arrives.

## Where it meets others

- **`c2/answers`** (this branch stands on its e6b0bbdecf). `answering._turns` already has the order, with fixed numbers: the head .22 s and the chest .11 s ahead, the feet by three plans. Its author agreed on 2026-12-28 that a new `rig/turning.py` holds the one plan, that `_turns` calls it, and that `_turns`, `_Turned`, `_Sways`, `_Less`, the feet's `goes y` and `view` in a turn and `(hips, "aside")` go over to this work; `_sees`, `TWISTS`, `_twists`, `_to_its_left` and `_waiting` stay there. The ways go on its controls, `(ANSWERS, (joint, what))`, which are added to the pose.
  - For `answers=0` two things have to be mended: `_to_its_left` gives nothing where the figure doesn't stand by itself, so `aside` isn't seen; and `_in_space` is None for a figure without two legs and a back.
  - The plain case must not run `_goes_beside` (it steps the play), the solver or `_with_works`. `ways_of_head` is the pattern: by its author it costs milliseconds.
  - The act of the head and the act of the body are often two, and a turn has to know both (`_Beside`, `_Led`).
- **Feelings** (`c2/feels-body`): a feeling writes the head's, chest's and shoulders' turn, nod and tilt; a turn writes how far round they are seen (`view`). Free arms and the stance could be written by both. Proposed to its author, not answered yet: the turn's feet go first and the feeling's stance comes after they stand.
- **Solid figures** (`PC-characters-3d`): they turn by looks (`figures/figure.py`, `_comes_round`, `_steps_round`) and walks (`figures/walking.py`), and there is no `"turn"` of the whole. The word, the lag and the steps could be shared; the first step of theirs turns the foot by .72 radians (41°) at most, and the recordings say 60 to 75°. `figures/going.py` is of what has no legs in pairs and has nothing in common with this. **To be offered to `PC-characters-3d` at the restart, not before.**

## What would show it

**The film that decides is the porter's shot with his own two lines of turning unchanged**, beside `porter-after.mp4`, whose turns are told by hand part after part: it has to look as good. Besides, each at its own speed and at a third of it, frame by frame:
- Hedda turning 180° on the spot; somebody who looks back over a shoulder; the boy who starts and is off;
- 20, 25, 30, 45, 90 and 180° in a row, for the edge between turning on the ball and stepping; a turn with a hand on a thing; a head alone and a bust with a look and a turn in one pose.

It changes every older film in which a figure of several sides or a head is told to turn. They are to be listed and looked at before and after.

## The first step

`rig/turning.py` with the plan alone, in numbers: from the turns of an act, `(from, until, by how much)`, the act's `overlap` and `push` and which foot carries, to each part's `(from, until, by)`, the steps and who stands when. Its tests are the points under "What must be true" that need no picture. Then `answering._turns` on top of it, which shows at once in the films of `c2/answers`, and only after that the plain figure, the arms and the eyes. The eyes before the head stand alone and could go first.

The porter's scene and what draws it are in `~/.local/share/palladion-rigs/heads/porter-scene/`.
