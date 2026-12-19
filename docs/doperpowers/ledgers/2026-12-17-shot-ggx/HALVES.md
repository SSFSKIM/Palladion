# Can the ordinary four left poses recover the other four exactly?

**For the clear floor, test before rounding the colour.** With
unrounded anchors at 0,2,4,6 one can certify missing half words,
including at 7, or decline precisely where the interval touches a
rounding boundary. Four already-rounded triples alone do not work.
An even stronger control starts with **two** endpoints. This is
a calculation on the [certified mesh-only regions](WINGS.md),
not a device run or a recommendation to remove visibility poses.

Target: reproduce each individual centre-shaded scene RGB half
triple at k=0…7, not merely a similar terminal pixel. Keep all
eight required intersections, depth, draw/entity handling and
film operations in both costs. Use the fixed-ray model of
[world.h](world.h) and [film.h](film.h), with the actual source's
float material (.18f, .9f) and float vertical FOV, double camera
and ideal shader equations. No cards, overlays or native float
identity assumed. W-3d uses left times, so an ordinary four-step
snapshot observes 0,2,4,6, **not** both ends. The stored half
spacing over this range is 2⁻¹³. Below Y=8192 X denotes **pre-half**
channel values in those units.

## Direct control, with all shared work taken out

At 320 use u=(x−160)/f, v=(y−90)/f at the evaluated position,
f=90/tan(float(40π/180)/2), distances in pixels, and scale the
camera at 1920. Set c₀=7.5/√60.25, s₀=2/√60.25,
r=√(1+u²+v²), d=(c₀−s₀v)/r, j=−u/r, z=(s₀+c₀v)/r.
The only changing argument at this ray is

    a₁=(.4 d−.3 j)/√.9725,   a₂=(−.3 d−.4 j)/√.9725
    θ_k=35π/180 + frame π/120 + k δ,     δ=π/1920
    p_k = V·L = z l + a₁ cos θ_k + a₂ sin θ_k.

Share trigonometric coefficients across the frame. Hoist the
ray, P, c, z l, (z+l)², GGX constants, RGB base and energy as in
[WINGS](WINGS.md). Per pose the direct control evaluates the dot,
w=√((1+p)/2), h²=(z+l)²/(4w²), rational D, Schlick fifth power,
τ and RGB conversion to half. No per-pose matrix inversion, ray
traversal, half-vector normalization or two Smith roots charged
to this light-only comparison. Any fallback uses this control
at the actual missing pose. If direct rays already specialize the
floor, the remaining work per shade is small.

## Two independent sufficient tests

**Monotone runs.** At fixed z, P D > .068 > c, since
P ≥ P(.58) > .328 and D ≥ a²/π. Both D and F decrease with w,
so τ=c+F(P D−c) decreases with p. Rounding to half is monotone.
Between known p extrema, equal endpoint half triples certify
every intermediate triple. The extremum check is not optional:
−a₁ sin θ+a₂ cos θ can vanish. On this arc shorter than π, compare
its two endpoint signs to exclude an interior turn (handle the
constant case and uncertain signs separately). Or find the min/max
among the discrete p_k directly. A monotonicity proof needs a
fixed ray; if interpolation locations can move per pose, this is
not a proof for those samples.

For fixed 0/2/4/6, such brackets can recover 1,3,5 between equal
pairs but **not** generally 7. For fixed 0/2/4/7 or 0/7, the whole
range can be bracketed. Two equal endpoints on a certified monotone
arc are cheaper evidence than testing four odd poses separately.
Mixed endpoints still allow equality on a per-channel basis.

**Quantization clearance, even across a turn.** Interpolate Y
linearly from unrounded sampled poses i,j. For k between them or
just outside, the interpolation remainder has magnitude at most

    4096 M δ² |(k−i)(k−j)|,     M ≥ max |∂²X/∂θ²|.

The bound holds for extrapolation by applying Rolle's theorem on
the convex hull of all three arguments. Use M=.139 globally on
these wings, or .054 if w≥.715 throughout. This costs **.001525**
or **.000593** half step respectively per unit index product.
The global bracket is .001525 for each midpoint 1,3,5, and .004575
at 7 via (3Y₆−Y₄)/2. The schedule 0/2/4/7 needs at most twice
the coefficient; 0/7 needs up to twelve times it. Test all three
channels: the closed prediction interval must fit strictly inside
one nearest-integer bin, otherwise recompute that pose. Exact ties
can always decline. A single scalar τ per anchor suffices in real
arithmetic with the common coefficients; three half values do not
recover that scalar.

**Checking M.** Differentiate only in θ. Let m be a lower bound
on w. Using |p′|,|p″|≤.508, |h|≤1 and b/q≤.525 with the notation
of WINGS, write

    t=.508/(4m), s=t+t²/m, u=t/m, v=2u²+s/m.
    |w′|≤t, |w″|≤s, |h′|≤u, |h″|≤v
    D₁=2.1u, D₂=24×.525²u²+2.1(u²+v)
    F₀=.04+.96(1−m)⁵, F₁=4.8(1−m)⁴ t,
    F₂=19.2(1−m)³ t²+4.8(1−m)⁴ s.

Here D₁,D₂ bound derivative magnitudes divided by D. Since P is
constant and U=P D<.214, |U−c|<.165, the second derivative of
X is bounded by 3[.214(F₀D₂+2F₁D₁)+.165F₂]. This gives .13810
at m=.61 and .05306 at .715, rounded up. The tiny difference
between decimal and stored material constants is covered by these
loose inequalities. The tighter branch can use
p₀−7δ×.508 ≥ 2×.715²−1; no additional directional shade.

