# palladion_vector (C2)

Operations on filled shapes whose results are curves, and SVG import, for the 2D content kernel
(`docs/doperpowers/plans/2026-12-05-p1-c2-2d-illustration.md`).

- `src/shape/`: `combine(op, regions)` unites, intersects, subtracts or takes the odd overlap of any
  number of regions, each with its own fill rule. `Shape` states what a result promises (nesting,
  orientation, the order of contours, what empty is). `check.rs` holds every result against the shapes it
  came from; one that no attempt gets right is `SHAPE_OP_FAILED`. `offset(region, distance, join)` grows or
  shrinks a region; `fillet(shape, radii)` rounds `corners(shape)`, each by its own radius, and says what
  radius each got.
- `src/svg/`: `import(bytes, fonts)` gives a `Document` and a list of `Report`s. The document is a tree of
  nodes with the source's ids, classes and layer names, in which every gradient, stop list, pattern, clip,
  mask and filter is a node too, and a `Use` says how one maps onto its user; `document.rs` states each
  rule. What a renderer asks is evaluated there: `gradient_map`, `ramp`, `pattern_in`, `clips`, `clip_region`,
  `masks`, `filter_in`. `source.rs` accounts for the file: whatever the document doesn't carry is a report (codes
  in `cpp/ir/diagnostics/c2.toml`). Nothing outside the file is read. `Document::to_svg` writes plain SVG from
  the document alone, which is how pictures check the import.
- `src/bin/pld-vector.rs`: the same on the command line: shape operations over SVG path data, and
  `pld-vector svg FILE` lists a file as imported.
- `vendor/linesweeper/`: the sweep over Bézier curves, with three faults fixed (`PATCHES.md`).
- `vendor/usvg/`: reads the file; its `PATCHES.md` says what is kept that it would resolve away.
- `tests/svg_set.rs`: a second, independent reading of a directory of real files (`PLD_SVG_SET=DIR cargo test
  --release --test svg_set`), compared with the import element by element.
- `compare/`: a tool of its own, on the unpatched `resvg`: draws files and what the import wrote back from them, and
  compares the pictures. `compare/check.sh` runs it and the reading above on the illustration set and resvg's
  suite (the job `svg-import`; run it as `svg-import-identity`, which also compares the hosts' bytes); `known.tsv` lists the files that differ, with reasons.
- `tests/fixtures/results.tsv`: results that `cpp/curve/tests/shape_ops_test.cpp` trims, dashes, morphs
  and strokes. After a change that means to alter them, rewrite it with
  `PLD_VECTOR_REWRITE=1 cargo test --release --test fixtures`.

Not wired to anything: the SDK's entries, and the C interface an animated operation needs, wait for `C12`.
