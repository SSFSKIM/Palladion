# Invert the shot: which pixels could a lamp reach?

**A shadow edit list is not a shading edit list.** Even if no
visibility changes, turning a directional light usually changes
the BRDF and cosine for every lit receiver. There is an exact
alternative on a strongly shadowed shot: index support against
the image with this lamp **off**, not against the previous lamp
direction. This can eliminate hit and film work, not just BVH
queries. It has zero guaranteed sparsity on the translucent
floor archive. No native rendering or new light authoring here.

## Bounded directional edits, no 2D arrangement

For one directional slot let the admissible family at each stored
pose be L(s)=normalize((a_x+s b_x,a_y+s b_y,1)), 0≤s≤1. The
coefficients may differ across poses; the revision parameter is
common. A single fixed plane of directions (great-circle subarc)
also has this slope parameterization when z stays positive.
Use the actual slope, not a presumed linear clock or a fitted
path between observed snapshots. A query outside the family
is a miss.

Keep the primary capture, ordered lists including tied contenders,
camera, materials, other lights, geometry, view and overlay fixed.
Use the [joint shadow model](SHEETS.md) with opaque blockers
permitted. The chart intersection for one hit p is

    c(s) = p.xy + (H−p.z)(a+s b).

Choose a window covering that path, beyond all relevant blockers.
For each hit and pose use [oriented projected edges](WINDOW.md).
Each segment has at most one transverse crossing with the path:
solve a 2×2 linear system for s and segment parameter. Initialize
with one count vector at the start, either from a direct all-hit
anchor or the retained window anchor plus signed crossings to
c(0). Sort only these scalar events per hit and apply simultaneous
jumps in their oriented directions. No intersections *between*
segments, x slabs, or 2D histograms needed. For collinear overlaps
and endpoint hits use the direct ownership rule or decline;
never deduplicate coincident layers. Across a transverse crossing
one can determine the sign by evaluating the oriented line on
either side, using the original signed incidence. Include the
at most one root of

    N_z + N.xy · (a+s b) = 0.

On each resulting open interval both the joint count tuple and
the sign of N·L are fixed. A hit can be dropped if this sign
is nonpositive or transmission is zero. Retain all other
intervals, **including** moves between two different nonzero
transmissions. Reference tuple IDs or store pre-evaluated
transmission for fixed opacities. The slot's actual light colour
can be recomputed at the requested s.

This is geometric arithmetic. For exact replay of finite inputs
use the same predicates as fresh: if floating normalization,
directions, counts or horizon tests are uncertain, cover their
uncertainty by extra possibly-active intervals requiring the
direct tests. An exact boundary needs explicit point ownership
or direct evaluation, not a perturbed query. The unshadowed
shader (`60a36a37b:shaders/tier1/tier1_geometry.slang:64–95`)
has the cosine test but no shadow multiplier; there the only
geometric events in this argument are the horizons. All omitted
slot contributions must be identities of the reference arithmetic
(finite nonnegative colours, no exceptional operations). If
changing the slot count changes the shader, keep its count
and use zero energy for the baseline.

## Address by direction, not receiver

Union the possible-hit intervals of **all** contenders, coverage
lanes and shutter poses contributing to each output pixel. Merge
overlaps within a pixel. These intervals name pixels, not samples.
Retain an immutable lamp-off result and an interval stabbing
index. For example, recursively split by median interval midpoint,
store each interval spanning the split once with two orderings
(increasing start, decreasing end). Go down just the query side.
At each split enumerate the eligible prefix of the corresponding
ordering until the first failure. The other endpoint condition
holds by construction. Group equal splits. With M intervals
and K active pixels, one query costs O(log M + K) including
the failed prefix checks. No query-time geometry walk, sort or
test of every receiver. Distinct intervals of the same pixel
cannot both contain an interior query after union. Build once
in O(M log M) after union by partitioning presorted lists.
A sorted batch of edits can instead sweep those endpoints.

Recompute active pixels using the saved per-hit transmission
intervals and **fresh** BRDF, energy, ordered accumulation,
premultiplication, half encoding, winner selection among ties,
resolve, overlay classes and film. Even a changed losing fragment
can become the winner. Neither an additive patch in display space
nor subtraction of the old lamp from a rounded sum is exact.
Every inactive pixel equals its lamp-off baseline: every potential
contribution is absent, before selection and folding. This proof
is per-pixel and excludes nonlocal post-filters. A consumer that
needs intermediate records, not just the final output, requires
the corresponding baseline records or a replay.

