<!-- K5.d's registration as committed on c3/v7-m3-probe at probe/k5d-inline-registration-amendment-1.md: 4fa907c14 (the registration) and 29212703b (amendment 1), each read by C1 before the code it governs. -->
# Amendment 1 to `probe/k5d-inline-registration.md`

Read by C1 on 2026-12-11 with no change, and committed beside the registration before any engine
code exists. The registration is read with it: where the two differ, this amendment holds.

**Why amended, and why this is not rewording after results.** No result of the design exists: no
engine code is written, and the only figures are the before-figures on c9613c19. Both changes come
from C3's reading of the design (2026-12-11):
1. The switch-crossing criterion named its band by "the writer's predicted error within a factor of
   4 of its threshold". The design's switch is `m > M0` (M0 = 2^10 frame units). A flip happens only
   where `m` crosses `M0`. Above `M0` the writer never uses the plain form, so comparing the forms far
   above it tests a form that never ships; the band that matters is where the plain form does ship,
   at its worst, and the instants just past the flip.
2. The cut is new at the view's edge, and no registered case reads a pixel there: every case reads
   near `Fp`, within the frame. A border case reads where a cut end, a cap, or a fill's replaced edge
   would show if the box were too small.

## 1. The switch crossing: new wording of its second criterion

Replaces "at every instant where the writer's predicted error lies within a factor of 4 of its
threshold" with:

> at every instant where the draw's magnitude `m` lies in `[M0 / 4, M0]`, and at every instant where
> it lies in `(M0, 1.05 M0]`. `m` is the quantity the writer switches on:
> `m = max_i ( sum_k |A_ik| P_k + |t_i| )` in frame units, `A` and `t` the draw's 2D world linear
> part and translation, `P_k` the largest `|p_k|` over the local bounds of the geometry the plain form
> would write; `M0 = 2^10`. The Z and P runs step `ln m` by about 0.2% per instant, so the upper
> band holds about 20 instants per draw per run and the lower band about 700.

The first criterion (each case within 0.05 px of its twin at every instant) is unchanged.

## 2. A new bound case: the border

Added to "Cases", after the disc:

> **The border, bound** (added on C3's reading, 2026-12-11). It checks the cut at the view's edge.
> - Two Path2D resources in absolute points (the far form, so `d = |Fp|`), with `u = (1, 2) / sqrt 5`
>   and `h = 20 / z`:
>   - a line from `Fp - h u` to `Fp + h u`, stroked (0.02 units), not filled;
>   - a triangle `Fp - h u`, `Fp + h u`, `Fp + h u + (2h, 0)`, filled, not stroked. Its edge along
>     `u` passes through `Fp`; its interior lies to that edge's right on both rows read.
>   Each reaches 20 frame units beyond `Fp` along `u`, so both cross the view's top and bottom edges
>   at every instant and both are cut wherever the box is smaller than that.
> - Each is read on the frame's top row of pixels and on its bottom row (rows 1 and `H - 2` at each
>   resolution), where its edge along `u` crosses that row: the line by its coverage centroid within
>   200 px (400 px at 4K), the fill by its coverage summed over 40 px each side (80 px at 4K); both
>   offsets taken perpendicular to `u`.
> - Twins: the line cut by Liang-Barsky, the triangle by Sutherland-Hodgman, both in long double to
>   the frame grown by one unit, written in frame units under the identity.
> - Population: `z` in {1, 1e3, 1e6}, decades 0..13 (`|Fp| = 10^d / z`), 25 instants each (every
>   41st of the P1 pan), as the drifting routes.

Criterion 1 (bound) applies to it as to every bound case.

## 3. Before-figures for the border case (c9613c19 + measurement code, no engine change)

Measured on palladion-cpu, 2026-12-11, `K5dPhaseA.BorderByMagnification` at b9b6fe78 on
c3/v7-inline-f64. 42 packages of 25 instants, 272 s. Each figure is the worst over the three zooms
and the 25 instants of a decade, in px: the mirror at its own resolution, the outline and f64 in
1080p px. "-" is no reading: a mirror reading lost past its window, or an outline whose line
collapsed (float32 points equal). The fill's mirror reading saturates near its 40 px window (80 at
4K) from 1e7. The fill's outline and f64 rows read the same edge as the line's, so they repeat it.

