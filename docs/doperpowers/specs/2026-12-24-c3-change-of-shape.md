# A change of shape inside the object

> **Parent:** [the SDK's core](2026-12-23-c3-core-design.md), step 5. Stands on [the outline that is a sum](2026-12-23-linear-outline-design.md) (schema 48). Status: built on `c3/core-shape`, 2026-12-24. What building it settled beyond the first design is under *Settled while building*.

## What it is

`Transform(a, b)` no longer draws a separate object among the scene's. `a`'s own node draws another outline from the frame it starts, in `a`'s own coordinates. `ReplacementTransform(a, b)` puts `b` on the screen at its start, in `a`'s place, and `b` draws `a`'s outline on its way to its own. Everything else of the object (place, turn, size, lean, paint, opacity, order, visibility) stays its own node's and takes other clips at the same time.

## What the package holds

- **A captured outline.** `LinearPath` gains `captured: OutlineCapture {source, target, interval, rule, arc, turned}`: the build takes the two outlines, pairs them, and writes the verbs and the matrix (`Baked.outlines`, one entry per node and alternate). An end (`OutlineEnd`) is a node, which of its drawings (`choice`) and what is taken off its points (`move`, below), taken at the interval's start with the steps of that instant applied and clips that begin there left out (`place` names the node to measure by where the drawing node itself is one that this instant puts elsewhere); the end that is the node's own drawing is taken as it stands where the interval ends (`ReplacementTransform` of something that follows a value ends on it without a jump).
- **The matrix is in the node's own coordinates:** an end's points q become W⁻¹(V q − `move`), `V` the end's place in the scene and `W` this node's, both at the start; `move` is in the scene's coordinates. The node's own end is its own bits.
- **Columns:** x and y of the first outline, x and y of the second, and on an arc (`turned`) the same four turned a quarter in the scene (W⁻¹JW). Their values are the real and imaginary parts of c₀ and c₁, so every pair at one progress shares two or four numbers, an end is exact, and a lean needs nothing more.
- **`Glyph` draws outlines too:** `Glyph.outlines: [PathAlternate]`, chosen past its items. `PathAlternate` may carry its own ends, corners, fill rule and dash, since the target's look comes with its outline.
- **A read may name a drawing:** `Read.drawing` asks for the box of one drawing of a node, whatever `Choice` says then. The way takes both middles with it, at the start.
- **A warp belongs to the drawing it began on:** it stands as long as `Choice` keeps the value it had then. Today a warp on a node whose `Choice` changes is refused.
- **Gone:** `Morph`, `MorphData`, `MorphBake`, `Baked.morphs`, the property `MorphProgress`, `MORPH_PAINT_DURING`.
- **The schema's number** is the row's this lands in, and stands in one line, `version` in `cpp/ir/schema/version.toml`.

## What the timeline writes

All of it is written once every animation has written its own clips (`timeline/shapes.py`, `Shapes.write`), so what else happens to the object is known by then.

For each pair of Manim's alignment (unchanged, `family.py`), on the node that stays:

1. **Choice,** in one step at the start: this change's outline. `ReplacementTransform` steps back to the node's own drawing at the end; `Transform` stays on the last value, exactly the target's outline where the rate ends at 1.
2. **One clock** for the whole action (a tracker's tween over its interval, or over its lagged group's); each pair's progress is an expression of it.
3. **Paint** as ordinary changes, only of what differs between the ends. So a colour action beside a change of shape meets nothing, or, where the change of shape would paint the same thing, wins from where the paint is then.
4. **The way.** `D` is the middle of the target less the middle of the source, of the whole action's two objects, read at the start. It is one ordinary move of the outermost nodes by c₁·D (for `ReplacementTransform` −c₀·D), and `move` takes the same `D` out of the outlines. Where the build finds its length (an end that follows a value, or that an earlier play left at a place only it knows), one tracker holds `D` and everything reads that, so the boxes are asked once. Under a lag, and where the pairing gives each pair its share of the play (`End.when`, a `Code`'s), each pair has a progress of its own, and the way stays in the outlines. So the object turns about its own middle while it travels, and other moves add. A part moves in its group's coordinates as they are at the start.
5. **What has no partner** is a child of the node it repeats, so it moves, turns and fades with it, drawn by the same kind of outline. For `ReplacementTransform` it goes at the end. For `Transform` it stays, since `a` then looks like `b`, and what later actions write of the paint, reveal or outline of the node it repeats is written on it too; only a later change of shape sees it as a part (`len(a)`, `a[i]` and `a.copy()` are what the author made). A leaf of `a` that has become nothing is reached no more. An empty group that a `Transform` fills gets one node that carries what is drawn in it.

