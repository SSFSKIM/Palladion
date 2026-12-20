# Both adjacent peaks are packet refusals forced by a real wave

**Keep the swept guard. Refine its negative packets, not its positive
ones.** Both squares were discovered in both frames. A different
part of each f52 packet actually intersects the translucent wave.
Dropping the bound, accepting the whole tile from clean rays, adding
more lights to admitted sites, or extending discovery to neighbours
does not address that failure.

## Joint CPU receipt

Advisor :344 reports PASS on eng1, `469cdf7dbabf72e3a518209e0503c8795775ed79`,
`docs/doperpowers/ledgers/2026-12-20-edge-time/joint.cpp`.
The [packet and verification header](joint.h) and [gate](sweep.h)
are identical to the supplied blobs. Counts:
`4bdc80606a9726eb2e33c1d5e24eb3b1bc9dfa9e:docs/doperpowers/ledgers/2026-12-20-packet-time.counts`.
Analysis below uses those counts, the original geometry and
[earlier exclusion controls](RESULT.md), no rerun or new poses.

| Three frames | 320 | 1920 |
|---|---:|---:|
| Active / newly eligible | 795 / 467 | 19,376 / 10,315 |
| Scalar-cleared adjacent-only pixel-frames | 412 | 15,133 |
| Adjacent pairs scored / attempted | 738 / 738 | 20,585 / 20,615 |
| Independent projection site-poses | 241,400 | 6,901,800 |
| Projection boxes / overlapping leaves | 46,230 / 0 | 59,944 / 0 |
| Extra projection index peak B | 236,156 | 8,417,796 |
| Active fixed → lit RMS (continuous codes) | 1.87694 → .06629 | 1.41497 → .04546 |
| Active lit peak / pixels over one rounded code | .21784 / 0 | .20585 / 0 |
| Active lit worse than one / largest loss | 271 / .12578 | 4,235 / .11229 |
| Lit jump RMS / peak on scored pairs | .38873 / 7.34559 | .05816 / 1.51731 |

All six independent projection checks account for 198,276,800
competitor faces apiece across the 8+192 cameras. This is subtree
accounting, **not** that many direct triangle tests. The checks
include neighbours but not the 30 unsupported pairs at 1920. Charge
these as reference work. The decision cost is the packet bill, plus
discovery, boundary integration, lights and fallback. In this joint
driver a set of admitted pixels costs extra (peak payload before set
node overhead 10,776 / 164,320 B, not the earlier byte mask). Shade
counts before shared dark: 1,395+5 / 26,117+215. Full-frame overhead,
unchanged fallback pixels and opening picks have not been priced by
these code errors.

