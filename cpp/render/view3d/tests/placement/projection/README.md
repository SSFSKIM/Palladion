# A better 32-ray shutter pattern?

**Test a reflected four-lane pattern and small projection shifts before
paying to route individual lanes to neighbouring pixels.** This private
CPU comparison keeps the number of rays fixed. It does not establish
native speed or change the sampling contract. Retain the unmodified
renderer as the parity control.

## Candidate

For each of the eight steps, take the four standard positions relative
to the pixel. At zero-based steps 1, 2, 6 and 7 replace x by 1−x. Then
translate all four positions by the following x and y offsets, in units
of 1/64 pixel. Repeat exactly each frame, without history.

    x:   1 -1  7  5  3 -7 -3 -5
    y:  -7  3  1  7 -3 -1  5 -5

Each axis visits 32 distinct marginal strata. This is the reflected
pattern selected by the geometric search, not fitted to the meshes.
The same spatial offsets are tested at both eight left endpoints and
eight midpoints; changing to midpoints is a separate timing choice.

One possible implementation reflects the view horizontally on those
steps and reverses pixel addresses on read, with appropriate winding,
derivatives, culling, bounds and motion-vector conventions. A device
with programmable positions might avoid the reversal. Neither path
was built. The [owner enumeration](scene.h) models a reflected raster
in logical output coordinates, not a physical memory layout. Reflection
moves a **whole** pixel, not unrelated lanes. The distinct wrapped
control translates as far as ±31/64 and takes positions modulo one.
Its output lanes retain their lane IDs but some must be gathered from
adjacent raster pixels. Enumeration on both extents verified exactly
one owner per output lane; 13/32 lane-times change owner on 7/8 poses.
The rectangular guard adds 3,145 pixel-poses at 320×180 or 18,845 at
1920×1080. This excludes work to split or exchange resolved data.

The projection changes even on static content. Raw hits, coverage
masks, depths and shading cannot in general be reused across different
sample layouts. Charge fresh raster and resolve, or demonstrate a reuse
rule. At equal ray count the number of visible lighting evaluations
can change: 1,381 to 1,435 on the held traces for left times. This
model shades each visible lane, not once at pixel centre. For a combined
scene the overlay's four point-alpha labels must correspond to the
same effective locations as the mesh rays. Preserve a separate ordinary
opening-time pick. Neither 2D nor picking was run. Moving samples does
not certify pre-coverage of a filtered primitive; keep the small square
and sheared card as separate support witnesses, not fixes by jitter.

## Selection without rendering

For moving straight edges the integrated support is a CDF over the
unit space-time cube. Project onto (nx, ny, velocity), reflect negative
axes, and use inclusion-exclusion of clipped simplices to evaluate that
CDF. At every sorted sample projection compare the left and right limits
of the empirical CDF to the analytic value. Its maximum absolute residual
is the worst half-space mass error over offsets **for this direction**;
the range of the residual is the worst error for any parallel strip.
This is not a bound over untested directions, curved edges or shading.

[Search](search.h) uses the old jitter and 2,048 deterministic trial
permutations per variant, scored at midpoint times by the sum of peak
edge, half peak strip and RMS worst strip error on 16 angles and 9
speeds including zero. It does not claim global optimality. The test
uses 79 offset angles and 16 nonzero speeds plus static. Separately,
582 nine-frame tracks translate a .08-pixel strip with constant velocity
at a half-frame shutter. Mass errors are fractions of a pixel. On these
tracks, adjacent signed error RMS at **left** times:

- original .1414; previous jitter .0732; searched shift alone .0613;
  wrapped .0484; reflected .0524.
- Worst moving half-space error on the test directions was .2957,
  .2567, .2003, .1787 and .1890 respectively. This ranking is not
  reliable for complete scenes.

## Mesh controls

Same mesh-only authored shot and independent direct quadrature as
[the outline study](../outlines/README.md). In each quadrant of unseen
frames 37 and 71 select the highest four-corner colour contrast among
projected contour pixels at frame + .193, then track that fixed pixel
for ±2 frames. The four near-corners (.03/.97 in each axis) are only
for selecting the sites. No test pattern or integrated reference enters
that choice. Also replay the eight earlier outline stress traces. Two
sets of 40 pixel-frames, not representative frame averages. Space and
time sensitivity peaks were .043/.029 on held sites and .143/.015 on
stress sites (rounded up).

Continuous display codes; each triple is RMS / worst channel / RMS
change in signed error between successive frames in each trace:

- Held, left times: original 7.10 / 49.93 / 10.87, old jitter
  3.62 / 19.12 / 5.74, searched shift 5.73 / **50.15** / 9.03,
  wrapped 3.47 / 17.57 / 4.81, reflected 3.46 / 20.48 / 5.39.
  The searched shift alone raised the worst error despite its better
  strip result. Reflection does not dominate the other alternatives.
- Held, midpoints: original 6.45 / 49.93 / 10.35; reflected
  2.55 / 13.92 / 3.74. The old jitter actually has slightly lower
  RMS (2.46), wrapped slightly lower adjacent RMS (3.57).
- Earlier stress, left: original 16.06 / 66.60 / 20.06, wrapped
  4.66 / 32.65 / 7.18, reflected 3.98 / 18.67 / 6.47. At midpoints
  reflected reaches 3.66 / 18.67 / 5.48. Finite geometric partitioning
  remains substantially better on the hardest cases, at higher work.

[Results](results.txt), source 35d238bc0. From an admitted Linux CPU
checkout run `bash cpp/render/view3d/tests/placement/projection/run.sh build`
and then the same script with `check`, `search` and `scene` separately.
Analytic records are in original, previous, plain, wrap, mirror order;
site peaks follow the summary label order. M suffixes mean midpoint
times. The ray counts exclude selection and reference work.
