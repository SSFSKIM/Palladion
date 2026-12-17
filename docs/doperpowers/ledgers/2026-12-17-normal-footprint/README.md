# Material footprints: a lighting ambiguity even at fixed full covariance

**FOOT1** [standalone diagnostic](normal.cpp), pinned at `3074a8245`.
Use this directory's runner `build normal` then `normal` on the
allocated CPU checkout. A normal-mapped opaque plane with an explicit
axis-aligned box footprint in texture space. Varying normals are
shading normals only: no displaced geometry, visibility change or
microfacet self-occlusion beyond the BRDF. Equal texel areas have equal
projected weight. Use the [shot GGX and film](../2026-12-17-shot-ggx/film.h)
in double, neutral .18 base, no emission and the fixed shot lamp
energy and environment. Average **scene light** over position and
time before the view. Roughness stays .35 for all motion comparisons.
This is neither a new material nor evidence for changing the roughness
to represent antialiasing.

## Information lost before shading

Take slope vectors s = tan(.36) (cos φ,sin φ) at m equally spaced
azimuths, weight each by 1/m. Compare with a second distribution
rotated by π/m. For m=4 or 8 the first and second azimuthal harmonics
sum to zero on **both** sets. Thus the two slope means are exactly
zero and the entire covariance matrix is exactly

    ½ tan²(.36) [1 0; 0 1].

The xy term is included. Unit normals are normalize((s,1)), so their
first two raw moments also agree by constant tilt. This is not just
matching one scalar spread or using a covariance reconstruction
that forgot orientation. Feed a moments-only method the same exact
five numbers and the same light and view. It must give the same
answer for both. At any position the larger of its two display errors
is at least half the actual channel gap. `halfGap` is the largest
such lower bound over the tested track, even if the estimator could
do unlimited work or change its lobe width. It does not cover access
to spatial sub-footprints or additional material descriptors.

Use a frontal view and rotate the half-vector around that tilt ring
over 128 frames. Reflect the view about H to get the lamp. Eight
midpoints over half a frame. Check measured moments against the
analytic common ones within 1e−14. Also use roughness .90 in a
separate broad control. `cubaturePeak` uses the particular covariance
estimator below; the lower bound does not depend on it.

## Moving test and equal storage cap

Build each representation from the input map **before** supplying
the trajectories. Both see identical 64×64 piecewise-constant slope
texels. The first map uses a repeating 2×2 four-direction tile on each
half; the right tile is rotated by π/4. All eight slopes have an
additional .27 radian twist. The second map has many distinct tilts
(.17–.47) and perturbed azimuths. No map swaps mid-track or fitted
highlight samples are given to either builder.

- `cov8`: sum sx, sy, sx², sx sy, sy² into five float32 integral
  images. Recover mean and covariance on the moving box. Apply a
  Cholesky factor to eight uniformly angled sites of radius √2 and
  add the mean. This matches the first two moments for a positive
  definite matrix. The code clamps negative radicands at zero.
  Shade those eight slopes with equal weights. `covBack` counts
  any reconstructed sites with N·V ≤ 0, using the existing shader
  model's clamp rather than discarding them.
- `mass8`: choose eight slope representatives by farthest-first
  initialization starting with texel zero and five Lloyd iterations.
  Assign each texel to its nearest representative. Store eight
  integral images of unsigned 16-bit **counts** and one shared
  dictionary. Accumulate weighted GGX results at the representatives.
  All lobes keep their original roughness. This can preserve a
  discrete distribution exactly but cannot recover variation inside
  a representative's region.
- Both prefix tables have 65×65 entries, built with double row
  scratch. Bilinear interpolation at each of the four box corners
  integrates piecewise-constant texels including fractional edges,
  modulo rounding. Arithmetic after storage is double. The resident
  cap is 84,500 bytes, the five-float cost. Count totals ≤4,096 fit
  uint16 here; larger maps would need tiling or wider totals.
  The lookup can touch 16 records per query (320 B moment vs 256 B
  count before cache, plus dictionary access). Both budgets exclude
  the common source and build scratch.
