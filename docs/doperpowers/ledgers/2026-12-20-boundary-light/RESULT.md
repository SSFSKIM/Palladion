# Sparse boundary RGB: keep the area correction, not the scene mask

**Yes on the isolated part of this moving bar.** When the renderer
already has lit lane hits, use them by region and shade a missing
lit region once at that pose (`fill`). This more than halves RGB
RMS at 1080p, including an internal edge that the opaque silhouette
does not describe. It adds 4,432 material evaluations to 289,952
lane shades plus three shared dark constants, **not** another
scene traversal. When the lane colours do not already exist,
the serious comparator is one virtual shade per active lit region
per pixel across the shutter (`one`). It nearly matches the quality
at much lower shade count. No runtime win or preset change follows.

Private combined source `448966de6ab02d9451421bdc1c813ff1e99f12a9`
([methods and reproduction](README.md)). All controls passed,
coordinator's eng1 Linux run, C++20 -O2 -Wall -Wextra -Wpedantic
-fno-fast-math -ffp-contract=off. Raw receipt
`c4d71058b2da57cbc41cd55761ffcec8d027c955:docs/doperpowers/ledgers/2026-12-20-boundary-light.counts`.
Same poses throughout. The earlier `91ac35e04` sphere coverage
study, recorded separately at `76cce79c6`, is not an RGB run.
For the joint geometry, see
`6949fff17:cpp/render/view3d/tests/placement/silhouette/axis-result.md`.
Its plane equations explain both extremes below at the existing
poses, independently of the measured colours.

## Matched comparisons

All guarded pixels in the union of actual sparse cuts over the
eight R15 poses of each frame, W-3d meshes f50–52. The reference
clips the original triangles and integrates shaded polygons at
192 shutter midpoints. Units are continuous 0–255 codes after
AgX. Peaks are absolute RGB components. Byte counts are pixels
where any rounded component misses by **more than one**. Adjacent
signed-error RMS and peak use the union of both frames' sparse
sets where both pass the guard, with unchanged fixed estimates
when undiscovered. They are not restricted to persistent edges.

| width / arm | RGB RMS | peak | byte count | adjacent RMS | adjacent peak |
|---|---:|---:|---:|---:|---:|
| 320: 328 pixel-frames, 325 pairs | | | | | |
| fixed four rays | 1.84117 | 11.46596 | 99 | 2.01580 | 11.46594 |
| strict reuse or revert | 1.72875 | 11.46596 | 89 | 1.91372 | 11.46594 |
| fill missing region | .10148 | .53510 | 0 | .12522 | .53512 |
| one shade per lit region | .11471 | .53618 | 0 | .14362 | .53620 |
| clipped area R15 | .10129 | .53516 | 0 | .12495 | .53518 |
| 1920: 9,061 pixel-frames, 9,824 pairs | | | | | |
| fixed four rays | 1.36030 | 24.59472 | 1,772 | 1.51723 | 24.59471 |
| strict reuse or revert | 1.08227 | 24.59472 | 1,039 | 1.21738 | 24.59471 |
| fill missing region | .65463 | 6.25753 | 465 | .71677 | 6.30114 |
| one shade per lit region | .65790 | 6.25849 | 467 | .72145 | 6.32102 |
| clipped area R15 | .65463 | 6.25748 | 465 | .71677 | 6.30098 |

Both fill and one beat fixed on RMS and peak in each of the six
frame/width rows. These are sparse cohorts, not whole pictures.
They occupy .190% and .146% respectively of the two three-frame
rasters. If every other pixel remains identical, the **change**
in full-raster mean square error is knowable without evaluating
the untouched errors. For fill it is −.006415 and −.002071
code² per component, from n(RMS_fill²−RMS_fixed²)/(3×width×height).
Full-raster RMS itself, visibility in the finished animation and
cost of the unchanged path are not known from this.

## Which information helped?

