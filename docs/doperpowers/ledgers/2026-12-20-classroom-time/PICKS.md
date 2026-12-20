# Opening picks without area, shading or shutter assumptions

[Standalone control](picks.h) for NovaZeeke’s Japanese Classroom via
Benedikt Bitterli (CC BY 3.0; retain the staged conversion notice and
licence from `01fd2283d:perf/c11/library/classroom/`). The reference is
the private analytic [nearest](../2026-12-20-classroom/index.h) function
on stored positions, **not** exact-real predicates or hardware fill.
Always query the camera at frame opening. Never use the first lit pose
as the pick time. Require the same source face ordinal and **every
binary64 depth bit** on all four ordered standard lanes, including
empty hits. No shading or response classification.

## Why not read off the colour solve?

The [opening receipt](../2026-12-20-classroom-opening/README.md)
at `e288125d0:docs/doperpowers/ledgers/2026-12-20-classroom-opening/pairs.counts`
has 39,976 ordered queries, 19,324,306 node visits and 4,337,415
leaf triangle tests. The added opening area solve used 8,246 node
visits and 104,469 local triangle builds with 17,634 ordered parts
matching the earlier solver bitwise. The five pair workloads include
the shared frame 59 twice. **94** opening pixel instances had positive
eraser area but no lane hit. The opposite failure is also possible:
a tiny contact may win a lane despite being discarded by positive-area
clipping. Therefore neither visibility representation replaces the other.

## Conservative spans of actual queries

1. Cache the four actual rounded ray directions per site. Recursively
   halve contiguous ranges of the supplied site order down to ≤2 sites,
   storing the componentwise min/max of the rays in each span. Coherent
   ordering helps work, not correctness. No padded raster hull, area
   threshold, assumed affine interpolation or dilation of an edge.
2. Visit the world tree once in the original depth-first order. For
   each axis whose direction range excludes zero, bound the slab
   entry from below and exit from above using the extremal directions
   and the same 1e−9 world box expansion as the reference. Division
   for a fixed numerator is monotone on either side of zero; reverse
   the near/far numerators for negative directions. Omit an axis
   straddling zero in this broad pass. Reject only disjoint ranges.
3. For each surviving nondegenerate triangle, cache the same three
   cross products and depth numerator as the reference. Bound each
   edge dot over a span using the signed extrema of each component.
   Multiplication by a fixed scalar and addition in fixed order are
   monotone in the signed inputs under ordinary binary64 rounding.
   A strictly positive lower bound on one edge and a strictly negative
   upper bound on another reject the entire span. **Zero cannot
   reject a contact.** Emit immediately when all three agree weakly
   over the box; otherwise descend or emit at a terminal span.
   Every emitted lane still evaluates the original point predicate,
   sum, depth division, inclusive clip and source-order tie break.
4. A rounded winning intersection should not bypass the reference
   BVH's slab pruning. Before the first improvement in a leaf on
   a given lane, replay that leaf's exact point slab test against the
   unchanged incumbent. The leaf box lies inside each ancestor; a
   passing leaf implies those enclosing slabs passed with equal or
   looser depth limits. After an improvement the reference is already
   inside this leaf, so **do not** retest with a tightened depth.
   A leaf is processed contiguously and visited once. Thus the same
   incumbent is carried to the next leaf without rewalking the path.

Reasoning assumes this finite, bounded fixture and the same strict
floating-point expressions (no reassociation, fast math or contraction).
Test against fresh unmodified per-ray traversal on **every** query.
This is a separate discovery path for all arms, even those with lit
opening samples. No credit for speculative shared traversal.

## Negatives and work

Dyadic synthetic camera controls keep standard lane order. The first
lane hits the strict interior of a triangle of area 2⁻⁴⁷ px²;
the actual area aperture builder drops it. Another lane lies on a
closed edge on two opposite-winding copies visited in descending
ordinal order. The lower ID wins; shifting that edge by 2⁻³² px
exposes the rear triangle. Also require a vertex contact, near/far
equality and an empty ray. These are controls, not timed frames.

Charge packets, span bounds and traversal, interval divisions and sign
dots, all candidate lane tests including false positives, and point
slab rechecks. `inside` counts emitted spans with weak sign agreement,
not proven hits. `depthHits`, `edgeHits` and `depthTies` count candidates
before the final leaf check. `peakScratch` covers allocated packet and
span capacities; `peakOutput` covers returned hit storage. Neither
includes recursion, allocator metadata, the shared BVH or the other
light/area work. `picksBvhControl` is the competing traversal, not
another mandatory discovery step. Compare work, not renderer speed.
