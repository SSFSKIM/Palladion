# A missed tail and a transmitting foreground are distinct failures

**The clear peak needs temporal support. The original wave refusal
needs spatial integration in depth order.** Neither is evidence
that the sphere's silhouette must keep a primitive ID. These are
bounds on the existing [census](RESULT.md), not new poses or RGB
runs. Use the [camera and mesh](../../../../perf/tools/w3d/src/w3d.cpp)
and u in [0,1] over the half-frame shutter. Write d=√60.25,
F=90/tan(float(40π/180)/2), κ=π/240. The narrowed sphere contains
the ball of radius .29966 and lies in radius .300001 by the
angular variance bound in
`bd631bd94:cpp/render/view3d/tests/placement/silhouette/README.md`.

## f32 (202,136): missed even by four rays at continuous times

The f31 endpoint is pure floor. At f32 both fixed rays and the
area on the eight sampled squares give zero sphere. Yet M192
returns .001836231859 and the red jump error is 2.727659.
Both ends passed exclusion; neither received a correction.

In right/down/forward camera coordinates write

    a = (13 + .75u)°, b = (192 + 3u)°,
    X = 2.6 sin a, h = 7.5 − 2.6 cos a, v = 2.3 − .3 sin b,
    Y = (7.5v − 2h)/d, Z = (7.5h + 2v)/d.

Distance from the centre to the left-wall plane at raster x is
D=(qZ−X)/√(1+q²), q=(x−160)/F. On the square D increases with x
and decreases with time. Indeed D_x=(Z+qX)/(F(1+q²)^(3/2))>.021;
X′=κ·2.6 cos a, Z′=κ(7.5X−2.4 cos b)/d, giving −D_u>.0304.
At x=202, D is .3002500 at 14/15 and .2982078 at close. Thus
**no boundary could enter before the last sample**. Even the
leftmost actual lane x=202.125 has D>.30088 at close. Moving
the clock alone on those lanes cannot expose the ball.

This is a positive exposure, not just a possible grazing hit.
At axial depth 5.37 on x=202 at close, distance to the centre
is below .2987 at both y=136 and 137, hence throughout the
interval by convexity. Use the ray point
5.37·(q,(y−90)/F,1). Centre speed is ≤κ·√(2.6²+1.2²)<.0375.
With ξ=x−202, τ=1−u, the inner ball covers at least the triangle

    .02173 ξ + .0375 τ < .29966 − .2987,

since 5.37/F<.02173. The outer ball permits at most the triangle

    .021 ξ + .0304 τ < .300001 − .29820.

Integrating over the entire y span gives continuous shutter
mass between .000565 and .002541. The M192 estimate lies inside.
There is no need to transfer a particular edge across samples to
detect this failure: the known path already identifies the tail.

## f31 (190,122): one front wave on the whole pixel-shutter

Earlier evidence proved one lane had a wave before the sphere.
For this site alone the order can be strengthened **across the
square and shutter**, without assuming that a first hit on a
lane applies to its neighbours. Let θ=(81.5+.75u)°, c=cos θ,
s=sin θ, J=d(x−160), U=7.5F−2(y−90), D=2F+7.5(y−90),
A=Uc+Js, B=Us−Jc. Along a ray at world Y=t,

    X(t) = (tA−7.5J)/B,  z(t) = 3.2−(7.5s−t)D/B.

B is positive. Bounds from the eight corner/endpoint evaluations:

| t | X(t) | z(t) |
|---|---|---|
| 3 | −.211 to −.150 | 1.308 to 1.333 |
| 2.70 | −.294 to −.235 | 1.180 to 1.207 |

At fixed angle the forms are linear fractional in raster x,y.
For either t the numerator of X is negative and >−600, B>1700,
0<A/B<.30. Hence ∂θ X=−t−XA/B<0 and ∂θ z=−DX/B>0. The bounds
extend between endpoints. Along the ray .270<dX/dt<.291,
.421<dz/dt<.429 from the same ratios A/B,D/B.

Over 2.27≤t≤3, X is between −.43 and −.15. Include an extra
6/512 grid spacing in each direction up to the edge of the mesh.
The wave 1.2+.35 sin(1.5X) cos(1.5Y) decreases in both arguments
on that rectangle. Each generator triangle has slopes given by
its horizontal and vertical grid edges, so the interpolant also
decreases (margins exceed float rounding). At Y=3 the wave is
below 1.23; at Y=2.70 it is above 1.26. Thus the ray crosses
exactly once between those planes, entering from above, and
stays below the wave to Y=2.27.

Every sphere point has Y>2.27 and z<1.169. The crossing height
exceeds 1.2, so it precedes every sphere hit. No other surface
can precede such a hit: the green axis lies below z=.041;
the torus, bowl, saddle, static sphere, band, panes and remaining
axes have Y<2.27 (even the rotating saddle has Y≤1.601√2).
This is a **front** certificate. A ray missing the sphere can
still see a different background through that wave. Neither a
second intersection further back on an uncovered ray nor a change
of background class has been excluded.

## What the existing numbers determine

The isolated occupancy receipt
`bd631bd94:cpp/render/view3d/tests/placement/silhouette/results.txt`
at f31 (190,122) gives .5 for both R15 and M192 on four lanes,
.3161982547 R15 area, .3166119131 M192 area. The census reproduces
the R15 cut and the opening negative. For ordinary source-over,
a single wave multiplies the sphere's **red emission term** by
T=1−float(.45). The difference in 6T times coverage relative to
M192 area is +.605181 scene units for either fixed-lane schedule
versus −.001365 for R15 area. This is a linear component of the
signal, **not** an estimate of final red error. It assumes one
physical surface contribution at shared edges. Projected edge
ties have zero area; discrete stack ties still need the renderer's
actual convention.

A discriminating mixed test would retain the wave's own varying
light and the ordered background on the uncovered complement,
and report both fixed and corrected light against the **same
mixed stack** at R15 before judging the remaining shutter error
against M192. A first-hit label does not supply that complement.
Do not extrapolate this constant prefix to other pixels, partial
wave coverage or the f30 intersection.
