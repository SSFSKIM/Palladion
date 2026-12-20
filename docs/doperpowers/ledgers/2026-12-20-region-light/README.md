# One shade per visible region: when does it stop working?

Private CPU falsification study. Preserve the exact fixture, visibility
guard, sparse union, R15 poses and stock comparator from
[the measured boundary experiment](../2026-12-20-boundary-light/RESULT.md)
at `448966de6`. Only the top surface's **shading** normal and
roughness change in the stress fixtures. Neither silhouette nor
material visibility changes. No additional shutter samples. The
target here is **the integral over the pixel at the original eight
times**, not continuous time or the M192 image. Temporal quadrature
and the guard are held fixed to isolate the one-shade approximation.

### Controls that must discriminate

* Require the same six admitted populations and the original green
  control, plus stock `one` vs `areaR15` RGB RMS at both widths.
  No adaptive selection from the reference. Retain every admitted
  pixel including those where the top is never visible.
* A stationary and a moving moderately glossy top give the **same**
  one-shade input at j=4 on every pixel. Their area-integrated
  targets must nevertheless differ by over two codes on some
  pixel, ruling out a one-code guarantee for both based only on
  that observation. No per-pixel alignment from measured answers.
* Test the separate case where the top normal varies *within* a
  single clipped region. A fresh centre evaluation at every pose
  need not fix this. Compare spatial integration rates without
  adding times. Report failures, including those of any fallback.
* Check the proposed interval against the independent quadrature
  and require no accepted error over one continuous RGB code.
  A cheap heuristic refusal is not a certificate. A method
  declining everything is not a successful shortcut.

## Source and reproduction

[Test and spatial oracle](trial.cpp), [decision](cone.h), original
[boundary control](../2026-12-20-boundary-light/study.cpp), existing
[signed AgX interval](../2026-12-17-relight-bounds/range.h).
No changes to the original driver or header. For the coordinator
on an authorized CPU lane only, exact source root, fresh scratch:

```sh
d=docs/doperpowers/ledgers/2026-12-20-region-light
a=docs/doperpowers/ledgers/2026-12-20-boundary-light
w=perf/tools/w3d/src/w3d.cpp
sed -n '22,76p;92,180p;374s/\[&\]/[]/;374,386p' "$w" > "$TMPDIR/geometry.inc"
sed -n '239,294p' "$w" > "$TMPDIR/draws.inc"
sed '/^int main()try/,$d' "$a/study.cpp" > "$TMPDIR/axis_control.inc"
c++ -std=c++20 -O2 -fno-fast-math -ffp-contract=off -Wall -Wextra -Wpedantic \
  -I"$TMPDIR" -I"$a" "$d/trial.cpp" -o "$TMPDIR/trial"
"$TMPDIR/trial"
```

As before keep the W-3d generator, shot-ggx world and film headers,
AgX config and contrast table. Assertions on. No flags or data
input to the executable. Do not run the imported original main.

## A pair that cannot be distinguished by the anchor

The anchor is j=4, u=8/15, the virtual centre direction for each
region even if that material is not hit there. Use the same dark
constant on −X and +Y sides and the untouched floor everywhere.
Let e=float(.02), H be the half-vector from the nominal direction
in [the earlier square analysis](../2026-12-20-temporal-light/AXIS-SQUARE.md)
and the stock lamp, T=normalize(H×Z). X and Y are world coordinates
on the actual top plane. Normalize the following raw top normals:

| variant | normal before normalization | roughness |
|---|---|---:|
| stock | Z | .50 |
| satin | Z + (.02(Y−1.5),0,0) | .50 |
| park | H + .05 T | .16 |
| sweep | H + [.05+.375(u−8/15)] T | .16 |
| bevel | H + .16 (X/e) T | .20 |

These are controlled **edits**, not observations of extra materials
already in W-3d. The spatial profiles are attainable by interpolating
unit normals on the original two planar triangles: both ends have
equal raw norm. Sweep is a time-varying shading normal, not moving
geometry. The parked twin has the same normal at j=4. Sweep passes
H at j=3 without changing the anchor or any region area. If the
two target RGBs differ by d in max norm, any estimator using only
those common observations must miss one of them by at least d/2.
The test records the largest such separation with both colours.

