# Joint shutter and pupil without sorting times against one another

**For one flat reveal, integrate changes in slope instead of reconstructing
every ordering.** The [archived control](../aperture/joint.h) intersects
the times of two unrelated edge crossings. They can exchange order
without changing the contribution of either crossing. Only a *third edge
at that very location* can change whether a crossing matters.

This is a closed-form reference and a work bound for the strip model.
The [local solver](local.h) and [comparison](compare.cpp) at 1d80bd866
were checked on a single CPU against the [archived tracks](../aperture/track.h)
at 40b6ccb69 and [ordered control](../aperture/results.txt) at 28b195d20.
No renderer or GPU build, timing or pose convention change.

## Measured scope and falsifier

All 96 frames × nine columns (−4…4) for **each** of crossing and wide,
on their original dyadic inputs. Compared each site, not just the totals.
The comparison shares the input generator, disk moment primitives and
pointwise visible-length function. The independent part is reconstructing
the integral; this is not an independent check of the physical lens model.

| Track | Max absolute error | Errors >1e−9 without third gates | Peak without gates | Endpoint V evaluations | Jump pieces | Ordered V evaluations |
|---|---:|---:|---:|---:|---:|---:|
| Crossing | 4.61e−16 | 796/864 | .07754 | 6,932 | 1,156 | 49,628 |
| Wide | 1.42e−16 | 864/864 | .02457 | 15,880 | 2,636 | 139,716 |

The ungated calculation keeps the same endpoints but deliberately applies
each jump even when the crossing is irrelevant. Its extra polynomial
evaluations are excluded from candidate work. Its disk arguments were
already cached by the endpoint pass. The ordered counts reproduce the
archive. Per-site maxima for the local path are 25 endpoint arcs, 13
jump pieces and 26 cached disk arguments including ±1. The map is only
a sharing/counting control. No scratch allocation or hardware inference.

[Raw output](results.txt). Single translation unit (Linux, c++ -std=c++20
-O1 -Wall -Wextra -Wpedantic -fno-fast-math -ffp-contract=off compare.cpp).
The included archived main, renamed to avoid a second entry point, warns
that control reaches the end of a non-void function. It is never called;
the real main runs only the two comparisons. The archive's other tracks
and near-degenerate perturbations were not executed.

## A local formula

P is the unit pixel interval, R a white rear interval, F a black
foreground interval. Length V of P ∩ R outside F is the signal.
Each interval has fixed positive width and translates as x + vt + bu
with t in [0,1] and u the common horizontal pupil coordinate. The
uniform disk gives density ρ(u)=2 sqrt(1−u²)/π. Depth order is fixed.
At fixed u the length V is continuous piecewise linear in t. For all
interior contacts c with time τ and signed jump J in dV/dt,

    integral_0^1 V dt = (V(0,u)+V(1,u))/2 − sum_c J τ(1−τ)/2.

Subtract the linear interpolant of each hinge J(t−τ)₊ and integrate.
There is no interaction term between *different* hinge times. Give left
edges sign +1, right edges −1. For a crossing of edges i,j with distinct
speeds, let B = sign_i sign_j |v_i−v_j|. At their common x and t:

| Pair | Jump J |
|---|---|
| P,R | −B if outside F, else 0 |
| P,F | +B if inside R, else 0 |
| R,F | +B if inside P, else 0 |

Locally the product of the two signed steps integrates to a constant
minus their signed maximum edge coordinate. Its derivative changes by
−B. Multiplying by 1−F leaves that jump only where uncovered and
reverses the sign for pairs involving F. The third membership test
cannot be omitted.

