# Does a better shadow on each frame imply better motion?

**SHUTTER1**, [CPU probe](shadow.cpp) at `82ff7e64d`, modes
`build shadow` then `shadow`. One prescribed scene and three
kinematic intervals; no selection, temporal history, adaptive preset
or image approval. Reuse the [visible-aperture pilot](../2026-12-17-light-flux/NOTES.md)
for the physical density, film, mesh ray and independent line integral.

## Target

A square light with radiance 12, side 3.4, height 5.4. A translating
slatted screen at half height. One family from the earlier two-family
screen, now axis-aligned with pitch chosen for an aliasing test:
eight periods span the light in projection. Physical pitch is .2125
and projected pitch p=.425. Ordinary slat width is .023/.148 periods.
The slat with index 2 has width .82 periods so that the passage of
a real broad shadow is superimposed on the repeating pattern. There
are 33 slats; no end caps or missing outer slats reach the aperture.
Ten stable world-space receivers, base (.10,.16,.27), normal view,
two rows with GGX α=.16 and .065. Assume unobstructed primary views
from below the screen. No camera coverage or receiver motion.

Position at a light point x is u=(x+1.7+receiver.x)/p. A slat i
blocks if u lies in [i+q,i+q+width), where q is the screen translation
in pitches. Frame centres 0–15 hold q=.137. Then travel .006 pitch
per frame for 48 frames and .125 pitch per frame for 32 frames.
Velocity changes halfway between frame centres. Half-frame box shutters
lie wholly inside constant-speed intervals. Only differences **within**
each interval enter the scores.

Integrate scene light through each exposure before AgX and sRGB.
For the reference, at fixed x intersect the shutter phase interval
with [u−i−width,u−i] and subtract the covered fraction. At zero speed
use direct membership. Split x at the projected edges at **both**
shutter endpoints. This gives the exact open-time weight on each
slab, without discretizing time. Integrate the weighted GGX density by
composite eight-point Gauss in each dimension with steps ≤.7αH and
check against ≤1.4αH at every site/frame. Also compare eight static
poses with the earlier triangle-BVH 4,096-line aperture oracle, test
random shadow classifications and separately measure high-rate spatial
integration at eight shutter midpoints on those eight site/frames.
These numerical checks are not error bounds.

## Same rays per exposure, different correspondence

Each estimate gets **64** individual visibility queries: eight x columns
at each of eight time midpoints, one point per column. The locations are deliberately correlated.
The y samples in a column form an eight-stratum digitally scrambled
sequence over the shutter. The point's x coordinate in its column is:

- `grid`: one common phase across all columns and times. A deliberately
  resonant lattice. For the regular slats every column sees the same
  blocking phase. Different y points cannot fix this.
- `jitter`: individually hashed phases. The baseline holds this
  two-dimensional shutter pattern fixed over frames.
- `phase`: jointly stratify the 64 phases. Column c, shutter index t
  gets rank 8((t+2c) mod 8)+c, then the pilot's nested digit scramble.
  This covers all 64 phase strata and all eight coarse strata in each
  column. It uses knowledge of the projected pitch, **not** of which
  shadow rays hit, the reference or previous frames. No generality
  claim for unknown blocker layouts.

For every family compare common points with varying ones. At frame
f replace replicate r by (r + 13f) mod 32 for the two Cycle arms or
(r + 4f) mod 32 for gridLock. The latter advances its spatial phase
by exactly .125 pitch per frame, matching the fast screen. All varying
patterns are reproducible from the frame and site alone. The 32
replicates are alternate sequences, never averaged to render a frame.
At **each** frame and site the varying arm is a permutation of the
same 32 estimates: exactly the same marginal error distribution. The
probe checks the equality of summed squared errors as a guard.

Let e be estimated minus reference output in continuous 0–255 codes.
`code` is RMS(e), `delta` is RMS(e[f]−e[f−1]), i.e. error in the
frame difference, not the RMS change of the output. `trueDelta` is
RMS change of the reference itself. `bias` is RMS across site,
replicate and channel of the interval-average signed code error.
`linear` reports RMS error of the integrated scene light; `byte`
and `byteDelta` repeat both code metrics after rounding. `better`
counts paired transitions where this frame's RGB squared error is
smaller than common jitter; `butWorseDelta` counts how many of those
worsened the RGB frame difference. All use unrounded codes unless
identified as packed. They measure temporal error, not human
perception of flicker.

