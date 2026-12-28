# A feeling goes through the whole body, and whoever stands is alive

**Paused on 2026-12-28, by the owner's word for the whole project. The design is accepted; no code is written.** It starts from `c2/answers` (e6b0bbdecf or what became of it), whose `rig/waiting.py` it takes over: its author agreed.

In the film that `{"feels": ...}` was accepted by, a woman drawn to the chest, the body says nothing: her shoulders stand still through gladness, fright, sadness and a look away, and she does not breathe. What must be true:

- **A feeling told of a figure goes through all of it that is drawn**: shoulders, chest, breath, how it stands, the hands when they are free. It goes as its face already goes: earlier or later, more or less, held back by "behind a small smile" as the face is, and an author's own numbers win.
- **Who stands still is alive without being asked**: breath, small shifts of weight, small stirring, by a seed, so that two never do it together. It is so small that nobody notices it as movement, only that its absence is noticed. One plain word turns it off, `alive=0`.
- **A bust drawn alone** has only shoulders and chest, and that is enough.

It adds two general things: a trunk that a drawing without joints has as well (a portrait, a head in a crowd, a passenger in a window), and one place where *how somebody stands* is made, of feelings, habits and time together.

## What there is

| | where | |
|---|---|---|
| what each feeling does to chest, head, shoulders and breath | `rig/feels.py`, `HOW`, `given` | in numbers for 33 feelings; goes in and out on its own clock |
| the same on a drawn figure's joints | `rig/felt.py`, `body`; `rig/breath.py`; `stance.breathing`, `filled` | works |
| how people stir and look round, measured | `rig/people.py`, `STIRS`, `LOOKS`; `figures/standing.py` | a table of the time by a seed; drawn and solid figures |
| who stands and waits: weight from leg to leg, a small step, the chest against the hip, ways of standing by name (`{"stands": {"tired": .6}}`) | `rig/waiting.py`, `rig/answering.py` (`_waiting`, `_to_its_left`), on `c2/answers` | only with `answers=1` |
| shoulders of a bust | `rig/neck.py`, `Shoulders`, `Stand` | turn after a large turn of the head, and nothing else |

So a figure with legs has most of it, behind a switch, and a bust has none.

## What it changes

**1. One table, one clock.** All numbers stay in `HOW`, `people.STIRS`, `people.LOOKS` and `standing`; the seed is the figure's own. New numbers of a feeling go into `HOW` (hips lower and back, feet closer, how free arms hang, fingers closing), so solid figures have them too: tell `PC-characters-3d`.

**2. The bust.** `neck.Shoulders` gets a pose of several values, `Chest`, in place of the one turn: each shoulder up and forward, the collar's rise (breath, a chest that sinks), the trunk's lean aside, its tilt, the chest's width. Each is a column with its own weights, as the turn's two are. Rules that a picture shows if they are broken:
- the head and the neck's foot go by the same values (`Stand.carried`), so nothing opens between them; the head stays upright and is carried, it does not tilt with the chest;
- everything fades to nothing at the lower edge of the drawing, which is often just out of the picture, except the way aside;
- forward and the chest's bow follow the side it is seen from (a view's own `view`, 3.14 from behind), and a mirrored view has left and right exchanged;
- a head on a figure takes none of it: there the joints have it (`Acting._standing`, `_carried_by`).

The trunk that is not drawn counts as 2.3 times half the shoulders' width: a breath is then 4 to 7 pixels in a portrait at 1080p.
`{"breath": "sigh"}` should be allowed on a bust; today only a figure has it (`Controls._has_breath`).

**3. The figure.** A feeling is an offset to a `waiting.Manner` and no second mechanism. `Manner` gets the shoulders, the hang of free arms and `keeps`, the share that stays while somebody works (a sad man's back stays round while he pushes). The names are `balance.WAYS`, in legs and radians in the body's own directions; `by_joints` and `_to_its_left` turn them into joints for every kind of figure. The order, agreed with the author of `c2/answers`: the pose as said, his balance, how one stands with the feeling in it, breath and stirring.

**4. Who wins.** What a pose says of a part ends the feeling's *posture* there, but not breath and stirring: they go on top of a posed chest, head or hanging hand, for a held pose without breath is what looks dead. Only contact has the last word: a hand that holds or leans stays where it is, and the body breathes behind it.

**5. `alive` is 1 by itself** for whatever has a face or stands on legs, 0 for a door or a crane, `.5` for half. Older films come alive too. `alive=0` is kept by scenes whose timing the performance record compares (`perf/tools/rigs/`) and by tests that compare pictures or bytes. It goes by the time of the figure's own drawings, so with `frames_held=2` it breathes on twos and a held drawing stays held. It fades out while somebody walks. One sentence in the guide says when to turn it off: stillness as an effect, a figure used as a sign or in a diagram.

## Open

- `answers=0` with `alive=1` should stand as `answers=1` does: `_waiting`, `_foot_goes` and `Walk._feet_say` ask `_answers_now()`. How much a figure's cost and package grow by it is not measured. If a crowd of standing figures gets much dearer, the coordinator hears of it before anything is left out to make it cheaper.
- How much of the shift from leg to leg a bust shows. As on a figure it would be a third of the shoulders' half width to each side, which is movement. My start: the stirring whole, the shift by a tenth.
- Turns that go eyes, head, chest, hips, feet (`c2/turns-55`) add to `view` of chest, hips and feet, to the hips' `aside` and `y`, to the feet's `goes y`, and to the turn of free arms. They do not touch nod and tilt, shoulders or breath. Where a feeling and a turn come at one moment, the turn's feet go first and the stance comes after they stand.
- The tests of rigs and figures compare numbers of still figures. One place that holds them still (a fixture that sets the default to 0) is better than `alive=0` in each.

## First step

The bust, which needs none of the others: `Chest` in `rig/neck.py`, its values from `Acting._felt()` and `people.stirs` in `Acting._standing`, and the same in `turnaround.Head._write_out`. It is right when the woman's film, made again with the same script and put beside the old one, has shoulders that say the feeling before the mouth does, and no edge opens at the neck in any view.

It is finished when a boy, whole, silent and so far off that his face can't be read, goes through sad, afraid and proud and is understood by his body alone; when time and package size are measured before and after on the boy, the smithy, the woman and a crowd; and when `alive=0` gives the older pictures back.