**Overlapping moves** compose by `timeline/mapped.py`. The way is a `Change(adds=True)`: its edit is a displacement, so other moves add to it and it to them. A second change of shape that begins inside the first takes the outline of that moment as its source, and its own way holds the first one's where that has come (`stops=`).

**Beside a replacement.** `b` stands in `a`'s place from the start, so what begins on `a`, or on the group it is in, while `ReplacementTransform(a, b)` runs acts on `b`. What began on `a` before it, or on a part of `a`, or writes what the replacement's own ends need, has nothing to go on with in `b`: it is refused by name, and the message gives the form that does it, `Transform(a, b)`.

## The hard cases

- **Different numbers of contours:** pairs a contour with a null one, as today. An outline cut into pieces is paired by the author's curves, each pair cut at both sides' pieces.
- **Letters:** the glyph's own node draws the change; `eq[2]` afterwards still is that letter's node, now in its new form. `TransformMatchingTex` keeps what fades in place out of the box as its weight falls, as today.
- **A target that turns or leans otherwise:** in the matrix; the source keeps its own turn. An object flattened at the start is refused by name.
- **The target later in the film:** untouched, wherever it is; it is copied as it stands at the start. A target that never comes on the screen is kept in the scene, drawing nothing; it may follow a value.
- **Reads:** a live box, `always` and an updater read the node, which is what is drawn. After a play, plain reads answer from the target's box where it is known. The points an object was made with are not its points after a `Transform`: what computes from them at the build (`put_start_and_end_on`, a path to move along, an arrow's ends) is refused by name, as after a warp, and so is a value of another object that follows its points.

## Settled while building

