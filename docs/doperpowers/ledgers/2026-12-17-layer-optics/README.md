# Reflection and refraction through moving layered glass

Private CPU numerical experiment, not Tier 1 alpha blending or a proposed
change to render keys. [Source](glass.cpp). Entering glass splits the ray.
Keeping only the transmitted branch loses front-side reflections. Limiting
depth can preserve the direct view yet lose an intense, delayed ghost on
motion. Can distinct branch histories end up asking exactly the same
radiance question? If so, keep the graph of questions, not yesterday's
radiances.

**Recommendation.** Keep three questions distinct.

1. **Exact reuse.** For genuinely parallel plates, test repeated-state
   evaluation at the requested samples. Reuse the transition graph,
   not last frame's colours. Do not round nearly parallel to parallel.
   Even a small tilt changed a bright ghost by over 100 display codes.
2. **Efficient reference.** With fixed camera direction over a translation,
   propagate the next event that could change each reachable state. This
   preserves the finite-sample result in the checks below. It has a clear
   work advantage at thousands of steps here, not necessarily at eight.
3. **Different estimator.** Integrate paths over the times they actually
   contribute. A tilted plate invalidates repeated-state equality, but
   with fixed normals a path still moves affinely under camera translation.
   When direction also changes, fit geometric event trajectories, not
   radiance. This is not interchangeable with discrete shutter sampling.

No change to the 3-D samples, display pipeline, application presets or
cached production results. Per-ray packed output is a proxy, not a movie.
All checks are CPU double with contraction disabled, untimed on the
authorized serial engineering lane. A device path would have to address
precision, scratch residency, divergence and actual accepted material
semantics. None is assumed from visit counts.

## What constitutes a reusable state?

For a stack of parallel interfaces let q be the conserved tangential
component of n times the unit ray direction. Reflection changes only the
axial sign, and Snell refraction preserves q. Travelling axial distance h
in either direction advances the lateral coordinate by

    h q / sqrt(n² − |q|²).

Use positive thickness even going backwards. The current interface,
incoming axial sign and **total unsigned distances per index of
refraction** determine both position and direction for an individual
camera ray. Distances here are integer millimetres, not rounded sums of
path lengths. With glass and air, two counters suffice. This equality
holds through rigid axial translations, but the amounts added along
each transition can change. It does not apply to tilted normals,
direction-changing coatings or varying IOR within the medium.

[The stack](glass.cpp) comprises three air-separated parallel plates
(n=1.52), animated opaque markings at two interfaces, a moving line
source on a front-facing return path and structured emission behind the
glass. A black side wall at x=.68 bounds the light paths. The camera moves
and rotates over 18 positions, 16 prescribed directions per position.
All rays have positive tangential x sufficient to reach the wall in
finite depth. Neither near-normal rays nor total internal reflection
from an embedded light are included. One experiment changes the colour
of the front source; another shifts an inner marking. No primary coverage
or shutter integration: output per ray is linear RGB and the earlier
[AgX/sRGB transform](../2026-12-17-light-flux/pilot.h) rounded to RGB8.
Alpha-sorted primary hits alone are not the inputs of this model.

Use unpolarized Fresnel power reflectance at each interaction (no
polarization history), scalar radiance transport in L/n², no interference,
bulk scattering, absorption or wavelength dependence. Surface colours
on internal markings are specified directly in the transported domain.
Air at both exits cancels index-squared factors. This is a diagnostic
ideal-specular model; a physically coherent thin-film solution is
a different problem.

## Controls and costs

- **tree** recursively evaluates both continuations, stopping at actual
  geometry, light cards or wall. Compute intersection coordinates from
  the integer distances in a canonical order. No sorting or prepass.
- **memo** builds a directed acyclic graph once per common thickness
  tuple. Lower bounds over the ray family certify where no ray can still
  be inside the wall. Re-evaluate reachable states per ray in the same
  order and parenthesization as the tree, stamping a scratch vector.
  Repeating in reverse after both edits must work. A missed geometry
  key or exhausted graph budget must use the canonical tree, never a
  stale or shorter approximation.
