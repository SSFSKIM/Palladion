# Cull grid cells before projecting their vertices?

**Question:** can a view-independent approximation used only for candidate
selection remove enough vertex and primitive work to pay for inverse
queries, even when the camera moves? Code at 40c9914de. The first Linux
CPU turn was declined at load 15.15 before compilation. No result yet.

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
