# Recover an intensity edit before the cut

**FIT1**, private fixed-light basis experiment for the first bet in
[studio proposal §6](../2026-12-13-studio-3d-goal/proposal.md#L74).
[Probe](fit.h) pinned at `283836a53`, this directory's runner modes
`build fit` then `fit`. No agent-by-eye comparison, native experiment,
new render mode or pass criterion.

## What the fitter sees

Keep the W3d meshes, materials, environment, emission, camera and film
known. Replace the sun with two fixed white directional lights. Their
azimuths straddle the **training** camera's opening azimuth by ±.65
radian or ±.0007, with directions normalized from (cos φ,sin φ,.18).
Both intensities start at 1. A separate target uses (3.3,.45); the
fit only knows the legal box [0,8]². Angles do not change on the cut.
No shadows or indirect light, overlay or card. As in [MANY](MANY.md)
the centre direction is the signed ray stored as float32; don't mix
arithmetic with [ORIGIN1](ORIGIN.md).

At 320×180, take rows 3,11,...,179, all x, eight left endpoints over
half a frame at 60 fps, four spatial lanes. Compare two reference
masks on frame 51: all active sampled pixels and only fully covered
opaque floor (32 references, all roughness .9). The latter is a
deliberate limitation of the available reference, not a mask chosen
for low fitted error. **Fit and freeze before touching the cut.**
Independently recollect and relight for validation:

1. frame 51 again, including separate scores on the floor mask;
2. same eight object poses with camera orbit advanced 120 frames,
   i.e. a reverse angle, to separate view change from animation;
3. the ordinary f17 shot with both geometry and camera changed.

Each validation sweep shares newly collected visibility across the
target and all candidates. Every candidate recomputes both GGX terms,
ordered float products and additions, premultiplication, packed half
fragments, lane order and pose sums and the forward film. No validation
image comes from combining basis images. `linearRel` is a relative
RGB scene-sum L2 error including fixed illumination. `codeRMS` and
`peak` compare continuous 0–255 codes; `pixels` and `gt1` compare
rounded RGB8 words and pixels differing by >1 respectively. Empty
pixels cannot change here and aren't in denominators.

## Basis and controls

Acquire one intercept C and two contribution images A,B in a single
visibility pass. Evaluate each dielectric BRDF and cosine once per hit
and light. Accumulate the intercept and both contributions with the
same transmittance from rounded alphas but in double **without RGB
packing**. Reject ties. The basis is exactly additive for this model
before the film, not after intermediate storage. `oracleBasis` puts
the true intensities through it to isolate the discrepancy from the
packed target at *known* parameters. `idealControl` checks that the
linear solver inverts a matched unrounded target. Neither participates
in fitting. Also rerender the unedited and swapped intensities as
negative controls.

- **Linear:** least squares against the observed premultiplied
  scene-linear sum after ordinary half/float resolve, before the view.
- **RGB8:** replace that observation with its three rounded displayed
  bytes before optimization. Apply the same AgX, background and sRGB
  transformation to C + aA + bB at every trial; fit continuous codes
  to byte centres. Never add display-space contributions.
- **Bins:** same displayed observation, but penalize distance outside
  each half-code interval only. This is a relaxation at exact rounding
  boundaries. A zero surrogate loss is not a byte guarantee.

Solve two-column box least squares by checking the stationary point
and the four edges, with diagonal regularization near singularity.
For display use the same solver on local Jacobians from forward
differences of 1e−4, at most 12 updates with a halving line search.
All fits start at (1,1). `initCond` is the singular value ratio of
the initial design/Jacobian, not that of its squared normal equations.
`lossRMS` uses each method's own residual and units; compare methods
on fresh rendering, not these objectives.

## Results and a limit independent of the solver

[Recorded run](fit.txt). **Use diverse scene-linear observations when
possible. The same grade on a flat reference need not mean the same
light.** With the nearly aligned pair, swapping the two true powers
(3.3,.45) and (.45,3.3) changes **zero of 2,344** reference RGB8
pixels on the floor mask. On the reverse angle the two fresh renders
differ on **929 of 4,312** active pixels; 18 differ by >1 code, and
peak continuous difference is 6.611. Since the input bytes are
identical, *any* deterministic single-answer method given just this
mask must be wrong on at least 465 reverse pixels for one of the two
targets. Its worst continuous error on one is at least 3.305 codes by
the triangle inequality. This isn't a claim of ambiguity on the full
reference: 96 full-reference pixels distinguish that swap.

The ideal additive control recovers both targets within 1e−6 per
coordinate. Even at true intensities the continuous predictor versus
packed truth differs at 54 (wide) or 53 (near) RGB8 pixels, peaks
.0254/.0301. Comparing solvers at the **fresh reverse render**, peak
continuous error in 0–255 codes:

| training data | wide | near |
|---|---:|---:|
| no edit | 49.153 | 27.329 |
| all, linear | .0345 | .0329 |
| all, RGB8 centres | .0297 | 1.1542 |
| all, RGB8 bins | .0349 | .1576 |
| floor, linear | .1179 | 1.1542 |
| floor, RGB8 centres | 11.6946 | 7.5589 |
| floor, RGB8 bins | 1.3451 | 1.1542 |

The full linear design's condition number goes from 3.45 to 2,759
as lamp directions approach each other. On the near pair, fitted
powers are (3.2872,.4628) linear, (3.7506,0) RGB8 centres and
(3.3618,.3881) bins. Even the full bins fit has **zero byte misses
on the fitting view** and 31 on the reverse. The independent f17
shot is much less sensitive to this direction of error: the same
three estimates peak at .010, .047 and .015 respectively. A single
held-out angle could have hidden the problem. Bin fitting helps these
display observations but doesn't certify parameters; all bin fits
reached the update cap. On the wide pair, even the floor-only centre
fit looks good *on the mask* (.041 peak), then misses by >1 on 974
reverse pixels. Near floor condition is ~771,000 and even the observed
linear fit puts the second intensity at zero.

## Cost accounting

A training acquisition sees 2,009,775 candidate faces for four lane
tests each, 229,615 visible fragments and 316,166 layer references.
Per light pair the basis needs 459,230 cosine tests, 415,737 or
448,516 lit GGX terms and 316,166 **three-vector** accumulations.
The synthetic label costs a separate full packed lighting pass, not
part of the inverse solve when a target already exists. The test
acquires the full basis even for the mask comparison. Logical storage
of three RGB vectors plus fixed weight and RGB background at float32:
229,476 B before spatial indices, target and scratch (the probe keeps
double basis vectors). No retained basis covers the cut.

All-pixel linear costs 13,239 predictor evaluations including loss
checks, no film in those evaluations. The centre fits pay 119,151 /
225,063 forward films (wide / near); bins pay 216,237 each. Converting
the label to RGB8 is another film per input pixel if not given. These
are not free compared with an ordinary 4,413-pixel image. Validation
charges a fresh capture per view, shared by both rigs, and nine fresh
light-and-fold evaluations for each active pixel per pair (truth, six
fits and two controls). For example the reverse costs 2,018,589
candidate faces, 224,822 fragments, 303,863 references, and per pair
4,046,796 cosine tests and 2,734,767 layer visits across those nine.
These are CPU work counts, not a wall-clock comparison. No evidence
here that fitting wins against a person, an agent, or native rendering.

## A finite editor: is the edit even unique?

[Palette experiment](palette.h) at `07227dede`, modes `build palette`
then `palette`. A different diagnostic problem: assume **both**
intensities belong to {0,.05,...,4}, with no known sum. This is a
6,561-element candidate set containing the original target, not a
proposal to quantize authored lighting. Keep every pair matching all
given displayed RGB8 pixels **exactly**. Also try (3.311,.472) outside
the grid. There is no least-bad answer when the set is empty.

At one observed pixel at a time, capture both lamps' BRDFs and
cosines, then for every surviving pair compute its packed ordered
radiance and the actual diagnostic film. Compact the candidate list
on byte equality. This is complete by induction: a mismatch anywhere
permanently excludes a pair. Even one survivor must pass all remaining
observations. No interval tolerances or basis predictions for ruling
out candidates. Assert the original target survives and all three
orders leave the same sorted list:

- order 0: raster order;
- order 1: deterministic permutation of active indices, no lighting
  basis or data-dependent priority;
- order 2: sort descending by ‖A−B‖²/(1e−10 + ‖C+A+B‖²), using the
  continuous basis to seek different lamp responses, ties as order 1.
  Acquire the whole basis for this order before testing even one
  pixel. The score doesn't know the target or see the reverse view.

Inspect the entire surviving set on a **fresh reverse capture** only
after fitting both rigs. Recompute full lighting from scratch there.
Report largest per-channel range anywhere over the set and count
pixels with a nonzero byte range (and range >1). The IDs printed in
the log are integer grid coordinates divided by 20 to get powers.

Cost scope: all methods here already have the active pixel list and
one shared retained visibility capture. `activeFaces` omits empty-site
discovery, so charge the whole capture for the experiment. The floor
mask also requires material/coverage knowledge. `uniqueHits` pays
two factor evaluations per input hit processed (subject to cosine),
not per pair. `hitSums`, `foldRefs` and `films` count the remaining
work across candidates. `firstAtMostOne` is a prefix statistic, not a
valid early success. The verifier stores the capture, but factor
scratch for a serial query need only hold 32 bytes per hit for the
two lamp weights plus 8 per packed hit and the 26,244-byte uint32
candidate list. Sorting, compaction, synchronization, integer-mask
and observation storage are extra; no speed comparison implied.

[Observed](palette.txt). **Even the entire sampled reference is
ambiguous for the near pair.** Both (3.30,.45) and (3.35,.40) match
all 4,413 displayed pixels in that test. Fresh reverse images differ
on 25 pixels with peak .128 code. The existence of the two answers
doesn't depend on assuming a grid, only the completeness of the count
does. On the floor mask, *all 76 splits of 3.75* survive, with reverse
diameter 8.711 codes, 1,069 pixels ambiguous, 72 ranging by >1 byte
level. Unlike a comparison to one chosen truth, this is the range of
the entire finite equivalence class. Wide lights have a unique pair on
this grid even for the floor mask, despite the continuous solver's
poor floor result. The off-grid control returns no solution on either
rig. In the wide case the permutation got down to **one** candidate
after two pixels but did not disprove it until the fifth.

| training set | matches | raster films | permutation films | ranked films | dense films |
|---|---:|---:|---:|---:|---:|
| wide all | 1 | 10,975 | 10,975 | 11,221 | 28,953,693 |
| wide floor | 1 | 12,672 | 13,207 | 10,194 | 15,378,984 |
| near all | 2 | 31,790 | 27,191 | 21,251 | 28,953,693 |
| near floor | 76 | 184,629 | 184,629 | 184,629 | 15,378,984 |

For near all, ranking saves 5,940 films and 441,046 reference visits
over permutation, but adds the separate basis acquisition (including
316,166 three-vector reference visits and 448,516 positive GGX terms)
and sort. On wide all the first ranked pixel leaves **81** candidates
vs three for either cheap order. Near floor already costs the minimum
possible for this elimination scheme: 6,561 first + 76 × 2,343 later.
No order can distinguish identical bytes. Actually validating those
76 alternatives on the cut costs another 34,172,944 cosine tests,
23,093,588 layer visits and 327,712 output pixels here.

**Decision:** start with diverse linear contributions if available.
For a small *known* discrete palette and exact noiseless targets,
stream byte checks and return the surviving set, not just a point.
Don't acquire a whole basis just to rank these checks. Don't interpret
an empty grid as evidence that the target itself is impossible. For an
ambiguous reference the next useful information is a different surface
or angle, not another iteration on the same byte loss.
