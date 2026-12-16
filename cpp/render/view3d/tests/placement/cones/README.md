# Can a moving reflection be found before it hits a sample?

Private CPU study, not an engine path. On the W3d mesh shot with deliberately
narrow lobes, **integrate the small angular region that can contain the glint,
using the odd four existing shutter poses**. This kept most of the benefit of
eight additional poses. Two existing poses lost a held-out glint. Neither
changing the shutter schedule nor overriding roughness is a recommendation for
production.

## Test and controls

Use the 13 mesh draws, animated camera, rigid poses and 993,444 triangles
from the hash-pinned W3d source, without cards. Override all mesh roughnesses
by .10 at frame 17, .065 at 51 and .08 at 31 and 83, also on their respective
five-frame traces. `count` alone includes the authored values (rough=0
sentinel). Mesh inputs have float precision; the pinhole projection, visibility
stack, lighting and film are evaluated in double. No device sample snapping,
packed payload, binary16, shading reuse or GPU timing. Colour is unrounded
0–255 sRGB after the repository AgX matrices and contrast table. Adjacent RMS
is the RMS change in signed RGB error at fixed screen coordinates, not a
motion-compensated or perceptual score.

U8 uses four fixed spatial lanes at eight left endpoints over half a frame.
S16core replaces only the isolated contribution with a 4×4 grid per pose;
T128core uses one quasi-random point at each of 128 midpoints. The direct
reference independently intersects triangles and integrates full shading at
4,181 shifted lattice points × 96 midpoints. It shares the scene, frustum
candidate collection, compositing, BRDF and film. Changing space to 1,597
or time to 48 changed beauty by at most 0.172 or 0.008 respectively over
the 35 selected pixel-frames. Sensitivity, not rigorous error bars.

Select two sites per pilot frame by the largest predicted changes in a cheap
89×12 survey. Hold out frames 31 and 83 from that survey and pick the largest
predicted changes there *without* a reference, plus the worst disagreement
between visibility variants at 83. Follow each site ±2 frames, even when its
mask goes empty. These traces test severe cases, not average image quality.

- **Pilot, 20 observations:** peak / adjacent RMS: U8 83.47 / 38.18,
  S16core 12.33 / 6.91, clipped 8 left 8.96 / 5.34, 8 new midpoints
  5.49 / 2.54, 4 reused midpoints 4.94 / 2.44.
- **Held, 15 observations:** respectively 40.34 / 19.37, 23.51 / 11.78,
  11.48 / 4.89, 1.57 / 1.02, 5.57 / 2.48. Reusing only poses 2 and 6
  gave 35.37 / 13.43. Four uses U8 indices 1, 3, 5, 7. These are pose
  counts, not free access to all visible surfaces at those times.
- Replacing the core with its *reference* value still gave a pilot peak of
  5.57. Lower total errors can reflect cancellation with coarse visibility
  or off-core lighting. At (167,78) f83 the one-anchor estimate disagreed
  with per-point by 1.59, yet by chance beat it against reference (0.23 vs
  1.36); the exact-core-only estimate lost to U8 (1.65 vs 1.16).

## From surface variation to work

Write a = max(.002, roughness²). For unit normal n facing the eye and
h = normalize(sun + eyeDirection), a GGX distribution at least 4% of
peak implies (1−a²) sin²(angle(n,h)) ≤ 4a². Enclose positions and raw
interpolated normals in boxes per geometry BVH node. The sphere enclosing a
box gives an angular cap as seen from the origin; add the known rotation over
the shutter half-width and bound view movement using relative speed. A chord
bound on that movement inflates the half-vector cap. Test both signs on
translucent surfaces. Indeterminate caps keep the candidate. Repeat at leaf
faces; enclose the projected sweep with endpoint boxes padded by a second
derivative bound in the rotating camera basis. The bound is specific to these
motions, ideal arithmetic and this light; it is not a floating-point proof.

The initial implementation ORs draw bits into pixels, not a per-face list.
At each solve pose, collect the pixel frustum, retaining *all* draws for
visibility. Clip each candidate from a marked draw against four circumscribed
normal half-spaces and the pixel square. Normal divided by clip w is affine
here. Inflate the cap by the variation of h across the pixel. Integrate the
convex polygon by a fan and a seven-point triangle rule. At each point use
actual h and GGX; smoothstep from zero to full between 4% and 16% of peak D.
Weight by opacity and the product of nearer transmissions. Replace just this
premultiplied term in the U8 estimate, leaving its coverage unchanged. This
cannot recover a completely missing layer on a zero-coverage pixel, bound
the tails, or guarantee that four time samples catch a brief flash. Near-plane
crossings require a different clipper; the narrow-cone solve is not invoked
on the broad authored materials.

## What the counts include

- Build normal bounds once from all 993,444 faces. Full: 480,287 nodes,
  23,053,776 bytes. Compact: 35,389 heap slots, 424,668 bytes (six outward
  rounded signed 16-bit bounds; cut above groups of ≤64 faces). **Additional
  to** the pre-existing position BVH, vertices and face keys in this CPU
  model; do not assume they are already available in the renderer. The
  compact version trades f17 .10's 5,169 face tests for 15,458, reducing node
  visits from 5,807 to 2,163. It retained the full map in the four checks
  with one extra flagged pixel in one case. Four-byte draw masks take
  230,400 bytes at 320×180. No cap or overflow policy is modeled.
