# Rejecting stroke subpaths before expansion

Private CPU study of **current opening-step picks**, not a revision
colour shortcut or temporal antialiasing. The [cold batch](batch.md)
takes expanded fills. This test starts earlier, from a valid immutable
sequence of authored subpaths, device transform, scene map and written
stroke style per draw. It can avoid expansion without looking at stroke
output or the previous picture. It does not skip checking input
validity, change package semantics, or prove that invisible motion has
zero effect between shutter samples.

## Why half the stroke width isn't enough

A six-pixel stroke has a vertex at (127.375,160) and endpoints two
pixels on either side at y=240 after scaling x by .2 and y by 4.
The join nearly reverses. A miter of length about 120 pixels is
allowed with limit 64. At (127,80) the opening sample sees entity 73
even though the centreline box plus radius starts at 157. Limit 4
loses the hit. Another path without an explicit Close has no such join
until its endpoints meet in **scene units**. Its device endpoints
needn't be close. The test includes a near-return on the same 24.8 grid
step. A separate diagonal of width 8 reaches a row at y=59 with square
caps that it misses with round ones.

## What the support proof covers

See [implementation](reach.h) and
[stock stroke](../../../cpp/curve/src/stroke.cpp). One component per
move, no continued drawing after Close without a fresh move. Keep
unproved components whole. Preserve order, transform to actual device
float first, and use **device radius** r = written device width/2,
not a local box dilated and then transformed. Take the min and max
over all placed control y values, padded by

    r × max(1, miter limit if miter, sqrt(2) if square) + 1/32 px

including both bounds after conversion to float. Query support is a
prefix count of requested four-pixel strip rows. Drop a component
only if this interval reaches none. Even a horizontal segment on a
strip boundary must stay if that row is requested. Never drop a
lateral edge by looking just at x. Retained components still go
through stock stroke_draw with the original local and device points
and scene map. Omitting another independent component cannot alter
their closure or the winding on the selected rows. For validation
only, **every** omitted component is also stroked separately and
its resulting bounds must miss the requested rows.

Domain: finite placed coordinates ≤16,384 in magnitude, width [.25,16],
limit [1,128], tolerance .05, ordinary IEEE nearest rounding without
contraction. The padding is specific to these bounds. This is not a
claim about arbitrary curves or near-degenerate floating-point input.

* The centre of each line join lies in the control hull. Closing
  adds a segment between two controls or snaps an endpoint to the
  first, also within the hull. Keep any curved path where different
  endpoints could round to the same grid step: snapping can move
  a handle. Equal endpoints don't trigger a snap.
* For a quadratic or cubic, require all legs to advance at least .25 in
  one common signed coordinate **within the curve** and the cosine
  between each pair of successive legs to exceed .999. No cusp: the
  derivative divided by degree has a Bernstein component of magnitude
  at least .25 throughout; even the cubic root check's scaled tolerance
  stays below 10⁻⁸ here. No recursive flatten split: the tightest
  cosine threshold is below .997 and the step bound from second
  differences ≤65,536 per coordinate is under 1,700 at .025. Thus
  samples are convex combinations with a monotone coordinate spacing
  greater than .00029, well above double evaluation error. These
  checks ensure that samples don't collapse at joins. Non-certified
  curves still take the full expansion; this proof does not replace
  any curve by a line.
* Normal offsets, round joins, dots and arcs reach r. Square corners
  reach sqrt(2) r. A crossing point emitted by the winding repair
  lies on the radius segment by its strict interpolation guard. A
  shortened straight-step join lies within the outgoing segment's
  first half, offset by r. For this branch the tangents aren't marked
  smooth: if their dot product could exceed 1 by rounding, the cross
  magnitude would be below 10⁻⁴ and same_tangent would have selected
  smooth instead. So the shortening parameter is nonnegative. Interior
  curve samples are smooth, adjacent equal line points are skipped.
* For the miter branch with unit directions u,v and k = u·v, the
  squared extension is 2r²/(1+k), tested against the limit squared.
  With limit ≤128, accepted denominators are at least about 1/8192.
  Unit directions here come from differences of distinct binary32
  endpoints or well-scaled derivatives; even the smallest binary32
  difference squared is normal in binary64. A generous 10⁻¹² absolute
  error in normalized squared lengths and dot products (a handful of
  binary64 operations) inflates the extension by less than .0001 px
  at r ≤8. Centreline evaluation and affine additions **after**
  placement are below .0001 px at these scales. Final binary32
  narrowing near 17,408 costs under .002 px. The extra 1/32 is
  deliberately loose. Retain the stock path outside this domain.

## Results and limitations

The test also puts the long miter with paint alpha 2⁻³⁰ over matching
opaque red. At the witness, adding it changes **neither** the four
RGBA floats nor the four sample alphas, but changes the correct pick
from 41 to 73. Do not use unchanged colour, rounded alpha or a prior
entity image to decide whether this draw matters. Additional controls
cover 1,935 nearly reversing joins across winding directions, explicit
vs open returns, limits and widths, plus fallback for a cusp, a possible
curve snap and an oversized stroke.

[Raw counts](reach.tsv). Synthetic 512×384, eight placements of 16
draws × 32 subpaths, mixed caps, joins, closures, kinks and sheared
cubics. Compare against both unfiltered batch and full fresh CPU
resolve. Each arm has the same fixed standard Hybrid64 configuration.
All supplied points are valid. The initial no-filter control failed on
no pre-expansion rejection; the square vs round test deliberately puts
the corner beyond a padded radius even after rounding to four-row
bands. The final checks all passed.

* A click per pose: 3,467/4,096 subpaths skipped; 145,280 → 45,547
  outline points; 96,343 → 30,410 segments in cold picking. This
  includes expanding all retained subpaths before answering; a cold
  click can then stop before flattening every draw.
* One 16×16 box per pose: 3,351 skipped, 415 fallbacks; 145,280 →
  48,961 points and segments. The guard leaves 1,059 of 8,856
  quadratic/cubic input verbs for the stroker. All 128 draw calls to
  the stroker still occur. The 1,660 subsequent interval events and
  28,080 batch comparisons do **not** decrease. This saves geometry
  work, not the actual winding tests for the requested rows.
* Distributed over all four-pixel rows: no skips or point savings.
  Avoid this selector for dense demand. Even on sparse cases it
  places all 32,312 input points first, tests bounds, walks the
  potentially dismissible verbs and does leg tests including square
  roots (8,212 curves examined for the box). The test materializes
  device paths per subpath, then copies retained local and device
  points into buffers for stock expansion. A retained subpath is not
  free. Rebuilding a full list just to run this probe isn't justified.
  No timing, allocation, frame throughput or natural incidence claim.

Columns after case: subpaths, placed points, retained for row overlap,
retained by fallback, curves examined, skipped subpaths, input curves
before and after, original and produced outline points, batch segments
and events, nonzero ID answers, nonempty stroke calls and retained
input point count, unfiltered batch segments and events, comparisons
before and after. Excludes fresh-reference and assertion work, including
per-omission expansion and counting input curves. The row prefix takes
97 integers here and is built once per selection. Caller-side validation
must remain independent: skipping a subpath is not permission to bypass
a refusal. This harness consumes already separated, independently
movable components, not an arbitrary path starting with a drawing verb
after Close.

Reproduce from this pin on the assigned Linux CPU:

```bash
set -e -o pipefail
d=perf/c11/pq_incremental
bash "$d/point.sh" reach
build/reach | cmp - "$d/reach.tsv"
```
