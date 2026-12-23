# The SDK's core: objects, parts, order, time

> **Parent:** [Phase 1](2026-12-05-phase1-studio-visual-core.md), child `C3`; root `I1` ("a general core with Manim's math vocabulary on it", the owner, 2026-12-23). Status: **proposed** 2026-12-23, for `palladion-architecture-design`, `C2-shapes-svg`, `C2-rigs`, `C4-frame-output` and `C5-3d-content` to read before it is built. Names follow [the page on names](2026-12-23-c3-names-for-new-entries.md). Everything called measured was run on the row that opens the 48th (60c9de8e6).

## In short

- **The SDK is not rebuilt.** Overlapping motions, parts inside parts, live values and the solved timeline already work for a scene without mathematics. What is the wrong way round is five rules, and they are listed below with the change to each.
- **Two parts are rebuilt:** how a change of shape is drawn, because an object can't move while it changes shape; and how a replaced part of a group is tracked, because that still runs a replay of Manim's lists. The old clock and that replay then go, about 11,000 lines (half of them a generated table) and as many of tests.
- **The order rule costs existing scenes nothing.** Of 132 scenes (53 of ours, 79 by authors new to the library), 129 build to the same bytes under the new rule. The other three look the same in the frames I compared.
- **First come the two things characters wait for:** a place, a turn and a size that follow values on every object, and an order that can change during a shot.

## The rules of the core

**1. An object is one thing for the whole film.** It has an outline in coordinates of its own; a place, a turn, a size and a lean; its paint; whether it is there; its order; and it may keep time of its own. Each of these is a number, or follows a value, or changes at a moment or over a time, and any of them may change at once. No kind of object has fewer of them because Manim's has.

**2. A script happens as it is read.** A line before the first play says how the film starts. A line after a play acts at that moment: `x.set_color(RED)`, `x.shift(UP)`, `scene.add(y)`, `scene.bring_to_front(x)`, `x.set_z_index(2)`. Reads already answer so (`x.get_center()` after a play is where the play left it).

**3. A thing made of parts is a `P.Layer`; a `P.VGroup` is a handful of things.** A layer has a place, a turn, a size, an opacity and an order of its own, its parts live in its coordinates, and a part is in one layer. A rig is a layer with joints, an imported picture a layer of layers, a 3D model the same in 3D. A `VGroup` is Manim's: a selection, which may overlap another, has nothing of its own, and passes on what is done to it.

**4. What lies in front.** An object stands in the scene or in one layer, in the order in which things first came there. Among those side by side `z_index` decides first, then that order. Entering, leaving, fading, moving and changing shape never alter it: **what comes back is where it was.** What replaces something takes its place. `z_index` changes from one frame to the next, at any moment, or follows a value.

**5. A part may lie before or behind a named object elsewhere,** for as long as the script says, without leaving its own group:

```python
scene.play(arm.animate.reach(friend["shoulder"]), P.Do(arm.set_order, behind=friend))   # her arm goes round his back
cup.set_order(in_front_of=girl["palm"])      # over the palm and under the fingers, which lie on the palm
cup.set_order()                              # its own place again
crowd.set_order("back")                      # to the back of the group it is in; bring_to_front(x) is set_order("front")
```

It is drawn directly before or behind that object as if it stood beside it, whatever either's `z_index`; its motion, and the opacity it takes from its own group, stay. Two objects that would each lie before the other at one moment are refused. With `C4`: distance decides between layers, this order inside a layer and between layers at one distance, so `set_order` across two distances is refused by name. Where the named object is in a layer drawn as one picture (faded, clipped, blurred), the part joins that picture.

**6. Going along with something is not belonging to it.** `cup.attach_to(girl["right hand"])` carries the cup from that moment, keeping how it lies in the hand; `cup.detach()` leaves it where it is. The order is said apart, by rule 5.

**7. Time of its own.** A layer may hold each drawing for some frames (`frames_held=2`, `C2-rigs`) while what drives it, and the camera, go on every frame.

## What limits a general scene today

Tried with 100 small scenes without mathematics (figures of nested parts, crowds, a mesh, callbacks, plays that overlap).

