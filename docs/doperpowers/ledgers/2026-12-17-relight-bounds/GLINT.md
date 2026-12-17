# Can roughness hide a missing light?

Private CPU diagnostic **GLINT1** at `20e8422a7`, [probe](glint.h),
runner `build glint` then `glint`. One controlled orthographic
cross-section, not an image-quality judgement or an authored W3d shot.
Reuse the stored-normal, float32 dielectric GGX weights, premultiplied
half and diagnostic AgX from [MANY](MANY.md). Known neutral base .18,
opacity one, no emission, fixed (.08,.09,.11) environment, fixed unit
exposure. Neither camera gain nor observations are selected by the fit.

## Deliberate lighting ambiguity

A rigid circular strip of radius R=512 pixels has normal
(sin θ,0,cos θ), θ within .16 radians of its rotation angle β. View
is +z; projection is x = centre + R sin θ. Three white directional
lamps are in the same plane at .72, 1.20 and .96 radians from the
view. The last, the key, has unit power calibrated to cos(.24) times
the other two. Thus the sum of the two outer unit direction vectors
equals twice the calibrated middle one. All three have positive
cosines on this strip. A Lambertian-only fit could replace three
central units with 1.5 units at each side exactly in real arithmetic.
The half-vector, Fresnel and GGX do **not** share that identity.
During the opening still (β=0), the perfect-reflection normals .36,
.60 and .48 all lie outside the visible arc.

Truth has lamp coefficients (.25,.50,3). Test an intended roughness
edit .35 → .24 and a negative control keeping .35. Each fit has only
the held opening, once as packed scene-linear RGB, separately as final
RGB8. For **missing**, zero the last lamp contribution. For **restored**,
enable that exact direction and change nothing else. Enumerate the
same three powers from 0 to 4 by .25 and nine preset roughnesses
(.12,.16,.20,.24,.28,.32,.35,.40,.46). These are synthetic edit
choices, not an engine restriction. Minimize summed squared RGB error
in the stated domain. No continuous approximation to packing or the
display. Record the free-material optimum and both fixed-material
slices from the same trials. On an exact tie keep the first in
(roughness, left, right, key) order and report the number of distinct
minimizers. A fit on this finite set is not an approval.

Equal evaluation budget: 9 × 17³ = 44,217 hypotheses per arm and
target. When the key is absent just 9 × 17² = 2,601 are distinct;
the repeated zero column isn't extra information. Even exhaustive
search cannot improve the missing model on this grid. The fitting
pass caches the individual float32 contributions then performs the
original ordered additions and packing at every trial. Recompute each
winner independently and require the same training loss. The in-grid
truth is a matched-model positive control, not a claim of solver
robustness for arbitrary materials.

## Blind validation

Freeze **both** target experiments before generating the test sequence.
For frames 1–25, centre=128+3.25t and β=.024t in frame units. Box
shutter of width .5 with eight centred midpoint samples; include only
pixel centres covered through the entire shutter. Average packed
scene radiances before applying the film. No visibility change within
those exposures, no temporal reuse. `adjacent` is RMS change in signed
continuous display error over consecutive frames at the same screen
sites in both interiors. `gt1` counts pixel-frames differing by more
than one after RGB8 rounding. Compare eight and 64 poses at frame 20
on both truth and estimate as a local sensitivity check.

Separate the physical highlight from total brightness. Find the
maximum of the isolated scene-linear specular term before packing,
independent of the fit; also report the maximum of the continuous
display red channel. Use the leftmost pixel on ties. Count specular
peak displacements in frames 14–25 only, when the normal of the true
central reflection is on the strip throughout exposure. At frame 20
the central ray predicts x≈429 before pixel indexing, with the two
outer reflections about 56 and 53 pixels away on either side. This
locates a failure if present, not just a high residual.

## Results

[Output](glint.txt). **The omitted light induces a spurious material
edit, not just a different estimate of total energy.** The scene fit
and the RGB8 fit independently selected the same unique grid optimum
in each case. Omitting the key shifts the other powers to (1.75,2)
in both free fits. These are precisely the powers that would reproduce
the target's cosine term without Fresnel and specular. The material
then moves to explain the remaining discrepancy.

