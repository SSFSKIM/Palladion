# Identical finished samples, different backing exposure on W-3d

**A post-shading selector can prioritize work, not certify that no work
is needed.** The entire image of current sample records can agree even
when a *geometry-only* edit changes the dense result by 46 codes. For
a flat backing behind constant-opacity meshes a single producer-side
containment bit can distinguish this pair. For general matte coverage,
a silhouette bit can certify the spatially constant regions. Neither
bit reconstructs the missing values.

Source and archived measurements only. Pinhole mesh shot, f17 at
320×180, no cards or overlay. Use the same ideal camera, standard four
positions and eight half-frame left poses as [the outline study](README.md).
The equalities below concern geometric samples and the resulting
visible records, not raster snap, cache keys, command buffers, or an
assertion that native hardware ran the edited shot.

## Why the right edge of the vertical axis matters

At pixel (160,75) all four positions see an opaque end **at every time
throughout the shutter**. This is not inferred from a rounded W=1.

At `60a36a37b:perf/tools/w3d/src/w3d.cpp:91–99,241–251,357–403`
the vertical axis is a box [−.02,.02]² × [0,3] m. Camera azimuth θ
ranges from 60.5° to 61.25°, D=√(7.5²+2²), f≈247.272976 px. In
the basis of [the archived camera](../../shutter/gloss/world.h), the
right silhouette is the corner (−a,+a) with a the stored .02 half-width.
For row coordinate y∈[75,76], its horizontal offset from x=160 is

    u = a(sin θ + cos θ),     r = a(sin θ − cos θ)
    z = D(7.5−r) / (7.5 + 2(90−y)/f)
    edge = f u / z.

Here z is axial depth. To obtain it, intersect the row ray with the
vertical line's radial coordinate r. At fixed y, maximizing
(−X sin θ+Y cos θ)/(7.5−X cos θ−Y sin θ) on the square selects min X,
max Y: the derivative signs are those of Y−7.5 sin θ and 7.5 cos θ−X.
The line is well inside the vertical segment: even with |r|≤.029
the corresponding world height
3.2 + z(−2+7.5(90−y)/f)/D is between 1.6 and 1.8 m. The centre
line projects to offset zero and the box fills the interval.

Bound a by [.01999999,.02000001], f by [247.272,247.274]. Over this
angular interval sin+cos decreases and sin−cos increases. Using their
separate extrema in the positive factors gives

    .87898 < edge < .88326.

The rightmost lane is at .875, also the rightmost x of the archived
regular 4×4 grid. Selecting only four of the poses, or taking more
poses with those lanes, cannot see past this edge.

## Equal records even with fixed materials

Put an opaque, **white display-linear** mesh rectangle at axial depth
20 m, fixed to the camera, with projected top left (160,75), height
one pixel and width either **.877** or **1**. Two triangles, same
draw, same diagonal from top left to bottom right. This is a diagnostic
edit to the mesh input, not a claim that the archive included this
rectangle. It lies behind every mesh: the floor bounds even the
largest distance by D+√(6²+6²+1.2²)<16.34. Use black background.

- Both widths hit exactly the four standard locations in this pixel
  and no others. Even the signs of x−width·y in pixel-local coordinates
  are +,+,−,− for the four lanes in archive order in both cases.
  Thus the patch triangle masks, constant depth, material, normals
  and draw IDs agree. Vertex positions and barycentrics need **not**
  agree; they are not part of the finished records.
- Every one of those hits is behind the axis. No visible stack, shade,
  opaque depth, ID, equal-sample decision or spill payload changes
  anywhere on screen. Adding neighbours or the other shutter steps
  cannot distinguish the pair. A geometry hash or a changed-draw list
  would be an extra upstream observation, not a post-shading inference.
- The entire narrower patch is hidden. The wider patch receives the
  remaining transmission of the pixel. In the archive all mesh layers
  are scene-referred, so their total weight is W=1−T, where T is the
  product of (1−alpha) through all hits (zero behind any opaque hit).
  The far display patch adds T to O without changing W or S. See
  `60a36a37b:shaders/tier1/tier1_list.slang:28–70`,
  `shaders/view3d/resolve_store.slang:4–41` and
  `shaders/frame/composite_common.slang:122–141`.

