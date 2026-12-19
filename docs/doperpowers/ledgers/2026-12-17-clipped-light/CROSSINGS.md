# When two shadows move: sum the crossings without listing them

**Keep direct edge pairs on small profiles.** For two independently
translating groups a dense crossing list is not intrinsic to integrated
light. A different representation sums **moments of crossing locations**
with sorted scans. It bounds the continuous integral without uniform
shutter sampling. It is not an exact finite-sample substitution. This
is a derivation and a numerical fixture, not a measured win.

## An exact reduction with moving occlusion

One receiver. Shutter t ∈ [−.5,.5]. First take a uniform one-radian
arc u ∈ [−.5,.5] at h=.5, with the [SWEEP](SWEEP.md) white metal,
view, integrated E, emission B, .04 roughness and azimuth response g.
Two transmission profiles A(x), D(y) between zero and one, both
zero outside [−.5,.5], move oppositely: x=u−t, y=u+t. Edges need
not be equally spaced. Blocks with a shared velocity can first be
multiplied in their own coordinate. No assumption that transmissions
of the two groups are independent.

For any x,y in support, t=(y−x)/2 is inside the shutter. Consequently

    M(u) = ∫ A(u−t) D(u+t) dt = ∫ A(x) D(2u−x) dx.
    direct = ∫ g(u) M(u) du.

For piecewise constants with jumps a_i at x_i, d_j at y_j (include
the two outer boundaries), expand as steps. Their overlap in x has
length (2u−x_i−y_j)₊, so

    M(u) = 2 Σ a_i d_j (u−s_ij)₊,     s_ij = (x_i+y_j)/2.

Extend to the finite elevation band in [APERTURE](APERTURE.md) by
integrating g_z over z, or bound that average with its two envelopes
for z-independent masks. Apply envelopes to **nonnegative M**, not
independently to signed terms. If the time range clips the x,y
rectangle, extending t to infinity is wrong. A third independently
moving profile generally cannot be multiplied in after this reduction.

**Concrete failure.** Both masks open only on [−r,r], r=1/32.
M = 2(r−|u|)₊. Even with exact integration of the arc at each
of eight centre times there is no simultaneous opening: code 29.
Individually the visible durations at each u are ≤2r, so multiplying
the exact means gives at most B+(2r)² 2I(.5) = .01672622 rounded
up, at most code 31. In contrast B+4[r I(r)−K(r)] is between
.03241684 and .03241692 by [CUT](CUT.md) with Z=r. Grey LUT index
1868.019…1868.021, code 52.81 → **53**. This is a new time correlation,
not the earlier product-of-means test on stationary layered sheets.

## Avoiding the dense list

A strong direct control need not sort crossing events. For integration
over [−U,U] accumulate a_i d_j F(s_ij), with

    F(s) = 2 ∫ from max(s,−U) to U of (u−s) g(u) du,   s<U,
         = 0 otherwise.

Use I and first moment K for direct evaluation (or a bracket, respecting
jump signs). For s below −U the expression is **affine** in s; sum all
those pairs in a single sorted scan using zeroth and first prefix
moments. Only pairs in the central band require individual treatment.
For sparse pairs a fresh local traversal only needs the two index
limits per x_i, not n×m storage. Tighter direct comparisons can also
sum M first, then integrate positive trapezoids to avoid cancellation.

For a piecewise cubic approximation H of g, F_H is piecewise degree
five on the same knots: F_H″ = 2H inside, F_H(U)=F_H′(U)=0.
This changes the work **even on arbitrary off-grid inputs**:

* At each knot b compute the six sums of a_i d_j s_ij^p, p=0…5,
  over s_ij < b. For successive increasing x_i the maximum y_j
  satisfying y_j < 2b−x_i only decreases. Maintain six running
  moments of d_j in y_j as that pointer moves. Expand
  (x_i+y_j)^p / 2^p to obtain each row's contribution. Handle
  equality consistently; all contributions at the knot belong on
  one side, not both.
* Difference consecutive results to get each band's six sums. Dot
  with the coefficients of F_H for that band; add the affine tail.
  For L bands this takes L+1 scans of two sorted lists, not a scan
  per pair or per pose. Each x step has up to **21** binomial terms,
  each y step updates six moments. The control with the *same*
  polynomial can instead evaluate F_H by Horner per central pair.