- **world** recursively intersects actual planes in world coordinates
  and recomputes Snell directions and the Fresnel coefficient from the
  two cosines at each interface. No travel counters, memoized answers or
  graph. It shares scene functions. Finite comparisons can catch
  arithmetic/model mistakes, not prove general ray robustness.
- **depth** and **cut** drop entire low-weight or deep continuations,
  treating them as black. The latter tests cumulative path throughput,
  not emitted radiance. These are explicitly *different* numerical arms,
  not permitted ways of reclaiming exact memory.

### First result at bb1497a0c

[All observations](tree.txt). Run `bash docs/doperpowers/ledgers/2026-12-17-layer-optics/run.sh JOB`
from the root in the authorized serial CPU lane, jobs `build`, `alias`
(expected exit 1), `check`, `run`. The alias mutation keeps only total
distance across both media; even **identical** thicknesses give a wrong
answer at site zero. Separate counters passed 2,592 linear bit comparisons
against full recursion and 864 reverse seeks. The independent world
calculation gave the same packed codes; maximum linear error <1.15e−13.
No tree failed the 90-deep diagnostic guard. Not applicable to unbounded
paths, unknown camera directions or arbitrary media.

| Layout | Full tree visits | Memo visits + hits | Cut 1e−7 visits | Graph + one stamped cache capacity |
|---|---:|---:|---:|---:|
| Three equal plates and equal gaps | 1,089,836 | 45,634 + 17,492 | 242,526 | 24,544 B |
| Unequal fixed | 1,048,126 | 249,778 + 51,126 | 222,876 | 329,504 B |
| Unequal animated | 1,276,758 | 256,716 + 53,388 | 224,468 | 329,376 B |

Visits are per original 288-ray track, including terminals. The graph
column is peak vector capacity, **not** storage per scene: the mutable
scratch multiplies per concurrent query. Add cold construction: 5,442,
71,236 and 374,243 map comparisons respectively; 383, 4,153 and 23,854
states (peak 4,149 in the animated case). Temporary maps, recursion stack,
allocation, pixel coverage and final output costs not priced. Only
topology is reused on edits. No wall-clock conclusions.

Depth 6 drops paths at level 7, just after enough levels to transmit
through all plates. It still misses by up to **208.56** packed RGB RMS
codes over the tracks. Depth 12 changes up to three of the 288 packed
results per track. The strong 1e−7 cutoff matches all packed outputs
here at linear RMS ≤4.5e−7, **not** exact linear agreement. It costs
fewer visits than memo on both unequal tracks. A 1e−4 cutoff saves
more but misses up to 1.83 codes. Adjacent errors use differences of
signed packed errors across positions of the same prescribed ray.
`maxDepth` is instrumented only in the tree and truncated variants;
`world` counts recursive calls only.

## A shared graph for changing gaps

[Moving-gap experiment](symbolic.h). In variant 2 the air gaps are
53+k and 69−k mm; k is an integer-valued function of the frame. Keep
the affine expression A+Bk for total air distance, not only its value
at one pose. Two paths arriving with identical A,B, glass distance,
level, interface and sign necessarily agree for all k. The converse
isn't required: paths that meet at just one pose are not merged.
Use conservative min-position and min-slope bounds over each pose to
stop growth where every eligible ray will already have hit the wall.
This costs comparisons at build. Every transition advances the level
exactly once; use two value fronts and two bits per state, marking
reachable and branching states forwards and resolving their colours
backwards. The exact tree expression and order at every parent are
unchanged. A 32-state budget tests refusal followed by the ordinary
tree, not a forced truncation. This is a finite synthetic problem; it
does not supply a practical tree fallback for an unbounded stack.

A second track tilts the middle plate, keeping its own faces parallel
but not aligned with the other two. Trace actual vector refraction,
intersection and reflection using a separate plane-normal formulation.
Check the aligned limit. The tilted result tests how wrong treating
almost-parallel as parallel could be. There is no tolerance promised
for this substitution.

## When does a reflected ray really have to run again?

