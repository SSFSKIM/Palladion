# When all four points land on ink

**The all-covered fallback can cause a visible flash, but it isn't the
main source of error on these tracks.** In this constructed test the
ordinary four-point estimate with *some* uncovered points has 8–10×
the RMS error of the fallback. A better mean coverage alone misses
both failures.

Private [CPU diagnostic](main.cpp) 3f921e4bc. [Raw observations](results.txt).
No class-policy changes, sample-pattern variants, shader, package or
incidence claim about authored text.

## What is being counted

- A white opaque glyph-like O: outer radii 4.625 and 6 pixels; subtract
  .875 from both radii for the counter. Translate the centre right
  1/8 pixel per frame with a .625 px vertical oscillation. In each of
  96 frames take eight full-frame left times j/8 and a 24×16 crop.
- Behind it a scene-referred wall with alternating bright and dark
  vertical bands, each .5 px wide. Move it with the stroke horizontally
  or left by .25 px per frame. Every pixel has precisely half bright
  backdrop. **At every pose two of the four 3D samples are bright**,
  checked explicitly. Even the unconditional spatial estimate is
  exact here. What can go wrong is the conditional estimate.
- Use the actual [standard S1 pattern](../../../../tier0/src/pattern.cpp)
  and its embedded four locations. Mean alpha and encoded premultiplied
  white are n/64, n the number of covered S1 locations. These inputs
  and the binary point labels are exactly half-representable. Model
  the mask path with ideal analytic ellipse membership, not a claim
  that every Hybrid64 tile takes that path, nor a font tessellation
  or native coverage test.
- For every geometric partial pixel-pose, count a fallback only when
  all four embedded locations are covered **and** n < 64. If n = 64,
  no backdrop shows through the sampled ink. The fallback assigns
  equal weights to the four lanes. Otherwise the four-point estimator
  averages just the exposed lanes. The geometric reference integrates
  over the clear part of the pixel and divides by its area.

In each track 50,564 of 294,912 pixel-poses are genuine edges. Of
these 3,356 (6.64%) hit the fallback, none fully covered in S1.
Their mean true clear area is .14488. They touch 700 of 6,580 edge
pixel-frames (10.64%). These are repeated samples of one designed
trajectory, **not** independent observations.

- Together: estimated minus true bright fraction on fallback poses
  has mean −.02464, mean absolute .30447. Error exceeds .25 on
  2,168 (1,180 too dark, 988 too bright).
- Opposed: mean +.00868, mean absolute .28815. Error exceeds .25 on
  1,944 (956 too dark, 988 too bright). The small signed mean hides
  large errors of opposite signs.

## Controls and colour

[Analytic area](area.h) transforms ellipse rectangles to the unit
disk, integrates signed quadrants and subtracts the inner ellipse.
Intersect bright bands with the pixel before subtracting ink. The
independent dense control integrates horizontal clear spans directly,
using a periodic length primitive and 4,096 then 8,192 midpoint rows.
It checks **every** fallback plus every 191st edge starting with the
first, 3,607 distinct sites per track. Maximum change on doubling
is <3.93e−6 area; fine vs analytic <1.09e−6 for ink and bright-clear
area, <1.77e−6 for the conditional bright fraction at fallback sites.
This targets spatial error at the existing time samples, not a dense
temporal exposure.

The [resolve](track.h) freezes maximal consecutive equal (n, ordered
point bits) runs in every comparison. Within a run, with mean estimated
bright fraction p, take scene radiance L=(1−p)/64+3p. Use test
Reinhard W4, T=clamp(L(1+L/16)/(1+L),0,1). Composite white in encoded
sRGB, decode a+(1−a)encode(T) to display-linear, average the eight
contributions and report 255×sRGB encode of that average, **unrounded**.
No per-step tone map substituted for the current run. To separate
causes, compute four outputs:

1. Sampled mean and ordinary four-point q including fallback.
2. Same, replacing only fallback q with exact conditional fractions.
3. Same sampled mean, replacing every q with exact fractions.
4. Same runs and exact q, now compositing each step with its exact
   geometric alpha. This is a fixed-boundary diagnostic, not a new
   class rule. For zero clear area the arbitrary fraction .5 cannot
   affect an all-opaque contribution.

First minus second is **fallback**, second minus third **otherQ**,
third minus fourth **mean**, first minus fourth **total**. Signed
differences telescope; RMS values don't. This attribution is order
dependent. `adj` is RMS change of the signed error, including entry
and exit: either endpoint is an edge (6,828 pairs). `fallbackOnly`
uses only affected frames and pairs touching one of them (998 pairs).
`signed` gives before and after at the largest error change.

- Together, on all edge frames, RMS / peak absolute / adjacent RMS
  in codes: fallback **1.70 / 25.58 / 1.56**, otherQ
  **17.71 / 118.71 / 19.73**, mean **.36 / 2.79 / .46**.
  On the 700 affected frames the fallback RMS is 5.21; 144 exceed
  four codes, longest streak five. Largest jump 0→+22.74.
- Opposed: fallback **1.71 / 19.73 / 2.29**, otherQ
  **13.93 / 97.45 / 17.20**, mean **.38 / 2.68 / .52**.
  Affected-frame fallback RMS 5.24, 140 exceed four, longest streak
  two. Largest jump 0→+19.73.
- Replacing only fallback q **increases** absolute discrepancy to
  output 4 on 204 / 168 affected frames. Other errors sometimes
  compensate it. Fallback exceeds four codes while total does not
  on 20 / 16 respectively.

## Two information limits

**No surviving point** (computed control). Put a circular counter of
radius .25 at the pixel centre inside an otherwise covering white
stroke. All four lanes hit ink; 51 of 64 S1 locations do. Place the
bright half of the wall exactly under the counter, then swap bright
and dark halves. The uniform fallback gives .5 in both, code 246.25.
The exact clear fractions are 1 and 0. With analytic ink 1−π/16 the
answers are 252.51 and 211.46. Here the underlying lane colours change,
but the fallback ignores *which* lanes are bright.

**Two surviving points** (analytic counterexample, no additional
sampling). Place an elliptical counter at (.25,.5), radii (.22,.47),
with white ink everywhere else in the pixel. Substitution in the
ellipse equation leaves (.125,.625) and (.375,.125) clear. Let the
half-bright interval start at .25±.11. Both phases light exactly the
same x locations .375 and .625. The two cases have identical S1 ink,
ordered point labels and ordered backdrop radiances. The four-point
rule gives .5. True bright fractions are

    .5 ∓ (1/6 + √3/(4π)).

Indeed, the cut in unit-disk coordinates is at ±.5 and the other
band edge is outside the counter. Even the **sign** of the correction
cannot be inferred from those observations. Varying the offset
continuously between .09 and .11 keeps both sets of records identical
through a moving shutter while preserving opposite signs. This limit
does not apply to an algorithm with additional geometry or samples.

Reproduce from an admitted Linux CPU checkout:
`bash cpp/render/view3d/tests/placement/curved_fallback/run.sh build`,
then the same command with `check` and `suite` separately.
