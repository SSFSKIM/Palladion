# Local 3D revision on an orbit: reuse the outside, redraw the cone

**Test an edit-bounded worklist before retaining eight full fragment
pools.** This cut handles a camera moving *inside* each exposure.
No fragment is transported between different camera poses. Instead
compare corresponding poses of two revisions. For a local opaque edit,
bound the old and new effect, keep the rest of an already successful
picture, and regenerate everything that could enter those pixels.

**The cut passed the [CPU candidate comparison](2026-12-20-orbit-edit.txt)
at e910ae4bf.** The old admitted list alone would miss 55,913 new
links. The proposed triangle rejection lost no raw candidate in the
guard rectangle. This promotes a local fresh raster comparison, not
a change to a preset.

Worked analytical fixture at 60a36a37b, not device results or a
change to rendering. Start with frame 51 of W-3d, 1920×1080, eight
steps, 60 fps and half-frame shutter. Keep the full orbit and all 13
meshes, remove cards and screen overlay in **both** versions. Lower
only the small opaque emissive sphere (draw 5, one-based) by .125 m
at every step. Keep ordinals and lighting. It emits to the eye, not
to a scene query. A moving shadow, reflection or nonlocal operation
would invalidate the locality argument.

## What's worth keeping

* Same picture: prefer the actual cache. Here the sphere model enters
  the draw leaf, hence scene3, hence **every** view key; even the
  unchanged meshes don't give a whole-view hit. Entities are outside
  colour hashes. See `cpp/scene/src/hashes.cpp:75–114` and
  `cpp/graph/src/today.cpp:58–77,106–149`. The current within-shutter
  region test returns full for multiple cameras
  (`cpp/render/regions/src/regions.cpp:64–79`). That is correct for
  time variation and answers a different question.
* Same pose across revisions: the camera, geometry, material and
  shading inputs for each transparent fragment still match. The
  [raw capture](2026-12-20-transparent-reopen.md) could keep them,
  but must include samples hidden by the old sphere. A full 32 B
  list + 8 B directory per pixel for all poses would require **at
  least 1,093,446,208 B** in the [archived mesh model](2026-12-17-pick-front/observed.txt):
  30,022,994 already accepted records ×32 + 16,588,800 ×8. Raw
  coverage is a superset. These are synthetic two-sided CPU counts,
  not native cardinality, an information bound or peak fresh storage.
  A single frame consumed immediately is very different from retaining
  this many bytes per position across a revision.
* Local fresh: one full linear picture at 16 B/pixel is 33,177,600 B.
  Even if a private opening winner token were available at another
  4 B/pixel, rebuild current IDs; the visible IDs port is frame-local
  (`cpp/graph/include/palladion/graph/forms.h:13–14`). If no valid
  winner proof, charge a fresh opening. For a consumer that needs only
  colour, no pick saving is counted. A retained full picture is not
  mutable scratch: a copy into a new dense picture alone can cost
  66,355,200 logical read + write bytes. Include seed, any discovery,
  publication, holds and whole output. A repeated edit inside a known
  bounded region might justify keeping **regional** raw hits instead;
  the eight directories cost 2,981,888 B here. The new CPU run
  counts 1,167,491 raw patch links (peak 146,472 per pose), so
  40,341,600 B for all eight lists plus those directories. This
  excludes exterior colour, opaque ends, other scratch, publication
  and history. Don't multiply total links by area fraction.

## Support of the edit

Use the camera and sphere formulae from `perf/tools/w3d/src/w3d.cpp:67–77,92–99,241–295,357–432`.
For k=0…7 put t=(51+k/16)/60, a=35°+90° t, L=√60.25,
r=2.6 cos(πt−a), q=2.6 sin(πt−a), and
z=.9+.3 sin(2πt) minus the revision offset. In camera right,
down and forward coordinates, the centre of the edited object is

    q, b = (2r + 7.5(1.2−z))/L, d = (7.5(7.5−r) + 2(3.2−z))/L.