[Exposure experiment](ghost.h). Return to the regular stack and a
translating camera over each exposure. Direction varies across positions,
fixed *inside* one shutter. Tangential momentum is then constant there.
Camera position shifts by .079 m, one marking by .041 m and a bright
source in the opposite direction by .055 m. Compare a .038 m source
and a .0016 m sliver, identical radiance. No screen history or sample
jitter. The dense exposure is a research control, not a new preset.

Every reachable state has affine lateral motion. At each visit find
the next possible time at which an interface marking, wall or source
edge can change that state's value. A terminating marking masks all
later branches until it leaves. A branching state expires at the
earliest of its own and its children's events. Inspect samples around
a computed boundary rather than depending on rounding of the root.
This guard is for these bounded values and slopes, not a general fp32
certificate. Revisit the root only when due. Do not multiply by a
repetition count: a value reused for many time positions is still
added once per position in the original order. Per-ray work includes
one cache initialization; counts exclude allocator and clock cost.

### Results for the moving gap and the ghost at 299325c8b

[Observations](events.txt). Run jobs `build`, `tilt` and `miss`
(expected exit 1), `frontier`, `ghost`. Earlier 009453e7c deferred
before compiling because the host was linking.

- The affine gap graph reached 4,281 states in 24 levels, built once:
  73,518 map comparisons plus 50,524 lower-bound tests. 262,272 B graph
  capacity and 27,952 B per lane, including two fronts of width 560.
  Three versions × 288 queries: 777,474 state visits **each way**, plus
  91,452 word scans and mask initialization, vs 3,836,442 full-tree
  visits. Linear bits matched all 864. The 32-state refusal paid 171
  comparisons, then 376,258 full tree visits for its 54 checked rays.
  The method saves setup and lane bytes on moving gaps, not visits
  against the earlier value cache. Prefer the simpler cache for the
  symmetric stack. Neither is a general win over the 1e−7 cutoff.
- **Do not identify almost-parallel with parallel.** At slopes .0002–.001
  the aligned model was wrong on only 7/288 packed values, but its worst
  error was 117.71 RGB RMS codes and adjacent RMS 7.14. Ten times that
  slope: 73 wrong, peak 198.98. The zero-slope formulation differed
  by at most 4.19e−14 linear RMS on the 18 checks. A second tilt study
  below targets an actual alternative rather than a tolerance.
- `ghost` visits the same canonical positions as a fresh solve. All
  **1,179,648** individual 2,048-step samples across the two tracks
  matched bitwise, as did the accumulated sums and packed results.
  At 8 and 64 steps compare exact sums. Omitting the front-source
  expiration caused a stale hit at frame 0 site 0 step 53.

| Thin source, 288 exposures | Re-evaluations | Cache reads | Threshold tests | Packed RMS / adjacent RMS vs 8,191 |
|---|---:|---:|---:|---:|
| Fresh 8 | 365,352 | 140,178 | 0 | 64.51 / 60.10 |
| Event 8 | 290,792 | 209,500 | 468,300 | same |
| Fresh 64 | 2,923,982 | 1,122,100 | 0 | 27.60 / 38.88 |
| Event 64 | 905,494 | 827,166 | 1,412,970 | same |
| Fresh 2,048 | 93,566,584 | 35,907,066 | 0 | .646 / .931 |
| Event 2,048 | 1,269,380 | 1,203,578 | 1,983,636 | same |
| Event 8,191 | 1,279,161 | 1,214,050 | 1,998,451 | comparison only |

**Use events as a high-rate reference candidate, not a shortcut at
eight steps.** Event 8 still revisits every root. Event 2,048 calls
31,988 roots instead of 589,824; it still accumulates every exposure
step. The shared graph uses 12,288 B and the event record array 13,536 B
per working ray. The broad source still gave 14.78 packed RMS at eight
steps but only 1.19 at 64. The 8,191 grid uses the event algorithm,
not a second fresh check; even the 2,048/8,191 comparison changes
190/288 packed values on the thin track. No convergence claim for
arbitrary exposure or motion.

## Tilt: split a path by the time it is present

