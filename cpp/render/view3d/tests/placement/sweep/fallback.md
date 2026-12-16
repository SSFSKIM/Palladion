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

## Interchanging shutter and space

[Moment code](temporal.h), [output](temporal.txt) at d591f8f66.
The normal may be as irregular as the mesh supplies, but **at one
surface point** it doesn't move. The wall cuts its exposure into one
interval. Let w be the unnormalized, affine half vector during that
interval and n the unit normal. Write g=w−(1−α)n(n·w). The sharp
factor of the GGX term is |g|⁻⁴. Integrate its mass and first time
moment exactly in real arithmetic; hold the smooth specular numerator
at that weighted time, and diffuse at the ordinary interval midpoint.
The approximation can fail when the light crosses grazing incidence
or the normal or view changes. This is not general shutter motion.

For endpoints a,b of g, set A=a·a, B=a·b, C=b·b. Substituting
u=t/(1−t) leaves a quadratic S=A+2Bu+Cu². The left and right
temporal weights are the integrals of (1+u)/S² and (u+u²)/S² over
[0,∞). Get all three numerator moments by differentiating the
integral of 1/S, atan2(√(AC−B²),B)/√(AC−B²), with respect to
A, B and C. A small-angle series avoids cancellation for nearly
parallel endpoints. Four controls include collinear unequal lengths
and an almost antiparallel traversal, both weights checked against
composite Gauss quadrature.

Split x at the two moving wall endpoints before spatial quadrature.
No time recursion. Same 24 judged positions as above:

| Path | Peak code error | RMS change | Temporal integrals | Peak/pixel-frame |
|---|---:|---:|---:|---:|
| Loose | 1.944 | .363 | 15,192 | 712 |
| Medium | .909 | .236 | 28,216 | 1,228 |
| Fine | .893 | .240 | 57,460 | 1,948 |

Medium drops 83,888 point evaluations to 28,216 temporal integrals
and 15,896 classifications to 9,276, but an integral includes a
possible atan2, projected endpoint lengths, and arithmetic at two
times. The 2 MiB range tree is unchanged. Still too much to recommend
as a universal fallback. First measure how often comparable regions
occur on an actual moving mesh.

From checkout root during the assigned CPU turn, use the same driver
as the sweep with stages build, check, fallback, collapse. Each site
logs reference, U8, loose, medium, fine.
