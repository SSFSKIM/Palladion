# Check the reduction against the complete transmitted backdrop

[Independent projected oracle](fieldref.h) `0b66cf685`, with the
`50fac8dea` full-field exchange and the [prior stock comparison](STOCKREF.md).
Private CPU study, NovaZeeke's Japanese Classroom via Benedikt
Bitterli (CC BY 3.0). Retain the conversion notice at
`01fd2283d:perf/c11/library/classroom/LICENSE.txt` and AgX notice.

## Why reopen the reference

The previous pair export kept only sites with at least one
single-edge certificate. Of those 969 histories, 135 illustration
and 55 zoom sites had a noncertified partial step (747 and 69
steps respectively, `510946e02` stock.counts). There the whole-area
candidate and the prior reference **both assumed independence**.
Agreement on those steps was not evidence for that assumption.
The new stock exchange audits all 16,200 sampled positions per pair
before selecting histories, including ones never certified.

For solid source-over paints, pointwise backdrop transmission T
is the product of (1−opacity × fill indicator). The order of paint
still matters for the original encoded overlay. Use its packed
colour, alpha, lane alphas, owner and maximal runs unchanged.
Transmission affects the conditional backdrop *inside a step*:

    W = ∫ T W₃ / Z,   S = ∫ T S₃ / Z,   Z = ∫ T.

Sky enters Z even though both W₃ and S₃ are zero there. A common
positive multiplier cancels in these ratios. Full translucent
layers alone do not require geometric cuts. A field constant on
each side of one line, with brighter **transmission** h > 0 and
darker transmission l, needs only the darker side and opacity
1−l/h. The raw mass test still restores h. More paint boundaries
alone do not prove the need for more cuts; conversely, a correct
packed average and point sample set do not prove reducibility.

## What is independent

* Use the projected nearest-owner partition from `motion.h`,
  not the candidate's sparse geometry. Intersect each surviving
  owner cell with **every** supplied convex Screen cell (including
  zero T) using extended-precision edge distances, clipping from
  the nearer endpoint of each crossing. Keep positive triangle
  areas without a cutoff at this intersection. The input polygons
  and projection are doubles; the inherited projected visibility
  step still has its 1e−14 fragment cutoff, reported separately.
* Before any comparison with reduced cuts, check the Screen square
  area and raw first moments, the total unweighted and T-weighted
  partition after intersection, and unsplit per-face moments
  against boundary integrals. The producer and exchange must already
  establish the disjoint convex partition. Total and first moments
  alone cannot exclude compensating overlap and holes.
* Integrate all intersections with three symmetric samples per
  fan triangle and twelve over its children. Reuse the latter for
  the unconditional high estimate on the **same subdivision**.
  The conditional reference accumulates light with T/max(T) and
  normalizes by its measured sum. Its mass and first moments for
  auditing keep the original T scale. No division by packed alpha.
  The low comparison checks quadrature sensitivity, not a bound.
* Nonempty fields are usable even if the reduction declined.
  A missing Uncertain field is unknown; its unweighted diagnostic
  is not an oracle for transmitted light. Missing Uniform and Zero
  cells mean a constant field using the supplied scale or zero.
  At Z = 0 no conditional result exists. Only a fully opaque packed
  record makes it irrelevant. Visible conflicts and missing fields
  must be reported, not compared to a fabricated backdrop.

## Reading the bills

`fieldRef` counts supplied sites, implicit whole-square rows, cells,
cell pairs, clip work, positive fans and sky contributions. The same
projected partition serves both quadratures. `fieldHigh` and
`fieldLow` charge all samples including sky and zero-T regions.
`relativeZ` there compares transmitted mass after 3D partitioning
with the integral of the supplied field.

`fieldCompare` compares every reported whole candidate, then for
reducible candidates compares raw and individually normalized
per-face area and both first moments. Its `relativeZ` compares
the reduced, scale-restored geometric transmission with the projected
reference. The L1 pairs are sums over face IDs (sky included),
first mass then both first coordinates, each maximized across
comparisons. The 1e−8 absolute checks are diagnostics, not an error
budget on conditional light. In particular a tiny Z can amplify
a small absolute mismatch; inspect normalized results as well.
Controls cover an oblique intersection, a 2⁻⁴⁷ no-lane corner and
unequal transmission over equal sky/surface areas with common
scale removed. No device, timing or stock-render parity claim.
