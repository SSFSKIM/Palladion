# A geometric bound at the prior f52 loss

At (694,996), 1920×1080, [the refined sweep](README.md) should
recover the **top fraction** to within .00069 of continuous space
and time. This is tighter even than the accidental cancellation
with four fixed rays. It does not say the RGB estimate is that
accurate: it still uses one shade for a variable top and has
no observed floor light. This argument concerns the analytic
motion, not a reference rerun or native arithmetic.

## From eight nodes to a contour tube

Use the [projector](../2026-12-20-boundary-light/axis_geometry.h).
For a box vertex (x,y,z), with R=x cos θ+y sin θ, T=y cos θ−x sin θ,
v=3.2−z, h=7.5−R and d=7.5h+2v, the projected offset is

    (f √60.25 T, f (7.5v−2h)) / d.

Here f<1483.644 px and θ changes at Θ=π/240 per exposure u.
Throughout frames 50–52 the bounds |R|<2.829, |T|<1.231, d>41.35
follow from |x|≤.02, 0≤y≤3, .915≤sin θ≤.940,
−.404≤cos θ≤−.342. The previous rectangle bounds in
`aaca54322:cpp/render/view3d/tests/placement/silhouette/axis-geometry.md`
give offsets below 348 and 528 px respectively. For either numerator N,

    |(N/d)″| ≤ (|N″|+2|N′|L)/d + |N/d| (7.5×2.829 Θ²/d+2L²)
    L=7.5×1.231 Θ/d.

Use R′=ΘT and T′=−ΘR. The two component bounds are .156
and .097 px, Euclidean norm <.184. On the measured gaps, chord
error ≤.184(2/15)²/8. The final half-gap uses linear extrapolation
with error ≤.184(1/15)(3/15)/2 by the two-node remainder.
Add 1/256 for the spatial diagonal error. Thus the refined contour
stays within **.00432 px** over the seven gaps and **.00514 px**
over the extrapolated end, matching corresponding fractional
positions along the true projected edge. No acceleration bound
was inferred merely from the samples.

## Convert distance to dwell, not just per-pose area

Use P=D(X+e) with the horizontal-plane equations at
`bd631bd94:cpp/render/view3d/tests/placement/silhouette/axis-result.md`.
X,Y are the world coordinates at z=float(.04) and e=float(.02).
F=D(X₀+e) instead takes z=0. D=1+7.5 ylocal/(2f+7.5×456)
with f now the exact 1080 focal length. Both are affine on the
pixel. Only the −X top/side and −X side/floor boundaries can
enter even the enlarged pixel: top Y is 2.64–2.66, X<−.015 at
the opening and decreases. Each of these two long projected
edges has strictly increasing screen y from bar root to tip,
including every cross-section of its triangulated sweep (each
piece is a concatenation of segments parallel to the two endpoint
edges). The cells here are far from the ends. The swept region
is therefore single-valued across each row. A difference from the
true indicator requires being within the contour tube.

Values from the opening, first step and last step, in metres:

| form | min at opening | max at opening | min at 14/15 | max at 2/15 |
|---|---:|---:|---:|---:|
| P | −.00284718 | .00449184 | −.03532242 | −.00013469 |
| F | .03400160 | .04139027 | .00218140 | .03685763 |

The gradient norms stay below .0055 m/px. To verify, the opening
absolute x,y coefficients are (.003535,.0038042) for P and
(.003580,.003810) for F rounded up. Speeds −∂uP=ΘDY are in
[.03466,.03483] and −∂uF in [.03396,.03413]. At opening take
the four corners (P speeds .0346795–.0348173, F speeds
.0339746–.0341127); over the shutter speed changes by at most
Θ²×.061 <.000011, since |DX| and |DX₀| stay below .061 by
rotation. Thus either spatial coefficient changes by ≤.00017.
The absolute x and y coefficients of F remain >.0035 in the
tail: at 14/15 they are .00356080 and .00391904 to truncation,
with only 1/15 left.

At a fixed point, a false positive for the top requires P between
−.00432×.0055 and zero. A false negative requires the opposite
one-sided strip. After the first gap even the larger tail tube
cannot reach the pixel. Since P decreases strictly, **each** sign
can cost at most .00432×.0055/.03466 < .00069 of the shutter.
The net is bounded by the larger, not their sum. Average over
the square. Compare with the original top fraction .03182–.03198,
four rays .033333 and R15 area .046572. The last two figures
concern the uncorrected arms.

Finally, there is no floor at the R15 nodes. At the very end,
even extrapolation can only expose floor where F≤.00514×.0055.
By the minimum at 14/15 and the speed bound the possible violation
is ≤.03413/15 + .00514×.0055 − .002181 < .000124. Thus it lies
in a corner triangle of area ≤(.000124/.0035)²/2 for at most
1/15 of the shutter: new mass <.000042. This is below the
unobserved-light cutoff, so the policy can keep the corrected
top without requesting another shade. The dark substitution and
the one-shade approximation still have to be judged in RGB.