The angle πt−a goes from 41.5° to 42.15625°. The two versions fit
q=[1.72,1.75], b=[1.01,1.15], d=[6.01,6.08]. With F=540/tan(20°),
u=(x−960)/F and v=(y−540)/F, the left and right plane tests use
(q−ud)/√(1+u²); likewise b,v at top and bottom. At x=1299 and
1501 and y=707 and 925 the inward distances exceed .322, .414,
.323 and .396 m respectively, even using independent extremes.
All vertices fit the .3 m ball. Allow .01 m margin, three pixels
of outward padding and round to 8×8 tiles. Thus use

    [1296,1504) × [704,928) = 728 tiles = 46,592 pixels (2.25%).

This bounds **both** versions, all four lanes, all poses. Rebuild all
372,736 pixel-steps there, including step zero and every term of all
four sample stacks. Do not keep the old opaque end or sort just the
new sphere. The old position can expose a fragment absent from every
old admitted list. The area is not a bound on layer work.

## Inverse query on original triangles

Expand the rectangle by another 4 px on each side for this query.
Resolve only the original inner rectangle. The guard is a model
assumption; for a native implementation require the actual prepared
matrices, clipping, floating error, subpixel and interpolation
neighbourhood to fit. Invalid certificates select the original batch.

* **Torus:** contained in the radius 1.85 ball about (0,0,1.3)
  under every rotation. Its camera centre is (0,−.75/L,L−.2/L).
  Perpendicular distance from the ray is
  √(b²+d²−(d+bv)²/(1+u²+v²)). It increases with positive u,v in this
  box (b negative, numerator's unsquared dot positive). Already
  >1.907 m at x=1292, y=700. Omit 147,456 triangles.
* **Band, both panes, three axis boxes:** the right coordinate
  is −X sin a + Y cos a. For the band centre (1.9,−1.3) it is
  below −1.26, and the local radius is ≤1.35. For panes it is
  negative, for the axes below .04. All of these have forward
  distance >3 m. Every ray here has u>.223, requiring right >.669.
  Omit 49,152 + 64 + 36.
* **Horizontal cuts:** at any world height Z, a ray reaches camera
  radial and tangent coordinates
  `r = 7.5−(3.2−Z)(7.5−2v)/(2+7.5v)`,
  `q = (3.2−Z)Lu/(2+7.5v)`. Denominator positive throughout.
  The saddle lies within Z=[.95,2.25], so r>1.664, q positive.
  In its local basis, angle a−36° t is between 80° and 82°. Thus
  local y = r sin(angle)+q cos(angle) >1.63, beyond the saddle's
  1.6 limit. Omit 131,072.
* **512² height field:** Z=[.84,1.56] encloses every vertex and
  planar facet. At a=111.5° evaluate the eight corners
  x∈{1276,1508}, y∈{692,932}, Z∈{.84,1.56} (a slightly wider
  control). X=r cos a−q sin a lies in [−2.816,−1.780], Y=r sin a+q cos a
  in [.296,4.057]. Each coordinate is linear-fractional with fixed
  denominator sign in each argument separately; corner bounds suffice.
  The horizontal norm is <5 m even from these coordinate bounds.
  Rotating another ≤.65625° moves either component by <.058 m.
  Thus X<−1.5 and Y>0 with slack. In the original 6 m grid keep
  only cell columns [0,128) × rows [256,512), **65,536** triangles.
  The grid never invokes its degenerate skip: distinct x,y grid points
  remain distinct in float. No re-tessellation or normal change.

Keep floor, opaque sphere, transparent sphere and dish whole. Per pose
the retained triangle count is 2,048 + 9,024 + 65,024 + 65,280 +
65,536 = **206,912 of 993,444**. U8: **1,655,296 vs 7,947,552**
even against a fresh full-mesh scissor. The latter restricts fragments
but still submits every vertex. No credit on a fresh arm already
using this worklist. These are input counts; hardware can cull after
submission too.

The surviving grid uses 256 separate contiguous strips in index order.
With today's vertex pull (`shaders/view3d/bind.py:54–63`) one draw can
address original index word
`(256 + vid / 768) * 3072 + vid % 768`, vid in [0,196608).
First word 786,432; last 1,570,559. Compare 256 ordinary ranges if
the extra vertex arithmetic disturbs compilation. Keep ordered source
indices, original draw numbers and front-face rules. Charge per-pose
support, range setup and eligibility even with resident mesh hits.
This differs from [whole-view inverse culling](2026-12-17-grid-work/README.md):
the rejecting test is a bounded edit frustum, not a search for
triangles missing every sample in a full image.

## What would falsify the saving?

`gpu::RenderArea` sets a scissor while retaining the full viewport on
both backends (`cpp/gpu/metal/device_mtl.mm:1582–1585`,
`cpp/gpu/vulkan/device_vk.cpp:2006–2021`). It does **not** shrink the
attachments or make load/store regional. Keep guard coverage and
original derivatives; guard any side effects before using patch-local
addresses. Compare fresh full, scissor-only and culled on the same
backend, including sample-depth arithmetic, packed colour, draw ties,
opening picks where requested and original refusal behavior.
Check the unchanged exterior against a complete fresh rerender too.

Today's view is full-extent. A skipped region is not initialized
storage. A reader expecting a whole intermediate, an unproved change
to numbering or shading, or a missing seed forces fresh work unless
the required exact product can be supplied. A previous successful
exterior is only reusable with unchanged per-pixel demand and inputs;
bound, admit and judge the new pools, tails and retries. No inferred
slot reduction or change to a public product. Test this cut first for
a colour-only local revision with a validated exterior, not for a new
frame at another time or a relight.

## CPU comparison

One untimed serial Linux CPU run, 1 GiB limit. Both revisions share
the archived scan converter; the test filters a full candidate stream,
not two physical draw submissions. In the edited rectangle a lane-first
walk restricted to retained faces matched the full face sequence,
per-lane opaque ends, admission bits and sample-zero front draw.
Every exterior pixel-step matched its seed on raw transparent
identity and coverage, accepted masks, opaque ends and front draw.

| Quantity, eight poses unless noted | Count |
|---|---:|
| Exterior pixel-steps checked | 16,216,064 |
| All accepted transparent links, original → edited | 30,022,994 → 30,075,804 |
| Patch accepted links, original (by subtraction) → edited | 1,003,803 → 1,056,613 |
| Patch transparent lane candidates → edited admissions | 2,319,931 → 2,128,879 |
| Reopened / newly blocked lane occurrences | 122,390 / 3,824 |
| Newly nonempty / newly empty links (latter by subtraction) | 55,913 / 3,103 |
| Changed opaque lane ends | 715,274 |
| Opening draw changes | 394 |

The wrong-exterior control leaves x<1400 stale within the edit
rectangle. It misses **433,013** changed opaque ends, **37,705**
changed transparent masks and **391 of 394** opening draw changes.
An unchanged count or a visually hidden edit isn't a sufficient
test. This is a hit comparison, not a colour measurement: no native
interpolation, light evaluation, glyphs, graph replay or encoder.

[orbit-edit.cpp](2026-12-20-orbit-edit.cpp) consumes the archived
two-sided, snapped rasterizer **before** opaque clipping. On both
versions it rejects any sphere sample outside the edit rectangle or
any omitted face sample inside its 4 px guard. Inside the rectangle
it pairs raw transparent hits by original face and four-bit coverage,
rechecks admission against each opaque end, and counts reopened
lanes, wholly new records, and sample-zero opening draw changes.
The full seed for the exterior check is verifier-only. The unedited
link count reproduced bc28d3a60.

One C++20 TU, serial, assertions on, 1 GiB limit. In an assigned CPU
checkout use the [pick probe's](2026-12-17-pick-front/run.sh) guarded
environment and include generation through the shallow source check.
For this TU change only the sphere translation in the extracted
motion lambda. Equivalent preparation with `w=perf/tools/w3d/src/w3d.cpp`
(blob 55da1ea0c) and `r` the probe's private temporary directory:

```sh
sed -n '22,76p;92,180p;374s/\[&\]/[]/;378s/sphere_centre(tk)/sphere_centre(tk) + V3{0,0,editZ}/;374,386p' "$w" > "$r/geometry.inc"
sed -n '239,294p' "$w" > "$r/draws.inc"
d=docs/doperpowers/ledgers
sed 's/Scene(int w,int frame/Scene(int w,double frame/' "$d/2026-12-17-moving-frontier/projection.h" > "$r/orbit.h"
```

Use `-I"$r" -O2 -std=c++20 -ffp-contract=off -fno-fast-math`
on `$d/2026-12-20-orbit-edit.cpp`. No half helper or renderer build.
