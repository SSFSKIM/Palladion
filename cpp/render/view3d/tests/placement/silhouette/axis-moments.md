# Conditional moments of the green top

**The R15 region areas and first moments are sufficient for a close
affine-light control at this pixel.** At 320 f51 (109,174), condition
on the visible +Z face of draw 3. Use [the square derivation](axis-square.md)
for geometry, other-occluder exclusion and floor bounds. The joint
light analysis at `1d21a12c2:docs/doperpowers/ledgers/2026-12-20-temporal-light/AXIS-SQUARE.md`
already separates the true square (green <155.40) from the four-ray
temporal reference (156.88013). These tighter bounds target the
correction, not another sample-rate comparison.

| Geometric quantity | Continuous square × shutter | Square × R15 |
|---|---:|---:|
| Top fraction | .524718–.524826 | .52465432 |
| Conditional mean local x | .44499–.44530 | .44529848 |
| Conditional mean local y | .37254–.37309 | .37295948 |
| Conditional mean exposure u | .33895–.33949 | .33745977 |
| Conditional variance x | <.07878 | .07849349 |
| Conditional variance y | <.05843 | .05783432 |
| Conditional variance u | <.05136 | .05255215 |

R15 here integrates the spatial regions, **not** just its observed
lane hits. It uses exactly the eight shutter times. If a light term
on the top is affine in local x,y,u, its conditional mean is its
value at this centroid. The geometric discrepancy in using R15 is
<.000172 in mass and <(.00031,.00042,.00204) in mean coordinates.
These numbers do not bound a nonlinear shade or film by themselves.
Variances allow a second-order remainder using Cauchy–Schwarz for
mixed terms. No new scene queries or renderer run.

## Section integrals

At x,u, let p,m,q denote the y roots of P,M,Q respectively from
[the previous formulas](axis-square.md). At fixed u, these are
straight lines in x: (A−Bx)/C for each form. The top slice runs
from L=max(0,m) to U=max(0,min(1,p,q)). When m>0 the slit cut
from the top of the screen is separate from the end cut: m<.17
and q>.73. Also m<p wherever m>0, since P=M+2eD.

For each u split x∈[0,1] at interior solutions of p=0, p=1,
p=q, q=1 and m=0. On each interval [a,b], let h=(b−a)/2.
With T=U−L integrate the seven entries

    T, xT, (U²−L²)/2, uT, x²T, (U³−L³)/3, u²T.

Take h times the sum of values at a+h±h/√3. This integrates
each cubic or lower polynomial exactly. The arithmetic for the
continuous reference uses 128 temporal midpoints (j+.5)/128 on
these section formulas; the error bound below is independent of
agreement between sampling rates. For the other column use u=2j/15
and weights (1,2,…,2)/15 instead. Before dividing by the first
entry, the two sums are, in order:

    128  .52477211018 .23359890232 .19564394064 .17801249627
                      .14518484498 .10330083449 .08703001321
    R15  .52465431944 .23362777140 .19567480412 .17704972855
                      .14521604242 .10332179864 .08731887526

The mass formula agrees with the independent positive-part
expression in the square derivation to <1e−14 at those nodes.
Use unrounded camera parameters, not the displayed coefficients.

## Why clipping events do not invalidate the time bound

Fix x. On the parts where a root is active, 0≤y≤1. From the
corner bounds in the square derivation:

- For P and M, .0194<−∂y<.0214, .03885<−∂u<.03964,
  |∂yu|≤.00079 and |∂uu|<.000010. For example the mixed
  derivative is the difference of ∂u at y=1 and y=0 because
  the forms are affine in y. The second derivative of DX is
  −Θ²DX with |DX|<.058.
- For Q, ∂y>.0311, |∂u|<.00076, |∂yu|<.00152 and
  |∂uu|<.00052. Here ∂u=ΘDX. For a root r of any form G,
  r′=−Gᵤ/Gᵧ and r″=−(Gᵤᵤ+2Gᵧᵤr′)/Gᵧ. Hence p′ and m′
  are negative with magnitude <2.05, |q′|<.025 and all three
  second derivatives have magnitude <.2 on their active pieces.

While U is positive, a switch of the active minimum can only
jump its derivative **down**. The total upward variation is at
most .2 from integrating the smooth curvature. Therefore the
variation of U′ there is ≤2×.2+2.075 by the slope range. Once
p reaches zero it remains nonpositive (P(x,0,u) decreases),
and q stays positive. This last cut adds ≤2.05. Similarly L
has just one possible switch to zero. Thus

    Var(U′)≤4.525,  Var(L′)≤2.25,  Var(T′)<7.

These are total variations, not statistical variances. For
(U²−L²)/2 the extra integrated derivative variation is at most
2×2.05² by the product rule; for (U³−L³)/3 at most 4×2.05².
For uT and u²T the corresponding extras are at most 2×4.10
and 4×4.10+2. The bounds apply also after integration in x.
In the order of the seven entries above the derivative variations
are therefore bounded by (7,7,16,16,7,24,26).

For a continuous piecewise smooth function with derivative of
variation V, composite midpoint error is ≤V/(8N²). A unit slope
jump at any point produces a hinge whose error on its sole cut
interval is at most 1/(8N²); integrate against the signed changes
in slope. Thus even a switch inside an interval is charged.
Apply those seven radii at N=128, allowing another 1e−9 for
arithmetic, divide nonnegative moment intervals by the mass
interval, then subtract the squared lower mean from the upper
second moment for each variance bound. This is an analytic bound
for the ideal probe model, not machine-verified interval arithmetic.
