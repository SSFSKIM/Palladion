# Rejecting the affine surface: what happens to the glint?

The [moving slope chart](README.md) refuses the sinusoidally bent
normal field as it should. Its ordinary whole-shot U8 fallback is
stable as a choice but misses most of the light. Test a different
whole-shot route **only on that refused surface**.

[Detector](fallback.h), [outputs](fallback.txt), tested code b89e0499c.
Build a quadtree of projected slope extrema down to the original
1/32-pixel cells. Positive z makes the slope of an interpolated
normal a convex combination of the vertex slopes. For each space-time
query compare the node's span and the half-vector path length with
k times sqrt(α² + d²), d the distance between their bounding boxes.
Subdivide the larger axis until the criterion is met, six time levels
are used or the source cell is reached. Integrate with 2³ positive
Gauss points per surviving prism, splitting again at wall events.
k=4/2/1 below. This is a sampling heuristic, not a cubature error bound.

Two fixed pixels (1,0) and (4,1) ×12 frames, selected to cross moving
highlights. Maximum change from the independent reference refinement
.000425 code. Costs are for the **whole** 8×4×12 workload, not the
24 judged positions. RMS change measures adjacent signed errors.

| Path | Peak code error | RMS change | Lighting calls | Peak calls/pixel-frame |
|---|---:|---:|---:|---:|
| U8 | 93.70 | 47.33 | 9,784 | 32 |
| Loose | 2.941 | .713 | 37,392 | 1,928 |
| Medium | .813 | .255 | 83,888 | 4,264 |
| Fine | .902 | .241 | 200,088 | 9,528 |

In addition to the failed affine check: 43,680 hierarchy nodes
(2,096,640 payload bytes here, not counting the mesh or allocator),
15,896 medium classifications. Even fine stopped 7,193 leaves before
the span test passed. Refinement need not improve every case. This is
a useful reference for quality but a poor cost ceiling. An earlier
prototype indexed the roots in pixels instead of cells. The incorrect
81.74-code residual from that version is **not** a property of this
method. The test now checks root containment against source vertices.

From checkout root during the assigned CPU turn, use the same driver
as the sweep with stages build, check, fallback. Each site logs
reference, U8, loose, medium, fine.
