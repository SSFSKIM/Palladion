# What happened when the shutter shared shades?

**Test opening colour independently of picking.** In the five private
CPU jobs, replacing later point fallbacks with area measurements
removed a large error. Merging unequal views to make room for them
changed no rounded endpoint here. But only the early crops contain
metal; this does not establish glossy accuracy in general.

Source `f9450f8e8`, receipt
`49fadbc45:docs/doperpowers/ledgers/2026-12-20-classroom-pool/pairs.counts`.
[Classes and failure cases](PIVOT.md). NovaZeeke's Japanese Classroom
via Benedikt Bitterli (CC BY 3.0); retain the adaptation notice at
`01fd2283d:perf/c11/library/classroom/LICENSE.txt`.

## Paired work, including the repeated frame 59

| Start | All owners¹ | Exact joins | Unequal joins | Exposures using unequal joins | Paid shades | Paid metal shades |
|---|---:|---:|---:|---:|---:|---:|
| 58 | 24,655 | 839 | 0 | 0 | 23,816 | 23,379 |
| 59 | 25,963 | 689 | 70 | 13 | 25,204 | 20,696 |
| 65 | 33,994 | 717 | 634 | 69 | 32,643 | 0 |
| 77 | 38,761 | 721 | 1,792 | 186 | 36,248 | 0 |
| 89 | 41,979 | 747 | 1,231 | 149 | 40,001 | 0 |

¹ Four fixed opening shades plus one per later positive-area owner.
165,352 − 3,713 − 3,727 = 157,912 across 9,994 pixel-frames. No
compulsory or optional reversions, no detected side reversals. The
39,976 opening queries are separate from the later visibility work.
No hardware timing inferred. At most 70 unequal joins could involve
metal: the receipt counts metal shades, not which ones were merged.

* `poolExposure` compares integrated RGB (both colours), alpha,
  target mass and gain. Worst component change <5.56e−16 for exact
  sharing, <2.27e−11 for unequal views. Neither stage changed any
  rounded base, coral or edit result (`rounding`). Across whole
  crop pairs, unequal views changed the displayed edit jump by
  <6.78e−9 codes at worst (`score jump R15pool views`).
* The original dielectric edit reconstruction and the separate
  fixed-direction illumination reconstruction each agreed with
  their own reshades to the rounded code. The latter used 59,650
  additional bytes for 2,069 mixed and 7,925 single-mesh fields
  plus 319,808 bytes for original RGB and coverage. It changed all
  records including 4,883 with no eraser. With yaw, 9,887 disagreed.
  All three extra illumination evaluations per hit use the **paid
  representatives**, not every underlying owner.
* The synthetic metal fails equality even with small offsets:
  2.7252e−5 linear error at u=.00025, .99928 at u=.05. Reorienting
  the first dark face at the mean would introduce .002907 in the
  separate side control. These are counterexamples, not crop errors.

## Where to spend the next samples

The 2,852 preselected target jumps give edit RMS .295065 vs .700875
for the prior budgeted moments and 1.316829 for fixed R15. Count
a site if any channel's rounded edit-jump residual exceeds one level:
148 vs 248 vs 635. Use summed component SSE divided by 3×2,852
before the square root. Isolating the four opening rays relative to
clipped R15 gives .243136 RMS; the R15 clock against M192 contributes
.148723 (24 such sites). These are signed-vector differences before
squaring, not additive RMS or an error floor. On the last three
pairs the split is .250361 vs .089811; on the first pair the opening
term is negligible. An all-area opening still needs its own shade
budget and independent first-hit queries.

For this camera, within one pixel and one R15 exposure, unit rays
at any two subpixel centroids differ in chord length by at most
√2/focal + (14/15)(11π/180)(1.5/240) < .001971 in the analytical
model. Normalization on the unit-depth image plane is 1-Lipschitz
(the derivative norm is ≤1 along each segment). Only tilt rotates
the camera, with smoothstep derivative ≤1.5. Translation changes
ownership, not the ray at fixed screen coordinates. This scale makes
one representative per key worth comparing with selective merges,
but does not bound GGX or post-film error. A full-area opening member
has **half** the weight of a later member at equal coverage; both
mass and vector sum must reflect it before merging.