- 399–1,313 pixels flagged per 320 frame across the four stresses; 29–84
  changed by >1 code in the eight-midpoint solve, 9–17 of those had **zero**
  U8 core mass. Changes are not reference improvements. Even the cheap pilot
  had 3 and 2 cases worse by >1. At 1920×1080, discovery only, the full
  index selected 11,012–36,777 pixels in the two pilot frames at the two
  test roughnesses. With the actual broad materials the same criterion
  flags over half the screen. Do not apply this work to broad lighting.
- The initial 8-midpoint solve collected 488,420–1,516,170 faces across
  marked pixels, clipped 104,900–457,143, used 32,963–163,352 quadrature
  samples and made 12,787–65,107 visibility queries. At f83 this added
  14,122,212 intersection attempts over 65,463,976 U8 attempts. One stack
  query at the polygon vertex mean reduces the extra attempts to 2,978,068
  but misses intra-polygon visibility changes (>1 code at three pixels).
  Counts are not times: BVH walks, sorting layers, allocations, projection
  arithmetic and divergent pixel workloads all matter. No general visibility
  guarantee follows from these examples.

## Defer the visibility work, not its accuracy

Retain (draw, face) keys during the same sweep, including its original mask
writes. At each solve pose, project just these faces, emit a (pixel, posed
face) link per bounding-box pixel, sort by pixel then posed ordinal and
clip as before. Gather the full pixel frustum only on the first positive
quadrature point. A clipped polygon can be outside the true circular cone;
discarding those can change fan counts without changing any contribution.

At four poses this reduces visibility gathers from 1,596–5,252 to 140–429.
At f17 it replaces 758,051 frustum candidates with 72,552, plus 11,624
posed faces and 29,557 links. That costs 469,468 sort comparisons. Peak
logical payloads there: 23,248 bytes of swept keys, 697,440 of posed faces
and 59,328 of links, excluding allocator slack, pixel outputs, local
copies, visibility candidates, stacks and sort scratch. The largest linked
group at four poses across the frames was 57.

The remaining repeated ray tests are expensive. At the first visibility
query, project the candidate triangles into eight x and eight y intervals
inside this pixel. For each group of 64 faces, intersect the query's two
64-bit occupancy masks. Test all survivors and keep the same depth order;
near-plane straddlers get full masks. At f83, four poses, this cuts 7,087,312
extra intersection attempts to 1,138,809 with 245,328 extra vertex
projections, 495,586 bit insertions, 23,328 word clears and 128,605 word
ANDs. Across all eight runs the maximum mask payload was 1,664 bytes per
active group of pixel-time work. The full-frame linear contribution matched
the eager per-point solve (maximum difference zero in all four frames at
both schedules), without one-anchor reuse. This compares two implementations
of the same approximation, not two independent references.

## What escaped the map?

Directly project every triangle centroid at three shutter phases, ignoring
the angular directory, candidate bins and sampled visibility. Among unmarked
pixels select the closest alignment and a second, closest with changing
visible draw membership at U8. Run direct dense controls with **all** draws
enabled. These are eight adversarial spot checks, not an exhaustive search
or statistical bound. Even the nearest directions found were well below
the 4% core: maximum visible D ratio .01253 across the samples. No detected
core omission. But f51 (125,93) reached 1.59 codes of total error, 1.35
from replacing just the untapered specular term on the reference backdrop
with the U8 term, despite peak ratio .00248 or less. Spatial and temporal
control sensitivities were under .004 codes. A small fraction of a very
tall lobe can still matter. A threshold on relative D is not an error bound
on displayed colour.

## Receipts

In an admitted Linux CPU checkout run `bash cpp/render/view3d/tests/placement/cones/run.sh build`
then invoke the same script with the individual stage names. The runner
checks the W3d source hash before extracting the expressions, and checks
load, memory, disk and visible linker activity at each stage.

- `confirm.txt` (6eee6cd67): `check compact confirm`. Per-site peak
  columns follow the summary label order, then work for L8, M8, M16, anchor8.
- `incidence.txt` (4bc94c21b): `check compact count score incidence`.
  The 7,884 support witnesses are vertex and centroid checks at five phases,
  not area enumeration. `incidence` uses compact bounds and checks sampled
  U8 support over all pixels, not dense reference over all pixels.
- `reuse.txt` (c9dae2f30): `reuse`. Per-site columns follow summary order.
  vsCore comparisons hold the coarse remainder fixed; anchorGap8 compares
  directly with M8, not with reference.
- `queue.txt` (b4e46b26e): `check queue audit` before the mask sieve.
  In the audit, ratio is the centroid ranking statistic, visible is the
  largest ratio on any sampled visible layer, and space/time follow the
  quantity being perturbed (beauty or isolated untapered specular).
- `slabs.txt` (306efeb34): `check queue` with the mask sieve. Projected
  counts on the slabs line are visibility vertices; those on the posed
  line are for generating the emitter bins. Each link also projects three
  vertices in the clipping routine.
