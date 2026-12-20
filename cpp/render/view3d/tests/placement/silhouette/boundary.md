# R15 area from the boundary alone

**Replace coverage on pixels the contour enters, not just pixels with
a mixed mask.** For a single simple oriented silhouette the correction
needs neither an image-wide prefix scan nor another point query. There
are two separate results: a local area reduction for polygon edges,
and a specialized way to find those edges on the actual W-3d sphere.
No claim about shading the resulting pieces.

[Private probe](boundary.cpp) and [controls](boundary_check.h) pinned
at 91ac35e04. The coordinator ran this pin under the same serial
Linux CPU lock and settings as the baseline; [all controls passed](boundary.txt).
Use the same extraction and
flags as [the clock comparison](README.md), compiling boundary.cpp
instead of main.cpp, with no arguments. This compares just the eight
R15 poses on each of the nine measured frames. It does not repeat the
dense references or modify the opening pick.

**Keep sparse edge discovery for the next RGB test.** Across 72 poses,
all 11,984 directed edges matched and 33,368 pieces touched exactly
the 21,384 partial pixel-poses. Of these **9,426 (44.08%)** had
unanimous four-ray masks, with errors up to .187867. Area agreed
with the full-box oracle within 7.62e−14; rounding to UNORM8 cost
at most .001960779, below the [.005 discriminator](balanced.md).
This verifies the scalar correction here, not the analytic moment
extension below. Discovery used 78,337 scalar signs and 180 narrowed
face tests versus 649,728 face and 974,592 edge tests in the oracle.
These are different operations; neither the mesh-specific sign
reduction nor a speedup is assumed on another model.

## One sum and one minimum per cut pixel

Split each directed silhouette edge at the integer grid lines. Work
in local coordinates [0,1]² on each piece a→b. Use the orientation
for which ∮ x dy is positive. Accumulate:

1. Add (a.x+b.x)(b.y−a.y)/2.
2. If a lies on the right wall add a.y. If b does, subtract b.y.
3. Among all endpoints on any wall, keep the **first** in a walk
   from (1,1) to (0,1), (0,0), (1,0), back to (1,1). Keep whether
   this endpoint **starts** its directed piece.

Add one to the sum exactly when that minimum exists and starts a
piece. The result is area. Untouched pixels retain their original
coverage. The minimum does not need endpoints paired or globally
sorted. Parallel sums still need a deterministic reduction order.

**Proof.** Close the oriented clipped contour with those portions
of the pixel wall inside the silhouette. Step 1 integrates all the
non-wall parts. Along the wall, x dy integrates to zero except on
the right side. Its cumulative integral on this walk is zero until
the right side, then y. Each inside wall arc runs from a piece end
to a piece start, giving step 2 by subtraction. An arc that passes
through the walk origin needs one more, since the entire walk has
integral one. This happens just when the first wall event starts a
piece. A simple contour with pieces here but no wall events lies
entirely inside this pixel; its direct integral already suffices.
This last case would fail for an isolated hole inside a filled
pixel. No unresolved wall coincidence, vertex on a grid line,
corner crossing or unverified multiplicity is accepted as a proof.

For x>.02 the single interior edge goes up, contributing −.02.
The first event is its start on the bottom wall: result .98.
All four standard points report one. A vertical strip (.02,.11)
instead has no covered point but contributes .09. Both are controls,
as are two disjoint inside wall intervals, an enclosed triangle and
a corner tie that must decline. Taking the fractional part of a
floating-point integral instead of finding the wrap can flip a
near-empty pixel to full or vice versa.

## Reuse the same split for linear shading

The [axis witness](axis-moments.md) needs the spatial centroid
of a **visible normal region**, not just its mass. For any monomial
xⁱyʲ replace x dy above with xⁱ⁺¹yʲ dy/(i+1) by Green's theorem.
Use right-wall endpoint values yʲ⁺¹/((i+1)(j+1)) and add
1/((i+1)(j+1)) on wrap. The minimum and start flag are unchanged.
For directed a→b, h=b.y−a.y, the two first-moment piece terms are

    Mx = h (a.x² + a.x b.x + b.x²)/6
    My = h (2a.x a.y + a.x b.y + b.x a.y + 2b.x b.y)/6.

The x>.02 control then has unnormalized moments .4998 and .49.
At each pose accumulate just **three** sums per region, not an
extra edge split: mass, Mx, My. Multiply the mass by pose time
for the temporal moment and combine all four with the same
shutter weights before division. A common internal boundary has
opposite directed contributions to the two regions, but each
needs its own wall closure. These are analytic extensions; the
standalone comparator below checks mass only. Neither the extra
sums nor the sparse boundary finder supplies an unseen material.

## Finding this mesh's edges without a full scan

Use the unchanged 96×48 generator, same weld and winding as
[geometry.h](geometry.h). Write Δ=π/48, c=cos(Δ/2), r=.3, and v
for the eye relative to the sphere centre. At azimuth and latitude
**midpoints** α,φ the ideal quad plane is

    n=(cos φ cos α, cos φ sin α, c sin φ),   n·p = r c².

