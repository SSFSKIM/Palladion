# linesweeper 0.5.0, vendored

From crates.io (https://github.com/jneem/linesweeper, MIT or Apache-2.0, licences beside this file).
Left out: tests, benches, examples, docs, test snapshots, and their entries in `Cargo.toml`.

## 1. A monotone cubic keeps its control points (src/curve/mod.rs, `from_monotone_cubic`)

A cubic that only rises can have a control point above its end or below its start: any S-curve with a
flat middle. The crate clamped both control points' heights to the curve's own range, which made it
another curve, and then ordered that one against its neighbours. Boolean results were wrong by up to
half the shape's size with no error. The patch clamps `p1` only from below and `p2` only from above,
which is all that the end tangents need.

Measured on palladion-cpu, 2026-12-22, a random cubic against its own chord: 26,316 of 446,730
orderings wrong before, 0 after; random closed paths of one to three cubics: 397 of 60,000 results wrong
before, 0 after. `tests/boolean.rs` holds it (`a_flat_s_curve_keeps_its_shape`). Not reported upstream yet.

## 2. A contour that is one looping curve (src/topology.rs, `segs_to_path`)

Every joint of such a contour can be merged, so the search for a joint that cannot found none and
panicked. It now starts at the first segment.

## 3. Pieces rejoin only within one input curve (src/topology.rs, `segs_to_path`)

A curve is split where it turns vertically and the pieces are rejoined in the output by cutting the
input curve again between two parameters. Where two operands share a boundary, neighbouring pieces can
come from different input curves, and a parameter of one was used on the other. Rejoining an ellipse
with a part cut from it was wrong by up to a tenth of its area in 1% of 12,000 random cases, and in none
after (`rejoined_parts_give_back_the_whole`).

## Known and left

On shapes with many cusps, doubled-back curves and tangencies the sweep can still lose its order, and then
stops with a panic at `CurveOrder::entry_at` or gives a wrong result. `combine` checks every result and tries
again (`src/shape/check.rs`). On 40,000 operations over random shapes, half of them with every point on a 6 by 6
integer grid, the check refused 31 first attempts and none of its other results was wrong; with the retries,
120,000 operations gave no wrong result and no error.
