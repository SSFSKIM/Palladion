# Coverage on the unmodified W3d mesh shot

**Use silhouettes, normal jumps and actual changes of visible layer order
together.** Correct opacity alone produced a 33-code colour error. This
is evidence about what must be represented, not a recommendation to run
the full CPU algorithm in a renderer.

This experiment restores the authored broad materials. It changes primary
sampling only, not scene lighting. Use the [cones study](../cones/README.md)
for the shared geometry, CPU film and quadrature conventions. No cards, GPU
or binary storage in this model. No production change.

## Boundary experiment

Two projected triangles sharing an edge are locally on opposite sides
when their orientation signs, expressed relative to a common edge
direction, differ. Skip such interior edges, not silhouettes or open
boundaries. Keep projected folds even for translucent draws: both layers
can appear at once. Opaque back faces do not contribute. Pair by original
indices first; stitch only unmatched edges by exact input positions within
each rigid draw. This uses the seam idea also studied for secondary
visibility in the separate light-flux experiments (037a5290a). It does
not assume a constant depth order across surface intersections.

At each shutter pose, bin a segment by the x interval reached on each
pixel row. For touched pixels, split the unit square by the supporting
lines. Integrate one ordered visibility and lighting sample at the area
centroid of each convex piece. A line extension can over-partition, but
cannot merge two regions it separates. No invisible-area guarantee:
a depth-order crossing, untracked normal break or change in shading
inside a piece can still invalidate a representative. W3d-specific
assumption: the near/far clip planes introduce no in-frame contours.
At an unmarked pixel-time, leave the four standard samples unchanged.

- A two-line hand case recovers a vertical strip of width .08, first
  x moment .0032 and triangular overlap .0032. Four lanes missed all
  three. The initial uncapped study (1f117c2f2) reached 2,481 cells in
  one f17 pixel-time and stopped above 4,096 on f51. The replacement
  refuses >8 cuts or a split requiring a 17th cell. It retries the
  entire pixel-time on a 4×4 grid; original and partly integrated
  coverage are never mixed. This bounds integration, not bin storage.
- The initial index costs 74,266,103 arc sort comparisons plus seam-map
  construction. 8,350 unmatched arcs yield 1,919 further pairs. The
  stored 1,492,422 edges cost 29,848,440 bytes plus input geometry.
  Eight left endpoints require 7,947,552 orientation and 11,939,376
  edge tests per frame before projection. This is an expensive control.
- `pilot.txt` (6aefee989) compares estimates, **not** reference errors.
  4,962–5,285 of 57,600 pixels were marked at least once. 279–467 changed
  by >1 code despite the four lanes having the same visible draw set and
  layer count within each marked pose (not necessarily the same triangle,
  order, colour, or state over time). `missedGroups` counts such uniform
  pixel-times that became mixed using the replacement. `base` and
  `extra` are rays, triangle attempts and lights on marked pixel-times,
  respectively at the original and the replacement positions. These
  are work counts, not times. Do not subtract the original cost unless
  the producer can actually bypass that work.

## Comparison

`quality.txt` (1168d7bfb) uses the largest predicted change in each
class (uniform and mixed) per pilot frame as a fixed-pixel ±2 frame
trace. Eight traces, 40 deliberately adverse pixel-frames; no random
population claims. Per-site peak errors follow the summary labels.
The independent direct reference is 4,181 shifted points × 96 midpoint
times. Varying space to 1,597 and time to 48 changes these by ≤.143 and
≤.015 code respectively. `denseLeft` uses the original eight left
endpoints with dense spatial integration; `cellsVsLeft` isolates the
spatial discrepancy there. `reuse4` estimates the entire pixel from
odd poses, not just a glint term. `S16` uses 16 regular grid positions
at each left time; `T128` uses one quasi-random point at each of 128
midpoints.

`jitter` is a **separate sampling option**: one common shift of the
four standard positions per pose, prescribed permutations across the
shutter. Each axis sees 32 distinct marginal strata instead of four;
the shifts stay within ±7/64 pixel. `mid` and `jitterMid` change to
eight midpoint times, with the original and shifted projections
respectively. No inter-frame history. Changing the projection is not
free reuse of an existing raster. In a combined scene, 2D point-alpha
labels would have to follow the same effective positions as 3D.
Opening-time picking stays a separate unshifted query; neither overlay
nor picking is simulated here.

## Findings

On (160,75), the peak over five frames fell from 60.81 to .065 with
the contour centroids. A 4×4 grid still lost 60.81: it adds positions
but no new marginal x or y coordinates to the standard rotated four.
Jitter reduced this to 4.17 at four samples per time. It did not solve
the other large errors: on (188,121) the peaks were 66.60 for U8, 32.65
jitter, 32.66 jitter with midpoint times, 3.18 cells, .13 cells using only
four odd poses. At that site dense spatial integration with left times
still misses by 3.23; changing the temporal quadrature matters. Fewer
poses are not generally better.

