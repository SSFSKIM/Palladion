# A glint straddling a depth cut

**Keep the visible interval and its timing uncertainty through shading.**
An exact duration or a small temporal area error does not bound the
display error by itself. A fixed set of rays can miss the effect even
after perfect time integration. This joint fixture uses the band from
cinematic-rendering :239 and [the analytic light](SWEEP.md), not
a frame measurement. Same source pin, grey AgX, unit shutter,
β=1, h=.001, roughness .04. The wall emits the same B as the band;
only the band reflects. Motion is screen translation, with spatially
constant N and orthographic V. The depth cut reveals the wall.

Use U = 256t, X = 16x. Across X in [0,16] a full-height opaque band
covers [U−109,U−97), truncated at U = C ≤ 109. On its surviving ramp

    97 ≤ U < C,   A(t) = (U−97)/16,   mean A = (C−97)²/8192.

Else A = 0. For a ray X, clip [97+X,109+X] to U < C. At C=106
only X=2,6 of the standard 6,14,2,10 survive; at 98 none do.
There is no hidden spatial variation of light. The target here
is **continuous box** B + ∫A(t)g(t−τ)dt, not the existing discrete
render. Both eight centres and eight left poses miss all coverage.

## A bound without temporal quadrature

For x=t−τ, limits l=97/256−τ, r=C/256−τ and Z=max(|l|,|r|),
A = W+16x with W=16(τ−97/256). Use the exact primitive I for mass.
The extra term needs K(x)=∫₀ˣ y g(y)dy, **even** in x. For Z < π,

    v₀ = p/4,   v₁ = v₀ [sin(Z/2)/(Z/2)]²,
    k+v₁ x² ≤ k+p sin²(x/2) ≤ k+v₀ x².

Use the continuous limit at zero. The reciprocal light kernel
decreases with this denominator. Integrating the two quadratics'
kernels against y gives K_v₀ ≤ K ≤ K_v₁, where

    K_v(x) = P k² [x²/2 + b/v log1p(v x²/k)
                          + b² x²/(2k(k+v x²))].

Thus bound the **signed** difference in

    B + W [I(r)−I(l)] + 16 [K(r)−K(l)]

by pairing lower at r with upper at l and vice versa. This works
even when the peak is outside the visible interval. For a falling
ramp reverse the choices. Unlike extrapolating coverage at the peak,
the bounds respect discontinuous visibility. They are real-arithmetic
bounds; use directed rounding or decline ambiguous evaluations before
using as a numerical certificate. Far tails can suffer cancellation;
split long arcs if loose, not a promise of uniform bounded cost.

## Scalar fixtures

δ = τ−C/256. Box radiance rounded to seven decimals (bracket spread
<3e−10 here before numerical roundoff). Ray column integrates I on the
surviving intervals exactly in time. Independent column uses B plus
mean A times [I(1−τ)+I(τ)]. Codes shown before rounding.

| C | δ (shutters) | box radiance | box LUT index | box code | four rays | independent | eight poses |
|---|---:|---:|---:|---:|---:|---:|---:|
| 106 | −.000004 | .0714540 | 2151.014 | 85.20 | 81.22 | 30.73 | 28.81 |
| 106 | 0 | .0463308 | 1995.889 | 66.76 | 63.67 | 30.73 | 28.81 |
| 106 | +.000004 | .0212040 | 1716.031 | 38.06 | 37.11 | 30.73 | 28.81 |
| 98 | −.5/256 | .0190370 | 1677.431 | 34.66 | 28.81 | 28.83 | 28.81 |

First bracket [.07145402477,.07145402507].
At δ=0 the mass I(r)−I(l) =
.05459199893 and W=.5625; the first moment correction is about
−.00000223. At C=98 symmetry cancels the moment exactly; A at
the peak is only 1/32. The entire visible area is 1/8192 of the
pixel-shutter and still moves **six rounded codes**.

Hold τ=106/256 fixed instead. At 60 fps, half shutter, 5,880,000
Flicks span the interval (root design line 98; W-3d Options).
Perturb **only** the computed cut by −1 or +1 Flick: replace C
by 106 ± 256/5880000. Box radiance .04467043 or .04799112,
LUT indices 1982.822 and 2008.496, codes 65.28 or 68.20 vs 66.76.
The corresponding absolute change in coverage mass is <1e−7.
These are continuous geometric crossing times, not a proposal to
change the timestamp or visual-event grid. For uncertain cut
location use the earliest/latest legal cuts to bracket this
nonnegative integral; don't charge the whole frame peak × lost
time when the high light is provably elsewhere.

**Work.** Given the ramp and light law, two I endpoints (two
sincos, atan and rational terms; reuse the half-angle sine for
v₁ or derive sin(Z/2)/(Z/2) stably), four K endpoints (up to
four log1p and rational terms). At the cut one pair vanishes.
Four-ray time oracle needs four clips and three distinct I endpoints
at C=106, no moment, but targets a different spatial measure.
Discovery of depth intersections and subpixel coverage is **not**
included. These formulas do not integrate changing material,
multiple interacting depth crossings or spatially varying GGX
for free. Promote the joint fixture and timing brackets for
testing a reconstruction that has such intervals. Reject
independent lighting and coverage integrals even with exact means.