| case | reading | 1e0 | 1e1 | 1e2 | 1e3 | 1e4 | 1e5 | 1e6 | 1e7 | 1e8 | 1e9 | 1e10 | 1e11 | 1e12 | 1e13 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| border line top | mirror 1080p | 0 | 0 | 0.0022 | 0.007 | 0.1 | 0.62 | 9.5 | 61 | 92 (lost 15) | - | - | - | - | - |
| border line top | mirror 4K | 0.0017 | 0.0017 | 0.0021 | 0.015 | 0.2 | 1.2 | 19 | 1.2e+02 | 1.8e+02 (lost 15) | - | - | - | - | - |
| border line top | outline | 5.4e-05 | 6.5e-05 | 0.00067 | 0.008 | 0.05 | 0.67 | 8 | 47 | 2.8e+02 | - | - | - | - | - |
| border line top | f64 | 4.7e-14 | 1.5e-13 | 9.8e-13 | 1e-11 | 1.1e-10 | 1.3e-09 | 1.5e-08 | 1.3e-07 | 8.4e-07 | 7.9e-06 | 8.2e-05 | 0.00092 | 0.014 | 0.099 |
| border fill top | mirror 1080p | 0.0035 | 0 | 0.007 | 0.011 | 0.1 | 0.62 | 9.5 | 37 (lost 4) | 37 (lost 15) | - | - | - | - | - |
| border fill top | mirror 4K | 0 | 0 | 0.0035 | 0.018 | 0.2 | 1.2 | 19 | 73 (lost 4) | 73 (lost 15) | - | - | - | - | - |
| border fill top | outline | 5.4e-05 | 6.5e-05 | 0.00067 | 0.008 | 0.05 | 0.67 | 8 | 47 | 2.8e+02 | - | - | - | - | - |
| border fill top | f64 | 4.7e-14 | 1.5e-13 | 9.8e-13 | 1e-11 | 1.1e-10 | 1.3e-09 | 1.5e-08 | 1.3e-07 | 8.4e-07 | 7.9e-06 | 8.2e-05 | 0.00092 | 0.014 | 0.099 |
| border line bottom | mirror 1080p | 0.0023 | 0 | 0.0024 | 0.007 | 0.1 | 0.62 | 11 | 61 | 1.8e+02 (lost 19) | - | - | - | - | - |
| border line bottom | mirror 4K | 0.0018 | 0 | 0.002 | 0.016 | 0.2 | 1.2 | 22 | 1.2e+02 | 3.5e+02 (lost 19) | - | - | - | - | - |
| border line bottom | outline | 5.4e-05 | 7.6e-05 | 0.00057 | 0.008 | 0.043 | 0.67 | 8 | 41 | 2.8e+02 | - | - | - | - | - |
| border line bottom | f64 | 4.7e-14 | 1.5e-13 | 9.8e-13 | 1e-11 | 1.1e-10 | 1.3e-09 | 1.5e-08 | 1.3e-07 | 8.4e-07 | 7.9e-06 | 8.2e-05 | 0.00092 | 0.014 | 0.099 |
| border fill bottom | mirror 1080p | 0 | 0 | 0.0035 | 0.007 | 0.1 | 0.62 | 11 | 36 (lost 4) | 37 (lost 15) | - | - | - | - | - |
| border fill bottom | mirror 4K | 0.0035 | 0.0035 | 0.0035 | 0.014 | 0.2 | 1.2 | 22 | 72 (lost 4) | 72 (lost 15) | - | - | - | - | - |
| border fill bottom | outline | 5.4e-05 | 7.6e-05 | 0.00057 | 0.008 | 0.043 | 0.67 | 8 | 41 | 2.8e+02 | - | - | - | - | - |
| border fill bottom | f64 | 4.7e-14 | 1.5e-13 | 9.8e-13 | 1e-11 | 1.1e-10 | 1.3e-09 | 1.5e-08 | 1.3e-07 | 8.4e-07 | 7.9e-06 | 8.2e-05 | 0.00092 | 0.014 | 0.099 |

Today the border follows the law the in-frame cases follow: within 0.05 px through 1e3
(0.007-0.018 px), over it from 1e4 (0.1 px at 1080p, 0.2 at 4K). Nothing at the border is worse than
in the frame. f64 crosses 0.05 px only at 1e13, the named float64 limit.
