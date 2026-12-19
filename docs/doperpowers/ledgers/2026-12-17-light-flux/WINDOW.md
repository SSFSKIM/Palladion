# Compile a mesh aperture once, move the light inside it

**For fixed receiver hits and blocker poses, store a point-location
index over the whole allowed emitter window, not just the original
lamp and not the histogram of its visible area.** Arbitrary projected
triangles and folds are allowed. A second, more expensive index gives
continuous rectangle integrals from four lookups. Neither requires
a geometry traversal, clipping or sorting on an in-window light edit.
There is no evidence to make the second index the default.

This extends the [layered mesh study](SHEETS.md). The earlier 64-point
replay walked projected edges again on a changed net; its joint
moment replay allowed new opacities but only for the same aperture.
Here both the queried positions and the **support of the source**
may change within a compiled domain. No change to light authoring,
render keys or the unshadowed directional shader.

## The shot domain

For each required world hit p and pose, place a convex chart above
it beyond **all** relevant blockers. Example: the original .88 square
at z=5.4 over the W-3d floor, now a *window* for a smaller moving
source. Apply the original per-draw two-sided count transmission
model. Project and clip signed edges onto the window, classify
faces and get one anchor count per draw as before. A query point
on any ray reaching that window after the blockers has the same
visibility there. Thus an upward directional edit to L maps to

    p.xy + (H−p.z) L.xy/L.z.

A finite source can move on the plane or, for point queries, beyond
the blockers with rays mapped to the chart. Do not count an obstacle
behind a nearer light. Area results below refer to chart measure; a
tilted emitter needs a Jacobian and support transform. Exclude
unresolved tangencies, self hits and clipped near-plane degeneracies,
or evaluate those queries using the canonical direct convention.
Animated blockers may differ arbitrarily **between stored poses**.
The index does not interpolate them. A newly revealed receiver,
changed geometry, an unrepresented pose or outside direction is a
miss. Share identical world hits only with the same blocker poses
and convention; a camera pixel is not a receiver identity.

## Point queries

Use the vertical slabs of [moments.h](moments.h), splitting at all
clipped endpoints and crossings. Sort active nonvertical lines by
height inside each slab. Along y, update the full vector of draw
counts. Store in each interval the **index of its joint count tuple**
and its upper bounding line. A point uses an x predecessor and
a second rank search by line height at x. No BVH, no repeated
prefix sweep over samples. Opacity edits need only one updated
transmission per distinct tuple, multiplying factors in the same
order as direct. For an edited finite net shade each original
sample at its own position, weight it with its own joint lookup
and preserve reduction order. This preserves the intended finite
estimator, not the continuous integral. For exact decisions use
certified orientation/rank predicates including boundary ownership
or decline ambiguous rays. Rounded slope coefficients alone are
not such a predicate.

A single tuple over the window permits a constant record up to
boundary exceptions. The histogram **alone** cannot decide general
queries: swapping left and right half masks keeps all count areas
but inverts a point. Even six moments do not determine all windows:
on eight equal x strips put the openings at indices {0,3,5,6} or
{1,2,4,7}. Cardinality, sum and sum of squares agree (4,14,70),
so all integrated degree-two moments of open and closed regions
agree, yet a lamp contained in strip zero switches completely.

## Continuous window lookup without scanning the cells

Let T be the joint scalar transmission for fixed opacities and
F(x,y) its integral on [0,x]×[0,y]. Inside an x slab the bottom
value T₀ is constant. Across each ordered line h_e(x)=m_e x+b_e
let J_e = T_above − T_below, **not** a raw layer-count jump.
Group coincident lines before taking differences. Then

    ∂F/∂x = T₀ y + Σ J_e (y−h_e(x))₊.

For the terms below the query (h_e < y), define

    Q_e = −J_e (y−m_e x−b_e)²/(2m_e)       if m_e ≠ 0
           J_e x (y−b_e)                   otherwise.

Their x derivatives give the required contributions. Each Q
vanishes on its line. Store the six coefficients of

    P(x,y) = T₀ xy + Σ_{h_e<y} Q_e(x,y)

as a running sum in the existing ordered intervals. This is not
yet F: integration constants from **all preceding** slabs matter.

At a slab boundary X, maintain a piecewise quadratic correction
C(y) so F=P+C. Starting with P_left=0, C_left=0 at x=0, use

    C_right(y) = C_left(y) + P_left(X,y) − P_right(X,y).

Continuity of F proves the recurrence. The bottom change adds
(T₀_left−T₀_right) X y globally. Each entering, exiting or
changed line contributes its old Q minus new Q at X for all y
above its contact height. Unchanged lines cancel. Vertical edges
are handled by the change of slab, not by dividing by their slope.
Clip/update ties together; an interior crossing can change J on
**both** participating lines. Each update is three coefficients
at one height, to be included in a prefix over heights. No need to
intersect every horizontal extension with every other segment.

