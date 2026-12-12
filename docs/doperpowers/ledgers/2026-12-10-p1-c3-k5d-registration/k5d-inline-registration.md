<!-- K5.d's registration as committed on c3/v7-m3-probe at probe/k5d-inline-registration.md: 4fa907c14 (the registration) and 29212703b (amendment 1), each read by C1 before the code it governs. -->
# K5.d: every overlay draw lands where float64 puts it (registration)

Read by C1 on 2026-12-10 and committed on C3's word, before any new code is measured. Registered before any code of the design exists. No criterion is
reworded after results; a criterion that fails is reported with its figure.

Under test: the snapshot writer's 2D overlay draws (`cpp/eval/src/frame_snapshot.cpp`), end to end
through Tier 0's CPU mirror. The measurement is `K5dPhaseA.*` in `cpp/eval/tests/lattice_lines_test.cpp`
on branch `c3/v7-inline-f64` (run with `K5D_PROBE=1`), committed at ab2193f9, 219d5862, abf202eb and
3b76d54d, measurement code only, on c9613c19.

Scope: 2D draws in the overlay (Screen embedding) only. Card draws, 2D content on a plane in the
world that Tier 1 draws, are not under test. Their draws are stored too, so the title must not be
read as covering them.

## The law
Every stored draw (a path resource sent by its hash, and today every evaluated path too) is placed
with an error of about **1.1e-5 px at 1080p (2.2e-5 px at 4K) per unit of `z d`**. Here `z` is the
draw's magnification (the length of a unit of local x under its world matrix). `d` is the distance,
in local units, between the visible geometry and the draw's own origin.
- For a far resource or a plot, `d` is about `|c|`, so `z d` is about `z |c|`.
- For a label, `d` is at most the label's own size.