Substituting each corner gives the same plane, including the
nondegenerate polar triangles. At fixed longitude put
R=v.x cos α+v.y sin α. Its facing test is

    g(φ) = R cos φ + c v.z sin φ − r c².

Find the first sampled row with g≥−.002 and the first with g≥.002
by two binary searches. Below both, skip. Above both, take the
whole quad. Test only the intermediate row's actual narrowed faces.
Why this works:

- |R|≤10.1, 2≤v.z≤2.6. At the two extreme row midpoints g is
  respectively below and above both levels. Throughout the band
  |g′|≥sqrt((2c)²−.303²)>1.97. At a crossing g′ is positive:
  g′ cos φ = c v.z − (g+r c²) sin φ. So each threshold crosses
  once, even though the function need not be monotone everywhere.
  The band width is ≤.004/1.97 < Δ.
- Each nondegenerate triangle has an azimuth edge of length
  ≥2r sin Δ sin(Δ/2) and a meridian edge of length 2r sin(Δ/2).
  Their angle has sine ≥c (the azimuth chord's radial component
  is at most sin(Δ/2) of its length). The cross product has norm
  >.000025. Both edges have length <.02. The [vertex error](README.md)
  <3e−8 m changes their cross product by at most
  6e−8(.02+.02)+(6e−8)². The relative vector to the eye has length
  <10.8 m. Dividing the scalar triple product error by the original
  cross norm gives <.00104 m including the moved base vertex.
  Since |n|≤1, |g|≥.002 leaves the true sign unchanged. These
  bounds concern the diagnostic geometry, not raster snapping or
  an additional model/view matrix narrowing.
- Emit the low edge of each guaranteed front column and the
  exposed meridian intervals between neighbouring column starts.
  Add the reversed edges of uncertain triangles found front;
  cancel opposite incidences. This is exactly the boundary of
  all front faces since every internal shared edge cancels.

Per pose this uses ≤96×2×6=1,152 scalar sign tests and ≤192 face
determinants. There are ≤96 latitude edges and ≤2×48 meridian
edges before the uncertain faces: each row's selected longitudes
are a single circular interval by the cosine test. Restoring
one quad per column adds at most four boundary edges each (one
triangle adds three; two cancel their diagonal). Thus E≤576.
Charge the precomputed grid, endpoint projections, cancellation,
splits and reductions too. The comparison oracle separately
projects all 4,514 vertices, tests 9,024 faces and 13,536 edges,
checks the single star cycle, and scans its pixel rectangle.

## Conservative size of the split stream

For the previously verified star-shaped contours, each pose at
1920 has **≤2,771 pieces** (320: **≤1,902**), not a measured count.
The bound uses the [camera coordinates](../lens_cover/mask.md) and
the [inner and outer radii](README.md) i=.29966, o=.300001 m.

- Depth Z≥√60.25−19.5/√60.25>5.24, transverse centre norm
  |C|≤hypot(2.6,.6)<2.67. The outer projected ball has major
  semiaxis f o sqrt(Z²+|C|²−o²)/(Z²−o²), by solving the tangent
  cone (C·s+Z)²=(|C|²+Z²−o²)(1+|s|²) in ray slope s.
  With f≤6×247.274 this is <96 px (preview: <16). Call the
  respective upper bound B.
- About the projected centre, shrink any outer sphere point's
  offset from the 3D centre by i/o. Its projected offset keeps
  direction and scales by at least (i/o)(Z−o)/(Z−i)>.99879.
  Each projected contour vertex therefore lies within .00121
  times its corresponding outer radial distance of the ellipse.
  That distance is ≤2B, not necessarily B, since the projected
  centre need not be the ellipse centre.
- More sharply, replacing the contour vertices by outer radial
  points needs only **one** radial difference per edge in the
  length bound. For outer vectors u,v and factors a,b in
  [.99879,1], |au−bv|≤|u−v|+|a−b| max(|u|,|v|).
  The outer chords follow the ellipse once by the star guard,
  so total length L≤(2π+2E×.00121)B. Each segment adds one
  piece plus at most |dx|+|dy|+2 grid crossings. Hence at most
  3E+√2 L pieces, rounded up above.

## What would count as a win

Compare **every oriented edge** to the full mesh oracle and **every
pixel** to the independent row integral. Require errors below 1e−9
and check UNORM8 rounding against 1/510 plus tolerance. Tally
partial cells missed by a mixed-mask trigger and their largest
absolute error. The [motion bound](balanced.md) then applies to
this scalar coverage at the original R15 times. Do not infer device
speed from counts: this comparator uses maps, a full mesh for
verification and double arithmetic. Unknown topology, clipping,
depth competition or spatially varying radiance still need a
different treatment. In particular, separate overlapping silhouettes
cannot be composited from their individual areas.