Sort these heights once. A persistent binary sum tree with one
root per slab gives C(y) by a prefix query. Path-copy only the
updated leaves and ancestors. Alternatively store a dense prefix
table for very few heights. One F evaluation needs the same
two ranks as a point plus one height prefix and polynomial
evaluation. Use inclusion-exclusion of four F values. This exact
real-arithmetic formula integrates scalar visibility; arbitrary
GGX is **not** a constant weight. Avoid subtracting large 1/m
terms at small slopes in finite precision: fall back to direct
local trapezoid clipping when the bracket is ill-conditioned,
and never substitute a biased result on eviction. Changing
opacity invalidates P and C, not the slab geometry or count
tuples. A rectangle edit does not.

**Audit witness.** On the unit square require y<x and y<1−x.
The visible area is 1/4. For x<.5,

    F = xy + (y−x)₊²/2 − y²/2.

For x>.5,

    F = xy − (y+x−1)₊²/2 − y²/2 + (y−.5)₊².

The final term is the slope change at the apex. The edited box
[.25,.75]² contains 1/16 visible area; omitting that correction
returns zero. On [0,1]×[0,.5] joint mean is 1/2; separate
means would predict (3/4)². No previous light result can repair
either error by a scalar exposure change.

## Construction and controls

For n signed segments and k transverse pair contacts the archive's
simple builder tests x-overlapping pairs (up to n(n−1)/2), sorts
events and orders active lines per slab. Storage is proportional
to **active interval copies**, not just edges. The additional
tree has O((n+k) log(n+k+2)) records after grouping each contact
height, assuming constant changes per endpoint/crossing, including
bottom events. Recomputing active slab prefixes costs one small
polynomial addition per line per slab. The dense alternative
costs slabs × distinct heights. No such table was measured in
the archived run.

* **Archived observations**, [1f1f49799](weighted.txt), 6,144
  site-poses, four poses, one .88 window: mean 9.64 edges, .23
  crossings, 10.95 slabs, 25.76 cells and 180.38 comparisons;
  p99 56 slabs, 182 cells, 1,376 comparisons. Max 63 slabs,
  59 edges, 125 raw events. 11,481 joint tuples across sites,
  2,971 singleton histograms. Those are slab discovery numbers,
  not measurements of exact predicates: the archive skipped
  1e−13 slivers. A larger support must be rediscovered.
* **Modeled footprint** at those rounded means. Two doubles for
  a boundary and an aligned tuple reference (24 B/cell), 16 B
  per slab and eight 32-bit counts per tuple give about 5.24 MB
  for point replay, before site directory and exact-predicate
  backing. Add about 7.60 MB for six doubles per cell. As a
  sizing example with one grouped correction per raw event,
  21.92 events/site × 8 path records × 32 B (three doubles
  and two child indices) plus 8 B/height gives about 35.55 MB
  more. Eight records cover up to 128 distinct knots including
  the root path. Not a hard bound for other profiles. Compare
  .918 MB archived for fixed-aperture tuples and moments, plus
  3.315 MB of expanded edge diagnostics. Singleton records and
  dense short tables deserve a separate price before adopting
  the tree. No benefit from persisting a tree for one uniform cell.
* **Cold cost and stronger rivals.** [Paired topology](mates.txt)
  took 3,038,830 initial bucket steps and 95,951 boundary-map
  comparisons, 11.79 MB links. [Floor anchor](raster.txt)
  additionally needed 197,068 dynamic sign evaluations and
  14,778 projected edges; also charge per-pose face tests,
  projection and receiver binning in that file. On two 64-point
  nets the archived bundled fresh BVH used 26.86M boxes and
  94.40M stratum tests. But retaining **signed profiles** took
  only .654 MB logical and both nets together needed 333,648
  stratum tests plus prefix and transmission work over 3.34M
  per-draw slots. Don't compare only to 110M individual-ray
  boxes. A 64-point net at all sites is 393,216 point lookups,
  each potentially two searches (up to six comparisons each
  at these sizes) plus loads and arithmetic. For a single
  direction it is 6,144. For a box, even a fresh scan of the
  stored 25.76 mean trapezoids clipped to the rectangle may
  beat four three-rank queries and a larger index. No timing
  or exact break-even inferred.
* **Complex failure.** Arrange two families of n/2 slanted
  projected edges crossing one another with distinct contact
  abscissae, all active across the window. Alternating partial
  transmissions keep the crossings relevant. At n=256 there
  can be 16,384 crossings and 16,385 slabs × 257 intervals:
  over 4.2M copies, >300 MB at 72 B each **for one hit**.
  Tiny perturbations avoid coincident event x. Do not build
  to exhaustion. Cap discovered events and total active
  copies, and decline to the direct signed path for points or
  bounded local integration for area. Truncation is not a shadow.

**Decision.** Promote the point index as a comparison for repeated
sparse direction edits on a frozen shot with reusable hits; keep
the compact signed path as the strong baseline for dense nets.
The area index is an oracle for many arbitrary subwindows, not
a general cache recommendation. Its construction and memory
can dominate even a highly animated shot when each hit sees few
edits. Nothing here eliminates primary visibility, hit discovery,
shading or film, and no task requires enabling a new light type.
