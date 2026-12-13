# V7 plot reveal: runs for decisions 3(c) and 6 (2026-12-12)

Release: Manim CE 0.20.1 on the MacBook (`scripts/q3_release.py`, `scripts/q6_release.py`). Trunk: tree 4a1fa4e83 on
palladion-cpu (an existing checkout's `build/release` binaries, nothing built), scripts `scripts/q3_trunk.py`,
`scripts/q3_trunk_controls.py`, `scripts/q6_trunk.py`, run as `tools/env python3 <script>` with their own
`PALLADION_RUNTIME_DIR` (no daemon started; the scratch removed afterwards). Outputs in `out/`.
Plots: x^2 on x in [-2, 2] and sin on [-3, 3], both on default `Axes()`.

## 3(c) MoveAlongPath on a partly revealed plot

**Release.** The dot walks the drawn part of the curve: `MoveAlongPath` reads `path.point_from_proportion` of the
plot's points as they stand at that frame, and `Create` has cut them already.
- `play(Create(g), MoveAlongPath(d, g))`: at every frame the dot is at the partial curve's point at proportion
  rate(alpha), to 1.5e-14 px (linear and smooth, both plots). It is up to 232 px (x^2) / 198 px (sin) from the
  whole curve's point at that proportion. At alpha 0.5 it sits at x = -1.128 (x^2), a quarter of the way along.
- Reversed order, `play(MoveAlongPath(d, g), Create(g))`: the dot reads the curve as it was before this frame's
  Create step. It is up to 30-54 px from this frame's partial point, and it ends short of the curve's end: final
  dot (1.600, 2.613) against the end (1.714, 3.000), 54 px (x^2 linear).
- Create left at half (`rate_func=lambda t: 0.5*t`), then `MoveAlongPath`: the dot follows the visible half only,
  from the start to the drawn end (0, 0), on the partial curve to 1.5e-14 px. It is up to 466 px (x^2) / 347 px
  (sin) from where the whole-curve walk would put it.

**Trunk.** Every scene is refused, but by a different check from the one the note assumed. A plot is not a path
whose points Python holds (`ParametricFunction` is a `Mobject` with no `_local_points`), so `MoveAlongPath._plan`
-> `_local_curves` (movement.py:224) refuses before the trim check at movement.py:142 is reached:
`NotImplementedError: MoveAlongPath along <ParametricFunction key='plot'>: its geometry is the build's (not points
Python holds), so its curves and their lengths are not known here; move along a path`
The same refusal comes for a move along a whole plot that nothing reveals. Control: a `VMobject` built from the
plot's Manim points (`set_anchors_and_handles`) is refused by V5's trim check, `WALKS_WHOLE_PATH`, "(Create beside
it)" and "(its trim_end when the move starts is not 1.0)".

**Which is right.** The release walks the partial curve. Trunk never moves a dot along a plot, so it never shows
the whole-curve walk. The note's premise for (c), that the tracker hides the reveal from the check, does not
apply on this tree. The proposal changes nothing here unless plots also become walkable.

## 6. A partial trim on a warped traced plot

**Release.** The reveal is by proportion of Manim's curves, and the warp does not change that.
- `ApplyMatrix([[1, .5], [0, 1]])` keeps the point count. Every control point equals the shear of the unwarped
  one to 5e-14 units (Manim re-smooths after the map, and smoothing is affine-equivariant). Each cubic stays one
  sample step: the curves' start parameters are uniform to 3e-15.
- `Uncreate` (linear) at 0.25 / 0.5 / 0.75 draws x up to 1.0 / 0.0 / -1.0 (x^2) and 1.5 / 0.0 / -1.5 (sin).
  `ShowPassingFlash` (time_width 0.4) at 0.5 draws x in [-0.8, 0.8] (x^2) and [-1.2, 1.2] (sin). These are the
  curve-share values exactly (to 1e-4 in x). On these ranges the curve share equals the parameter share, since
  every step is whole.
- Arc length on the warped curve is not the measure. The same ends sit at arc shares 0.61 / 0.42 / 0.29 (x^2 shear
  Uncreate) against parameter shares 0.75 / 0.5 / 0.25. For the flash at 0.5 the end is at 0.559 against 0.70.
- `ApplyPointwiseFunction` (y += 0.1 x^2) gives the same result. Anchors map exactly, handles move up to 8e-5
  under the re-smoothing, and the drawn ends are again the parameter/curve share.

**Trunk.**
- `ApplyMatrix` then `Uncreate`, and `ApplyMatrix` then `ShowPassingFlash`, both build. At every alpha the frame
  is the whole sheared curve: the evaluated path is the same 697 points (x^2) / 685 points (sin), with its ends at
  the full curve's ends, and the trim stays 0..1. The reveal is lost silently, with no refusal (see
  `out/trunk_frames/*_shear_*.png`, not filed: `../NOT-FILED.md`).
- Against the release's Cairo raster (A3 `measure.read`, white ink), the whole-frame box is off by 132-580 px. The
  windows at the release's drawn ends find ink running through them, about 40 px off. That route is the warp's
  captured geometry, which replaces what the range form samples, as the note read from `run_geometry`.
- `ApplyPointwiseFunction` on a plot is refused before any reveal: `NotImplementedError: ApplyPointwiseFunction:
  <ParametricFunction key='plot'> is not a VMobject, so Manim's apply_function maps its members' handles as points,
  where the warp carries each with its anchor (the two agree for an affine map only): give the members in a VGroup`
- Control without a warp: the same `Uncreate` and `ShowPassingFlash` match the release to 0.04 px (whole box) and
  0.15 px (end windows) at all three alphas. The reveal machinery is sound, and the warp is what defeats it.

**Which is right.** The release reveals the warped curve by the proportion of its curves, which is the parameter's
share. Trunk draws the whole warped curve at every alpha, a visible defect (up to 580 px) that nothing reports.
Inferred, not measured: the engine's warped path is an adaptive sampling (697 / 685 points, not Manim's 40 / 60
curves). A share of its segments, which is the draft's measure, is therefore not a parameter share, and so is not
Manim's measure unless the parameters are kept through the warp.

Recommendations, one each:
- 3(c): no V7 decision is needed. Trunk already refuses every move along a plot, so (c) is moot. If plots become
  walkable later, refuse a partial reveal there as for a path; the release walks the partial curve, which a refusal
  is honest about.
- 6: refuse a partial trim on a warped plot until the parameters are kept through the warp. The current behaviour
  draws the whole curve, and the draft's segment share would differ from the release's parameter share.