Two narrowings cause it, and they are of the same order:
- the writer narrows local points (or Tier 0 narrows a resource's PathData doubles) and the
  transform's translation to float32;
- Tier 0 then composes and applies the transform in float32 pixels.

A stored draw holds 0.05 px while `z d` stays under about 4.5e3 (1080p) or 2.3e3 (4K). The writer's
test for "the stored form cannot hold the bound" is written on the error predicted from the draw's
own magnitudes (`z d` and its translation), never on `|c|`.

## Fixed quantities
- Frame: 128/9 by 8 units about the origin. 1080p is 1920x1080 at 135 px a unit; 4K is 3840x2160 at
  270 px a unit. Both resolutions are measured, and both are bound.
- **Bound: 0.05 px, flat, at 1080p and at 4K, for every instant with `z |c|` from 1 to 1e9**, over
  every case below that is marked bound.
- **Float64's limit, a finding stated beside the range**, from the "before" population. Its error is:
  - flat near 1e-5 px to 1e9;
  - 1.6e-4 px at 1e10;
  - 1.8e-3 px at 1e11;
  - 0.02 px at 1e12;
  - 0.13 px at 1e13 (1080p).

  Every case's `f64` reading agrees with the grid's within a factor of two. The slope is about
  1.3e-14 px per `z |c|`, so float64 crosses 0.05 px near `z |c|` = 4e12 at 1080p and 2e12 at 4K.
  The named limit is therefore **2e12 at 4K**. C1 expected about 1e11; the measurement puts it about
  20 times further out. Beyond 1e9, figures are reported, not bound.
- **Oracle (float64's placement):** a draw's double local points under its node's evaluated double
  world matrix. A resource's points are its PathData doubles; an evaluated path's are its doubles.
  The placement is computed exactly (Shewchuk expansions) and rounded once to an 80-bit long double.
  Nothing of the oracle shares code with the writer.
- **The mirror:** Tier 0's `overlay_lists` (`kFlattenTolerance`), the strip builder in `hybrid64`, and
  the CPU resolve. This is the configuration the daemon renders with: `rhi/src/preset.cpp` sets
  `tier0_mode = Hybrid64`, and `render/frame/src/frame.cpp` calls the same `overlay_lists` with the
  same tolerance. One difference: the daemon resolves on the GPU, whose kernel shares the CPU
  resolve's fixed-point functions (`render/tier0/fixed.h`). The gate's `tier0-gpu` job holds that
  identity, not this head.

## Scenes and cameras
One package per (zoom `z`, decade `k`), every node directly under the marked view group.
- `z` is in {1, 1e3, 1e6}, and `k` in 0..13.
- The feature point is `Fp = 10^k / z (0.6, -0.8)`, so `z |c|` is `10^k` within the pan.
- The camera is criterion 9's P1 pan (registration 2): 1,000 instants, centre `c0 + i (0.37, 0.23) px / z`
  (1080p px), with `c0 = Fp + (0.4, -0.3) / z`.
- Every 41st instant is sampled: 25 instants, `i = 0, 41, ..., 984`, so the feature's pixel phase
  spreads over [0, 1) in x and y. A stride of 50 or 250 is not used: it lands every instant on a half
  pixel, where Tier 0's own rounding hid a 0.08 px drift as 0.
- Plane A's grid (K5.c's anchor step) is in every package.
- The label rows use packages of the label alone (below).

## Cases
Each case's feature passes through `Fp`. `d` is given in local units.

**Drifting routes, bound** (`z d` is about `z |c|`):
- **plot h, plot v** (the evaluated-path writer): criterion 9's `ParametricCurve` through `Fp` along x
  (along y), `t` in [-1, 1] times `13 / z`. Here `d` = `|Fp|`.
- **res h, res v** (a): a Path2D resource with local points at `Fp +- 13 / z`, no transform; `d` = `|Fp|`.
- **dash h, dash s** (b): a resource line through `Fp`, half length `R = max(|Fp|, 20 / z)`, along x and
  along (1, 2). It is dashed by (0.75 p, 0.25 p) with `p = 2 R / 25`, so a dash covers `Fp`, and it is
  not cut to the view. Here `d` = `|Fp|`, and the far ends are `R` away.
- **trim h, trim s** (b): the line through `Fp` with half length `2 R`, trimmed to [0.25, 0.75].
- **tick** (c): an axis tick as `NumberLine._tick` writes one (a `Line` whose shift moved its points):
  the resource `(Fp.x, Fp.y -+ 0.1)`, no transform; `d` = `|Fp|`.

**Label rows, bound** (the label is covered: see below). The label is an Equation whose outline is
typeset by hand, filled, and placed by its translation, as the SDK places a number. Its measured edge
lies at `Fp`.
- **box**: the outline is the box (0.1, 0.05)-(0.35, 0.3), 0.25 units on a side. It is read at its left
  edge (`d` = 0.1) and its bottom edge (`d` = 0.05).
- **diamond**: the outline is the square (0.1, 0.175), (0.225, 0.05), (0.35, 0.175), (0.225, 0.3). Its
  lower-left edge is read on a row; `d` = 0.19, the distance of that edge's line from the origin. It is
  an edge no axis carries, so its far vertices move it.
- **camera rows**: `z` in {1, 1e3, 1e4, 1e5, 1e6}, own scale 1.
- **control rows**: `z = 1`, the label authored `M` times larger (its node's scale `M`, `M` in
  {1e3, 1e4, 1e5, 1e6}), so it is the same size on screen as the camera row of the same `M`.
- Each row covers decades `k` = 0..13 with `Fp = 10^k / z (0.6, -0.8)`, in a package of the label alone.
- On-screen size: the box is `0.25 z M x 135` px tall at 1080p. That is 33.75 px at magnification 1,
  33,750 px at 1e3, 3.4e5 px at 1e4, 3.4e6 px at 1e5 and 3.4e7 px at 1e6. (An earlier report gave
  33,750 px at 1e6; that is wrong, it is the 1e3 figure.)

**The disc, bound** (a curved case, added on C1's reading, 2026-12-10). It checks the cut's splitting of
a curve at the window, where an error would hide; every other drifting case is a straight segment.
- A Path2D resource: the circle of radius 0.25 about its own origin, as four cubics (kappa
  0.5522847498). It is filled and stroked (0.02 units), and translated by `Fp + (0.25, 0)`, so its
  leftmost point is at `Fp`. It is read there, on the row through `Fp`, so `d` = 0.25.
- Camera rows at `z` in {{1, 1e3, 1e4, 1e5, 1e6}}, decades and instants as the label rows, the disc
  alone in its package.
- The twin splits each cubic by de Casteljau in long double. A piece whose hull lies beyond the grown
  frame becomes its chord; any other piece is split until it spans a unit, then kept as a cubic.

**Controls, bound** (they hold today):
- **res0 h, res0 v**: (a)'s segment placed about its own origin, the node translated to `Fp`.
  `d <= 13 / z`, so `z d <= 13`.
- **grid h, grid v**: plane A's lattice line nearest `Fp` in each direction (already re-based).

**The label is covered.** From the code at c9613c19, every resource a label draws holds its PathData
doubles in its `NodePrep` (`path_data`), wherever it comes from:
- a Path2D resource (`scene.cpp`, `Preparer::source`);
- a typeset node's whole outline (`scene.cpp`, the Text/Equation case);
- each Glyph's items, choices included (`scene.cpp`, the glyph case; `scene_impl.h`, `path_data_at`).

So a label's draws reach the writer's test and its inline route through the same code as any
resource, with no new code in the typeset path, and the label takes the 0.05 px bound. A label is a
fill. Holding the diamond past `z d` of about 5e3 needs the cut to carry closed, filled outlines,
including their curves. That extends `curve_clip.*` (the cut, which part 2 of the head may extend);
it is not a route of the label's own. If the design finds the fill cut cannot be made within the
head's files, it stops and reports before any code, and the label becomes a named limit at
`z d` = 2.3e3 (4K).

**Switch crossed, bound.** If re-basing happens only where the plain form cannot hold the bound, there
are two forms and a switch between them. This case checks that the switch cannot show as a step
between frames. It is one package with the plot, res h and v, the tick, dash h and s, trim h and s,
the box and diamond labels, and the disc, all through one feature point, under two camera runs:
- **Z, a geometric zoom:** `ln z` from 0 to `ln 1e6` in 6,000 equal steps, about `c` = 10 (0.6, -0.8).
  So `z |c|` goes from 10 to 1e7, and the label's `z d` from 0.05 to 1.9e5.
- **P, a geometric pan at z = 1e3:** the centre runs along (0.6, -0.8) with `|c|` from 0.1 to 1e4 in
  6,000 equal steps of `ln |c|`. So `z |c|` goes from 100 to 1e7.

Every instant is checked. Two criteria apply:
- each case's mirror reading is within 0.05 px of its twin at both resolutions;
- for each draw, its two forms (plain and re-based, forced by a test-only switch in the writer, as
  `set_clip_reuse` is) agree within 0.05 px through the mirror at both resolutions, at every instant
  where the writer's predicted error lies within a factor of 4 of its threshold.

## Measured and what passes
1. **Bound.** Each bound case's mirror reading, against its twin drawn alone, is at most 0.05 px at
   1080p and at 4K, at every sampled instant with `z |c| <= 1e9`.
   - Twin: the case's draw with its geometry replaced by float64's placement, cut in long double to
     the frame grown by one unit, and written in frame units under the identity.
   - A line is read by its coverage centroid along the row or column, within 200 px (1080p; 400 px at
     4K) of the twin's (criterion 9's reading). A sloped line's offset is taken perpendicular to it.
   - An edge is read by its coverage summed across it, over `min(40 px, 0.45 x` the outline's width
     on that row) at 1080p (doubled at 4K).
   - A reading lost (no coverage within the window) fails.