The high-order R15 reference from the original experiment supplies
the stock image. Subtract its top integral and add the edited one
on exactly the same clipped front triangles. The reference mixes
normalized endpoint normals in world position, whereas the virtual
shades evaluate the field directly. For the edited top each fan
triangle uses the same quadratic spatial rule on 1, 4, 4 or
1,024 (64 at 1920) equal subtriangles for satin, park, sweep and
bevel respectively. The sensitivity control uses one level less
or the centroid, also changing the remaining stock contribution to
the old centroid rule. All comparisons hold the eight times fixed.

## What the decision is allowed to know

Use the known material law, one anchor shade per active lit region,
and the sparse area records, not measured colour changes or extra
scene rays. Record the largest pose-index offset k from j=4 on
which a region has positive area. Let θ=kπ/1800 and s=√.5/f,
where f is focal length in pixels. The normalized view varies in
chord by at most v=s+θ: camera rotation plus the centre-to-corner
offset on an affine ray of length ≥1. For lamp L, the half-vector
chord is at most h=v/(|V+L|−v), from normalization.

For shading-normal chord n, constant cases cost zero. The sweep
bound is .375×2k/15. The two spatial profiles need a bound on
top position, including when the anchor lies outside the bar.
For unnormalized centre ray R and vertical distance z from the
eye to the plane, maximum spatial travel is

    p = z s |R| / [(−Rz−s)(−Rz)].

The plane intersection difference is the perturbed ray parameter
times the direction change projected parallel to R onto the plane,
whose operator norm is |R|/(−Rz). For a centre hit (X,Y), rotation
adds at most θ|Y|+.5θ² hypot(X,Y) in X, exchanging X and Y for
the other coordinate. Multiply the relevant total by .16/e or
.02. The raw normals have length ≥1 everywhere, so normalization
does not enlarge these chord bounds.

**Veto.** Warn if a horizon or view clamp may be crossed or if
n+h>.35α and |N−H_view|≤n+h+3α, α=max(.002,roughness²).
This transfers the [clipped-light heuristic](../2026-12-17-clipped-light/README.md)
to a space-time region. It is a warning, not a proof of harm
or safety. It needs the anchor normal and half-vector, age and
cone radii, not interval film evaluation.

**One-code enclosure.** Bound vₙ=N·V, l=N·L and pₗ=V·L.
For a fixed unit direction D the change of V·D is at most
s+θ|(Z×V)·D|+.5θ²|D_xy|, using the slope at the anchor.
Add n for the moving normal in vₙ. Bound w=√((1+pₗ)/2).
Intersect the two bounds on N·H_view from (vₙ+l)/(2w) and
1−|N−H_view|²/2 with chord motion n+h. Decline if the light,
view or Smith guards are uncertain. Otherwise projected Smith
is .5/[A(vₙ)+vₙ A(l)/l], A(x)=√(α²+(1−α²)x²), increasing
in l and decreasing in vₙ. GGX D increases with N·H_view and
Fresnel decreases with w. Bound diffuse and specular using the
respective endpoints. This requires no constancy of the normal
or the colour within the box, just the stated support.

Sum the scene boxes with the same area masses as the candidate.
Include the constant dark remainder. Propagate through signed
matrices and every intervening contrast knot before testing
whether the one-shade result lies within one code of both ends
per channel. The allowance 1e−6 scene is arithmetic slack, not
a bound on float rasterization. The argument is for real shading,
given the region masses and the isolated model. No native byte,
continuous-shutter or full-scene certificate. One code is a
diagnostic operating point, not a preset threshold.

## Cost and failures

The fallback applies a virtual centre shade separately **at each
occupied pose**, sharing j=4 if present. This addresses variation
in time, not arbitrarily sharp variation across the pixel.
For each gate report accepted errors separately from the combined
policy including fallback. `acceptedTop` excludes pixels where
only the ground or dark faces contribute. `rejectedWithin1` charges
avoidable refusals against the numerical reference. `routedLights`
counts anchor lights plus rejected poses not already evaluated.
Compare to `poseLights` for the direct per-pose control. The shared
dark constant and original geometry, visibility guard and film
are not free. All candidate outputs and independent references
are evaluated even when not used in a routing policy.

An interval is not one extra comparison: charge the material boxes,
two endpoint colour paths with signed matrix bounds and the actual
interior LUT knots visited. `preVetoSaves` reports how many film
boxes and knots could have been skipped by refusing warnings
before certification, and `preVetoLostAccepts` the cost in lost
admissions. No latency conclusion from operation counts. A safe
interval may still be a bad optimization. Keep that outcome
separate from cheap rejection and from whether one colour suffices.
