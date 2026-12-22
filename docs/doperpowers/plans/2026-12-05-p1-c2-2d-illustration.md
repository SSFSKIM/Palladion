# C2, first part — Shape Geometry and SVG Import: execution plan (2026-12-22)

> **Cites:** `docs/doperpowers/specs/2026-12-05-phase1-studio-visual-core.md`, child `C2`, `parent-pin: 355e48d70a67927987b579450388ab13d42877ee (sha256:e4f1f4bc117b4e78318ea50348c581fc66b40492594ddc2a2e5b8ef9a08b11ee)`. Acceptance and design are that section's **Curves** and **SVG** items as the owner started them on 2026-12-22: the part that does not depend on `C12`. The rest of `C2` gets its own plan when `C12` allows it.

## Purpose

An agent that illustrates in code needs two things the engine lacks: combining and rounding shapes without drawing them by hand, and bringing in artwork whose parts it can then address by name. When this part is done, a tested library does both. Union, subtraction, intersection, exclusive-or, offset and fillet take curves and return curves, so a result stays sharp at any zoom and can itself be trimmed, dashed, morphed or stroked. An SVG file becomes a tree that keeps what an animator targets (ids, groups, classes, layer names) and what a renderer needs (gradients, clips, masks, patterns, filters), and says by name what it could not carry.

Nothing here is reachable from a scene script yet: `C2`'s SDK entries wait for `C12` (owner, 2026-12-22). A small command-line tool shows the results until then.

## Decisions

**D1. Booleans on curves, not polygons.** The root's mechanism line names "adaptive flattening plus Clipper2" (advisory; the change is agreed with the Phase 1 writer). This plan uses `linesweeper` 0.5.0 (MIT or Apache-2.0), a sweep over the Béziers themselves, with `kurbo` for curves. A polygon result has a fixed resolution: it shows facets when the camera zooms, and a morph or a dash over it carries hundreds of points. The crate is young, and fuzzing it found three faults, one of which silently made results wrong by up to half a shape's size. They are fixed in a vendored copy; its `PATCHES.md` gives each with figures, and what is left. After the fixes, on palladion-cpu, 2026-12-22: 5,013 overlapping pairs of paths from `S2`'s illustration set, four operations each, no wrong point in 1.2 million and no panic (three points first counted as wrong were `kurbo`'s winding test's error); 30,000 random pairs with free points, none wrong. Around the crate, ours: operands scaled to unit extent and swept far below a pixel, slivers of coincident boundaries removed, and every result checked against the operands' winding at up to 256 points beside the edges. A result that fails, or a panic, is tried again across the shapes and at looser tolerances, and then is the error `SHAPE_OP_FAILED`, never a silent wrong shape. On those illustrations an operation takes 0.2 ms in the median, 6.5 ms at the 99th percentile and 0.33 s on a path of 16,800 elements; the check is half of the median and little of the rest. Left as it is: a hole nearer to an outer edge than 1e-8 of the shapes' extent may trade places with it in the order of contours, since the distances compared are no truer than that.

**D2. Offset by a swept band.** The input is first united with itself, so its fill rule is applied and only the region's true boundary is offset; an inner contour that bounds nothing must not cut a groove. Growing by `d` unites the region with the band within `d` of that boundary, and shrinking subtracts it. The band is the union of one simple piece for each stretch of boundary, split where the curvature is `1/d` (where the parallel curve folds back), and one piece for each corner's join (miter, round, bevel). A whole stroke outline is not used: past a fold its loops wind both ways and leave islands, and `kurbo`'s round joins have a fixed error of 1e-3 of the radius.

**D3. Fillet by tangent circle.** At a corner between two curves, the arc of radius `r` tangent to both, found on the curves themselves. Radii may differ by corner. Where the arcs at the two ends of an edge would overlap on it, both radii shrink by one factor until they meet, as CSS does for `border-radius`; a radius that fits is never changed; the result reports what each corner got.

**D4. `usvg` 0.51 with a vendored patch.** `usvg` resolves CSS, `use`, units, markers and `switch`, and drops ids inside `use` copies, class names and layer labels. It also resolves definitions per use: it bakes bounding boxes into gradients, folds single-stop gradients to a colour, and merges or shifts stops. So the patch does two things: every tree node carries the index of the XML element it came from, and every paint, clip and mask use carries the definition it named, read before those reductions. Names come from the source document. Same practice as `rust/palladion_typeset/vendor`. `usvg`'s file loader is replaced: an external reference is reported and never read (root `I5`).

