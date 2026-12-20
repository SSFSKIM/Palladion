# Closed-triangle exclusion: evidence and numerical scope

**FoamEraser is hidden through exposure 58; the first witnessed exposure
is 59.** This is for the [analytic control](README.md) on NovaZeeke’s
Japanese Classroom, Mitsuba adaptation by Benedikt Bitterli (CC BY 3.0;
asset and full notice at `01fd2283d:perf/c11/library/classroom/`).
It does not date the first instant inside 59, prescribe a sampling clock,
or establish native raster ownership.

## Receipt cross-check

Source [2bf7d0a76](absence.cpp), [argument](ABSENCE.md). Coordinator
CPU receipts (no new run):

* `6ed78f36c:docs/doperpowers/ledgers/2026-12-20-classroom/absence.counts`
* `b2fe40603:docs/doperpowers/ledgers/2026-12-20-classroom/emergence.counts`

The 19 repeated `bound` lines match verbatim. The opening hold shares
f0. From f0 through f58 only 36 and 43–57 had nonempty upper masks.

* Those 16 exposures had 13,484 swept target pixel-frames. Winding
  excluded 12,527. A single foreground triangle covered the entire
  remaining rectangle at 36 and 43–51 (301 sites); 52–57 needed
  nine sign implications in total (656 sites). Each query took one
  node; no reliance on target pruning, subdivision or budget exits.
* The first pass cost 15,456 BVH box visits and 9,498 leaf tests on
  those 16 frames. Refinement **added** 13,868 visits, 5,781 leaf
  tests, 3,181 blocker and 3,072 target triangle insertions, 12,232
  distinct edges summed over frames, 6,392 endpoint forms, 3,196
  intervals and 1,346 triangle classifications. Peak form/state
  payload 84,760 bytes, not total scratch. These are work counts.
* f59 had 52 winning U8 rays on 17 pixels versus zero opening-centre
  winners. Independent clipped M192 measured 2.4551 pixel-equivalents
  over 28 sites. f59/60 retained 30/287 sites including all 28/276
  M192 positives and 17/215 U8 positives. The 41,532,800 face scans
  for these two checks are audit work. Removing just three sites per
  exposed frame took 269/1,835 nodes. Prefer one root attempt on a
  possibly hidden object; keep the old upper if that attempt fails.

## What the allowances buy

Use the **stored binary64 positions** as the geometry and the fixed
focal length of [room.h](room.h), not exact upstream coordinates or an
unrounded nominal FOV. Progress u is monotone. For the eye, component
velocity bounds (5.1, 9.65, 3.4) and acceleration bounds (20.4, 0, 18)
give norms <12 and <28. With ω = 11π/180 and vertex distance <200 m,
each camera coordinate has second derivative bounded by
28 + 24ω + 200ω² = 39.980 rounded up, below the 50 used.
Focal length >1660 gives ray norm <1.21, derivative norms <.24 and
<.05. For a fixed unit edge direction the [edge form](absence.cpp)
has second derivative <10 + 5.76 + 33.88 = 49.64, below 52.

There is slack even without per-sign margins in the receipt. The
smallest printed depth pad on the **16 roots** is 2.7128637e−6 m
(f36), so (Δu)²/8 >5.42e−8 there and on every other root.
The curvature overestimates alone leave >1.27e−7 m on a strict
geometric edge sign and >5.42e−7 m on each depth bound, in addition
to the 1e−9 m arithmetic allowance. **Not** a clearance for an
implied sign: those follow logically only under the miss hypothesis.
A point exactly on a common diagonal is covered. Implications require
identical stored endpoint triples, never a geometric tolerance.

Arithmetic check (engineering allowance, not directed rounding):

* Assume ordinary round-to-nearest binary64, the stated strict build
  and sin/cos absolute error below 4e−15. The frame and dyadic box
  coordinates here are exact. Progress error below 5e−15 changes
  either quadratic pad by less than 1e−14 m (Δu ≤ .00625).
  Conservative eye and axis norm error budgets are 3e−13 m and
  3e−14 respectively from the polynomial and two rotations.
* Subtracting **stored** endpoints rounds the difference relative to
  that difference, not to the original world coordinate magnitudes.
  Fixture positions were rounded to seven decimal places in
  `01fd2283d:perf/c11/library/classroom/convert.py`; distinct ends
  are far from underflow. A three-term squared norm, sqrt and division
  keep unit-direction error below 3e−15. No analogous bound for
  substituting differently rounded geometry on a short edge.
  The cross product then has error below 2e−12 m. Each dot with
  an axis adds at most 200·3e−14 m plus dot rounding. Even summing
  three affine components and their box radii (normalized half
  extents each <1), 1e−10 m covers endpoint arithmetic. This also
  suffices for the simpler depth calculation, including on the hold
  where the curvature term vanishes.
* In [support.h](support.h) take the chord between **computed**
  camera coordinates. The metre pad already encloses endpoint
  errors before perspective division. The projection pad uses
  positive denominator >.1 m and the maximum endpoint offset, not
  a slope at the centre. The additional .004 px exceeds the opening
  snap of 1/512 px per axis. At coordinates below 3.4 million px,
  binary64 projection and strip arithmetic are well below the
  remaining .002 px: straddling chord fractions are in [0,1],
  with no extrapolation, and the inflated strip absorbs wall
  rounding before taking horizontal extrema. Even a nearly horizontal
  edge needs no inverse-slope error budget. Under the checked snap
  bound, the winding numerator including ceiling adjustment has
  absolute value <2.53e18, inside signed 64-bit range.

Thus the exclusion is supported under the stated arithmetic model.
The PASS receipt is not an interval replay or a record of per-edge
clearances. In particular it cannot justify aggressive floating-point
reassociation, quantized vertex replacement, or treating a hardware
shared-edge rule as analytic closed coverage.