| truth | model | fitted roughness | still RGB8 RMS | motion RGB8 RMS | motion peak, continuous | specular x at f20, true → fit |
|---|---|---:|---:|---:|---:|---|
| .24 edit | missing, free | .20 | .251 | 36.60 | 86.18 | 429 → 482 |
| .24 edit | missing, true roughness | .24 | .658 | 31.82 | 77.46 | 429 → 482 |
| .24 edit | restored, free | .24 | 0 | 0 | 0 | 429 → 429 |
| .35 unchanged | missing, free | .28 | .579 | 21.36 | 42.30 | 431 → 482 |
| .35 unchanged | missing, true roughness | .35 | .908 | 16.15 | 36.66 | 431 → 374 |
| .35 unchanged | restored, free | .35 | 0 | 0 | 0 | 431 → 431 |

On the .24 target the missing model's still scene RMS drops from
.001827 with known roughness to .000258 with a free material. On the
unchanged target it drops from .002677 to .001015. Both free missing
fits have **zero** opening pixels wrong by more than one byte level,
but neither is exact (30 and 105 of 164 pixels differ). Allowing the
material to move improves both still objectives while **worsening**
motion RMS in both tests. In all twelve interior-highlight frames
the free fits miss specular x by at least eight pixels. At f20 the
continuous red maximum makes the same 53/51-pixel jumps. On the .24
target, 2,407 of 3,639 moving pixel-frames miss by >1 byte level and
adjacent signed-error RMS is 5.77 codes. The f20 rate check differs
by <.014 code for every control. It isn't the observed peak shift.

Each arm per target acquires 4,428 GGX weights and performs 7,251,588
pixel tests (the two objectives share predictions). Each roughness
slice stores 164 × 3 × 17 RGB contributions and 164 bases; 204,672
logical bytes in double triples. No timing, sampling recommendation,
production material, or inference that a low residual approves a fit.
The restored arm has the same calibration, signals and search budget
and uniquely recovers the original material and powers in this test.

## Is this just the spacing of the power and roughness grid?

No. For the edited .24 target there is a three-site obstruction in
the **ideal real-arithmetic scene red** model. It applies even to
continuous nonnegative proxy powers and any single roughness in [0,1].
It does not claim an interval bound on the packed shader or the view.

At frame 20 consider pixel indices 373, 429 and 482 (L,C,R). Across
the whole box shutter, each normal angle is within .004 radian of
.36, .48 and .60 respectively. To check: the central screen offset
is 193, shutter translation is at most .8125 pixel, each chosen
centre is within .5 pixel of its ideal reflected position and
dθ/dx = 1/(512 cos θ) with cos θ > .82 there. All three sites stay
inside the projected arc.

For any proxy-only prediction P, at any shutter instant,

    P_C ≤ 1.12 (P_L + P_R).

For the left lamp its GGX D at C is no larger than at L: the half
normal is .36 and D decreases with squared sine of the mismatch.
The right lamp has the analogous property at R. Fresnel is independent
of N for fixed view and lamp. For v=N·V, l=N·L, A=max(.002,r²)²,
the remaining specular cosine times visibility is

    .5 / [√((1−A)v² + A) + v √(1−A + A/l²)].

For the left lamp this can grow from L to C by at most
(v_L/v_C)(l_C/l_L) < 1.06 × 1.05 < 1.12, by bounding each term in
the denominator. For the right lamp both changes from R to C reduce
it. The diffuse cosine ratio is also at most 1.05. Sum nonnegative
contributions and include the constant environment. The inequality
therefore survives shutter averaging with common nonnegative weights.

The truth T violates it by a margin:

- At C the .24 roughness gives A=.24⁴. The middle lamp's D exceeds
  94 from A/[π(A+(1−A)sin²(.004))²], its power exceeds 2.90,
  F ≥ .04, and the visibility factor above exceeds .25 (v,l both
  between .88 and .90). Thus T_C > 2.72 from this term alone.
- At either flank D < 97 for the aligned source and < 4 for each
  other source (mismatch ≥ .116). F < .041 and cosine times
  visibility is ≤1/(4v) < .305. The two flank specular terms combined
  are < .041 × .305 × (.75 × 97 + 6.75 × 4). Add at most
  2 × 3.75 × .18/π diffuse and 2 × .08 × (.18 × .96 + .04)
  environment, giving T_L + T_R < 1.73.

Consequently the largest absolute linear error at these three sites is
at least (2.72 − 1.12 × 1.73)/(1 + 2 × 1.12) > **.24**. More precise
fitting of those two light powers cannot solve this motion. Restoring
directional support matters even when material fitting is unrestricted
within the stated model.
