# One tiny edit can move a whole exposure

This is a private CPU diagnostic of the *existing* all-components-equal
run rule and a separate numerical control, not a patch or reinterpretation
of I4. No assumption of a GPU arithmetic defect. The [Screen study](../screen/README.md)
found an issue specific to changing the sample layout: lane names broke
a stationary overlay into several runs. This different effect can occur
**even with fixed positions, correct labels and no spatial undersampling
of the backdrop**.

## A finite discontinuity

Eight poses. An opaque shape covers half the pixel, with constant point
membership 0101. Its premultiplied encoded grey is .25. All lanes see
the same pre-exposed scene radiance: 1/64 on the first four poses, 12 on
the last four. Compare a static overlay with one that brightens by a
single representable binary16 step (1/4096 in PM) on the last four
poses. This changes no coverage. Holding the exposure fixed, the
instantaneous change would be at most 255/4096 of a code.

With Reinhard W4, a constant run tone-maps the mean radiance into the
white clamp (191.25 codes after compositing). Two runs separately tone-map dark and bright radiance.
The encoded overlay composite is decoded before temporal averaging.
A tiny brightening can therefore **darken** the result to 149.32. Comparing all
32 memberships instead of the four active coordinates cannot help:
the PM component still changes. This is the known run-boundary trade
in the colour contract, here with a concrete high-contrast witness.

## Diagnostic control, not a proposed default

A continuous response to *rounded colour* need not require a numerical
equality tolerance. To test sensitivity, let a boundary have strength
equal to the maximum of absolute PM change, absolute coverage change,
and Jaccard distance between the two exposed point sets (zero for two
empty sets). For binary membership, completely disjoint supports force
a cut. Compare against one threshold, common to the entire shutter;
cut at every strength above it. For each interval, share one view of
its mean radiance but still composite each pose's own PM and alpha.
Average the result over the threshold continuously in display-linear
space. No threshold is sampled, cached across frames or tuned to a
shot. This is deliberately a different estimator. Not continuous in
geometry: point labels themselves can still jump.

[The solver](tree.h) integrates those outcomes by recursively splitting
at a strongest boundary. Above its strength, the interval stays whole.
Below, its two children contribute independently and additively. Tied
strengths have zero intervening weight. At eight poses this costs at
most 15 span views (a binary tree with eight leaves), one for a constant
state. Compare with an independent sorted-threshold sweep. This is
offline arithmetic: the full sequence is available, and span counts do
not include storage, per-step blends or construction. It cannot be
substituted for the existing one-open-run streaming resolve.

## Sensitivity over motion

In `motion`, the first four series are **paired perturbations** over 32
phases × 96 frames at 60 Hz. Toggle a small edit at 7 Hz. Use the same
scene in both renders: either a dark/bright pulse every exposure or the
known space-time mean of the moving slats in each eighth of the shutter,
broadcast to all four lanes. In the latter case this isolates the view
operation rather than testing finite sampling of the slats. `edge=0`
toggles the one-step colour change above; `edge=1` moves a white edge by
1/4096 pixel across a selected sample (.375 fixed, 25/64 shared).
The positions were chosen to force a hit transition, not at random.
See [the metric definitions](../screen/README.md). The signals here are
changes relative to the paired unedited sequence, not deviations from
a declared correct colour policy.

- With stock positions and the pulse, 178 of 3,072 pixel-frames change by
  more than eight codes on the tiny colour edit. Peak 41.96, adjacent
  RMS 9.90. With slat averages, 86 do, peak 17.63 and adjacent RMS 3.02.
  Active and field rules agree. Both the threshold blend and one pooled
  view hold peak response to .063 in these cases.
- A geometry perturbation is different: stock reaches 22.07 codes, blend
  6.60, one view 3.43. With the shifted pattern, field reaches 21.82
  while active stays at 3.43 **because the active rule was already
  splitting even the unedited exposure** (about seven views). The
  shift also changes the quantized 2D coverage.
- The remaining series compare against the Screen study's continuous
  moving-label target with actual dark/bright point hits. On stationary
  ink, the blend coincides with the full field. But with quarter-pixel
  bars the blend's RMS / adjacent are 24.90 / 31.65 vs field 19.19 / 23.54
  or active 18.06 / 22.95. It costs 27,648 spans instead of 24,576
  field spans there. With the moving H-subscript-O label crossing the
  comb, the blend scores 14.01 / 19.60 vs field 15.83 / 20.42 but costs
  71,046 vs 42,051 spans. **Do not use this as a general solution.**
  A small change in which sliver is exposed can matter far more than
  its relative area.

## Can colour timing survive one view?

Keep alpha a, membership and hence the definition of each pose's
conditional radiance fixed. Scalar SDR only. Let M(o,B) be the linear
result of encoded source-over with PM o and encoded backdrop B, and
B* the encoded view of the shutter mean. Each individual backdrop
view is Bᵢ. The single-view estimate P = mean M(oᵢ,B*) ignores the
alignment of ink and light entirely. Swapping the dark and light inks
in a synchronized half-black, half-white shutter should test this:
the independent per-pose response R = mean M(oᵢ,Bᵢ) changes by .255994
linear, P by essentially zero. R defines a **diagnostic phase contrast**,
not an owner-approved ground truth for the exposure level.

