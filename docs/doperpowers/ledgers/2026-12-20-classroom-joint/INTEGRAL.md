# Owner moments from transmission discontinuities

[Private consumer](integral.h), `292fe3519`, over the `a086f1a29`
interface. Input: a list of directed weighted edges and the charged
3D solver's disjoint visible pieces with face IDs. No source Screen
cells, reference visibility, packed colours, point taps or target
identity. The test uses NovaZeeke's Japanese Classroom via Benedikt
Bitterli (CC BY 3.0); retain the geometry adaptation notice at
`01fd2283d:perf/c11/library/classroom/LICENSE.txt`.

## Why a signed triangle works

For a CCW region, coning each directed edge to the origin gives
its indicator as the sum of signed triangle indicators, up to
boundaries of area zero. One way to see this is to sum winding
numbers: the origin spokes cancel in opposite directions. Weight
each region by its transmission. Every common directed wall then
carries just T(left) − T(right); outer walls are against zero.
Reversing a wall **and** negating its weight changes nothing. A
clockwise hole with nonzero transmission outside and zero inside
can have a positive weight: orientation supplies the minus sign.

Intersect each fan with a visible polygon. The same identity holds
after multiplying by its indicator and integrating 1, x or y.
For edge (a,b,w), clip to the CCW triangle of (0,a,b), using
w × sign(cross(a,b)) as the scalar. Radial edges have zero area.
If the visible polygon is the pixel itself, take the triangle's
moments directly. This shortcut requires the four exact pixel
corners and the promised positive convex order. It saves clipping;
it does not let shading ignore the shifted visible centroid.

Accumulate twice-area and six-times-firsts before dividing, joining
disconnected pieces with the same face including sky (−1). For
each positive mass m, shade that face at first/m; do **not** query
ownership there. Divide by the sum of masses including sky, never
by one minus packed alpha. The consumer returns unnormalized
moments; a global positive T multiplier cancels in the resolve.
This identity concerns geometry; a centroid remains a lighting
approximation. The [projected full-field reference](FIELDREF.md)
charges a different subdivision and two quadratures.

## Cancellation and price

Large opposing terms can leave very little light. The far-corner
control in `45847d98c` leaves 2⁻⁴⁷ pixel area; a small *absolute*
residual can still give a wrong normalized centroid. Clip in long
double, interpolate crossings from the nearer endpoint and retry
a piece in binary128 on a suspect radial determinant, nonphysical
firsts or twice-mass ≤ 1e−6 times the sum of absolute nonradial
weights. This last test is a work selector, **not** a deletion
threshold or numerical bound. Aggregate pieces per face in wide
precision too. A retry uses only the original candidate inputs.

All strictly positive represented masses must survive conversion.
A nonpositive mass cannot describe a physical contribution; account
its absolute residual and firsts before omitting it. Bound firsts
of positive owners to [0,m] in each coordinate. Charge the absolute
adjustment and fail when combined repair reaches 1e−12 of positive
site mass. These checks cannot certify the absence of cancellation;
compare normalized owner moments independently. A positive result
is mandatory on the requested sites. A zero-transmission field
is not a request for a fabricated backdrop.

`fanIntegral` counts candidate inputs once; pair, plane, vertex
test, crossing, and triangle work includes repeated computation.
`widePairs` is the retry subset of `pairs`. `maxScaleRatio` is
the largest observed absolute-weight sum divided by positive
twice-mass on an attempt, not an error estimate. `scratchBytes`
is the peak capacity of the two local clip buffers only; it
excludes input/output storage, face maps, and allocator overhead.
The binary128 retry uses compiler arithmetic on the engineering
CPU and has no implied portable device cost. This is not a speed
claim or a prescribed fallback policy for native rendering.

## Direct source handoff price

`5ee3e016c`, receipt
`15fdb32cc:docs/doperpowers/ledgers/2026-12-20-classroom-joint/direct.counts`.
Both direct pairs PASS after the world-axis depth tie correction.
Count **fanIntegral** and **directPaid** only. The separately
staged [sector replay](SECTOR.md) in that file measures a different
arithmetic path on the old hard subset.

| Across two pairs | Guarded | All visible boundaries |
|---|---:|---:|
| Integrated steps | 937 | 5,414 |
| Edges copied | 2,512 | 14,659 |
| Visible pieces / unit squares | 3,069 / 17 | 7,546 / 4,494 |
| Edge-piece attempts incl retries | 10,921 | 23,068 |
| Clip side tests / intersections | 116,788 / 19,736 | 116,788 / 19,736 |
| Moment triangles | 14,045 | 26,192 |
| Wide pieces / wide edge-piece attempts | 1,044 / 2,658 | 1,044 / 2,658 |
| Output owners on integrated steps | 2,379 | 6,856 |

These are alternatives, not additive. Guarded skips only conservative
single-owner proofs. It saves 4,477 square solves and their edge
copies, **not one mixed clip**. Both arms still call the light
estimator 514,605 times including sky; the single-owner difference
is where the view is sampled. Each arm recorded 38 negative signed
residues and three first-coordinate repairs, maximum relative
adjustment below 2.26e−32. The visible field size is not the number
of real geometric crossings.

Whole-area base jumps disagreed after rounding on 43 of 32,400
sampled site transitions; guarded and all had none. Continuous peak
base error was 4.808, .002475 and .000042 codes respectively. These
are two matched, phase-aligned pairs with fixed midpoint timing,
not a temporal convergence result or a measured edit reuse rate.
