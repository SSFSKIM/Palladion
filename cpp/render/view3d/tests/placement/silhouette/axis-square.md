# Four rays on one bar, four regions in the pixel

**Integrating the four rays for longer cannot recover this face mix.**
Take the actual W-3d green axis at f51, 320×180, pixel (109,174).
All four points hit draw 3 throughout. But the pixel square sees
the top, side, end **and floor**. At the existing R15 times, measuring
area instead of four points brings top occupancy to within .0113
of the continuous square-shutter integral. Exact continuous time
on the four points still misses by at least .0479.

| Measure | +Z top | +Y end | Floor |
|---|---:|---:|---:|
| R15, four points | .6 | 0 | 0 |
| Continuous, four points | .583867 | 0 | 0 |
| R15, pixel square | .524654 | .064351 | .000803 |
| Continuous, pixel square | .5159–.5359 | .0572–.0676 | .000325–.000368 |

The rest hits the −X side. These are geometric fractions, not code
values. The end, though unobserved, has the same ambient-only shade
as the side with this light. The distinction that matters most for
lighting here is **top versus not top**. A draw-only mask could be
within .00037 and still miss that change. No claim of identical
shading across the top, nor of a measured film result.

The four-point control and its 1.17190-code R15 error against a
24,576-time reference are in
`5e351b53b:docs/doperpowers/ledgers/2026-12-20-temporal-light/{AXIS.md,MIXED-RESULT.md}`.
That study's <.06-code bound after correcting the four edge times
is for the same four rays. Below is separate arithmetic on the
same geometry, not another render. Use the [probe camera](README.md)
and `perf/tools/w3d/src/w3d.cpp` lines 163–179, 241–294 and 357–386.
Mesh only, no overlay, text or hardware snapping.

## Classification without temporal samples

Let x,y,u be in [0,1], local pixel coordinates and exposure position.
Put H=float(.04), e=float(.02), θ=(111.5+.75u) degrees, Θ=π/240,
E=7.5(cos θ,sin θ), f=90/tan(float(40π/180)/2), d=√60.25,
a=7.5/d, b=2/d. To intersect horizontal plane z:

    v=(84+y)/f,   λ=(3.2−z)/(b+a v)
    R=7.5−λ(a−b v),   T=λ(x−51)/f
    (X,Y) = rotate(θ)(R,T).

Use X,Y for the top plane H and X₀,Y₀ for the floor. The ray
moves towards increasing world X and decreasing world Y, with
2.917<Y₀<2.959. If Y>3, intersecting the end plane gives

    Xend−s = (E.y−3)/(E.y−Y) [X−s + kₛ(Y−3)],
    kₛ=−(E.x−s)/(E.y−3).

Here Xend<e (bound below). So the end is seen iff Y>3 and
Xend≥−e. The top is seen iff Y≤3 and −e≤X≤e. The two disjoint
misses X>e and X₀<−e reach the floor. Otherwise the ray enters
through the −X side. Ignore zero-measure ties.

No other mesh invalidates this split. From the eye to z=0 all
rays have world Y>2.917. Apart from the floor and this bar, only
the wave reaches that far in Y (the orbiting sphere reaches at
most 2.901; the other draw bounds are smaller). The wave has
Y≤3 and z≥.849. By Y=3 the rays are below z=.07 since E.y>6.94
and z there is 3.2(3−Y₀)/(E.y−Y₀). All floor points are in
the floor mesh.

## Continuous bounds by affine volumes

Multiply by D=1+7.5y/(2f+7.5×84), so at fixed time these tests
are affine in x,y. Opening coefficients below show A−Bx−Cy.
Use the equations above for unrounded arithmetic.

| Form | A | B | C |
|---|---:|---:|---:|
| P = D(X+e) | .043167668 | .020293937 | .020258827 |
| M = D(X−e) | .003167669 | .020293937 | .020525601 |
| F = D(X₀+e) | .078255349 | .020550822 | .020284900 |
| Q = D(Y−3) | −.023643681 | .007993994 | −.031760576 |

P and M decrease with u at speed ΘDY between .03885 and .03964;
F decreases at speed ΘDY₀ between .03819 and .03899. For Q the
change from opening is in [−.000490,.000115]. To reproduce these
enclosures evaluate each corner at open and close: the Q changes
are .00004859, −.00021670, −.00022310 and −.00048805 to rounding.
DY and DY₀ are concave in u; the excess over their endpoint chords
is at most Θ²×3.03/8 < .000065 by rotation (D hypot(R,T)≤3.03).
Extrema in x,y need only the corners. For Q>0, kₑ<.726 and
M+.726Q<0 even using the upper envelopes at every corner, proving
the end cannot escape on the +X side.

For each bound replace P,M,F by their opening forms minus speed×u.
The fraction of the unit cube with A−Bx−Cy−su≥0 is

    G(A,B,C,s) = [W(A)−W(A−s)]/(6BCs)
    W(r) = r₊³ − (r−B)₊³ − (r−C)₊³ + (r−B−C)₊³.

This follows by three successive ramp integrations. The floor
fraction is G(M)+1−G(F): opening loss .0003208–.0003274,
closing loss .0000047–.0000398. The two limits for G(P) are
.5770305 and .5883824 to rounding.

For the end and for the portion of P≥0 past the end, use
Q*=Q(open)+δ=−h−gx+ty. Integrate over y≥l+mx, where
l=h/t, m=g/t and 0≤x≤min(1,(1−l)/m). On this trapezoid or
triangle, the needed shutter length is the affine function

    [P(open)+k Q*] / speed.

No clamp is needed there: both endpoint bounds lie in [0,1].
For a lower bound take (δ,k,speed)=(−.000490,.685,.03964);
for an upper take (.000115,.716,.03885). These bound the cap
test because .685<k₋ₑ<.716 and Q≥0 there. For the P≥0 portion
alone set k=0. Direct integration in y then x gives respectively
.0572714–.0675174 and .0522388–.0607689. Thus the top fraction
is G(P) minus that second portion and G(M), giving the table.
This bound needs no assumption about a dense reference converging.

## Same eight poses

At each u=2j/15, form P,M,Q at that time instead. For A−Bx−Cy
with B,C positive its nonnegative area is

    J(r,b,z) = [r₊²−(r−bz)₊²]/(2b)
    S(A,B,C) = [J(A,B,1)−J(A−C,B,1)]/C.

For the intersection P≥0, Q>0 take l,m from the current Q without
padding, z=min(1,(1−l)/m), A,B,C from P. Subtract
J(A/C−l,B/C+m,z)−J(A/C−1,B/C,z) from S(P)−S(M).
The resulting top fractions in time order are

    .85823819  .86415631  .81144785  .70586906
    .54816705  .35003388  .17124859  .05486555

Weighting by (1,2,…,2)/15 gives .52465432. For the end, write
P+k₋ₑQ≥0 as y≥v+wx. Integrate
1−l−mx − (v−l+(w−m)x)₊ + (v−1+wx)₊ over x from 0 to z.
The weighted result is .06435104. Only the opening sees the
floor, area .01204446. The [local boundary method](boundary.md)
would need the **interior face boundaries**, not just the silhouette
of the whole bar, to reproduce this split. Even perfect spatial
integration at those times misses the closing floor wedge.
