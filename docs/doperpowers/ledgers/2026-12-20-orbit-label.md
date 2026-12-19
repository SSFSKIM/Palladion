# Keep the moving label without another small decoder

**Compare the complete W‑3d scene, not just the bare meshes.** This
is a separate 1080p candidate, not a change to the
[4K mesh-only experiment](2026-12-20-orbit4.md). At frame 51 lower
both the sphere and its display-referred “light” label by .125 m in
all eight poses; keep all other labels and the eight-step overlay.
The label moves with the sphere in the source workload
(`60a36a37b:perf/tools/w3d/src/w3d.cpp:327–351,375–384,449–488`).
A sphere-only bound does not certify the edited picture.

Trade one column for one row. A **176×296** output rectangle can
span **3×5** histories rather than growing the old 4×4 to 4×5.
With one unchanged fill history it can use the same small codec
shape. The tighter right edge is a geometric result. The top is
conditional on checking the actual text proxy. The [CPU test TU](2026-12-20-orbit-label.cpp)
targets `pld_view3d_prepare_test` at **60a36a37b**, no device needed.
No compile or run of this TU, no native coverage, colour, file or
timing result. The earlier 1080p CPU receipt did **not** include cards.

## Damage, not a supplier rectangle

At 1920×1080 use [1296,1472) × [632,928), or 22×37 tiles of 8×8.
The supplier must re-evaluate **all** layers and the opening pick in
that rectangle, not paste the new label over an old opaque image.
The rest is usable only from the matching successful seed with
unchanged exterior dependencies. Keep the same shutter, view,
lighting, sample pattern, overlay, compositing and output transforms.
A nonlocal lighting or image operation requires a different proof.