Deliver as baseline plus active patches, or in a retained mutable
output restore old-only pixels from the immutable baseline and
overwrite all new active pixels. Two unsorted lists suffice:
restoring **all** previous active pixels before writing the new
ones also works; no set-difference pass needed. A fresh flat
frame still requires copying or reading the full result. A
codec, readback or downstream stage does not inherit the sparse
cost automatically.

## Concrete crossover and failure

Use 48×32 receiver pixels at x=i+.5, i=0…47, four poses, one
fixed hit per pose, upward normals, and light slope (48s,0).
At z=1 an opaque shutter has a unit slit in x at [48+j,49+j),
full y extent, pose j=0…3. It can be two rectangles extending
past the queried footprint. Each hit has at most two edge
events. At s=.5 the active columns are 24,25,26,27, 128 pixels
in total. At s=.5+1/192 the columns are unchanged. Nevertheless
N·L changes from 1/√577 to 1/√589.0625 and the half-vector
changes too. A visibility-delta-only update would do nothing.
This does not assert that every changed term crosses a final
code boundary.

* Cold: ≤12,288 slit edge tests for 6,144 hit-poses after
  deriving the slit, 6,144 horizon checks, a lamp-off render,
  and the retained primary inputs. In a fixed pixel the four
  unit intervals tile one four-unit interval in 48s, clipped
  to [0,48]. At most 1,536 merged postings. For 16-byte
  scalar endpoint pairs, 4-byte pixel IDs and two 4-byte
  order indices this is ≤43,008 B plus tree nodes, offsets
  and per-hit paths. A 4-byte baseline pixel costs another
  6,144 B. At 28 B/hit as in the [warm relight
  model](../2026-12-17-relight-bounds/MANY.md), hit tags and
  shading vectors alone would be 172,032 B; add positions
  for shadow setup, masks, lists and transmission storage.
* At either edit reject 1,408 entire pixels. The simple patch
  replay reads at most 512 hit-poses, evaluates 128 active
  direct terms and resolves 128 pixels versus 6,144 hit-poses,
  128 direct terms and 1,536 pixels for a full warm scan with
  early shadow rejection. A fresh **slit-aware** solution can
  index the four columns arithmetically and match the sparse
  workload without constructing the postings. Prefer it on
  this exact scene. The index is for irregular apertures with
  no such inverse, not evidence of a timing advantage.
* Mesh cost on the [archived](weighted.txt) window if taking
  **one in-window straight path per site**: mean 9.64 edges
  over 6,144 sites means about 59.2k segment tests for event
  discovery, plus anchors, sorting actual crossings per site,
  the cosine tests and the [cold profile
  costs](WINDOW.md). A line has ≤one crossing per edge and
  one potential horizon root, hence about 71.6k or fewer
  intervals before union at these rounded counts, excluding
  exceptional boundaries. Different sites' windows need not
  cover the same directional edit! The original ground grid
  spans far more than .88; these counts are **not** the cost
  of compiling a common sun over the whole grid. A moving
  point on the original lamp plane can use one common line
  there with a separate direction and shading per hit.
* On that very floor and lamp plane the cosine is positive
  everywhere and every sheet has α<1. The mathematical
  transmission is strictly positive on every nondegenerate
  ray. **All 6,144 sites survive**, regardless of the thousands
  of visibility changes that might be indexed. One lit layer
  or one lit pose per pixel can also saturate the merged index.
  No amount of compacting shadow events fixes this dense case.

**Decision.** Keep per-hit paths for an actual one-axis light
revision; do not build an output index just because the number
of crossed edges is small. During capture count the union lengths
and event maximum concurrency (a difference sweep) before paying
for the tree. For a uniform s distribution, sum of merged lengths
is exactly the expected active pixel count, independent of any
correlation between pixels. Use the actual edit distribution if
known. Promote whole-pixel postings only for repeated edits on
strongly occluded shots with low union occupancy and a consumer
that benefits from sparse output. On the archive, reject them.
