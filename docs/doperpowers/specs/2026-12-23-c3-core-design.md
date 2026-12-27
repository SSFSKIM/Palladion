# The SDK's core: objects, parts, order, time

> **Parent:** [Phase 1](2026-12-05-phase1-studio-visual-core.md), child `C3`; root `I1` ("a general core with Manim's math vocabulary on it", the owner, 2026-12-23). Status: second draft, 2026-12-23. `C2-shapes-svg`, `C2-rigs`, `C4-frame-output` and `C5-3d-content` read the first and had no objection to a rule; what they added is in, and so are the findings of an independent critic, who changed rule 4. Names follow [the page on names](2026-12-23-c3-names-for-new-entries.md). Everything called measured was run on the row that opens the 48th (60c9de8e6). Built since; [where each step stands](#order-of-building).

## In short

- **The SDK is not rebuilt.** Overlapping motions, parts inside parts, live values and the solved timeline already work for a scene without mathematics. What is the wrong way round is five rules, and they are listed below with the change to each.
- **Two parts are rebuilt:** how a change of shape is drawn, because an object can't move while it changes shape; and how a replaced part of a group is tracked, because a replay of Manim's lists still decides it (every scene pays for reading what the replay needs; the replay itself runs in 15 of 134 scenes). The old clock and that replay then go, about 11,000 lines (half of them a generated table) and as many of tests.
- **The order rule costs existing scenes next to nothing.** Of 132 scenes (53 of ours, 79 by authors new to the library), 129 built to the same bytes under its first form, and the other three looked the same in the frames I compared. Its final form is nearer to today's.
- **First come the two things characters wait for:** a place, a turn and a size that follow values on every object, and an order that can change during a shot.

## The rules of the core

**1. An object is one thing for the whole film.** It has an outline in coordinates of its own; a place, a turn, a size and a lean; its paint; whether it is there; its order; and it may keep time of its own. Each of these is a number, or follows a value, or changes at a moment or over a time, and any of them may change at once. No kind of object has fewer of them because Manim's has. An outline that follows values is asked for when it is given, not when the object is made.

**2. A script happens as it is read.** A line before the first `play` says how the film starts. A line after one acts at that moment: `x.set_color(RED)`, `x.shift(UP)`, `scene.add(y)`, `scene.bring_to_front(x)`, `x.set_z_index(2)`. Reads already answer so (`x.get_center()` after a play is where the play left it). What passes from the picture to the frame or to a distance does not jump: at that moment it is where and as large as it was seen, and from then on it follows what it now belongs to (`C4`). In a script that sets `scene.timeline` a line has no moment; there the same change is written into it, `P.Do(x.set_z_index, 2)`.

**3. A thing made of parts is a `P.Layer`; a `P.VGroup` is a handful of things.** A layer has a place, a turn, a size, an opacity and an order of its own, and a part is in one layer. A rig is a layer with joints, an imported picture a layer of layers, a 3D model the same in 3D (its opacity goes to its parts, and it can't be clipped, masked, blended or blurred as a picture). A `VGroup` is Manim's: a selection, which may overlap another, has nothing of its own, and passes on what is done to it.
- **A part's numbers are the scene's.** Reads, points and distances are in the scene's coordinates, whatever layer the part is in. A plain number is turned into the layer's coordinates at its line and rides with the layer from then on, so a turn about a shoulder stays about the shoulder while the figure walks; a live value is turned into them on every frame.
- **Values belong to layers too.** `girl.add(wave)` with a tracker makes it hers; `girl.copy()` has one of its own, which the copy's parts follow.

**4. What lies in front.** What comes on later lies on top. `z_index` decides first among those side by side, and changes from one frame to the next, at any moment, or follows a value. Moving, turning, fading and changing shape never alter the order, and what replaces something takes its place.
- **What comes back lies under whatever lay over it and is still there.** If none of that is there any more, it comes on like anything new, on top. So a thing that blinks stays where it was, and a figure who returns in a new set stands before it. *(Rejected: always the old place. In a cut from street and girl to room and girl, the room would hide her without a word.)*
- **The parts of a layer keep the layer's order,** there or not.
- Between solids what is nearer the camera hides the rest, and the words for order are refused on them.

**5. A part may lie before or behind a named object elsewhere,** for as long as the script says, without leaving its own group:

```python
scene.play(arm.animate.reach(friend["shoulder"]), P.Do(arm.set_order, behind=friend))   # her arm goes round his back
cup.set_order(in_front_of=girl["palm"])      # over the palm and under the fingers, if they come after it in the hand
cup.set_order()                              # its own place again
crowd.set_order("back")                      # to the back of the group it is in; bring_to_front(x) is set_order("front")
```

- It is drawn directly before or behind that object with everything the object holds, whatever either's `z_index`. Of a `VGroup` that is its highest or lowest member at that moment.
- **It is then in the picture the named object is in,** and is seen as that picture is: the cup fades, is blurred and is clipped with the girl whose hand holds it, and is gone when she is. From its own layers it keeps their motion and their fade. A clip, a mask or a blur of theirs can't follow it there and is refused by name while the order holds; their shadow and glow are those of the picture without it.
- Refused by name: a circle of any length, an object's own layer (that is `"front"` or `"back"`), a joint, which draws nothing, and a solid.
- **With `C4`:** distance decides between layers, this order inside a layer and between layers at one distance. The two must be at one distance on every frame the order holds: refused at the line where the build sees that they are not, else by name with the frame's time.

**6. Going along with something is not belonging to it.** `cup.attach_to(girl["right hand"])` carries the cup from that moment, keeping how it lies in the hand, and its distance from the camera too; `cup.detach()` leaves it where it is. The order is said apart, by rule 5.

**7. Any layer may keep time of its own.** `frames_held=2`, or a list of holds, or `Do(face.set_frames_held, 1)` from a moment on. It shows exactly what it would show at the held frame, its own place, turn, size and order included, while what drives it, the layers around it and the camera go on every frame. It nests: a face on ones in a body on twos. It is said in the package, since a kept picture's name and motion blur go by the held frame. A copy in a field has its own time by the same record (the interface ledger, "Time of its own"), and so has a layer that comes later than the rest, loops, or runs slower. `C2-rigs` builds it.

**8. Moves of one object may overlap, and make one move.** They are taken in the order they start; of two that start together, a part's comes before its group's, else the one written first. Each acts on the placement that those before it give at that moment. So two shifts add up, and a figure goes on turning and growing while it walks.
- **A move to a place ends there,** whatever else runs: it puts the object's middle there, and what still runs goes on turning and sizing it about that middle.
- **An accent or an entrance** (`Indicate`, `GrowFromEdge`) goes by the box its object has at that moment, and leaves no trace in anything that lasts.
- What can't be worked out this way is refused by name at its line. No case gets a rule of its own: the first two versions had several, and a reader found nine and then five wrong pictures between them.

## What limited a general scene

This is the state before step 1; [Order of building](#order-of-building) says what has changed since.

Tried with 100 small scenes without mathematics (figures of nested parts, crowds, a mesh, callbacks, plays that overlap).

| Today | Why | Change |
|---|---|---|
| **Order.** What fades out and in again comes back on top. `z_index` can't change in the film; `bring_to_front` after a play is refused, and recommends `Add(x)`, which does nothing | A later introduction takes a new place, as in Manim | **In place**, `timeline/presence.py`. The package needs nothing: `ZIndex` and `PaintRank` are already read at each frame |
| **Order across two groups:** not possible | The package orders only siblings | **New in the package:** a node names the objects it may lie before or behind, and a stepped property says which holds now |
| **A line after a play is refused** (colour, place, order, `add`, `remove`, `group.add`, updaters), and the message says how to write it as a play | The first state is all a plain edit can reach | **In place:** the line becomes the play the message asks for. A group's members are taken as they were at each play's line |
| **An object that follows a value has only a place.** `x.rotate(v)` and `x.scale(v)` are refused | A shape's turn and size are worked into its points, as in Manim | **In place.** The node holds them, and the timeline accepts such a node: turning, moving and scaling one while its value moves all built. What is missing is the plain reads and edits of it |
| **Squash and stretch.** A figure can't be squashed once its arm has turned, nor a square stretched, turned and stretched back | A node holds a move, a turn and a size along its own axes, not a lean | **In the package:** `Skew`, three numbers between the size and the turn. With them a node holds any linear map, about ten refusals go, an imported group with a lean keeps it in its node, and so does a model's part |
| **A thing can't move while it changes shape,** nor can a part while the whole moves | A `Transform` draws a separate object among the scene's own, from where the thing stood | **Rebuilt:** the outline changes inside the object, in its coordinates. If the target stands elsewhere, the way there is an ordinary move of the object's place, which adds to other moves as moves do and carries what is attached. Points travel as now, on straight lines or arcs. Extra parts, where the two shapes have different numbers of them, are its children |
| **A replaced part inside a group,** and when an updater runs, are found from Manim's lists, by a replay where the order of the plays doesn't already say it; a play the replay doesn't know makes the build refuse | The first version proved itself against Manim | **Rebuilt, much smaller,** on the order of plays the timeline proves and on who is on screen |
| **The old clock** (`Scene(frame_clock="manim")`) and all that compares with Manim's own run | The same | **Removed.** Only 11 of `C11`'s scenes use it; nine have a native twin of the same length and I change the other two. `benchmark-evidence-audit` agrees, for the 49th |
| **A layer can't yet be drawn on by `Create` or `Write`,** or changed into another by `Transform` | Those look for a `VGroup`'s members | **In place,** with `C2-shapes-svg`, who builds `P.Layer`: what takes a `VGroup` takes a layer |
| **A part's `z_index` inside axes or a table says nothing** when it was meant to pass a curve outside. Two of six new authors met it today | The axes are one object among the scene's | A warning that names `ax.set_z_index(...)` and `set_order(in_front_of=curve)` |
| `fill_color=` alone draws no fill; `(1, 2)` is not a point for `move_to`; an animation can't be played twice; `Do(x.set_opacity, 0)` is refused unless an updater reads it | Manim's defaults, or ours | Small, in place. None of the 132 scenes writes `fill_color=` without an opacity, so nothing changes there |

**Is `Mobject` the right base for a rig, a layer, a 3D scene?** Yes, as what it is: a handle on a node of the package's tree, with placement, paint, `.animate` and `.live`. What is wrong is that the node is optional and that the place is in the points; the table changes both. I tried a layer made from the class that carries axes and layouts today: nested turns, overlapping sequences, a fade of a part while the whole moves, a mesh inside it, copies, live reads and callbacks built at once. What failed is in the table. A second object model beside this one would have to do all of that again, and every maths object would then exist twice.

**What I found sound and leave alone:** `Sequential`, `Parallel`, `.at` and `.until`; motions of one object that overlap (two shifts add up, and a later move takes over from where the thing is); live values and callbacks; one frame drawn alone being the film's frame.

## What it asks of the package

**One schema step now:** on `Node`, the list of objects it may be ordered by, each with a side; a property that picks one of them or none, held for whole frames; and the property `Skew`. Every reader treats a package without them as today. `C4`'s distances come later, with a number of their own.

**One with the change of shape** (step 5): today a `Morph` carries the paint of its two ends and refuses any other paint while it runs, so a mouth can't change its shape and its colour by two animations. The outline has to change apart from the paint. That is designed when the step begins.

`frames_held` is `C2-rigs`' to ask for.

## Existing scripts

- They go on building. A picture changes in three cases. Within one play it counts when each thing comes on, and no longer the order in which they are written: in `play(FadeIn(grey).at(1), Add(yellow))` the grey line, a second later, lies on top (C10's unit circle). A thing leaves and comes back while something that lay over it is still there: it stays under it, where it came back on top; `scene.bring_to_front(x)` puts it there. And a shape given `fill_color=` without an opacity, which none of the 132 scenes has, is filled.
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

**Where they stand (2026-12-25).**

| Step | State |
|---|---|
| 1 to 3, the package's half of 4, overlapping moves, and rule 8 | On `main` with the 50th (#980) |
| 4, the words for authors | Layouts whose lines go along with what moves are in the 51st (#988). The lean, by any turn, stretch and mirror, is built (`c3/core-lean`), order by a named object nearly so (`c3/core-beside`); both for the 52nd |
| 5 | Built and proved on the 51st's first row (`c3/core-shape-50`); for the 52nd, with [its page](2026-12-24-c3-change-of-shape.md) |
| 6 | Built on `c3/core-members` for the compile and for a script's reads; it waits for step 5. `attach_to` and `detach` are built on `c2/holds-next` (`C2-rigs`, `rig/attached.py`), for drawn and solid things, on things and on parts of figures; `upright=True` keeps a thing's own turn. Its distance from the camera isn't yet |
| `frames_held` and a time of its own | In the 51st (`C2-rigs`, #994) |

**Next in this part: an edit says what it is when it is made.** Today `x.animate.scale(2).shift(UP)` records what it does to the object's points or numbers, and the code that joins overlapping moves finds out what kind of move that was by trying it on numbers. Recorded as a map about a point, a displacement or a place to reach, the trying goes, and with it the refusals that exist only because the trial can't tell. It follows step 5, which changes the same records.

## Not decided here

- How a change of shape and a change of paint are held apart in the package: with step 5.
- The names under which `C12` keeps the pictures of a layer that holds its drawings: `C2-rigs` with `C12`.