* Sphere: use the [original camera coordinates](2026-12-20-orbit-edit.md#support-of-the-edit)
  with F = 540/tan(20°), L = √60.25, θ = πt−a. The three other
  sphere edges still pass with three pixels inset. For the right
  test take u = 509/F (x = 1469). Do **not** combine unrelated
  extrema of q and d. The revision increases d. In the seed,
  q′ = r > 1.92 and d′ = (7.5q−2.4 cos(2πt))/L < 1.7 with respect
  to θ here. So q−ud increases through the exposure. At k=7,
  θ = 42.15625°, q < 1.746, d > 6.034. Hence
  (ud−q)/√(1+u²) > .305 m for a .3 m sphere.
* Card: let (x,y) be a **padded** glyph corner in the label plane.
  The billboard basis is camera right and world up. Substitute
  q+x, b−7.5h/L, d−2h/L with h=.45+y. For example, sufficient
  bounds |x|≤.245 and −.08≤y≤.19 put all corners inside
  (1319,1467) × (637,742) in the ideal projection. These are
  sufficient conditions, **not** observed font metrics. At k=7
  an illustrative y=.16 m cap in the seed projects near line 647;
  the old supplier started at 648 and the old patch at 704.
  Neither the baseline nor a nominal font height is an exterior proof.
* The test uses `prepare_view` independently for each version,
  including the common per-glyph margin across poses from
  `cpp/render/view3d/src/prepare.cpp:281–308,343–372`. It projects
  the four actual corners from `shaders/tier1/tier1_card.slang:330–345`
  through the card draw's float MVP, **not** through its depth record
  or the glyph inverse. With positive W, triangles stay in the
  projected corner hull. It requires three pixels inset and checks
  that the seed proxy protrudes from the old mesh rectangle. This
  last control need not imply an actually changed pixel there:
  coverage, occlusion, compositing and output rounding still apply.
  A failed bound rejects the comparison, not the glyph.

## Do not lose both big mesh cuts when the top moves up

For fresh geometry expand the joint rectangle four more pixels.
Let Lp = 960X−332W, R = −960X+516W, T = −540Y−88W be inward forms
in clip space. Pull back by the prepared MVP as p·v+c. As in the
4K study require a maximum less than −1 pixel×W on the rejected
geometry at **each** step. The loose torus ball and saddle box from
the smaller cone are no longer good witnesses.

* **Torus** (draw 6): Lp+.30T. Its radius-1.851 ball gives a
  positive maximum. Instead each vertex is a point on a radius-1.4
  circle in local XY plus a vector of length .45. The upper bound
  is c+1.4 hypot(px,py)+.451 |p|. The spin tilts the plane away
  from this corner. As a scale check, in ideal world coordinates
  |p| <1592 and c at the centre <−2814. The rotated local Z axis
  over 459°…462.9375° has x>.489, |y|<.076, z>.858. With world
  px<−1540, |py|<138, pz<−337 this gives |local pz|>1020;
  even the loose upper estimate is below −380.
* **Saddle** (7): .626Lp+T. Vertices satisfy
  z ≥ .96+.25x² ≥ .60−.60x since |y|≤1.6. The second inequality
  is the tangent at x=−1.2. Relax the intercept to .599 for
  narrowing. With pz negative the upper bound becomes
  c+.599pz+1.601(|px−.60pz|+|py|). In this form the coefficient
  of x nearly cancels. Both supports bound convex combinations,
  not merely points on the smooth surfaces.
* **Sheet** (5): T+.112R rejects y≤−.75 and Lp+.575T rejects
  x≥−1.5 on the box [−3,3]² × [.84,1.56]. Thus keep rows
  [192,512), either full width or columns [0,128). Lp rejects
  the axes, panes and radius-1.351 band. Mesh layout and supports
  come from `perf/tools/w3d/src/w3d.cpp:115–158,241–294`.
* Keep 0,4,5,8,10 and **all** card glyphs in original order,
  including their global indices. Rows: 469,056 mesh triangles
  in five mesh calls per pose. Strips: 223,296 in 324 mesh calls.
  One further card call per pose uses two triangles per nonempty
  packed glyph. The scissor-only control takes all 993,444 mesh
  triangles and the same card call. No reduction in preparation,
  dispatches, opaque clears, full output, or retry cost assumed.
  These are input counts, not throughput.

The inequalities use double arithmetic on float records. As in the
4K study, actual device transforms, clipping, sample snap, helper
invocations and failure behavior must fit the guards. Keep the
original full viewport. Reject a disagreement with full fresh
linear, packed or opening outputs, including in the exterior.
The 4K adapter deliberately refuses this new workload.

## Fixed histories, different spatial order

For the private 450-slice BGRA control at
`20f2577e7:cpp/media/tests/delivery/orbit_inverse.c`, use **sorted**
IDs, unchanged throughout positions 48…53. The forward bank enforces
this at `cpp/media/tests/sparse/packet_bank.c:292–299`. The small
decoder's 4×4 layout is **not** a rectangular crop:

    260 261 262 290
    291 292 320 321
    322 350 351 352
    380 381 382 383

383 is real old content, checked and re-encoded but never edited.
For local slot k with ID i, origin = (64(i mod 30),72 floor(i/30)).
In its 64×72 tile intersect the absolute patch only at phase 3.
The first column keeps 16 pixels at left. The first row replaces
only its bottom 16 lines, the last row only its top 64. In total
16+3×72+64 = 296 lines. Local **slot 3** begins at (1280,648),
not (1472,576); a continuous crop there is a negative control.
Keep the inverse old decoder independent of the patch and compare
the small packets to a freshly gathered miniature plus the final
ordered packets and decoded images to a fresh full edit.

Tight GPU patch = 208,384 B RGBA, up 22,016 B from the stripped
trial. Aligning left to 1280 instead for full 64×4 cells would
take 227,328 B. Both leave six decoded miniature pictures at
1,769,472 B. The unchanged filler makes the 16-slot arm comparable
without requiring a new group shape. The previous synthetic
closed-file receipt at `ff3c9a0e3` does not validate this permutation.
