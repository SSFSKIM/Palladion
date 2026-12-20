# One visibility query per pose, not per pixel

[Batch](batch.h) changes discovery only. **All** visible parts are
returned in the old order, including pieces that would not fit in the
previous shading budget. No relight, material, motion or edit label
enters this decision. CPU analytic experiment for NovaZeeke’s Japanese
Classroom, Mitsuba version by Benedikt Bitterli (CC BY 3.0); retain the
conversion and full licence from `01fd2283d:perf/c11/library/classroom/`.
The [same geometric and numerical limits](../2026-12-20-classroom-moments/GEOMETRY.md)
apply. This is not a hardware culling rule.

## Why move the discovery step?

Previous receipt
`a2146c97a:docs/doperpowers/ledgers/2026-12-20-classroom-moments/pairs.counts`,
summed over five **pair workloads**, not distinct frames:

* 69,958 cone queries visited 50,647,724 BVH boxes and 16,156,783
  triangles for 671,169 nonempty triangle apertures. The separate
  opening/fallback rays visited another 24,499,154 boxes. Fixed R15
  rays visited 156,458,422. Box counts alone omit 1,318,748 polygon
  splits, ordering, temporary lists and all shading.
* Solver refusals: zero. Of 2,867 poses over four owners, banking
  saved 858 and 2,009 used fixed lanes. Of 125,376 returned parts,
  112,641 were shaded as centroids. Peak per-pixel sum of absolute
  per-face errors vs the independent z-buffer was below 2.48e−13
  in mass and 2.81e−13 in first moments on accepted poses.
* Of those 112,641 parts, 185 were marked hidden by the local
  face-list test, 1,749 by nearest-ray checks and 151 by both.
  Thus 34 local-only and 1,598 nearest-only, not 1,632 lost
  contributions. Neither test selects the colour or the weight.
  Both can be numerically delicate on slivers. The new audit
  measures their disagreement **mass** before budgeting.
* The opening-plus-area control improved phase-integrated squared
  error for 88/88 static and 352/352 moving half-plane cases. Mixed
  RMS .006146 static, .004823 moving. Not pointwise dominance: at
  speed −.5, normal (1,−2), normalized phase .46855545 the error
  changed from +.000821 to −.018768. These synthetic cases test
  the two-owner ideal, not the overflow rule or discovery cost.

## Span discovery

For each nonopening pose take the bounding rectangle of the requested
sites and traverse the retained BVH **once** against its outer four
walls. Each surviving triangle produces five full-image affine forms:
three ray/edge signs and the reciprocal near and far depth conditions.
The spatial domain is pixel-relative only in the narrow phase.

For form A X + B Y + C ≥ 0, a pixel (x,y) can contribute only if

    A x + B y + C + max(0,A) + max(0,B) ≥ 0.

Intersect these necessary half-lines in integer x on each row. Expand
before solving by 1e−10 times (maximum absolute world-form coefficient
plus absolute bias). This accommodates the different rounding of global
and local ray evaluation in binary64: both use the same world normal,
the ray offsets are bounded by one, and the dot products, slopes and
pixel-scale additions incur errors on that coefficient scale. Divide
only on a bracketed crossing. A shallow slope may admit extra pixels.
This is engineering padding, not directed interval arithmetic.

Emit one linked start record per surviving span (source ID, exclusive
end, next). Each row sweeps its own active list. Expire before adding
starts; pass through holes without making any local solves there.
At a requested pixel, rebuild the original **local** aperture for
each active ID. The maxima need not coincide at a single corner;
false positives cost local tests, not extra coverage. Keep the
original sort and per-face subtraction. No scan order enters the
budget: write results back by the input site index.

## Accounting and negative checks

* `batchDiscovery`: rectangle slots including holes; triangle setups,
  row attempts, gate evaluations, successful spans and their full
  lengths, expiry checks and actual local tests. `momentGeometry`
  now counts BVH work **per batch** and face builds **per site**.
  A changed number of sort comparisons is legal because insertion
  order changes. Opening and fallback rays remain separate.
* Peak queue payload charges slot, span and active-index capacities.
  Peak output counts the vector of lists and allocated part storage
  for one pose before handoff, not a second copy if moved onward.
  The solver's face payload, downstream shutter queues, allocation
  overhead, temporary fragments and static BVH are distinct. The row
  sweep is serial within each row. No claim about native speed or
  full-frame scaling of a single rectangle over very sparse sites.
* `batchReplay` runs the full old per-pixel solver outside the
  estimator. Require the same refusal and aperture totals plus
  per-site count, order, face, **bitwise** double mass and centroid,
  and the local hidden flag. A disagreement fails rather than
  borrowing old answers. `batchTags` casts one further nearest ray
  per returned part and reports counts, unweighted mass, and largest
  mismatch with time, pixel and IDs. This includes old overflow
  parts and is not the former accepted-only population.
