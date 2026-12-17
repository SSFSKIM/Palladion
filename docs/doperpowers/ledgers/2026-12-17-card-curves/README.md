# Independent check of the card crossing without fixed chord counts

The [polygon study](../2026-12-17-card-joint/README.md) moved as much
as twelve codes on refinement. Before ranking estimators, remove that
source of uncertainty. Private [CPU control](curves.cpp) at 55a974fbc,
authored. From a permitted Linux checkout:
`bash docs/doperpowers/ledgers/2026-12-17-card-curves/run.sh`.
This is a numerical reference, not a proposed per-pixel device path.

## Test independent of fixed flattening

Read the same [licensed fixture](../../../../tests/reference/fixtures/F-COVERAGE-GLYPHS-NOTICE.txt),
same isolated glyphs and sliding exposure. Fix horizontal placement
to the 36-chord version's centre for both arms. Changing the outlines'
sampling to find a *new* centre would move the glyph, not just refine
the area. The 12 vs 36 experiment also included such a shift.

Use original cubic controls. Their billboard projection is rational:
apply the camera to each homogeneous control, keep positive W, and
split by de Casteljau **before** dividing. With a convex clip window
(the pixel or its intersection with the foreground hull), integrate
oriented ink area by superposition:

* Start with clipped straight contours joining segment endpoints.
* Add each directed curved cap, the original cubic closed by the
  return chord. No cap for linear edges. A separating window edge
  rejects the cap if all controls lie outside that edge. If all lie
  inside all edges, integrate (x dy − y dx)/2 relative to the first
  endpoint, where the chord contributes zero. For homogeneous
  numerators X,Y and denominator W, subtract the endpoint times W
  before applying (X Y′−Y X′)/(2 W²). Compare four- and six-point
  Gauss–Legendre on every such integral; use six.
* Otherwise split at ½. The signed sum is the two child caps plus
  the clipped oriented triangle (start, midpoint, end). Their closing
  chords cancel the new internal edges. At depth 24 or local error
  charge below 10⁻¹⁰ omit the *remaining* cap and charge that bound.
  The four triangles on triples of projected controls cover their
  convex hull. Absolute winding of a cubic plus closing chord is at
  most four (intersect a generic ray), so four times the sum of their
  absolute areas suffices even if the cap crosses itself.

Take the absolute value **after** summing signed contributions from
all contours. As in the earlier comparison, require simple glyphs with
consistent orientation and unit winding in the ink. No claim for
overlapping contours, general paint or non-convex unions. An arch
x=3t, y=3t(1−t) must give 1.5, .75 and .1875 in whole, half and
two-root cuts. This checks the full integral, vertical and horizontal
crossings and orientation independently of the font.

`bound` is the maximum cumulative omitted cap charge per window,
not a roundoff bound. A joint area can use two windows. `gaussSum`
is the sum of absolute differences between quadrature rules, not a
guarantee of error. The driver also checks excursions beyond physical
area. Treat areas ≤10⁻¹¹ as empty; whole/empty blocker decisions use
10⁻¹². This is a **different** quantity from K6.h's linearized
quadratic integral and snap. Work counters include the reference
visits, not a claim about the cost of a native card.

## Comparison

Arms 0, 1 and 2 use the cubic gross area with, respectively, the
four-point visibility fraction, continuous visibility fraction,
and joint area only on mixed point masks. Arm 3 is the previous
36-chord *joint* estimator with the same placement. All compare to
the projected-cubic joint area over identical shutter times and pixel
windows, with the same linear average then sRGB8 encoding. This test
does not ask an approximate estimator to preserve current ID choices.