**Numerical comparison without a new render.** The f17 row of
[quality.txt](quality.txt#L6) gives W=1, .9725873, .9725356 for the
four positions, contour replacement and dense reference respectively.
[Trace](../cones/trace.h) accumulates opacity × remaining transmission,
independent of the light and the colour assignment. The last number
uses 4,181 shifted points × 96 midpoint times; it is a declared dense
comparison, **not** an exact continuous integral. The original
[shot comparison](quality.h) at this site had 60.81078 peak-channel
error for both the four points and regular 4×4, .06155 for contour
replacement. Those errors are not the patch experiment.

1. To isolate visibility, assign black display colours to the original
   meshes, retaining opacities, ordering and facing; the backing patch
   is the only white material. Current sampled output is zero for both.
   Dense narrow is zero; dense wide gives
   255 × (1.055 × .0274644^(1/2.4) − .055) = **46.1312**, rounded 46.
   The contour weight instead predicts 46.0840. This uses the archived
   real-valued alphas, not a simulation of a second half conversion.
   The same record therefore describes both an exact result and a
   substantial miss. Returning a common estimate instead of deciding
   where to replay has worst error at least 23.06 codes on this pair.
2. Keep the original mesh colours and AgX. With black background and
   no overlay the same dense pair differs by .0274644 in each
   display-linear channel: W × view(S/W) is unchanged. Neither clips
   since the common term lies in [0,W]. The minimum sRGB slope in
   0–255 units is 255 × 1.055/2.4, so the separation is at least
   **3.07 codes** even without the unlogged S values. Do not add that
   separation to the original shot's errors.

## The least extra observation depends on the question

**This backing query.** Given the backing rectangle and certified
opaque box, ask whether the projected backing is entirely inside the
box silhouette for the shutter. The one-sided .87898 comparison alone
clears the narrow case; decline the wide case. This requires the source
extent and box/camera bounds, not an additional image. One binary answer
is sufficient for routing and at least two distinguishable states are
necessary to separate the pair. It does not give T. If T is already
integrated, that **one scalar** completely describes the contribution
of a spatially uniform backing colour for fixed coverage; it is not
enough for a later arbitrary texture or changed support.

**More general, fixed-pose spatial certificate.** For a constant backing
behind a black matte made of triangle sheets, uniform alpha per sheet,
consistent adjacency, no unresolved coincident keys, include the
backing boundary and mark a pixel when any projected open boundary,
opacity seam, fold, culling transition or clip boundary enters the
pixel. Ordinary adjacent triangles on opposite projected sides replace
one intersection by one, with the same opacity. Across the connected
unmarked interior each sheet's intersection multiplicity is therefore
constant. Ordering is irrelevant for the product T; even a depth
exchange cannot change it. With consistent boundary ownership and no
sample tie anomaly, every lane has the box mean. Treat uncertain
topology, clipping, sampling-boundary or degeneracy cases as marked.
A backing that can move **in front** of other surfaces also needs depth
events. A changing radiance needs the separate shading test. For a
continuous shutter the bit must cover swept events too; see
[the between-pose owner](../owner_events/README.md). Do not certify a
time interval from four or eight instantaneous masks.

**What the archive charges.** These are proxies for the certificate,
not a rerun of it with new guard or material logic.

- [Pilot](pilot.txt#L2) f17 tracks open edges and silhouettes/folds
  on the constant-draw-alpha mesh, not arbitrary new seams or clipping.
  It marks 35,297/460,800 pixel-poses (7.66%), 5,285/57,600 pixels
  in their union. A dense bitset is 7,200 B for that union or
  57,600 B for all eight masks. A union alone replays 42,280
  pixel-poses, **6,983 extra**. With the bit per pose the existing
  replacement used 255,912 rays and 58,966,878 triangle attempts on
  the marked sites vs 141,188 rays and 23,580,732 attempts there
  originally. Post-shading replay pays both. For sequential consumption
  the union plus one eight-bit pose mask per selected pixel is **12,485 B**
  and avoids those 6,983 extra visits. A 16-bit exclusive base per
  64-pixel word raises this to 14,285 B for random access (popcount
  earlier bits in the word). These are payloads only. The geometry
  pass still needs to form or compact the masks; a producer doing
  immediate replay need not persist a mask at all.
- Of those 35,297, **12,903** had equal sampled draw set and layer
  count but became mixed on replacement. Of 1,888 frame pixels whose
  two colour estimates differed by >1 code, 467 were uniform by that
  criterion on marked steps. Not a claim of identical *colours*,
  nor of ground-truth error. The equal-record proof is above.
- Discovery is not the price of writing one bit. The pilot builds
  1,492,422 edges (29,848,440 B), then checks 11,939,376 edges at
  eight poses. The [packet alternative](work.txt#L2) also keeps
  creases; at f17 it spends another 6,716,160 B of setup, 746,240
  packet visits, 623,584 edge tests and 492,350 orientation tests.
  If only triangle bins exist, the [single-pose conservative flag](../visibility/results.txt)
  instead routes 25,007 of 57,600 pixels but **1,779,252 of 1,943,711
  candidate references** (91.54%). Its mixed-mask control misses
  3,237 clipping sites. Do not compare one pose with an eight-pose
  union as equal workloads.

**Decision.** Keep a source-side exclusion test where support is
already available, including a narrow analytic containment test for
simple opaque blockers. A later consumer can read the bit and choose
where to replay; this need not be a new global geometry stream. Do
not build the entire edge index solely to produce that bit without
pricing reuse. For the general case retain access to pre-depth
candidates. A warning computed only on accepted shading hits cannot
find this pair; an unconditional retry remains valid but is not
selection.