* **Missing lights matter.** Strict fell back to the entire
  original pixel 254/328 and 3,716/9,061 times. In the latter
  subset fixed and strict have 1.47376 RMS with 799 byte misses;
  fill has .60071 and 225. The missing-light subset contributes
  88.12% and 52.24% of the respective net reductions in squared
  error, weighting each subset's difference of squared RMS by
  its count. At 320 f51 (109,174) the four rays
  never see floor. The actual opening has .01204446 floor area.
  R15 top mass is .5246543194, not .6. Fixed and strict green
  are 157.92525; fill 152.81110; one 152.83173; clipped R15
  152.80848; reference 152.80951. This is the independently
  [bounded square](../2026-12-20-temporal-light/AXIS-SQUARE.md),
  not the older four-ray temporal target.
* **It is not only silhouette antialiasing.** At 1920, 2,546
  pixel-frames have a mixed top/dark pose and no floor at any
  R15 pose. Fixed RMS/peak 1.65630/24.59472, fill .66912/5.40557
  and one .67831/5.42250. The largest fixed error of the whole
  panel, f51 (652,1048), occurs in this subset. A draw-only mask
  would keep the same coverage throughout. This subset accounts
  for 45.36% of the 1920 squared-error gain, **not** additive to
  the missing-light fraction. At that worst pixel the geometric
  analysis gives .077488 R15 lit-top mass while **every fixed
  lane misses the top throughout the shutter**. No temporal
  reweighting of those rays alone can supply the colour. At
  320 just one internal-only site qualifies; do not extrapolate
  that subset.
* **Unanimous lanes do not certify a constant region.** Of
  14,008 mixed guarded pixel-poses at 1920, 6,846 had four
  matching region labels. The 4,783 pixel-frames with at least
  one such pose go from 1.41107 RMS to .56481 with fill. This
  is why detection uses projected edges, not observed differences
  of lane colours or IDs. A single pixel can belong to several
  of these subsets.
* **The remaining peak is temporal.** At 1920, RMS versus
  high-order spatial integration on the *same eight poses* is
  1.29374 fixed, .86923 strict, .000181 fill and .03467 one.
  With those same eight poses even the high-order integral
  misses M192 by .65463 RMS and 6.25748 peak. At 320, fill vs
  clipped R15 is .001258 RMS; the latter misses by .10129.
  This is a stronger reason to avoid further light fitting here
  than the mere similarity of the total RMS values.

## A real regression, not just a count

Fill improves 7,375 sites and worsens **1,605** at 1920 (81 ties
within 1e−6). One improves 7,253 and worsens 1,727. At 320 fill
improves 317 and worsens 11, worst loss .06707. At 1920 f52
(694,996) fill is **4.03415 codes worse** than fixed in peak
error; one loses 4.08901. The fill loss also occurs in strict
reuse and in the internal-only subset. Only the opening R15
pose sees the top: its true area is .698583 but two of four
lanes hit it. The geometry bounds continuous top mass by
.03182–.03198, closer to the fixed .03333 than to the
area-weighted .04657. No policy should promise non-regression
at every pixel.

There is a direct check for cancellation using only the recorded
numbers. Call the clipped R15, fill, fixed and dense colours
A, F, B, R. In this 3,050-pixel frame

    max |F−A| ≤ √(3×3050) × .000191222 < .01830.

At the losing site take the channel and sign of F−R attaining
its peak. In that direction A−R exceeds even the **largest**
absolute component of B−R by >4.0158. Thus B−A, the spatial
sampling error, cancelled at least 4.0158 codes of temporal
error there. Replacing the reference by M96 could change the
loss by at most twice the frame's .020915 peak sensitivity.
The repair really removes a lucky cancellation. Across the
1920 cohort the cosine between the vectors B−A and A−R is
−.149 (internal-only −.217), from the three reported RMS norms
and the law of cosines. Do not add those component RMS values.

M96 versus M192 peak sensitivity is .00161 at 320 and .02251
or less at 1920. Centroid versus higher-order polygon shading
at M192 differs by less than .000049 and .00000064 respectively.
These are checks, not rigorous error bars. The area audit found
no missed mixed cells above tolerance over the bar rectangles;
max fraction discrepancy <6e−13. The support audit outside the
guard verifies projected areas, **not** visibility.

## Where the work went

