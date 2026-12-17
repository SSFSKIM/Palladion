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