## Adversarial checks from existing coordinates

Direct substitutions, not a new scene sweep. The first ray changes
floor grid cells (cinematic-rendering `f09ba1eac`); the others are
[archived lighting controls](../2026-12-17-stock-backdrop/backdrop.txt)
inside the all-frames wings. Centre means (x+.5,y+.5). All four
have |p′₀|>.16 so the derivative cannot change sign over 7δ.
All satisfy the local branch. First and last unrounded values,
rounded here to five decimals in Y:

| frame (pixel) | p₀ | Y₀ RGB | Y₇ RGB |
|---|---:|---|---|
| 17 (0,176) | .106504 | 1449.57289 1427.70210 1397.06164 | 1450.01167 1428.12772 1397.46532 |
| 106 (278,174) | .032071 | 1461.33206 1439.10849 1407.88007 | 1461.01259 1438.79861 1407.58616 |
| 22 (64,174) | .180569 | 1442.75065 1421.08452 1390.78518 | 1443.14232 1421.46445 1391.14551 |
| 115 (301,173) | .040731 | 1458.75198 1436.60582 1405.50640 | 1458.34359 1436.20968 1405.13068 |

* The first three need only two half endpoints and the monotone
  check. Using the ordinary four instead, the closest k=7 boundary
  is blue at f17: Y₄=1397.292217, Y₆=1397.407602, predicted
  1397.465294±.004575. f22 green predicts 1421.464410 and
  f106 blue 1407.586340. All clear; the three intervening odds
  are bracketed by equal rounded evens on these rays.
* f115 changes blue at 1, green at 2 and red at 5. The four
  evens are (1459,1437,1406), (1459,1436,1405),
  (1459,1436,1405), (1458,1436,1405) after rounding. At k=1
  green and blue midpoint predictions are 1436.549394 and
  1405.452887; at 5 red is 1458.460580; at 7 red is
  1458.343693. The other k=7 channels predict 1436.20978
  and 1405.13078. No unresolved odd remains. By contrast
  the 0/7 chord predicts **1436.492637** green at k=2;
  .001525×10 straddles the boundary, .000593×10 does not.
  All other interior chord values are farther than .0185 from
  the nearest boundary. Thus the two-shade control with the
  local certificate also succeeds here; with only the global
  bound it must do at least that extra green check or shade.
  These examples do not estimate full-frame fallback frequency.
* **Equal 4-of-8 records can lose a half.** At f106 compare the
  centre to the fixed location (.125,.625) in the same pixel.
  Both have all four even triples (1461,1439,1408); the latter
  blue goes from 1407.523712 at 6 to 1407.481361 at 7, unlike
  the centre. Its own extrapolation from 1407.608065 at 4
  predicts 1407.481536 and correctly admits **1407**. Location
  is necessary evidence if not fixed by contract. This is a
  comparison of two input conventions, not a claim that a
  particular GPU selected either. Also, even at a fixed sample,
  f17 blue plus a constant emission of 2⁻¹⁷ changes no even
  half (add .0625 in Y) yet changes k=7 to 1398. Material
  identity would distinguish that edit. Neither example
  requires a coverage gap or a new glint.

## Decision, prerequisites and cost

**Compare the two anchors first if schedules are free; if four
even poses are already live, use their unrounded response.**
A four-even implementation still has four direct shade evaluations,
three midpoint calculations and one extrapolation (scalar before
RGB if valid), up to twelve channel tests and 0–4 fresh missing
shades. Two endpoints plus the sign test can terminate immediately
on an equal monotone run; otherwise up to six chords, eighteen
channel tests and 0–6 direct fallbacks. Evaluate all eight directly
when the checks cost more. Keep the light inputs, floor intersection,
per-sample depth comparisons, entity/ID writes, output and any
required eight-step materialization in all arms. Avoiding four
shading evaluations does not remove four raster passes. For the
5,184 f31 preview pixels in fully covered 8-wide groups from
cinematic-rendering `4d2ae2bf7`, that means 41,472 direct light
evaluations versus 20,736 anchors plus checks/fallback or 10,368
endpoints plus checks/fallback, **conditional** on a consumer
that can avoid the original shade. Not a timing. A post-resolve
test after shading does not save this work.

No new stream is assumed. A joint ray evaluation can keep two
neighbouring anchor scalars live and preserve pose order. Separate
ordinary passes already written to Y10 have lost that residual.
For the native case, matching the orientation, UV-free material and
floor label is not enough. Keep the reference depth/ID path, and
require a certified relationship between the actual pre-half RGB
and the ideal ray evaluation at **each** affected invocation,
including interpolation position, rounded transforms, normalization
and floating operations. If measured anchor values and the target
can each be off by η in scene units, enlarge the Y radius by

    8192 η (1 + |1−λ| + |λ|),     λ=(k−i)/(j−i),

plus predictor rounding, using the actual anchor margins.
For illustration, the ideal f17 blue extrapolation margin after
the global bound admits <1.22e−6 scene error per term with exact
predictor arithmetic (factor three). The f115 two-anchor green
margin with the local bound admits only about 8.7e−8 (factor two).
A native position interval or direct pre-half error enclosure small
enough for the particular margin would be sufficient; an empirical
maximum on a few frames would not certify it. Without that evidence
retain native shading. No native bit-identity or GPU speed claim.