| Today | Why | Change |
|---|---|---|
| **Order.** What fades out and in again comes back on top. `z_index` can't change in the film; `bring_to_front` after a play is refused, and recommends `Add(x)`, which does nothing | A later introduction takes a new place, as in Manim | **In place**, `timeline/presence.py`. The package needs nothing: `ZIndex` and `PaintRank` are already read at each frame |
| **Order across two groups:** not possible | The package orders only siblings | **New in the package:** a node names the objects it may lie before or behind, and a stepped property says which holds now |
| **A line after a play is refused** (colour, place, order, `add`, `remove`, `group.add`, updaters), and the message says how to write it as a play | The first state is all a plain edit can reach | **In place:** the line becomes the play the message asks for. A group's members are taken as they were at each play's line |
| **An object that follows a value has only a place.** `x.rotate(v)` and `x.scale(v)` are refused | A shape's turn and size are worked into its points, as in Manim | **In place.** The node holds them, and the timeline accepts such a node: turning, moving and scaling one while its value moves all built. What is missing is the plain reads and edits of it |
| **Squash and stretch.** A figure can't be squashed once its arm has turned, nor a square stretched, turned and stretched back | A node holds a move, a turn and a size along its own axes, not a lean | **One more number in the package:** `Skew`, between the size and the turn. With it a node holds any map of its plane, about ten refusals go, and an imported SVG group with a skew keeps its place in its node |
| **A thing can't move while it changes shape,** nor can a part while the whole moves | A `Transform` draws a separate object among the scene's own, from where the thing stood | **Rebuilt:** the outline changes inside the object, in its coordinates, and the object goes on moving. Extra parts, where the two shapes have different numbers of them, are its children |
| **A replaced part inside a group,** and when an updater runs, are found by replaying Manim's lists; a play the replay doesn't know makes the build refuse | The first version proved itself against Manim | **Rebuilt, much smaller,** on the order of plays the timeline proves and on who is on screen |
| **The old clock** (`Scene(frame_clock="manim")`) and all that compares with Manim's own run | The same | **Removed.** Only 11 of `C11`'s scenes use it; nine have a native twin of the same length and I change the other two. `benchmark-evidence-audit` agrees, for the 49th |
| **A layer can't yet be drawn on by `Create` or `Write`,** or changed into another by `Transform` | Those look for a `VGroup`'s members | **In place,** with `C2-shapes-svg`, who builds `P.Layer`: what takes a `VGroup` takes a layer |
| **A part's `z_index` inside axes or a table says nothing** when it was meant to pass a curve outside. Two of six new authors met it today | The axes are one object among the scene's | A warning that names `ax.set_z_index(...)` and `set_order(in_front_of=curve)` |
| `fill_color=` alone draws no fill; `(1, 2)` is not a point for `move_to`; an animation can't be played twice; `Do(x.set_opacity, 0)` is refused unless an updater reads it | Manim's defaults, or ours | Small, in place. None of the 132 scenes writes `fill_color=` without an opacity, so nothing changes there |

**Is `Mobject` the right base for a rig, a layer, a 3D scene?** Yes, as what it is: a handle on a node of the package's tree, with placement, paint, `.animate` and `.live`. What is wrong is that the node is optional and that the place is in the points; the table changes both. I tried a layer made from the class that carries axes and layouts today: nested turns, overlapping sequences, a fade of a part while the whole moves, a mesh inside it, copies, live reads and callbacks built at once. What failed is in the table. A second object model beside this one would have to do all of that again, and every maths object would then exist twice.

**What I found sound and leave alone:** `Sequential`, `Parallel`, `.at` and `.until`; motions of one object that overlap (two shifts add up, and a later move takes over from where the thing is); live values and callbacks; one frame drawn alone being the film's frame.

## What it asks of the package

One schema step: on `Node`, the list of objects it may be ordered by, each with a side; a property that picks one of them or none, held for whole frames; and a property `Skew`. Every reader treats a package without them as today. If `C4`'s distances are ready at the same time we share the number, otherwise I ask for the next free one.

## Existing scripts

- They go on building. Their pictures change in one case: a thing leaves and comes back, and something that came in between lies over it. It then stays under, and `scene.bring_to_front(x)` brings it on top.
- A `Transform` keeps its picture where nothing else moves the object. That is checked frame by frame on the 132 scenes before it lands.
- `Scene(frame_clock=...)` and `Wait(frozen_frame=...)` go. No script outside `perf/c11` uses either.

## The guide

It begins "Authoring a mathematical shot" and "You know Manim", and every example is a lesson. With the first step it becomes a guide to a scene: it opens on what any scene needs (objects and layers, place, order, time, values, camera), with one example that has no mathematics, and the mathematics follows as the part it is, at its present strength. 3D, light, rigs and the camera add their own parts when they land.

## Order of building

1. **Order, and lines after a play** (rules 2 and 4; `set_order("front")` and `"back"`), and the guide's opening. SDK only.
2. **A turn and a size that follow values** on every object, and the small ones. SDK only. After these two `C2-rigs` can begin.
3. **The old clock goes,** with the comparisons with Manim's run. For the 49th, with `C11`'s scenes.
4. **`Skew`, and order by a named object** (rule 5). The schema step.
5. **A change of shape inside the object.** The largest.
6. **Replaced parts and updaters without the replay,** which then goes too. `attach_to` with it.

Steps 1 to 3 are independent of each other, and 4 waits only for its number.

## Not decided here

- Whether holding a drawing for some frames is stated on any layer or on a rig alone: `C2-rigs`, with the names a kept picture goes by (`C12`).
- How an object passes between the frame (`fix_in_frame`) and the picture during a film: `C4`, with the camera.
