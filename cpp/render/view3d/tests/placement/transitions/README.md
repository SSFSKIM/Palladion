# When motion work starts, stops, or should never have stopped

**Preserve spatial coverage as motion slows. Treat a hold as an interval
of identical full scene state, not as identical endpoints or identical
stored samples.** A sub-frame departure and return can be completely
invisible at every stored time. Neither a smoother rate threshold nor
an image history can reconstruct that missing information in general.

Private numerical study only. All 96-frame tracks, **including U8**, use
a 0.5-frame forward shutter. There is a separate one-frame timing control
below. No GPU tests, production renderer, evaluation, package or contract
changes. In particular, unique object poses are not a measure of native
raster work.

## An indistinguishable pair

The same 56×24 RGB cut-out rests behind two fixed dark posts at frames
37 and 38. At frame 38 it makes a 7.375 px excursion through one post
and back over 1/32 of the **shutter**, between uniform samples. At 40 it
makes a broader return. All three share opening, midpoint and closing
positions. These continuous tents need no off-grid clip boundary.
On the primary track at the most changed pixel, (37,8):

- Frame 38 changes by 66.55 display codes. Eight left times and eight
  midpoints both give **zero** change. Using the actual stationary
  fraction and redistributing samples over the motion gives 66.26.
- Frame 40 changes by 171.93. Endpoint gating still gives zero, eight
  ordinary midpoints on shifted spatial positions give 163.73 and
  factoring gives 172.29. Knowing extent helps here, but extent alone
  did not fix the first case.
- On the second track the corresponding gaps are 68.53 and 173.93 at
  (40,15), factoring errors 1.43 and 1.07. These are peak-location
  tests of the change, **not** per-frame worst errors.