2. **Switch crossed:** as stated in that case.
3. **Purity.** A draw's bytes are a pure function of that step's values. Every sampled instant's
   snapshot is byte-identical evaluated forward, in reverse order, and from a fresh evaluator
   (criterion 5's form), in every package above.
4. **Nothing else moves (binding):**
   - no package of the five supported examples (`examples/SUPPORTED`) changes;
   - `replay` against trunk moves 0 frames on mac and on l4;
   - camera_pixels is under a view group, and every one of its frames stays on the plain form. The
     test counts the draws the writer re-bases in each of its frames and asserts 0.
5. **Reported, not bound:**
   - the outline reading: the case's float32 geometry applied exactly, against the twin, in 1080p px;
     a collapsed line (its float32 points equal) is reported as collapsed;
   - the f64 reading: the twin, or the grid's snapshot geometry, against the scene's declared doubles
     in real arithmetic under the camera;
   - every figure beyond `z |c|` = 1e9;
   - the writer's time per snapshot for the five supported examples, with its spread over runs,
     before and after, on the same host and build type (below).

## Before: c9613c19, no engine change
Measured on palladion-cpu on 2026-12-10.

**Drifting routes, controls and grid.** 42 packages of 25 instants (1,050 instants). Each probe and its
twin were drawn alone at both resolutions: 54,600 mirror renders, 880 s. Each figure is the worst over
the three zooms and the 25 instants of a decade, in px: the mirror at its own resolution, the outline
and f64 in 1080p px. A "-" means no reading: a mirror reading lost past its window, or an outline that
collapsed.

| case | reading | 1e0 | 1e1 | 1e2 | 1e3 | 1e4 | 1e5 | 1e6 | 1e7 | 1e8 | 1e9 | 1e10 | 1e11 | 1e12 | 1e13 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| plot h | mirror 1080p | 0.0071 | 0.0071 | 0.0071 | 0.01 | 0.094 | 0.77 | 11 | 1.2e+02 | - | - | - | - | - | - |
| plot h | mirror 4K | 0.0085 | 0.0085 | 0.0085 | 0.018 | 0.17 | 1.6 | 22 | 2.3e+02 | - | - | - | - | - | - |
| plot h | outline | 6.2e-06 | 8.3e-05 | 0.00077 | 0.0068 | 0.084 | 0.75 | 5.4 | 33 | 1.9e+02 | - | - | 1.9e+02 | - | - |
| plot h | f64 | 2.7e-14 | 1.8e-13 | 1.3e-12 | 1.5e-11 | 5.9e-11 | 1.9e-09 | 1.4e-08 | 7.8e-08 | 1.3e-06 | 1.4e-05 | 0.00011 | 0.0012 | 0.014 | 0.11 |
| plot v | mirror 1080p | 0.0095 | 0.0095 | 0.0095 | 0.014 | 0.059 | 0.45 | 6 | 44 | 1.9e+02 | - | - | - | - | - |
| plot v | mirror 4K | 0.0085 | 0.0085 | 0.0085 | 0.018 | 0.11 | 0.87 | 12 | 88 | 3.9e+02 | - | - | - | - | - |
| plot v | outline | 1.8e-05 | 9.2e-05 | 0.00045 | 0.0075 | 0.039 | 0.44 | 6.6 | 34 | 2.7e+02 | - | - | - | - | - |
| plot v | f64 | 5.1e-14 | 1.6e-13 | 8.9e-13 | 1.2e-11 | 1e-10 | 8.1e-10 | 1.2e-08 | 1.2e-07 | 6.8e-07 | 5.8e-06 | 9.5e-05 | 0.00078 | 0.014 | 0.087 |
| res h | mirror 1080p | 0 | 0 | 0.0023 | 0.0087 | 0.087 | 0.77 | 11 | 1.2e+02 | - | - | - | - | - | - |
| res h | mirror 4K | 0 | 0.0021 | 0.0044 | 0.013 | 0.18 | 1.6 | 22 | 2.3e+02 | - | - | - | - | - | - |
| res h | outline | 6.2e-06 | 8.3e-05 | 0.00077 | 0.0068 | 0.084 | 0.75 | 5.4 | 33 | 1.9e+02 | - | - | 1.9e+02 | - | - |
| res h | f64 | 2.7e-14 | 1.8e-13 | 1.3e-12 | 1.5e-11 | 5.9e-11 | 1.9e-09 | 1.4e-08 | 7.8e-08 | 1.3e-06 | 1.4e-05 | 0.00011 | 0.0012 | 0.014 | 0.11 |
| res v | mirror 1080p | 0 | 0.0019 | 0.0026 | 0.0087 | 0.054 | 0.45 | 6 | 44 | 1.9e+02 | - | - | - | - | - |
| res v | mirror 4K | 0 | 0 | 0.0036 | 0.013 | 0.11 | 0.87 | 12 | 88 | 3.9e+02 | - | - | - | - | - |
| res v | outline | 1.8e-05 | 9.2e-05 | 0.00045 | 0.0075 | 0.039 | 0.44 | 6.6 | 34 | 2.7e+02 | - | - | - | - | - |
| res v | f64 | 5.1e-14 | 1.6e-13 | 8.9e-13 | 1.2e-11 | 1e-10 | 8.1e-10 | 1.2e-08 | 1.2e-07 | 6.8e-07 | 5.8e-06 | 9.5e-05 | 0.00078 | 0.014 | 0.087 |
| res0 h | mirror 1080p | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0.0071 | 0.0071 | 0.0071 | 0.0071 | 0.0069 | 0.0065 | 0.0095 |
| res0 h | mirror 4K | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0.0085 | 0.0085 | 0.0085 | 0.0085 | 0.0085 | 0.0091 | 0.012 |
| res0 h | outline | 7.5e-06 | 7.5e-06 | 7.5e-06 | 7.5e-06 | 7.5e-06 | 7.5e-06 | 7.5e-06 | 7.5e-06 | 8e-06 | 0 | 0 | 0 | 0 | 0 |
| res0 h | f64 | 3.1e-14 | 2e-13 | 1.4e-12 | 9e-12 | 7.9e-11 | 2.1e-09 | 2e-08 | 7.8e-08 | 1.3e-06 | 1.4e-05 | 0.00011 | 0.0012 | 0.014 | 0.11 |
| res0 v | mirror 1080p | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0.0095 | 0.0095 | 0.0095 | 0.0095 | 0.0068 | 0.0066 | 0.0071 |
| res0 v | mirror 4K | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 0.0085 | 0.0085 | 0.0085 | 0.0085 | 0.0085 | 0.0094 | 0.0094 |
| res0 v | outline | 1.6e-05 | 1.6e-05 | 1.6e-05 | 1.6e-05 | 1.6e-05 | 1.6e-05 | 1.6e-05 | 1.6e-05 | 1.6e-05 | 1.6e-05 | 0 | 0 | 0 | 0 |
| res0 v | f64 | 7e-14 | 1.4e-13 | 7.8e-13 | 1.2e-11 | 1e-10 | 9.3e-10 | 9.1e-09 | 1.2e-07 | 6.8e-07 | 5.8e-06 | 9.5e-05 | 0.00078 | 0.014 | 0.087 |
| dash h | mirror 1080p | 0 | 0 | 0.0023 | 0.0087 | 0.087 | 0.77 | 11 | 1.2e+02 | - | - | - | - | - | - |
| dash h | mirror 4K | 0 | 0.0021 | 0.0044 | 0.013 | 0.18 | 1.6 | 22 | 2.3e+02 | - | - | - | - | - | - |
| dash h | outline | 6.2e-06 | 8.3e-05 | 0.00077 | 0.0068 | 0.084 | 0.75 | 5.4 | 33 | 1.9e+02 | 1.9e+02 | 1.9e+02 | 1.9e+02 | 2.2e+06 | 4.4e+06 |
| dash h | f64 | 2.7e-14 | 1.8e-13 | 1.3e-12 | 1.5e-11 | 5.9e-11 | 1.9e-09 | 1.4e-08 | 7.8e-08 | 1.3e-06 | 1.4e-05 | 0.00011 | 0.0012 | 0.014 | 0.11 |
| dash s | mirror 1080p | 0 | 0.002 | 0.0036 | 0.007 | 0.11 | 0.92 | 11 | 90 | - | - | - | - | - | - |
| dash s | mirror 4K | 0 | 0 | 0.0056 | 0.015 | 0.22 | 1.8 | 21 | 1.8e+02 | - | - | - | - | - | - |
| dash s | outline | 1.5e-05 | 6.2e-05 | 0.00064 | 0.008 | 0.061 | 0.67 | 8.7 | 59 | 2.8e+02 | 3.7e+03 | 2e+04 | 2.5e+05 | 5.7e+06 | 3.1e+07 |
| dash s | f64 | 4.7e-14 | 1.5e-13 | 9.8e-13 | 1.7e-11 | 1.1e-10 | 1.3e-09 | 2.2e-08 | 1.3e-07 | 8.4e-07 | 1.3e-05 | 0.00012 | 0.00092 | 0.011 | 0.13 |
| trim h | mirror 1080p | 0 | 0 | 0.0023 | 0.0087 | 0.087 | 0.77 | 11 | 1.2e+02 | - | - | - | - | - | - |
| trim h | mirror 4K | 0 | 0.0021 | 0.0044 | 0.013 | 0.18 | 1.6 | 22 | 2.3e+02 | - | - | - | - | - | - |
| trim h | outline | 6.2e-06 | 8.3e-05 | 0.00077 | 0.0068 | 0.084 | 0.75 | 5.4 | 33 | 1.9e+02 | 1.9e+02 | 1.9e+02 | 1.9e+02 | 2.2e+06 | 4.4e+06 |
| trim h | f64 | 2.7e-14 | 1.8e-13 | 1.3e-12 | 1.5e-11 | 5.9e-11 | 1.9e-09 | 1.4e-08 | 7.8e-08 | 1.3e-06 | 1.4e-05 | 0.00011 | 0.0012 | 0.014 | 0.11 |
| trim s | mirror 1080p | 0.0023 | 0.0023 | 0.0023 | 0.016 | 0.18 | 1.1 | - | - | - | - | - | - | - | - |
| trim s | mirror 4K | 0.0018 | 0 | 0.0021 | 0.029 | 0.36 | 2.1 | - | - | - | - | - | - | - | - |
| trim s | outline | 5.4e-05 | 7e-05 | 0.00053 | 0.0087 | 0.078 | 0.56 | 9.2 | 86 | 3.1e+02 | 4.1e+03 | 2.8e+04 | 2.5e+05 | 8.2e+06 | 1.3e+07 |
| trim s | f64 | 4.7e-14 | 2.4e-13 | 3.5e-12 | 9.8e-12 | 1.1e-10 | 3.4e-09 | 1.2e-08 | 1.3e-07 | 2.6e-06 | 7.9e-06 | 8.2e-05 | 0.0026 | 0.014 | 0.099 |
| tick | mirror 1080p | 0 | 0.0019 | 0.0026 | 0.0087 | 0.054 | 0.45 | 6 | 44 | 1.9e+02 | - | - | - | - | - |
| tick | mirror 4K | 0 | 0 | 0.0036 | 0.013 | 0.11 | 0.87 | 12 | 88 | 3.9e+02 | - | - | - | - | - |
| tick | outline | 1.8e-05 | 9.2e-05 | 0.00045 | 0.0075 | 0.039 | 0.44 | 6.6 | 34 | 2.7e+02 | 4.2e+02 | 4.2e+02 | 2.8e+05 | 3.9e+06 | - |
| tick | f64 | 5.1e-14 | 1.6e-13 | 8.9e-13 | 1.2e-11 | 1e-10 | 8.1e-10 | 1.2e-08 | 1.2e-07 | 6.8e-07 | 5.8e-06 | 9.5e-05 | 0.00078 | 0.014 | 0.087 |
| label left | mirror 1080p | 0.98 | 0.98 | 0.98 | 0.98 | 0.98 | 0.98 | 0.98 | 0.98 | 0.98 | 0.98 | 0.98 | 0.98 | 0.98 | 0.92 |
| label left | mirror 4K | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 2 | 1.8 |
| label left | outline | 0.71 | 0.71 | 0.71 | 0.71 | 0.71 | 0.71 | 0.71 | 0.71 | 0.71 | 0.71 | 0.71 | 0.71 | 0.71 | 0.73 |
| label left | f64 | 1.7e-09 | 9.8e-10 | 1.1e-09 | 1.3e-09 | 9.2e-10 | 1.6e-09 | 1.2e-08 | 1.7e-07 | 8.8e-07 | 4.7e-06 | 0.00015 | 0.00058 | 0.017 | 0.14 |
| label bottom | mirror 1080p | 0.48 | 0.48 | 0.48 | 0.48 | 0.48 | 0.48 | 0.48 | 0.48 | 0.48 | 0.48 | 0.48 | 0.48 | 0.49 | 0.51 |
| label bottom | mirror 4K | 0.96 | 0.96 | 0.96 | 0.96 | 0.96 | 0.96 | 0.96 | 0.96 | 0.96 | 0.96 | 0.96 | 0.96 | 0.98 | 1 |
| label bottom | outline | 0.36 | 0.36 | 0.36 | 0.36 | 0.36 | 0.36 | 0.36 | 0.36 | 0.36 | 0.36 | 0.36 | 0.36 | 0.35 | 0.36 |
| label bottom | f64 | 6.7e-10 | 8.6e-10 | 4.6e-10 | 7.2e-10 | 7.7e-10 | 2.5e-09 | 1.3e-08 | 1.1e-07 | 1.3e-06 | 2e-05 | 0.00012 | 0.0016 | 0.021 | 0.14 |
| grid h (anchor) | outline | 7.7e-06 | 7.5e-06 | 7.5e-06 | 7.5e-06 | 7.5e-06 | 7.5e-06 | 7.5e-06 | 7.6e-06 | 9e-06 | 2.1e-05 | 0.00016 | 0.0018 | 0.02 | 0.13 |
| grid h (anchor) | f64 | 7.7e-06 | 7.5e-06 | 7.5e-06 | 7.5e-06 | 7.5e-06 | 7.5e-06 | 7.5e-06 | 7.6e-06 | 9e-06 | 2.1e-05 | 0.00016 | 0.0018 | 0.02 | 0.13 |
| grid v (anchor) | outline | 1.5e-05 | 1.6e-05 | 1.6e-05 | 1.6e-05 | 1.6e-05 | 1.6e-05 | 1.6e-05 | 1.6e-05 | 1.6e-05 | 2.2e-05 | 0.00013 | 0.0012 | 0.017 | 0.13 |
| grid v (anchor) | f64 | 1.5e-05 | 1.6e-05 | 1.6e-05 | 1.6e-05 | 1.6e-05 | 1.6e-05 | 1.6e-05 | 1.6e-05 | 1.6e-05 | 2.2e-05 | 0.00013 | 0.0012 | 0.017 | 0.13 |

- **Drifting routes.** Every one is first over 0.05 px at `z |c|` = 1e4. The mirror slope is about
  1.1e-5 px per `z |c|` at 1080p (2.2e-5 at 4K); the outline alone is 5e-6 to 9e-6. The plot and the
  far resource read identically.
- **Sloped lines not cut to the view.** Past 1e7 they also tilt, because their far ends are narrowed:
  the outline is 3.7e3 px off at 1e9 and 3e7 px at 1e13. The trimmed sloped line is lost from the
  mirror from 1e6.
- **The mirror's floor.** A twin against a near-identical draw reads up to 0.0095 px (1080p) and
  0.012 px (4K).
- **Criterion 9's 15.37 px is confirmed.** With `M3_MIRROR_EVERY=1`, P1 1000x about c1000, 1,000
  instants: the mirror reads 15.3663 px, the outline 15.33 px, worst slope 1.53e-5 px per `z |c|`.
  This probe's plot reads 11 px at 1e6 over its 25 instants.

**Label rows.** The box (two edges) and the diamond, 9 rows x 14 decades x 25 instants each:
444 s (box) and 212 s (diamond). Each figure is the worst over decades 1e0..1e12; 1e13 is past
float64's limit. The figures do not depend on `|c|`. The control rows match their camera rows to the
digit, so the drift comes from the magnification of a stored path, not from the view group. Every
row follows the law (1.1e-5 px per `z d` at 1080p), with no other term.

| edge (d) | row | z | own scale | z·d | box on screen (px, 1080p) | predicted 1.1e-5 z·d | mirror 1080p | mirror 4K | outline |
|---|---|---|---|---|---|---|---|---|---|
| label left (0.1) | camera z 1 | 1 | 1 | 0.1 | 33.8 | 1.1e-06 | 0.0039 | 0 | 1.6e-05 |
| label left (0.1) | camera z 1e3 | 1000 | 1 | 100 | 3.38e+04 | 0.0011 | 0.0039 | 0.0039 | 0.00072 |
| label left (0.1) | camera z 1e4 | 10000 | 1 | 1e+03 | 3.38e+05 | 0.011 | 0.012 | 0.024 | 0.0061 |
| label left (0.1) | camera z 1e5 | 100000 | 1 | 1e+04 | 3.38e+06 | 0.11 | 0.12 | 0.24 | 0.083 |
| label left (0.1) | camera z 1e6 | 1e+06 | 1 | 1e+05 | 3.38e+07 | 1.1 | 0.98 | 2 | 0.71 |
| label left (0.1) | control M 1e3 | 1 | 1000 | 100 | 3.38e+04 | 0.0011 | 0.0039 | 0.0039 | 0.00072 |
| label left (0.1) | control M 1e4 | 1 | 10000 | 1e+03 | 3.38e+05 | 0.011 | 0.012 | 0.024 | 0.0061 |
| label left (0.1) | control M 1e5 | 1 | 100000 | 1e+04 | 3.38e+06 | 0.11 | 0.12 | 0.24 | 0.083 |
| label left (0.1) | control M 1e6 | 1 | 1e+06 | 1e+05 | 3.38e+07 | 1.1 | 0.98 | 2 | 0.71 |
| label bottom (0.05) | camera z 1 | 1 | 1 | 0.05 | 33.8 | 5.5e-07 | 0 | 0.0039 | 8.1e-06 |
| label bottom (0.05) | camera z 1e3 | 1000 | 1 | 50 | 3.38e+04 | 0.00055 | 0.0039 | 0.0039 | 0.00036 |
| label bottom (0.05) | camera z 1e4 | 10000 | 1 | 500 | 3.38e+05 | 0.0055 | 0.0078 | 0.012 | 0.0031 |
| label bottom (0.05) | camera z 1e5 | 100000 | 1 | 5e+03 | 3.38e+06 | 0.055 | 0.059 | 0.11 | 0.043 |
| label bottom (0.05) | camera z 1e6 | 1e+06 | 1 | 5e+04 | 3.38e+07 | 0.55 | 0.49 | 0.98 | 0.36 |
| label bottom (0.05) | control M 1e3 | 1 | 1000 | 50 | 3.38e+04 | 0.00055 | 0.0039 | 0.0039 | 0.00036 |
| label bottom (0.05) | control M 1e4 | 1 | 10000 | 500 | 3.38e+05 | 0.0055 | 0.0078 | 0.012 | 0.0031 |
| label bottom (0.05) | control M 1e5 | 1 | 100000 | 5e+03 | 3.38e+06 | 0.055 | 0.059 | 0.11 | 0.043 |
| label bottom (0.05) | control M 1e6 | 1 | 1e+06 | 5e+04 | 3.38e+07 | 0.55 | 0.49 | 0.98 | 0.36 |
| diamond edge (0.19) | camera z 1 | 1 | 1 | 0.19 | 33.8 | 2.1e-06 | 0 | 0 | 1.3e-05 |
| diamond edge (0.19) | camera z 1e3 | 1000 | 1 | 190 | 3.38e+04 | 0.0021 | 0.0078 | 0.0039 | 0.0013 |
| diamond edge (0.19) | camera z 1e4 | 10000 | 1 | 1.9e+03 | 3.38e+05 | 0.021 | 0.024 | 0.039 | 0.015 |
| diamond edge (0.19) | camera z 1e5 | 100000 | 1 | 1.9e+04 | 3.38e+06 | 0.21 | 0.19 | 0.37 | 0.1 |
| diamond edge (0.19) | camera z 1e6 | 1e+06 | 1 | 1.9e+05 | 3.38e+07 | 2.1 | 1.9 | 3.8 | 1.2 |
| diamond edge (0.19) | control M 1e3 | 1 | 1000 | 190 | 3.38e+04 | 0.0021 | 0.0078 | 0.0039 | 0.0012 |
| diamond edge (0.19) | control M 1e4 | 1 | 10000 | 1.9e+03 | 3.38e+05 | 0.021 | 0.024 | 0.039 | 0.015 |
| diamond edge (0.19) | control M 1e5 | 1 | 100000 | 1.9e+04 | 3.38e+06 | 0.21 | 0.19 | 0.38 | 0.11 |
| diamond edge (0.19) | control M 1e6 | 1 | 1e+06 | 1.9e+05 | 3.38e+07 | 2.1 | 1.9 | 3.8 | 1.2 |


**The disc.** 5 rows x 14 decades x 25 instants, 114 s. Each figure is the worst over decades
1e0..1e12. It follows the law. Its floor at 1e3 (0.016 px) is the curve's: the twin is split into
pieces that Tier 0 flattens differently from the whole cubic.

| edge (d) | z | z·d | disc on screen (px across, 1080p) | predicted 1.1e-5 z·d | mirror 1080p | mirror 4K | outline | f64 |
|---|---|---|---|---|---|---|---|---|
| disc (0.25) | 1 | 0.25 | 67.5 | 2.8e-06 | 0 | 0 | 1.6e-05 | 0.0077 |
| disc (0.25) | 1e3 | 250 | 6.75e+04 | 0.0028 | 0.016 | 0.016 | 0.001 | 0.014 |
| disc (0.25) | 1e4 | 2.5e+03 | 6.75e+05 | 0.028 | 0.035 | 0.063 | 0.016 | 0.0081 |
| disc (0.25) | 1e5 | 2.5e+04 | 6.75e+06 | 0.28 | 0.22 | 0.43 | 0.13 | 0.011 |
| disc (0.25) | 1e6 | 2.5e+05 | 6.75e+07 | 2.8 | 2.7 | 5.4 | 1 | 0.011 |

**The writer's time per snapshot, before** (reported).
- Host and build: palladion-cpu, the `release` preset, at 3b76d54d (engine c9613c19). The "after" is
  taken on the same host and build.
- Method: each example's package is built by its own script (`--build`). `pld-ir keys <package>`
  then evaluates every frame at one shutter step: the snapshot, plus its section hashes.
- Each figure is the wall time of a whole run, less the median of five one-frame runs (the
  process's fixed start), divided by the remaining frames. Seven runs each. The load average was
  6.4 to 11.7 on a 32-core host.

| example | frames | median ms per frame | min | max |
|---|---|---|---|---|
| foundation_seams | 1696 | 0.0489 | 0.0482 | 0.0501 |
| expr_surface | 540 | 0.0105 | 0.0104 | 0.0110 |
| vertex_form | 522 | 0.0616 | 0.0610 | 0.0630 |
| circle_area | 331 | 0.0091 | 0.0087 | 0.0099 |
| camera_pixels | 180 | 0.0175 | 0.0172 | 0.0190 |
