# Angular transmission on indexed W-3d sheets

A separate CPU aperture experiment from [the analytic integrals](NOTES.md).
Here **do not approximate the BRDF or the visibility integral between
samples**. Ask if the geometry of a changing shadow lets the same finite
point estimator take fewer ray traversals, even on high-resolution
translucent meshes where a binary shadow or winding parity would be wrong.

Use all eight translucent meshes from the W-3d source, including both
coincident panes. Take the opening poses at frames 49–52, 60 fps.
[Source](sheets.cpp), using the same hash-pinned geometry extraction as
5f6681ad6. Positions and matrices narrowed to float before transforming,
world points without camera translation, then geometry in double. A
48×32 prescribed grid on the opaque floor, no camera reconstruction or
shutter. No opaque blockers, labels or other lights. The floor's .18
albedo and .9 roughness use the same dielectric and display equations
as the earlier probes. It sees a diagnostic square of side .88 at z=5.4.
Each two-sided sheet intersection transmits 1−α, independent of direction,
order and spectrum. That is a **new test model**, not a physical law about
how alpha casts shadows or a proposed change to production materials.

64 x-stratified, digitally scrambled light points per receiver, with a
common net over the four frames. An edit changes the net, every opacity
and the source intensity. Both arms share static poses. The reference
counts *all* triangle hits using a per-draw, per-pose BVH, not an any-hit
query. Both use identical samples and multiplication order, and evaluate
the actual point BRDF. Comparing to this control asks about visibility
equivalence, **not** convergence of the 64-point estimator.

## How to avoid an arrangement

- Group triangle incidences by unordered index pair once. Different draws
  never weld. Orient each projected triangle CCW: an edge's integer jump
  is the sum of the resulting directed incidences along that edge. Interior
  edges cancel except at folds. A UV or shading seam may still contribute
  opposite separate segments that cancel at evaluation.
- If that edge reaches the light from a receiver, the light point and
  receiver lie on opposite sides of each incident face plane. Plane distance
  on the emitter is affine. Fixed oriented signs that sum to zero discard
  the edge **for every receiver**. With two incident faces the remaining
  support lies where both oriented signs agree: clip the emitter in each
  of the two sign combinations. Use a conservative AABB enclosing their
  union, or the full emitter in the wide control. Project from the bounds'
  corners through both edge endpoints onto the floor. For candidate grid
  points inside that box, resolve exact signs at the receiver and test the
  actual projected segment against the emitter.
- One ray through the bottom-left emitter corner sets the layer count.
  Count signed crossings along the path from there horizontally to a
  sample's x, then vertically to that sample. Bottom crossings are range
  updates in x order. For the vertical correction inspect only the strata
  overlapped by each segment inside the light. No pair intersection search,
  sorting of shadow events or trapezoids. Keep the corner count and
  contributing oriented edge handles; on a changed net redo the crossing
  arithmetic, not discovery. Changing blocker geometry or emitter support
  would invalidate this result.

The input is not assumed manifold. These checks are numerical witnesses
for nondegenerate rays, not an ownership rule at exact shared vertices,
a robustness proof or a hardware result.

## Quality question: can the same geometry reduce variance?

The mean of a draw's **layer count**, not its transmission, is a sum over
individual segments. Take the expectation of the two-part crossing query
above on a unit square. A signed bottom jump j at x contributes j(1−x).
An oriented segment a→b clipped to the square with winding w contributes
w(b.x−a.x)(1−(a.y+b.y)/2), the signed area above that segment. Add
both to the anchor count for the exact geometric mean µ. No visible
polygon union or area sampling. [Implementation](counts.h).

For each draw d, the transmission for n intersections is T_d(n)=(1−α_d)ⁿ.
Each count differs from its anchor by a multiple of the gcd of the
nonzero jumps. Interpolate T_d linearly between the two such integer
counts surrounding µ_d (zero slope for a constant). At µ, evaluate the
product of the eight interpolants and its eight derivatives D_d. The
no-points prediction multiplies this product by shading at the light
centre; it is generally biased. Instead, add to an ordinary point estimate

    (light area × central density) × Σ D_d (µ_d − sampled mean count_d).

