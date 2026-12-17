# Can an exact geometric tile have a fixed work limit?

**Yes for an admitted tile, not as an unconditional general renderer.**
Proving that many opaque layers are hidden can prevent a large
intermediate decomposition. It costs more checks than simply processing
two likely front faces first on some of the same tiles. I'd try cheap
ordering first, and avoid a dense allocation predicated on every tile
fitting. A partial list of winners is not a fallback.

Private [CPU diagnostic](main.cpp) at 617461920.
[Raw measurements](results.txt). One 8×8 tile per case. No supersample
policy, GPU implementation, timing or production changes. This follows
the [joint moment study](../joint_moments/README.md); it asks about
discovery and ordering **before** charging the ink intersections.

## Finite domain

Inputs are complete binned triangles, affine reversed depth scores
(larger wins; later original ordinal wins ties), and directed nonhorizontal
winding edges for disjoint half-opacity strips. All mesh surfaces are
opaque. Target: continuous geometric mass and two first moments of
transmitted area for **each owner in each pixel**. This suffices for
flat and screen-affine values, not general shading.

Arithmetic is ideal geometry evaluated in doubles. Initial gate
coordinates and coefficients here are small dyadics, so vertex tests
on the original sector corners are exact. Shared boundaries of zero
area have no contribution. Extending to snapped raster positions or
rounded device depth would require its own certificate; in particular
a strictly lower real score alone need not lose after rounding. See
[depth ties](../depth_events/README.md). The test does not change
draw order for transparency or allow reordered floating-point blends.

1. **Discovery** ([gate.h](gate.h)). Divide the tile into four triangles
   by joining the centre to the corners. Per sector retain one input
   covering all three corners, favouring the highest centre score.
   Convexity proves coverage. Reject an input only if in **every**
   sector a different witness dominates it at all three corners. The
   difference is affine, so no point can reverse the proof. At equality
   require the witness to win by original ordinal. Each witness protects
   itself from rejection. No witness means no such exclusion; the
   candidate's own footprint is not even needed for the depth bound.
2. **Ordering** ([envelope.h](envelope.h)). Compare original order,
   a descending insertion sort by centre score, and selecting just
   the first two maxima with an unsorted tail. Priorities use immutable
   draw IDs regardless of traversal. A centre score is not visibility
   proof. The bounded arm sorts after the sector test.
3. **Exact subdivision.** Start with one background cell. For each
   new face, the part winning in any old convex cell is the intersection
   of three support half-planes and one affine depth comparison. Early
   classification by all cell vertices accepts or rejects the whole
   region when possible. Otherwise peel off each excluded half as a
   convex piece with the old owner and give the final intersection to
   the new one. This partitions the tile by induction. After admission,
   clip to the pixel boxes and integrate signed ink wedges over each
   piece. Ink never multiplies the number of stored ownership cells.
4. **Limits and replay** ([suite.h](suite.h)). Decline above 128 input
   faces or 32 ink edges; decline above 64 survivors after discovery.
   Limit the frontier to 24 cells, 12 vertices per cell, checking
   intermediate intersections too. Any refusal throws away the
   provisional calculation and recomputes the entire tile in sorted
   order **from the original inputs**. It does not drop excess fragments,
   keep a partially accumulated image or rely on a previous frame.

## Cost ceiling of the admitted arm

These are test limits, not selected budgets. Upstream projection and
binning are outside this probe: it starts with counts and references
to a replayable full tile. A producer truncating a bin without keeping
the source cannot use this recovery. Input overflow requires rerouting
before losing access to geometry. A hard cap on *all* work must decline
unbounded inputs at that earlier boundary, not promise a fixed-cost
exact replay.

- At most 128 × 4 × 9 support tests plus 128 × 4 × 3 depth comparisons
  in discovery, plus centre selection. At most 2,016 insertion-sort
  comparisons and as many shifts. Up to 64 × 24 cell visits, each
  with at most four planes, twelve vertices per classification plane,
  and two convex clips per crossing plane.
- Two frontiers need at most 48 × 12 two-double vertices (9,216 B
  coordinate payload), plus counts, owners, references, scratch and
  input data. A convex clip adds at most one vertex in exact geometry;
  allow space to detect the thirteenth before admitting a cell. For a
  retained cell, four pixel and three winding clips bring the geometric
  upper bound to 19 vertices per temporarily integrated piece. The
  prototype uses vectors and checks logical sizes, not a fixed allocator.
- At worst 24 × 64 cell/pixel attempts; up to 32 ink edge checks and
  three clips per edge per nonempty piece. Applying an affine value
  can stream the integral. The full per-owner arrays in the probe are
  verification output, not claimed as scratch savings. A consumer
  requiring all of those outputs must budget them separately.

## What the controls rule out

- 64 partially overlapping small triangles followed by two that
  jointly shield the tile: original 4,195 cell visits and peak 109
  cells. Bounded keeps two draws, visits 3 cells with peak 2. But
  **620 coverage + 769 depth predicates** precede that. Selecting the
  two maxima costs 129 comparisons, leaves 131 cell visits with 681
  classification vertex tests and the same 493 geometric plane clips.
  Sorting all 66 costs 1,392 comparisons and 1,347 shifts. No timing
  conclusion follows. An additional sloped crossing sheet survives
  the proof, leaving 3 of 67 and four cells at peak.
- Open the diagonal by 1/64 in each shield's x+y cut. No complete
  sector proof; keep all 66 and refuse. Sorted replay costs another
  646 cell visits. Conversely 56 identical planes preserve exactly
  the last draw but pay 2,016 coverage tests just to discover it.
- 32 full-tile tangent planes produce 32 independently visible strips
  of area 2 each, checked analytically. At the 24-cell limit the
  bounded attempt already spent 301 visits and 324 writes, before
  497 replay visits. A radial crown also exceeds the cell limit.
  The separate vertex limit was not the first refusal in either case.
- 64 ink edges and 129 faces trigger separate input refusals before
  discovery. The vector case still pays 4,096 edge tests and 5,120
  wedge clips in full processing. No claim of bounding fallback work.

All ten cases compare the bounded or retried result to original and
both reordered traversals. Largest per-owner, per-pixel component
difference <2.86e−14. Owner sums match unpartitioned transmitted pixel
moments within 9.33e−15. The comparators share the clipping routine;
analytic strip areas, full-tile tie ownership, and the slit exclusion
check are additional controls, not a native precision proof.

Log tuples: `gate` coverage/depth predicates, `sort` comparisons/index
moves, `tests` classification planes/vertices, `clips` geometry plane
clips/input vertices, `peak` live cells in one frontier/corners per cell,
`ink` winding-edge visits/plane clips. `pieces` counts attempted pixel
boxes. On refusal add the bounded row and replay row, not the two
other offline order controls.

Reproduce on the admitted CPU lane from checkout root with
`bash cpp/render/view3d/tests/placement/tile_proof/run.sh build`,
then the same command with `check` and `suite` separately.