**D5. One new crate, `rust/palladion_vector/`,** holding shape operations and SVG import, since both work on the same curve types, and the tool `pld-vector`. Nothing links its static library yet: two Rust static libraries in one binary risk duplicate runtime symbols, so when the daemon first needs this code, `palladion_typeset` depends on the crate and exports it, which is also what the ledger says ("SVG parsing joins the crate"). Path verbs and points are laid out as `PathData`'s, so `cpp/curve`'s trim, dash and morph take the results unchanged; a C++ test holds that.

## The imported tree, and the package schema proposed from it

The importer's own document has this shape from the start. **No schema change lands with this part:** nothing on `main` could read one. The shape is agreed with the schema owner and with `C12` (2026-12-22) and takes a schema number when a renderer reads it.

1. **Definitions are nodes.** `LinearGradient`, `RadialGradient`, `Pattern`, `ClipPath` and `Mask` are node kinds that are evaluated and never painted on their own. Being nodes, they have an id and key, properties and tracks, so "animatable" needs no second mechanism. A definition's coordinates are its own space; its parents' transforms do not reach it. One rule covers the rest: **a definition is invisible to everything but its users**, so group bounds, layout, reads, lint and presence on the timeline all skip it.
2. **A use is one general struct:** `{ node, place: Affine2d, unit }`. `unit` says whether the definition's space is the user's own or the user's bounding box; evaluation computes the box, so a gradient follows a shape that morphs. `place` applies on top. A mask and a pattern have two mappings each, with separate units: the region or tile, and the content. A gradient shared by twenty shapes is one definition and twenty uses.
3. **A stop list is a definition of its own,** its stops child nodes with `Offset`, `Color` and `Opacity`. Gradients refer to it, since SVG lets several gradients with different ends share one list. A gradient has its ends, spread (pad, reflect, repeat), focal point and radius, the space its stops are interpolated in and whether they are premultiplied first.
4. **`Path2D`** takes a paint use for its fill and one for its stroke, in place of the solid colour when present; a paint order; a stroke space (today a stroke's width applies after the transform, Manim's rule; SVG's before it); a dash that cuts the stroke and leaves the fill whole (today's cuts both); the `miter-clip` join; and whether its edges are antialiased.
5. **`Node`** takes clip uses, a mask use, an isolate flag and a blend mode. A clip is geometry: the union of its children's fills by each one's rule, itself clippable, and kept as that tree. A mask is content: an isolated group read as alpha, or as luminance in a named colour space, inside its region. An imported mask becomes a clip only where that is provably the same.
6. **`Node.place: Affine2d`,** a constant applied before the node's own transform. A node's transform has no shear, and SVG matrices do.
7. **Refusals and defaults.** A cycle (a mask that uses itself, a pattern inside its own content) is refused by name. An absent use, order, space or `place` means exactly today's behaviour, with today's hashes.
8. **Filters** stay in the importer's document as structured records (primitives, inputs, region) and are not proposed for the package: that belongs to the filter design on `NX6`. How a pattern is drawn is the compositor's choice.

In the frame description a draw refers to its gradient by value, each distinct stop list held once, so sharing and nodes stay above it.

## Milestones

Each is one pull request, independently useful. `C2` has no author-visible order to serve, so shape operations come first as the smaller, self-contained one.

**M1. Booleans.** `combine(op, operands)` over any number of operands, each with its own fill rule: union of all, intersection of all, the first minus the rest, odd overlap. Accepted when:
- results have the same bits on x86-64 and ARM, since they are baked into packages;
- contours keep their order and starting points while an input moves and the same curves bound the result, and an empty result is an empty shape, not an error (`C3` pairs contours by order);
- areas and boundaries match closed forms: circles crossing, tangent, nested and equal; polygons with shared, partly shared and collinear edges; a self-crossing star under both fill rules; many operands at once;
- equal operands give the operand and nothing: no sliver survives in any fixture with coincident boundaries, curved ones included;
- parts rejoin: `A∩B` and `A−B` agree along their common boundary to 1e-9 of the shape's size, and their union is `A`;
- every curve of a result lies within the stated tolerance of an operand's boundary, and that tolerance plus the flattener's stays within 0.1 px at 4K;
- random pairs from the illustration set agree with point-by-point winding, with no panic.

**M2. Offset and fillet.** Accepted when offsets of circles, rectangles, a polygon with a reflex corner, a shape that splits when shrunk, a circle shrunk past its radius (empty) and a compound path whose inner contour winds the same way match closed forms for each join, and an offset Bézier shape's boundary is at distance `d` within the same pixel budget as M1's, round joins included; when fillets of line–line, line–arc and arc–arc corners match closed forms, convex and concave, tangents continuous; and when competing corners on one edge, unequal radii and the closing corner included, share it by one factor and are reported, with no arc overlapping another.

