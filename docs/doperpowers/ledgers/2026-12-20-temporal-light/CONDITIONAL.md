# Correcting the green bar with four existing top shades

**At 320 f51 (109,174), the estimated colour is within .12 red,
.043 green and .095 blue of the continuous pixel × shutter
integral**, in unrounded 0–255 codes. This uses original R15
times and original lane shades. It needs additional geometry:
area and first moments of the visible **top**, not merely of the
opaque draw. No continuous reference inputs are used in the
estimate. This is a single-witness analytic bound, not a render.
The [uncorrected R15 green gap exceeds 2.52](AXIS-SQUARE.md).
An area-only alternative using just one of those top hits is
already within .42 codes in every component here. Compare it
before paying for moments; the tighter bound is not proof that
the extra three colours change the final byte.

## Estimator

Use the R15 spatial integrations in cinematic-rendering's
`4957cfe8a:cpp/render/view3d/tests/placement/silhouette/axis-moments.md`.
The top occupies m=.52465432 with conditional mean local pixel
and shutter coordinates (.44529848,.37295948,.33745977).
Represent that mean by a convex combination of the following
four lit samples. All are on the top by [the face times](AXIS.md).

| lane | local x,y | u | weight |
|---|---|---:|---:|
| 0 | .375,.125 | 6/15 | .348658464 |
| 1 | .875,.375 | 6/15 | .182289811 |
| 1 | .875,.375 | 4/15 | .128555341 |
| 2 | .125,.625 | 4/15 | .340496384 |

The weights sum to one and match all three means. Equivalently,
find spatial barycentrics for lanes 0,1,2; split lane 1 to give
total weight 7.5 mean(u)−2 at 6/15. This matches any affine
lighting on the top. Let T be the resulting weighted **scene**
RGB and A one observed dark side shade (e.g. lane 0 at 14/15).
Send **m T + (1−m) A** through film with weight one. The side and
end are identically ambient. Intentionally charge the tiny floor
miss as an error; do not assume a floor observation.

This requires clipping interior face boundaries and accumulating
four geometric sums over eight poses, a small linear solve and
retaining five unrounded colours or their equivalent. It adds
no shade to the lane-hit control. It does not remove the cost of
discovering ownership. The required convex hull, identical dark
regions and narrow missed fraction are specific to this witness.
If no suitable hits exist a fresh shade can be needed, as at the
[torus edge](BRACKET.md). A native pixel-rate fragment does not
automatically supply these lane values. A sub-code error does
not certify byte identity.

## Lighting remainder

Write D for top light minus A. Use [the square bounds](AXIS-SQUARE.md)
throughout the unit cube, extending the hypothetical top light
smoothly even where that face is absent. Let s denote any unit
direction in sensor coordinates (pixels divided by f), and θ
camera azimuth in radians. For each channel,

    |D_s| ≤ .60,   |D_θ| ≤ .15,
    |D_ss| ≤ 10,   |D_sθ| ≤ 2.7,   |D_θθ| ≤ 1.06.

A derivation follows below. For a distribution about its own
mean let a be RMS screen distance divided by f and b be RMS
shutter displacement times Θ=π/240. Taylor expansion and
Cauchy–Schwarz bound the difference from light at the mean by

    (10 a² + 5.4 ab + 1.06 b²)/2.

For the continuous region the conditional variances in the
geometry note give a≤√(.07878+.05843)/f <.00150 and
b≤√.05136 Θ <.00297. For the four weights the spatial variance
sum is .15625 minus squared distance of the mean from pixel
centre; time variance is (mean(u)−4/15)(6/15−mean(u)).
Thus a<.00150 and b<.000872. Add both remainders and allow
.60 hypot(.00031,.00042)/f + .15×.00204 Θ for the difference
between means. Multiplying by m gives **<26×10⁻⁶** per channel
for the light reconstruction, including centroid error.

### Derivative bounds

Use the P,q,U,F notation in AXIS and the ranges in AXIS-SQUARE.
In derivative lists the orders are s,θ and ss,sθ,θθ. Bounds
are on absolute values. V is the unit view, z=Vz, p=V·L,
w=√((1+p)/2), l=Lz. Then

* V_s≤1 and V_ss≤1.16 by normalization of the affine ray
  ([normalization bound](../2026-12-17-shot-ggx/WINGS.md)).
  Thus z_s≤.84 by tangency and z_ss≤1.16; z is θ-independent.
  For p use (1,.142) and (1.16,.508,.508) by rotation and the
  horizontal light magnitude. The .142 bound holds on the whole
  pixel: add .508×.00286 to the midpoint slope magnitude .13241
  and .508π/480 for shutter travel.