This estimates only the discrepancy of an analytically integrated control.
No coefficient sees the sampled counts when it is chosen. The correction
has zero expectation for uniform marginals, and the ordinary point estimate
still evaluates the full transmission product at each point. This does not
claim statistical independence of the deterministic digital scrambles.
Two overlapping sheets need not vary independently: for two identical
half-covering panes with α=.5 the true mean transfer is .625, not the
product .75²=.5625. Neither method is a way of simplifying exact primary
transparency or a replacement for the engine's sample contract.

## Results at 7a0cd53ff

**Advance signed layer updates and the mean-count control. Do not pay
for a full sort on every scene, and do not substitute the product of
means for actual transmission.** [Numbers](sheets.txt), jobs `sheets-build`,
`parity` and `nocorner` (both must fail), `sheets` and `quality`. Earlier
5bca5e3a8 declined at load 21.17 before compilation.

1. All **3,342,336** draw/pose/site/sample counts matched; 450,630
   involved multiple hits. All final linear double words and 36,864
   packed RGB channels agreed. All 18,432 revision channels changed.
   Parity lost two layers at the first torus mismatch. Dropping the
   bottom crossings gave mean 1.607 against dense point .026. The
   two coplanar panes are included but did not exercise any positive
   hit here (only BVH roots, no triangles).
2. Both nets together: 110.0M BVH box tests for the reference. The
   profile uses 861k anchor boxes and 81,904 retained projected
   incidences across the 17 draw/poses. Updating the two 64-point nets
   takes 512,216 candidate stratum tests, plus 3.34M prefix/apply slots
   in this implementation. Even an empty list still pays its anchor.
   On the torus, clipping the light to potential sign agreement brought
   ground candidates from 457,439 to 151,224, at the price of 1,135,020
   polygon vertex visits. Wide and narrow emitted identical lists. Do
   not equate these counts to time. Both arms build BVHs (construction
   unpriced); projection also scans all face planes and grouped edges.
3. A large **cold** cost: 64.1M key comparisons sorting 35.36 MB
   of logical topology links across draws, not counting vertices,
   indices or vector spare capacity. Projected incidence lists total
   864,128 bytes (8 B per segment, 8 B per site per draw/pose for a
   logical offset + count baseline). The code also holds C++ vectors
   and comparison state, not billed as a cache. It streams one draw at
   a time rather than keeping all lists. The peak list of 512 on a
   sphere is not representative of its 2,564 total incidences.

Quality comparison separately on 64 fixed indices (397i+53 modulo
1,536) × four positions, original opacity and exposure, 16 scrambles
held across time. 161 of 256 sites had a varying draw and 46 had more
than one. 4,181 vs 17,711 Fibonacci rays from the full triangle BVH
differed by .00000680 scene-linear RMS and zero packed codes. Not a
bound. `adjacent` is the RMS of changes in signed packed error along
each prescribed ground track, not of raw frame changes.

| Method | Linear RMS | Packed RMS | Peak | Adjacent RMS |
|---|---:|---:|---:|---:|
| No points | .001262 | 1.760 | 13 | .495 |
| Point 16 | .000496 | .823 | 5 | .823 |
| Corrected 16 | .000209 | .340 | 3 | .339 |
| Point 64 | .000178 | .426 | 2 | .439 |
| Corrected 64 | .000067 | .182 | 1 | .219 |

At 16 draws the correction beats point64 on **display RMS but not
linear RMS or peak**. No negative channel observed. Besides the point
work, charge a signed area term per projected segment (3,443 over the
selected unique profiles), eight interpolation factors and product
derivatives per site, a central shading evaluation and the discrepancy
sums. No physical per-hit absorption law, GPU execution, encoder or
whole-picture quality measurement is implied.

## Remove the cold sort and cancel seams at 0f013c6f9

**Prefer source indices plus a position match on the unmatched boundary
only.** In a rigid draw, two exactly equal stored positions undergo the
same transformation. That says nothing about normals, material identity
or vertex shading reuse. Never weld across draws; a deformed stream needs
a different certificate. [Numbers](mates.txt), jobs `sheets-build`,
`unstitched`, `sheets`, `quality`.

