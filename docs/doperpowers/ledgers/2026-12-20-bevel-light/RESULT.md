# Hard bevel: use footprint in lobe widths, not a resolution flag

**Use the covariance pair as the low-shade comparator on this
1080p footprint. Use sections for this preview footprint, or at
either size when the higher accuracy matters.** The pair removed
all 1,613 continuous errors over one code at 1080p, but left 138
of 175 at 320. Section integration brought peak error below .017
at both sizes. The signal that separates the two cases is how
far the normal moves **within one clipped region relative to
the GGX lobe**, not the number of pixels in a frame. The two
panels do not establish a universal threshold.

Private source [b139f0d6c](README.md), exact commit
`b139f0d6caa99247d02ee36b07d700818efd7501`. All controls passed
on the coordinator's eng1 C++20 CPU run. Receipt
`2f34c185dcbf7ed3c55f931fb07f2efac6f56e46:docs/doperpowers/ledgers/2026-12-20-bevel-light.counts`.
The controlled glossy normal edit is from the
[earlier study](../2026-12-20-region-light/RESULT.md), **not**
the authored stock material. Same eight R15 poses, original
guard and original brute clipped spatial integral. This is not
the expanded packet population, a continuous-shutter estimate,
a rerun of the decision gates, or evidence of device speed.

## Recovery and cost

Errors in continuous 0–255 RGB codes after film. Counts over one
refer to the maximum absolute component per pixel-frame before
and after byte rounding. Adjacent signed-error RMS is on the
intersection of guarded discovered sets, **111** and **2,241**
pairs, not the union used in the earlier packet analysis.

| width / reconstruction | top shades | RMS | peak | over 1 / byte | adjacent RMS |
|---|---:|---:|---:|---:|---:|
| 320, 328 pixel-frames | | | | | |
| pixel centre | 1,348 | 14.75509 | 71.98114 | 175 / 169 | 17.63909 |
| area centroid | 1,348 | 10.46398 | 44.67620 | 175 / 175 | 12.42021 |
| covariance pair | 2,696 | 3.75477 | 14.13657 | 138 / 130 | 5.65332 |
| quadratic fan | 8,088 | 1.17150 | 5.90100 | 87 / 66 | 1.65350 |
| sections | 21,612 | .00334 | .01606 | 0 / 0 | .00477 |
| 1920, 9,061 pixel-frames | | | | | |
| pixel centre | 27,472 | 1.04066 | 10.50294 | 1,613 / 1,295 | 1.03147 |
| area centroid | 27,472 | .97791 | 5.51308 | 1,486 / 1,209 | .98448 |
| covariance pair | 54,944 | .08394 | .45196 | 0 / 0 | .09127 |
| quadratic fan | 164,832 | .04729 | .26284 | 0 / 0 | .05162 |
| sections | 221,856 | .00138 | .00719 | 0 / 0 | .00162 |

At 1080p the pair's per-frame peaks are .31524, .36089 and
.45196. On just the 5,866 pixel-frames with top contribution
its RMS is .10432 vs .00172 for sections. At preview the 245
lit sites give 4.34447 vs .00385. The maximum adjacent jumps
for pair vs sections are 14.1582 vs .01135 at preview, .36084
vs .00641 at 1080p. The fan is a genuine intermediate quality
point at 1080p, but sections cost only 1.35× its top evaluations
there, versus 4.04× the pair's.

**Not pointwise dominance.** At 320 f52 (108,172) the centre
misses blue by −71.9811, the pair by +12.3891, the fan by
+2.0202 and sections by +.01119. At 320 f51 (109,174) the pair
is actually 3.401 codes worse in peak error than the centre.
At 1920 the pair improves 5,599 sites and worsens 266 compared
with centre, worst loss .22765. The remaining sites are tied
within 1e−6. Sections can also lose: by up to .00301 / .00189
vs fan at the two scales. At 1920 f52 (702,985) the fan's peak
is .000307 and the section peak .002195. A small quadrature
residual is not an assertion of exact agreement.

