# Missing visibility: what a sample record cannot tell us

**Retain a way back to the projected primitives, not one clipped
polygon per sample record.** A conservative tile index can be enough
if the vertices and transforms remain available. Neither the four
winners nor all raw sample hits suffice. A bit per pixel can route
replay **given that index**, but the bit does not reconstruct support.
And on W3d a geometric boundary bit alone sends almost all candidate
work to replay. I would not integrate this exhaustive control.

[Results](results.txt) for **cb0463619**. Private CPU study only, no
producer, hardware, lighting, timing or preset change. It tests the
visibility input to the [footprint experiment](../footprint/README.md),
not an end-to-end colour result. For each target triangle measure its
area and first moments in front of **opaque** geometry. Multiple
translucent targets can contribute at the same point. No mutual
translucent ordering, attenuation or correlation with overlays.

## Minimal witnesses

Each is a single pixel with actual projected triangles. Greater depth
wins; later primitive wins a coplanar tie. Standard 4× point tests.

| Target | Raw → visible mask | Point area | Clip all raw-hit primitives | Clip all candidates |
| --- | --- | ---: | ---: | ---: |
| Full foreground over a full background | 15 → 15 | 1 | 1 | 1 |
| Triangle between samples | 0 → 0 | 0 | 0 | .0288 |
| Full target with that triangle in front | 15 → 15 | 1 | 1 | .9712 |
| Both cover pixel, target wins x+y < .2 | 15 → 0 | 0 | .0200 | .0200 |
| Target wins x > .1875 | 15 → 11 | .75 | .8125 | .8125 |
| Target wins x > .3125 | 15 → 11 | .75 | .6875 | .6875 |

The zero-hit blocker changes the answer even if every **target**
sample survives. The depth wedge has neither a silhouette nor a
surviving target sample: a pre-depth target reference matters. The
last two pixels have identical masks and winners. Their relative
depth zero line (one crossing coordinate in this restricted case)
distinguishes them. For affine depth with unconstrained orientation,
the oriented zero line suffices for this pair; the vertices recover
it without a per-pair payload. An ID without geometry access does not.
Area and first moments suffice for affine lighting, not arbitrary
sharp lobes; those need the shape, which can be regenerated.

[Algorithm](clip.h): visit triangle AABBs in 8×8 tiles. Pixel-axis
overlap plus the extrema on three edge normals give a conservative
triangle/square test independent of the sample locations. Full
coverage stays implicit; the interior control uses one relative-depth
range test, **zero polygon scratch and zero clipping passes**. For a
partial target intersect the square with its three edge half-planes.
For each potential blocker, subtract only the intersection of its
triangle with the half-plane where its depth wins. Keep disjoint
outside pieces as each plane is applied. A depth crossing line itself
has zero mass. Polygon fan moments are measured in pixel coordinates.

## Geometry census and the danger of counting the wrong miss

[Workload](workload.h): all 13 W3d meshes, opening f17, orbit camera,
320×180, no cards. The driver extracts the hash-pinned constructors and
poses; positions narrowed to float, CPU projection and clipping in
double, reciprocal camera depth. Opaque backfaces culled. No device
snap, coverage tie convention or packed-depth claim. Tiny degeneracies
are discarded (projected determinant <1e−13, target area ≤1e−14,
temporary area ≤1e−15, positive-support reporting threshold 1e−12).

| Measure | Opaque targets | Transparent targets |
| --- | ---: | ---: |
| Conservative triangle/pixel pairs | 61,540 | 1,727,745 |
| With no raw sample | 18,516 | 1,543,874 |
| Positive visible pairs | 59,925 | 1,655,661 |
| Visible area, in pixel units | 29,018.90 | 44,784.74 |
| Visible area on triangles with no raw sample | 702.35 | 30,327.32 |
| Visible area on triangles with no surviving sample | 712.30 | 30,340.41 |
| Excess area on sampled targets if unsampled blockers omitted | 294.74 | 278.64 |

