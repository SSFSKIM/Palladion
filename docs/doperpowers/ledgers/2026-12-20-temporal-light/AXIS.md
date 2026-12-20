# Changing illumination inside one draw: the green axis

At 320 f51 (109,174) the [measured R15 miss](MIXED-RESULT.md)
is **1.17190 codes** even with perfect ordered draw durations.
For this witness, splitting draw 3 at its actual hard normal
edge and integrating the existing unrounded R15 hits on each
side gives **<.06 code** versus the 24,576-midpoint control.
This is an analytic bound, not a measured estimator. It uses no
additional light evaluations. It needs geometric crossing times;
an opaque visibility mask, even a perfect one, cannot supply them.

## Which face was lit?

The [receipt](mixed.counts) reports draw 3 alone at all R15 and
reference lane hits. In `perf/tools/w3d/src/w3d.cpp:163–179,249`
it is a box, x=±.02, y=0…3, z=0….04, flat normals per face.
Use the [probe camera](../2026-12-17-shot-ggx/world.h), not
an analytic replacement for a curved mesh. Let e and H be
.02 and .04 rounded to float, f=247.27297556 pixels, d=√60.25,
a=7.5/d, b=2/d. For each of the four fixed lane positions (x,y)
including pixel offset, put

    v=(y−90)/f,    λ=(3.2−H)/(b+a v),
    R=7.5−λ(a−b v),   T=λ(x−160)/f,
    θ₀=111.5°,   Θ=π/240,   θ=θ₀+Θu.

At the top plane, world XY is (R,T) rotated by θ. Thus the
edge crossing time s satisfies

    s = [acos(−e/hypot(R,T)) − atan2(T,R) − θ₀] / Θ.

| lane | R | T | x at open → close | s | top midpoints of 24576 |
|---|---:|---:|---:|---:|---:|
| 0 | 2.765413 | −1.103295 | .01300 → −.02598 | .84666635 | 20808 |
| 1 | 2.774689 | −1.090581 | −.00223 → −.04126 | .45532223 | 11190 |
| 2 | 2.783934 | −1.105061 | .00785 → −.03135 | .71040404 | 17459 |
| 3 | 2.793148 | −1.092387 | −.00732 → −.04657 | .32307541 | 7940 |

The counts are derived by rounding Ns to nearest, not additional
probe output. Use the formula, not the rounded R,T columns.
All four radii are between 2.9773 and 2.9992. Top-plane y stays
in (2.976,3), so x decreases strictly. Once x falls below −e
the ray enters at the side: by z=0, x has gained at least
(2.748−.047)H/(3.2−H)>.034, enough even from −.04658.
The y loss before entry is <.052. Therefore the first box face
is +Z until s and −X afterward. No winding flip or transition
to another draw is needed for the normal jump of length √2.

The top fraction across the four rays is .58386701 continuously,
57397/98304 at M24576, **7/12 at both M96 and M192**. U8 and
Mid8 give .625; U8C gives .55447330. R15 gives .60000000 and
R15C .59932585. Their red errors against M24576 have signs
+, +, −, +, + respectively. The side has negative N·L and
only constant ambient light. The top has positive N·L with both
diffuse and specular terms. Even the sign reversal has a geometric
explanation; treating everything with the same draw ID as a
smooth function of time misses the cause.

## Same-shade correction and its limits

On a top interval, integrate linear interpolation between the
existing equally spaced R15 samples (spacing h=2/15). Continue
the last line to s. There are at least three top samples and
one side sample on every lane. Add the constant side shade
times 1−s. This requires four top-plane computations and roots,
face recognition and per-lane weights before film. It can use
a running trapezoid sum and the last two top values. Do not
extrapolate through a change of face. If a required sample is
missing or ownership ambiguous, this construction does not apply.

Here are bounds for the **unrounded** [film and shading equations](../2026-12-17-shot-ggx/film.h).
Primes below are per radian of camera azimuth. They also show why
a linear fit on the top works despite a strong specular term.

* For top hits V is the unit vector from hit to eye. The coordinate
  bounds above give Vx in [−.498,−.466], Vy in [.673,.698],
  z=Vz in [.540,.551]. For example eye x ranges from −2.840
  to −2.748 and eye y from 6.941 to 6.979, eye distance
  5.74…5.846 (use the exact trig endpoints). V rotates about Z.
  With L=normalize(.4,−.3,.85), l=Lz, p=V·L, w=√((1+p)/2),
  p>.051, |p′|<.142, |p″|<.415. Thus w>.724,
  |w′|<.05 and |w″|<.148. Fresnel F=.04+.96(1−w)⁵ has
  F<.042, |F′|<.0015, |F″|<.006.
* Write A(t)=√(.0625+.9375t²), P=.5/(A(z)+z A(l)/l),
  q=1−.9375((z+l)/(2w))², U=P .0625/(πq²). This is the
  original .5 roughness. P is constant; q>.105, U<.84.
  |q′|/q ≤ 2(1/q−1)|w′|/w < 1.18 and |q″|/q ≤
  2(1/q−1)(|w″|/w+3(w′/w)²) < 3.8. Consequently
  |U′|<2.4U, |U″|<(6×1.18²+2×3.8)U<17U.
  Each channel is ambient + E[c+F(U−c)], c=base×l/π,
  E≤3. The product rule gives curvature <2. Direct light
  on top is below .602 per channel; the ambient term on
  both faces is identical.
* Integrating the linear remainder with k≤6 complete gaps
  and a tail t=s−kh≤h costs at most

      2 Θ² (k h³/12 + h t²/4 + t³/6) < 7.45e−7

  in each scene component. For comparison to M24576, move the
  four splits to round(Ns)/N: the average absolute motion is
  <.00000548, costing at most .602×.00000548. On those aligned
  intervals the midpoint integration error is ≤2 Θ²/(24N²).
  Total scene error <4.05e−6. This compares against the **observed**
  box ownership on the dense grid. It does not exclude other
  occluders between dense times.
* The scene mean and corrected estimate lie in [.05,.44] per
  component: ambient .0108… .0555 plus top fraction times
  direct light in [.071,.602]. The view's two positive input
  matrices preserve this interval. In [the AgX calculation](../2026-12-17-shot-ggx/WINGS.md)
  use the wider log interval [.493,.686] including adjacent
  knots. Expanding the same polynomial at .6 gives contrast
  in [.24,.73] with slope below 2.5 (including table precision),
  thus log-plus-lookup derivative <4.38. The inverse outset has
  norm <1.51 and negative row mass <.255, so its output is
  below .86 and the subsequent power derivative below 2.
  Inverse primaries norm <2.33. The resulting display-linear
  change is <.00013. The smallest dense code 103.925 decodes
  above .13, so sRGB slope in code units stays below 400.
  Hence the final error is below .06 in every component.

This is a discriminator, not a reason for a box-specific pass.
The reusable observation is that the times and identities of
*lighting regions*, not triangle indices or just draw dwell,
can be the missing information. A normal-continuous tessellation
edge need not split those regions; this hard edge must. No
conclusion here covers shifted rays, half-word reconstruction,
native raster interpolation or lights with sharp moving shadows.
