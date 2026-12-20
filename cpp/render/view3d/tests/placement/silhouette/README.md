# Eight poses across a moving W-3d silhouette

**Try moving seven poses, not the opening pick.** At 1920×1080, f17,
the ordinary clock loses a whole column of the moving sphere at
(932,728). The source bounds below put its true exposure between
5.54% and 7.93%. A positive-weight eight-pose alternative gives
6.67% at the same four spatial positions. On nine consecutive columns
it more than halves a conservative RMS error bound relative to stock.
It still misses the next column and can lose on a short reveal. This
is a **non-identical quality comparison**, not a new default.

[Standalone comparator](main.cpp) at 3ad07d043. The coordinating
session compiled that pin and ran the four invocations below on its
serial CPU turn; all passed. [Results](results.txt) are identical to
`f9ff4339b:docs/doperpowers/ledgers/2026-12-20-silhouette.counts`.
The analytic bounds below do
not assume those outputs. No GPU, film, package or speed claim.
Target is the fraction
of a pixel-shutter whose **nearest opaque mesh is draw 5**, before
translucent shading, cards or overlay. It is neither the final ID nor
the brightness. Use the actual W-3d triangulation, narrowed mesh
positions and analytic motion with the float vertical FOV, not a
substitute smooth ball raster. Compare `eb0e9bf07:perf/tools/w3d/src/w3d.cpp`
lines 91–151, 241–251, 357–386 and `perf/tools/w3d/include/palladion/perf/w3d.h`.
The private pin's generator differs only at the typesetter call.

## Shared times, work and the failure of reweighting alone

Let u∈[0,1) be exposure position; evaluate all moving inputs at
(frame + u/2)/60 seconds. Half a frame spans 5,880,000 Flicks.
All estimates below integrate the same constant shutter density.
The [clock definitions](clock.h) are shared by convention with the
independent interior-light study, not linked into any preset.

| Rule | u, j=0…7 | Weights | Worst single-step error |
|---|---|---|---:|
| U8 | j/8 | 1/8 | .125 |
| R15 | 2j/15 | (1,2,2,2,2,2,2,2)/15 | .066667 |
| Mid8 | (2j+1)/16 | 1/8 | .0625 |
| U8C | j/8 | positive cubic-exact control | .125 |
| R15C | 2j/15 | positive cubic-exact control | .078615 or less |

A binary ray changing once at arbitrary time has worst error equal
to the maximum discrepancy of the weighted sample CDF just before
or after a jump. For discrepancy D with the opening required, the
first mass is ≤D and the other seven are ≤2D, so D≥1/15. R15
attains equality: the opening represents [0,1/15], then seven
centred bins of width 2/15. All R15 nodes are exact integer Flick
offsets 784,000 j. Any clock confined to U8 positions has no
observations after 7/8 and cannot beat 1/8 for this objective.
Cubic weights keep the same positions and integrate the first
three polynomial moments exactly, not arbitrary jumps. With two
jumps the discrepancy guarantee is only 2D; no bound of D is
asserted for an entire changing layer stack.

U8 and R15 each take eight full configurations × four fixed lanes,
including the **identical original opening**. Keep the original
opening depth, entity, sample location and pick path; never average
IDs. The comparator shares opening ownership and reports its binary
sphere mask, not a reconstructed entity buffer. Mid8 owes a separate
opening query for picking. Weighted accumulation is extra arithmetic;
R15 needs new nonopening scene poses, not a late correction to U8
records. Equal pose and lane budgets do not imply equal fragment,
materialization, scheduling or device cost. Neither nonuniform
weights nor changed times are the current composite contract.

## Result and decision

**Carry R15 into a joint image comparison.** Keep the stock preset
unchanged. It reduced total RMS on all nine frames and fixed-location
signed-error jump RMS on all six transitions against U8. The comparison
is paired *within* each trace. The larger frame also has different
motion and mesh orientation, so do not infer a resolution effect alone.
Values below weight each frame's squared RMS by its boundary count,
and each transition's by its union count, then take the square root.
The triples are **total / time alone / jump** in coverage units. See
the metric definitions below; total uses the four actual sample offsets,
time alone uses box area at each pose.

