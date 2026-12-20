# Why the two largest remaining changes are not missed cuts

**Both pixels were discovered at both frames.** Both lost the
correction at f52 because the packet, not the individual pixel,
failed exclusion. Each passed the single-pixel neighbour check and
kept the original fixed shading. This distinction changes the next
experiment: refine ambiguous packets before changing the exposure
or spending more shades on the admitted pixels.

Evidence is [the joint control](JOINT.md) at 469cdf7db and the
existing `4bdc80606:docs/doperpowers/ledgers/2026-12-20-packet-time.counts`.
No new scene or reference poses. Adjacent coordinates are at the
**later** frame. Both reported peaks are transitions 51→52.

## What can be inferred from the report

| Pixel | f51 lit peak bound | f52 lit peak bound | Observed lit jump | Observed anchor192 jump |
|---|---:|---:|---:|---:|
| 320 (151,133) | .217844 | .207586 | 7.345587 | 7.166038 |
| 1920 (922,785) | .205849 | .194611 | 1.517310 | 1.516412 |

If both ends were active the jump could not exceed the sum of
the two upper bounds, component by component. Neither end active
would not enter the comparison. Exactly one was active. To recover
which, use the same-tile observation from the pre-depth study:
(151,134) is the recorded 320 f51 worst lit loss versus one;
(924,785) is the recorded 1920 f51 worst lit error. Both are
active. The suspect pixels are in their respective aligned 8×8
tiles. Their mixed areas below force discovery, and the packet
decision is shared for all discovered sites in each tile. Thus
**f51 active, f52 declined**, not an absent contour. An invalid
area on an accepted packet would have aborted. Both pairs scored,
so the separate scalar f52 check passed. That check cannot promote.

Let B be the maximum absolute RGB error at the inactive endpoint.
For either estimator, |B−reported jump| cannot exceed the active
f51 peak of that estimator (reverse triangle inequality in maximum
norm). Intersect the lit interval with the one from the anchor192
control, whose f51 peaks are .070043 and .103290 or less. This
puts B within **[7.1277,7.2361]** and **[1.4131,1.6198]** codes.
Perfect shading *and* masses on the active endpoint would still
leave B. The large jump is not evidence for fitting more lights
on pixels that are already corrected.

There is a pooled version. Write the signed anchor192 error vector
as A+B, taking A zero on inactive sites and B zero on active ones.
For the three-frame first-difference operator D, ‖D‖₂=√3 (the path
Laplacian has eigenvalues 0,1,3). Keeping only scored pairs cannot
increase that norm. With n active pixel-frames and m scored
transitions, the RMS of DB is between

    jumpRms(anchor192) ± sqrt(3n/m) × activeRms(anchor192).

At 320 this gives **.34219–.41366** on 738 pairs for perfect active
estimates, compared with .38873 measured lit. It includes *all*
unchanged neighbours, not just packet refusals. At 1920 the same
lower bound is vacuous, so the individual peak proof should not be
read as explaining most of the pooled .05816 RMS. Of the scored
pairs, 412 / 15,333 have just one active endpoint, by subtracting
the overlap of consecutive packet sets from their unions; exclude
the 30 unsupported pairs at 1920. An even lower jump by itself
need not be more accurate: two signed errors can cancel.

## Direct geometric diagnosis

Use the [camera equations](loss.md). At local x,y in the pixel of
row r, f the focal length at the selected resolution, set

    D = 1 + 7.5 y / (2 f + 7.5(r−height/2)),
    P = D(X+e),  F = D(X₀+e),  e=float(.02).

X and X₀ are world x on the top and floor planes, not screen x.
For reproduction intersect z=H or z=0, H=float(.04). With
θ=(35+1.5 frame+.75u) degrees, d=√60.25, v=(r+y−height/2)/f,

    λ=(3.2−z)d/(2+7.5v),   R=7.5−λ(7.5−2v)/d,
    T=λ(column+x−width/2)/f,   (X,Y)=rotate(θ)(R,T).

