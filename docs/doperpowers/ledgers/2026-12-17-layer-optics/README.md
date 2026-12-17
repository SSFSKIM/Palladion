# Reflection and refraction through moving layered glass

Private CPU numerical experiment, not Tier 1 alpha blending or a proposed
change to render keys. [Source](glass.cpp). Entering glass splits the ray.
Keeping only the transmitted branch loses front-side reflections. Limiting
depth can preserve the direct view yet lose an intense, delayed ghost on
motion. Can distinct branch histories end up asking exactly the same
radiance question? If so, keep the graph of questions, not yesterday's
radiances.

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
