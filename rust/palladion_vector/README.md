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
  in `cpp/ir/diagnostics/c2.toml`). Nothing outside the file is read. Text is set in the fonts given, which
  should be those of `fonts/` and of `rust/palladion_typeset/fonts`; for a family that isn't among them `fonts.rs`
  takes one by its name, of the same widths where there is one (`fonts/README.txt`), and says so. A typeface that is neither in the file nor here is a named limit: its text stays readable in place, in other letters. `Document::to_svg` writes plain SVG from
  the document alone, which is how pictures check the import.
  `Document::lower()` puts it in the terms of the renderer's 2D function (`lower.rs`): fills and strokes in a colour, a
  gradient, a file's pixels or a blurred picture, and groups that fade, clip, mask and blend. Filters are evaluated by
  what they mean (`colors.rs`: a matrix or a function of the colours goes into the paints, a file's pixels included); what can't be said is refused by name. `raise.rs` makes a document of it again, for pictures.
  `import_parts` keeps what the file hides, as nodes that say so (`Node::hidden`); what is seen is lowered as without them.
  `parts.rs` gives the picture as an author's program takes it: the nodes of a package without a scene, sized and centred
  by what is drawn, each with its element, as JSON beside plain numbers.
  `Document::package()` writes the lowered form as a scene package that `pld-ir build` finishes (`nodes.rs`): the tree
  with the file's ids as keys, in the scene's units, y up; shadows as pictures of what casts them; every picture file
  decoded. `wire.rs` writes the tables, by the names in `cpp/ir/schema`, whose text it reads for ids and types.
- `src/bin/pld-vector.rs`: the same on the command line: shape operations over SVG path data,
  `pld-vector svg FILE`, which lists a file as imported (`--lower`: what of it is refused or altered), and
  `pld-vector package OUT FILE`.
- `inputs/`: links to what the crate reads from outside its directory, for the key of the store of built crates
  (`cmake/rust_prebuilt.py`); a new path outside it needs a link here.
- `vendor/linesweeper/`: the sweep over Bézier curves, with three faults fixed (`PATCHES.md`).
- `vendor/usvg/`: reads the file; its `PATCHES.md` says what is kept that it would resolve away.
- `tests/svg_set.rs`: a second, independent reading of a directory of real files (`PLD_SVG_SET=DIR cargo test
  --release --test svg_set`), compared with the import element by element.
- `compare/`: a tool of its own, on the unpatched `resvg`: draws files and what the import wrote back from them, and
  compares the pictures. `compare/check.sh` runs it and the reading above on the illustration set and resvg's
  suite (the job `svg-import`; run it as `svg-import-identity`, which also compares the hosts' bytes); `known.tsv` lists the files that differ, with reasons. It does the same with the lowered form
  (`refused.txt`, `known-lowered.tsv`).
  `compare/check-package.sh` (the job `svg-package`) draws the same files as packages, on the CPU, and holds them against
  `resvg`'s pictures; `known-package.tsv` lists those that differ.
- `tests/package.py`: one SVG from the file to the pixels of its package (the ctest `pld_vector_package_test`).
- `tests/fixtures/results.tsv`: results that `cpp/curve/tests/shape_ops_test.cpp` trims, dashes, morphs
  and strokes. After a change that means to alter them, rewrite it with
  `PLD_VECTOR_REWRITE=1 cargo test --release --test fixtures`.

C++ calls the shape operations and `parts.rs` through `rust/palladion_typeset` (`src/vector.rs`,
`include/palladion_vector.h`), whose library holds this crate, since a program links one Rust static library. The
daemon's jobs `import_svg` and `shape` and the tool `pld-measure --job` are made of them (`cpp/daemon/core/src/vector.cpp`),
and `python/palladion/client/vector.py` reads their answers. An operation that is animated waits for `C12`.