**This does not mean two thirds of the transparent picture disappeared.**
Small adjacent triangles of the same draw can represent nearly the
same surface. Aggregate by draw and pixel: only 1,134 of 65,173
positive groups had no surviving sample for that draw, totaling
79.99 of 73,803.63 area units. Absolute four-point area error summed
by draw/pixel was 570.82, versus 64,019.50 by primitive/pixel.
Neither is a radiance error: layers can share draw IDs, hide highlights
or have high transmittance. The results distinguish losing primitive
support from losing a whole draw at a pixel.

## Retention and work

[Accounting](report.h). If a conservative bin is already accessible,
flag a pixel when **any** candidate is partial or the relative depth
of a candidate and opaque competitor changes sign inside the square.
Otherwise every coverage test and depth ordering is constant almost
everywhere, so no shape is needed. Recomputing the predicate instead
needs no persistent flag. With separate routing, 7,200 bytes store
the flags. The control checks that unflagged pixels need no clipping
and their per-draw mass equals point results.

- Any partial *sample mask*, raw or visible, marks 21,770 pixels and
  misses 3,237 clipping sites (15.63 summed per-draw area error there).
- Conservative flags mark 25,007 of 35,040 active pixels but include
  **1,779,252 of 1,789,285** candidate pairs. Most irregular geometry
  lands in the marked pixels. This is not an effective work filter alone.
- Even if all raw-hit IDs were free, appending one 32-bit ID per missing
  triangle/pixel pair would cost 6,249,560 bytes before offsets. Instead,
  a tile can retain ranges into the projected primitive array. Here are
  modeled payloads using one 32-bit key per distinct consecutive block
  touching a tile plus 921 offsets. Counts charge expansion of the whole
  block once per tile, before pixel tests. Excludes backing geometry,
  scratch and construction. No compression or optimality claim.

| Triangles/key | Index bytes | Triangle visits |
| ---: | ---: | ---: |
| 1 | 4,332,216 | 1,082,133 |
| 16 | 403,644 | 1,599,812 |
| 64 | 207,988 | 3,268,414 |
| 256 | 154,796 | 9,670,538 |
| Entire scene | 6,080 | 592,203,746 |

Baseline: 1,943,711 pixel/AABB pairs × 4 point-in-triangle tests,
310,143 covered depth tests. The clipping path adds conservative
discovery and examines 3,584,608 target/opaque pairs; 7,616,276
half-plane passes inspect 29,716,401 polygon vertices and generate
10,128,703 edge intersections. Counts are **different units**, not
a runtime ratio. Excludes verification and alternate ablation runs.
The largest pixel had 958 candidates; 9,767 had over 64.

[Grid stress](growth.h): orthogonal opaque slats split into triangles,
fixed .7056 visible target area. One slat each direction takes 20 point
tests vs 18 clipping passes, 4 pieces. At 16 each, 260 point tests
vs **10,248 passes, 289 pieces, 1,156 output vertices**. All four
samples see the full target there. Reversing occluders preserves the
integral. A fixed small polygon list cannot represent every case.

The reported spill is a **post-hoc** budget per target: over 8 pieces
after a blocker, 12 vertices in a polygon, 96 passes or 64 opaque
competitors. The full control measures through those thresholds. 1,667
opaque and 3,851 transparent targets exceeded them. Substituting four
points just there gives 33.53 and 47.27 summed absolute area error.
Not a coherent renderer fallback or a scratch-allocation guarantee:
temporary partitions can coexist with inputs. The CPU stress control
itself refuses excessive growth. No algorithm for combining fragments
across pieces was added.

## Checks and reproduction

Eight hand-area cases checked against 1024² independent barycentric
point tests including first moments. Grid areas and first moments
checked analytically. At nine W3d pixels including the largest fan,
a separate scan over the projected array (no tile index) and 513²
barycentric rays differed from clipped area by at most .000273 per
draw. Changing 513² to 256² moved one result by .00175. These are
spot checks, not full-frame error bounds. All counts in results.txt;
rawMiss and liveMiss are count/area, ghost is extra sampled-target
area, sides counts input vertices, zCuts counts intersections on a
relative depth plane (including temporary pieces). From the checkout
root on an assigned CPU, one process at a time:

```sh
for stage in build check growth frame; do
  bash cpp/render/view3d/tests/placement/visibility/run.sh "$stage" || exit 1
done
```