[Minimum control](colour.h): with m = min oᵢ, take
M(m,B*) + mean [M(oᵢ,Bᵢ) − M(m,Bᵢ)]. For static ink this gives exactly
P. For changing ink it differs from R by a scalar independent of the
permutation of the oᵢ. This preserves all phase differences. One
binary16 step in the original witness now changes 191.25 to 191.28.
On 32,768 synthetic eight-step streams, no range violation observed,
static discrepancy <6e−14 codes, phase error <5e−16 linear. But
258,029 views are nearly eight per stream. A single dark outlier
over otherwise white ink drops 255 to 219 instead of 241 by runs.
The range test uses the means over solid black and white backdrops.

[Limit](bound.h): any function matching **all** of R's permutation
differences must add one common shift c to each permutation. Let l
and h be the minimum and maximum R over permutations. For a convex
decode, sorting the ink and scaled backdrop in matching order gives
h, opposite order gives l: exchanging a reversed pair increases the
value since the increment for the larger ink is larger at the larger
backdrop. This reasoning assumes the ideal convex transfer, not exact
properties at rounded sRGB cut points or on device. Three complete
permutation checks verify the sampled extrema numerically.

The least possible maximum **linear** deviation from P is obtained by
centering [l+c,h+c] at P, then clamping c to [black−l,white−h] to
keep every ordering within the physically available range. For the
saturated synchronized witness the ceiling is already P: one phase
can reach 204.48 codes but the other cannot exceed 159.90 while
preserving the difference. The bound is .255994 linear, not half
that. The constraint was active for 7,464 of another 16,384 trials.
This minimax control rescues the single outlier to 243.65, **but**
doubling the light at one pose can decrease the output by 1.49 codes.
No decision to optimize that criterion follows from this study.

**Conclusion:** keep the near-static colour edit and the disjoint
moving mask as separate tests. A field key alone cannot cure a PM
transition. A universal pooled view throws away timing contrast. The
soft partition fails on translating detail; neither colour-only
alternative is a general replacement. Changing which invariant is
preferred is a design decision, not an implementation optimization.

## Is the one-step effect peculiar to the artificial pulse?

No, but **large cases are rare in this sample**. [Orbit survey](orbit.h)
on the authored W3d meshes, materials and animated camera, 320×180,
frames 0–95, CPU AgX as in [the Screen study](../screen/README.md).
Standard four positions and eight left times. One pseudorandom fixed site
per 20×20 tile plus the previous eight stress sites separately. At each
site posit either a uniform 50% veil or an opaque left half-pixel stroke
exposing just lanes 1 and 3. These are hypothetical local grey overlays,
not an estimate of how often an authored label changes. PM steps from
.25 to .25+1/4096 on poses j through 7. Same scene samples on both sides
of the edit; the only issue under test is sensitivity of the composite.

- At j=4 the uniform veil shifts a channel by more than 4 codes in
  7/13,824 tile observations, the stroke in 17/13,824. In every case
  exceeding one code, a channel darkens. A constant edit across all
  poses reaches only .06226. The seven possible change times are also
  screened separately. These are not independent observations.
- The largest stroke change at j=4 is (135,124), frame 20. The peak
  shift of 21.35 remains **19.60** under dense integration, with signed
  RGB change (−19.60, −6.19, +1.32). The same veil shifts 16.86,
  still 14.50 dense. These are not mainly spatial misses. Conversely
  at (166,129) f21 j=6 the 32.22 peak drops to 14.32 at dense space
  only and 9.10 at dense space and time. Do not quote the entire peak
  as a pure exposure discontinuity.
- [Dense checks](dense.txt) for six selected maxima intersect directly
  over the exposed part of the pixel, 1,597 shifted samples at each of
  96 midpoints. The overlay transition stays at the same physical time.
  Varying to 610 points or 48 times changes the measured jump by ≤.033
  or ≤.021 code, respectively. Same CPU film, no device rounding.

## Replay

From an admitted Linux CPU checkout run
`bash cpp/render/view3d/tests/placement/exposure/run.sh build`, then the
same script with the relevant stage. `motion.txt` is `check motion` at
2da93375b, `colour.txt` is `check colour` at ced5442fb and `limits.txt`
is `limits` at a65fed09c. Colour modes 0/1/2 are one-step edit, aligned
and opposed. Bound cases 0/1/2 are aligned, single outlier and one-step
edit. [orbit.txt](orbit.txt) is `check orbit` at 21deb90b5 and
[dense.txt](dense.txt) is `check dense` at 4dc8ca2be. `over4` means
strictly over four unrounded codes; `byte4` means at least four
after rounding. No production or hardware results.
