# C2, first part — Shape Geometry and SVG Import: execution plan (2026-12-22)

> **Cites:** `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`, child `C2`, `parent-pin: 355e48d70a67927987b579450388ab13d42877ee (sha256:e4f1f4bc117b4e78318ea50348c581fc66b40492594ddc2a2e5b8ef9a08b11ee)`. Acceptance and design are that section's **Curves** and **SVG** items as the owner started them on 2026-12-22: the part that does not depend on `C12`. The rest of `C2` gets its own plan when `C12` allows it.

## Purpose

An agent that illustrates in code needs two things the engine lacks: combining and rounding shapes without drawing them by hand, and bringing in artwork whose parts it can then address by name. When this part is done, a tested library does both. Union, subtraction, intersection, exclusive-or, offset and fillet take curves and return curves, so a result stays sharp at any zoom and can itself be trimmed, dashed, morphed or stroked. An SVG file becomes a tree that keeps what an animator targets (ids, groups, classes, layer names) and what a renderer needs (gradients, clips, masks, patterns, filters), and says by name what it could not carry.

Nothing here is reachable from a scene script yet: `C2`'s SDK entries wait for `C12` (owner, 2026-12-22). A small command-line tool shows the results until then.

## Decisions

**D1. Booleans on curves, not polygons.** The root's mechanism line names "adaptive flattening plus Clipper2" (advisory). This plan uses `linesweeper` 0.5.0 (MIT or Apache-2.0), a sweep-line over Bézier curves, with `kurbo` for curves, stroke outlines and fits. A polygon result has a fixed resolution: it shows facets when the camera zooms, and a morph or a dash over it carries hundreds of points. Measured on palladion-cpu (2026-12-22) over 5,013 overlapping pairs of paths from 165 files of `S2`'s illustration set, four operations each: no panic and no error at three tolerances; of 1.2 million random points tested against the operands' own winding, 0 wrong at tolerances 1e-4 and 1e-8 and 3 wrong at 1e-6, not yet explained (M1 explains or fixes them); median 47 to 66 µs an operation, worst 4.2 ms; the median result has 0.7 times its operands' curves. The crate calls itself beta, so three guards are ours:
- operands are scaled by a power of two to unit extent and run at a tolerance far below a pixel, because its output error is much larger than its tolerance where curves coincide (two equal unit circles leave slivers 1.6e-4 wide at 1e-6, 1.6e-6 at 1e-10);
- slivers that coincident boundaries leave are removed, since a stroke would draw them;
- a panic is caught and returned as an error.

Fallback if M1's fixtures or fuzzing show it unfit: exact polygon topology with each edge's source curve and parameter carried through, then the curves rebuilt. The interface below does not change.

**D2. Offset by stroke and boolean.** Growing by `d` is the union of the shape with its outline stroked `2d` wide; shrinking is the shape minus that stroke. This is the definition of an offset, needs no clean-up of self-crossing raw offsets, and takes joins (miter, round, bevel) from the stroke.

**D3. Fillet by tangent circle.** At a corner between two curves, the arc of radius `r` tangent to both, found on the curves themselves. Radii may differ by corner. A radius that does not fit is reduced to the largest that does, and the result reports the radius each corner got.

**D4. `usvg` 0.51 with a small vendored patch.** `usvg` resolves CSS, `use`, units, markers and `switch`, and drops ids inside `use` copies, class names and layer labels. The patch makes each tree node, gradient, clip and mask carry the index of the XML element it came from; names are then read from the source document kept beside the tree. Same practice as `rust/palladion_typeset/vendor` (a `PATCHES.md`, the licence beside it). `usvg`'s file loader is replaced: an external reference is reported and never read (root `I5`).

**D5. One new crate, `rust/palladion_vector/`,** holding shape operations and SVG import, since both work on the same curve types. It builds a Rust library and the tool `pld-vector`, and no static library: two Rust static libraries in one daemon risk duplicate runtime symbols, so when the daemon first needs this code, `palladion_typeset` depends on the crate and exports it, which is also what the ledger says ("SVG parsing joins the crate"). Path verbs and points are laid out as `PathData`'s, so `cpp/curve`'s trim, dash and morph take the results unchanged; one C++ test reads the tool's output and does so.

## The imported tree, and the package schema proposed from it

The importer's own document has this shape from the start. **No schema change lands with this part:** nothing on `main` could read one. The shape is agreed now with the schema owner and `C12`, and takes a schema number when a renderer reads it.

