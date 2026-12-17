# Would the ordinary sheet expose the wrong reflection?

**REVIEW1** [private CPU test](review.h) at `bac792264`, modes
`build review` then `review`. No sheet, frame selection, renderer,
cache or job implementation change. Pin the stock `cpp/daemon/jobs/src/jobs.cpp`
blob and extract **the actual** `spread` (364–369) and `downscale`
(623–639). The runner asks for 12 cells, width 480, four columns
(`python/palladion/runner/__init__.py` lines 447–463). The source is
opaque RGBA8. Average the **encoded bytes**, round with (sum+n/2)/n
in integer arithmetic. Input is invariant in y. Supply a complete
source box row (1920×4 or 3840×8) to produce one 480×1 row; the
other 269 identical output rows of a 16:9 cell have the same errors.
No borders, text, sidecar, scaling by a viewer or PNG encoding in these
measurements.

Separate the opening alone, every frame, and the 12 stock positions.
For each, compare full-width source and reduced RGB8. RMS includes the
whole row, including any identical background. Peak is the maximum
absolute channel error. Counts are **row sites**, not full-frame pixel
counts; `frames8` counts frames with at least one error ≥8. That
threshold is a reporting aid, not an acceptance standard.

## Broad moving reflection

Replay [GLINT1](GLINT.md) at the two known truths and their two
missing-direction, free-roughness winners, not another fit. Put the
640-wide domain in the centre of the 1920-wide row; hold the exterior
and arc edges not present for the full exposure black in both arms.
This isolates the reflected-light discrepancy from silhouette
differences. First take all 26 original frames including the opening.
Then insert the sequence 0…25…0 in an otherwise held opening over 720
frames. Evaluate **every** legal integer placement of the 51-frame
excursion. Reuse the same computed bytes in reverse order; this is
a playback test, not a simulated accelerating turn. No frames are
chosen from measured errors.

## Reflection thinner than the box

Independently, take a fully covered dielectric surface with a periodic
normal tilt θ(x,t) = .36 sin(2π(x−3t/16)/P), x in 1080p pixel units.
Use the same .24 roughness, base, environment and film. Compare a
unit-direction lamp of strength 3 at +.72 radians to one at −.72,
at fixed camera and exposure. Test 48 frames with eight midpoint
shutter poses. Use centre shading and separately 32 spatial midpoints
per pixel (also compare 64). Average packed scene light before view
and rounding. The stock box comes **after** this. Calculate one exact
integer repeat and tile it. The 4K case doubles all physical lengths
in source pixels, not the field of view or the review width.

At P=4 the opposite light is exactly a half-period translation. A
shift by two 1080p pixels flips the sign of every tilt. Reflecting the
light too preserves N·L, N·V, N·H and H·V. This holds for each subpixel
and shutter pose. Thus each source box contains a **permutation** of
the same final RGB triples in both versions, even as the pattern moves.
The test checks both the shift identity and reduced equality on every
frame. A P=4.25 (17-pixel repeat) control breaks the alignment; the
two pictures can then give different byte sums. This example is about
the information lost in a review, not a claim that all differences
would be visible under arbitrary viewing conditions.

## Results

[Output](review.txt). **The short, broad highlight failure is obvious
in the numbers even after ordinary reduction.** The opening alone
misses its scale. Over the 26-frame move, spread picks 0, 2, 5, 7,
9, 11, 14, 16, 18, 20, 23 and 25. In particular it includes frame 20.
The table reports peak absolute byte differences, not continuous
signals or a perceptual pass/fail test.

| fixture | opening source / cell | all source / reduced | 12 source / sheet |
|---|---:|---:|---:|
| intended .24 edit | 1 / 1 | 86 / 86 | 86 / 86 |
| unchanged .35 | 1 / 1 | 43 / 43 | 43 / 43 |
| 4 px pitch, 1080p centre | 51 / 0 | 135 / 0 | 135 / 0 |
| 4 px pitch, 1080p integrated | 98 / 0 | 122 / 0 | 121 / 0 |
| same physical pitch, 4K integrated | 122 / 0 | 133 / 0 | 133 / 0 |
| 4.25 px pitch, 1080p integrated | 123 / 10 | 124 / 10 | 124 / 10 |

- **Duration:** at .24, 21/26 full frames and 21/26 reduced frames
  have an error ≥8, and so do 10/12 default cells. But insert the
  excursion into the 720-frame clip and 180 of the 670 placements
  sample *only* the hold. At 260 placements none of the twelve
  source frames has an error ≥8; the count is 260 after reduction
  too. For unchanged .35 the corresponding counts are 240 and 240.
  The all-frame control always contains the original maximum. These
  placement counts are not estimates of prevalence in authored shots.
- **Spatial frequency:** at 4 px pitch the integrated 1080p sources
  differ on 89,280 of 92,160 row sites across time, yet **all 48**
  reduced frames are byte-identical, even before choosing twelve.
  The half-period identity has zero source byte mismatches when
  aligned by that shift. Doubling spatial integration from 32 to 64
  changes individual source bytes by at most one, zero at 4K. At
  4.25 px pitch all 48 reduced frames instead have an error ≥8,
  though RMS still falls from 89.91 to 6.46 codes.

**Interpretation.** A difference on a sheet can be strong evidence.
Agreement cannot establish lighting equivalence. In one example the
information is in frames the sheet never requests; in another, even
showing *every* reduced frame cannot recover it. A full-resolution
motion check is necessary to rule out both failures in these fixtures.
Nothing here shows that the stock byte reducer is implemented wrong,
or measures human judgement of either example.
