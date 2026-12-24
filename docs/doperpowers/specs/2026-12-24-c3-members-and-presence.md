# Who is in a group, and who is on the screen

> **Parent:** [the SDK's core](2026-12-23-c3-core-design.md), step 6; after [the change of shape](2026-12-24-c3-change-of-shape.md). Status: design, 2026-12-24. "Today" was tried at 249dc18d9.

## In short

- **After `ReplacementTransform(a, b)`, every group that held `a` holds `b`, from the moment it begins. A fade, or `scene.remove`, takes a thing off the screen and out of no group.**
- **An updater runs while it is attached and its object is on the screen.**
- Both follow from the plays. `scenelist.py`, `owners.py`, `listpresence.py` and `replacements.py` go, 4,664 lines, and about 6,500 of tests. About 300 come.
- No existing scene should change. What changes is what is refused today, or wrong without a message.

The replay goes for its answers, not its time: it reads plays in only 15 of 134 scenes (0.1 s of 47.6 s).

## What the replay decides today

`g = VGroup(a, c)`; `R` is `ReplacementTransform`.

| Decision | Small scene | Today | From now on |
|---|---|---|---|
| Whom an action on a group reaches | `add(g)`, `R(a, b)`, `g.animate.shift(UP)` | `b` and `c` | the same |
| | the same with `add(a, c)` | `c` and the vanished `a`; `b` stays behind, **no message** | `b` and `c` |
| … while the replacement runs | `R(a, b)` beside `FadeOut(g)` | refused | `b` and `c` |
| … after a play it doesn't know | `Unwrite(x)` beside `R(a, b)`, then `FadeOut(g)`; or `Circumscribe(g)`, `LaggedStartMap(FadeOut, g)` | refused | builds |
| When an updater runs | `x` fades in and out | while it is there | the same |
| | the same beside a `Circumscribe` of something else | refused if that plays before `x` comes on; else runs on after `x` has gone, **no message** | while it is there |
| | `x` comes back later | refused | goes on from where it was |
| What follows a group | `x.always.next_to(g)`, `R(a, b)` | refused; if `g` was never added, follows the old members, **no message** | follows `b` and `c` |
| A thing drawn as one | square `q` with a part `p`; `R(p, b)`; `q` moves | refused, without a way out; if `q` moves by following something, `b` stays behind, **no message** | refused, with the way out |
| Whether an author's own `replaces()` counts | | judged by its source | believed |

Still wanted: whom an action reaches, and when an updater runs. Only Manim's: that it matters whether the *group* was added or its members; that a replacement counts from its end; that an unknown play stops everything.

The script keeps a list of its own of what is on stage, and it can be wrong too: after `R(a, t)` with a group `t`, then `FadeOut(g)`, the line `t.add(x)` puts `x` on an empty screen.

## Who is in a group

1. **When.** From the moment the replacement begins, as `b` is on the screen from then. At one instant it comes first, whatever the order of the arguments. For `FadeTransform` the moment is its end, when its target comes on. `TransformMatchingShapes` and `scene.replace` count too. `Transform` and `TransformMatchingTex` keep the source, so nothing changes.
2. **Which groups.** Those that hold `a` at that line, added to the scene or not. One that already holds `b` stays as it is, so `steps[i]` goes on meaning step `i` in `R(steps[0], steps[1])`. A group that is the target, or is inside it, stays too. A group made later holds what it is given.
3. **Until when.** An action reaches what the group holds when it begins, up to its own end.
4. **What Python shows.** After the play `g[0]`, `len(g)` and a loop over `g` give `b`. Today they give `a`, so `for m in g` animates what has gone, while `g.get_right()` already answers for `b`.

*Rejected:* that `a` returns to its group when it comes back. What a group holds would depend on what is visible.

**Things drawn as one** (a layer, an equation, axes, a shape with parts) can't take in a free `b`: a node has one parent. If `b` is a part of another such thing, the first one loses `a` and both go on; an equation that hands over its letters one by one needs this, and is refused today. If `b` is free, whatever later moves, fades or orders the whole, an action or a value, is refused at its line, and the message says `Transform(a, b)`, which keeps the part inside.

## Who is on the screen

`presence.py` knows it, but finds it while it writes. It is split in two: a table (when each node comes and goes), made once the timeline is solved, and the writing. *Checked:* in 133 scenes the table made before any clip is written equals the one made last. Everybody asks it.

**Updaters.** They run from when they are attached, or their object comes on, until they are taken off, or it goes.
- A group is there while any of its members is.
- What draws nothing (a tracker, an empty group with a function) runs from when it is attached, or from its `add` where that comes later, until it is removed.
- A replacement holds the updaters of what it brings on until it is over.

Few scenes depend on this: `flask` with five, checked, and two with a tracker. All keep their frames.

## What follows

- What is placed by a group's box follows the box of the members of each moment, and what is placed by `a` follows `b` once `b` stands in its place. `b` starts as `a`'s outline in `a`'s place, so nothing jumps.
- **`cup.attach_to(hand)`** is a relation with a beginning and an end. From its moment the cup's matrix is the hand's, times how the cup lay in it: place, turn, size, lean and depth. What is done to the cup meanwhile is done in the hand and goes with it. `detach()` keeps the last matrix. Neither touches the order or a group. If the hand is replaced, the cup goes on with what replaced it. *(Advisory, not tried: a node round the cup's own carries the hand's part.)*

## Where it lives

- **`timeline/members.py`, new, about 150 lines:** one function, "the members of this group at this moment", from the members the author gave (`regroup.py` already keeps them for each line) and the replacements in order. The compile and the script's reads both call it.
- **The walk** carries the table, and orders two replacements as it orders two comings. Where the timeline proves no order and it matters: refused by name.
- **The lens** asks `members.py` at an action's start; its special case for a running replacement goes.
- **`script_state.py`** loses its copy of the replacements and its list of who is on stage. A read after replacements without a proved order is refused, as now.

## Which scenes change

None, as far as can be known before it is built. 16 have a replacement, 5 of them inside a group. Under the new rule every action in every scene reaches the same objects, and none asks for a replaced place by its index. A script that helps itself today by moving `b` beside `g` would move `b` twice; none does. Of the 4,435 replacements in the owner's 1,429 Manim scripts, 42 step through one group (`steps[i]` to `steps[i + 1]`), which rule 2 keeps, and 38 are followed by an action on the whole group, which rule 1 serves.

## In what order

Every step is green, and builds all scenes to the same bytes.

1. Four small helpers move out of the replay; `replacements.py` goes.
2. The table of comings and goings; updaters, bake and checks ask it. `listpresence.py` and `Compiler.on_lists` go.
3. `members.py`; the compile and the script ask it. `owners.py`, `scenelist.py`, and the lists that `Scene` and the handles keep for them go. Before they do, random scripts compare both: they may differ only as the table above says.
4. `g[0]`, `len` and loops.
5. What follows a group, or a replaced thing.
6. `attach_to` and `detach`.

Each row of the table becomes a test. About 25 other test files that read the scene's lists ask who is on the screen instead.

## Least sure

1. **`g[0]` gives `b`.** So does Manim, for a group on the scene. But a script that tidies up by hand (`g.remove(g[5])` after replacing it) then takes `b` off the screen; one of the 1,429 does. The other way: Python keeps `a`, and only actions know.
2. **What follows `a` goes over to `b`.** The other way: refuse it. Today's silence is wrong in any case.
3. **A thing drawn as one refuses** a free `b`, though "takes its place" promises to take it in. That needs `b` in the coordinates of the whole at that moment, and never on the screen before.