**M3. SVG import.** The vendored `usvg`, the document above, the source census and the diagnostics. Accepted when:
- all 880 files of `S2`'s illustration set import; every element that draws has a node under its named ancestors, with its id, classes and layer name, and every use of a supported gradient, clip, mask or pattern is on the right node. A diagnostic excuses only what is listed as unsupported or draws nothing;
- shared definitions stay shared, judged by editing the document: moving one source stop changes every paint that depends on it, through `href` and the single-stop case included, and no other; one definition serves users of different sizes; resizing one user changes only its own mapping;
- the source is accounted for whole: elements, attributes, inline and stylesheet declarations, selectors, and values that fell back to a default. Each is handled, known to draw nothing, or reported by code, name and line;
- malformed and mutated files return errors, never a panic or a read outside the document.

**M4. The resvg suite.** The suite at v0.51.0, fetched by hash into the dependency install, not committed. In scope: `shapes`, `structure`, `painting`, `paint-servers` and `masking`, except `structure/image` and `painting/image-rendering` (image layers). Out of scope: `filters` and `text`; text imports as outlines with bundled fonts and is not scored. Two measures, tolerances registered here before the first run:
- **What was imported**, for every test in scope: the document is written back as plain SVG, drawn by `resvg` at the suite's size and compared with the suite's picture. Pass: at most 20 pixels differ by more than 2 codes in any premultiplied channel. This proves gradients, clips and masks were carried without a renderer of ours. **At least 95% must pass**, and at least 90% in each of `clipPath`, `mask`, `linearGradient`, `radialGradient` and `pattern`, so that no feature hides in the total. Each failure is listed with its cause. The writer uses the document alone.
- **What today's renderer can draw.** Membership is a committed list, made from the source files before the first run and not from what the importer returned: solid paints; no clip, mask, blend, group opacity, text, image, filter or `shape-rendering` that turns antialiasing off. A file on the list that fails to import counts as a failure. The document goes to Tier 0's CPU path as a display list (`perf/tools/pdl`, its transparent overlay output) at the picture's size and is compared as premultiplied RGBA. An edge pixel is one whose 3 by 3 neighbourhood in the suite's picture differs by more than 2 codes. Pass: 2 codes elsewhere; at edges at most 64 codes on all but 0.1% of the picture. At least 95% must pass. `C9`'s plan refers here for the tolerance.

## Waiting for `C12`

SDK entries for all of this; the schema change; drawing gradients, clips, masks, patterns, blends and filters; shape operations animated per frame in the evaluator, with the C interface they need; layers, the compositor, themes, rigs, image layers and the text family.

## Paths

New: `rust/palladion_vector/`, `ci/jobs.d/c2.toml`, `cpp/ir/diagnostics/c2.toml`, `deps.d/c2.lock` (the suite). One new file and its line in `cpp/curve/tests` for the C++ check, asked of `C3-Manim-Advisor` first. One line in the root `CMakeLists.txt`, agreed with `palladion-architecture-design`.

## Verification

Library tests run in `unit` through ctest; the resvg suite and the illustration set are jobs of `c2.toml`, on `linux`. The illustration set is `S2`'s, fetched from its pinned manifests; its files have mixed licences and are not committed. Reviews at `medium`. Linux builds go to palladion-cpu.

## Progress

- [x] (2026-12-22) Grounded: `cpp/curve` has trim, dash, morph and stroke, no boolean, offset or fillet; the only SVG reader is `python/palladion/tex/dvi_svg.py`, which reads dvisvgm's pages alone and stays as it is.
- [x] (2026-12-22) The plan's independent review: eight findings, all folded in (definitions with two mappings, stop ownership, the acceptance that let diagnostics replace importing, the offset's band, dropped paint semantics, the picture score's membership, the CSS census, competing fillets). The schema owner's and `C12`'s answers are in the section above.
- [x] (2026-12-22) M1's review: five findings, all fixed (build state shared with the typesetting crate, a sliver rule that could drop real shapes, contour order beside a near edge, area far from the origin, the fixture's path). Added at the schema owner's request: the check on every result, and everyday coincidences as fixtures.
- [x] (2026-12-22) M1 built: `combine`, the vendored fixes, the C++ consumer test; the same bits on an M1 and on x86-64.