| Rule | 1920 f16–18 | 320 f30–32 | 320 f50–52 |
|---|---|---|---|
| U8 | .057105 / .055642 / .057282 | .045014 / .034813 / .046826 | .041125 / .029504 / .044228 |
| U8C | .030239 / .026507 / .030381 | .029973 / .003282 / .031763 | .030112 / .001533 / .031505 |
| R15 | .014942 / .006767 / .015013 | .027338 / .001238 / .028201 | .026866 / .000971 / .028298 |
| R15C | .015510 / .007802 / .015572 | .027595 / .000607 / .028541 | .026928 / .000364 / .028318 |
| Mid8 | .013877 / .004405 / .013948 | .027319 / .000674 / .028453 | .027205 / .000491 / .028207 |
| M192 four points | .003782 / 0 / .003834 | .024268 / 0 / .025321 | .024664 / 0 / .025586 |

- Counts are 11,710 / 596 / 468 boundary pixel-frames, and
  15,539 / 731 / 539 transition pixels. R15 improved absolute
  total error over U8 on 10,109 / 378 / 266 and worsened it on
  **74 / 35 / 52**. The remainder tied to tolerance. It still
  reported empty on 777 / 94 / 75 nonempty sites. No blanket win.
- At (932,728) f17, U8 gave **zero even at exact spatial area**.
  M96 and M192 box references were .0669517 and .0670083; R15 gave
  .0666667 on four points and .0670753 on areas. The M192 fixed-ray
  reference was .06640625. U8C also returned zero. The new times
  found support that no reweighting of those U8 observations could.
- Reference sensitivity (M96 box vs M192 box RMS) was .00001592 /
  .00000349 / .00000249. Changing the reference can move any rule's
  total RMS by at most this much on the fixed cohort. It is not a
  bound on the difference to infinite sampling. Even at 192 time
  samples the unchanged four spatial positions leave most of the
  preview error. R15's spatial component was .013618 / .027354 /
  .026867, nearly unchanged from U8's .013380 / .028102 / .027402.
- Changing weights alone to U8C helps if retiming is unavailable, but
  it loses on all three traces to R15. R15C integrates smooth cubic
  motion and has smaller temporal RMS in preview, yet higher total
  RMS on eight of nine frames and larger time error in the 1080
  trace. The smooth-light comparison is separate: use **one** clock
  for the joint image, not the better time rule for each term after
  they have been independently averaged. Mid8 remains a strong control
  when the extra opening can be charged.

### One clock for silhouettes and light

**Prefer one R15 schedule for the next end-to-end test**, not a
classifier switching weights by pixel. The companion light probe
`3d86c0f45:docs/doperpowers/ledgers/2026-12-20-temporal-light/shutter.cpp`
used the same times and weights. Its raw results at
`f9ff4339b:docs/doperpowers/ledgers/2026-12-20-temporal-light.counts`
compare fixed-lane radiance against 192 midpoint poses through AgX.
The following are *continuous RGB code RMS*, not silhouette units.
Restrict to nonfloor interior sites passing that study's coherence
and swept guard. There are 221, not the entire surveyed shot.

| Four-ray light panel | n | U8 | R15 | R15C | R15 peak |
|---|---:|---:|---:|---:|---:|
| 320 designated | 19 | .54646 | .01725 | .000489 | .04179 |
| 320 held | 88 | .08950 | .00324 | .000256 | .01864 |
| 1920 designated | 13 | .63013 | .01932 | .000398 | .05577 |
| 1920 held | 101 | .08973 | .00322 | .000453 | .02000 |

Cubic weights win these interior RMS comparisons, but the remaining
R15 peaks are below .056 code and no rounded discrepancy >1 was
observed there. This does **not** carry to visibility changes. In
34 held mixed 1080 sites R15 RMS .565 vs .633 for R15C; both peak
at 3.142, with reference sensitivity up to .994 there. Even
the R15-only signature test costs 32,640 stack visits across the
survey and would choose cubic on 42 unverified cases out of 561.
It does not certify those cases. Keep both schedules available as
research controls, not a spatially varying composite. Do not sum or
directly rank unlike errors: these are two separate projections of a
common schedule, not a measured joint beauty result.

### Hard misses in the actual profiles

[Central-frame peak rows](results.txt) from the same run show exactly
where the clock stops helping. Columns below compare absolute errors
of the four-point estimates against the 192-pose box reference.

| Frame | Peak U8 → R15 | Peak time alone U8 → R15 | R15 worst total at |
|---|---:|---:|---|
| 17 | .130110 → .130110 | .071843 → .021538 | (830,812) |
| 31 | .183388 → .183388 | .062676 → .003228 | (190,122) |
| 51 | .142617 → .138669 | .060169 → .001969 | (220,124) |

