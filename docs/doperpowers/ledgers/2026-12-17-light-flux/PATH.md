# A moving lamp behind the eight W-3d sheets

[Single CPU TU](path.cpp) at `3cf7f6000`, extending [the earlier
sheet study](SHEETS.md). This checks the single-axis alternative
to [2D windows](WINDOW.md), not a speed test. It targets **visibility
for arbitrary in-path seeks**, not the sparse whole-pixel optimization
in [POSTINGS](POSTINGS.md).

## What to reproduce

Reuse the positive-z W-3d sheet meshes and transformations, fixed
48×32 ground points, four opening poses f49 through f52, and
two-sided scalar transmission (1−α) per intersection. Eight sheets
per pose, five of them static and processed once. RGB numbers for
one receiver at a time: evaluate the existing GGX floor density
at one diagnostic lamp point, scale by .88² × 8 and transmission,
then the archived AgX and sRGB. This is **one point per edit**,
not 64 samples averaged into an area-light estimate. The exposure
and scale are common to every arm. There are no cards, opaque
casters, primary coverage, film shutter averages or production
shadow semantics in the comparison.

The lamp slides horizontally across the original .88 square,
x∈(−.1029,.7771), y=−.14709, z=5.4. Query one interior position
per x stratum in a permutation of 64 strata. All receivers use
the same lamp at each edit. Add three declines: x displaced .41
left of the window and .53 right, and the x of stratum 32 with
y shifted −.29 (inside the window, outside the path).

## Construction and controls

1. Use indexed and seam-paired topology, clipped silhouette binning
   and the projected floor-corner count from the archived raster
   control. At the left end of this line obtain the initial count
   by one signed query per draw-site. Each segment that crosses
   the line contributes at most one interior event with x, draw
   and signed count change. No pair intersections to discover.
2. Merge the eight streams for each receiver-pose by sorting their
   union once. Apply equal-x changes together; emit left endpoint
   and transmission for each new joint tuple. Compute transmission
   in original draw order, **not** by dividing out old factors.
   Query by predecessor. A different light colour or intensity
   needs no shadow change. An opacity edit would need tuple data
   and recomputation; a moved receiver or changed blocker does not
   have coverage merely because its lamp still lies on the line.
3. Compare to independent all-hit BVH rays and to the archived
   signed profile queried individually and in a 64-stratum batch.
   Both use static-draw sharing. Also compare a specialized one-shot
   batch that shares the line extraction but skips sorting: add
   each event to the first affected stratum, then prefix eight
   count channels. It knows all positions up front. Validate every
   count, not just the product. Fresh and indexed values share
   downstream double weighting, shading and display code. The
   extra joint counts stored alongside the index are for the audit.
4. Reject outside-path samples and charge fresh rays for them.
   Their reference **is** the fallback, not an independent second
   validation. For negative controls force the first interval
   everywhere in-domain, and extend the nearest end or ignore
   y motion on declines. Re-evaluate the actual new lamp with
   that stale transmission in each case.

The input `perf/tools/w3d/src/w3d.cpp` blob is
`55da1ea0c2c92259df459bdbf7563c612a9e3ca3`. Use the
`geometry.inc` and `draws.inc` extractions in [run.sh](run.sh)
with an isolated external scratch include directory. Compile
`path.cpp` from this directory as one C++20 TU, -O2
-fno-fast-math -ffp-contract=off, assertions enabled. Invoke
with no arguments from the repository root for the film tables.

## [Observed](path.txt)

**Promote joint path records for unpredictable repeated seeks on
a fixed line. For one already-known batch compare a direct scatter
first. Never infer that unchanged shadows imply unchanged output.**

The one CPU build and invocation passed. Independent all-hit rays
and signed queries agreed on all 1,671,168 in-path per-draw counts
after static sharing; 226,708 involved more than one intersection.
In the fully expanded 1,536 × 4 × 64 = 393,216 seeks every joint
count vector, transmission word, RGB double word and 1,179,648
packed channels agreed with fresh. All 393,216 transmissions
were positive. This rules out sparse lamp-off patches here.