[Pairing](mates.h) uses one word per directed index corner. Keep pending
edges in buckets by lesser endpoint; use their words for the links.
On pairing, store the other face number and relative direction in one
word and mark the other skipped. Additional incident faces form independent
pairs or boundary singles. Match the surviving singles again using the
draw's float position tuples (±0 equivalent), not a world-space epsilon.
Once a profile is captured its handles index the original stream, not
the mate storage.

- 3,038,830 initial bucket probes plus 95,951 boundary-map comparisons
  and 2,681 boundary bucket probes (longest observed search 3,
  **not** a worst-case bound). 11,788,032 B links across draws. Also
  charge initialization and traversal of bucket heads, the boundary
  list, temporary vertex leaders (two 4-byte vertex arrays together)
  and a boundary position map; none of this is GPU construction evidence.
- Profiles: 81,904→55,692 segments, 864,128→654,432 logical bytes.
  Sphere peak 512→14; torus 114→32. Both variants matched all 3,342,336
  BVH counts and corresponding linear and packed comparisons. This
  removes apparent boundaries, not actual shadow crossings.
- Fewer cancelling unit jumps affect the **estimator**, too. The number
  of draw/site/pose entries with inferred step above one rose 39→82.
  The corrected 16-point estimate reached .000137 linear RMS / .251
  packed / .263 adjacent / 2 peak, now better than point64 on both RMS
  measures and tied on peak. Corrected 64 reached .000044 / .135 /
  .180 / 1. With no points the peak is still 8 codes. This is an
  estimator-specific representation, not permission to change keys.

## Can an edit reuse the actual overlap distribution?

For a small area light and a rough surface, retain [six moments](moments.h)
of each **joint** tuple of eight layer counts: area, first and second
moments in emitter coordinates. On an opacity edit multiply each tuple's
moments by that tuple's new transmission and sum. The joint distribution
distinguishes two coincident half-covering panes from two unrelated ones.
The entries are for *all* directions to this light, not the particular
points from an earlier net. It is not a general light or BRDF cache:
it loses the interior detail that selects a narrow reflection.

Clip the surviving segments from all eight draws to the unit square.
Sweep x at endpoints, bottom crossings and pair intersections, considering
only pairs with overlapping x support. Keep an ordered active set per slab,
starting its winding vector at the corner plus bottom updates. Each interval
between adjacent lines has a constant joint tuple. Its y moments are
polynomial, degree at most three in x, so two Gauss x nodes suffice. Merge
the resulting moment vectors by tuple, regardless of connectivity. This
is analytic for ideal predicates; the probe skips roundoff slivers at
1e−13 in normalized widths or summed heights. Check unit-square moments,
each draw's independently computed mean count and two half-plane foils.

The centre predictor ignores the direction of unblocked light. The
centroid predictor shades once at the **transmission-weighted** centre.
The quadratic predictor fits the BRDF × geometry density in normalized
coordinates at the light centre and a regular pentagon of radius √(2/3)
in [−1,1]². Discrete harmonics separate constant, linear and quadratic
terms. Integrate this polynomial against the weighted moments. These
are separate biased estimators; none is a choice made at replay time.

[Observed](weighted.txt), 1f1f49799. Initial 60b09c313 compile missed the
optional header and reused a projection name with reversed arguments,
fixed before the run. Jobs `sheets-build`, `product` (must fail) and
`weighted`. The crossing and coincident controls passed; product of
independent averages gave .5625 instead of .625. All 6,144 revised moment
vectors replayed in reverse matched fresh sweeps from the same segments
bit for bit. Across both moment conservation checks the maximum absolute
difference was 2.0e−15 or less. The BVH quality check is independent.

**Six evaluations work on the actual rough floor but fail spectacularly
for sharp highlights.** [Angular alternative](weighted.h): on each cell
instead integrate the asymmetric GGX flux from experiment E. Sum diffuse
and specular separately into bins before multiplying by transmission.
Unlike polynomial moments these weights depend on the view and roughness.
No sharing across changed directions assumed.