**Work comparison.** High-rate brute bevel lighting alone used
12,521,472 / 12,138,240 evaluations, four fifths of the reported
two-rate totals. Sections used about 579× / 55× fewer and
the 1080 pair about 221× fewer. These are **not speedups**:
brute is an accuracy control, the fan is a practical comparator,
and none of those counts pays for visibility. Keep the common
2,078 / 30,543 floor lights, dark constant, geometry, area
reduction and final film. The pair needs a centroid, covariance
and gradient. Sections pay vertex projection, knot sorting,
11,957 / 304,132 edge tests, two edge intersections and one
Jacobian-weighted location per top shade. They average 16.03 /
8.08 top shades per active pose, max 30 / 12. Peak change between
the two brute spatial rates was .000029 / .000704 codes; this
is a sensitivity check, not a bound on the true integral. All
areas agreed within 5e−13, tilt identities within 2e−14.

## What separates the two workloads?

Let k=.16 X/e be the [normal slope coordinate](sections.h)
and α=.20²=.04. When the half-vector equals the bevel's central
normal, D(k)/D(0) = [α²(1+k²)/(α²+k²)]². Thus half height
is at |k|/α=.6443, not one pixel or a fixed normal chord.
Actual view and half-vector shift the peak. Compare two
quantities already available to the reconstruction:

* W = (max k−min k)/α on the **clipped** polygon. This needs
  only vertex extrema: k is linear fractional with denominator
  of one sign. It is the number of slope scales crossed.
* ρ = √(gᵀΣg)/α, using centroid slope gradient g and screen
  covariance Σ. This is the spread matched by the pair in
  the linearization, not the full range. The pair samples
  at the mean plus/minus one projected standard deviation;
  it does not preserve the shape of a broad slope distribution.

The existing counters distinguish the footprints without any
new pose or additional test. The section code splits each
positive knot span of normalized width w into ceil(w) panels.
At 320 the 2,652 spans required 7,204 panels across 1,348
positive top polygons. Thus the **mean W exceeds 3.376** and
is at most 5.345 up to negligible discarded knots. Each top
lies in k∈[−.16,.16], W≤8. Consequently at least **373**
positive poses exceed even the 1080 upper limit of 1.61 below:
1,348×1.61 + 372×(8−1.61) < 7,204−2,652. Every preview top
was clipped. At 1920 all 73,952 spans used **one panel each**;
18,764 of 27,472 active tops covered the entire square. One
panel per span alone would not bound total W.

### Independent bound for the 1080 footage

In the original guarded domain, at the top plane, −e≤X≤e
and 2.30<Y≤3. Let h=3.2−float(.04), a=7.5/√60.25, b=2/√60.25,
θ the camera azimuth, E the eye. For unnormalized ray R,

    q = −Rz = h/[a(7.5−X cos θ−Y sin θ)+b h],
    g = (.16/e)/(f q) (−h sin θ, h b cos θ−a(X−E.x)).

These follow by differentiating the horizontal-plane intersection
with screen y increasing downwards. Using .915≤sin θ≤.940,
.342≤−cos θ≤.403 and f=247.27298×width/320 gives
.5235<q<.594. At preview the component magnitudes are enclosed
by [.157,.184] and [.149,.202]; at 1080 divide both by six.
The untrimmed unit-square linearized ρ is therefore about
1.56–1.98 at preview and .26–.33 at 1080. For a clipped 1080
polygon, even **W** is at most (.184+.202)/(6α)<1.61 since
the line between any two points stays inside the top.

For a uniform convex polygon the density of a linear projection
is a concave piecewise linear chord length. Rescale the projected
support to [0,1]. Such a density is a nonnegative mixture of
triangular tents (one per slope drop plus the affine endpoints).
A normalized tent with apex r has second moment about 1/2 of
1/12−r(1−r)/6 ≤ 1/12. Thus even after clipping, linearized
ρ at 1080 is ≤1.61/√12 < .465. This is a spread bound, **not**
a proof of the measured colour error.

## Routing implication

For this known one-dimensional field, use projected slope span
and covariance relative to roughness, not a preview/production
switch. The narrow 1080 regime supports the pair as the low-cost
choice and sections as the precision choice. In the broad preview
regime the actual high-quality fallback is sections. The test did
not log per-site W and ρ jointly with losses; it cannot set a
universal crossover, establish that every narrow sliver needs two
samples, or claim every wide patch is bad. It also did not measure
a mixed per-pixel policy. A small, remote lobe or tiny visible mass
can change the benefit even at the same W.

Transfer requires a known smooth dominant variation direction,
an actual visible polygon, a well-conditioned section map and
slow variation along each chord. General curved normals may vary
in both directions; textures, changing light visibility, grazing
views or a second independent lobe may need true 2D integration.
The shortcut does not address temporal aliasing, missing geometry
or a failure to identify the material. No new preset or arm.