- `points8` and `points64`: fresh Hammersley sites in the current
  rectangle using a fixed bit-reversal order. No table. `time8`
  instead integrates every overlapped texel at its exact overlap
  area on the same eight shutter poses. Target: direct area at 64
  poses, with 128 for a reference sensitivity check on every frame.
  `massSameRate` compares directly with `time8` to separate temporal
  error. All counts refer to one sequence of shading sites, not frame
  times. `adjacent` is the RMS change of signed RGB errors between
  consecutive frames, not including the wrap; `gt1` counts frames
  with at least one rounded channel off by more than one.

Use 96 frames per path. The frontal box is 12.75×10.4 texels, with
a full half-vector azimuth sweep. The stress changes both view
(inclination 1.075 rad) and footprint (31.25×1.15), and oscillates
half-vector azimuth between ±2 rad to keep the lamp above the plane.
Report the minimum source N·V. No conclusion isolates one stressor.

## Evidence

[Raw results](normal.txt). **No method using only the two moments
can be universally accurate here.** At .35, the four-spoke pair
forces at least 17.35 codes of worst error (rounded outputs differ
by 35); the eight-spoke pair still forces 6.57. At .90 the four-spoke
lower bound falls below .001 and the rounded answers match everywhere.
Do not extrapolate the severity from glossy to broad materials.

Peak / adjacent RMS error in display codes, 96 frames per row. Column
names count spatial GGX evaluations per pose except for direct area.

| chart / track | direct area, U8 | mass8 | cov8 | points8 | points64 |
|---|---:|---:|---:|---:|---:|
| tiled / frontal | .015 / .006 | .015 / .006 | 20.43 / 3.70 | 10.91 / 4.58 | 2.05 / .75 |
| tiled / oblique | .286 / .111 | .286 / .111 | 43.15 / 7.61 | 73.23 / 23.95 | 18.70 / 5.85 |
| varied / frontal | .004 / .002 | 14.87 / 2.50 | 14.04 / 2.83 | 16.68 / 8.98 | 6.40 / 2.70 |
| varied / oblique | .070 / .021 | 36.61 / 8.85 | 45.05 / 10.76 | 51.77 / 20.32 | 10.82 / 3.82 |

The 64→128 temporal sensitivity peaked below .009 code. On the tiled
map mass8 agreed with same-time exact area within 1.5e−12. Its eight
representatives suffice *because* there are only eight distinct
slopes. For the varied map even substituting the same shutter rate
leaves 36.56 peak at oblique view. The minimum source N·V there was
.0262. No covariance reconstruction in this test put a site behind
the viewer. Clustering by slope distance was not enough to preserve
the direction that caught the light. Under the thin footprint direct
area visits 53,815 texels over 768 poses, only about 70 per pose,
against 64 for the expensive point control. Direct area is a strong
option there even without reusing any shading between queries.
The frontal path visits 120,557 texels. The eight-site methods each
use 6,144 lighting evaluations per track. No timings or launch model.

The directional representation uses 67,792 bytes including eight
three-double vectors vs 84,500 bytes for the moments. This buys no
free discovery: 311,296 slope-distance tests per map before queries,
then the prefix construction. For a truly enumerated normal palette
a direct index supplied by the asset would avoid that search, and
a histogram of the actual indices would be a stronger exact control.
For this fixed chart the prefix counts are safe, not an unlimited
format. For a changed tile many prefix values can require rebuilding.

**Keep the distinction between a discrete palette and a continuously
varying field.** A spatial mass table can retain an exact finite
normal mixture at a lower storage cost than these moments. The same
byte budget does not make arbitrary eight-centroid compression
accurate. Neither changing roughness nor adding shutter poses would
restore information discarded by that compression. These are
diagnostic estimates under different identities, not identical
replacements for the renderer's current samples.