- **What a change goes by is what is seen.** The paint a change starts from, and the opacity of what it leaves behind, are those of the frame it begins on, whatever other animation has them on their way; a part that has no partner goes to opacity 0 whatever else paints it; and another paint given on the same instant as a change without time stays.
- **Gradients.** Each stop's colour, opacity and place, and the two ends of the line, change as ordinary properties of the gradient's own nodes; a plain colour is a gradient of one colour where the other end has one (`paint.node.room`, before any animation writes). Refused by name: a linear and a radial one, one placed in the scene, two blend modes, a picture as paint, a stroke with widths along it, light on one of them (its form would have to change too).
- **What the object casts** (a shadow, a glow, a blur) goes to the other one's: each picture is paired with the one like it (`mobject.effects.matched`), and what only one of the two casts comes or goes by its strength. What has no partner is drawn inside a leaf, so it is in the picture that leaf casts.
- **The object and its parts.** A change of a group puts each part's outline on the part, and the group's own place goes the way. What the script then does to one part is that part's; a read of the whole after the parts went their own ways is refused by name, since the row Python would answer is not the one drawn.
- **A warp and a change of shape.** A warp belongs to the drawing it began on, and what a change leaves is another one. One that overlaps the change of the same object is refused, naming both.
- **A very long way.** The middles are taken from boxes cut to 1,024 units about the scene's origin (`shapes.REACH`): a plot with a pole has a middle that no way could go to.
- **A plot cut to the view.** What a plot draws beyond the frame is cut when it is drawn (`curve_clip`); one that takes part in a change was drawn whole, which cost up to a hundred times the strips. Whether a node's outline is cut is now asked for each instant, by the drawing it shows then.
- **Whose nodes draw it** (`Shape.drawer`). A `ReplacementTransform` whose target is in sight already, or comes at once with it, is drawn by the source, which goes there and leaves, as in Manim: the target stays as it is meanwhile.
- **Two that become one.** Several sources of one target (and an arrival that belongs to no leaf) are drawn each by a node of its own: the first by the leaf, the others by children of it.
- **A part of a changed group acted on alone.** What a change of the group drew beside a leaf is the group's. A move of that part alone leaves it, by a move back inside the leaf; a turn, size or fade of the part alone is refused, naming `ReplacementTransform`.
- **What follows a value inside the object** and is placed by what the way moves goes the way already, so the way is not written on it twice (`_carried`), and the build takes both ends as they stood before the change (`_comes_round`).
- **An accent on the paint** (`Indicate`: what leaves a property as it found it) plays on top of what the change makes of it at that moment. Any other paint of the object keeps the property from where it begins.
- **A change that takes no time** (a rounded run_time, a line of the script that gives a new outline) leaves the target's outline from its frame on, with no way there.
- **A leaf that became nothing** draws nothing and is counted by no later change, but stands where the first leaf does in the box of the group, which would otherwise jump.
- **Plotted curves** are taken as the chords they are drawn with (`curves_in_lines`), so an end lies where the plot lay. A change pairs by the curves the authors drew (`PathVerbs.pieces`): such a pair goes in the fewest equal pieces that hold the cuts of both curves.
- **What it costs.** While a shape changes, describing a frame takes 0.5 to 16 µs more, at most a quarter more on the stretches that only change shapes (gears, frames 490 to 520: 0.070 to 0.087 ms, one thread of `palladion-l4`); whole films take 0.95 to 1.08 of what they did, and a scene without a change what it did. All of it is in `advance_ms`. Of the 17 µs in gears, 7 are the programs of the change (`eval::Program::evaluate`: how far it has come, the way, the paint at both ends), 3 the sums of the two outlines (`linear_sum`), 1 what the change holds of its instant (`CapturesIn`) and 1 the choice of the drawing (`NodePrep::chosen`). The programs of the parts of one change differ only in constants, so evaluating them as one over many parts is the next step here.
- **What a script costs.** A change writes for each part a drawing, a step of its choice and its paint. Of 1,000 parts it takes the SDK 5 s where it took 3 s, and 400 changes one after another 11 s where they took 2 s with 12 s in the engine's build, which now takes a third of a second. What is left to win is in `Shapes.write`, which asks for each paint what else plays then.
- **Reads at the script's line, after the play.** Beside a change of shape the object's own shifts, paint, and sizes and turns about its own middle that start with it are answered on the result (`script_state._beside_a_shape`); what goes to a place or about a point of the scene is refused, since the way is added to it. After a `Transform` that left another number of parts the group's box and paint are known, its points and the parts are not. A target with fewer curves than its source is drawn with the source's extra ends, so a drawn box that goes by ends can differ from the one read by a few hundredths.
- **In a layout** an item keeps its slot while it changes; what sets the slots of the layout after a `Transform` of an item is refused, since a slot is the room of the shape the item was made with; the items themselves move as before. A drawing that draws nothing at rest takes no room (`layout_items.cpp`).

## Refused by name

Two changes of one object that begin at once; a second `TransformFromCopy` into one target that has not come yet; what began before a `ReplacementTransform`, or acts on a part of its source, while it runs; another object's own end, or an arc, where the object is flattened or out of the plane; an end in another plane, across the camera's view group, in another scene; an end without control points of its own (redraw slots, lattices, trails); `path_func`; a warp and a change of shape of one object that overlap; an accent on the paint beside a change whose paint only the build knows; an object that comes out of one at another distance before a camera that moves (`mobject/world.py`); a label that is placed by avoidance and changes its shape; a Python step that reads the box of what changes shape; an end never shown whose value changes.

## Deleted

The drawing shell and its slot (`morphing.py`'s hand-over, one-band rule, the one-opacity factor and its proofs), `results.py`, the lens's roles and strict members, presence's stand-ins for a morph, handles that are read only, the live-read refusals round them, `morph_bake.cpp`'s paint and paint clips.

## Checks

**Registered tolerance, before any comparison:** against the build of `c3/core` with `c3/core-order`, over every scene of the 132 and the repository's that has a change of shape, on every frame: each drawn contour's control points within 1e-3 px at 4K (3.7e-6 units of an 8-unit frame) on a straight way and 5e-3 px on an arc; paint within 1e-9; the same contours in the same order. Scenes without one: the same bytes. Then random scripts (overlapping moves, turns, sizes, colours, group moves, second changes, lags) against an oracle in numpy that computes each frame's points from the script; every frame drawn alone the film's; describing a frame during a change no slower than today on `perf/c11`'s scenes.