* For q=1−.9375 h² with h=(z+l)/(2w), h is the vertical
  component of normalize(V+L). Its s derivative is bounded
  by √(1−h²)/(2w)<.194 and its second by
  1.16/(2w)+1.16/(2w)²<1.35. Hence |q_s|/q<3,
  |q_ss|/q<21.4. For θ use 1−q proportional to
  (z+l)²/(1+p). With k=(1−q)/q<7.19, |q_θ|/q≤k .142/1.063<.97.
  The mixed derivative divided by q is at most

      k [2×.84×.142/(1.405×1.063) + .508/1.063 + 2×.142/1.063²] < 6.5.

  Replacing .84 by zero and the last numerator by 2×.142²
  gives the θθ bound <3.8.
* The denominator of P before its .5 numerator exceeds 1.13;
  its first two z derivatives are below 1.90 and .31 in
  magnitude. Hence |P_s|/P<1.77 and |P_ss|/P<9, with no θ
  dependence. Since U is proportional to P/q² its derivative
  bounds divided by U are (7.8,1.94) and (130,35,14), using
  6 q_i q_j/q² − 2 q_ij/q for the relative second derivative
  of the reciprocal square.
* |F_p|<.009 and |F_pp|<.05 by w>.7291. Therefore F has
  bounds (.009,.0013) and (.062,.012,.006). Substitute in
  D=E[c+F(U−c)] with E≤3, 0<c<U<.589, F<.04141 to get
  the five channel bounds above.

## Signed error through the film

Measure the following differences as **truth minus estimate**
in millionths until the final sRGB step. For true top mass M,
floor mass b and floor colour B, the scene difference is

    (M−m) mean(D | top) + m [mean(D | top) − (T−A)] + b (B−A).

The first factor M−m lies between .000063 and .000172.
D lies between (.137,.515,.126) and (.153,.531,.141).
The second term is within ±26 millionths. Finally
.000325≤b≤.000368 and B∈[.14,.22] per channel. Thus all three
scene errors are positive and bounded above by (130,179,127)
millionths. Both endpoints are inside the earlier square
scene ranges since the estimate is itself a convex blend of
A and admissible top values at m.

Propagate intervals with signs, using the same matrices, knots
and power ranges as AXIS-SQUARE:

* The positive input matrix product has green column
  (.373787,.754138,.178872) to six decimals. Errors after it
  are between zero and (149,167,139). The LUT slope in normalized
  log units is below 2.1 on the listed intervals (drop negative
  quadratic and higher negative even terms in the polynomial
  derivative about .6, |x−.6|≤.045). Multiply each error by
  2.1/(16.499999 ln(2) × corresponding minimum inset value).
  This gives contrast errors between zero and (161,118,208).
* Applying the inverse outset with its negative off-diagonals
  and then power slopes bounded by (.95,1.17,.794) gives
  intervals [−16,174], [−32,161], [−29,208]. Inverse primary
  conversion gives absolute bounds (311,186,238).
* The display-linear values exceed (.132,.307,.116) by
  the post-outset intervals in AXIS-SQUARE and signed primary
  conversion. The 255-scaled sRGB derivatives there are below
  (366,225,395). Hence absolute errors in codes are below
  (.114,.042,.095), establishing the stated bounds with slack.

## Stronger cost control: keep area but not moments

Keep m and A. Use just the lane 0 top hit at u=.4 as T.
This estimator needs no first moments; the proof uses them.
As an intermediate quantity in the proof, replace T by the
hypothetical shade at the R15 centroid. All earlier error bounds
still hold for that intermediate since its interpolation variance
is zero. Replacing it by the one real hit moves by <.001043 in
sensor units and <.000819 radians. To bound this last change
exploit the shared spectrum instead of independently maximizing
the errors of the three channels.

In D=E[c+FU−cF], FU has derivative bounds .196 and .049 from
the product rule above. Orient the subtraction so its change is
positive. The corresponding change of m E FU is between 0 and
390 millionths in every component. The change of m E cF has
magnitude below 3 millionths using c<.165. Both scene endpoints
stay inside the same square scene ranges. Starting with [−3,393]
millionths per component, the signed propagation above gives

| stage | R | G | B |
|---|---:|---:|---:|
| contrast | [−4,423] | [−3,277] | [−5,586] |
| after inverse outset and power | [−44,454] | [−87,377] | [−78,584] |
| display linear, absolute | ≤812 | ≤435 | ≤665 |

Multiply by the same sRGB slopes and add the intermediate's
error. This gives **<.42, .15, .37** codes respectively. The
control isolates the gain available from area alone on this
material; it is not an argument for always taking the first
hit on a curved or sharply lit region.
