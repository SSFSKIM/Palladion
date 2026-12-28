# Who is in a group, and who is on the screen

> **Parent:** [the SDK's core](2026-12-23-c3-core-design.md), step 6; after [the change of shape](2026-12-24-c3-change-of-shape.md). Status: built on `c3/core-members` (2026-12-27, for the 54th landing), all five steps; read independently 2026-12-24. "Before" was tried at 249dc18d9.

## In short

- **One question, asked in one place: what stands for this object at this moment?** From the moment `ReplacementTransform(a, b)` begins, `b` stands for `a`, until `a` is brought on again by name. Names, groups, followers and loops all ask it when an action begins.
- **An updater that keeps state runs while it is attached and its object is on the screen.**
- The replay of Manim's lists is gone: `scenelist.py`, `owners.py`, `listpresence.py`, `replacements.py`, and the script's own model of its slots, with their tests about 18,800 lines. It went for its answers, not its time: it read plays in 15 of 134 scenes (0.1 s of 47.6 s).
- What changed was refused before, or wrong without a message.

## What the replay decided

`g = VGroup(a, c)`; `R` is `ReplacementTransform`.

| Small scene | Before | Now |
|---|---|---|
| `add(g)`, `R(a, b)`, `g.animate.shift(UP)` | `b` and `c` | the same |
| the same with `add(a, c)` | `c` and the vanished `a`; `b` stays behind, **no message** | `b` and `c` |
| `R(a, b)` beside `FadeOut(g)` | refused | `b` and `c` |
| `Unwrite(x)` beside `R(a, b)`, then `FadeOut(g)`; or `Circumscribe(g)`, `LaggedStartMap(FadeOut, g)` | refused | builds |
| an updater beside a `Circumscribe` of something else | refused if that plays before its object comes on; else it runs on after the object has gone, **no message** | while the object is there |
| its object comes back later | refused | goes on from where it was |
| `x.always.next_to(g)`, `R(a, b)` | refused; if `g` was never added, follows the old members, **no message** | follows `b` and `c` |
| `R(a, b)` beside `R(b, c)`, or beside `R(b, a)` | what `b` or `a` turns into is lost, or starts from elsewhere, **no message** | each starts from what was there |
| `R(p, b)` of a part of a layer, then the layer moves | refused; if it moves by following something, `b` stays behind, **no message** | `b` moves with it |

Only Manim's are three of its rules: that it matters whether the *group* was added or its members; that a replacement counts from its end; that an unknown play stops everything.

## What stands for what

1. **The old name** means what took its place for what is seen: `a.animate`, `Indicate(a)`, `FadeOut(a)` (`b` fades out), another `R(a, d)`, `x.next_to(a)`, `MoveAlongPath(x, a)`, an updater put on `a`. It means `a` itself for bringing on (`FadeIn(a)`, `scene.add(a)`, `R(b, a)`) and for `scene.remove(a)`. While nothing that stands for `a` is on the screen, the name is `a` too.
2. **`scene.remove`** of what has all been replaced takes nothing off, and warns in one line: "`a` was replaced by `b`, which stays; `s.remove(b)` takes it off". Of a group that holds `b` beside others, `b` goes with them.
3. **`a` back while `b` is there:** both are there, and the name is `a` again. A group that held it is refused by name while both are. If a line moved `b` by the name `a` before, that line warns and says how to place `a` before it returns.
4. **Several at once** (`R(g[0:2], b)`): where source and target pair member by member, each goes over to its own. Else a group that holds all of the replaced has `b` at the first one's index. One that holds some keeps the rest, and an action on it is refused by name while `b` is there; `scene.remove` takes off the rest. A loop over it, `g[i]` and `len(g)` are refused in the same way, for as long as any that had the place is there.
5. **A group** that already holds `b` stays as it is, so `steps[i]` goes on meaning step `i` in `R(steps[0], steps[1])`. After the play `g[0]`, `len(g)` and a loop over `g` give `b`. So `R(g[0], b)`, then `R(b, g[0])`, is `R(b, b)`: a change of a thing into itself, refused by name, `Transform` too.
6. **What is drawn as one** (an equation, axes, a layer) never changes its `[]`, `len` and loops: `for i in range(n): R(eq1[i], eq2[i])` stays right. `eq1[1]` names the part that went, and what stands for it when an action asks. A `b` that is a part of `num` stays `num`'s, and doesn't move with `eq1`.
7. **When.** At its beginning. `FadeTransform` and `TransformMatchingShapes` draw something else until they end: an action on `a` or `b` that overlaps them reaches that too, or is refused by name. What the timeline puts in an order keeps it (a line directly before the play comes before it); at one instant without an order the replacement comes first. Replacements that begin together, and what starts as a copy (`TransformFromCopy(a, c)`), each find what was there before all of them. Two that take the place of one thing at once both stand for it from then on; refused by name, with the copy as the way out, is only that one of them takes the place of more besides. Where two have no order and it matters: refused by name. What begins at one moment is one change, also of two lengths: two that change places do so, once and again. What comes on again before it is gone stays, and is no newcomer. **Where `b` is in sight already** when the replacement begins, `a` goes to it and gives way at the end, and there the names go over.
8. **A line of the script** gives the same answers as the film, or refuses: `timeline/facts.py` takes the plays in time and asks the same `Members`. Refused are a copy or a colour of a layer or an equation, a part of which was replaced, joined or left.

9. **A `Transform(a, x)`** brings `a` on, or what stands for it, where that is off; the name `a` goes on meaning what it meant.
10. **In what order things lie.** What takes a place lies where the one it replaces lay, in a layer too, with its `z_index` and its order by name, pair by pair; what comes back elsewhere has a place of its own. A foreground goes by names.

In the owner's 1,429 Manim scripts, 3,947 replacements by a name: 42 then place something by the old name; 9 go there and back, all by name; 20 tidy up with `remove`, and none of them wants `b` gone; none acts on `a` by its old name, or edits it by a line before it returns. So `FadeOut(a)` rests on rule 1 alone.

## Into a layer, and out of it

A layer draws its parts in its own coordinates; equations, text and axes do so too. `layer.add(y)` and `layer.remove(y)` after a play, and a replacement of a part, are one thing: **from that moment `y` is in the layer, and stays where it is seen.** So `ReplacementTransform(mouth, smile)` puts `smile` into the face as it begins, and the change of shape runs there while the face moves and turns.

- `y`'s place, turn, size, lean and line width go through the inverse of the layer's, as that is at that moment, also in the middle of a turn. Where the script knows the numbers they are numbers; else up to five clips of no length on `y` that read the layer's matrix there. *Tried in the engine:* `y` stands exactly where it was. No new schema, nothing per frame.
- The layer's opacity, clip and mask reach `y` from then on. What leaves goes off the screen.
- A layer in a layer takes a part as one does alone. A group in a layer can't change its members after a play, and a part once taken out can't come back: a copy can.
- **Refused by name:** a `y` that the film showed elsewhere before, since a node has one parent for the whole film (write `z = y.copy()`, `layer.add(z)`, `scene.remove(y)`); a layer squashed flat at that moment, one in the light of the scene (`InWorld`), and one that a value turns out of the picture plane, for now; a layout; a replacement of a part beside a line's move of the layer in one play. For a replacement this is refused only where an action reaches the layer, `b` is on the screen, and nothing that begins at the same time reaches `b`: `FadeOut(layer), FadeOut(b)` and `s.clear()` build.

## Who is on the screen

A table in `presence.py` says when each node comes and goes, made once the timeline is solved, apart from the writing. *Checked:* in 133 scenes the table made before any clip is written equals the one made last. Everybody asks it (`Compiler.on_screen`).

**Updaters that keep state** (they take `dt`, or go on from their own last value) run from when they are attached, or their object comes on, until they are taken off, or it goes. What comes back goes on from where it was.
- A group is there while any of its members is.
- What draws nothing (a tracker, an empty group with a function) runs from when it is attached, or from its `add` where that comes later, until it is removed.
- A replacement holds the updaters of what it brings on until it is over.

**One that only follows** holds whenever it is attached, on the screen or off, since something else may read it.

## What follows

- What reads the box or the place of `a`, or of a group it is in, goes over to what stands for it. `b` starts as `a`'s outline in `a`'s place, so nothing jumps. If the follower is `b` itself (`result.always.next_to(formula)`, `R(formula, result)`), it goes on reading `a`'s place, as today. `b.always.next_to(g)` with `a` in `g` is refused by name.
- What reads a part, a coordinate or a point of `a` (`ax.c2p(...)`, `R(ax, ax2)`) goes on reading `a`, and warns if it is still on the screen afterwards.
- A group, or a layout, that follows something itself (`label.always.next_to(dot)`) takes with it what comes in the place of a member; a layer also what joins it.
  - `always` said of a group is said of the members it has at that line, before the first play and after. So what `label.add(y)` brings later stands by itself (say it again after the `add`, or have a `P.Layer` follow), and so does what replaces the whole group.
  - What is said of a member by itself goes to no other: after `a.always.next_to(x)`, `R(a, b)`, `b` stands where it was put.
  - *As built* (`timeline/led.py`): the new one goes along, by the nodes of `attach_to`, with a node that draws nothing and stands as the follow alone has the old one. A line reads its place until something moves what the group follows, and is refused after that.
  - *Refused by name:* the old one follows something by itself too, or the new one does in part; the group turns or is sized by a value and a play then moves it (in a layer that works); what follows something itself, brought into a layer that is moved later.
- **`cup.attach_to(hand)`** is a relation with a beginning and an end (`detach()`, which leaves the cup as it is then). It goes along with the hand's place, turn, size, lean and depth; what is done to the cup meanwhile is done in the hand. Neither touches the order or a group. Whose move an action is, is known by whom it names (below).

### `attach_to`, as it is built

Above what draws the cup stand two nodes of the build's own for each time that it goes along: one that stands where the hand does on every frame, and under it one that takes back where the hand was as the line was played (`timeline/carried.py`). No schema, and nothing for a film without it. The script's half is `timeline/along.py`. What becomes of each that goes along when things change at one moment is answered in one place for both, `timeline/holding.py`. A model in Python of where each lies agrees with thousands of random films, on every frame and at every line (`test_attach_model.py`).

- **A group** goes by the first in it that draws, for its moves; for a change of its shape, by the whole of it.
- **When the hand changes its shape** (`Transform`, `become`, a replacement, alone or in a group, staggered or at once), the cup goes as far as the middle of the hand goes, as fast as the hand does, and not along with a turn or a size that is only in the new outline. So a replaced hand holds the cup as the old one did, and a `Transform` and a `ReplacementTransform` of one hand look alike. *Reason:* two outlines tell no turn, and any that were guessed would be wrong for a hand that opens.
- **Whose move it is, is known by who is named; nothing is compared.** The hand counts as named where it, what holds it (a group, a layer) or what that goes along with is.
  - An action that names the hand and the cup moves the cup only by the hand, whatever its rate or amount. So in `VGroup(hand, cup).animate(lag_ratio=1)` the cup goes when the hand goes, and not after it.
  - One that names the cup, and reaches the hand only through a value the hand follows, is refused by name, whatever it does, with the way out: "Move `dot` alone, or name `label` in the group too". *Reason:* the cup would be moved twice, and to tell from the numbers whether the two moves are one was right for some and silently wrong for others.
  - One that puts each in a place of its own is refused: `arrange`, `Swap`, an author's own loop in which each member has its own edit.
- **When the cup itself changes** (its shape, or a replacement) in time that it shares with a change of its hand, it goes its own way, from where its own change begins until the later of the two is over; from then on it goes along with whoever is the hand. In a staggered group too. Two changes that only touch at one frame, as in a `Succession`, share no time.
- **What was replaced** goes along with nothing once its replacement is over. **What `layer.remove(x)` took out** goes along with the layer no more, also when it comes on again.
- **Written before the first play** it holds from the film's start, with what a group holds then; the hand has to stand where it will by then.
- **Lines of one frame** are in turn, and each finds what the ones before it left, also where what is followed has been replaced (`mapped._Before`). Left: three or more changes on one frame with plays of no length among them can stand wrong (the seeds are in the tech-debt list of the wave).
- **Refused by name:** something that follows something else or that an updater places (have a layer of it go along); an item of a layout; a part of what it would go along with; two that go along with one another, at different times too; one held in the frame beside one that isn't; the camera's frame (`fix_in_frame` is that); a hand that a function bends for good, which has no place to go by (whether it does, and whether an updater only moves the cup on, is read from how each is written, and what that doesn't tell is refused); one thing in the place of the cup and of more that doesn't go along. In a scene stepped in Python, a read of what goes along.
- **What hands have to do with** goes along by those: attached to a part of a figure, or once a hand comes for either of the two, it is a relation of `rig/attached.py`, in which the thing keeps its size and a copy goes along too. A hand that comes later ends the relation of this page at its line and begins that one (`takes_over`), and nothing on the screen moves by it.
- **A copy** goes along with nothing. What joins an attached group at a line stays, and what leaves it goes on along.
- **Attached to a group each of whose members is changed by an animation of its own** goes the way of the first's change. *Reason:* the group moves by its first as well.

## Where it lives

`timeline/members.py` holds the one question: the members the author gave (`regroup.py` keeps them for each line) and the replacements in order. Several names are asked for together (`Members.name`), so that what stands for two of them at once is found, and one that stands for a part of them only is refused. What a place depends on, to the end, is one walk too (`led.goes_by`). The lens, the script (`facts.py`) and Python's `g[0]` ask it. What takes a part's place in a layer is held by a seat (`seats.py`), what reads a box goes over in `followers.py`, and the table is `presence.py`'s.

## In what order it was built

1. `replacements.py` goes: an author's own `replaces()` is believed, where today its source is judged.
2. The table of comings and goings; updaters, bake and checks ask it. `listpresence.py` and `Compiler.on_lists` go.
3. `members.py`, for actions, names and Python alike. `owners.py`, `scenelist.py`, and the lists that `Scene` and the handles keep for them go. Before that, random scripts compare both: they may differ only as this page says.
4. Into a layer and out of it.
5. What follows; `attach_to` and `detach`.

Each row and each rule above has a test, written as an author would. Two models in Python that share no code with the build hold it over random films: who is there and in what order (`test_who_model.py`), and where what goes along lies, on every frame and at every line (`test_attach_model.py`).