| Packed RMS / adjacent RMS | Floor | Opacity + intensity edit | α=.012 stress |
|---|---:|---:|---:|
| 4,181 vs 17,711 reference | 0/0 | .088/.144 | .108/.177 |
| Centre | .534/.331 | .619/.421 | 43.31/65.65 |
| Transmitted centroid | .331/.289 | .446/.361 | 41.88/62.95 |
| Quadratic | 0/0 | 0/0 | 42.89/52.62 |
| Angular | 1.205/.339 | 1.820/.451 | .108/.161 |

The quadratic arm matches all measured packed codes of the denser
reference for both rough versions, **not** an exact integral: linear RMS
.0000020/.0000043 vs reference change .0000068/.0000146. On the stress,
move the mirror point through the lamp by changing view direction with
the same occlusion. Peak error 165 codes and 11 negative estimates for
quadratic vs one code and no negative values for angular. Never use the
polynomial as a universal prefilter. Angular costs 207 angle integrals
on average and 1,536 at p99 (on the quality subset), as well as extra
edge arithmetic. It evaluates all four sides of every cell even at
internal seams, so this is a quality control rather than an efficient
implementation.

All sites: 11,481 bins at 6,144 site/poses, 2,971 singletons. 918,480
logical bytes for full count vectors and double moments before directory
and spare capacity. The diagnostic also materializes 3,315,480 bytes of
expanded edge records and keeps them for fresh audits. Per point 9.64
segments, 4.61 overlapping pairs, .23 crossings, 180 sort comparisons,
25.76 cells and 49.20 bin probes. p99 182 cells, 1,376 comparisons,
493 bin probes and 6,288 bytes of scratch vector capacities, **on top**
of profile discovery. No general bound on joint tuples or crossings.

## Does the signed profile need any BVH query?

On this **planar regular receiver grid**, no corner ray should be necessary.
For the emitter's lower-left corner, [project surviving directed edges](anchor.h)
through the blockers onto the receiver plane and rasterize signed horizontal
increments. Cumulative sums on each ground row give every initial count.
Use the light-side orientation here, not its negation: inverting it is for
the opposite test at the receiver. This is an extra projection, not a reuse
of the receiver-specific projected endpoints. The separate point path and
wide-profile audit still build and query the BVH.

A stronger fresh alternative than traversing once per ray is to
[traverse the BVH once per 64-point bundle](bundle.h). Reject nodes
disjoint from the pyramid to the entire light, project leaf triangles,
then visit only their overlapping x strata. It needs no adjacency, anchor
or profile. It does need a BVH, and a dense grid of small triangles in the
pyramid can cost more than the rays would. Compare integer layers from
both methods to individual all-hit triangle rays on both point sets.

**Yes, replace the anchor queries on this floor.** At 556cf392b
[`sheets-build` + `raster`](raster.txt) all three methods agreed on all
3,342,336 per-draw counts; the signed path again matched fresh linear
bits and 36,864 packed channels. The first run at 42d3bb7bc failed a
nonnegative-count assertion on the torus: dynamic faces used the
receiver-side sign instead of the light-side sign for corner setup.
The corrected pin compiled twice but was refused before execution at
loads 18.92 and 20.02; a later authorized turn ran both jobs cleanly.

- Corner projection replaces 861,076 anchor boxes plus leaf queries with
  197,068 dynamic sign evaluations, 14,778 projected edges, 1,127 row
  visits and 838 row updates. Add 26,112 prefix slots and one integer
  difference grid (6,144 B) per active draw. The signed profile arm
  does not need any BVH; this test still builds one for the controls.
- Bundle traversal reduced 110,003,206 individual-ray box tests to
  26,855,628 but ran 94,400,642 stratum tests, 41,085,080 on the torus
  alone. This traversal shares no state across the two nets; holding
  the projected triangles and bounds would trade computation for extra
  storage. The signed profile ran 333,648 stratum tests but pays all
  of the above discovery and initial topology costs. These are distinct
  operations, not a measured speed ratio. No claim about hardware ray
  queries, arbitrary sloped receivers or a general-purpose light BVH.
