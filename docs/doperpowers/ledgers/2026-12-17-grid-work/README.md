# Cull grid cells before projecting their vertices?

**No case here warrants a device port.** At 1080p, even removing the
query cutoff only culled 1,460 of 982,272 triangles in the opening pose.
At 180p coarse patch rejection scarcely worked. A cell mask did eliminate
a third of faces there, but patch-local projection lost nearly all the
vertex savings, before charging any discovery or compaction.

[Observed](observed.txt), Linux CPU at f3423be8f. The first turn at
40c9914de was declined before compile; same geometry code, later guest
launch guards. All checks passed: no culled triangle hit a sample. Except
where noted, eight poses. Per pose 494,966 indexed positions (including
three unreferenced), 982,272 triangles, 7,680 patches; the six grids
require a total of 737,280 extra resident bytes and 622,080 vertex visits
to fit. That product is shared by all poses. The full indexed control
has 3,959,728 vertex slots over eight poses, not three vertices per face.

| height, frame | probes | coarse faces | selected faces | selected unique vertices | patch-local vertices |
|---|---:|---:|---:|---:|---:|
| 180, 17 | 500,221 | 7,775,872 | 5,633,146 | 3,356,182 | 4,046,639 |
| 180, 51 | 565,889 | 7,774,592 | 5,300,639 | 3,281,239 | 3,929,411 |
| 180, 83 | 562,377 | 7,779,328 | 5,313,258 | 3,308,346 | 3,955,651 |
| 180, 51 uncapped | 3,470,806 | 7,769,984 | 4,380,825 | 3,179,940 | 3,722,772 |
| 540, 51 | 7,162 | 7,858,176 | 7,854,090 | 3,959,161 | 4,975,566 |
| 1080, 51 | 0 | 7,858,176 | 7,858,176 | 3,959,704 | 4,976,640 |
| 1080, 51 uncapped, **one pose** | 15,553,407 | 982,272 | 980,812 | 494,926 | 621,898 |

The vertex columns bound two different realizations: global indexing
with ideal sharing, or projecting each marked cell's vertices once per
patch (includes incident collapsed pole vertices). The first needs global
selection or an index stream: writing just the kept indices at 180p f51
would cost 63,607,668 bytes over eight poses at 12 B/triangle. The latter
can use 61,440 bytes of cell masks per pose but duplicates patch borders.
An equivalent unfiltered patch-local control has 4,976,640 slots over
eight poses. No native cache hit rate or instruction time follows.

At 180p f51, 31,543 of 61,440 patch queries bypassed at the 32-point
cutoff. Even with it, the 565,889 inverse probes marked 757,365 cells
including duplicates, reducing the fine triangle-box sample tests only
from 4,977,796 to 4,713,336. Holding the opening mask would miss **101,192**
later hit-bearing face occurrences. The all-step union still calls for
841,213 triangles at every pose. At 1080p every patch bypassed. Even an
oracle rejecting every face that hits nothing can eliminate only 921,125
of 7,858,176 faces there. Look instead at downstream costs when the
camera is fixed and only part of the geometry moves.

## What is actually being culled

A standalone geometry-only CPU check. [run.sh](run.sh) pins the W-3d source
blob, extracts its mesh and motion definitions as in cinematic-rendering's
2e4ca700a visibility study, and runs [grid.cpp](grid.cpp). No engine,
driver, timing, or changed preset. From the repository root in an authorized
Linux CPU checkout: `bash docs/doperpowers/ledgers/2026-12-17-grid-work/run.sh`.

Use the six dense translucent grids of the 13 mesh draws. The opaque meshes,
small coplanar panes, cards and overlay stay out of this comparison. Narrow
positions to floats, project in double under the authored camera orbit and
object transforms. At frame f use (f + .5 t/8)/60 for t=0…7. Snap to 1/256
pixel and test standard four-sample positions with integer top-left edge
ties, both windings, empty degenerates, viewport bounds. All grid vertices
are within near and far planes. No screen clipping before snapping.

**Output property.** The fresh indexed control projects all original shared
vertices, visits all original triangles in original order and enumerates
lattice samples in each triangle's box. The mask is built **without**
looking at these projections or hits. Assert on every original triangle
that either its cell was admitted or it covered zero samples. This checks
the full raw primitive stream by deletion: no survivor is re-tessellated,
reordered, relit or merged. Any subsequent deterministic visibility,
transparency, tie, shading and picking function of these unchanged sampled
records therefore has identical inputs. This is not a colour comparison
or evidence that native clipping, raster snap and interpolation conform.
In particular, missing a sample says nothing about continuous support;
these masks must not feed a footprint integrator.

## Discovery cost, including misses

The resident product assumes **known grid coordinates**. No inference from
unstructured geometry. Partition each 8×8 cells into one patch. For a
grid vertex (i,j) let p = o + i du + j dv + r, where o and the two base
vectors fit the patch, and |r| ≤ e componentwise. Build e from every
original vertex (81 visits per patch, including duplicated borders), not
just corners or a guess about curvature. The box also contains the
residual at every convex combination of a triangle's vertices. Store four
3-vectors of doubles per patch; no normals and no view history.

Each view transforms o, du and dv to homogeneous screen coordinates (X,Y,Z)
and the error by the absolute linear transform. Project corner extrema
including error to bound possible samples. Expand for half a snap. A
point in the snapped triangle lies within that expansion of a point in
the unsnapped projected triangle, which has a preimage with positive Z.
At sample (x,y), relative to screen centre, solve the two affine equations
X−xZ=0 and Y−yZ=0 for grid coordinates. Allow residuals of at most
eX+|x|eZ+Zmax/512 and eY+|y|eZ+Zmax/512 before applying the componentwise
absolute inverse to bound i,j. Mark **every** intersected cell in one
64-bit word. Keep both triangles if present; the original mesh builder
drops singularities. Ill-conditioned, near-plane or expensive queries
admit the whole patch. Threshold 32 means more than 32 lattice points in
the expanded patch box, not 32 hits. Tiny numerical pads in the code
are checked empirically; this is not an interval-arithmetic proof over
unseen inputs or any claim for device float.

One full bound setup per patch per view (including four corner boxes and
four lattice ranges), then one inverse per probe and one mark per candidate
including duplicates. The coarse control submits all triangles of a patch
if any cell is marked; it could short-circuit on the first success, so
do **not** charge all the fine arm's probes to it. The fresh control needs
no bounds, masks or compaction. The opening-mask negative control tests
reusing the first step's admissions through the shutter; `staleHitFaces`
counts omitted hit-bearing face/step occurrences. `unionFacesOnce` is
the size of a single conservative index set made **after all queries**;
it would have to run once per view. Neither the union nor a sparse mask
delta avoids discovery.
