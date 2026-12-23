# An outline that is a sum

> **Parent:** [Phase 1](2026-12-05-phase1-studio-visual-core.md), child `C2` (rigs), and step 5 of [`C3`'s core](2026-12-23-c3-core-design.md). Status: **built** 2026-12-24 on `c2/linear-outline` (schema 48), by `C2-rigs`: the package, the evaluator, the frame description and the core's nodes `LinearPath` and `PathSwitch`; marks, `Transform` and the mesh stand on it and follow. Read by `C3-Manim-Advisor` (who holds `cpp/eval`) the same day, with the changes folded in here. An independent reviewer read it too; its eight findings are folded in, and three of them changed the package's form (real matrices, terms, the count of pieces).

## Purpose

Three things need an object to change its outline in its own coordinates while it goes on moving, turning and being painted: a drawing bent by named marks, which is what the cinematic study found characters and splashes are made of; a drawing exchanged for another on one frame; and a `Transform`. All three are the same sum: every point of the outline is a fixed combination of a few values that change.

Today it can only be written point by point as expressions. 4,000 points on 30 marks then take 8 s of script, 12 s and 22 MB of wire, and 2 ms a frame (`perf/tools/rigs/marks_cost.py`). The product itself takes 0.04 ms.

## What it is **[binding: the meaning of the package]**

Two new path sources. `LinearPath` is one outline; `PathSwitch` picks one of several. For the first:

    p(i) = Σₖ M(i, k) · v(k)

`M` is real, constant and a resource; `v(k)` is a place in the plane, two outputs of an `ExprRef` evaluated at the instant like an `ExprPath`'s points. The verbs are constant. The sum is written as **a list of terms**, each a matrix with its values, taken in order: corrections with exact points can lie on top of 32-bit weights.

| Use | Columns of M | Their values |
|---|---|---|
| Marks, a cage, a lattice | the drawing at rest, as below; then a weight for each mark | how far each mark has moved |
| Drawings that mix, a correction at a pose | the drawing's x, and its y | (w, 0) and (0, w) for a weight w |
| `Transform`, straight or along an arc | the x and the y of each end's outline | (re, im) and (−im, re) of the end's one complex number c |

An outline as two columns, its x and its y, takes any map of the plane, so a lean or an uneven stretch of a single drawing is covered as well as a turn.

- **Exact ends.** Columns are summed in order, each coordinate for itself, each operation rounded by itself (no fused multiply-add). Where a value's coordinate is exactly 0 its column is left out, where it is exactly 1 the entry is taken as it is; the sum begins with the first that is not left out, and is +0 when all are. So an outline under (1, 0) and (0, 1) is its own bits, a morph's last frame is the target's, and a drawing whose marks haven't moved is the drawing.
- **Entries are finite;** others are refused at build and at load, since the rule above would show such a point at exactly 0 and lose it beside it. A *value* that isn't finite gives points that aren't, as in an `ExprPath`.
- **Several outlines in one object: `PathSwitch {alternates: [{source}]}`,** each alternate a path source with points of its own, and `Choice` picks one for whole frames. Nine drawings are nine `LinearPath`s that name the same marks; an object that is first a plot, then on its way to another shape, then that shape, is three sources of three kinds (`C3`'s step 5). One name, place, paint and order hold over all of them, and only the one picked is evaluated.
  - The value of `Choice` may follow anything (a head's angle, floored). 0 draws nothing. A choice that follows a value is written as a `StepClip` with a traced step, never as an `ExprClip`, which is refused by name (`C3`, 2026-12-23): the build samples it once a frame, it holds through the shutter, the key holds a number, and one frame drawn alone gives the same. A value that isn't a whole number or is out of range is an **error at build that names the frame**, over the whole film.
  - *Settled while building.* A step clip's first sample is the value from before it, so a choice that follows a value is written twice: a zero-length write of the same expression where the clip starts, which gives sample 0, then the clip. Such a write is refused where no step clip starts. A read of something the build makes later (a box of an object that waits for a bake) is refused as every step clip's is, by the step stage, and names the read.
  - *Narrower than first written.* An alternate is a resource, a sampled or a parametric curve, an expression path or a sum. A morph, a lattice, a trail, a redraw slot and another switch are refused by name: their geometry is made for the node they stand in. None is needed by the uses above; lifting one later changes no package. A `Morph` refuses an outline that was cut into pieces, since it would pair the pieces as curves of their own; `C3`'s step 5 pairs the curves before the cut. A curve in a switch is not cut to the view, which only matters at a very large zoom.
  - Unlike a redraw slot (`PathChoice`, whose rules stay as they are), a switch takes trim, dash and warp and may be an end of a morph: the outline of the alternate picked at that instant. A warp on a switch whose `Choice` varies is refused, as on a glyph.
  - Only the picked alternate's reads are waited for and are in the key: marks that move for another drawing don't make this one again.
- **What it is not.** It carries no paint, no fade and no presence, and does nothing about shapes with different numbers of contours: those stay with `Transform`.
- **A point that isn't finite, trim, dash, warp, clip, shape operations:** as for `ExprPath`, in the same order.

**The resource,** `LinearData {rows, columns, form, entries}`: `form` is 64 or 32 bits. An outline's own points are 64-bit, since the ends must be exact. Mark weights are 32-bit: over a picture 16 units wide that is an error under a hundredth of a pixel at 4K, and 0.5 MB for 4,000 points on 30 marks. A matrix with few entries that aren't zero is a later form, added when a measurement asks for it. A `LinearData` may be written by the SDK or be a result of the build: `C3`'s morphs capture two outlines there (a glyph's, a plot's), pair them and leave this resource in place of today's `Baked.morphs`.

## Bending curves, not only points

Control points moved one by one don't give the bent curve: a long curve stays too straight, and joints get corners. Both are settled when the matrix is made, in the SDK:

- **Lines become cubics first,** or a straight edge stays a chord however its ends turn.
- **Handles follow the map's slope at their own anchor.** A handle's row is its anchor's row plus the slope of the weights there times the handle's offset. That is still a constant row, and a smooth joint stays smooth wherever the weights have one slope, as marks do. At the creases of a bilinear cage the curve is split.
- **Long curves are split,** at rest and once, so that no piece is long against how fast the weights change along it. The split is part of the outline, never of the frame, so nothing crawls.
- **A split outline is drawn on, trimmed, dashed and paired as the unsplit one.** Those count curves, so the package says beside the verbs how many pieces each curve of the author became, and they count the author's.

A bend is good for a short way only. Where it folds, the sign of the map's area changes at some point. That is known from the values alone, so lint has a finding of its own for it, with the frame: the drawing begins to fold and wants another one between (`C8`).

## Who reads it

- **Geometry and reads share one evaluation at an instant.** Live `AnchorBox` and `PointsBox` reads take the points the geometry step made, so a label that follows such an object costs a pass over them and no second sum. A point *on* the outline is a single row, small enough to be an expression; it needs no new channel. No shortcut through extreme points: under a turn of the object the extreme points change, and the product is cheaper than finding them.
- **Such a read depends on the values,** and on `Choice` and every alternate's values under a switch, for the check of cycles (`EXPR_READ_CYCLE`) and in `core/reach.py` alike.
- **Python** (`get_center()` after a play) must give the same bits. One function in the core does the same sum in the same order, and a test compares it with the evaluator on random matrices to the last bit.
- **Where values hold still, so does the outline:** it is made once and kept, and its hash is that of its points. Two frames with equal values share a key.
- **One frame drawn alone:** `core/reach.py` follows the values' reads as it does an `ExprPath`'s points.
- **Lint's bounds over a time:** the interval of each value times the column's entries.

## Painted meshes

The corners of a bent picture (needs 5) are the same product. `light-transport`'s paint names a `LinearData`, its values, its triangles and each corner's place in the picture, and calls the same evaluation. The place at rest for other paints (need 9) is a constant per point and can be a resource beside the verbs. **Left out here,** so that its reader decides its form; adding it later changes no package without it.

## Acceptance

1. **Bits.** Random terms and values, both forms, with zeros, ones, −0.0 and values that aren't finite: the scalar reference, the vectorised loop and Python agree to the last bit (a NaN with any NaN). Ends are exact.
2. **Same frame everywhere:** alone, in shards that don't align, in the whole job, on any number of workers.
3. **Curves.** For random drawings and marks moved by up to a third of their spacing, the drawn curve stays within 0.1 px at 4K of the true map of the curve, and smooth joints turn by less than 0.01 rad more than the map turns them.
4. **Speed, measured in one run and recorded:** script, wire, build, the product, and *the flattening and the renderer's front passes after it*, for 4,000 points on 30 marks and for 32,000 points of mixed outlines. If flattening is the larger part, the record says so and to whom it goes.
5. **`Transform` on it** (`C3`'s step 5): the same picture on every frame of the scenes that have one, exactly at both ends, and in between within a tolerance registered beforehand (an arc is computed another way today). Scenes without one keep their bytes.
6. **The scholar's head** from the cinematic study, on his own drawings and marks, turns through its drawings in the engine without a tear or a fold. A development scene; it closes nothing on taste. *(First written as "matches the study's frames within a pixel". The study bent him about the jaw and by marks the drawings don't show, which the SDK does better by leaving them out, so equal frames would be the wrong aim.)*

## What it measures

On `palladion-cpu` (EPYC, load 30 of 64), one run, 4,000 points on 30 moving marks in 40 paths, five seconds at 24 frames a second (`perf/tools/rigs/marks_cost.py`):

| | script | wire | build | describing a frame, after the first |
|---|---|---|---|---|
| Each point an expression | 1.5 s | 0.17 s, 21.6 MB | 0.43 s | 0.83 ms |
| The sum | 0.003 s | 0.005 s, 0.6 MB | 0.005 s | 0.15 ms |

Describing includes narrowing and hashing the points. Flattening and the renderer's front passes after it are not measured yet (acceptance 4).

**A real drawing.** The scholar of the cinematic study, five traced drawings of his head with his own 40 marks (`perf/tools/rigs/scholar.py`): 209 shapes, 3,220 curves that become 7,600 pieces, drawn within a tenth of a pixel at 4K of the true bend. He lifts his head, turns, and sinks back in six seconds, with beard and hair late on springs: 1.6 s of script on the MacBook, starting Python included, a package of 3.9 MB, 0.20 ms to describe a frame.

**Several drawings, one shown.** A drawing's outline is its rest plus one weight for each of the other drawings (`rig/drawings.py`), so it takes two columns for each of them however many marks there are, and at weight 1 it is the drawing to the last bit. Each drawing keeps a group of its own, and so its layers, clips and names; the group's `visible` asks which one a held step clip has chosen, the one with the largest weight at that frame. The engine reads from the clip's baked samples when that changes and leaves the hidden groups alone: 50 steps a frame are run where the five drawings together have 446. *(Corrected 2026-12-24. This page said that hidden groups are bent on every frame, and that drawings should share nodes through a `PathSwitch`. They were, because my scene chose the drawing by an eased value, which the engine can only take as "anything". Shared nodes would have cost a drawing its layers.)* The same reading of samples makes a spring at rest, or a callback whose value stays, a still frame, which is drawn once.

## Who builds what

`C2-rigs`: the schema members, the evaluation in `cpp/eval` with `C3`'s read, the core's node and its Python sum, and marks. `C3`: `Transform` on top. `light-transport`: the mesh. It starts from `c3/core` once schema 46 is merged there.

**The schema number:** one, asked of `palladion-architecture-design` when the reads are in. `C3`'s step 5 adds a morph without paint, read in the object's own coordinates; neither changes the other's members, so neither waits.

## Open

- **For `light-transport`:** is "a matrix, values, triangles, places in the picture" the form you want for a mesh?