The [two-event prediction](RESULT.md#the-54225-code-witness-has-two-different-events)
at 1920 f52 (678,1011) holds: R15 top/floor .03883271/0, M192
.02131392/.00280749, sweep .02144339/.00278387. All **81** unlit
refusals at 1920 involved floor, not top (76 on old support). This
site was the worst. Reverting both terms gave 5.42250 peak; rescuing
the pre-tail correction gave .83474; shading the new floor gave .06576.
The remaining adjacent peaks have a different cause.

## Why the earlier frame must be active

Each adjacent pair contains at least one selected site. Two selected
sites cannot jump by more than twice the active peak, by the triangle
inequality on signed errors. At 320 the jump peaks at (151,133)
between f51 and f52, at 1920 at (922,785) on that pair. Each far
exceeds this limit. So one end was left at the original fixed value.

Use the world-plane equations in [RESULT.md](RESULT.md) with x and y
now **absolute** raster coordinates, v=y−height/2, f scaled with
width, M=Ld(x−width/2), θ=(35+1.5 frame+.75u)°. Evaluate
P=D(X+e) on the top plane at the square's upper-left and lower-right
corners. Rounded values (native resolution units):

| Square | f51 pose | P00 / P11 | f52 pose | P00 / P11 |
|---|---:|---:|---:|---:|
| 320 (151,133) | opening | +24 / −21 | opening | +9 / −38 |
| 1920 (922,785) | j7 | +44 / −2 | opening | +8 / −39 |

In each case the top-plane Y lies strictly between 0 and 3. This
sign change means the visible −X/top crease cuts the square. Discovery
processes that crease independently of the outer contour.

Two **other** sites locate the decision in time. The recorded active
f51 worst loss vs one at 320 (151,134) shares tile (18,16) with
(151,133). The recorded active f51 worst lit site at 1920 (924,785)
shares (115,98) with (922,785). The implementation accepts all
discovered cells in each admitted packet. Thus both f51 sites were
admitted. Both f52 sites were refused but passed the individual
check, or the pair could not have been scored. The magnitude of the
unchanged f52 error is at least **7.1277 / 1.3114** codes even
subtracting the largest possible active error. The oracle using
M192 masses for the active member still peaks at these same pairs
(7.16604 / 1.51641). This is a switch of estimator at the packet
edge, not a deficit of virtual light on the admitted side.

## Why both f52 hulls must refuse

Use 1920 coordinates from here, multiplying the preview positions by
six. In each case the hull is the smallest axis-aligned rectangle
containing the discovered squares in the aligned tile, not necessarily
the entire tile.

* At 320 the discovered cell (151,130) itself contains the first ray
  below. On its right edge x=912, at j7, D(X−e) on the top plane is
  above +130 at y=780 and below −14 at y=786. The +X outer edge
  crosses the cell by continuity.
* At 1920, opening P at x=923 changes from >8 at y=784 to <−13 at
  y=785. On the floor plane D(X+e) at x=927 changes from >20 at
  y=787 to <−1 at y=788. Thus the same tile contains cuts in
  (923,784) and (927,787); its rectangular hull includes the second
  ray below, even though the ray need not be in any cut cell.
  The box faces here are away from both ends, 0<Y<3.

For a ray at j7, θ=113.7°, set c=cos θ, s=sin θ, U=7.5f−2v,
J=d(x−960), B=Us−Jc. At world Y=q, directly intersecting that plane
gives

    z(q) = 3.2 − (7.5s−q)D/B
    X(q) = [qUc + J(qs−7.5)] / B.

With −.40196<c<−.40193 and .91565<s<.91568, substitution gives
these conservative intervals:

| Raster ray (x,y) | z(3) | z(3−12/512) |
|---|---:|---:|
| (911.9,780.1) | 1.278–1.280 | 1.266–1.269 |
| (927.9,784.1) | 1.275–1.276 | 1.263–1.265 |

These are **geometry witnesses**, not extra shading samples. Both
segments and the bracketing grid vertices at the two Y rows have
−1.25<X<−1.10. The actual draw 6 height field is
1.2+.35 sin(1.5X)cos(1.5Y), regular pitch 6/512. At Y=3 every
vertex is below 1.2738. At Y=3−12/512 the bracketing vertices exceed
1.280 (sin <−.95 and cos <−.244). Both inequalities survive float
storage and linear interpolation on each row. The mesh is continuous
between those rows. Hence there is an actual triangle crossing in
each packet, nearer than the bar, irrespective of BVH tightness.
A tighter *whole-hull* bound cannot fix either peak. See also
`0d698f311:docs/doperpowers/ledgers/2026-12-20-edge-time/NEIGHBORS.md`
for tighter inactive error bounds and independent exposure geometry.

## Scalable boundary

First keep the fast packet pass. Of 50 / 581 queries only **10 / 58**
reached an ambiguous leaf. Recheck the 141 / 961 declined sites
individually, not the whole union. Containment and the earlier
independent comparison imply exactly 50 / 116 additional clear sites,
including both witnesses. No claim for their new colour without
integrating them. This still leaves 91 / 845 scalar refusals and no
right to shade through real competitors.

The exact additional scalar visit count is not in the receipt. A
loose upper bound is 18,144 / 310,607 boxes, *before* any reuse:
subtract at least 11 root visits per packet-admitted scalar success
from the full scalar bill, and at least two more for each such success
beyond the total root-only successes (82 / 2,466). Do not report this
as a measured fast path. The scalar neighbour audits check a different
population and are not its price.

For a scalable refinement, carry an 8×8 live mask on the failed
packet's BVH traversal. Each side test is monotone in one row or
column index because depth stays positive; intersect the incoming
bits with the rectangle that survives the four tests at this node.
Only bits that reach an ambiguous leaf are refused. A site that passed
one ancestor side cannot return in a descendant: supports shrink,
and the motion allowance is constant within a draw. In scalar DFS
order, retiring failed bits before the next sibling yields the same
decision per site as independent scalar traversal. This shares tree
reads, not necessarily plane evaluations. The next decision is
whether this saves work over simply testing the few refused sites;
neither addresses changing topology, uncertainty in motion bounds,
or intersections requiring joint layer integration.
