# Sampling a moving glint and Screen on the same clock

Private CPU discriminator, not a renderer mode. NovaZeeke's Japanese
Classroom via Benedikt Bitterli, CC BY 3.0. Keep the conversion and
licence from `01fd2283d:perf/c11/library/classroom` and the AgX notice.

The [fixed chair](CHAIR-GLINT.md) separated boundary conditioning
from within-face light variation but never moved the highlight. Here
the eye, orientation and light stay fixed while the pinhole's sensor
window translates continuously. This is real image motion without
parallax or a change in the reflection's world-space alignment. No
pre-resolved picture is shifted. The 2D illustration stays in Screen
coordinates and moves on its own authored clock.

## Two interventions at eight samples

Use the lift-105 package, frames 200 and 201. For each frame the 128
SDK left ticks are 91,875 Flicks apart. Validate the packet's absolute
times and use exact lookup, not a sample index paired to a second
timeline. For elapsed time u in SDK frames since the first opening,
the [horizontal principal point](time-camera.h) is 960 − 6 + 6u.
The same facet projects at x=920.5 through 932.5 (closing limit).
The ray at a fixed sensor x samples farther **left** as time advances.
The original 30 Hz Classroom animation is not the clock.

At eight samples the rail moves .75 px per step, more than the
.565 px lit width near the anchor. Left vs midpoint shifts it by
.375 px. This is a reason to test phase, not a point-sampled alias
prediction: a finite pixel integrates over the moving footprint.

* **8mixed − 8left** moves only the backdrop forward half a step.
* **8mixed − 8mid** holds that backdrop and moves only Screen back
  half a step. **8left − 8mid** moves both layers together.
* Synchronized 8/16/32/64 midpoints use the corresponding odd
  subsets of the packet. Compare all other arms to **64mid**.
  **128left** includes those 64 samples, so it measures sensitivity,
  not independent truth or a bound. Maximal equal-state runs can
  split differently; never average two rendered frames to obtain it.

## Evidence and scope

[Fresh baseline](time-quality.cpp) `6a839d9a8` on `7545a66ca`, plus
`bfa4a0471:perf/c11/pq_incremental/n1/beam_time.h` and
`99d1167c7:docs/doperpowers/ledgers/2026-12-20-classroom-joint/time-resolve.h`.
Strict C++20, `time-quality TIME_PACKET < room.txt`. The outer driver
binds the package and validates the 8-left records. At the first,
near-edge and last ticks of each frame, independently check the
tracked ray, four lanes and projected per-owner area and first
moments against fresh visibility. No sharing across ticks or arms.
Use All throughout: same conditional support, centroid light,
ordered stock runs, paired linear and continuous checks at eight.

Scores use 1,440 pixels, 1,350 horizontal and 1,424 vertical pairs,
and signed changes from 200 to 201. Differences are candidate minus
comparator, with bytes rounded before any subtraction. All cohort
masks come from 128left, and jumps use their union across frames.
`rail128` requires a transmitted rail share over 1e−9 at some tick;
`crossing128` requires a visible Boundary at that same tick.
`clearRail128` requires the rail plus empty stock and Constant type
throughout the exposure (both exposures for a jump). This isolates
the moving backdrop from changes to Screen. `other128` complements
rail, not all metal. None of these masks changes the estimator.
The diagnostic cannot isolate continuous light error from changing
sample support or prove an adequate shutter rate outside this panel.