* Given sorted profiles, six accumulators per running moment set,
  plus coefficients and knots. Keeping six doubles per band and two
  for the affine tail costs 2,224 bytes for 46 bands. These are
  **signed** geometry sums. Reuse through a radiance edit or a
  different kernel on the same partition and domain; not through
  changes to the mask, velocity, receiver or an unrepresented
  direction. Re-certify the approximation for a new kernel.

## A specified accuracy and work crossover

For the one-radian fixture use U=1/32. Dropping both tails costs
at most 2[I(.5)−I(U)] < .00004819 direct because M ≤ 1.
For |u| ≤ U replace sin²(u/2) by u²/4 in g, obtaining G. Since
sin²(u/2) ≥ (u²/4)(1−U²/12),

    (1−U²/12)² g ≤ G ≤ g.

Take ξ=u √p/(2a), p=3, a=.002, so G is a positive combination
of 1, (1+ξ²)⁻¹ and (1+ξ²)⁻². Use cubic Hermite interpolation of G,
with exact derivatives. Place 23 equal intervals in asinh ξ from
0 to asinh(U√p/(2a)) = 3.29954…, then reflect. Thus Δξ on
each positive interval starting at ξ₀ is ≤ η√(1+ξ₀²), η=.16
(integrate cosh, using exp(3.300/23)−1 < .16).

For f=(1+ξ²)⁻ʲ, j=1,2, differentiate the factors (ξ±i)⁻ʲ by
Leibniz: |f⁽⁴⁾| ≤ 4! binom(2j+3,4) f/(1+ξ²)². The largest
coefficient is 840. The Hermite error is ≤ max|G⁽⁴⁾| Δξ⁴/384,
and G(ξ₀)/G(ξ) ≤ (1+η)⁴ in the interval by the triangle
inequality on (1,ξ). Thus |H/G−1| ≤ (840/384) η⁴(1+η)⁴
< .002596. Combined, |H/g−1| < .00276 inside. After weighting
by M, let S be the estimated direct integral. The true direct is in

    [ S/1.00276,  S/.99724 + .00004819 ].

These are **real-arithmetic** bounds, not assertions that floating
differences of high signed moments preserve the interval. Local
centering, roundoff enclosures and a decline to direct work are
needed for numerical use. No rounding guarantee where the film
bracket straddles a code.

**Price the alternatives.** Take two sorted sets of 4,096 genuine
jumps, one within 1/8 pitch of each cell centre of a uniform 4,096
partition of [−.5,.5], otherwise irregular. Alternate opening and
closing with nonuniform transmissions. All 16,777,216 pairs cross
inside the shutter. For indices starting at zero the central range
includes |i+j−4095| ≤ 255 and excludes |i+j−4095| ≥ 257.
So even the pruned direct method has 2,027,776–2,035,456 central
pairs, plus limits and tails. The 47 scan method has at most
385,024 pointer/row visits, **not** scalar operations, plus polynomial
setup. At two doubles per jump the two input lists cost 131,072 B;
both methods pay to discover and sort them. A common exact lattice
instead permits ordinary discrete convolution (pad to avoid wrap);
rounding irregular edges onto it is a separate approximation.

With only 32 jumps per list, even the unpruned 1,024 pairs compare
to a scan budget of 3,008 visits with substantial arithmetic. The
archived [sheet study](../2026-12-17-light-flux/weighted.txt) saw
9.64 edges on average, 53 at p99 and .23 crossings on average
in its **spatial**, not temporal, problem. Nothing there justifies
assuming dense temporal fanout. In either arm, raw overlapping
intervals first cost endpoint discovery, sort and a transmission
sweep per velocity group (track exact opaque counts separately).
Actual geometry need not even have two such groups.

**Decision.** Kill a general-purpose crossing-list cache and a
blanket scan replacement. Promote the direct clipped pair oracle
for two groups; only compare the moment scan on demonstrated dense
off-grid profiles. The discriminating check there is positive-cell
integration vs signed direct vs scans with the **same** Hermite
kernel, including cancellation, input preparation and fallback.
No host needed to exclude the sparse regime on work structure;
these counts do not predict which implementation runs faster.