For a pair, τ(u) = (x_j−x_i + (b_j−b_i)u)/(v_i−v_j).
Clip to the pupil and 0 < τ < 1. The difference of the contact x
from the third interval's left edge at τ is also affine in u. Its
inside set is one interval, its outside at most two. On each surviving
piece J is constant, and τ(1−τ) is quadratic. Dot coefficients with
differences of the three disk primitives in
[moments](../aperture/joint.h#L8). No time slices, sorting of times,
or division by a small pupil arc width to estimate curvature.

For the endpoint term, at each t=0,1 split u at pair equalities and
sort *only these endpoint roots*. Between cuts V is affine in u; one
evaluation at the ρ-weighted mean u times the arc mass suffices. Skip
zero mass. Moment values at internal cuts can be shared with the
jump integrals. This is ideal arithmetic; tiny arc differences and
nearly parallel velocities need stable evaluation or a different
reference, not blind subtraction.

## Discovery accounting

For the archive's crossing and wide tracks, the three speeds are
distinct. No triple persists along a line: the motion/pupil determinant
of F and R has magnitude at least |.875×.5−.625×1|=.1875 or
|1.5×2−1×4|=1, respectively. At isolated pupil coordinates equality
has no integral weight. There are:

- 3 interval pairs × 4 endpoint pairs = 12 contact lines;
- 24 intersections with t=0 or 1 (also the endpoint roots);
- 2³ = 8 triples of one edge from each interval. Solve each triple
  once, distribute its root to the three incident pairs. No other
  pair of time lines needs to be intersected.

This makes **44 discovery items per site**, 38,016 for 864 sites.
Even recomputing both third-edge cuts independently for every pair
gives 12+24+24 = 60, or 51,840. These are counts of equations, not
equally costly instructions. Additionally classify and clip 12 lines,
order two lists of at most 12 interior roots, integrate at most 26
endpoint arcs and 4×2+4+4 = 16 jump pieces per site. At most 32
distinct internal moment arguments if sharing roots. Only the endpoint
arcs need V evaluations (≤22,464 across 864 sites); the jumps need
≤13,824 polynomial integrals. Neither root sharing nor the discontinuous
membership decisions are free.

In the archived algorithm the bill is 15 edge checks plus
12×2+12×11/2 time comparisons = 105/site, **90,720** on each track.
It recorded 49,628 and 139,716 midpoint V evaluations respectively,
after discovering and sorting the pupil arcs, with a time sort on each
slice. Counts support eliminating discovery work in this domain, **not**
a speed claim. In particular the new worst-case count of special-function
arguments is not necessarily smaller than two per archived arc (6,448
and 14,456 arcs respectively). An early swept miss or a simpler analytic
subcase can beat either. This comparison starts with already-known
geometry and constant colours.

## Two exact controls and a falsifier

**Locked archive, f0 at pixel 0.** P=R=[0,1], so merge those two
coincident constraints first. F has left coordinate −1+2t−u and
width one. At fixed u the mean of the endpoint values is 1−|u|/2.
The contact where F aligns with P is τ=(1+u)/2 with jump +4.
The remaining interior touch, either entering or leaving, has jump
−2 and τ=|u|/2 or 1−|u|/2. Substitution gives 1/2+u²/4.
The disk mean of u² is 1/4, hence 9/16, matching the archived .5625
in both travel directions. The other eight columns have zero rear
area. Do not charge the generic three-interval formula here.

**Simultaneous contacts at different locations.** Let P=[0,1], R=[2t,1+2t],
F=[u,1+u] (reverse the pupil axis for the nearer layer). For 0<u<1,
V=(u−2t)₊. For −1<u<0 it is min((1−2t)₊,−u). Direct time integrals
are u²/4 and −u/2−u²/4. By symmetry their disk integral is
**1/(3π) = .1061032954**. The endpoint term alone is 2/(3π).
For u>0 only the R-left/F-left jump +2 at u/2 survives; for u<0
the R-left/F-right jump −2 at (1+u)/2 and R-left/P-right jump +2
at 1/2 survive. The formula gives the same two polynomials directly.

**Remove the third-interval gates** but keep endpoint integrals exact.
For u>0 this wrongly adds the R-right/F-right jump at u/2, the
R-left/P-right jump at 1/2 and R-left/F-right jump at (1+u)/2.
Writing q(s)=s(1−s), the excess subtracted is
q(u/2)+q(1/2)−q((1+u)/2)=u/2. No extra interior jumps at u<0.
The result becomes zero, losing the entire mean.

## Decision and limits

Prefer this local reference for the nondegenerate flat pair, not
unconditional independent layer filtering. Equal time velocities have
no isolated mutual time jump; keep their pupil equality in the endpoint
partition. Merge identical constraints when valid. For a persistent
triple contact, use the original ordered control rather than assigning
an arbitrary third membership. Distinct contacts at one time but
different x add independently. A depth switch that produces a jump
in **value**, as in [the shutter fixture](README.md), needs separate
time segments with one-sided endpoint values. General moving projected
edges, two pupil coordinates, nonlinear lighting and arbitrary depth
stacks are outside this count. No claim that a flat integrated mass is
enough to weight a narrow glint.
