# Losing an entire owner between two poses

**An exact box filter at every sampled pose still returns black.** A single
opaque band moving at constant speed contributes 3/64 of a unit exposure
to pixel 0. Across the unmasked row even the *total* sampled energy is
exact; it is assigned to the wrong columns. This is a geometric quality
comparison, not a change to the renderer, its sample positions or its
definition of a frame.

## Minimal input

On the full frame at 30 Hz let t run from 0 to 1 and use eight left
samples (U8). At source pin 60a36a37b, `cpp/eval/include/palladion/eval/time.h:15`,
`cpp/eval/src/time.cpp:21–23` and `cpp/eval/src/scene.cpp:2200–2206`
give 23,520,000 Flicks, step j at j × 2,940,000. The reference below is
a **continuous** box integral, not a sum of discrete Flicks. The four
point positions are the standard pattern at that pin in
`cpp/render/tier0/src/pattern.cpp:23`, not a claim about a device.

Use X = 16x, u = 256t. A rigid white rectangle fills the row in y,
on black, occupying **[u−109, u−97)** in X. This can be two coplanar
triangles (one owner) in orthographic projection. It travels 16 px in
a shutter and is 3/4 px wide. No acceleration, reversal, material change
or lens blur. For a whole-image disappearance put a stationary opaque
black mask in front outside the slit X ∈ [0,16). Or just crop to pixel 0.
At u=96 the right edge is −1; at u=128 the left edge is 19. All earlier
and later samples also miss. Removing the owner would give exactly the
same sampled visible image. At u=111 it covers 75% of the pixel.

## Per-pixel arithmetic fixture

For pixel p let a = 16p+109. The instantaneous area is L(u)/16 where

    L(u) = max(0, min(16, u−a+12) − max(0, u−a)).

Time order is known: right edge enters, left enters, right exits, left
exits. Their u coordinates are a−12, a, a+4, a+16. Clip to the shutter
and integrate between consecutive knots l,r. The contribution in **units
of 1/8192** is (r−l)(L(l)+L(r)). No point evaluation of visibility at
a jump is needed. At p=0 the four knots are 97,109,113,125; the two
ramps and plateau give 144+96+144 = 384. A fixed ray at X=16p+s is
inside from a+s−12 to a+s up to endpoint conventions. Standard offsets
s=6,14,2,10 therefore each see 12/256 of this shutter.

Remove the mask. All and only the following columns have positive mass.
Entries in this and the next table are numerators over 8192. Each row
applies **per column**, not summed over its multiplicity.

| p | Count | U8 × 4 points | U8 × exact area | Continuous time × 4 points | Continuous time × exact area |
|---|---:|---:|---:|---:|---:|
| −7 | 1 | 768 | 768 | 168 | 168 |
| −5,−3,…,7 | 7 | 768 | 768 | 384 | 384 |
| −6,−4,…,8 | 8 | 0 | 0 | 384 | 384 |
| 9 | 1 | 0 | 0 | 216 | 216 |
| Sum over row | 17 | 6144 | 6144 | 6144 | 6144 |

Thus 9 of 17 lit columns vanish, one in the unobserved tail after u=224.
At a sampled pose the single occupied column has local band [3,15) and
three of four rays hit, so the agreement of the two U8 columns is
intentional. The two continuous columns agree here because all complete
ray traversals have equal duration and the two partial columns happen
to balance their four-ray errors internally. This is not true in general.

## Occlusion breaks the shortcut

At p=0 introduce a full black plane. Give the band relative reversed
depth (d−u)/1024 against the plane at 1/2, so white wins only before
u=d. The projected motion stays the same. The spatial contact list by
itself predicts 384 in every case. At U8 both estimators still give zero.

| d | Continuous time × 4 points | Continuous time × exact area |
|---|---:|---:|
| 98 | 0 | 1 |
| 105 | 64 | 64 |
| 106 | 80 | 81 |
| No blocker | 384 | 384 |

Intersect each ray interval with [0,d), or cut the **geometric** ramp at
d and integrate to its left limit. For 97 < d ≤ 109 the exact numerator
is (d−97)². At d=98 the largest exposed x is 1/16, left of every ray.
At d=106 the band still has 9/16 coverage immediately before the jump.
Interpolating from the last visible knot to a *zero* endpoint at the
jump gives the wrong integral. A need for the correct order **between**
poses survives perfect silhouettes. Conversely a static band [3,5) in X
at p=0 contributes 1/8 at every time and misses all four offsets: no
temporal refinement repairs that purely spatial case.

Arithmetic check (no build): directly summed the 256 unit-u midpoint
overlaps and point hits for all 17 columns, with and without the depth
cuts. These midpoints are exact here since every bend, point contact and
depth change lies on an integer boundary. To reproduce independently of
the event list, for k=0…255 below d set u=k+1/2, and add 2L(u) and
8 times the number of offsets inside the band to the respective exact
area and four-point numerators. For U8 use u=32j instead and factors
64 and 256. All four sums and the listed depth controls above checked.

## Charge discovery before comparing with replay

- One owner with known linear motion: read both endpoint extents, take
  their union bounds and enumerate 17 candidate columns. Per column,
  generate four contacts, clip to [0,256], evaluate only the nonempty
  ramps and plateau. That's 68 proposed contacts, 64 internal with
  duplicates, 49 positive pieces (15×3 + 2×2). A shared edge sweep can
  instead generate **32** internal crossings (16 grid lines × 2 edges)
  and distribute them to both neighbours. One cropped pixel needs only
  four contacts and three pieces. For the moving depth plane add one
  competitor, one relative depth root shared over the row and a clip
  against that time; d=106 leaves only one partial ramp in pixel 0.
  These counts assume the owner and blocker are supplied, not inferred
  from the poses. No general ordering or motion-discovery cost is hidden
  in the counts: those cases are outside the fixture.
- Dense U8 replay would visit 136 column-poses or 544 points. **Tight
  per-pose binning** needs eight pose extents and just eight occupied
  column-poses (eight overlaps or 32 points), none inside the slit.
  It cannot see the omitted support. The direct 256-midpoint check
  visits 4,352 column-poses. None of these counts is a timing ratio.

Keep event integration as a reference for known affine motion with
swept, pre-occlusion access to the geometry. Reject a correction triggered
only by sampled winners or total energy. The [pulse](../motion_support/README.md)
needed a non-monotone track, [relative cover](../relative_cover/README.md)
asked whether *any* point escaped, and [spatial clipping](../visibility/README.md)
measured a single pose. Here even one monotonically translating strip
does it, and the missing quantity is **area times duration**. For a
spatially constant varying signal g(t), integrating these linear ramps
also needs the first time moment of g, not just its integral over the
support. No shading, colour error or throughput inferred.