1. **Definitions are nodes.** `LinearGradient`, `RadialGradient`, `Pattern`, `ClipPath` and `Mask` are node kinds that are evaluated and never painted on their own. Being nodes, they have an id and key, properties and tracks, so "animatable" needs no second mechanism: a gradient's end points, a clip's shape and a mask's content move by the clips that exist today. A definition's coordinates are its own space; its parents' transforms do not reach it.
2. **Stops are child nodes** of a gradient, with `Offset`, `Color` and `Opacity`. Spread (pad, reflect, repeat), and a radial gradient's focal point and radius, are the gradient's.
3. **A use names the definition and its placement:** `{ node, place: Affine2d }`, `place` mapping the definition's space to the user's local space. A gradient shared by twenty shapes in bounding-box units is one definition and twenty placements, so changing one stop changes all twenty, as in the source.
4. **`Path2D`** takes a paint use for its fill and one for its stroke, in place of the solid colour when present; a paint order (stroke under fill); and a stroke space. Today a stroke's width is in frame units after the transform (Manim's rule); SVG's is in local units before it, so a skewed or unevenly scaled SVG stroke cannot be stated today.
5. **`Node`** takes clip uses, a mask use, an isolate flag and a blend mode. A clip is geometry: the union of its children's fills by each one's rule, itself clippable. A mask is content: its subtree drawn as an isolated group, read as luminance or alpha, inside its region.
6. **`Node.place: Affine2d`,** a constant applied before the node's own transform. A node's transform has no shear, and SVG matrices do.
7. **Filters** stay in the importer's document as structured records (primitives, inputs, region) and are not proposed for the package: that belongs to the filter design on `NX6`.

A gradient reaches the frame description as values on the draw (kind, map, stops), so sharing and nodes stay above it.

## Milestones

Each is one pull request, independently useful. `C2` has no author-visible order to serve, so shape operations come first as the smaller, self-contained one.

**M1. Booleans.** `combine(op, operands)` over any number of operands, each with its own fill rule: union of all, intersection of all, the first minus the rest, odd overlap. Accepted when:
- areas and boundaries match closed forms: circles crossing, tangent, nested and equal; polygons with shared, partly shared and collinear edges; a self-crossing star under both fill rules; many operands at once;
- equal operands give the operand and nothing: no sliver survives in any fixture with coincident boundaries, curved ones included;
- pieces of one arrangement abut: `A∩B` and `A−B` have identical points along their common boundary;
- every curve of a result lies within the stated tolerance of an operand's boundary, and that tolerance plus the flattener's stays within 0.1 px at 4K;
- random pairs from the illustration set agree with point-by-point winding, with no panic.

**M2. Offset and fillet.** Accepted when offsets of circles, rectangles, a polygon with a reflex corner, a shape that splits when shrunk and one that vanishes match closed forms for each join, and a grown Bézier shape's boundary is at distance `d` within tolerance; when fillets of line–line, line–arc and arc–arc corners match closed forms, convex and concave, tangents continuous; and when an oversized radius is reduced and reported.

**M3. SVG import.** The vendored `usvg`, the document above, the source census and the diagnostics. Accepted when:
- on `S2`'s 880-file illustration set, every drawn element's id, class and layer name reaches a node, or a diagnostic names it; the hierarchy of named groups is the source's;
- every source element and presentation attribute is handled, known to draw nothing, or reported by code, name and line; nothing is dropped silently;
- shared gradients, clips and masks are one definition with several uses;
- malformed and mutated files return errors, never a panic or a read outside the document.

**M4. The resvg suite.** The suite at v0.51.0, fetched by hash into the dependency install, not committed. In scope: `shapes`, `structure`, `painting`, `paint-servers` and `masking`, except `structure/image` and `painting/image-rendering` (image layers). Out of scope: `filters` and `text`; text imports as outlines with bundled fonts and is not scored. Two measures, tolerances registered here before the first run:
- **What was imported**, for every test in scope: the document is written back as plain SVG, drawn by `resvg` at the suite's size and compared with the suite's picture. Pass: at most 20 pixels differ by more than 2 codes in any premultiplied channel. This proves gradients, clips and masks were carried without a renderer of ours. **At least 95% must pass**, and each failure is listed with its cause.
- **What today's renderer can draw** (solid paints, no clip, mask, blend or group opacity): the document goes to Tier 0's CPU path as a display list (`perf/tools/pdl`) and is compared with the suite's picture. Pass: 2 codes away from edges; at edges at most 64 codes on all but 0.1% of the picture, since the two rasterizers sample edges differently. Reported with its count, and at least 95% of that subset must pass.

## Waiting for `C12`

SDK entries for all of this; the schema change; drawing gradients, clips, masks, patterns, blends and filters; shape operations animated per frame in the evaluator, with the C interface they need; layers, the compositor, themes, rigs, image layers and the text family.

## Paths

New: `rust/palladion_vector/`, `ci/jobs.d/c2.toml`, `cpp/ir/diagnostics/c2.toml`, `deps.d/c2.lock` (the suite). One new file and its line in `cpp/curve/tests` for the C++ check, asked of `C3-Manim-Advisor` first. One line in the root `CMakeLists.txt`, agreed with `palladion-architecture-design`.

## Verification

Library tests run in `unit` through ctest; the resvg suite and the illustration set are jobs of `c2.toml`, on `linux`. The illustration set is `S2`'s, fetched from its pinned manifests; its files have mixed licences and are not committed. Reviews at `medium`. Linux builds go to palladion-cpu.

## Progress

- [x] (2026-12-22) Grounded: `cpp/curve` has trim, dash, morph and stroke, no boolean, offset or fillet; the only SVG reader is `python/palladion/tex/dvi_svg.py`, which reads dvisvgm's pages alone and stays as it is.
- [x] (2026-12-22) `linesweeper` probed (D1).
