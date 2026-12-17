# The same samples, two different cadences

**Perfect integration of each shutter does not imply faithful motion.**
Moving a four-pixel pattern by four pixels per 30 fps frame produces
a motionless image at that rate. At 60 fps the exact same 240 sample
times per second can instead produce alternating frames. Their average
is unchanged. The alternating frames can be worse estimates of *their
own* shutters and still track a finer time reference more closely.

Private CPU control, [source](main.cpp) c2a00c144, [output](results.txt).
All values are geometric coverage in [0,1]. No perceptual model, native
timing, renderer change or recommendation on frame rate or shutter angle.

## Same endpoints first

The standalone program uses the actual frozen
[FrameGrid](../../../../../eval/src/time.cpp#L21) with 705,600,000
Flicks/second. At 30 and 60 fps the spans are 23,520,000 and
11,760,000 Flicks. Divisor 1 uses the full frame, starting at the
opening, and reproduces the [step convention](../../../../../eval/src/scene.cpp#L2139)
start + floor(j × length / steps). Divisor 2 is a **diagnostic**
half-duration window starting at the same instant, not an evaluator
setting in this test. Steps 8 and 4 denote sample counts for the
comparison, not preset recommendations.

A one-pixel opaque strip repeats every four pixels, translating for
two seconds at constant speed. Evaluate all four pixel phases with
exact box coverage. A separate composition replaces that artwork by
its negative at one second, on both frame grids. Motion is otherwise
identical, including across that boundary. The [analytic reference](integral.h)
integrates the periodic triangle of spatial overlap by a cumulative
quadratic, splitting at the cut. An independent direct overlap sum
at 4,096 time midpoints differs by <4.4e−8 across measured exposure
windows; doubling from 2,048 changes at most 4.02e−7.

For every full 30 frame, its eight ticks are precisely the four ticks
of each of the two consecutive full 60 frames, including at cuts.
The largest paired sample mean difference was zero; paired analytic
means agreed within 2.7e−15. This identity holds for these grids and
additive coverage, not arbitrary nonlinear postprocessing. Equal
duration (30 half vs 60 full) gives identical windows and results
at **every shared opening**. It omits the other 60 frame entirely;
at 137 px/s, the RMS difference between the held first and the second
60 frame is .30450.

## Three distinct errors

Use exact consecutive 1/240 s exposure bins as the temporal comparison
product. Repeat the single displayed value unchanged for each bin
inside its frame. This is a declared sample-and-hold metric, not the
error against instantaneous motion or a display simulation.

- **hold**: RMS of exact full-frame mean minus each fine bin. Even a
  perfect single constant value per frame cannot improve on this RMS.
- **gap**: RMS of exact chosen shutter mean minus the exact full-frame
  mean. Zero for full windows. **quad**: RMS of the uniform estimate
  minus the exact mean over the *same chosen endpoints*.
- **exactDisplay** and **gridDisplay** compare the held chosen mean or
  its sampled estimate to the bins. Verified that exactDisplay² =
  hold² + gap²: the bin residuals about the full mean sum to zero.
  Gap and quadrature errors need not be orthogonal. At 137 px/s, 30
  half gives .33862 exactDisplay but .33605 gridDisplay: partial error
  cancellation, not better quadrature.

At lock (120 px/s), 30 full U8 has negligible quadrature error, yet
hold .30619. At equal query rate 60 full U4 has .08839 quadrature
error and .26517 gridDisplay. The exact high-rate signal itself changes
by .35355 RMS, versus zero at 30. The full 30 window averages away the
pattern; the half window aliases a different, still static phase.

Off lock (137 px/s, phase .375), full 30 U8 → full 60 U4 gives
.02301→.07390 quadrature RMS but .30333→.27159 gridDisplay. Giving
60 eight steps instead doubles temporal queries to 480/s and reduces
gridDisplay to .26385. Choosing half duration adds a gap term of
.15225 at 30, .20939 at 60; using more samples inside those windows
cannot recover the unused intervals.

## Boundary accounting

`truthMove` is the RMS of exact chosen-window changes. `deltaError`
is the RMS of the change in **signed integration error**. Exclude the
actual cut from both and report it separately. At one second,
`boundary` selects the pixel with the largest absolute true jump and
reports its signed change along with integration error before and after.
At 137 px/s, 30 full U8 sees a .06629 change on the continuous shot;
with the cut the change is .56204 and signed error +.00186→−.00238.
That jump is not shimmer. The ordinary opening convention has no
cross-cut contribution. `centredLeak` is a counterfactual: centring
the exposure on the first new opening instead and comparing with the
new art extended backwards mixes in the old shot, peak .46921 for
30 full and .5 for 60 full. This does not test a shipping centred mode.

Reproduce from checkout root on an admitted CPU lane:
`bash cpp/render/view3d/tests/placement/cadence/run.sh build`, then
the same with `check` and `suite` separately.
