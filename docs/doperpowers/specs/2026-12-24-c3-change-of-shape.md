# A change of shape inside the object

> **Parent:** [the SDK's core](2026-12-23-c3-core-design.md), step 5. Stands on [the outline that is a sum](2026-12-23-linear-outline-design.md) (schema 48). Status: design, 2026-12-24; what is marked *settled* was checked in the code. Built on `c3/core-shape`.

## What it is

`Transform(a, b)` no longer draws a separate object among the scene's. `a`'s own node draws another outline from the frame it starts, in `a`'s own coordinates. `ReplacementTransform(a, b)` puts `b` on the screen at its start, in `a`'s place, and `b` draws `a`'s outline on its way to its own. Everything else of the object (place, turn, size, lean, paint, opacity, order, visibility) stays its own node's and takes other clips at the same time.

## What the package holds (schema 49)

- **A captured outline.** `LinearPath` gains `captured: OutlineCapture {source, target, interval, rule, arc, turned}`: the build takes the two outlines, pairs them, and writes the verbs and the matrix (`Baked.outlines`, one entry per node and alternate). An end (`OutlineEnd`) is a node, which of its drawings (`choice`) and what is taken off its points (`move`, below), taken at the interval's start with the steps of that instant applied and clips that begin there left out; the end that is the node's own drawing is taken as it stands where the interval ends (`ReplacementTransform` of something that follows a value ends on it without a jump).
- **The matrix is in the node's own coordinates:** an end's points q become W⁻¹(V q − `move`), `V` the end's place in the scene and `W` this node's, both at the start; `move` is in the scene's coordinates. The node's own end is its own bits.
- **Columns:** x and y of the first outline, x and y of the second, and on an arc (`turned`) the same four turned a quarter in the scene (W⁻¹JW). Their values are the real and imaginary parts of c₀ and c₁, so every pair at one progress shares two or four numbers, an end is exact, and a lean needs nothing more.
- **`Glyph` draws outlines too:** `Glyph.outlines: [PathAlternate]`, chosen past its items. `PathAlternate` may carry its own ends, corners, fill rule and dash, since the target's look comes with its outline.
- **A read may name a drawing:** `Read.drawing` asks for the box of one drawing of a node, whatever `Choice` says then. The way takes both middles with it, at the start.
- **A warp belongs to the drawing it began on:** it stands as long as `Choice` keeps the value it had then. Today a warp on a node whose `Choice` changes is refused.
- **Gone:** `Morph`, `MorphData`, `MorphBake`, `Baked.morphs`, the property `MorphProgress`, `MORPH_PAINT_DURING`.

## What the timeline writes

All of it is written once every animation has written its own clips (`timeline/shapes.py`, `Shapes.write`), so what else happens to the object is known by then.

For each pair of Manim's alignment (unchanged, `family.py`), on the node that stays:

1. **Choice,** in one step at the start: this change's outline. `ReplacementTransform` steps back to the node's own drawing at the end; `Transform` stays on the last value, exactly the target's outline where the rate ends at 1.
2. **One clock** for the whole action (a tracker's tween over its interval, or over its lagged group's); each pair's progress is an expression of it.
3. **Paint** as ordinary changes, only of what differs between the ends. So a colour action beside a change of shape meets nothing, or, where the change of shape would paint the same thing, wins from where the paint is then.
4. **The way.** `D` is the middle of the target less the middle of the source, of the whole action's two objects, read at the start. It is one ordinary move of the outermost nodes by c₁·D (for `ReplacementTransform` −c₀·D), and `move` takes the same `D` out of the outlines. Under a lag each pair has a progress of its own, and the way stays in the outlines. So the object turns about its own middle while it travels, and other moves add. A part moves in its group's coordinates as they are at the start.
5. **What has no partner** is a child of the node it repeats, so it moves, turns and fades with it, drawn by the same kind of outline. For `ReplacementTransform` it goes at the end. For `Transform` it stays, since `a` then looks like `b`, and what later actions write of the paint, reveal or outline of the node it repeats is written on it too; only a later change of shape sees it as a part (`len(a)`, `a[i]` and `a.copy()` are what the author made). A leaf of `a` that has become nothing is reached no more. An empty group that a `Transform` fills gets one node that carries what is drawn in it.

**Overlapping moves** compose by `timeline/mapped.py` (*settled: the build refuses them today, whatever the core page says*; `c3/core-lean` builds it). A second change of shape that begins inside the first takes the outline of that moment as its source and stops the first one's way there.

**Beside a replacement.** `b` stands in `a`'s place from the start, so what begins on `a`, or on the group it is in, while `ReplacementTransform(a, b)` runs acts on `b`. What began on `a` before it, or on a part of `a`, or writes what the replacement's own ends need, has nothing to go on with in `b`: it is refused by name, and the message gives the form that does it, `Transform(a, b)`.

## The hard cases

- **Different numbers of contours:** pairs a contour with a null one, as today. An outline cut into pieces is paired by the author's curves, each pair cut at both sides' pieces.
- **Letters:** the glyph's own node draws the change; `eq[2]` afterwards still is that letter's node, now in its new form. `TransformMatchingTex` keeps what fades in place out of the box as its weight falls, as today.
- **A target that turns or leans otherwise:** in the matrix; the source keeps its own turn. An object flattened at the start is refused by name.
- **The target later in the film:** untouched, wherever it is; it is copied as it stands at the start. A target that never comes on the screen is kept in the scene, drawing nothing; it may follow a value.
- **Reads:** a live box, `always` and an updater read the node, which is what is drawn. After a play, plain reads answer from the target's box where it is known. The points an object was made with are not its points after a `Transform`: what computes from them at the build (`put_start_and_end_on`, a path to move along, an arrow's ends) is refused by name, as after a warp, and so is a value of another object that follows its points.

## Deleted

The drawing shell and its slot (`morphing.py`'s hand-over, one-band rule, the one-opacity factor and its proofs), `results.py`, the lens's roles and strict members, presence's stand-ins for a morph, handles that are read only, the live-read refusals round them, `morph_bake.cpp`'s paint and paint clips.

## Checks

**Registered tolerance, before any comparison:** against the build of `c3/core` with `c3/core-order`, over every scene of the 132 and the repository's that has a change of shape, on every frame: each drawn contour's control points within 1e-3 px at 4K (3.7e-6 units of an 8-unit frame) on a straight way and 5e-3 px on an arc; paint within 1e-9; the same contours in the same order. Scenes without one: the same bytes. Then random scripts (overlapping moves, turns, sizes, colours, group moves, second changes, lags) against an oracle in numpy that computes each frame's points from the script; every frame drawn alone the film's; describing a frame during a change no slower than today on `perf/c11`'s scenes.
