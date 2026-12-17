# Once the silhouette is exact, what lighting must be rerun?

**CLIP1**. [Probe](clip.cpp) at `b6f3c0cd4` (`build clip`, then
`clip`), [measurements](clip.txt). This complements a geometry-only
area repair. Unlike the [shot GGX study](../2026-12-17-shot-ggx/README.md),
the centroid is an integral over the **actual clipped polygon**, not a
mean of surviving sample positions. There can be no survivors.

## Target and controls

One projected opaque triangle over a constant opaque scene wall
(.008,.012,.018). No overlay, other geometry, sampling of normals from
a texture, MSAA extrapolation qualifier or hard shadow. Coordinates in
pixels relative to the principal point, y down. The triangle at t = 0
has vertices (−4.4,−3.6), (5.4,−2.5), (−1.2,5.75), positive forward
depths 4, 4.13, 4.06. Add (.54,1.33)t to each projected vertex.
Seven consecutive frames f = −3…3 with eight left poses t = f+j/16.
Prescribed projected motion, not a stock mesh capture or a claim of
rigid 3D motion. Focal length 247.273 px as on the W3d preview, except
for the orthographic control. Use the [double lighting and film](../2026-12-17-shot-ggx/film.h).
For screen barycentrics λ and positive depths z, the normal is

    normalize(Σ_i (λ_i/z_i) n_i).

The perspective denominator cancels on normalization; using λ alone
does **not** generally give the same answer. View direction is
normalize(−x,y,focal), or (0,0,1) for orthographic. Material constant
over the primitive. A directional light is **spatially constant**:
there is no light interpolation to do. It changes in time, so retaining
its opening direction is a separate diagnostic.

- Flat normal (0,0,1), orthographic or perspective. Roughness .065,
  pre-exposure .004. The orthographic case is spatially constant even
  as the light moves. Perspective isolates view changes.
- Smooth normal, roughness .35 or .15. At each initial vertex (x,y)
  take normalize(.062x,−.062y,1). Aim a moving lamp near the edge
  joining vertices 0 and 1 at mid-shot. Pre-exposure 1 or .20.
- Same smooth normals under a grazing directional light crossing
  the lighting terminator. Brighter diffuse paint. Not occlusion by
  a blocker.

Compare only pixel-frames having a partially covered pose. Integrate
light over space and time **before** AgX and sRGB. To isolate the
edge repair, hold fully covered poses at their original centre value in
all arms and the primary reference. Separately compare to integrating
those poses too. This distinction matters when a full pixel also
under-resolves the specular lobe.

## Area and shading

Clip the triangle to each pixel box by half-planes. Sum a fan of
positive triangles for area and first moment. A four-point baseline
uses the standard coverage positions and the extrapolated centre
colour of the primitive, only where any position is covered.

- **Drop**: use the exact area with that existing colour; if the
  primitive supplied no sample, lose the region to the wall.
  **Reuse**: instead shade those missing regions at their centroid.
  **Centre**: grant a centre evaluation even with zero covered points.
- **Centroid**: reevaluate normal, view and BRDF at the true area
  centroid. Isolate each input by freezing only that one and comparing
  with the centroid, not by adding unsigned errors. **Vertex** instead
  perspective-interpolates the three shaded vertex colours at this
  centroid. Shading does not generally commute with interpolation.
- **Split**: the sign of N·L equals the sign of
  Σ_i (λ_i/z_i)(n_i·L), affine in screen coordinates. Clip to its
  positive side. On the rejected part the direct term is identically
  zero, even with varying view; the ambient and emissive terms are
  constant. Shade the lit part once at its own centroid.
- **Quadratic**: same split; integrate the lit fan with three samples
  per triangle, equal weights at permutations of (2/3,1/6,1/6).
  This integrates a quadratic radiance field exactly, **not** GGX.
  **Local** chooses quadratic instead of split-centroid only if the
  maximum sum d of unit-normal and half-vector chord changes from the
  lit centroid to a vertex exceeds .35α and the centroid normal and
  half-vector are closer than d+3α (α = roughness²). A heuristic
  with no error certificate. It needs those normalized directions
  before deciding; it does not query the reference.

### What is certifiable

For constant material, no texture or spatially varying attenuation
and fixed facing, a spatially constant normal **and** orthographic view
make a per-pose shade sufficient for any clipped area. If none was
generated in a pixel, the value may come from anywhere on this same
primitive and pose. Equal normals alone are not sufficient in
perspective. Separately, if the affine horizon function is nonpositive
on every polygon vertex (for each lamp), the ambient plus emission
is exact there. This assumes the interpolated normal is defined.
A centre **outside** this dark piece can still be illuminated: use
the constant term, not an unchecked copy. These are real-arithmetic
facts, not native bit-identity assertions at a floating-point boundary.

Even an exact centroid does not certify constant light. For example
take a square symmetric about x = 0, orthographic eye and lamp both
(0,0,1), and either constant normal or normalize((s x,0,1)) with
0 < s ≤ 1. The latter is achievable with opposite equal tilts at the
ends of an affine strip. Both centre normals and colours match. The
Lambert cosine in the second case averages strictly below one even
though the centroid cosine is one. Choose dielectric roughness 1:
D and Fresnel are constant and the folded Smith factor is 1/(4c)
for c = N·L here, so the projected specular term is constant. There
is no cancellation for positive diffuse paint. Area and centre colour alone cannot recover a nonlinear
lighting integral.

## Results