[The whole-frame control](upstream.txt) uses 11,760,000 Flicks per frame
at 60 Hz and integer floor(j × frame length / n), as in
[scene.cpp](../../../../../eval/src/scene.cpp#L2139). With the same excursion
its relative duration halves. 8, 16 and 32 left samples are bit-identical
to a hold, even with perfect spatial integration. The true gap is 42.68,
so any consumer given just those samples has worst error at least 21.34
over the pair. Double the tent's centre and radius to keep the normalized
motion: the gap returns to 66.55, the lower bound to 33.27 for U8.
The evaluator already collapses identical sampled state where possible
([snapshot](../../../../../eval/src/frame_snapshot.cpp#L932)). The loss
precedes compression: merely retaining duplicate identical samples does
not help.

[Sampling](sampling.h) assumes the trajectory upfront: base position,
height, centre and radius (four doubles, two parameters or 16 bytes for
time alone). Extract the start, apex and end, intersect with the shutter,
and form two hold and two linear intervals. The general track scans the
provided keys. These are **additional inputs**; no cost for deriving them
from arbitrary expressions is included. A nonzero interval shorter than a
finite black-box probe spacing can always fit in a gap, and even hitting
one point does not recover its weight.

## Comparison and cost

The ray model has disjoint emissive strips with affine x boundaries as
functions of y, including .12-pixel detail, a dark plate and static nearer
bars. The [path](path.h) includes starts and stops within exposure,
endpoint reversals, alternation of .24 and .26 px of displacement around a
.25-pixel switch, a cut at frame 76 and an apparent camera-only move after
79. The latter is a change in relative screen position with no local
displacement signal, not a full perspective simulation. The second track
changes phase, onset, shear and post locations, without changing policies.

- `U8`: four ordinary lanes at eight **left half-frame shutter steps**.
  `always`: eight midpoints with four lanes per pose following the fixed
  [shared shifts and reflections](../screen/README.md). All comparisons
  below use these same 32 spatial locations except U8 and gate4's hold.
- `gate4`: below .25 px of endpoint displacement, one midpoint with
  four ordinary samples. `gate32` uses the same single pose but keeps the
  32 locations. `support` gates by true within-exposure range, including
  reversals. `local` also ignores the camera contribution.
- `smooth` moves equal-mass pose groups continuously apart as the range
  crosses .04, .20, .50 and 1 pixel. A continuous sample trajectory does
  not imply continuous visibility. `factor` first removes stationary
  durations and retains each distinct stationary position with its true
  weight. On moving pieces the position density is the sum of duration
  divided by distance. Integrate its first moment over each of eight
  equal-probability bins, then use the same continuous coalescing.
  This is an estimator, not analytic integration of the picture.
- `carry`: diagnostic only, 25% of previous reconstructed linear light
  plus 75% current `always`, without resetting on cuts. Not a proposed
  temporal filter. `dwell`: temporal control integrating the actual
  intervals visible at each of the fixed 32 spatial locations.

**On the second track**, whole-image RMS / adjacent signed error RMS:
gate4 8.85 / 8.82, gate32 5.22 / 6.89, support 3.74 / 4.60,
always 3.65 / 4.37, smooth 3.33 / 3.90, factor 2.97 / 3.27.
At the velocity threshold, adjacent RMS 9.90 gate4 → 6.01 gate32 →
3.74 factor. On the first held frames after motion, 15.77 gate4,
14.55 gate32, 5.79 always, 3.22 factor. At frame 29, gate4 peak
178.64 with worst signed error going +.53→−170.00. Factor peak
55.57, worst change −56.28→−2.92. **Still a visible residual**:
even dwell peaks at 102.43 on this track. Factor also loses the overall
peak on the primary track, 138.76 vs 118.53 always.

Every non-history estimate agrees with a fresh seek in shuffled order.
On a repeated hold, non-history estimates have zero change of error, not
necessarily zero absolute error. Carry disagrees with cold seek by 170.92
on the second track, with 3,703 pixel-frames above one code outside any
true support, including 152 on the cut. The other estimates have none.

Factor reduces the sum of per-frame unique positions from 474 to 351
on the second track, but **raises** cold four-lane raster keys from 768 to
832 and consecutive-frame misses from 491 to 520; its busiest frame needs
nine positions and 16 projections. Each key includes relative position,
shift and reflection. A previous-frame hit assumes exactly reusable
scene data, not history blending. Counts deduplicate identical projections
within a frame; the instrumented CPU evaluation itself is direct. No
native speedup follows. Gate4 is much cheaper (328 misses) at the noted
quality cost.

**Do not discard ordering across other state changes.** Reverse the
translation under the same mid-shutter lamp change. The two position
histograms and light histograms coincide. The images differ by 160.78
codes on the second track, so the common marginal answer must lose at
least 80.39 on one. Splitting at the light change restores a 160.68-code
difference but still has peak errors up to 89.10 at this rate.

## Evidence

[Field](field.h): integrate conditional x lengths using a projected
box CDF over the pixel's clipped x/y range and each linear time span.
Average radiance before the CPU AgX film. A return-sweep hand example
gives 1/18 in each direction; independent x lengths on a 512² y/time
grid at the factor estimator's worst sites on 13 frames per track differ
by <.00057 code, 256²→512² by <.0012. Not a uniform error bound.

[Track](track.txt), [held](held.txt) and corresponding signed changes
[primary](track-steps.txt), [second](held-steps.txt). `all` covers all
pixels; `same32` compares with dwell (a pure temporal discrepancy only
for modes sharing its locations). `chatter` frames 43–57, `stop`
29,37,39,41,58,71,87; `camera` 79–87. `peak` is maximum absolute RGB
error, `jump` the maximum absolute difference of **signed** error,
not scene change. In the steps files `xyc` and `e` give the pixel,
zero-based channel and signed values on both sides of that maximum
change, not necessarily where the absolute peak was. `ghost` counts
>1-code changes at pixels whose reference object energy is zero within
1e−10. Unrounded 0–255 sRGB.

Source ed42ef9d5 for `check track held`, fe60c122f for `check upstream`.
From the checkout root in an admitted Linux CPU lane invoke
`bash cpp/render/view3d/tests/placement/transitions/run.sh build` then
the same script for each stage individually.