The top plane has 0<Y<3 and X<e at these sites throughout. At
opening evaluate the four square corners: .537<Y<.778 and X<.010
over the two resolutions and frames. Rotation through π/240 cannot
bring Y near an end or increase X. The ray moves towards increasing
X before reaching the floor; Y₀ stays positive. Hence top iff P≥0,
floor iff F<0, side otherwise, ignoring ties. Here are the signs
at two corners, in metres, sufficient for the discovery proof:

| Pixel | Frame | R15 index | P(0,0) | P(1,1) |
|---|---:|---:|---:|---:|
| 320 (151,133) | 51 | 0 | .029501 | −.026314 |
| | 52 | 0 | .010832 | −.046541 |
| 1920 (922,785) | 51 | 7 | .009146 | −.000470 |
| | 52 | 0 | .001607 | −.008149 |

Each face-plane test is affine in x,y. For A−Bx−Cy, B,C>0,
the nonnegative fraction is
[A₊²−(A−B)₊²−(A−C)₊²+(A−B−C)₊²]/(2BC).
At the eight original poses this gives:

| Pixel and frame | Area top / floor, R15 | Fixed lanes top / floor |
|---|---:|---:|
| 320 f51 | .396239 / .00000583 | .466667 / 0 |
| 320 f52 | .027538 / .127832 | 0 / .133333 |
| 1920 f51 | .999362 / 0 | 1 / 0 |
| 1920 f52 | .004857 / 0 | 0 / 0 |

At f52 **all four fixed rays miss the top throughout**, not merely
at sampled times. Their largest opening P is below −.003248 at
320 and −.000787 at 1920. P′=−(π/240)DY<0. At 320 the last lane
does see the floor from j=4 onward; at 1920 all hits are the
ambient-only side. The missing top at 1920 is small but bright.
No additional poses of these same four rays recover it.

### Enclosing both continuous and recorded-time fractions

At f52 each positive region below is a corner triangle. Use x,y
from its positive corner (reverse both for floor). Coefficients of
A−Bx−Cy and their u derivatives at opening follow from the above
planes with X′=−(π/240)Y. Entries rounded here for display.

| Region | A, B, C | A′, B′, C′ |
|---|---|---|
| 320 top | .010831565, .027634093, .029738899 | −.009334272, −.000153545, .000922751 |
| 320 floor (−F) | .009950812, .027983891, .029777157 | .009076941, −.000155489, .000923931 |
| 1920 top | .001606891, .004699142, .005057062 | −.007066060, −.000026110, .000156913 |

Bound each corner by its tangent plus or minus δu, δ=.000007
at 320 or .0000035 at 1920. Indeed the second derivative magnitude
is (π/240)² |DX| (or X₀); |DX| and |DX₀| stay below .080 / .040
by rotating the opening corners. The Taylor error ≤δu²≤δu.
This also verifies 0≤A₊<min(B,C) and no 1920 floor.

The area is A₊²/(2BC). To reproduce a bound, split the **scalar
inequality** into eight equal bins [l,r], not new camera poses.
For lower/upper bounds use σ=−1/+1 and integrate the positive
square of A+(A′+σδ)u. Its primitive is
[A+(A′+σδ)u]₊³/(3(A′+σδ)). Divide by twice the product of
B+(B′−2σδ)u and C+(C′−2σδ)u taken separately at their maxima
for the lower bound or minima for the upper. Use the same formula
with a sum of positive squares of an arithmetic progression over
the 24 existing M192 nodes per bin instead of the primitive to
bound that reference. The following enclose **both** totals:

- 320 f52: top .02724–.02743, floor .12772–.12859.
- 1920 f52: top .004097–.004123, floor zero.

These prove a real spatial omission by the inactive path. They
do not assign a colour error to an individual face independently
of its material, the other faces and film.
