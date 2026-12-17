# Is moving occlusion worth discovering on W3d?

**Not as a dedicated pass on this shot.** A single swept query costs
about a quarter of the per-pose hierarchy tests, but it removes only
0.42% of transparent triangle submissions in this model. The fresh
per-pose alternative removes 0.68%. The result relies on real opaque
geometry rather than a supplied screen-space plate. It is not a ceiling
on all possible occlusion tests.

Private [CPU experiment](main.cpp) 5ac78f7e5, [results](results.txt).
Frozen W3d mesh generator 55da1ea0c2c92259df459bdbf7563c612a9e3ca3,
same [geometry reader](../../shutter/gloss/world.h) as earlier geometric
controls. Actual float positions, rigid transforms in doubles. Mesh
draws only, no cards. No package rebuilt; no hardware raster, depth
quantization, shading, ties or timings inferred.

## Cold work

- [Discover a solid](solid.h) among **all five opaque draws**. Weld
  identical positions including seam and pole duplicates. Require
  each edge exactly once in either direction and once in reverse.
  Require a nondegenerate, strictly outward plane from the centre
  of the object-space bounding box for every face. No tolerance-based
  welding. Negative checks remove one triangle, flip winding, or offer
  a translucent sphere. A bounding box alone would accept the hole.
- Why this works in ideal geometry: viewed radially from the centre
  every face projects with the same sign. Across each projected edge
  the contributions match by oriented closure, so generic directions
  have the same positive covering count; closure of the finite union
  covers the boundaries too. The minimum centre-to-plane distance
  minus 1e−7 is therefore an interior radius. From outside, any
  segment entering the open ball must first hit an outward front
  surface. The selected mesh is the moving sphere: radius .299679 m
  vs .0199999 for the thin axes. The open floor fails. The test uses
  ordinary doubles, not robust predicates for arbitrary meshes.
- 5,914 positions, 9,061 plane visits, 27,180 directed edge insertions.
  Peak counted map and index payload 325,892 B (not tree pointers,
  allocator overhead or input geometry), winner 40 B. This discovery
  can be amortized for unchanged meshes; the proxy follows the draw.
- Rear grouping uses the existing diagnostic's per-draw median-split
  BVHs. For the 982,336 transparent faces: 475,160 nodes, 30,410,240 B,
  49,609,728 position references in bounding-box construction **plus**
  partitioning. Ranges are contiguous in this private traversal order,
  not guaranteed in original draw order. The count assumes erased
  triangles can be skipped without changing anyone else's order. No
  reindexing, compacted command generation or sorting savings claimed.
  The CPU reference also constructs opaque BVHs; only the opaque root
  bounds are needed here.

## Query and controls

[Test](test.h) the segment from the eye to each bounding sphere of
a rear node. In eye-relative coordinates let c be the blocker centre,
q the node centre and R the node radius. Choose u in [0,1] nearest
to c on the segment from 0 to q. The entire family of segments at u
lies within uR of uq. A sufficient condition for hiding the group for
a whole shutter about the midpoint is

    |c − uq| + uR + dt (v_blocker + u v_node + (1−u) v_eye) < inner radius.

Speeds are world-space bounds on the centres, using the
[rigid motion limits](../cones/cones.h), dt = .25/60 seconds.
The blocker ball stays strictly within the near/far interval by a
separate depth and angular travel check. This is a perspective
line-of-sight test, not overlap of swept screen rectangles. A segment
too far from the ball even with the full radius and maximum motion
can prune the search without hiding any faces. Subdivide unresolved
nodes above 16 faces. Keep smaller unresolved ones unconditionally.

Fresh uses the same hierarchy, front proxy, range suppression and
early exits with dt = 0 independently at eight poses f+j/16. Swept
uses one query at f+.25, certifying [f,f+.5] for this ideal model.
This half-frame experiment is **not** the full-frame evaluator schedule.
On f17, 31, 51, 83 validate every emitted triangle centroid by an
independent quadratic segment test and one actual triangle-ray front
intersection per emitted range. Include the closing instant for swept.
410,991 centroid checks and 52,942,699 individual triangle tests
during validation; no miss. Those are control costs, not part of
the candidate. This is not an exhaustive device coverage check.

## Warm cost, 96 consecutive frames

Each row reports node visits, emitted ranges, and triangle-poses
suppressed. The last number multiplies swept faces by eight, not
swept tests. Baseline: 754,434,048 transparent triangle-poses before
other culling; these counts do not imply visible fragments or saved
vertex invocations.

- Swept: 297,122 visits, 7,033 ranges, 3,144,384 suppressed. 34 frames
  have no coherent range, including f83 (1,176 visits for nothing).
- Fresh: 1,145,542 visits, 80,823 ranges, 5,154,983 suppressed.
  The extra 848,420 node tests yield 2,010,599 more skipped face-poses,
  but also require 73,790 more emitted ranges. At f17 the difference
  is 124,992 vs 203,227 face-poses. At f92 swept gets zero, fresh
  gets 10,480. The model does not convert either count to milliseconds.

Even with resident grouping the benefit is small here; without it,
a cold hierarchy just for this filter is especially unattractive. The
[co-moving plate result](../relative_cover/README.md) requires much
broader solid cover than this discovery route finds on W3d.

Reproduce on the admitted CPU lane from the checkout root with
`bash cpp/render/view3d/tests/placement/cover_discovery/run.sh build`,
then the same command with `check` and `suite` separately.