**Reusing centre colour requires a source for uncovered-by-samples
pieces.** Across 56 poses there are 2,082 partially covered pixel-poses.
Of these, 506 have zero samples (20.94 of the total 952.08 pixel
areas, largest .2432). Another 366 have all four samples despite
partial coverage. An edge flag based on differing lanes misses both
populations. For the orthographic constant-light case, using the
clipped areas but dropping pieces with no colour still misses by
111.84 codes. With a source for those pieces, reuse is exact to
2.6e−13. One non-spatial shade per pose suffices there.

335 pixel-frames containing partial coverage. RMS over continuous
0–255 RGB codes / peak channel error, compared to the partial-only
reference. Same motion, lamp and material within each column.

| method | flat perspective | smooth .35 | smooth .15 | terminator |
|---|---:|---:|---:|---:|
| four lanes | 5.47 / 34.98 | 4.79 / 23.52 | 5.75 / 49.28 | 2.48 / 13.64 |
| drop | 4.45 / 30.36 | 3.54 / 23.52 | 6.08 / 52.37 | 1.70 / 17.38 |
| reuse + missing centroid | 2.96 / 11.58 | .655 / 3.22 | 5.31 / 46.33 | .495 / 2.67 |
| centre everywhere | 3.31 / 15.90 | .753 / 3.76 | 5.87 / 51.26 | .562 / 3.12 |
| centroid | .419 / 1.58 | .352 / 2.35 | 4.30 / 32.20 | .181 / 2.06 |
| vertex | 34.08 / 141.32 | 16.50 / 92.77 | 23.16 / 174.30 | 7.89 / 36.19 |
| split | .419 / 1.58 | .352 / 2.35 | 4.30 / 32.20 | .0032 / .014 |
| quadratic | .0046 / .030 | .0049 / .039 | .687 / 6.43 | .0000044 / .000033 |
| local | .387 / 1.34 | .283 / 1.94 | .695 / 6.43 | .0032 / .014 |

**What changes at the centroid?** Peak change from the fresh
centroid value after changing only the stated input on partial poses,
including all the exposure weights, film and other poses. Not errors
against the integral and not additive.

| freeze or substitute | flat perspective | smooth .35 | smooth .15 | terminator |
|---|---:|---:|---:|---:|
| keep centre view | 16.16 | .125 | 1.86 | .003 |
| keep centre normal | <1e−9 | 4.26 | 69.70 | 3.16 |
| keep opening lamp | 6.46 | 1.22 | 11.13 | 1.79 |
| omit perspective correction on N | <1e−9 | 2.53 | 15.43 | 1.81 |

Even with all three inputs correct, at .15 the **nonlinear**
centroid residual peaks at 32.20. Of the 335 observations, 29
have a rounded-channel error >1 there, 12 with quadratic, also 12
with local. And fixing only partially exposed poses cannot fix
interior undersampling: against integration of *all* poses on this
same subset, quadratic still peaks at 13.06 at .15, 1.58 at .35,
1.45 flat perspective and .84 on the terminator.

### Work including discovery

The simple diagnostic visits 23,408 pixel boxes per case, 274,128
signed half-plane tests (including repeated endpoints), 8,273
vertices in the final partial polygons. The original four-lane arm
needs four point predicates per tested box, and has a centre for
1,576 of the 2,082 partial pieces. If refining after rasterization,
reuse needs 506 **additional** shades, full centroid 2,082.
If replacing the original shade up front, count only 2,082 in
either case. Vertex needs just 168 across this single triangle's
poses, plus interpolation, but is a poor stand-in. Fully covered
poses add 1,515 centre shades to these direct comparisons. The test
computes all alternatives and extra reference checks, not separate
timings. Access to the original primitive and its inputs is assumed.
Keeping area and two first moments would cost 12 bytes per partial
piece as floats, before owner and pose addressing. That cannot
reconstruct the polygon for a horizon cut or fan evaluation.

Splitting adds 10,355 signs on the partial polygons. In the grazing
case 1,103 pieces are dark, 152 straddle the horizon, so only **979**
need a direct-light centroid, with lower error than plain centroid.
All other cases are entirely lit. Quadratic costs 12,321 lit query
points (5,718 grazing). Local inspects normals and half-vectors at
8,273 vertices in the fully lit cases plus the lit centroids. It
escalates 200 pieces at .15 for **3,106** total lit queries, versus
567 at .35 for **6,132**. At .15 it tracks the much costlier quadratic
answer closely in aggregate, while at .35 it still misses by 1.94.
No inference that its extra tests pay on a GPU.

### Checks and decision

Per-pose sum of clipped areas matches the triangle within 2.2e−14;
area times the raw affine normal matches the fan integral within
2.3e−16. The reference uses tensor Gauss on each lit triangle via
a unit-square map with the collapsing edge's Jacobian. Compare 18²
to 36² nodes per triangle; both together took 11,561,940 evaluations
per fully lit case and 5,496,660 for grazing. Partial-only reference
sensitivity <3.5e−8 codes, fully covered per-pose sensitivity
<8.5e−9 linear. Both share the geometric clip. Not a proof of
continuous time, native precision or a real-shot incidence estimate.

**Retain a way to evaluate attributes on newly discovered pieces,
not just area and old colour.** Flat orthographic and fully dark
regions admit exact cheap paths; the affine terminator is worth
separating when present. For sharp highlights, the missing information
is the variation of the lobe over the visible area. A fresh centroid
alone is not an adequate upper-quality reference. This changes what
an experimental area repair must compare against, not the renderer
or its sample policy.
