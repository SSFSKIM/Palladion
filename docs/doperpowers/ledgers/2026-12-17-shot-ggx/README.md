# Does the actual W3d highlight need more samples?

Private CPU model, not a renderer change. A literal triangle and a smooth
visible sheet are different tests. A pixel can keep seeing the same layers
of the waving surface and rotating torus while the covering tiny triangles
change. The specular error in such a pixel exceeds three sRGB codes at
320×180, **with the original .35 roughness**. Treating only silhouettes,
depth crossings or changes in the ordered draw list cannot fix it.

## Model

`6d9775f30` (`bash run.sh build`, then `bash run.sh survey` from the
checkout root with the ledger path prefixed; allocated serial guest only).
[Survey output](survey.txt). The control comes from the cinematic study
`0eac81e9c:cpp/render/view3d/tests/shutter/gloss`. The driver extracts
the W3d mesh data, transforms, animation and materials from the pinned
source. All 13 mesh draws; no cards. Float vertices, double projection,
intersection, depth, compositing, lighting and film. The one lamp, dielectric
GGX, correlated Smith visibility, Schlick, environment, opacity, exposure,
AgX matrices and contrast table model the shot. Lamp 0 is the shot; lamp 1
only changes the direction to normalized (−.55,.26,.78). No roughness edit.
Unrounded code units after compositing, AgX and sRGB, peak absolute RGB
component unless otherwise specified. These are alternative estimators,
not bit-compatible settings. No hardware rasterization, depth ties from
quantization, native interpolation precision, overlay, timings or speedup.

Base uses four fixed coverage points at each of eight left endpoints
over half a frame. Resolve each lane's sorted layers through the first
opaque hit, but shade each visible triangle once per pixel per pose
at the pixel **centre** by projective extrapolation. This models pixel-rate
attributes; it does not assume all samples of a pixel hit one face. In the
lane control the shading point is the actual intersection instead. All
specular substitutions preserve the base premultiplied non-specular term,
opacity and coverage, then redo the final transform. A dense direct control
uses Möller–Trumbore intersection rather than edge planes, shifted Fibonacci
points and shutter midpoints, but shares scene, BVH candidate collection,
ordering, shading and film. Convergence comparisons are not error bounds.

## Survey: separating effects

In the table at each frame start, `one` requires identical ordered draw,
triangle and facing at all 32 samples; `sheet` allows triangle changes within
a draw; `change` fails even the ordered draw and facing test. Empty pixels
excluded. `Lane` is the change from substituting only the four-lane GGX,
`Time` the change from adding (last−first)/14 to the mean centre GGX.
These are **disagreements**, not errors. On lamp 0, 233/20,494 sheet pixels
at f17 and 54/20,347 at f51 exceed one code spatially; 124 and 21 temporally.
None in the literal one group even exceeded .25 on either lamp. That
group includes many pieces of flat floor. Only one f51 pixel had a
nonpositive centre projection; excluded from picks.

Per frame pick up to three separated peaks per lamp and disagreement
type on sheets, plus peaks of either on the literal group. In these rows
`stable` requires unchanged ordered layers and facing also at 233×32 and
89×16, at 233 spatial points on the original eight left poses, and at
the original four lanes on 32 midpoints. `chord` measures largest unit
normal difference from the corresponding first hit on the dense grid.
`oneFace` is only the triangle-identity flag within the dense scan and
is meaningless if that scan changed layers. `mask` is the set of 1-based
draw bits, not multiplicity. `space` and `time` replace GGX at fixed left
poses and fixed lanes respectively. `refDelta` changes both control rates.

- f17 (149,73), wave and torus, stable: beauty error 3.419, spec-only
  effect 3.440, reference delta .053. Substituting lane GGX leaves .335;
  adding the centre endpoint correction leaves .045. Changing only the
  lamp direction drops the spec-only effect to .001. At (133,64) the
  original .153 grows to 1.633 with lanes alone: spatial and temporal
  errors had cancelled. Both corrections leave .107.
- f51 (109,174), axis: the eight-pose samples say sheet, the dense control
  says otherwise. Even substituting reference GGX leaves 5.787. This is
  **not** evidence for a specular fix. Likewise a literal same-triangle
  sample set can miss the floor edge, e.g. f17 (316,110).