## Results

[Recorded measurements](shadow.txt). **A more accurate exposure can
have a less accurate transition.** On the slow pass the frame-varying
stratified sequence improves integrated linear RMS from .03871 to
.02948 and continuous display RMS from 3.807 to 2.860 vs common jitter.
But it raises frame-difference error from **1.008 to 3.966** codes.
This isn't only a comparison of averages: on 9,968 of 15,040 paired
transitions it improves the current frame, and on **8,186 of those**
it worsens the frame difference. After packing, the aggregate delta
comparison is still 1.057 vs 3.985. The reference itself changes by
only .0135 code RMS per step on this interval.

Exposure RMS / frame-difference RMS, continuous display codes:

| pattern | held | slow | fast |
|---|---:|---:|---:|
| common jitter | 3.679 / 0 | 3.807 / 1.008 | 3.831 / 4.692 |
| varying jitter | 3.679 / 5.380 | 3.807 / 5.345 | 3.831 / 5.400 |
| common phase strata | 2.500 / 0 | 2.860 / .940 | 2.789 / 2.975 |
| varying phase strata | 2.500 / 3.476 | 2.860 / 3.966 | 2.789 / 3.952 |
| common grid | 65.917 / 0 | 65.235 / 17.898 | 54.119 / 77.232 |
| cycling grid | 65.917 / 87.459 | 65.235 / 85.072 | 54.119 / 3.360 |

The common phase pattern gets the same marginal improvement without
the slow-passage temporal regression. Even so, its slow peak is 22.61
vs 20.27 common jitter. Common patterns leave more persistent error:
slow phase bias 2.320 vs .512 cycling. The fast reference changes by
.273 code RMS. There the cycling phase schedule improves both exposure
and frame-difference RMS vs common jitter, but still loses on the
latter to common phase. On the resonant grid the small fast delta of
3.360 is deceptive: its persistent bias is **54.064** instead of
14.540 on the common grid.

### A failure of the smooth-looking locked sequence

For two schedules with identical per-frame error distributions,
the first two terms in

    E‖e_f − e_{f−1}‖² = E‖e_f‖² + E‖e_{f−1}‖² − 2 E(e_f · e_{f−1})

cannot distinguish them. Only the pairing of errors across adjacent
frames changes. High positive correlation can keep a very wrong
shadow steady. In particular, on the fast passage gridLock's phase
minus screen translation is constant modulo one, for **each** shutter
index. All eight columns have the same fractional slat coordinate.
The regular blocked interval has length .023/.148 ≈ .1554. The eight
midpoint times span 7/8 of .0625 pitch, leaving a common blocked
interval of length >.1007. The special wide slat cannot unblock it.
A set of 32 equally spaced replicate phases therefore has at least
three members there per receiver. These paths give zero at **all 64
queries on every fast frame**, despite a nonempty aperture. This
explains why even a low frame-difference error need not be a good
answer. No reference or estimated error was used to place samples.

## Work and decision

Each schedule used 1,966,080 point visibility queries over all
replicates, not that many per sequence. Each common/varying pair
has identical counts of visible BRDF evaluations: 1,497,294 grid,
1,500,539 jitter, 1,496,848 phase. Each ray uses a procedural bar
membership test; the 66-triangle BVH is a control, not charged to
the estimators. Phase stratification pays digit scrambling and
assumes known pitch. This equal-query study does not establish
equal execution time or a renderer speedup.

The fine/coarse reference used 16,611,200 / 6,860,800 density
evaluations with peak disagreement below 1.3e−11 codes. The
independent mesh-slice comparison differed by <3e−7 and 32,768
test ray classifications agreed. The eight-time spatial integrals
differed from the continuous exposure by at most .000021 code on the
checked subset. These checks separate point scheduling from obvious
temporal undersampling here; not general guarantees.

**Compare both exposure and transitions, and keep a persistent-error
control.** On this asset the common phase strata are the best default
*comparison*, not a new production sampling policy. A locked schedule
can suppress variation by missing the same light indefinitely. A new
pattern each frame can reduce mean bias yet generate change on a true
hold. No history read, adaptive switch, production key or preset.
