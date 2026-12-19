# An interior glint between every pair of shutter samples

**Use swept half-vector bounds, not observed colour differences, to
decide which interiors need a temporal integral.** This is a closed-form
fixture, not a timing, a measured incidence rate or a replacement for
the current discrete render key. In particular this is a separate
temporal loss from the spatial interior misses in [CLIP1](README.md).

## Exact reference with no additional pose shades

Source pin `60a36a37b`: `shaders/tier1/tier1_geometry.slang:39–95`,
`shaders/frame/composite_common.slang:125–141`,
`cpp/render/frame/colour/agx.ocio:39–81`. Real arithmetic for those
equations, not native float, half storage or baked OCIO arithmetic.
One opaque flat interior in orthographic view, no overlay or occluder.
White metal (no diffuse; Schlick F = 1), constant emission B = 1/64,
zero environment and pre-exposed neutral directional E = 1/512.
One run: average scene radiance **before** the view. Set

    N = (0,0,1),  V = (s,0,h),  s = √(1−h²)
    L = (−s cos u, s sin u, h),  u = β(t−τ),  t in [0,1].
    a = max(.002, roughness²), k = a², b = 1−k, p = s²/h²
    M = k + p sin²(u/2),  c = √(k+p).

Use 1e−4 ≤ h < 1; neither Smith guard changes this analysis.
N·V = N·L = h, (N·H)² = 1/(1+p sin²(u/2)). Projected Smith
visibility is constant, 1/(4√(k+b h²)). Thus the **whole** direct term is

    P = E/(4π k √(k+b h²)),     g(u) = P k² (1 + b/M)².

For |u| < π substitute x = tan(u/2); the reciprocal terms become
2/(k+c²x²) and 2(1+x²)/(k+c²x²)² in dx. Primitives from zero:

    J₁(u) = 2 atan((c/a) tan(u/2))/(a c)
    J₂(u) = [(k+c²) J₁(u) + p sin(u)/M] / (2k c²)
    I(u)  = P k² [u + 2b J₁(u) + b² J₂(u)].

Check: J₁′ = 1/M, J₂′ = 1/M²; I′(0) = P. The mean over the shutter
is B + [I(β(1−τ))−I(−βτ)]/β. Use the constant limit for β=0;
unwrap atan for longer arcs. Evaluate tails with care: subtracting
two nearly equal saturated primitives loses precision. The full width
above half peak **direct** light, when both roots lie inside, is

    4 asin(√(k(√2−1)/((1−√2 k)p))) / |β|.

If the argument exceeds 1 the orbit never falls to half. There is no
speed-independent minimum duration set by roughness alone. Speed,
projection, radiance cap, base code margin and time representation
matter. For a bounded isolated pulse atop B, area ≤ peak × support;
a width at half maximum is **not** a support bound. These continuous
witnesses do not claim that arbitrarily short offsets are representable
as distinct integer-time engine poses.

**Equal shade budget.** For each eighth integrate g between its two
endpoints instead of multiplying its central value by 1/8. Equivalently
use one evaluation of the residual (emission plus constant projected
Smith/F/light factors, factored separately from D) per bin with the
exact integrated D weight. Eight residual evaluations suffice, or just
one shared across this entire special case. No event search or extra
poses. This is not equal ALU: nine shared boundary evaluations cost
up to nine each of sincos, tangent (or sin/(1+cos)), atan and rational
reductions plus setup (two roots for c and Smith, given h,k); only
two endpoints for the unpartitioned integral. Ordinary eight pose
shading needs eight direction inputs and BRDF evaluations; for the
same special case it too can share Smith and use eight rational
evaluations with no atan. Do not charge the control eight generic
shades while calling a specialized integral free.

## Scalar checks

β = 1 radian per shutter, τ = 1/2, centre times (j+1/2)/8. Entries
are direct substitution, not samples of a generated movie. Width in
shutters, radiances include B except P, codes unrounded on 0–255.
Neutral grey is preserved by each matrix up to coefficient rounding;
use LUT index 4095 (log₂ L + 12.47393)/16.499999 clamped to [0,4095].
Interpolate `agx_contrast.spi1d` (entry zero on line 6), raise to 2.2,
then apply sRGB and round by floor(code+.5). All these greys use
the upper sRGB branch.

| rough | h | P | width | eight mean | integral | LUT indices eight → integral | code eight → integral |
|---|---:|---:|---:|---:|---:|---|---|
| .04 | .5 | 77.712 | .002973 | .01566191 | .29753504 | 1607.557 → 2661.765 | 28.88 → 151.00 |
| .15 | .5 | .61356 | .033455 | .01904499 | .04068889 | 1677.581 → 1949.396 | 34.67 → 61.54 |
| .35 | .5 | .02026 | .184102 | .02012852 | .02018562 | 1697.394 → 1698.408 | 36.40 → 36.49 |
| .04 | .001 | 17377 | .000005149 | .01562528 | .12480926 | 1606.718 → 2350.711 | 28.81 → 110.60 |
| .04 | .0001 | 19404 | .000000515 | .01562531 | .02781721 | 1606.719 → 1813.229 | 28.81 → 47.25 |

