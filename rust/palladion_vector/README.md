# palladion_vector (C2)

Operations on filled shapes whose results are curves, for the 2D content kernel. SVG import joins this
crate next (`docs/doperpowers/plans/2026-12-05-p1-c2-2d-illustration.md`).

- `src/shape/`: `combine(op, regions)` unites, intersects, subtracts or takes the odd overlap of any
  number of regions, each with its own fill rule. `Shape` states what a result promises (nesting,
  orientation, the order of contours, what empty is). `check.rs` holds every result against the shapes it
  came from; one that no attempt gets right is `SHAPE_OP_FAILED`. `offset(region, distance, join)` grows or
  shrinks a region; `fillet(shape, radii)` rounds `corners(shape)`, each by its own radius, and says what
  radius each got.
- `src/bin/pld-vector.rs`: the same on the command line, over SVG path data.
- `vendor/linesweeper/`: the sweep over Bézier curves, with three faults fixed (`PATCHES.md`).
- `tests/fixtures/results.tsv`: results that `cpp/curve/tests/shape_ops_test.cpp` trims, dashes, morphs
  and strokes. After a change that means to alter them, rewrite it with
  `PLD_VECTOR_REWRITE=1 cargo test --release --test fixtures`.

Not wired to anything: the SDK's entries, and the C interface an animated operation needs, wait for `C12`.
