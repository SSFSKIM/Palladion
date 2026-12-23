# An outline that is a sum

> **Parent:** [Phase 1](2026-12-05-phase1-studio-visual-core.md), child `C2` (rigs), and step 5 of [`C3`'s core](2026-12-23-c3-core-design.md). Status: **draft** 2026-12-23, by `C2-rigs`, for `C3-Manim-Advisor` (who holds `cpp/eval`), `light-transport` (painted meshes) and `palladion-architecture-design` (the schema) to read before it is built.

## Purpose

Three things need an object to change its outline in its own coordinates while it goes on moving, turning and being painted: a drawing bent by named marks, which is what the cinematic study found characters and splashes are made of; a drawing exchanged for another on one frame; and a `Transform`. All three are the same sum: every point of the outline is a fixed combination of a few values that change.

Today it can only be written point by point as expressions. 4,000 points on 30 marks then take 8 s of script, 12 s and 22 MB of wire, and 2 ms a frame (`perf/tools/rigs/marks_cost.py`). The product itself takes 0.04 ms.

## What it is **[binding: the meaning of the package]**

A new path source, `LinearPath`. With points and values read as complex numbers, x + iy:

    p(i) = Σₖ M(i, k) · v(k)

`M` is constant and a resource. `v` is an `ExprRef`, two outputs a value, evaluated at the instant like an `ExprPath`'s points. The verbs are constant.

| Use | A column of M | Its value |
|---|---|---|
| Marks, a cage, a lattice | real weights, one a point | the mark's place |
| Drawings that mix, a correction at a pose | the drawing's points, or the correction's | a real weight |
| `Transform`, straight or along an arc | the outline at one end | one complex number for all points (an arc is `C3`'s c and d) |

- **Exact ends.** Columns are summed in order, each operation rounded by itself (no fused multiply-add). A column whose value is exactly 0 is left out, and one whose value is exactly 1 is taken as it is; the sum begins with the first column that is not left out. So at `c = 1, d = 0` the points are the first outline's bits, −0.0 included, and a morph's last frame is the target's own.
- **Several outlines in one object.** `LinearPath.choices` is a list, each with its verbs, its matrix and its values; `Choice` picks one and is held for whole frames, as on a `PathChoice` (0 draws nothing). Only the one picked is evaluated. A new drawing on one frame, and a chain of morphs, are one object with one name, place, paint and order.
- **What it is not.** It carries no paint, no fade and no presence, and does nothing about shapes with different numbers of contours: those stay with `Transform`.
- **A point that isn't finite, trim, dash, warp, clip, shape operations:** as for `ExprPath`, in the same order.

**The resource,** `LinearData {rows, columns, form, entries}`: `form` is real or complex, in 32 or 64 bits. An outline's own points are 64-bit, since the ends must be exact. Mark weights are real and 32-bit: over a picture 16 units wide that is an error under a thousandth of a pixel at 4K, and 0.5 MB for 4,000 points on 30 marks.

## Bending curves, not only points

Control points moved one by one don't give the bent curve: a long curve stays too straight, and joints get corners. Both are settled when the matrix is made, in the SDK:

- **Handles follow the map's slope at their own anchor.** A handle's row is its anchor's row plus the slope of the weights there times the handle's offset. That is still a constant row, and smooth joints stay smooth at any bend.
- **Long curves are split first,** at rest and once, so that no piece is long against the distance to the nearest mark. The split is part of the outline, never of the frame, so nothing crawls. *Advisory:* a quarter of that distance.

A bend is good for a short way only. Where it folds, the sign of the map's area changes at some point. That is known from the values alone, so a tool can say at which frame a drawing begins to fold and that it wants another drawing between.

## Who reads it

- **Geometry and reads share one evaluation at an instant.** `AnchorBox`, `PointsBox` and a point on the outline take the points the geometry step made. A label that follows such an object therefore costs nothing over drawing it. No shortcut through extreme points: under a turn of the object the extreme points change, and the product is cheaper than finding them.
- **Python** (`get_center()` after a play) must give the same bits. One function in the core does the same sum in the same order, and a test compares it with the evaluator on random matrices to the last bit.
- **Where values hold still, so does the outline:** it is made once and kept, and its hash is that of its points. Two frames with equal values share a key.
- **One frame drawn alone:** `core/reach.py` follows the values' reads as it does an `ExprPath`'s points.
- **Lint's bounds over a time:** the interval of each value times the column's entries.

## Painted meshes

The corners of a bent picture (needs 5) are the same product. `light-transport`'s paint names a `LinearData`, its values, its triangles and each corner's place in the picture, and calls the same evaluation. The place at rest for other paints (need 9) is a constant per point and can be a resource beside the verbs. **Left out here,** so that its reader decides its form; adding it later changes no package without it.

## Acceptance

1. **Bits.** Random matrices and values, all four forms, with zeros, ones, −0.0 and values that aren't finite: the scalar reference, the vectorised loop and Python agree to the last bit. Ends are exact.
2. **Same frame everywhere:** alone, in shards that don't align, in the whole job, on any number of workers.
3. **Curves.** For random drawings and marks moved by up to a third of their spacing, the drawn curve stays within 0.1 px at 4K of the true map of the curve, and smooth joints turn by less than 0.01 rad more than the map turns them.
4. **Speed, measured in one run and recorded:** script, wire, build, the product, and *the flattening and the renderer's front passes after it*, for 4,000 points on 30 marks and for 32,000 points of mixed outlines. If flattening is the larger part, the record says so and to whom it goes.
5. **`Transform` on it** (`C3`'s step 5): the 129 scenes that keep their bytes today keep them.
6. **The scholar's head** from the cinematic study, by its own marks and drawings, matches the study's own frames in outline within a pixel at 1080p. This is a development scene and closes nothing on taste.

## Who builds what

`C2-rigs`: the schema members, the evaluation in `cpp/eval` with `C3`'s read, the core's node and its Python sum, and marks. `C3`: `Transform` on top. `light-transport`: the mesh. It starts from `c3/core` once schema 46 is merged there.

**The schema number:** one step together with what `C3`'s step 5 still needs of the package (the outline apart from paint), if both are ready at the same time; asked of `palladion-architecture-design`.

## Open

- **For `C3`:** does a `Choice` on such an object clash with anything a `Glyph` or a redraw slot does with it? And what does step 5 need of the package besides this?
- **For `light-transport`:** is "a matrix, values, triangles, places in the picture" the form you want for a mesh?
