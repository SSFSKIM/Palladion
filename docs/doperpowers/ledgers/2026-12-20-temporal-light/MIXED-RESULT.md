# Not every apparent lighting failure needs more light samples

**Keep the fixed four lanes and R15 as the common comparator.**
The next useful information is *when* a ray changes visible
surface, including a hard normal edge **inside one opaque draw**.
Expose missing lit states separately. A duration can repair a
known background but cannot supply the colour of an unseen torus.

[Raw output](mixed.counts) from the advisor's serial eng1 Linux run
of [mixed.cpp](mixed.cpp) at `d10be0eb90fbe4602911d36c8f158724e6fc8991`,
same geometry, AgX data and [build settings](README.md) as the
[interior comparison](RESULT.md). Controls passed, no preemption.
No production edits, new preset, GPU result or timing claim.
[Definitions and controls](MIXED.md). The five sites were selected
to discriminate failure modes; they are **not** a validation set
for ranking clocks across a shot.

## Four fixed rays, denser time, real colours

Peak absolute RGB component error in continuous 0–255 codes after
film, relative to the same rays at 24,576 temporal midpoints.
The axis is 320×180; the other four are 1920×1080. Mesh only.

| frame (x,y) | U8 | U8C | R15 | R15C | Mid8 | M96 | M192 | M1536 | dense phase gap |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 11 (800,405) | 2.95870 | 2.95870 | 2.95870 | 2.95870 | 2.95870 | .81115 | .18287 | .06104 | .000014 |
| 51 (936,405) | .87476 | .86480 | .86628 | .86562 | .86340 | .02510 | .02510 | .00279 | .000009 |
| 52 (936,405) | 6.93876 | 1.18972 | 2.38655 | 2.14232 | .62263 | .05793 | .05794 | .02229 | .000045 |
| 51 (109,174) axis | 2.91852 | 2.21561 | 1.17190 | 1.12359 | 2.93663 | .03990 | .03961 | .01571 | .001487 |
| 17 (810,365) | 1.85889 | .00706 | .05579 | .00103 | .01420 | .000099 | .000025 | .0000004 | .001198 |

**Nested counts can agree for the wrong reason.** At (936,405)
M96 and M192 differ by only .00000721 at f51 and .00001894 at
f52, yet miss the denser result by .025 and .058. Both assign
the same fractions: f51 has 5/96 or 10/192 empty on lane 0;
f52 has 2/96 and 45/96 on the two occupied lanes (twice those
numerators at M192). At the axis the same issue occurs with
normal regions, not occupied time. Conversely the two dense
phases can differ even on smooth drift: at f17 the phases
have different mean times and M1536 is already very close.
Neither diagnostic bounds unresolved events.

## What R15 missed

* **f11: no light observation.** Only lane 3 sees the torus,
  a front and a back hit for 360/24,576 of the shutter. This
  makes the mean fraction .003662109375. All five eight-pose
  arms see only background; not a single shade. The entire signed
  error (−1.33331, −2.95870, −2.42707) is missing dwell. The
  earlier 3.14157545 green miss against M192 reproduces; M192
  overestimates green by .18287. No weights on the eight
  observations can fix this. Detection **and** a colour source
  are necessary. This case alone rules out relying on observed
  stack changes to trigger the search.
* **f51 at 1920: no *empty* observation.** Only lane 0 clears,
  for .05061849 of the shutter. Every eight-pose arm sees the
  pair on every lane. R15 green misses high by .86628, of which
  +.86122 comes from dwell. The within-state error peaks at
  .00746. Here a missing state does not mean unknown shading:
  the empty scene contribution is exactly (L,w)=(0,0).
* **f52: misweighted states.** Two lanes stay empty. Lanes 1
  and 3 see the pair for .01985677 and .46866862. R15 gives
  1/15 and 7/15. Its +2.38655 green error decomposes as
  +2.39819 dwell, −.00250 specular and −.00914 other.
  Holding the per-lane state colours and granting dense
  durations reduces peak to .01604. Mid8 wins the uncorrected
  comparison *despite* missing lane 1's pair; excess duration
  on lane 3 partly compensates. On the f51→52 transition the
  signed R15 green error grows by 1.52027, not the sum of peaks.
* **Axis: all lanes report [3] throughout.** Draw and facing
  dwell are exact to numerical noise. Nevertheless R15 misses
  red by +1.17190 (+.35715 specular, +.81475 remaining);
  U8C even reverses the sign to −2.21561. The [analytic
  face split](AXIS.md) identifies four top-to-side crossings
  and gives a same-shade correction bound. The earlier normal
  check rightly excluded this site from smooth interiors.
* **f17 positive control:** the same torus pair persists on
  all lanes. U8 red misses by −1.85889 (−1.90424 specular,
  +.04535 remaining). R15 reduces that to −.05579 and cubic
  weighting to −.00103. Perfect dwell would do nothing here.

## How much information would suffice at (936,405)?

The strict per-lane oracle prints `missing` when *any* required
state is missing. Consider instead a weaker **single scalar**
oracle: keep the sparse average colour of all observed torus
pairs together and grant just the dense *total* pair fraction.
The pair always weighs .75 in scene light. Multiplying both
premultiplied light and weight by dense fraction / sparse
fraction leaves the AgX input unchanged. For background B,
sparse output C and that ratio r, the new display-linear output
is exactly B + r (decode(C) − B). Here B is decoded from
(.05,.05,.06); C in [0,1] is (ref + dwell + specAfter +
otherAfter)/255 from the receipt. Encode once and subtract ref
in code units. This is algebra on the printed measurements,
**not** an extra run or the probe's per-lane oracle.

| site and arm | r | corrected signed RGB error |
|---|---:|---|
| f51 R15 | .98734538 | +.02051, +.01451, +.01443 |
| f52 R15 | (.01985677+.46866862)/(8/15) | +.01686, +.01206, +.01185 |
| f52 Mid8 | (.01985677+.46866862)/.5 | +.00623, +.00406, +.00403 |

R15 green error change across the pair would be about −.00245.
There is **no** such ratio at f11. Nor does this handle a change
between two equally opaque materials or normals. Cancellation
between rays is contingent; these small residuals cannot certify
a pooled estimator elsewhere. A silhouette-area measurement
over a pixel square is not this oracle's four-ray duration.

## Cost and next comparison

All five R15 queries together charged 40 pixel-poses, 590
candidate faces, 2,360 triangle tests and 170 shades; R15C
shares the inputs. The M24576 reference alone charged 122,880
pixel-poses, 7,405,044 triangle tests and 513,764 shades; phases
reuse those rays. Maps and extra film evaluations are analysis
work. There is no cheap dense oracle in these counts.

A targeted comparison should charge for finding possible
between-pose events even where every stored lane is empty.
Compare a geometric duration estimate with the scalar control
above, pay explicitly for a new hit pair at a missing bright
state, and retain a separate normal-region control on the axis.
A closing search alone can still miss a short interior pulse.
Keep the sample positions fixed: the independent translated
patterns in `e27eaa00b:cpp/render/view3d/tests/placement/silhouette/balanced.md`
both worsened moving 1080 silhouette RMS by over 11%.
None of this estimates full pixel area, native pixel-rate
attributes, overlays, cards or native rounding.