Three-frame totals. Candidates share one geometry computation
in the experiment. A method used alone pays the whole discovery
and guard cost, not a share proportional to its admitted sites.

| work or population | 320 | 1920 |
|---|---:|---:|
| directed grid pieces | 10,342 | 60,834 |
| touched pixel-poses / completed uncut poses | 6,359 / 1,129 | 45,281 / 117,415 |
| union guards / declined / admitted | 936 / 608 / 328 | 20,337 / 11,276 / 9,061 |
| invalid among guarded | 0 | 0 |
| max one-frame key + area payload, bytes | 104,304 | 2,235,648 |
| actual fixed lane shades (admitted) | 10,496 | 289,952 |
| fill extra top / floor | 339 / 363 | 2,143 / 2,289 |
| one virtual top + floor shades total | 572 | 12,300 |
| shared ambient constants | 3 | 3 |

Fill needs .067 and .015 additional lights per existing shade
respectively, plus labelled reduction and the ambient term. One
uses the shutter-weighted top and floor areas and at most two
centre-direction evaluations per pixel at the existing j=4
pose. It does not require the baseline lane colours. This is a
replacement saving **only** if those evaluations can be elided
upstream. On top of an already shaded frame it costs more new
shades than fill at 1920, fewer at 320. Charge opening visibility,
map node overhead, edge sorting and retained region data too.
The test also pays substantial independent audit costs, notably
360,832 unshaded rejected-lane queries at 1920, neighbour queries
and dense clipping. No counter here is a latency measurement.

### The fill correction does not need a second complete pixel

There is a cheaper representation than the tested per-cell
eight-pose table. In one isolated pose let D be the common
side/end shade, nᵢ the count of fixed hits in lit region i,
Lᵢ their mean (or the virtual light when absent), aᵢ its area.
In exact arithmetic, using the unthresholded partition,

    fill − fixed = Σᵢ∈{top,floor} (aᵢ − nᵢ/4) (Lᵢ − D).

Both sides have unit opaque weight. This follows by expanding
the dark complement in each estimate. Uncut poses contribute
zero, so the *increment* needs only cut records and their
original region counts and light sums. Sum the weighted
increments into the existing linear exposure **before** film.
The prior eight-pose table, including 117,415 completed uncut
poses at 1920, was useful for the independent `one` comparison;
it need not be a production format for fill. Price retaining
or recovering those cut labels and sums, not just the added
material evaluations. A final RGB buffer cannot supply them.
This is an algebraic simplification, not another measured arm
or a bit-identity claim for the probe's sliver threshold.

## What transfers

The useful general interface is **visible region contribution**:
per time, partition rays by ordered visible layers and distinct
shading behaviour, integrate their premultiplied scene RGB and
weight, then use the existing film. Keep hard normal and material
cuts; do not pay for a diagonal with identical response on its
two sides. A sparse boundary reducer can compute the measures
when its visible partition is known. A missing positive region
must have a defensible colour source or fall back. These
observations do not require the bar, a particular clock, or a
new preset. A shared virtual centre direction is only justified
when the material response varies slowly over the region.

The cheap **proof of visibility** is *not* general. Only 35.0%
and 44.6% of discovered pixel-frames pass the scene-specific
floor, motion and other-draw bounds. At f51 (160,124), 320,
opening lane 2, the green top is at axial depth 8.041489021,
the upright opaque draw at 8.038340726, and draw 6 comes even
earlier. The guard correctly refuses. A projected area can be
right to machine precision and still describe the wrong light.

For overlapping objects, direct projection alone neither gives
visible ownership nor accounts for depth crossings. Even exact
marginal areas of two translucent layers do not determine their
overlap or order. Transferring this control requires an independent
way to prove a simple visible partition cheaply (for instance
conservative tile depth ranges plus swept bounds on possible
intruders), otherwise keep the original path. Charge the proof,
its failures and the cost of preserving normal/material labels.
For the admitted bar the next limiting error is the interaction
of moving edges with the fixed shutter clock, not smooth-light
accuracy. No timing, additional pose or device experiment is
part of this conclusion.
