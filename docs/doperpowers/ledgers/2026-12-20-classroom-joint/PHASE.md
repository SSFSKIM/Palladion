# Three different causes of an apparent shutter error

**Compare instants before comparing integrators.** Changing the sample
count can also move the sample times, change the visibility of the
backdrop and change where consecutive equal overlay records stop.
These diagnostics do not authorize moving the production shutter.

## Source phase, without 3D

[phase.cpp](phase.cpp) independently recomputes the absolute integer
grid from 705,600,000 Flicks/second at 60 Hz. It requires an exact
index and timestamp for each of the 256 slots. It composites the
original packed premultiplied Screen RGB over constant black or white
in encoded space, decodes each result, averages in display-linear
space and encodes once. There is no inferred field or highlight.
These synthetic backgrounds are independent controls, not bounds
on the error for arbitrary animated backgrounds.

`phaseScore` uses all 128 left ticks as a **finite population**.
For eight samples, offset p selects indices 16j+p. Phase 0 is the
eight-step SDK value and phase 8 is centered in each interval.
All 16 offsets are reported. A post-hoc best offset on one panel
would not justify a new production phase. Each jump is frame 201
minus 200, using the same offset; endpoints contribute 2,880 pixels
and jumps 1,440. A hidden event (`phaseFlat`) means all eight sampled
linear RGB triples are identical although the dense triples are not,
regardless of the size of the difference. Owner-only changes do not
count. The controls include a pulse present at just one sampling
phase, transfer at 1/16 duty cycle and opposite rounding crossings.

## Mixed motion and grouping

[The mixed experiment](TIME-QUALITY.md) uses a different comparator,
64 synchronized midpoints. An ordinary backdrop change does not break
a Screen run. A changed point sample can break one without a visible
change of Screen RGB. Since a mean of film-transformed values need
not equal the film transform of their mean, a discrepancy to 64mid
is not necessarily a quadrature error.

For each selected stream, [the diagnostic](time-view.h) also resolves
each pose as its own run, using the **same** instantaneous light without
re-querying visibility. This is deliberately not the renderer's
grouping rule. Let C be the grouped result and S be that separate-view
result. For arm n and comparator r:

    C(n) − C(r) = S(n) − S(r) + [(C(n) − S(n)) − (C(r) − S(r))]

`viewTerm` prints C(n)−S(n) as **within**, the first term on the
right as **sampling**, and the bracket as **interaction**. Check the
identity at each endpoint for continuous and rounded RGB, then report
each difference separately on endpoints and temporal jumps. Never
add RMS values or counts of changed pixels. The singleton view bill is
additional diagnostic work; it is not a cost of the grouped candidate.
The resolving order, not just the final colour precision, matters here.

## Cost of a dense control

The first attempt at `35a0fbac7` failed in the independent
`pld-ir keys --frames 200:202 --steps 128 --reverse` check before
rendering. A separate run of frame 201 alone succeeded at 64 steps
(child high water 718,284 KiB) and aborted with `std::bad_alloc` at
128 (1,029,576 KiB) under the same 1 GiB address-space ceiling.
This did not locate a particular allocation or measure a production
renderer. Do not quote a 128-step frame key from the grouped test.

The replacement leaves the engine sources and the ceiling unchanged.
It realizes the SDK times in groups of 16 with the original evaluator,
and compares every group with the reference path. The second partition
interleaves groups of eight at the same absolute times. Compare per-slot
draw and entity commitments across the partitions, not the serialized
group sizes. Only the original eight left instants per frame can be
compared with the earlier independently rendered full panel. Do not
read the other samples as independent raster comparisons.