## Held screens and higher resolution

`ac45d5caf`, mode `check`, [output](check.txt). Full frames 31 and 83
held out of the survey, then 192×144 crops around the original-light
torus witnesses at **1920×1080**, not full-image statistics there.
Require one ordered draw/facing stack with max normal chord below .6
and no back projection for the sampled screen. In each region, rank
by lane change, endpoint change, combined point change, and largest
unmarked combined point change for each lamp. Take five sites per
list separated by >2 in at least one coordinate, plus twelve by a
coordinate hash; remove duplicates. Compare 233×32 direct to 89×32
and 233×16 separately, rechecking stack and normal condition at each
rate. Direct rejects (4/48, 13/46, 6/47, 8/44) include both geometry and
normal discontinuity risks. They are not available as a runtime gate.
Worst rejected peak was 37.52, also 37.52 after selection. All RMS
values are RGB RMS over accepted sites, not random frame estimates.

- `centroid`: substitute only GGX evaluated at the arithmetic mean
  of the **visible** lanes of this face. This is not the hardware
  centroid qualifier. One new interpolation point per partial mask,
  not one per lane. `endpoint`: centre GGX plus (last−first)/14.
  `both`: apply endpoint weights to centroid GGX. `point`: same weights
  with separate lane shading. `oracle`: dense GGX only. `whole`:
  centroid and endpoint weights for **all** radiance. With a constant
  layer stack, opacity is constant as well. `packed>1` rounds final
  codes, not intermediate data. `worseBy.25` compares peak to base.
- `selected`: apply both GGX changes when red mean specular exceeds
  10% of (mean red radiance + .005), or the magnitude of its endpoint
  difference exceeds 4% of that scale. One scalar suffices per contribution
  here because of the single light and dielectric F0. `stale`: keep
  original selections but recompute lighting on a direction edit.
  Screen proxy compares point to base; not a truth label. No >1 misses
  in the fresh screen or accepted spec-only audits. But f31 edited lamp
  stale misses **all 16** >1 proxy changes and all four >1 beauty errors
  in the accepted audit. A material or light edit needs fresh decisions.
- At 320 f31/f83, lamp 0, accepted peaks base 1.451/1.536, centroid
  .902/1.569, endpoint 1.247/1.223, both .899/.286, selected .907/.460,
  whole .104/.211. At 1920 f17/f51 base 1.915/.772, centroid 1.896/.775,
  endpoint .383/.298, both .383/.298, whole .139/.057. Control deltas
  below .021 spatial and .008 temporal across both lamps. At the higher
  resolution the shutter bias dominates; the spatial result at 320 does
  not transfer directly. Even exact GGX leaves .899 at f31: errors in
  non-specular light are real.

**Don't pay for a GGX replay on this evidence.** The signal fires on
22,513/28,874 eligible pixels at f83 for just 31 proxy changes above
one. Replay would need 670,152 additional shifted shades beyond 1,889,505
visible fragments there even with retained geometry. Each frame's first
row gives the full pixel-pose collections, emitted candidate faces,
four-lane intersection tests, hits before opaque termination, unique
visible centres and visible lane evaluations; not timings. Comparing
ordered signatures also requires looking at the visible lanes (1,872,000
on f83 eligible pixels alone), with first-stack keys and normals live
across poses. A 32-bit draw/facing key and float3 normal per layer would
be 16 × 58,500 bytes on just those f83 pixels, before offsets and rejects.
The CPU BVH, construction, vertices and dynamic storage here are test
machinery, not free rendering data. Replacing the evaluation location
up front instead keeps the shade count but needs coverage and interpolation
there. Visible masks may not be known before shading. Neither comparison
accounts for implementing that change on device.

## Moving highlights versus real visibility changes

`113155d86`, mode `track`. Can the shutter component be fixed using
already resolved colours rather than per-hit data? With eight left
endpoints on [0,1) the mean sample time is 7/16. For a linear light
change the bias is exactly (last−first)/14. The resulting weights on
first / six middle / last poses are 3/56, 7/56 each, 11/56: positive,
no extrapolated negative light. They are **not** exact for a step, or
even a quadratic. Compare against moving all eight poses to midpoints
and rerunning visibility, not against simply spending more shades.

