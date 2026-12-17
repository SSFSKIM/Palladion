# Same motion, different phase: where the information disappears

**A held sampled frame is not proof of a stationary scene.** This
matters for a prospective cinematic estimator, not the existing cache:
the cache is right to reuse the prescribed sampled result. Do not
invent motion from history or change the current render key.

[Closed-package CPU probe](shutter_probe.cpp) at `addaf9321`. The
release target `pld-shutter-probe` is excluded from the normal build;
run `PALLADION_SELF_CHECK=1 build/release/cpp/scene/pld-shutter-probe`.
No external package or device. The frame program evaluates the same
compiled expression in four whole 30 Hz frames. Frame 0 holds. In
each other frame a filled square translates one unit and returns,
linearly, in 6/256 of a frame. Peak times from each opening are 72,
76 and 64 ticks of 1/256 frame. All these ticks are exact in Flicks.
There are no off-grid clip boundaries.

Compare evaluator snapshot bytes, a new Worker and one Worker seeking
in order 2,0,3,1, across all four grids. All 16 cases matched. Compare
within each grid with the stationary frame. Measured mean alpha in
Tier 0's CPU Hybrid64 resolve at (77,36), 128×72:

| Uniform steps from opening | Hold | Peak at 72 | Peak at 76 | Peak at 64 |
|---|---:|---:|---:|---:|
| 8 | 0 | 0 | 0 | 1/8 |
| 32 | 0 | 1/32 | 0 | 1/32 |
| 64 | 0 | 1/64 | 1/64 | 1/64 |
| 256 | 0 | 3/256 | 3/256 | 3/256 |

The exact continuous area-time average is **3/256** for all three
excursions. At nine pixels per unit the pixel spans x = 13/9…14/9,
fully inside the square vertically. The right edge starts at 1 and
peaks at 2. The fraction of exposure covering x is 6(2−x)/256,
linear across that pixel. The 256 grid happens to integrate this
witness exactly. Neither that grid nor this pixel is a general
quality reference. These are coverage values, not final RGB errors.

At every missed excursion the **entire** snapshot matched frame 0
byte for byte, the section digest matched and the overlay had just
one step. The variation query `holds_between(f,f,n)` declined to
certify even frame 0: the same expression reads time there too.
That query spans only first to last sampled instant. Neither an
equal digest nor that query is a continuous-motion detector.

Test support derived from the expression **before** collapsing the
samples. For a proposed new estimator compare at fixed work against
uniform sampling and charge the support proof and fallback. Preserve
other time-varying inputs at the selected times and the opening pick;
do not group by position alone. The larger point counts above are
evaluator and CPU diagnostics only, not new presets or a change to I4.

## Even exact integrated coverage can give the wrong colour

[Second CPU probe](shutter_colour.cpp), `037764f38`, same target.
Use the frame-2 square over black, then a slower control on the same
path. The excursion spans 6/256 or 192/256 of the shutter. The
opening snapshot supplies the path and solid sRGB ink (.2, .4, .8);
only x changes. The separate diagnostic samples the closed evaluator
at integer Flicks and applies that translation to the display list.
It uses the stock Hybrid64 strip builder and CPU resolve, **not** the
native composite. No 3D, other draws, exposure change or motion of
the background. Compare all 128 columns of interior row 36.

For true coverage u and one encoded ink channel c, the linear response
over black is **decode(c u)**. Integrate that response, not u, then
encode the mean. In each column crossed by a vertical edge, a fraction
`motion / 9` of the shutter is a linear ramp. Its contribution per
unit duration is the integral of decode from 0 to c divided by c,
split at the sRGB knee. The rest is fully covered or empty. This
closed form is a reference for this geometry, not a general solution.
A check with one held pose and 64 midpoints per pixel of travel on
**each** ramp through Hybrid64 disagreed on zero rounded RGB pixels.

The geometric control (cinematic study `87cb4d6d1`) integrates the
linear interpolation weights at the ten integer-pixel translations,
then combines adjacent weights at their weighted mean position. Five
poses include the dwell in the first pair. Seven keep the leading and
trailing holds separate. “Ideal” uses continuous overlap before any
Flick or raster rounding. “Packed” uses the evaluator and Hybrid64,
including its analytic area bytes, at the nearest Flick on the rising
branch. Only this motion and fixed ink permit sharing the two branches.
No change to the equal-weight preset. Peak absolute discrepancy in
continuous 0–255 sRGB codes and count of pixels with a differing byte:

| Comparison | Short peak | Pixels | Slow peak | Pixels |
|---|---:|---:|---:|---:|
| Uniform 8 | 30.128 | 16 | 43.871 | 18 |
| Ideal 5 or 7 | 1.839 | 8 | 13.310 | 18 |
| Packed 5 | 1.820 | 9 | 13.310 | 18 |
| Packed 7 | 1.820 | 8 | 13.310 | 18 |
| Dense check | 0.002 | 0 | 0.025 | 0 |

Both ideal controls integrate alpha to within 3×10⁻¹⁵. On the short
excursion, separating the holds reduces the packed alpha error from
.001241 to .0000103 or less without reducing the peak colour error.
The nonlinear response, not just coverage quantization, limits this
approach. Keep the support detector as a candidate; reject exact area
alone as evidence of an exact exposure. Charge detection, evaluation
and raster work separately before making a performance decision.

### A one-row solution under the same restrictions

At `399cb6730`, one opening row from Hybrid64, the ink and the known
horizontal motion suffice for both excursions. For a nine-pixel
translation the moving portion visits nine adjacent pairs of source
pixels at each output column. Two empty neighbours contribute nothing;
two full ones contribute the decoded ink. A transition in either
direction contributes the **integral of the decoded ramp** above.
Slide two integer counts along the row, adding one pair and removing
one, then add the held duration at its actual colour. Compute the
three solid and three ramp responses once, not once per pixel.

With eight uniform steps as a stand-in, the new test failed on 16
and 18 rounded pixels respectively. The sliding calculation passed
both: no differing rounded RGB pixels, peak below 0.0001 code,
alpha error below 1e−12. It refused the actual halfway-through-a-pixel
raster in each case. This is a different estimator from uniform eight,
not parity with it. Neither the 1,153-pose check nor the competing
pose schedules are inputs to this calculation.

The fixture guarantees a grid-aligned, opaque, constant-colour source
over black, no unseen incoming content, a single known translation
with constant speed on each leg, and a true hold elsewhere. Binary
raster alpha does **not** certify those conditions. This does not
recover motion from a still, nor does it supply a proof for text,
layer intersections, a moving backdrop or an arbitrary camera. No
renderer default, native validation or speed result follows.