At the first two sites **every rule, including 192 time samples**,
reports .5 from the fixed lanes. The dense area answers are .630110
and .316612. The geometric R15 area answers are .629310 and .316198.
At the third, R15 four points give .466667 against .327998 while
R15 area gives .328646. Even the jump peak at f17 remains .130110
despite the RMS win. Spatial reassignment or local coverage integration
is the next discriminator, not more times at the same locations.

## A source-only quantitative discriminator

Why draw 5 is observable as an opaque silhouette: the sphere never
descends below world z=.29, the eye is at 3.2, the floor and two
horizontal axes lie at or below .04. For the vertical axis take the
horizontal unit bisector of the eye and sphere azimuths. Their angular
separation over the 120 frames is ≤145°. Projection on the bisector
is ≥2.6 cos(72.5°)−.301 >.48 for every sphere point and larger
for the eye; the vertical bar is within .029 of the origin. Thus no
other opaque mesh blocks a ray to the sphere. This does not discard
transparent foreground in a beauty pass.

**Enclose the actual triangles.** Latitude and longitude spacing
Δ=π/48. The sphere parameterization has orthogonal derivatives of
length at most r=.3. The squared distance of two exact corners is
≤r² times their squared angular-coordinate distance (unwrap the
seam). For a barycentric point, the squared length of the weighted
mean is r² minus the weighted variance. Each angular coordinate has
variance ≤Δ²/4, hence the length is ≥r sqrt(1−Δ²/2) > .2996785.
The float vertex perturbation is <3e−8 m and the same bound applies
through the interpolation from original to narrowed vertices. The
closed outward grid surrounds the centre once and this deformation
cannot cross the inner ball. Use radii **.29966 and .300001 m**.
No smoothed silhouette assumption is needed.

For f17 and pixel row [728,729], use camera coordinates X,Y,Z (Y
down) from [the swept-sphere derivation](../lens_cover/mask.md),
f=540/tan(float(40π/180)/2). The right edge lies between the lines

    L(u)=923.64+9.38u,       H(u)=923.79+9.46u.

Here “between” means inside the silhouette from the centre side to
L and outside beyond H; it need not be a straight edge. Details:

- For a ray through that row the vertical miss at the centre depth
  is ≤.0065 m. Indeed Y increases from .66707 to .67201 and Z
  decreases from 5.28602 to 5.28174; bound |(y−540) Z/f−Y| at
  opposite endpoints. X runs from −.429124 to −.395520.
- Write P=960+f(X+.300001)/Z. P(0)=923.75885 to five decimals.
  Differentiating the orbit with respect to u gives
  .03355<X′<.03366, −.0048<Z′<0 and 5.28<Z<5.287;
  9.38<P′<9.46. The inner ball at depth Z loses at most
  f(.300001−sqrt(.29966²−.0065²))/5.28 <.116 px from P.
- The outer tangent in the horizontal plane has slope q satisfying
  qZ=X+.300001 sqrt(1+q²). The right root lies in (−.025,0);
  the excess over P is <f×.300001×.025²/(2×5.28)<.027 px.
  These bounds also encompass the entire column height, not just
  a centreline.

For column x in 924…932 the two ramps clamp(L−x,0,1) and
clamp(H−x,0,1) enclose the continuous spatial coverage. Their
continuous time means are 1−(x+.5−intercept)/slope. For M192,
sum them at (j+.5)/192 by an arithmetic progression between the
two contacts (first midpoint at or above threshold z is indexed by
ceil(192(z−intercept)/slope−.5)). Applying the same lines to lane
offsets .125,.375,.625,.875 gives the other columns below. Rounded
outward. U8 counts divided by 32; R15 counts divided by 30, since
no opening lane hits on these nine pixels and each later hit has
weight 2/(15×4).

| x | M192 box mean enclosure | U8 hits | R15 hits |
|---:|---:|---:|---:|
| 924 | .90830… .92497 | 27–28 | 28 |
| 925 | .80171… .81922 | 24 | 24 |
| 926 | .69509… .71354 | 20–21 | 21 |
| 927 | .58848… .60785 | 17 | 18 |
| 928 | .48187… .50210 | 13–14 | 15 |
| 929 | .37526… .39640 | 10–11 | 12 |
| 930 | .26866… .29072 | 7–8 | 8 |
| 931 | .16203… .18500 | 3–4 | 5 |
| 932 | .05545… .07927 | 0 | 2 |