The .35 control uses the glossy W-3d roughness, **not** its shot,
material, motion or exposure. W-3d uses left poses
(`perf/tools/w3d/src/w3d.cpp:362`); move τ to 7/16 to give precisely
the same eight offsets. The .04 integral changes by <2e−9 at all
three h. Conversely leave τ=.5 at h=.001 and the left grid hits the
peak: mean 2172.14, clamped LUT endpoint .982057, code 251 instead
of 29 for a nearly invariant reference of 111. A moving glint can
flicker high **and** disappear. Even the largest sampled direct term
on the missed .001 case is <2.79e−7: B plus each sample rounds to
the **same half** as B (upward half spacing 2⁻¹⁶). The reference
peak is below 65504. This storage observation doesn't simulate
float normalization near opposite directions.

## Find risk without shading the poses

Use a swept enclosure supplied by the motion law, not an interval
inferred just from two observed directions. For unit directions,
projected Smith ≤ 1/(2√(k+b n²)) where n lower-bounds clamped N·V
(drop the nonnegative second term in its denominator). F ≤ 1.
If d lower-bounds sin(angle(N,H)) on the positive N·H branch,

    g ≤ E k / [2π √(k+b n²) (k+b d²)²].

The negative branch has D = k/π, also safe for d ≤ 1. Reject a
light's **specular risk** when this upper bound ≤ ε. Both the exact
mean and any nonnegative normalized pose mean are in [0,ε]. For
this fixture take ε = 1/4096: [B,B+ε] spans LUT indices
1606.712…1612.263 (approximately), codes 28.81…29.25, all round
to 29. That is not a universal per-light budget: sum the envelopes,
include other lobes and bound the actual view and run(s) before
claiming a code. No assumed monotonicity of coloured AgX.

One broad test needs no normalized H. Reflect V about N to R.
L−R = 2(HHᵀ−NNᵀ)V, so |L−R| ≤ 2 sin(angle(N,H)) by the
operator norm of the difference of rank-one projectors. Take half
the minimum light-to-reflection chord. For a tile around N₀,V₀
with angular normal radius ρ ≤ π/2 and view chord radius v, first
subtract 2 sin ρ + v from the distance to R₀ and floor at zero.
R changes by at most this much since a fixed reflection is an
isometry. A cap around the lamp arc can be charged similarly.
This is a lower bound, **not an estimate of lobe width**. Near
opposition normalization of V+L can amplify a small change
without bound as |V+L| tends to zero. Decline a singular bisector.
Rejecting on a linearized H speed or on the endpoint normals alone
has no such safety property.

### Countable tile fixture and failure

49 equal flat interior patches j=−24…24; no depth or coverage
changes. V is now the z axis. N has polar cosine h and azimuth
j/8 + w(t−.5). The lamp has polar cosine 2h²−1 and azimuth t−.5.
Write z = j/8 + (w−1)(t−.5). Exactly

    N·H = h² + (1−h²) cos z,  N·L = h(2 N·H−1),
    |L−R|/2 = 2 h √(1−h²) |sin(z/2)|.

The minimum absolute wrapped separation is
m = max(0, |j/8|−|1−w|/2). With h=.5 and roughness .04, need
d > .056459 (rounded outward) to clear the risk. The reflection
test flags m ≤ .13048, the direct half-angle test m ≤ .06524
(using saturated N·H). Thus at w=0 they flag **11 and 9 of 49**
respectively, before any pose shades. The latter nine all matter:

* |j| ≤ 4 gives a mirror crossing, at worst at a shutter endpoint.
  Over at least .002 shutter with |z| ≤ .002, N·L > .49999,
  q = 1−b(N·H)² ≤ 2k, and projected Smith > .24.
  Direct mean therefore exceeds .002 × .24 E/(4πk) > .0186.
* At most two centre poses as near as 1/16, all others at least
  3/16 away (wrapped). The upper bound above gives at most
  .000290 and .00000365 respectively, mean < .000076.
  So eight centres still round to 29. Even B+.0186 is well past
  the next code. Patches outside |j| ≤ 4 are certified at 29.

**Moving normals:** w=−1 widens the direct test to 17 patches.
Freezing w at zero wrongly clears j=6: the crossing is at t=.875,
nearest centre separation in z is .125, and the half-duration
argument still gives ≥.001 shutter in the core. **Grazing:**
at h=.001, w=0 the reflection bound cannot clear any patch
(maximum d from that test < .002 versus required .21846).
The direct test still flags only 11 (m ≤ .22023). On the first
orbit above, H turns at s/(2h) radians per shutter at the peak
for β=1, not half the lamp speed. Conversely an entire frame of
one aligned metal can legitimately trigger every patch.

**Cost and prerequisite.** On this fan the threshold is shared:
two roots for the Smith/energy bound and one for the cosine
threshold plus acos, given h,k. Compare 49 absolute offsets to one
expanded radius (add a subtraction and scale per distinct w).
No per-pose loads, no per-pixel flag store required if dispatched
per patch. At w=0, this selects 9×8 rather than 49×8 pose-light
pairs for possible refinement; an unchanged baseline still does
its original 392. An approximation allowed to omit certified
specular in this one setup could skip 320 of those pairs, **not**
visibility or compositing. For unrelated normal cones charge
their construction, one reflected vector (dot, scale, subtract),
a lamp-centre dot and expanded cap threshold per patch/light for
a coarse pass, plus tighter arc tests where needed. Unknown
within-step trajectories or unavailable cones mean no rejection,
not free metadata. Generic interpolation of supplied snapshots
isn't a certificate. Promote the direct bound on known arcs and
the primitive as an oracle; reject the reflection-only test as
a general selector. No native timing or performance extrapolation.