**Integrate the time support of a path, not the path seen at the
midpoint.** The parallel equivalence does not survive the tilt foil.
A different property does. With fixed normal planes and camera direction
inside an exposure, the Fresnel split and reflected/refracted directions
of a given path do not depend on camera translation. Its intersection
with the next plane is affine in time. Use a beam consisting of that
path's position, derivative, direction and still-live time interval.
Clip against the wall and split at every crossing of a moving marking
or source edge. On each resulting interval either add the terminal
contribution times length or recurse for both continuations. No previous
frame or averaging across blocked samples.

[Beam source](beam.h), [results](beam.txt) at 2e37c766d. Jobs `build`,
`frozen` (reduce camera motion to 1%, fails with a 16.64 linear error),
`beam`. Five positions 0,1,5,11,16 and sites 0,6,10,15. Animated
unequal gaps and shifted marking, middle plate slope .006+.004 sin(.33f).
Two source widths as in the translating parallel study. Full beam
compared to an independent world Snell traversal at 509 midpoints:
reconstruct from terminal interval events with a difference array only
in the audit. Worst linear RGB RMS difference at any of the **20,360**
points was 1.42e−13. This checks piecewise values, not every possible
topology event. No bit agreement implied under different arithmetic.

| 20 exposures per track, packed RMS / peak | Broad | Thin |
|---|---:|---:|
| 509 full vs 8191 cutoff | .289 / 1 | .428 / .816 |
| Full beam vs 8191 cutoff | 0 / 0 | .224 / .577 |
| Cutoff beam vs full beam | 0 / 0 | 0 / 0 |
| 8 cutoff vs full beam | 24.26 / 76.70 | 64.05 / 124.52 |
| 64 cutoff vs full beam | 1.97 / 6.06 | 13.49 / 42.62 |

Full beam: 133,918 recursive calls and 73,002 boundary tests per track;
peak depth 24, one case alone accounted for 46,807 visits. A cumulative
throughput cutoff of 1e−7 brought this to 24,732 calls (peak 4,233);
8 and 64 uniform steps with the same cutoff took 123,720 and 986,526
calls. The cutoff changes linear results (.00000032/.00000013 RMS).
Charge the omitted weight times the largest emitted channel as an
absolute linear bound under this convex transport model. Maximum
omitted weight .00001423 (the resulting bound is loose). The code checks
the observed RMS against that bound. The printed selected-step delta
is across selected, not necessarily adjacent, frames. The high-rate
point check still uses a cutoff; it is not a better oracle by definition.
This is a continuous integral for the model, **not** the enumerated
shutter of the renderer. A rotating camera during exposure breaks
the constant-direction assumption.

## During-exposure rotation

A change of camera direction breaks affine intersection motion; a
change of plate orientation also breaks constant angular transport.
[Rotation probe](rotation.h): use a 0.035 or 0.15 rad yaw sweep alongside
the translation, add a .004 slope sweep to the middle plate and keep the
thin moving source and shifted marking. 18 consecutive positions ×
three fixed site indices (1,7,12). All motion is prescribed, and no
product integrates a reconstructed pixel or an engine shutter.

For each interface **sequence**, propagate two or three knot rays over
a shutter subinterval, even if an earlier marking would have blocked
one of them. Interpolate the **signed distances to events** (squared
distance minus radius squared for disks) with linear or quadratic
polynomials and solve the transition times. Split there, classify
interior points against the interpolated ray position and integrate a
polynomial for Fresnel throughput on the surviving time intervals.
This is not guaranteed to catch all topology changes: the classification
and fitted disk equation need not agree, extrapolated knots can leave
the model, and orientation changes large enough to introduce TIR or
reverse axial order invalidate the probe. The small-slope study is
not a prescription for clamping angles or shipping a fallback.

The reference is a 16-piece quadratic sweep without throughput cuts.
Compare to eight pieces, also without cuts, and on site 7 to an
independent 8,191-midpoint world Snell traversal using the 1e−7
throughput cutoff. All other methods (including the 8 and 64 point
arms) have that same cutoff. For a bundle, stop only when **all**
knot weights are below it. Unlike the fixed-normal case, a knot-only
test does not bound the interior. All approximations need distinct
numerical identities.