In each row R15 exceeds even the U8 upper estimate and the midpoint
of those two estimates is below the lower reference bound. Thus R15
is **strictly closer on each**, including x=930. Against M192 the
nine-site RMS is ≥.0425 for U8 and ≤.0193 for R15. This is a
selected moving front, not a frame-wide win.

At x=932 the U8 last edge is ≤932.0675, before any lane. Even perfect
spatial integration there gives ≤.00844 after eight poses; temporal
loss alone exceeds .0469. The R15 last edge lies in [932.394,932.620],
so exactly two lanes hit. With **only** the four fixed rays at 192
times, the same lines give 42…62 of 768 hits, again excluding U8's
zero. The continuous area-time enclosure is [.0554,.0793].

**Hard failures.** All three eight-pose grids miss x=933 even with
exact spatial integration (H(15/16)<933). Yet the inner-ball
centre-plane right bound at u=383/384 is 933.0448 px using the
actual row miss ≤.00271 m; even the uniform .0065 pad gives >933.028.
The last M192 pose alone therefore contributes >.00014 to that
pixel. R15 also loses to stock for a reveal |u−7/8|<3/64:
truth 3/32, U8 1/8, R15 zero. This second case is a constructed
two-jump stress, not a frequency estimate. Finally the actual
[vertical-axis control](../outlines/backing.md) at 320 f17
(160,75) reaches only .87898… .88326 across x; all four lanes lie
inside throughout. No change of time alone fixes that spatial loss.

## What the executable would decide

[Geometry](geometry.h) welds identical mesh positions, extracts
projected front-face boundary edges and requires a single strictly
star-shaped cycle about the projected centre with total angle 2π.
The projected front triangles then have multiplicity one inside
and zero outside by signed boundary cancellation. A failed premise
stops the comparison; no convex hull or ball replaces it. Integrate
each pixel by the oriented edge integral of clamp(x−column,0,1) dy
inside its row. Count lane crossings separately with half-open
winding. [Checks](check.h) include known sliver and diagonal,
clock moments, global polygon-area conservation, independent
pixel clipping and direct triangle intersections on the f17 row.
A tangency or numeric disagreement fails rather than certifies.

[Report](main.cpp) uses the same fixed screen coordinates across
adjacent frames. Let A be exact spatial coverage per pose, F the
four-point fraction; subscripts denote time rules. Report
RMS / mean signed error / absolute peak @ coordinate:

- total = F_rule − A_192; time = A_rule − A_192; space = F_rule − A_rule.
  Signed time + space equals total, their absolute errors need not add.
- laneTime = F_rule − F_192 holds the spatial lattice constant;
  M192 total measures its residual. M96 time and laneTime check
  reference sensitivity, not an a priori accuracy guarantee. Dense
  positions use real times; M192 midpoints can be half a Flick.
- jump = change of signed total error at a fixed pixel over one
  frame transition. Empty/filled count false zeros/ones against
  A_192. Better/worse compare absolute total to U8. The shared
  cohort is the union of partially covered reference pixels and any
  pixel with a differing estimate (1e−10 tolerance). Jump uses the
  union of consecutive cohorts, including newly vacated pixels.
  Do not compare separate invocations as one continuous trace.

The diagnostic takes 311 contour solves per frame (8+7+8+96+192,
sharing the opening and reweighting the same poses). Each processes
4,514 vertices, 9,024 faces and 13,536 edges. Box visits count
pixel iterations on each contour's rectangle. This is the cost of
**comparison**, not a proposed production contour pass.

Reproduction from the pinned checkout root on a separately authorized
CPU turn with private TMPDIR:

```sh
set -eu
d=cpp/render/view3d/tests/placement/silhouette
w=perf/tools/w3d/src/w3d.cpp
test "$(git hash-object "$w")" = 55da1ea0c2c92259df459bdbf7563c612a9e3ca3
sed -n '22,32p;92p;95,151p' "$w" > "$TMPDIR/geometry.inc"
c++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off \
  -I"$TMPDIR" "$d/main.cpp" -o "$TMPDIR/silhouette"
"$TMPDIR/silhouette" check
"$TMPDIR/silhouette" 1920 16 3
"$TMPDIR/silhouette" 320 30 3
"$TMPDIR/silhouette" 320 50 3
```

Reject a general improvement claim if the anchored alternative improves
the pilot but raises total or adjacent RMS on either independent trace,
or if the apparent gain is comparable to the M96→M192 change. Keep
the signed breakdown even when it loses. The remaining question is
whether rare multiple crossings or the unchanged spatial lattice
dominate those losses, not whether eight new samples can be added
without paying for them.
