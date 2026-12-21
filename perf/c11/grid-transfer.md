# Can a smaller grid choose the best raster mode?

Predict the lowest-error mode at native 1080p and 2160p from a
320×180 test, then predict 2160p from 1080p. This compares **raster
accuracy**, not appearance, GPU speed or video quality after encoding.
Re-evaluate the scene and draw a new exact-area reference on each
native grid. Never compare one size to an enlarged or downsampled one.

## Before the run

Use every development math and illustration original in the library
at this pin. Three time strata per shot. Select the position with the
lowest SHA-256 of `c11-grid-v1/NAME/INDEX` in each third, boundaries
floor-rounded. No filtering on visual activity, motion, tag, key
uniqueness, edit or PDL support. Keep refusals. The pairwise sample
for all three transfers is the intersection of complete three-size
observations. No A1 or AMC 10. Use the existing independent K4
reference, one step, CPU modes Hybrid64, Mask64 and Analytic. No
changes of preset or shooting conditions in the booked experiments.

Primary metric: mean squared error in RGBA byte codes. Separately
check largest absolute code error, pixel count over eight codes,
mean and peak CIEDE2000. Do not combine metrics. At a proxy tie for
best make no prediction. At a native tie accept any best mode but
report these hits separately. Report rank misses and added error
relative to the best mode on the target, with ties and missing data.
Include a fixed Hybrid64 comparison. Count shot and chapter dependence:
these are not independent frame trials. Neither the selected time
slices nor the shots estimate a studio-wide distribution.