[Rotation measurements](rotation.txt) at e052910e6, `build` and `rotation`.
The fast yaw result shows why interpolation of *trajectories* is worth
studying instead of interpolating sampled colours. It also reveals a
failure not resolved by simply doubling the interval count.

| Method vs reference | .035 packed RMS / peak | .15 packed RMS / peak | .15 adjacent RMS |
|---|---:|---:|---:|
| 8 points | 69.11 / 142.47 | 65.60 / 116.31 | 57.50 |
| 64 points | 36.94 / 124.52 | 44.60 / 106.61 | 52.69 |
| Linear event fit | 9.06 / 42.24 | 12.23 / 53.29 | 14.96 |
| Quadratic, one interval | .192 / .816 | 5.11 / 23.17 | 7.58 |
| Quadratic, two | .079 / .577 | 1.67 / 7.16 | 2.34 |
| Quadratic, four | 0 / 0 | 1.00 / 7.16 | 1.46 |
| Quadratic, eight | 0 / 0 | .157 / .577 | .229 |
| 8191 points (18 checks only) | .192 / .577 | .333 / .577 | .485 |

At .15 rad, eight-piece cutoff takes 489,816 recursive calls and
1,117,053 knot evaluations, 825,657 boundary tests and 46,117 split
events. Removing the cutoff: 16,599,606 knot evaluations, no change
in the displayed RMS or peak. 64 direct steps take 3,093,532 recursive
visits; eight take 386,106. One call vs several knot evaluations is not
one common unit of work. None of these counts measures wall time or
GPU divergence. The 16-piece fit is a convergence control, not a
proof. The independent dense comparison should be read alongside it.

### What caused the 7.16-code miss?

**Intersect the fitted trajectory, not a separately fitted distance.**
At ca7286ce6, [disk solver](disk.h), [controlled comparison](compare.h),
[observations](disk.txt), jobs `build`, `mismatch` (expected exit 1),
`circle`. For a quadratic trajectory x(t), squared distance to a disk
centre is quartic. Three sampled distances followed by a quadratic fit
can report no intersection despite two visits: x=t²−.25, y=0, unit
half-interval, radius .1. The fitted scalar misses 0.408619 of time;
using the actual quartic recovered that measure. Bound the restricted
trajectory using its quadratic Bézier hull, reject wholly inside/outside
boxes, split the remaining polynomial at derivative roots and bisect
sign changes. This numerical solver is not an exact predicate for nearly
multiple roots. Number of motion knots held fixed within each pair.

| .15 rad yaw, 54 exposures | Original RMS / peak | Consistent RMS / peak | Corrected adjacent RMS |
|---|---:|---:|---:|
| Two pieces | 1.667 / 7.165 | .136 / .577 | .198 |
| Four | 1.003 / 7.165 | .111 / .577 | .162 |
| Eight | .157 / .577 | .111 / .577 | .162 |

Here the reference is **also** corrected, sixteen uncut pieces. At the
worst original four-piece position (frame index 12, site 7), the old
fit missed by 7.165 codes against **65,537 independent world samples**.
Corrected four and sixteen pieces matched those packed values, as did
16,381 world samples. Both high-rate point checks used the same 1e−7
throughput cutoff as before. No general sub-code guarantee.

The held-out track uses different sites (2,5,15), original marking and
negative yaw sweep −.127 rad. Four-piece RMS .157→.136, peak .577 in
both. At its worst original position the 16,381- and 65,537-point checks
themselves differed by .577. Corrected four differed by the same amount;
corrected sixteen matched. Increasing the number of pieces does not
monotonically improve the rounded peak: corrected eight peaked at .816.

For the original four-piece track charge 680,442 knot visits, 461,688
other boundary tests and 41,076 disk box checks. 1,049 needed the full
root search with 62,170 polynomial evaluations. Two pieces reduced knot
visits to 466,236 but took 66,592 polynomial evaluations over 951 solves.
These calls have very different costs, including nested recursion and
temporary arrays. The experiment measures **work and visibility error**,
not a speedup. Repeated equivalent directions are not required for this
arm. Fixed interface order, specular transport, planar surfaces, simple
mask boundaries and piecewise constant radiance are.