* Holding the left count tuple while re-evaluating the moved
  lamp gave wrong RGB at 67,005 seeks. Between **adjacent x**
  positions the tuple changed only 2,461 times over 387,072
  pairs. But **20,349 of the 384,611 unchanged-count pairs
  changed RGB**. In the separate shuffled seek order 316,991
  pairs changed RGB overall.
* All 18,432 unsupported queries declined. Extending the first
  interval left was wrong at 1,125 sites, the last right at
  1,194, and staying on the line despite y motion at 632.
  Together 2,951 different RGB triples relative to the correct
  fallback at those sites. The fallback used 78,336 draw rays,
  2,561,064 boxes and 308,739 triangles after static sharing.
  These misses were deliberately injected, not incidence rates.

### Work paid before a hit

Cold shared preparation: 3,041,511 pairing probes, 95,951 boundary
comparisons, 11,788,032 logical topology bytes. For the 17
draw-poses, 1,965,376 face classifications, 2,953,328 edge
groups, 1,492,436 polygon-vertex visits, 171,041 site candidates.
Anchor raster: 197,068 sign evaluations, 14,778 projected edges,
1,127 row visits, 838 updates plus 26,112 prefix slots. The
signed profiles total 55,692 segment handles and 654,432 logical
bytes including directory, excluding referenced geometry. These
numbers describe a **window** solve. A line-only implementation
could narrow its discovery; this one did not. The diagnostic also
builds the fresh BVHs, not needed by the signed hit branch but
needed here for comparisons and declines.

Extra line construction: one signed start query per profile
(26,112; 55,692 candidate tests) plus another 55,692 segment
probes, 2,543 events after expanding static copies, 829 sorting
comparisons and 34,167 transmission multiplies. Maximum three
events per site-pose. 4,179/6,144 site-poses have constant counts.
8,687 records in total: 163,572 B modeled as a flat (x,double
transmission) array plus 6,145 uint32 offsets; **292,784 B** actual
record vector headers and capacities before allocator overhead.
Add 277,984 B logical count payload if retaining audit tuples;
also charge test truth arrays, construction vectors and scratch
in this probe. None of these sizes are process high-water marks.

### Warm alternatives on the same 64 requests

* Fresh all-hit: 55,089,770 BVH boxes, 6,705,470 triangle tests.
* Retained signed profile: querying separately took 3,564,288
  stratum tests versus **166,824** in the archived generic
  batched path. Both processed 1,671,168 per-draw slots after
  static sharing, before transmission and final shading.
* Joint tape: 151,546 binary-search loop iterations (equality
  and order tests), plus admission, address and transmission
  loads for all seeks. No per-edit intersection, resort or
  transmission product. With at most three events, even a
  linear test of **every** event for every position would be
  only 162,752 comparisons. The win to pursue is eliminating
  work before lookup, not tuning binary search.
* A stronger single-batch control shares the start and segment
  construction, but needs just 2,543 first-stratum checks and
  2,507 delta additions instead of event sorting and searching.
  This implementation then scans 393,216 eight-count tuples
  and checks them against truth. It does not separately shade
  that control. A direct batch can recompute transmission only
  at changed strata and stream the results; retaining every
  double for later random access would cost 3,145,728 B and
  would still answer only the preselected 64 positions.

The lamp direction, geometric attenuation, GGX and film still
need evaluation per requested result. No conversion between unlike
operations or speed claim. The fixture tests one horizontal track,
one grid and four poses, not arbitrary directions or temporal
interpolation of masks. The code skips equal-count transitions,
declines exact stored boundaries and uses ordinary double arithmetic.
It is not a robustness proof on grazing, coincident or near-equal
contacts. A real exact implementation needs consistent ownership
and robust predicates or direct replay when uncertain.