For each earlier check region and each lamp take two separated peaks
in each of three categories: combined point discrepancy on interiors,
the same among unmarked interiors, and predicted change on marked
non-interiors. Follow each distinct screen coordinate ±2 frames, on
both lamps. No reselection when geometry or light changes. The screen
and signed RGB error differences are at fixed pixels; dRMS is RGB RMS
between consecutive errors **within** a trace and classification,
not optical flow or a perceptual metric. Compare 610×48 direct with
233×48 and 610×24. Group 0 = interior on base and all direct controls,
1 = appears interior but fails those controls, 2 = fails the base test
(includes empty). Only the evaluation splits by dense truth.

- `sameAlpha`: adjust all centre-shaded RGB at constant per-pose
  composite opacity (range from the first <1e−9); otherwise keep base.
  `signal`: also require any absolute first-to-last channel change >
  10% of (that channel's mean + .01). `ordered`: additionally require
  the sampled ordered stack and normal criterion. No new shading or
  intersection for these arms. Eligibility needs first RGBA plus a
  running opacity comparison, the ordinary sum and last pose in hand.
  Extra float4 state if spilled: 33,177,600 bytes per 1920×1080 view
  before flags. No claim this fits a given on-device resolve.
- `centroidEnd`: all-radiance centroid plus endpoint weights on sampled
  interiors, base elsewhere. `mid` and `midCentroid`: fresh eight
  midpoints with pixel-centre and visible-centroid shading respectively,
  even at crossings. Midpoint sampling changes when geometry is observed.
  It is not a post-process and not a recommendation to change the scene
  time grid. These arms omit any extra diagnostic collection from the
  modeled work; actual test runs build all estimates and direct controls.

[Five-frame results](track.txt), actual lamp. Each entry is peak /
adjacent RMS on group 0, deliberately difficult sites, **not** averages
over the image or even the region:

| region centre frame | interiors / adjacent pairs | base | sameAlpha | mid | centroidEnd | midCentroid |
|---|---:|---:|---:|---:|---:|---:|
| 1920 f17 | 35 / 24 | 1.915 / .817 | .133 / .061 | .099 / .047 | .093 / .045 | .065 / .031 |
| 1920 f51 | 43 / 31 | 1.271 / .217 | .086 / .020 | .080 / .018 | .059 / .015 | .059 / .011 |
| 320 f31 | 30 / 18 | 1.843 / .578 | 1.742 / .565 | 1.726 / .559 | .144 / .044 | .137 / .040 |
| 320 f83 | 24 / 12 | .864 / .335 | .919 / .292 | .853 / .270 | .159 / .052 | .063 / .021 |

Group 0 direct deltas <.013 spatial and <.002 temporal for both lamps.
The 1920 f17 crop's 3,000 above-one interior proxy changes all passed
the cheap signal, but 10,246 pixels were marked including 279 mixed;
on its interior tracks filtering raised peak .133→.407. At 320 f31
the signal missed 10/23 above-one proxy changes; 1,581/1,801 marked
weren't even sampled interiors. A colour drift gate is a poor spatial
detector. The lamp edit at 320 f31 still needed the spatial correction
on these tracks (interior peak 1.859 base, 1.783 sameAlpha, .115
centroidEnd); at 1920 f17 it had little left to fix (.252 base).

**Equal opacity doesn't certify visibility.** On the f51 crop's 14
mixed observations sameAlpha worsened two by >.25 and left the 13.55
peak; fresh midpoints reached 3.54. Even at (936,405) on an apparently
smooth observation that failed the dense test, 4.86 remained 4.82 with
sameAlpha and 4.86 with fresh midpoints. Direct rate changes on mixed
cases reached .251, so don't rank small differences there. No attempt
to repair these crossings with GGX. No claim about overlay correlation,
which would also limit using a single first/last RGB pair.

**Recommendation:** if comparing a new estimator with existing poses
on this shot, test endpoint weights on already-resolved scene light
at high resolution, against fresh midpoints at equal pose count.
For coarse previews test the coverage-location change too. Keep the
visibility problem separate. None of this justifies a selective second
GGX pass, changing roughness or changing any current render key.