Two selected traces moved in the **wrong** direction. At (159,31)
the U8 peak of 11.21 rose to 34.18. At (159,77) the U8 peak of 3.87
rose to 27.80. In both, the contour estimate tracks reference opacity
closely. That is insufficient for colour.

`creases.txt` (bad2fc34b) preserves discontinuities of vertex normals
on remapped seams, at the same fixed sites as before. Mark a shared
edge where corresponding raw normals differ by more than 1e−6, even
when the faces do not fold. There were 84 such edges; f17 groups rose
from 35,297 to 36,329 and replacement rays from 255,912 to 260,269.
At (159,31) peak dropped to .183. At (159,77) it rose again to 32.94.

`depth.txt` (69e1adc0b) diagnoses the second loss. At the opening of
f17, scan three rows of (159,77) using 128 direct rays each. Draw 8
(the saddle) crosses draw 4 (the vertical axis). On the middle row we
see the stack 8/6/11, then 8/4, then just 4, then another side of 4;
the last number ≥100 in a scan entry encodes the opaque normal.
The depth transition **inside the axis** is neither a silhouette nor
a crease. Restrict the equal reciprocal-depth line to both projected
triangles. Extending each resulting segment to a supporting line hit
the cut cap; retrying on S16 gave 8.76 peak, still worse than U8.

`ribbons.txt` (df39cb2ae) keeps finite segments for those crossings.
Split at projected endpoints and segment intersections, integrate one
sample at each vertical trapezoid's area centroid. A two-segment roof
checks area and first moment. Retry on S16 for >32 total segments,
>96 trapezoids or an inconsistent order. This variant adds depth cuts
only to pixels with 1–8 original contour lines and handles opaque vs
translucent only. It cannot discover an order exchange with no contour
in the pixel or between two translucent sheets. It is not an exact
integral of smooth shading.

- At (159,77) peak fell to .032 and adjacent RMS to .019. Across
  the same eight traces: peak 66.60 U8, 32.65 projection jitter,
  4.59 finite crossings with eight left times, 3.29 at four odd
  times. Several high-curvature cases use the grid fallback. Evidence
  after inspecting the failure, **not** a held-out validation.
- At f17: 36,329 marked pixel-times; 16,063,115 opaque/translucent
  triangle pairs yielded only 452 pixel-times with order cuts. 5,080
  pixel-times used the fallback. The replacement costs 274,357 rays,
  61,347,656 triangle attempts and 891,610 lights, in place of
  145,316 rays, 23,788,016 attempts and 447,322 lights on these sites.
  No cost of picking or of a joint overlay is included.

## Avoiding work without changing the answer

`work.txt` (60d93f81d) checks the ordered pixel line lists, cell counts,
weights, centres, and premultiplied radiance and opacity at each touched
pixel-time against the eager finite-segment path. No observed difference
at any of the four full frames × eight poses. Not a proof for arbitrary
transforms, floating-point ties or other geometry.

- Group 16 consecutive edges. For ordinary consistently oriented interior
  edges bound all incident unit face planes by component intervals in
  object space. If the signed distances of the local camera to *every*
  such plane have a common strict sign, skip the packet. Special edges
  force examination. Lazy exact orientation is cached per face and pose.
  Setup adds 2,975,652 plane constructions and 6,716,160 bytes. At f17,
  746,240 packet visits reduce the 11.94M edge checks to 623,584 and
  7.95M orientation checks to 492,350. This still clears the face cache
  and transforms 1,636,020 vertices with repetition.
- Equal continuous depth on a common ray implies a 3D intersection.
  For pixel frusta containing both kinds of surface, bound runs of ≤16
  candidates from a draw by eye-relative boxes. Copy the runs that could
  intersect any opposite kind, in original order. At f17, 3,204,114
  face bounds, 274,156 box pairs and 34,367 copied faces reduced the
  16.06M pair tests to 193,691 with all 3,519 cuts retained. Not for
  quantized depth ties. This experiment still gathers the frustum.
- Reuse the [axis mask sieve](../cones/slabs.h) on groups of ≥6 samples.
  Ray-triangle attempts fell to 12,301,902, but that cost 12,351,093
  extra vertex projections and 21,252,047 bit sets. I would keep the
  packet and 3D range filters first; the sieve's value will depend on
  projection reuse and scratch locality. No runtime ratio follows from
  these distinct counters.

## Replay

From the root of an admitted Linux CPU checkout, invoke
`bash cpp/render/view3d/tests/placement/outlines/run.sh build`, then the
same script with `check`, `pilot`, `quality`, `creases`, `depth`, `ribbons`
and `work` individually. Build at the listed private pins for the exact
record layouts. The setup, checks, pose and colour conventions use the
same source pin as the cones study. Initial rejected arrangement:
`1f117c2f2` / `pilot` (expected failure on f51).
