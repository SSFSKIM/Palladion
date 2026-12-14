# C3 V7: a plot's reveal without per-frame sampling

> **Status: built, in review (2026-12-13).** Accepted by the C3 design session as its second revision, after one architectural read. Main approved 4.2 (section 13). Head A1 is #344 (in the twenty-sixth landing); heads A2 (`c3/v7-clip-weld`) and B (`c3/v7-plot-reveal`) are built and in review; where this page was wrong about the code, the text is corrected and marked **as built**. The heads, their order and what each waits for are in sections 1 and 11; head C is not scheduled and is carried in the residue of [the V7 plan](2026-12-05-p1-c3-v7-plots.md), whose M2 this page revises.

No code was written for this page. Every figure below comes from a run named with it. The scripts and
outputs are in the ledger [`../ledgers/2026-12-13-p1-c3-v7-plot-reveal/`](../ledgers/2026-12-13-p1-c3-v7-plot-reveal/), and every evidence
path below (`scripts/`, `out/`, `rev2/`, `runs-3c-6/`, `architectural-read.md`) is relative to it. Section 12
indexes them and says what was not run; the ledger's [`NOT-FILED.md`](../ledgers/2026-12-13-p1-c3-v7-plot-reveal/NOT-FILED.md) lists the evidence
that is cited here and not filed.

## Revision 2: the ten rulings, and where each is answered

Revision 1 of this page was read once ([`architectural-read.md`](../ledgers/2026-12-13-p1-c3-v7-plot-reveal/architectural-read.md): 1 critical
and 9 important findings) and the design session ruled on each. This revision answers those rulings, with
another worker's runs (`runs-3c-6/results.md`) folded in; its own new runs are under `rev2/` (section 12).
Revision 1 is not filed.

| ruling | answered in | result |
|---|---|---|
| 1. The cut's cache | 5.1; acceptance B3 | The binding property is stated. The cut is reused only for the same sampling object and the same trim bits; today's "equal bytes" arm is not taken on this route. The read's premise is confirmed by a run: two functions with bit-equal 65-point samplings whose correct ends are 4.22 px apart. B3 carries the read's shape: equal polylines, different interior values, forward, in reverse and fresh. |
| 2. Clip after trim and the closing join | 6.4; A2 | Real, from a frame: the clip removes a 27 x 27 px miter corner at full contrast (729 pixels by 255 codes). It is on trunk today for an untrimmed closed curve, so it goes to #2. Head A2 keeps the stroke's closure through the clip, trimmed and untrimmed alike, tested by that frame; the narrowing lands only in the same change. |
| 3. A warp | 4.2 (text), 4.4, 5.6, 7, 8 | Version 30's text gives a warped `ParametricCurve` the parameter's measure, through chained warps and whichever came first. Head B refuses a partial trim that meets a warp by name (`PLOT_TRIM_UNDER_WARP`, in `PLOT_UNRESOLVED`'s shape, as V1 specified), at the SDK's check with a remedy and in the engine for geometry that draws; `Create` then `ApplyMatrix` is not refused. The follow-up head is priced in 5.6. Shape match over the owner's scripts: 0 of 1,226 plot names. |
| 4. Empty reveal and a live reader | 2.1, 4.2, 9.2 | Equal ends are the curve's single point, which is the engine's rule for a path today (run). At alpha 0, a lagged start, a reversed finish and a zero-width flash the reader stays where trunk and the release have it. What a zero-length stroke draws is the cap's rule: nothing under butt (the default) or square, a dot under round. A reversed range reads zeros on trunk for every source, where the release has no empty state: V1 takes it for every source as its own head ahead of head B, and head B inherits the rule. `t_min == t_max` is defined without the division. |
| 5. Incomplete whole sampling | 5.5; B1, B8 | The stair prediction is confirmed: `floor(2048 t)/2048` whole is refused (`PLOT_UNRESOLVED`), its reveal to 1% is drawn. Where the whole sampling is incomplete the visible interval is sampled as today; B1 is stated for complete samplings only. |
| 6. Refusals | 4.3, 4.4, 7 | A dashed native `ParametricCurve` under a trim is built in head B, tested by two properties. `ArcLength` on a traced plot is refused by name (no sound stateless service; one use in the repository, a test). 4.2 against 4.3 goes to main with the read's point as the read states it and the count (one test whose picture changes, no scene); the recommendation stays 4.2. |
| 7. The schema text's ends | 4.1, 4.2, 5.2; B4 | All adopted: an ordered interval in normalized coordinates, the authored endpoints themselves at 0 and 1, descending ranges, zero span, an end on a break, evaluation at the same step, pieces preserved, the bound against the curve at the requested parameter. Chord projection and vertex identity moved to the evaluator's contract. B4 allows the two tolerances. |
| 8. The pole plot's live box | 9.2, 9.3 | The named-difference acceptance is withdrawn. Composite frames against the release's updater: after the last pole the proposal's dot is where the release's is and trunk shows none until the final frame; between `tan`'s poles neither engine shows it where the release does; before the first pole the two engines agree and the release is off screen. The `Property` channel's change of meaning is listed. |
| 9. Acceptance | 11 | Rewritten as picture properties. A1 isolates the lift under one clip rule; the narrowing is shown by frames; A2's whole frame is a held frame, with the 576 pixels explained. B covers the six cases the ruling names; B2 uses the registered tolerance with a named exception for poles. |
| 10. The V5 hand-over | 7, 9 | (c) is removed: trunk refuses every move along a plot before the trim check. What `Create` does with an authored start and end is stated from a run. The test that establishes `Uncreate` is named. "`foundation_seams`' digest unchanged" is a prediction until head B runs it. |

## 1. Recommendation

**Reveal a traced plot by its node's own trim, measured on the curve's parameter, cut from the sampling the
unrevealed plot already keeps.** Four parts.

1. **The measure is the curve's parameter, not our points and not arc length.** The pinned release reveals a
   plot by proportion of its own curves, which are uniform in the parameter. A proportion of our adaptive
   points ends 28 to 124 px from the release's end, an arc-length cut 10 to 107 px; a cut by parameter under
   the SDK's existing knots map ends within 0.18 px of it everywhere and draws within 0.0125 px of trunk's
   reveal (section 3). The release keeps that measure under a warp (section 2.1).
2. **Schema step (version 30): on a `ParametricCurve`, `TrimMode.Proportion` means a position on the
   parameter range.** No new enum member. Today that combination measures the evaluator's chords, which is
   no property of the curve: a half trim of a traced plot moves 0.6 to 3.6 px when the view zooms 4x. The
   text states the ends, a descending range, a zero span, a break, equal ends, a dash and a warp (4.2). A
   separate `Parameter` member is the alternative, with the read's argument for it and the count (4.3).
3. **The engine cuts the kept sampling.** The sampler records each vertex's parameter; a cut is a search,
   a copy and one evaluation of the function per end, reused only for the same sampling object. No sampling
   per frame where the whole sampling is complete; where it is not, the visible interval is sampled as
   today, so no frame that draws today is refused. A static plot's frame cost within noise: 0.343 to 0.013 ms
   a frame at 1 step, 2.70 to 0.058 at 8 (section 5).
4. **An undashed trimmed curve is clipped after its trim, and the clip keeps a closed stroke's join.**
   Without the first the change regresses pole plots, and it is a defect on trunk today for sampled plots
   (6.3). Without the second the clip removes a visible corner, which it already does on trunk for an
   untrimmed closed curve (6.4).

Heads, in landing order:

- **A1**, no schema, `cpp/eval` only: lift 1 reaches a constant evaluated source (a `SampledCurve`). Cleared
  by the design session and being coded by another worker; section 10 is kept as it was.
- **A2**, no schema: the clip follows an undashed trim, with the closure kept through the clip. One change;
  the narrowing does not land without the closure.
- **B**, schema 30: the parameter measure, the sampler's parameters, `plot/`'s `_reveal`, the dashed native
  curve under a trim, and two refusals by name (a partial trim that meets a warp, `PLOT_TRIM_UNDER_WARP`; a
  reveal of a plot whose node is in `ArcLength` mode).
- Ahead of B, **V1's own head**, with its own schema version: a reversed range, for every source, is drawn
  and read as the equal range (4.2). Not part of head B.
- **C**, no schema, **not scheduled** (the design session's ruling, section 13): the parameters kept
  through a warp's capture, which turns B's warp refusal into the release's picture. It is carried in the V7
  plan's residue with its price (5.6).

What this removes from the V5 hand-over: the traced plot's reveal tracker, the rewrite of its node's
components, and its dependence on the compile rollback. Its `_reveal` returns trim Changes, as the sampled
plot's does today. V5's code gains one check, the warp refusal (section 7).

What the design session has decided, and what is left for main and the owners, is in section 13.

## 2. What the pinned release draws

Source read in `~/.local/share/palladion-spikes/s2/venv/lib/python3.12/site-packages/manim` (0.20.1):

- `Create._get_bounds(alpha)` is `(0, alpha)`; `ShowPartial.interpolate_submobject` calls
  `submobject.pointwise_become_partial(starting_submobject, 0, alpha)` (`animation/creation.py`).
- `pointwise_become_partial` (`mobject/types/vectorized_mobject.py`): `integer_interpolate(0, num_curves, b)`
  gives a curve index `k = floor(b N)` and a residue `r`. Curves `0..k-1` are copied whole, and curve `k` is
  split at `r` by `partial_bezier_points`, in that cubic's own Bezier parameter. `num_curves` counts every
  cubic of the mobject in point order, across subpaths.
- `ParametricFunction.generate_points` (`mobject/graphing/functions.py`): per piece (the range, less `dt`
  either side of each declared discontinuity), samples at `np.arange(t1, t2, t_step)` and `t2`, joined as
  corners, then `make_smooth()`. One cubic per sample step, so a piece gets curves by its own length over
  the step and its last curve is short where the step does not divide it.

So at `alpha` the release shows the curve up to the parameter that is piecewise linear in `alpha` between
its sample parameters. It is a proportion of curves; it is uniform in the parameter where the steps are
equal; it is neither arc length nor a proportion of points on a plot the engine samples.

Confirmed by a run of the release (`scripts/e1_release.py`, 338 alphas a case, `Create(g, rate_func=linear)`,
`anim.interpolate(alpha)`, the end's parameter read back through `p2c`):

| case | curves (per piece) | prefix cubics bit-identical to the full plot | end parameter vs the piecewise-linear rule, worst | the release's end vs the function at that parameter |
|---|---|---|---|---|
| `sin`, [-3, 3], default axes | 60 | yes, all alphas | 2.7e-15 | 0.007 px |
| `x*x`, [0, 2], the workload's axes | 40 | yes | 1.3e-15 | 0.037 px |
| `sin`, [-3, 2.995] (short last curve) | 60 | yes | 5.1e-4 (0.0085% of the range) | 0.08 px |
| `exp`, [-3, 1.3] | 43 | yes | 2.7e-15 | 0.18 px |
| `tan`, `discontinuities=[-pi/2, pi/2]` | 62 (15, 32, 15) | yes | 0.0072 (0.12%) | off screen near the poles |
| the same, `dt=0.1` | 58 (14, 30, 14) | yes | 0.0073 (0.12%) | 28 px near a pole |
| `1/x`, `discontinuities=[0]` | 60 (30, 30) | yes | 1.9e-8 | off screen near the pole |
| `tan`, nothing declared | 60 | yes | 7.6e-15 | the release joins across both poles |

The 0.12% is inside a piece's short last curve, where the smoothed cubic is not linear in its own parameter;
it is the plan's "within 0.36% of the range" case. The last column is the release's own curve against the
function, not ours: it bounds how close any exact rule can sit to the release between sample points.

**A named difference, measured on the built head** (golden `v7_reveal`'s flash rows, V10's ruling). The
smoothing also reaches into the curve before a short one: at 59/60 of a `ShowPassingFlash` (`time_width`
0.4) on [-3, 2.995], the release's start is at x = 2.860393844, inside curve 58 of 60, where the same proportion
on [-3, 3] gives 2.86. The trim is linear in the parameter within each of Manim's curves (4.2), so the engine
ends at the knots' parameter, 2.86, and its drawn start is at 2.859987020: **4.07e-4 of an x unit (0.0041 of a
step), 4.41e-4 scene units, 0.060 px at 1920 x 1080.** Of that, 3.94e-4 is the form's own offset (the curve's
points at the knots' parameter and at the release's input) and the rest the chord placement of 5.2. It is the
only end of the golden's rows where the offset passes the curve's tolerance; the test holds it from below
within the tolerance of the curve's point at the knots' parameter, and from above by the offset computed from
the golden plus the tolerance, and fails if the offset passes the tolerance at any other end.

### 2.1 Under a warp, at the empty states, and along a path

**A warp does not change the measure** (`runs-3c-6/results.md`, section 6; the release, another worker's
run). `ApplyMatrix([[1, .5], [0, 1]])` keeps the point count and every control point is the shear of the
unwarped one to 5e-14 units, so each cubic is still one sample step. `Uncreate` (linear) at 0.25, 0.5 and
0.75 then draws x up to 1.0, 0.0 and -1.0 on `x^2` over [-2, 2]: the parameter's shares exactly, where
arc-length shares of the warped curve would be 0.61, 0.42 and 0.29. `ApplyPointwiseFunction` gives the same.

**The release has no empty state** (`rev2/scripts/r8_release.py`, the MacBook; `x*x` on the workload's
axes, a `Line`, and a dot placed by an updater calling `next_to(plot, RIGHT, buff=0.1)`):

| state | the release's mobject | the dot |
|---|---|---|
| `Create`, alpha 0 | 4 points, all at the curve's start (-6.4, -3.05) | (-6.25, -3.05); for the `Line`, (-2.85, -1) |
| `Uncreate`, alpha 1 | 4 points at the start | (-6.25, -3.05) |
| `ShowPassingFlash` (width 0.4), alpha 0 | 4 points at the start | (-6.25, -3.05) |
| `ShowPassingFlash`, alpha 1 | 4 points at the curve's **end** (-1.4222, 1.3944) | (-1.2722, 1.3944) |

No length, and still a point that a reader reads; what a zero-length stroke draws depends on its cap (4.2). The release never produces a reversed range: `Create`'s
bounds are `(0, alpha)` and the flash's are `(max(0, upper - width), min(upper, 1))`.

**`MoveAlongPath` walks the partial curve** (`runs-3c-6`, section 3(c)): beside or after a `Create`, the dot
sits on the curve as cut at that frame, to 1.5e-14 px, up to 232 px from the whole curve's point at that
proportion. Trunk's side of this is in section 7.

## 3. What a cut of our sampling must be measured by

Run: `scripts/e2_engine.py` on palladion-cpu dumps, through `pld-ir evaluate` in float64, the unrevealed
plot's sampling and trunk's reveal at each of 240 frames; `scripts/e2_analyse.py` cuts that sampling five
ways in Python and compares each with the release's partial curve from section 2. Distances in px at 1080p
(135 px a unit). The sampler's tolerance is `8 * 2^-16` units, 0.0165 px.

End of the visible part against the release's end, worst over 240 alphas (worst at the registered
proportions 0.1, 0.25, 0.5, 0.75, 0.9, 1.0 in brackets):

| cut of our full sampling | `sin` | `x*x` (workload) | `sin`, short last curve | `exp` |
|---|---|---|---|---|
| by parameter, knots map, the function's point at the end | 0.007 (0.000) | 0.036 (0.000) | 0.080 (0.000) | 0.182 (0.001) |
| by parameter, uniform in the range (no knots map) | 0.007 (0.000) | 0.036 (0.000) | 0.795 (0.619) | 0.182 (0.001) |
| proportion of our points (today's `Proportion`) | 28.5 (7.0) | 123.7 (116.0) | 28.8 (7.7) | 120.5 (103.9) |
| proportion of arc length | 10.2 (7.4) | 94.8 (93.8) | 10.7 (7.4) | 107.2 (106.2) |
| trunk's reveal (the range form), for reference | 0.007 (0.000) | 0.036 (0.000) | 0.080 (0.000) | 0.182 (0.001) |

With declared discontinuities the knots map is needed at the registered proportions too: uniform in the
range ends up to 4.5 px off there for `tan` and 18.8 px with `dt=0.1`; with the map, 0.000 and 0.004.

Whole visible curve, Hausdorff distance, the parameter cut against trunk's own frame: worst 0.0125 px
(`sin`), 0.0082 (`x*x`, `exp`, `tan`, `1/x`), 0.0123 (short last curve), over all 240 alphas. Their ends
differ by at most 2.7e-15 units. Against the release's partial curve the parameter cut and trunk are equal
to the third decimal: 0.0075 / 0.036 / 0.080 / 0.182 px.

**So: the parameter, mapped by Manim's curves.** A proportion of our points is not a proportion of Manim's
points because our vertices crowd where the curve bends; arc length is not it either. The map from `alpha`
to the parameter (`_manim_curve_knots`, `_piecewise` in `python/palladion/plot/functions.py`) already
exists and is exact at every curve boundary; it stays in the SDK.

**The present `Proportion` on a `ParametricCurve` is also not stable under the view.** The same dump at node
scales 1 and 4 (two tolerance exponents): a trim of 0.5 ends at local (-4.5917, -2.4634) and
(-4.5819, -2.4571) on `x*x`, 1.6 px apart at the 1x scale; 3.6 px on the short `sin`; 0.6 px on `exp`. It
measures the evaluator's chords, which change with the tolerance.

## 4. The schema step

### 4.1 What the package carries

The alpha-to-parameter map stays in the SDK. The package carries a position on the curve's parameter, the
engine's rule from that position to the drawn part is closed-form, and parity with the release is the SDK's
job (the knots map, tested against the golden `v7_reveal`).

**A position `s` on the parameter range, not the parameter itself.** `s = 0` is `t_min` and `s = 1` is
`t_max`, the authored numbers themselves; between them `t = t_min + s * (t_max - t_min)` in binary64 in that
order, held between the two ends. Reasons:

- `TrimStart` and `TrimEnd` have one base default each, 0 and 1. With the raw parameter those defaults would
  mean `t = 0` and `t = 1`, so every curve would have to state its ends and would count as trimmed.
- "The whole path" stays `TrimStart <= 0 and TrimEnd >= 1` in every mode. Two readers test exactly that and
  stay as they are: the engine's `draws_as_source` and V5's `_check_whole` (`animation/creation.py`). (V5's
  third, `animation/movement.py:142`, is never reached for a plot: section 7.)
- **The ends are stated, not computed** (ruling 7). On the range [-1e16, 1] the sum `t_min + 1 * (t_max -
  t_min)` is 0, not 1, while the sampler ends on the authored 1 (`plot.cpp:227-239`); with a positive
  `TrimStart` the whole-path shortcut does not hide that. So `s <= 0` and `s >= 1` are `t_min` and `t_max`
  outright.
- The round trip costs nothing that shows: `s = (t - t_min) / (t_max - t_min)` written by the SDK and
  `t_min + s * (t_max - t_min)` read by the engine differ from `t` by at most 1.0e-16 of the range over the
  release's sample parameters of six ranges (inline run, section 12). A declared break (2e-8 wide) is 3e7
  ulps of `s` on [-3, 3]: the knots map's step across it is representable.
- **A zero span is defined without the division** (ruling 4). Where `t_min == t_max` the curve is one point
  and every `s` is that parameter. The SDK then writes `s = a` for a knot `(a, t)`: the alpha itself. The
  knots code already accommodates that range; only the new normalization would have divided. (Head B, as
  built: every trim but the whole one draws that point, written twice; the whole trim draws the sampling as
  it stands, which for a zero span holds no point, as on trunk.)

### 4.2 Recommended form: `Proportion` on a `ParametricCurve` is its parameter range

No enum member. The binary schema does not change, so the fingerprint is version 29's and the number moves
by the rule in `version.toml` ("what bytes a package may already hold mean"; the precedent is version 8, a
comment; the read verified the rule against `version.toml`, flatc's invocation and the fingerprint test, and
did not regenerate it). The number: this page writes 30 for head B; as decided (section 13), V1's reversed-range head (#345)
took 30, and head B takes whatever number is free when its slot is granted, so read 30 below as that
number. Draft:

```
/// How TrimStart and TrimEnd measure a path (C3 AD8). Both clamp to [0, 1]. The path is drawn whole where
/// TrimStart <= 0 and TrimEnd >= 1, and not at all where either is NaN.
/// After the clamp, where TrimEnd < TrimStart, the path is drawn and read as at TrimEnd = TrimStart.
///   [The line above is V1's, from V1's own head, which lands ahead of this one under its own schema
///    version. This head inherits it and does not introduce it.]
enum TrimMode : ubyte {
  /// A proportion of the source's own curves: Manim's proportion of curves (pointwise_become_partial), for
  /// a source whose curves are its verbs (a PathResource, an ExprPath, a Morph, a SampledCurve's segments).
  ///
  /// (schema 30) A ParametricCurve has no curves of its own: its chords are the evaluator's (FD11) and
  /// change with the view. On one, TrimStart and TrimEnd are positions s on its parameter range, in the
  /// direction the range is given (t_min may exceed t_max):
  ///   t(s) = t_min where s <= 0 and t_max where s >= 1, the authored numbers themselves; between them
  ///   t_min + s (t_max - t_min) in binary64 in that order, then held between t_min and t_max.
  /// Where t_min == t_max every s is that one parameter. The interval is ordered in s, TrimStart <= s <=
  /// TrimEnd, whichever way the range runs in t, and the visible part is the curve over the parameters from
  /// t(TrimStart) to t(TrimEnd):
  /// - evaluated as the untrimmed curve is at that shutter step: the same time, runtime inputs and reads,
  ///   and the same tolerance (FD11). Nothing of another step or another frame enters it;
  /// - in the untrimmed curve's pieces: a break of the untrimmed curve inside the interval (a declared one,
  ///   or where the curve is not finite) is a break of the visible part, and the trim adds none;
  /// - within the tolerance of the curve: each end of the visible part lies within that tolerance of the
  ///   curve's own point at t(TrimStart) or t(TrimEnd), and between its ends it meets FD11's bound for the
  ///   curve over that interval;
  /// - an end whose parameter falls in a break: TrimEnd takes the last point of the piece before the break
  ///   and TrimStart the first point of the piece after it; where both fall in one break the visible part
  ///   is the single point that ends the piece before it (that starts the piece after it, where no piece
  ///   is before);
  /// - where TrimEnd = TrimStart (and so, by the rule above, where TrimEnd < TrimStart), the curve's single
  ///   point at t(TrimStart): a subpath of coincident points, read as that point and stroked as any such
  ///   subpath is (a dot under round caps, nothing under butt or square caps).
  /// Which alpha of an animation is which s (Manim's proportion of curves, for a plot) is the SDK's to state.
  /// With a Dash, the dashes are laid along the whole curve as with no trim, and the visible part is what
  /// of them lies between the curve's points at t(TrimStart) and t(TrimEnd): no dash moves as the trim moves.
  /// Under a Warp clip, active or held, the measure is the same: the visible part is the warp's image of
  /// the curve over those parameters, through any number of warps and whichever of the trim and the warp
  /// came first.
  Proportion = 0,
  ArcLength = 1,   // a proportion of the arc length (of a ParametricCurve: of its sampling's)
}
```

What changed from Revision 1's draft, by ruling:

- **Ruling 7.** The text binds what a package means and no longer the evaluator's algorithm. Gone from it:
  "the vertices whose parameters lie in the interval", "the point of their chord nearest the curve's own
  point", "a part of the whole sampling's polyline". Those are how the evaluator meets the bound, and live in
  its contract (5.2). In their place: the same step's evaluation, the untrimmed curve's pieces, and a bound
  stated against the curve at the requested parameter. Two evaluators, or one at two view scales, may then
  differ by their two tolerances and both be right (B4).
- **Ruling 4.** "A piece that would show a single point shows nothing, and so does `TrimEnd <= TrimStart`"
  was wrong about the engine and wrong for a reader. On trunk a path under equal ends is a degenerate curve
  at that point, not an empty one: a `Line` under trim (0, 0) evaluates to 4 points at its start, a sampled
  plot to 2, and a dot on its live box reads that point; at (0.5, 0.5) the same at the middle (`rev2/out/
  t_trunk_batch.txt` T2, `t7_reversed_reader.txt`). The traced plot's range form gives 65 coincident points
  there. The release has 4 coincident points (2.1). So equal ends keep the rule the engine already has.
- **Ruling 4, what equal ends draw (V1's correction).** No length is not nothing drawn. Every 2D stroke
  closes a subpath whose points coincide, and the stroke rule there is Cairo's: a dot under round caps,
  nothing under butt caps (the SDK's default) or square caps. So at equal ends a plot draws nothing under
  the default cap and a dot under round caps, as a path at equal ends does today. Every run in this page
  used the default cap; V1's head settles the round-cap dot against a run of the release.
- **Ruling 4, the reversed range: V1's own head, not head B.** Only `TrimEnd < TrimStart` is empty on trunk,
  for every source: 0 points, and a reader of its box reads zeros (a dot placed against it sits at the origin
  plus its offset: (0.15, 0) for a `Line`, a sampled plot and a traced plot alike, T7). It arises when an
  authored start exceeds a reveal's end (frames 0 to 14 of `Create` on a path whose `trim_start` is 0.25,
  section 7). The release has no such state; its nearest equivalent, a mobject cut by hand and then
  revealed, has a point at its start from alpha 0 (read from `pointwise_become_partial`, not run). V1 takes
  it for every source as its own small head, executed by V1 ahead of head B, with its own schema version.
  The rule, in V1's wording: after the clamp, where `TrimEnd < TrimStart`, the path is drawn and read as at
  `TrimEnd = TrimStart`. The clamp comes before the test, NaN stays empty, and with a dash a reversed range
  draws what an equal range draws there today. Head B's text carries that line as inherited and adds
  nothing to it; the work, the pinned bytes it moves and its acceptance are V1's head's.
- **Ruling 3.** Revision 1 gave a warped curve "a proportion of those", the warped path's curves. That
  would version a meaning the release does not have (2.1) and that changes a half reveal by 116 px under an
  identity warp (the read's figure, from E1 and E2). The text now gives the parameter's measure through any
  warp. What the evaluator at version 30 does where it cannot yet meet that is in 4.4 and 5.6.

### 4.3 Alternative: a `Parameter` member, and the read's argument for it

```
enum TrimMode : ubyte {
  Proportion = 0,  // Manim's proportion of curves (pointwise_become_partial)
  ArcLength = 1,   // a proportion of the arc length
  /// (schema 30) A ParametricCurve's only: a position s on its parameter range ... [the rule of 4.2,
  /// word for word]. Refused at validation on any other source.
  Parameter = 2,
}
```

**The point for main, as the read states it:** 4.3 keeps the old meaning for existing native trims and opts
plots in; under 4.2 a hand trim under `Proportion` on a `ParametricCurve` changes its picture. That is
compatibility isolation, not another knob for authors.

**The count of such trims** (the whole repository at 4a1fa4e83: `python/`, `examples/`, `tests/`, `perf/`,
`cpp/`; every `.trim_start`, `.trim_end` and `trim_mode` assignment, every `TrimStart`/`TrimEnd` base or
tween in a C++ file that builds a curve, read in context):

| where | what | does its picture change under 4.2 |
|---|---|---|
| `cpp/eval/tests/curve_reuse_test.cpp:258-287` (`ATrimOfAReusedCurveRunsAtEveryUse`) | `TrimEnd` tweens 0.25 to 1 on a curve that reads a tracker | yes; the test compares each frame with a fresh evaluator's, so it holds under either meaning |
| `python/palladion/plot/tests/test_reveal.py:299`, `:381`, `:388` | a trim set on a traced plot's node, then `Create` | no picture: `:299` and `:388` test today's refusal, `:381` is a whole trim |
| examples, `perf/`, `tests/`, tracked `.wire` or `.pldn` fixtures | none (0 tracked package fixtures) | |
| every other trim in the C++ tests that build curves (`range_test`, `static_path_test`, `generators_test`, `corpus_test`, `lattice_lines_test`, `morph_test`, `layout_avoid_test`, `view_group_scene.h`, `glyph_trim_test`) | on a path resource, a glyph, a morph or a lattice | no |

One test draws a hand trim on a `ParametricCurve`, and it compares the engine with itself. No scene does.

**The recommendation stays 4.2**, for three reasons. The old meaning is not a picture anyone can hold: it
moves 0.6 to 3.6 px across a 4x zoom (section 3), so "keeping" it keeps a view-dependent cut. Nothing in
the repository depends on it. And 4.3's opt-in has a cost of its own: `plot/` must put the mode on the node,
at construction (every traced plot's wire gains the field and `foundation_seams`' pinned digest moves
although nothing in it is revealed) or at the reveal (a write inside the compile's transaction, the
dependence on the rollback this design removes). 4.3's other costs are as in Revision 1: the fingerprint
changes, `schema_fb.py` is regenerated, `core/nodes.py` gains `"parameter"` in `TRIM_MODES`, and
`check_path_ops` refuses the member on every other source ("node N: its trim mode is Parameter, a position
on a ParametricCurve's parameter range, and its source is a <member>").

Take 4.3 if main holds that a package's existing bytes must keep their picture even where that picture is
view-dependent. Under 4.2, main approves the changed meaning for existing hand trims explicitly.

### 4.4 What head B builds, and what it refuses by name

**Built: a dashed native `ParametricCurve` under a trim** (ruling 6). The core API accepts it
(`ParametricCurve(..., dash=Dash(...))`, `core/nodes.py:684-706, 805`); nothing in `plot/` produces it
(`DashedVMobject(plot)` is a path resource, `geometry/dashed.py:401-405`) and the repository holds one
dashed native curve, untrimmed (`curve_clip_test.cpp:1800`, `ADashedPoleKeepsItsDashesAsTheViewMoves`), and
none with a trim. The core constructor is called in seven places in Python (two in `plot/functions.py`,
four in `core/tests`, one in `plot/tests/bench_plot.py`), none with `dash=` or `trim_mode=`. The dashes are
laid along the whole sampling, as today, where a dashed curve is left
whole; the trim keeps what lies between the two points of the sampling at the two parameters. Tested by two
properties, not by bytes:

- the dashes do not slide: a dash boundary drawn at one trim is at the same point, within the tolerance, at
  any other trim that still shows it;
- the visible part is the span between the two parameter points: its ends lie within the tolerance of the
  curve's points at `t(TrimStart)` and `t(TrimEnd)`.

A dashed curve needs its whole sampling, so where that is incomplete it is refused as a dashed curve is
today. Manim's dash count "of equal parameter steps" on a native curve is still counted on the evaluator's
chords; recorded in section 10, not in these heads.

**Refused by name: a reveal of a traced plot whose node is in `ArcLength` mode** (ruling 6). It does not take
the range route, and no sound way was found to serve it without state:

- The reveal's values are Manim's proportion of curves, a parameter share. Under `ArcLength` the engine
  would read them as arc-length shares. The SDK could map each knot's parameter to its arc share, but
  between knots the map from parameter to arc length is not linear, so a piecewise-linear change is off by
  an amount that depends on how the function's speed varies inside one Manim step, unbounded near a pole;
  and the engine's arc length is its sampling's, not the curve's.
- Changing the node's mode at the reveal is a write inside the compile's transaction: the state this design
  removes.

So `_reveal` raises, as the sampled plot's does today (`plot/tests/test_reveal.py:307-313`) and a path's
(`mobject/vmobject.py:560`): "a reveal of <plot>, whose trim mode is ArcLength: a plot is revealed by a
share of its parameter range (Manim's proportion of curves), which an arc-length trim does not measure;
leave the trim mode at its default". The read's point stands that this refuses a combination that is
sound on a constant-speed line. Count: `ArcLength` is put on a traced plot once in the repository, by the
positive test `plot/tests/test_reveal.py:364-375`, which becomes the refusal's test; on a sampled plot once
(`:307-313`, refused today), on a path once (`mobject/tests/test_reveal.py:40-47`, refused today); the C++
uses are path resources, a trail and a glyph (`path_ops_test.cpp:85, 144`, `trail_test.cpp:983, 1005, 1050`,
`glyph_trim_test.cpp:522`); no example, workload or package. The engine's `ArcLength` on a native
`ParametricCurve` is untouched and stays valid in a package.

**Refused by name: a partial trim that meets a warp on a `ParametricCurve`** (ruling 3). The text of 4.2
says what the picture is; head B's evaluator does not yet keep the parameter through a warp's capture, and
refuses instead of measuring something else. Where each refusal lives is in 5.6 (the engine, for a
hand-written package) and section 7 (the SDK, with the author's remedy). `Create` and then `ApplyMatrix`
is not refused: when the warp starts the trim is whole.

## 5. The engine's cut

### 5.1 What exists, what is added, and what the cut may depend on

A constant `ParametricCurve` already keeps one sampling per tolerance exponent for the evaluator's life
(`NodePrep::Samplings::by_exponent`, `cpp/eval/src/scene_impl.h:196-200`), and one that varies by its reads
keeps its last, with the values it was sampled from (`LastSampling`, `:218-224`). An unrevealed plot is
sampled once per exponent today. Trunk's reveal defeats both only because the range form makes the curve
read a tracker that moves every frame. With the reveal as a trim, the plot stays the constant curve it was,
so the existing slots hold and the trim runs after them, in the place `run_geometry` already applies path
operations.

Added:

- **The sampling keeps each vertex's parameter.** `sample_curve` knows it at every `w.point(...)`; it
  returns a `params` array parallel to the points, kept beside the path in `NodePrep::Sampling`. 8 bytes a
  vertex, needed only for a node with path operations.
- **The cut.** For each end: `t` from `s` by 4.2's rule; a binary search over `params` (direction-aware for
  a descending range) for the piece and chord; where `t` is strictly inside a chord, one `Program::evaluate`
  at `t` (the sampler's own `at`, under this step's time, inputs and reads), and the end is placed by 5.2.
  The vertices between are copied. An end in a break takes the neighbouring piece's end, and equal ends
  give the single point (two coincident points, as a path's trim gives today); a reversed range reaches the
  cut as the equal range, by V1's head (4.2). The cut is
  taken only from a complete sampling (5.5); where the whole sampling is incomplete and there is no dash, the
  interval is sampled as today, and equal ends there too are the curve's one point written twice (a move
  and a line to it), not an empty path. `draws_as_source` returns the sampling itself once the trim is
  whole.

Our sampling has no cubic: it is MoveTo and LineTo only (`plot.h`), so "a cut inside a curve" is a cut inside
a chord.

**Binding (ruling 1; root I3): a frame's cut depends only on the function and its evaluation context at that
step, the trim, and that step's sampling.** Revision 1 handed the cut to the existing one-entry cache of
`apply_path_ops`, which also hits on a different source object whose verbs, points and completeness are
equal (`path_ops.cpp:218-226`). That is sound for a cut that reads only the source's bytes. This cut also
evaluates the function, and two functions can have the same bytes:

> `x(t) = 8t - 4 + w * max(0, min(t, 1/64 - t))`, `y = 0`, `t` in [0, 1], `w` a tracker from 0 to 4
> (`rev2/scripts/t_trunk_batch.py` T1, trunk 4a1fa4e83). At `w = 0` and `w = 4` the sampling is the same 65
> points, verbs and points bit-equal, both complete; over the 61 frames there is one distinct sampling. The
> function at `t = 1/128` is -3.9375 and -3.90625: 4.22 px apart.

A cache keyed by bytes would return whichever end was computed first, so a frame would depend on the order
of playback. The outer geometry key in `cpp/scene` (`worker.cpp:70-84`) holds the reads and the time and
cannot repair a wrong inner hit. So:

- **Reuse is by identity of the sampling, never by equal bytes.** The cut's cache holds the sampling by
  shared ownership (so its address cannot be reused while the entry lives) and hits only on that same
  object with the same `TrimStart` and `TrimEnd` bits (and dash offset). The equal-bytes arm is not taken
  on this route.
- **A sampling object is immutable and belongs to one evaluation context.** That is how the slots already
  work: a constant curve has one context for the evaluator's life; `LastSampling` is replaced by a new
  object whenever any value it was sampled from changes its bits, even when the new polyline's bytes are
  the same; a curve with a time leaf of its own takes no slot and is sampled anew at each step. The cut
  relies on this and on nothing else. A later change that shared one sampling object between two contexts
  (deduplicating equal polylines, say) would break it, which is why the property is accepted by pictures
  (B3: this very function, forward, in reverse and fresh) and not by reading the cache.

### 5.2 Where this evaluator places a cut inside a chord, and its error

Run `scripts/e9_cut_error.py` (palladion-cpu): 959 parameters a case, three placements, distance to the
function's point in px.

| curve | points, longest chord | the chord's point nearest the function's (recommended) | the function's own point | the chord at the parameter's linear share |
|---|---|---|---|---|
| `sin`, default axes | 229, 14 px | 0.0074 | 0; its new last chord within 0.0070 of the curve | 0.0096 |
| `x*x`, the workload's axes | 164, 11 px | 0.0082 | 0; 0.0082 | 0.0091 |
| `exp` | 164, 8 px | 0.0080 | 0; 0.0075 | 0.0129 |
| a line traversed unevenly, `(10 t^8 - 5, t/2)` | 104, 82 px | 0.0071 | 0; 0.0062 | **0.56** |
| a parabola traversed unevenly, `(6 t^3 - 3, 3 t^6 - 1.5)` | 241, 7 px | 0.0035 | 0; 0.0029 | 0.052 |

- **The chord's nearest point (recommended).** The certificate says every point of the curve over a chord
  is within the tolerance of that chord, so this end is within the tolerance of the function's point by the
  sampler's own guarantee: at most 0.0165 px, measured at most 0.0082. What the reveal draws is then a part
  of the polyline the finished plot draws, vertex for vertex and chord for chord. Every property of the
  whole sampling is inherited with no new argument: the certificate, the breaks, the clip's input, and the
  layout stage's enclosure of a curve's footprint (`range.cpp`, which bounds what playback draws by the
  playback tolerance). A dashed curve needs this placement anyway, so there is one rule.
- **The function's own point** is what trunk's range form ends on (its ends and this cut's differ by
  2.7e-15 units), and its end error is zero. But it adds a chord, from the last kept vertex to that point,
  that no certificate covers. It stayed within 0.0082 px of the curve in these runs; the bound that can be given is
  twice the tolerance, and only where the curve advances along the chord. That would leave `range.cpp`'s
  bound and the contract's "within the tolerance" each needing a new argument for one chord. Not taken.
- **The linear share is rejected**: a certificate bounds a chord's distance from the curve, not where along
  the chord the parameter sits, so an unevenly traversed curve drifts (0.56 px here, with chords 82 px long).

The two sound placements differ from each other by at most the tolerance, well inside the 0.0125 px by
which the cut's interior differs from trunk's (two samplings of one curve, each within the tolerance). The
rendered frames of sections 6.2 and 9.1 emulate the cut with the function's own point at the end, so they
stand for the recommended placement to within that 0.0082 px.

**This placement is the evaluator's, not the schema's** (ruling 7). The schema binds the bound: the end
within the tolerance of the curve's point at the requested parameter. The chord's nearest point, and the
fact that the interior vertices are the whole sampling's own, are how this evaluator meets it and what its
contract in `path_ops.h` says; another evaluator, or 5.5's route, may meet the same bound otherwise.

### 5.3 Cost

palladion-cpu, `tools/measure`, `pld-ir keys`, one thread, `PALLADION_SELF_CHECK=0`,
`path_reveal/measure.py`'s method (`scripts/e4_cost.py`, the plot alone, 59 frames, 7 runs, load 25 to 27).
The proposal's proxy is the constant curve under a trim that moves every frame, which today cuts by
`Spline::of` and a proportion: an upper bound on a search and a copy.

| ms a frame | 1 step | 8 steps |
|---|---|---|
| `x*x`: trunk's reveal (range form) | 0.343 | 2.703 |
| `x*x`: constant curve, cut each frame (proxy) | 0.013 | 0.058 |
| `x*x`: the plot never revealed, another node animating | 0.017 | 0.057 |
| `sin`: trunk's reveal / proxy | 0.498 / 0.010 | 3.921 / 0.062 |
| `tan`: trunk's reveal / proxy | 1.442 / 0.027 | 11.761 / 0.188 |

The first row reproduces V7's earlier 0.35 and 2.71. The proxy is a static plot's frame within the
runs' spread.

- **Prepare time: none added.** The sampling is made at the first frame that draws the node, as for an
  unrevealed plot today: the first frame costs 0.28 ms (`x*x`), 0.43 (`sin`), 1.40 (`tan`) in the proxy arms
  against 0.30 for the never-revealed plot, all of it the one sampling. Trunk's reveal pays about that at
  every step (`tan`: 1.44 ms a frame, the price of one whole sampling, whatever part is revealed).
- **Memory:** 17 bytes a vertex today (two doubles and a verb) and 25 with the parameter. `sin` 229 points
  (5.7 KB), `tan` 733 (18 KB) at 1x; 453 and 1,457 at 4x. Samplings are never evicted, as today: a zoom
  through n exponents keeps n of them, growing about 1.41x an exponent (229 to 453 over two), so about 3.4
  times the finest. At the plan's 1,000x figure (21,273 points for `sin`) that is about 0.5 MB for the finest.

### 5.4 Under a moving camera

The condition is "as an unrevealed plot does today", and it holds by construction: the source of the trim is
the unrevealed plot's own sampling slot, keyed by the tolerance exponent exactly as now. A pan changes no
exponent. A zoom takes a new sampling each time the exponent changes and reuses it after. The cut adds a
search and a copy. When the exponent switches, the end moves by at most the two tolerances (0.03 px).

`scripts/e10_camera.py`, same method, the camera zooming to 4x (two exponents) or panning over the reveal:

| ms a frame, 1 step / 8 steps | zoom to 4x | pan |
|---|---|---|
| the plot never revealed (today's unrevealed plot) | 0.042 / 0.089 | 0.016 / 0.052 |
| trunk's reveal | 0.620 / 4.500 | 0.460 / 2.977 |
| constant curve cut each frame (proxy) | 0.045 / 0.101 | 0.019 / 0.051 |

A plot whose function reads a tracker, revealed while the tracker moves, is sampled when its values change,
as unrevealed, and cut after.

### 5.5 Where the whole sampling is incomplete

**Binding (ruling 5): the change does not refuse a frame today's reveal draws.** Revision 1 gave the cut the
whole sampling's `complete`. The sampler has a finite break-search budget (2^16) and a per-piece budget, and
the snapshot writer refuses any incomplete drawn path (`frame_snapshot.cpp:552-566`, `PLOT_UNRESOLVED`). A
function with more breaks than the budget resolves is refused whole, while a short range of it resolves.
The read's prediction, run on trunk (`rev2/out/t3_stair.txt`, `floor(N t)/N` on [0, 1], the reveal held by
its rate to the first 1%):

| N | the whole plot | the reveal at frames 1, 30, 59 |
|---|---|---|
| 256 | 16,640 points, complete, drawn | 65, 130, 195 points, drawn |
| 1024 | 66,560 points, complete, drawn | 65, 390, 715 points, drawn |
| 2048 | 96,850 points, **incomplete**, `pld-ir snapshot` exits 1 with `PLOT_UNRESOLVED` | 65, 715, 1,365 points, complete, drawn |
| 4096 | 101,465 points, incomplete, refused | 65, 1,365, 2,665 points, complete, drawn |

So: **where the whole sampling at the frame's tolerance is incomplete, the visible interval is sampled as
today.** The engine samples `[t(TrimStart), t(TrimEnd)]` itself with `sample_curve`, at the same tolerance
and under the same step's context, each time the interval or the context changes; that sampling's own
`complete` decides whether the frame is drawn, exactly as the range form's does on trunk. It costs what
trunk's reveal costs, for those curves only. It meets 4.2's text by the sampler's own guarantee over that
interval. At a whole trim the node draws the whole sampling and is refused as the never-revealed plot is,
which is also what trunk's range form does at its full range.

The no-sampling property (B1) is stated for complete samplings only. Each tolerance exponent has its own
sampling and its own completeness, so the route can change under a zoom; both routes meet the same bound,
so the picture moves by at most the two tolerances when it does.

### 5.6 A warp: the engine's refusal in head B, and the price of the follow-up head

**What happens in the engine today.** A warp captures its node's geometry without path operations
(`make_captures`, `captures.cpp:940-958`: `run_geometry(sc, tr.node, c.start, activation, false)`), then
replaces the geometry before the trim, while active and while held (`scene.cpp:1884-1909`). So on trunk a
trim under a warp is a proportion of the warped path's segments, the adaptive chords again. For the SDK's
plot, whose reveal is the range form, the held warp replaces whatever the range sampled: `ApplyMatrix` and
then `Uncreate` or `ShowPassingFlash` builds and draws the whole sheared curve at every alpha (697 and 685
points, the trim at 0..1), silently, 132 to 580 px from the release's frame by the whole box
(`runs-3c-6/results.md`, section 6, another worker's run on trunk). `ApplyPointwiseFunction` on a plot is
already refused by name. Without a warp the same `Uncreate` and flash match the release to 0.04 px (whole
box) and 0.15 px (end windows).

**Head B: refused by name wherever a partial trim meets a warp that holds the geometry** (ruling 3), in the
shape V1 specified. The test: a Warp clip holds the geometry of a `ParametricCurve` node, active or held,
and the node does not draw as its source at that step (a trim that is not whole). The code is
`PLOT_TRIM_UNDER_WARP`, in `cpp/ir/diagnostics/c3.toml`, written by C3 with head B. It cannot be raised in
`run_geometry`, which is const, runs per shutter step on worker threads and has no diagnostics channel, so
it takes `PLOT_UNRESOLVED`'s shape:

- `run_geometry` marks the path with a reason, an enum beside `complete`: unresolved, or trim under warp;
- `realize` collects (node, time), and `snapshot` reports one diagnostic per entry afterwards, only for
  geometry that draws (`frame_snapshot.cpp:1138-1145`). A hidden node under a warp is not refused. The
  self-check compares the fast path's set with the reference path's;
- a box or points read of that node by another node is **not** refused, and neither is a bake step's read
  (C3's ruling at execution: head B adds no refusal of reads and changes nothing a read returns). This
  statement was wrong about the code: trunk refuses no box read of an unresolved curve either; `take_reads`
  only records. A read of a refused trim sees trunk's proportion of the warp output's segments, flagged
  incomplete (#2, issuecomment-7664983952, for whoever makes reads honest). A bake that evaluates geometry
  refuses through the channel it already has: `morph_bake` reports through its own `report`; the step bake
  keeps trunk's reads;
- the fix text (as built, 759345686, C3's ruling): one remedy, the one that holds in all three cases (a
  reveal after a warp, beside one, a warp starting on a part), named as the call the SDK's refusal types:
  "Warp and reveal a path made of the plot's points instead, whose curves are Manim's:
  VMobject().add_subpath(plot.points).match_style(plot). A partial trim under a warp is measured on the
  curve's parameter, which this evaluator does not yet keep through a warp." V1's earlier "reveal the curve
  before the warp, or reveal a copy and warp the whole one" is dropped: for a warp after a partial reveal it
  is already so and fixes nothing. A test holds the SDK's remedy and this fix to the same call.

It is decided from each step's values, so:

- `Create` and then `ApplyMatrix` is never refused: the trim is whole whenever the warp holds;
- a chained warp and a warp that starts while a partial trim is held are refused by the same test, with no
  rule about order;
- a hand-written package is refused where a value-dependent refusal can be exact. A rule at load would need
  the trim's value over every instant the warp holds, and would refuse too much or too little where the
  trim reads a runtime input.

This changes one thing for a hand-written package: a native `ParametricCurve` with a partial trim under a
warp draws a share of the warped chords today and is refused in head B. None found in the repository (the
trims counted in 4.3 are on unwarped nodes).

**Head C, the follow-up: the parameters kept through the warp's capture.** No schema change; version 30's
text already says what it draws. From reading `captures.cpp` and `scene.cpp`, not from a spike:

- the capture keeps the sampling's `params` beside the captured points (`warp_start`), and the warp's
  output keeps them parallel to its anchors: a warp maps segment i to segment i, so anchor j's parameter is
  vertex j's. A second warp captures the first's output with its `params`, so chains need nothing more;
- the cut finds the segment by parameter, as in 5.1. Inside a segment the end is the warp's image of the
  curve's own point: the function evaluated at `t` under the capture's context (the capture already holds
  the reads taken at the clip's start), mapped as the warp maps a captured point at this step, and placed on
  the warped segment by 5.2's rule. For a chain, each capture keeps the map that brought a source point to
  it;
- price: about 150 lines of source in V1's `captures.cpp`, `path_ops.cpp` and `scene.cpp` and about 200 of
  tests; it deletes head B's engine refusal and the SDK check. The uncertain part is the chain's point map,
  which was not read deeply enough to bound; a cheaper form that places the end by the parameter's
  linear share inside the warped segment is not sound (5.2: 0.56 px on an unevenly traversed line) unless
  the capture's sampling is also refined in the parameter.

**How often the owner's scripts need it** (a shape match, not a run: `rev2/scripts/r3_count_warp_reveal.py`
over `~/.local/share/palladion-manim-ref/`, 4,334 files, 9,941 classes; text patterns only, aliases and
containers not followed):

- 1,226 names are bound to a plot (`.plot(`, `.get_graph(`, `ParametricFunction(`, `FunctionGraph(` and the
  like) in 739 scene classes; 567 of them are under `Create`, `Write` or `DrawBorderThenFill`, 15 under
  `Uncreate`, `Unwrite` or `ShowPassingFlash`.
- A warp class or method (`ApplyMatrix`, `ApplyPointwiseFunction`, `ApplyFunction`, `ApplyWave`, `Homotopy`,
  `.apply_matrix(`, `.apply_function(` and the like: 63 calls in the whole set, `Wiggle` left out because it
  is not a warp in this tree) is applied to **0** of those names. So no plot name has a warp and a later
  reveal.
- Following no names: 2 classes hold a plot and a warp of anything. They are one scene and its repair copy
  (`S05_WhichReflectionFlips`): `flip_copy = orig.copy()` of a `FunctionGraph`, then
  `flip_copy.animate.apply_function(...)`, then a `FadeOut`. No reveal follows the warp.

Nothing in the set meets head B's refusal. The one scene that warps a plot's copy never trims it, so this
design does not touch it.

## 6. The clip rule

### 6.1 The text that exempts trimmed curves, and whose it is

- **V7's plan, M2** (`docs/doperpowers/plans/2026-12-05-p1-c3-v7-plots.md:44`): "*Left whole, by decision
  (2026-12-09, `C1`; the third by `V1`'s read):* a curve that can show a fill, a warped curve, and a trimmed
  or dashed curve. A trim or dash measured on the clipped remainder would slide and rescale as the view moves
  (proportion trim counts the clipped segments, a Manim dash spreads its count over the visible part), so
  whether a curve has one is fixed at preparation and such a curve is not cut." Line 93 repeats it: "for a
  Screen node whose curve cannot show a fill and has no trim or dash".
- **The clip's contract** (`cpp/eval/include/palladion/eval/curve_clip.h:186-191`): "A trim and a dash are
  measured along the whole curve, so a trimmed or dashed curve keeps its whole polyline too: cut first, its
  dashes would be laid along the remainder in the box and slide as the view moves
  (ADashedPoleKeepsItsDashesAsTheViewMoves). Left whole, then: a curve that can show a fill, a trimmed or
  dashed curve, and a warped one".
- **The code** (`cpp/eval/src/scene.cpp:178-182`, `clips_curve`): `... && !p.ops.any`, with the comment "Nor a
  curve with a trim or a dash (prepared before this is narrowed): they are measured along the whole curve,
  and on a clipped remainder they would slide as the view moves." `scene.h:123-127` says the same in the
  `NodeGeometry::Kind::Path` comment.

It is in none of the root spec, the C1 foundation plan's `K5.d` page or the C3 composite (searched). So it is
V7's: the plan's M2 decision and `curve_clip.*` (the interface ledger, `phase1-interface-ledger.md:127`: "`V7`
holds `curve_clip.*` and `K5.d`'s writer with `V1`'s read"), plus V1's read of the one line in `scene.cpp`
and the comment in `scene.h`. The design session is told because a plan bullet changes; nothing of main's
moves.

The stated reason is "cut first". When V1 read it, the cut ran in the scene's evaluation, before trim and
dash. The same day the clip moved into the snapshot writer, and C1's condition as recorded in M2 is the order
"sample, warp, dash and trim, bounds, and the cut where the frame's snapshot is written". In that order a
trim is always taken on the whole curve and the cut follows it, so the reason no longer applies to an
undashed trim. The change keeps C1's order and narrows the exemption: **`!p.ops.any` becomes `!p.ops.dash`.**
A dashed curve stays whole (clipping hundreds of dashes is not needed here and its test stays). The narrowing lands
only together with the closure rule of 6.4.

### 6.2 The run: a parameter cut, then the engine's clip, near a pole

`scripts/e6b_engine.py` (palladion-cpu). The proposal is emulated with the engine's own clip and no code
change: the unrevealed plot's float64 sampling is cut by parameter in Python and written as a `SampledCurve`
node (a NaN row between pieces). A `SampledCurve` without a trim is a clipped curve, so the snapshot's clip
runs on the cut polyline: cut first, clip after. The self-check, the plot against its own whole sampling
written that way, is 0 differing pixels in all 7 cases.

What the snapshot writes (`out/e6b_clip_points.txt`):

| frame of 240 | trunk's reveal draws | cut, before the clip | cut then clip draws |
|---|---|---|---|
| `tan`, 58 (reaching the first pole) | 180 points, 1 run, largest \|y\| 1024 | 180 points, 1,541 | 179 points, 1 run, 1024 |
| `tan`, 59 (just past it) | 243 points, 2 runs, 1024 | 210 points, 1.85e9 | 203 points, 2 runs, 1024 |
| `tan`, 183 (past the second) | 604 points, 3 runs, 1024 | 580 points, 1.85e9 | 566 points, 3 runs, 1024 |
| `tan`, 240 (the end) | 719 points, 3 runs, 1024 | 733 points, 1.85e9 | 719 points, 3 runs, 1024 |
| `1/x`, 120 (at the pole) | 230 points, 1 run, 1024 | 233 points, 5.4e8 | 230 points, 1 run, 1024 |
| `1/x`, 121 | 294 points, 2 runs, 1024 | 262 points, 5.4e8 | 256 points, 2 runs, 1024 |

Rendered frames, trunk's reveal against cut-then-clip (1920 x 1080, `pld-overlay-pdl` then `pld-tier0`), for
`tan` with breaks declared (28 frames), `tan` traced only (26) and `1/x` (22), including the frames either
side of each pole: at most 954 pixels differ, by at most 9 codes of 255; the readings of `tests/parity/measure.py`
differ by at most 0.031 px. On the frames just past each pole the two pictures are pixel-identical. A reveal
that crosses a break draws within the tolerance of trunk's, clipped.

### 6.3 The trap is a present defect

`scripts/e7_trap.py`, binaries from 8ea4b5d39 (#337's head with the workload), the plot alone on default
`Axes`, `Create(g, rate_func=linear, run_time=1)` at 60 fps:

```
g = ax.plot(lambda x: math.tan(x), x_range=(-3, 3), discontinuities=[-pi/2, pi/2])   # math.tan: a SampledCurve
```

- never revealed, frame 0: 3,072 points, largest |y| 1024.0;
- revealed, frames 30 and 59: largest |y| **75,000,000.0** units (1.0125e10 px). The trim is tracked, so the
  curve is left whole for the package's life, the frames after the reveal included;
- `pld-overlay-pdl --frame 59 --size 1920x1080` exits 1: "overlay.steps[0].draws[0]: a point
  -10124999384.562872 pixels from the origin, beyond the reference's range of 2^24". Frame 1 is drawn; 15, 30
  and 59 are refused.

The same for `ax.plot(lambda x: 1/x if x != 0 else math.inf, x_range=(-3, 3), discontinuities=[0.0])` (refused
from frame 30) and for `ax.plot(np.tan, x_range=(-3, 3), samples=801, discontinuities=[...])` (from frame 15).
The traced plot's range-form reveal keeps the clip (1024.0) and renders. Not run: what the GPU tiers draw
from those vertices. Reach: `discontinuities=` appears in none of the owner's 3,703 scripts (grep), so the
census does not hit it; a sampled plot without declared discontinuities stayed inside the box in these cases.
Head A2's `!p.ops.dash` fixes it. For issue #2 whatever happens to this head.

### 6.4 The closing join: real, on trunk today, and kept through the clip in head A2

**The read's case is real** (ruling 2). An open polyline in the IR is not an open stroke: the stroker closes a
subpath whose first and last scene points are equal (`manim_points_equal_2d`, `cpp/curve/include/palladion/
curve/stroke.h:65-72`, `stroke.cpp:701-728`) and draws a join there. The clip ends a run at every segment it
does not draw (`curve_clip.cpp:262-302`), so a closed curve that leaves the box comes back as two runs, the
first starting at the seam and the last ending at it, and neither closes: the join becomes two butt caps.

Run on trunk 4a1fa4e83 (`rev2/scripts/r2_closing_join.py`, `rev2/out/r2_closing_join.txt`; the five
`*_seam.png` crops are not filed), 1920 x 1080, stroke width 40 (54 px), miter joins, the seam at pixel (690, 675):

```
f(t): u = 1 - t*t;  (-2 + K*u*(1 + t), -1 + K*u*(1 - t), 0)      t in [-1, 1]    # a closed loop from (-2, -1)
```

| case | what the snapshot holds | the miter's outer corner at the seam |
|---|---|---|
| `K = 1000`, untrimmed: the clip runs (trunk today) | 2 runs, largest \|y\| 1024 | **missing**: mean code 0.0 |
| `K = 1000`, `trim_end = 2.0` set on the node: the curve is left whole (trunk today) | 1 run, largest \|y\| 1184 | drawn: 255.0 |
| `K = 2`: inside the box | 1 run | drawn: 255.0 |
| the read's square as a sampled plot of 5 samples reaching \|y\| 2047: clipped, against left whole | 2 runs (largest \|y\| 1024) against 1 | missing against drawn |

Clipped against whole, the loop differs in 729 pixels by more than 8 codes (767 by any amount), the largest
255, all in columns 663 to 689 and rows 675 to 701: the 27 x 27 px corner below and left of the seam. The
square: the same 729 pixels.

**It is a present defect, not one the narrowing introduces**: the first row is an untrimmed traced curve on
trunk. The narrowing would extend it to trimmed curves, which trunk leaves whole. For #2 as it stands.

**Reach.** A pole never produces it: a break splits the sampling into pieces before the clip (`tan` unclipped
is already 3 runs), and a piece that ends at a break does not end where it started. It takes one continuous
piece that is closed by coincident ends, leaves the box (128 frame heights each way) and returns: a closed
parametric loop at a large scale or under a deep zoom, or a sampled polyline with far points.

**Head A2's rule (binding as a property): a subpath the stroker would close is drawn with that join through
the clip, for trimmed and untrimmed curves alike.** Whenever the clip keeps both the first and the last
segment of such a subpath, the picture at the seam is the unclipped curve's. It covers the untrimmed curve
(today's defect), a trim held whole after a reveal, and a partial trim whose visible part ends back on its
start. Tested by this frame: the 120 px window about the seam, clipped against whole, with no pixel
differing by more than 8 codes (A2c).

How, as advice to the implementer: the clip emits the run that ends at the seam and the run that starts at
it as one run, the seam an interior vertex, so the stroker draws its ordinary join there and the two new
ends are on the box, off screen, as any clipped run's are. The test of "would close" is the stroker's own
predicate on the points the stroker will see, not a second rule in the clip. A subpath wholly inside the
box is one run and closes as now; where the seam itself is outside the box there is no join to keep.

**Owners, and the contract as decided.** The weld is in `curve_clip.cpp` (V7 with V1's read). It preserves `cpp/curve`'s closure contract, which main stated (binding):
(i) a subpath that draws (has a verb other than a move) is stroked closed when `manim_points_equal_2d(first, last)` passes, on the points placed in scene units in double, in that argument order; the test is asymmetric (its relative term is taken against the second point), so the weld must not swap the ends;
(ii) an explicit Close verb closes its subpath whatever the points are; dropping a Close opens a loop, and adding one closes a stroke the release leaves open;
(iii) a Move starts a subpath, and a drawing verb after a Close starts a new one at the same first point; a weld that merges or splits subpaths changes which ends get tested;
(iv) the stroker decides the snap onto Cairo's 1/256 grid itself, from the exact device points, so a subpath the clip does not cut reaches the stroker with its verbs and points bit-identical; a cut piece's ends are its crossings, and it closes only if they pass (i).

**As built (A2).** The weld's test is the stroker's own on the values the stroker will be given (C12's ruling, through main): the draw's scene map from `eval::draw_scene_map`, which both writers call, and which joins every key that reuses a cut. A subpath that passes the test has its implicit closing segment clipped too, so a closing edge that crosses the frame is kept when every authored edge misses the box (a defect on trunk for untrimmed curves, which A2 fixes). Past the rebase switch, `decide_rebase` cuts again on re-based coordinates; there the weld is not applied (`rebased_draws` takes the unwelded cut, by a flag in `drawn_once`'s key; provisional, pending C12's choice between this and deciding the weld on the re-based values), so a re-based closed stroke cut by the box shows two caps at the seam where the stroker would close, the limit of `view_cut(Stroke)` on #2 (issuecomment-7667151283). Named limit: ends within one 1/256 px device step keep a sub-step segment, since the clip cannot know device pixels (iv).

**Landing.** `!p.ops.any` to `!p.ops.dash` and the weld are one change, head A2. The narrowing does not land
alone.

## 7. The SDK side and the V5 hand-over

`python/palladion/plot/functions.py`, `ParametricFunction._reveal` today: a sampled plot returns `trim_start`
and `trim_end` Changes whose values are `_piecewise(shares, _clamped(f(p)))`. A traced plot makes a tracker
on its first call (`_reveal_share`), and its Change's value function rewrites `node.components` into the
range form inside the compile's transaction (`ranged()`, `_with_param`, `node._range_form_of`).

**After:** the traced branch is the sampled branch with `shares = [(a, s(t)) for a, t in
self._manim_curve_knots()]`, where `s(t)` is 0 and 1 at the range's own ends, `(t - t_min) / (t_max - t_min)`
between, and `a` itself where `t_min == t_max` (4.1). One code path, no state. Deleted: the tracker and
`_reveal_share`, `ranged()`, `_with_param`, `_range_form_of`, `visible_range`, and the `_copied` override. A
plot whose range reads a value (`x_range=(a, tracker.value)`) is unchanged: still refused for a reveal,
still sampled as its end moves.

V5's callers, read in `python/palladion/animation/`:

| caller | what it asks | after |
|---|---|---|
| `ShowPartial._set_up` (`creation.py:104`), via `_revealed` | `m._reveal(start, end)` per drawn member, inside `_prepare`, again at each hand-over | the same call; the answer is two-at-most trim Changes, equal every time it is asked |
| `Create`, `Uncreate` | end only; `Uncreate` by the reversed rate | `trim_end` 0 to 1, or 1 to 0; at 0 the trim is (0, 0): the curve's single point at its start, readable, and stroked as a zero-length subpath is (nothing under the default butt cap, a dot under round caps; 4.2), where the range form has 65 coincident points there |
| `DrawBorderThenFill._set_up` (`creation.py:351`), `Write` | `_revealed(m, None, _border_end)` and paint Changes on `m._paint_nodes()` | trim and paint now land on the same node |
| `ShowPassingFlash._set_up` (`indication.py:222`) | both ends, and `m._reveal(0, 1)` for the finish, keyed by `(node, prop)` | two Changes, two keys, both found; at alpha 0 the trim is (0, 0) and towards alpha 1 it closes on (1, 1), the point at the curve's end, as the release's does (2.1) |
| `_check_whole` (`creation.py:139`) | writers and held values of the trim, or of a tracker carrying `visible_range` | takes its existing trim branch; the `ranged` branch (lines 154-163 and 181) is dead and V5 may delete it |
| the reveal's checks (`creation.py:132`, beside `_check_dashes`) | | **one check added**: the warp refusal, below |

`MoveAlongPath` is not in the table (ruling 10). Revision 1 said its check of a path's trim
(`movement.py:142`) would now see a plot's reveal. It cannot: a plot is a `Mobject` with no points Python
holds, and `MoveAlongPath._plan` calls `_local_curves`, which refuses at `movement.py:224` ("its geometry is
the build's (not points Python holds) ... move along a path") before the trim check is reached, for a
revealed plot and a whole one alike (`runs-3c-6/results.md`, section 3(c), trunk). The authoring grid moves
the graph along a `Line`, so its cell says nothing about this. The proposal changes nothing here. For the
record, the release walks the partial curve (2.1); if plots become walkable, a partial reveal is refused
there as it is for a path, where V5's `WALKS_WHOLE_PATH` already refuses the control.

**The warp refusal in the SDK** (ruling 3), one check in V5's `creation.py`, modelled on `_check_dashes`,
which already asks `compiler.writers(node, "geometry")` and `compiler.before`, about 20 lines and its tests.
For a member whose reveal is measured on the parameter (a traced plot):

- a reveal class with a warp of that node before it or beside it is refused. As built (5646a8090, V5's
  read): "`Uncreate` at <file>:<line> of ParametricFunction <key> after ApplyMatrix: a plot is revealed by
  its parameter range, which this build does not yet keep through a warp; warp and reveal a path made of
  the plot's points instead, whose curves are Manim's: VMobject().add_subpath(plot.points).match_style(plot)".
  One remedy for every case, typed as code (`set_points` is refused here; `add_subpath` is Manim's name and
  returns the path). The path's points are the plot's, so it is the release's own picture: a path's
  `Proportion` is its curves, and a warp keeps a path's curves. Checked against a run of the release (golden
  `v7_remedy`, V10's leave): after the warp, and the warp on a part, the engine draws the release's points at
  every frame to float64 arithmetic (within 6.7e-14). Beside a warp the engine composes the warp with the
  reveal, while the release shows only the animation listed last (C3 AD18's named difference,
  `docs/doperpowers/plans/2026-12-05-p1-c3-authoring-math-charts.md:151`; every frame from 1 differs, by
  1.5 units at the end), so that case is held to the engine's composition. Only warps write a node's
  geometry (`compiler.warp` is the one recorder), and the engine's geometry track holds only warp clips, so
  a morph before, beside or after a partial reveal is refused by neither (tested with `ReplacementTransform`);
- a warp of that node after a reveal is allowed where the trim held when the warp starts is known to be
  whole (`compiler.held(node, "trim_end", at=warp)`, as `_check_whole` reads it): `Create` then `ApplyMatrix`
  builds. Where it is known and not whole (a `Create` held at half by its rate, an `Uncreate`), refused with
  the same remedy;
- where the SDK cannot know (a trim that is an expression), it builds and the engine refuses with
  `PLOT_TRIM_UNDER_WARP` (5.6). No wrong picture either way.

Today these scenes build and draw the whole warped curve silently (5.6), so the refusal replaces a wrong
picture, not a right one.

**An author's own trim on a traced plot, exactly** (ruling 10). Trunk refuses it at a reveal ("a plot is
revealed by its parameter range, and its own trim would cut the revealed part"). That reason is gone, and
the plot then follows the rule a path and a sampled plot follow today. That rule, from a run on trunk
(`rev2/out/t_trunk_batch.txt` T5: `trim_start = 0.25`, `trim_end = 0.75` set on the node, then
`Create(linear, 1 s)` and a wait, 60 fps), is the same for a `Line` and a sampled plot:

| frame | 0 | 10 | 15 | 30 | 45 | 60 | 63 (after) |
|---|---|---|---|---|---|---|---|
| trim | (0.25, 0) | (0.25, 0.167) | (0.25, 0.25) | (0.25, 0.5) | (0.25, 0.75) | (0.25, 1) | (0.25, 1) |
| drawn | nothing (0 points) | nothing | a single point | [0.25, 0.5] | [0.25, 0.75] | [0.25, 1] | [0.25, 1] |

`Create` leaves the authored start in place and overwrites the authored end: the end runs from 0 to 1, so
nothing is drawn for the first quarter of the reveal, and the reveal finishes at (0.25, 1). The authored
end, 0.75, is not restored. (Once V1's reversed-range head lands, 4.2, those first frames are drawn
and read as the equal range (0.25, 0.25): the single point at the start, where today a reader reads zeros.) It does not reveal the pre-trimmed part from its own start to its own end,
which is what the release does with a mobject cut by hand (from source, not run). That is V5's rule
("a forward reveal moves the end of the range and leaves a start the author set where it is",
`_check_whole`'s docstring, and `test_a_reveal_keeps_a_start_the_author_set`), and the traced plot joins it
as it stands (decided by the design session, section 13). In the repository an author's trim is set on a traced plot three times, all in tests of
today's refusal (4.3).

**`ArcLength` on a traced plot's node** is refused at the reveal by name (4.4), where trunk reveals it by
its range regardless (`test_a_traced_plot_trimmed_by_arc_length_reveals_its_range`, which becomes the
refusal's test).

What could break, each checked against the code read:

- **A second build of the same scene.** Nothing of the plot is written at the reveal, so there is nothing to
  restore. The plan's sentence that the plot's `_reveal` "waits for" the rollback that follows reads (#127)
  stops applying. `test_a_refused_reveal_leaves_the_scene_as_it_was` holds trivially.
- **Compile rollback of the trackers.** There are none.
- **`_reveal` asked twice in one hand-over.** A pure function of the handle's constants.
- **A group holding a plot.** `drawn_members` gives the plot as a member with points; each member's progress
  is `anim.alpha(p, i, n)`, an expression, and `_piecewise` already builds its `where` chain from one (the
  sampled branch does this today). One `where` for a plain plot, up to three knots a declared piece. A
  lagged member waits at trim (0, 0), the point at its start (9.2).
- **`Uncreate` then `Create`.** Refused by `_check_whole` through the trim branch, as a path's is; the test
  exists and its message does not change.
- **A copy.** No tracker to re-make; `test_a_copy_of_a_compiled_plot_makes_its_own_tracker` is removed, and a
  copy's independence is the plain rule that two nodes have two trims.
- **A dashed plot.** `DashedVMobject(plot)` is built from Manim's points as a path resource
  (`geometry/dashed.py:401-405`), never a `ParametricCurve`, so `Create`'s dash-by-dash route is untouched.
- **`Uncreate` and the flash have no picture test on trunk** (as built, head B adds it: the golden's rows, the
  flash's 1/60 included, and `test_an_uncreate_and_a_flash_of_a_traced_plot_draw_the_part_manims_draw`, each
  end held by 5.2's contract and against the release, the one named difference in section 2). The authoring grid's `graph` cells for the seven
  reveal classes read "builds", but only a qualifying introducer gets the comparison at its final rest
  (`tests/parity/authoring/record.py:59`) and `Uncreate` does not finish whole, so its cell establishes
  nothing about what is drawn. The golden `v7_reveal` holds `Create` (linear) only. **The test that
  establishes them:** `tests/parity/generators/v7_reveal.py` gains rows from the release for `Uncreate`
  (linear, at 0.25, 0.5, 0.75 and 1) and `ShowPassingFlash` (width 0.4, both ends, at 0, 0.5 and towards 1),
  and `python/palladion/plot/tests/test_reveal.py` gains an engine-frame test,
  `test_an_uncreate_and_a_flash_of_a_traced_plot_draw_the_release_part`, that evaluates those frames and
  compares both ends of the drawn path with the golden's, within the registered tolerance. The present
  evidence that trunk's `Uncreate` and flash are right without a warp is `runs-3c-6`'s control (0.04 px on
  the whole box, 0.15 px in the end windows, three alphas).

## 8. Every file, by owner

Head named in the last column. Sizes are estimates from the code read.

| owner | file | change | size | head |
|---|---|---|---|---|
| main (schema) | `cpp/ir/schema/package.fbs` | `TrimMode`'s comment (4.2) | about 30 comment lines; no binary change | B |
| main | `cpp/ir/schema/version.toml` | 29 to 30, fingerprint unchanged | 1 line | B |
| main | `python/palladion/ir/schema_fb.py`, `python/palladion/core/` | none in the recommended form (4.3: a regenerated enum and one line in `TRIM_MODES`) | 0 | B |
| main (`cpp/curve`) | `include/.../stroke.h` | none expected: `manim_points_equal_2d` is already public; its owner confirms it is the closure contract the clip preserves (6.4) | 0 | A2 |
| V1 (`cpp/eval` shared) | `src/scene.cpp` | `Preparer::geometry`: `prepare_ops_source` for a constant `Kind::Path` source (about 3) | about 3 | A1 |
| V1 | `src/scene.cpp`, `include/.../scene.h` | `clips_curve`: `!p.ops.any` to `!p.ops.dash`, its comment, and the `Kind::Path` comment | about 8 | A2 |
| V7 with V1's read | `src/curve_clip.cpp`, `include/.../curve_clip.h` | the closure kept through the clip (6.4); the contract's exemption paragraph (6.1) | about 40, and 15 comment lines | A2 |
| V7 with V1's read (`K5.d`'s writer) | `src/frame_snapshot.cpp`, `src/scene_impl.h` | **As built, not none** (V1's read): `eval::draw_scene_map`, the one function that gives the scene map the stroker will be given for a draw (the relative map narrowed once under the view group, otherwise the narrowed world); the Realizer writes `Draw2D.scene_map` from it and passes it to `drawn_once`, `rebased_draws`, `drawn_path` and the clip; `drawn_once`'s key holds it by its bits; the map-less `drawn_path` overload is removed. A trimmed curve becomes a `clipped_curve`, so it takes that flag's routes: `drawn_once`, `rebased_draws`, `keeps_plain`, `drawn_path`. `rebased_draws` takes an unwelded cut (6.4) | about 40; the frame test A2e | A2 |
| V1 | `src/plot.cpp`, `include/.../plot.h` | `sample_curve` also returns each vertex's parameter | about 20 | B |
| V1 | `src/scene_impl.h` | `NodePrep::Sampling` holds `params` | about 6 | B |
| V1 | `src/scene.cpp` | the three sampling sites keep `params` (about 12); the path-operations branch of `run_geometry` calls the parameter cut for a curve, takes 5.5's route where the sampling is incomplete, and marks a partial trim under a warp with its reason, an enum beside `complete` (5.6) (about 35) | about 47 | B |
| V1 | `src/path_ops.cpp`, `include/.../path_ops.h` | the cut by parameter with its cache by the sampling's identity (5.1); the single point at equal ends; with a dash, the span on the whole sampling; the contract text (5.2) | about 110 | B |
| V1, its own head ahead of B | `src/path_ops.cpp` (`compute`) and the `TrimMode` header's line | a reversed range drawn and read as the equal range, for every source (4.2) | V1's | V1's |
| C3 | `cpp/ir/diagnostics/c3.toml` | `PLOT_TRIM_UNDER_WARP`. **As built:** its fix carries the SDK's one remedy, the same call (5.6; a test holds the two together) | about 8 | B |
| V7 with V1's read | `src/frame_snapshot.cpp` | `realize` collects (node, time) for the new reason; `snapshot` reports one `PLOT_TRIM_UNDER_WARP` per entry, for geometry that draws (1138-1145); the self-check compares the fast path's set with the reference path's | about 20 | B |
| V1 | `morph_bake` | a bake that evaluates geometry reports a refused trim through its own `report`. **As built:** no edit to `src/reads.cpp` or the step bake; no read is refused and none changes what it returns (C3's ruling at execution; trunk refuses no box read of an unresolved curve either). `frame_snapshot.cpp` reports through `path_refusal` (scene.h), which names both reasons | about 10 | B |
| V1 | `src/range.cpp`, `src/static_path.cpp`, `src/validate.cpp` | none. `range.cpp` refuses a curve's points for a box read (`path_of`, `Geo::Curve`) and bounds its footprint from the whole curve inflated by the tolerance, which contains any part of it; `static_path.cpp` already lists the trim among geometry's inputs | 0 | B |
| V1, V7 | `cpp/eval/tests/` | A1: the lift's bytes. A2: `curve_clip_test` (a trimmed pole curve is clipped; the closed loop keeps its join, trimmed and untrimmed; the dashed test stays). B: `plot_test` (parameters parallel to points), `path_ops_test` (the cases of B3 on the evaluated path; T1's function forward, in reverse and fresh; equal ends; a break; a descending range; a zero span; [-1e16, 1]; a dash), `curve_reuse_test` (B1's count; `ATrimOfAReusedCurveRunsAtEveryUse` still holds), the stair of 5.5, the warp refusal in each place of 5.6 (a drawn node, a hidden node, what a read by another node sees, a morph bake) and `Create` then a warp | about 400 | A1, A2, B |
| N1 | `cpp/scene/src/worker.cpp`, `writer.cpp`, `writer.h`, `cpp/scene/tests/corpus_test.cpp` | **As built, not none**, all under C12's leave, with N1's author reading the hunks when each pull request is pushed. **A2:** N1's writer builds each draw's scene map through `eval::draw_scene_map` and passes it to `drawn_once`; the map joins, by its bits, the in-frame comparison of a cut (`writer.cpp:229-233`) and the narrowing memo's key (`:281-289`); M3b's cut-memo key is a third, which N1 adds at its merge. The cost: every reuse of a cut already keyed on the world by bits, so a clipped curve in view already missed on every camera frame; the map adds no miss and costs tens of ns per clipped curve per camera frame (N1's read). **B:** N1's frame program is a second snapshot producer: it reports a refused path through `eval::path_refusal` with its reason (`Writer::refusal`), and its verify mode's scene and effect comparisons compare `refusal` where a path is incomplete. **Corpus cases** (in A2 and B): a trimmed curve under a moving view, the trim moving too, clipped; a closed loop that leaves the box and returns, stroked, in all modes, with a panned frame; the weld keyed on the scene map (one world's bits split two ways between the view group and the node); a partial trim under a warp named in every mode. The rest of this cell stands: nothing in `cpp/scene` reads the trim mode; the geometry memo's key (`worker.cpp` `geometry_key`) already holds `TrimStart`, `TrimEnd`, `DashOffset` where `p.ops.any` (head B keeps `ops.any` set for a trimmed traced plot), the curve's tolerance exponent, the step's reads and the instant where the geometry reads time. `clipped_curve` is read at five places (`writer.cpp:223, 259, 583, 605`, `open.cpp:264`), and A2 changes the meaning at none | about 60 of source, about 150 of tests | A2, B |
| V7 | `python/palladion/plot/functions.py` | section 7: the traced branch, the `ArcLength` refusal, the module docstring's reveal paragraph | about -70, +25 | B |
| V7 | `python/palladion/plot/tests/test_reveal.py` | 13 lines over about 10 tests read the tracker form (`_revealed_ends`, `_reveal_share`, `t_range == (0, 1)`); rewritten to read the trim. `test_a_mid_reveal_frame_draws_the_half_range_plot` compares ends at 1e-5 units, and the end is now within the tolerance (1.2e-4 units; measured 6e-5): its bound becomes the tolerance. The `ArcLength` test and the three own-trim tests change sides. New: the `Uncreate` and flash test of section 7, the readers of 9.2 at the four empty states | about 180 | B |
| V7 (V10's leave) | `tests/parity/generators/v7_reveal.py`, `tests/parity/goldens/v7_reveal.json` | rows for `Uncreate` and `ShowPassingFlash` (section 7), the flash's 1/60 included (V10's note; V10 regenerated them byte-identical) | about 25, and the regenerated golden | B |
| V7 (V10's leave) | `tests/parity/generators/v7_remedy.py`, `tests/parity/goldens/v7_remedy.json` | **added at execution:** the release's dry run of two scenes the warp check refuses, the plot's points at every frame, which the remedy's path is held to (section 7) | about 60, and the golden | B |
| V7 (#339) | `perf/workloads/path_reveal/measure.py`, `README.md` | the traced arm's wire differs between trees by design: `wire_identical` exempts it by name and the README says why; the rows | about 15 | A1, B |
| V5 | `python/palladion/animation/creation.py` and its tests | the warp refusal (section 7), one typed remedy (`_PLOT_WARP_REMEDY`); tests: the refusals, each remedy built and held to the release's run (or, beside, to the engine's composition), morphs not refused, the remedy and the diagnostic's fix naming one call; the dead `ranged` branch removed, which lands only with V7's `_reveal` change | about 50 | B |
| V10 | `tests/parity/authoring/outcomes.toml` | the `graph` cells of `Create`, `DrawBorderThenFill`, `ShowPassingFlash` (two), `Uncreate`, `Unwrite`, `Write` read "builds" today and are expected to stay; the warp classes' `graph` cells involve no reveal. Rerun, edit only a cell that moves | 0 expected | B |
| design session | `docs/doperpowers/plans/2026-12-05-p1-c3-v7-plots.md` | M2's "Create on a plot" bullets and the "Left whole" bullet | | A2, B |

## 9. What moves on trunk, and how each is re-established

Searched: every Python file under `python/`, `tests/`, `examples/`, `perf/` and `cpp/` that builds a plot
(`.plot(`, `FunctionGraph(`, `ParametricFunction(`, `plot_parametric_curve(`, `plot_polar_graph(`), for a
reveal of it.

| what | does it move | re-established by |
|---|---|---|
| A scene that reveals a traced plot: its wire holds trim clips on the plot's node where it held a tracker node, its clip and the range-form expressions | yes, every one | frames, below |
| `examples/foundation_seams`, digest pinned in `python/palladion/timeline/tests/test_supported_bytes.py` | **predicted no** in the recommended form, until head B runs it: its two plots come on by `FadeIn` (`scene.py:167-168`), not `Create`, an unrevealed plot's wire is untouched, and the digest excludes the schema version (`test_supported_bytes.py:38`, the read's check). Yes under 4.3 with the mode set at construction | head B runs the pinned test; under 4.3, `pld-ir keys` equal at every frame before and after, then a new digest |
| The other four supported examples | no: none builds a plot | |
| `perf/workloads/path_reveal`, arm `create_plot_traced` (#339): `measure.py` requires the trees' wires identical apart from the version | yes | the frames below at the arm's parameters; the check exempts the arm by name |
| `tests/parity/camera/s14` (the owner's `S14_P14Solve`, which has `Create(par)` on a traced parabola) | no: the registered comparison builds calls 18 to 22 from an authored state, and the `Create` is a call before the stretch (`scene.py:205`, `:254`); its quantities are the dots | when the whole translation builds, its own registered frames |
| `tests/parity/authoring`: `graph` under the seven reveal classes | the wires move; the outcome is "builds", and only a qualifying introducer is compared at its final rest, so `Uncreate`'s cell shows nothing of its picture | the grid's own run for the cells; the golden rows and the engine test of section 7 for `Uncreate` and the flash |
| `tests/parity/goldens/v7_reveal.json` | its `Create` rows no: they are the release's numbers. It gains rows (section 7) | the test that reads it now reads the trim's value through the knots map |
| `python/palladion/plot/tests/test_reveal.py` | its assertions on the tracker form; the `ArcLength` test and the own-trim tests | rewritten (section 8) |
| A package that trims a `ParametricCurve` by `Proportion` by hand | its picture, to the parameter's share | one test in the repository, which compares the engine with itself (4.3) |
| A scene that reveals a traced plot under a warp (`ApplyMatrix` then `Uncreate`) | builds and draws the whole warped curve today; refused by name after | the refusal's tests (B7); none in the examples or the owner's scripts (5.6) |
| A reader of a traced plot's `trim_end` | its value (9.3) | none in the repository |

### 9.1 The frames, from a run

`scripts/e6b_engine.py` (engine, palladion-cpu) and `scripts/e6_release.py` (the release's Cairo raster, the
MacBook), a linear 4 s `Create` at 60 fps, 1920 x 1080, white on black. Frames at the registered proportions
(24, 60, 120, 180, 216, 240 of 240) and between them (7, 37, 83, 101, 131, 173, 211, 239, and more near each
break). Three pictures a frame: trunk's reveal, the proposal emulated (6.2), the release. Read with
`tests/parity/measure.py`, the registered A3 procedure: the white ink's box, whole and in a 0.6-unit window
about the reveal's end; the figure is the worst of centre x, centre y, width and height, in px.

| case (frames) | trunk vs proposal: pixels that differ, largest code | trunk vs proposal, A3 | trunk vs release: worst, at registered | proposal vs release: worst, at registered |
|---|---|---|---|---|
| `sin` (14) | 702, 9 | 0.239 (frame 83), else at most 0.016 | 0.239, 0.055 | 0.078, 0.055 |
| `x*x`, the workload arm (14) | 992, 9 | 0.020 | 0.243, 0.059 | 0.243, 0.059 |
| `exp` (14) | 475, 9 | 0.016 | 0.137, 0.047 | 0.137, 0.047 |
| `sin`, short last curve (16) | 715, 9 | 0.239 (frame 83), else at most 0.016 | 0.239, 0.043 | 0.078, 0.043 |
| `tan`, breaks declared (28) | 954, 9 | 0.016 | by design not the release's picture | the same |
| `tan`, traced only (26) | 954, 9 | 0.016 | the release joins across the poles | the same |
| `1/x`, break declared (22) | 678, 9 | 0.031 | by design | the same |

**Which it is:** everywhere the proposal's picture differs from trunk's, it is within the plan's one-pixel
rule, by a wide margin (worst reading 0.24 px, on one frame; otherwise at most 0.03 px; never more than 9
codes on any pixel). At the registered proportions the proposal's and trunk's distances to the release have
the same worst value (0.043 to 0.059 px) and differ frame by frame by about 0.004 px either way, which is
noise (section 11, B2). At the one frame where they differ most, frame 83 of `sin`, the proposal is the closer
to the release: 0.012 px on the whole box and 0.024 in the end window, against trunk's 0.235 and 0.239. The
plot's anchor box differs by 0.0002 px between the two at that frame (the reader below), so the curve has
not moved; the reading takes a column as ink above 0.05 coverage, and a 9-code difference at the stroke's
tip is enough to move its edge column. That explanation is an inference, not checked pixel by pixel. At
alpha 1 the proposal's frame is trunk's, pixel for pixel, in all seven cases.

### 9.2 Readers of a plot during its reveal

What can read a plot mid-reveal: the schema has four read channels, `Property`, `World`, `AnchorBox` and
`PointsBox` (`package.fbs:88-104`). There is no boundary-point channel: a box is a minimum and a maximum over
points, continuous in them, with no tie to break. The SDK's placement at build (`next_to`, `get_end`,
`get_boundary_point` on the handle) reads Manim's control points, computed in Python when the plot is made
(`_manim_points`), which this change does not touch; `add_updater` is refused by name on this trunk
(`MANIM_IDIOM`, from a probe). The live routes are the box (`mob.live` and `a.always.next_to(b, ...)`,
`mobject/handle.py:443-452`) and the property (9.3).

The reader in every run below: a dot whose translation is `next_to(plot, RIGHT, buff=0.1)` written directly
on the plot node's live anchor box (`node.read_box("anchor", k)`), radius 0.05. In the release the same dot
is placed by an updater.

**Smooth plots, mid-reveal** (`scripts/e6b_engine.py`; `sin`, `x*x`, `exp`, short `sin`; 58 frames from
frame 7 on): trunk's dot and the emulated proposal's differ by at most 0.0027 px.

**The equal-ends states: a point with no length is still a readable point** (ruling 4). Revision 1 drafted equal ends
as empty and did not run its reader there; an empty path reads an all-zero box, which would have moved this
dot from the plot's start to the origin, hundreds of pixels, on a smooth plot. With 4.2's rule (equal ends
are the curve's single point) the reader does not move:

| state, `x*x` on the workload's axes (start (-6.4, -3.05)) | trunk, traced plot | trunk, sampled plot / a `Line` | the release | the proposal |
|---|---|---|---|---|
| `Create`, alpha 0 | 65 coincident points at the start; dot (-6.25, -3.05) | trim (0, 0): 2 / 4 points at the start; dot (-6.25, -3.05) / (-2.85, -1) | 4 points at the start; (-6.25, -3.05) / (-2.85, -1) | trim (0, 0): the point at the start; emulated at frame 0: (-6.25, -3.05), and equal to trunk's for `tan` (-2.421, 0.1069) and `1/x` (-2.421, -0.25) |
| a lagged start (second member of a `VGroup` under `Create`, frames 0 to 29) | the same, every frame | the same | the same state as alpha 0 | trim (0, 0), the same state |
| a reversed finish (`Uncreate` at its end, frames 60 and 63) | the same; the node no longer visible, the reader still at the start | the same | 4 points at the start; (-6.25, -3.05) | trim (0, 0), the same state |
| a zero-width flash, alpha 0 | the same | the same | 4 points at the start | trim (0, 0), the same state |
| the flash closing at alpha 1 | frame 59: dot (-1.2722, 1.2920); frame 60, the finish: whole again | the same | 4 points at the curve's end; (-1.2722, 1.3944) | trim towards (1, 1): the point at the end |

Trunk: `rev2/out/t_trunk_batch.txt` T2. The release: `rev2/out/r8_release.txt`. The proposal:
`rev2/out/r8_engine.txt`, the cut emulated as in 6.2 with equal ends written as a degenerate segment at the
curve's point; frames 0, 1, 7, 120 and 240 of `x*x` equal trunk's dot to four decimals. The lagged start,
the reversed finish and the flash at alpha 0 are the trim state (0, 0), which was emulated at frame 0 only.

What is drawn at these states is the stroke's rule for a subpath of coincident points: nothing under the
default butt cap, which every run here used, and a dot under round caps (4.2).

A reversed range is a different state and does read zeros today, for every source (T7). V1's own head
changes that for every source (4.2); it is not head B's.

**A plot with poles: composite frames against the release's reader** (ruling 8). Revision 1 called the
difference at a pole "a named difference" between two values that are "neither on screen". That was wrong:
its own E6b output has the proposal's dot at (1.498, 0) at frame 182 of `tan`, on screen, where trunk's is at
y = -1.0e9. So it is a visible placement change, decided here from frames. Linear 4 s `Create`, frame j is
alpha j/240; the dot drawn with the plot (`rev2/scripts/r8_engine.py` on trunk's binaries, `r8_release.py`
with the updater, both rendered 1920 x 1080).

`tan` on [-3, 3] with both breaks declared:

| frames | the release (updater) | trunk | the proposal (emulated) |
|---|---|---|---|
| 0 to the first pole (0, 30) | 0: dot (-2.421, 0.1069), drawn. 30: dot at y = -985.8, **not on screen** (its box takes the smoothing handles: points at y from -2,846 to 1,151); 57 and 58: y = 2.5e7 and 3.7e7 | 0: (-2.421, 0.1069); 30: (-1.757, 0.5425); both drawn beside the visible curve. 57: y = 46.75, off screen | the same as trunk, frame for frame |
| between the poles (59 to 181) | dot at (x, 0.4592), **drawn on screen**: the middle of a box that reaches y = -7.5e7 and +7.5e7 | dot at y = -8.3e10, -3.6e8, +3.2e8, +7.4e8 at frames 60, 100, 150, 181; the CPU reference path refuses the whole frame ("a point ... beyond the reference's range of 2^24") | dot at y = 5.482e8 at every frame; the CPU reference path refuses the whole frame |
| after the last pole (182 to 239) | dot at (1.498, 0), (1.896, 0), (2.719, 0) at 182, 200, 239: **drawn** | dot at y = -1.0e9, -7.8e7, -2.3e9; the frame refused | dot at (1.498, 0), (1.896, 0), (2.715, 0): **drawn, where the release's is** |
| 240 | (2.7214, 0), drawn | (2.7214, 0), drawn | (2.7214, 0), drawn |

`1/x` on [-3, 3], the break at 0 declared:

| frames | the release | trunk | the proposal |
|---|---|---|---|
| before the pole (0, 60) | (-2.421, -0.25), (-1.136, -0.375): drawn. 119: y = -2.6e7 | the same two, drawn. 119: y = -15.12, off screen | the same as trunk |
| after it (120 or 121 to 239) | (0.15, 0), (0.1714, 0), (0.7929, 0), (1.864, 0): drawn | y = -3.0e8, +5.1e8, -1.4e8 at 121, 150, 200; the frame refused | (0.1714, 0), (0.7929, 0), (1.864, 0): **drawn, where the release's is** |
| 240 | (2.7214, 0) | (2.7214, 0) | (2.7214, 0) |

**Which side the release is on:**

- **After the last pole, the proposal's.** The dot is at the release's position to the four decimals read
  at frames 182 and 200 of `tan` and 121, 150 and 200 of `1/x`. At frame 239 of `tan` the two are 0.5 px
  apart in x (2.7189 against 2.715): that alpha is inside the release's last curve of the piece, which is taken
  to be section 2's 0.12% case and was not checked, and trunk's x is the proposal's. Trunk shows no dot in this stretch until the final frame, and its
  CPU reference path draws no frame at all there. The reason is the one Revision 1 gave: a box read sees
  the whole curve, never the clip; the proposal's revealed part is a prefix of one sampling, whose heights
  either side of
  the poles are fixed, where trunk's range form runs its break search anew each frame and stops at a
  different height each time.
- **Between `tan`'s two poles, neither engine's.** The release's dot is on screen at y = 0.4592 because its
  curve reaches the same height either side of a declared break (`dt` each side), so the box is symmetric.
  Both engines' samplings stop at different heights on the two sides of a pole (the proposal's largest
  \|y\| there is 1.85e9, 6.2), so the box's middle is half the difference: 5.5e8 for the proposal, steady; -8e10 to +7e8 on trunk, jumping. Neither draws the dot,
  and both refuse the frame on the CPU reference path. The proposal is no closer to the release here and no
  farther. Making the two sides of a break stop at the same height is M2's matter (the breaks as M2 built
  them), for #2; it would put the engine's dot on screen in this stretch too.
- **Before the first pole, neither is the release's, and the two engines agree.** Their dot sits beside the
  visible curve; the release's is off screen because its box takes its smoothing handles. This is the
  plan's contract (Manim's picture, not its points) and does not move.

So the change is accepted as a visible placement change toward the release: in the one stretch where the
two engines differ on screen, the proposal is where the release is. It is tested by these composite frames
on the built head (B5), not recorded as a tolerance effect.

A reader that thresholds a box (`where(box > c, ...)`) can flip one frame apart. It can equally on trunk
under any change of view, since trunk's box moves by the same tolerance with the exponent.

### 9.3 The `Property` channel: a named change of meaning

A reader of a traced plot's `trim_end` (`g.node.read("trim_end")`, `core/nodes.py:519`) sees 1 throughout a
reveal on trunk, because the reveal is carried by a private tracker and the node's trim never moves (T2:
trim (0, 1) at every frame). After the change it sees the reveal's position `s` move from 0 to 1, and
`trim_start` likewise under a flash. That is not a tolerance effect; it is a change of what the property
means during a reveal, and it is the meaning the sampled plot and every path already have on trunk (T2: a
sampled plot's `trim_end` is 0.5 at frame 30). The value is `s`, the knots map's output, which is the
alpha itself only where Manim's sample steps are whole. No file in the repository reads a trim property
(grep for `read("trim`: 0).

## 10. The sampled plot, and other evaluated curves

**The sampled plot's reveal stays what it is**: its node's `Proportion` trim, mapped by `_sample_share`. Its
samples are uniform in the parameter per piece and its segments are its curves, so that measure is already
Manim's. What it lacks is lift 1: `prepare_ops_source` is called for `PathResource` geometry only
(`scene.cpp` `ops_on_resource`), so a `SampledCurve`'s spline is made at every cut.

`scripts/e8_lift1_sampled.py`, `tools/measure`, 9 runs: the same 801-point polyline under the same trim, as
the `SampledCurve` and as a path resource of MoveTo and 800 LineTo, which lift 1 reaches.

| ms a frame | 1 step | 8 steps |
|---|---|---|
| `SampledCurve`, 801 samples (today) | 0.038 | 0.205 |
| the same polyline as a resource (lift 1) | 0.026 | 0.120 |

About a third at 1 step and two fifths at 8. **Recommendation: its own small head, A1, first** (cleared by
the design session; another worker is coding it). It needs no
schema and no judgement of pictures: the spline made once is the spline made per frame, so the snapshots are
the same bytes, which `measure.py`'s `same_snapshots` check shows between a tree with the call and one
without. Head A2, separately, carries the clip after an undashed trim, which is the fix for 6.3 and the thing head B
stands on. Its measure is `path_reveal`'s `create_plot_sampled` arm.

Head A1's call site is general: any constant source held as `Kind::Path` in `NodePrep::geometry` (a
`SampledCurve`; an `ExprPath` realized once). So:

- **`ExprPath`**, constant points: served by head A1's lift. With points that vary per instant, its spline
  cannot be made ahead; not served, and not asked for. Its verbs are Manim's curves, so `Proportion` is
  already the right measure and the parameter measure does not apply to it.
- **Implicit curves** (`ImplicitFunction`): a `VMobject` of the contour found at build, a path resource.
  Lift 1 in #337 already serves it. Nothing here.
- **A plot whose range reads a value** (`x_range=(a, tracker.value)`): explicitly not served. It has no
  fixed whole range to sample once, and stays sampled on each frame its end moves. With the parameter
  measure, the cheap way to drive a reveal by a value is the plot's own trim over a range of numbers.
- **A dashed `ParametricCurve`** written natively: under a trim it is built in head B, with the dashes laid
  along the whole curve and the trim keeping the span between its two parameter points (4.4). Manim's
  dashes "of equal parameter steps" on one are still counted on the evaluator's chords, the same kind of
  defect as section 3's; recorded, not in these heads.

## 11. Acceptance as picture properties, and the order of landing

Each property is judged from a frame (pixels, read by `tests/parity/measure.py`'s registered procedure, or
compared pixel for pixel where the bytes should be equal) or from the evaluated path a frame is drawn from
(`pld-ir evaluate`). A count of samplings appears once, in B1, for the cost property the task binds. Nothing
here checks a check.

**Head A1** (the lift; cleared and being coded):

- A1. With the clip rule the same in both trees (trunk's `!p.ops.any`: the narrowing is not in this head),
  every frame's snapshot hash with the call equals the hash without it, at 1 and 8 steps, on the sampled
  arm and on a sampled plot with declared breaks. The lift changes no picture.
- A1p. `path_reveal`: `create_plot_sampled` moves (expected near 0.026 and 0.12 ms); every other arm's
  before and after are within the runs' spread.

**Head A2** (the clip after an undashed trim, with the closure), shown by frames:

- A2a. The case of 6.3 (a sampled `tan` with declared breaks under `Create`): the CPU reference path draws
  every frame, and at the registered proportions and the frames either side of each pole the frame equals,
  pixel for pixel, the frame of the same visible polyline given as an untrimmed curve (E6b's method, whose
  self-check was 0 pixels in 7 cases).
- A2b. A held whole frame after the reveal (alpha 1, and a frame of the wait after it) equals the
  never-revealed plot's frame pixel for pixel. Revision 1 said "its last frame", which for a linear 60-frame
  reveal is frame 59, alpha 59/60, and is not whole: E7's traced control differs there from the
  never-revealed plot in 576 pixels, 110 of them by more than 8 codes and up to 255, in columns 1212 to
  1308. The curve's last sixtieth, x from 2.95 to 3 (columns 1301 to 1307), is not drawn yet, and the range
  form samples a range that ends at 2.95, so the last piece's vertices before it differ too. At frames 60
  and 75 the two frames differ in 0 pixels (`rev2/out/t_trunk_batch.txt` T6).
- A2c. The closure (6.4): for the closed loop and the square, untrimmed, under a trim held whole and under
  a partial trim whose visible part ends on its start, the 120 px window about the seam equals the
  unclipped curve's with no pixel differing by more than 8 codes; the same at a panned view. Trunk today:
  729 pixels by 255.
- A2d. A dashed curve is left whole: `ADashedPoleKeepsItsDashesAsTheViewMoves` passes unchanged.
- A2e. A trimmed pole curve under a view that moves across K5.d's rebase switch: each frame equals the
  frame of the same visible polyline untrimmed at that view (the four `clipped_curve` routes of
  `frame_snapshot.cpp`; N1's writer by its corpus case).
- A2p. `path_reveal`: no arm moves beyond the runs' spread.

**Head B** (schema 30):

- B1. The cost property, for a plot whose whole sampling at the frame's tolerance is complete: while the
  view holds, `curve_samplings()` does not rise after the first frame of the reveal, at 1 and 8 steps;
  under a zoom it rises once per tolerance exponent met, and under a pan not at all, as for the same plot
  never revealed. Where the whole sampling is incomplete this is not promised (B8).
- B2. The picture against trunk and the release: section 9.1's comparison rerun on the built head (the real
  cut in place of the emulation), at the registered proportions and between them, for the smooth cases, the
  short last curve, declared breaks and a traced pole; and the new golden rows for `Uncreate` and the flash
  (section 7). Against trunk: within the registered one pixel at every frame. Against the release: within
  the registered one pixel at every compared frame of the continuous cases. **Named exception: a plot with
  a pole is compared with trunk only.** Its picture is M2's by the plan's contract, not the release's (the
  release joins across an undeclared pole and draws to y = 7.5e7 at a declared one). Revision 1's "no
  farther from the release than trunk at any registered proportion" is dropped: it orders sub-pixel noise
  and the saved emulation already fails it (`x*x` frame 24: 0.0196 against 0.0157 px; `sin` frame 216:
  0.0275 against 0.0235, the read's recomputation from E6 and E6b).
- B3. The visible part is complete, in order, and ends where it should. From the evaluated path of each
  compared frame, against the function evaluated in float64 under that frame's context: each end lies
  within the tolerance of the function's point at `t(TrimStart)` and `t(TrimEnd)`; every one of 4,000
  function points over the interval lies within the tolerance of the drawn polyline, and every drawn vertex
  within the tolerance of the curve over the interval; the vertices run in the parameter's order; the
  breaks are the untrimmed curve's breaks inside the interval. Revision 1's B3 (each interior vertex is a
  vertex of the whole sampling, each end is on a chord) allowed a missing stretch and an end at the wrong
  place on a valid chord, which the ink boxes of B2 can hide. The cases:
  - the end moving from a start of 0 (`Create`, `Uncreate`), and at alpha 1 the frame equal to the
    never-revealed plot's pixel for pixel;
  - a nonzero start (an authored start; the flash mid-way);
  - two ends moving independently (`ShowPassingFlash`, and a hand-written pair of tweens at different
    rates);
  - a function that changes during the reveal (its values read a tracker), including 5.1's function, whose
    samplings are bit-equal and whose ends are 4.22 px apart: the frames evaluated forward, in reverse and
    each by a fresh evaluator are the same bytes, and each end is right for its own frame (ruling 1);
  - a view that zooms across a tolerance exponent and moves across the rebase switch during the reveal;
  - a frame at 8 shutter steps: each step's path equals the path of that instant evaluated alone.
- B4. A half trim of a traced plot at view scales 1 and 4: the two ends lie within the sum of the two
  tolerances of each other, each being within its own tolerance of one point of the curve. Not identical
  points. Today they are 0.6 to 3.6 px apart (section 3).
- B5. Readers (9.2, 9.3): at alpha 0, a lagged start, a reversed finish and a zero-width flash the dot is
  where trunk has it, the values of 9.2's table; on the smooth cases it stays within the tolerance of
  trunk's over the reveal; on `tan` and `1/x` the composite frames of 9.2, on the built head, show the dot
  at the release's position after the last pole. A reader of `trim_end` sees the reveal's `s`.
- B6. The ends of the range: `s = 1` is the authored `t_max` on [-1e16, 1] with a positive start; a
  descending range reveals from its first parameter; a zero span is the curve's point at every `s`; an end
  in a break takes the neighbouring piece's end, and a reveal crossing a break draws nothing inside it.
- B7. Refusals, and what is not refused. At build: `Uncreate` and `ShowPassingFlash` after `ApplyMatrix`,
  and a warp that starts while a partial trim is held, are refused with the remedy; a reveal of a traced
  plot in `ArcLength` mode is refused by name. In the engine, for the same packages written by hand:
  `PLOT_TRIM_UNDER_WARP` once per (node, time) for geometry that draws, with its one-remedy fix text; none for a
  hidden node; a box or points read of that node by another node not refused, reading trunk's proportion of
  the warp output flagged incomplete (as built, C3's ruling); a morph bake over it reporting
  through its own `report`; the self-check's two sets equal. `Create` and then `ApplyMatrix` builds and its
  frames equal trunk's.
- B8. No frame today's reveal draws is refused: `floor(2048 t)/2048` revealed to 1% draws frames 1, 30 and
  59 (65, 715 and 1,365 points on trunk) within the registered tolerance of trunk's, and the whole plot is
  refused as on trunk.
- B9. A dashed native curve under a trim (4.4): the dashes do not slide as the trim moves, and the visible
  part is the span between the two parameter points.
- B10. The hand-over: a second `to_wire()` of the same scene gives the same bytes; `_reveal` writes nothing
  to the plot; a refused build leaves the scene as it was; a copy reveals independently; an authored start
  and end behave as section 7's table.
- B11. `path_reveal`: `create_plot_traced` moves (0.35 to about 0.02 ms at 1 step, 2.71 to about 0.06 at 8);
  the other seven arms do not, `create_plot_sampled` included once A1 is its "before".
- B12. A prediction, not yet a result: `foundation_seams`' pinned digest is unchanged. Head B runs it.

Order: #337 (schema 29, lift 1's function) and #339 (the workload) first; then A1, which calls #337's
`prepare_ops_source` and records its row in #339's README; then A2, the narrowing and the closure together;
then V1's reversed-range head under its own schema version; then B at the next free schema number, once
main has ruled on 4.2 against 4.3. B's schema ask can be read
while A1 and A2 land. C is not scheduled; it is in the V7 plan's residue.

## 12. Evidence index

In the ledger; paths are relative to it. The engine ran on palladion-cpu through `tools/on`,
niced, its one-minute load checked under 60 in the same command, under its own `PALLADION_RUNTIME_DIR`. The
release ran in `~/.local/share/palladion-spikes/s2/venv` (Manim CE 0.20.1) on the MacBook, single process.

**Revision 1's runs** (`scripts/`, `out/`): from a worktree at 8ea4b5d39 (#339's head, which holds
#337's 00273d5be); E2 and E4 used an existing trunk checkout's `pld-ir` (4a1fa4e83: no difference from
8ea4b5d39 under `cpp/` or `python/palladion`); E6b to E10 used a release build of 8ea4b5d39.

| | script | output | what |
|---|---|---|---|
| E1 | `scripts/e1_release.py` | `out/e1_release.json` (not filed) | the release's `Create` at 338 alphas, 8 cases |
| E2 | `scripts/e2_engine.py`, `e2_analyse.py` | `out/e2_engine.json.gz` (not filed), `out/e2_analysis.txt` | the engine's samplings and trunk's 240 reveal frames; five cuts against the release |
| E4 | `scripts/e4_cost.py` | `out/e4_cost.jsonl` | cost rows, 9 arms, `tools/measure` |
| E6b | `scripts/e6b_engine.py`, `e6_release.py` | `out/e6b_engine.txt`, `.json`, `out/e6_release.json`, `out/e6_compare.txt`, `out/e6b_clip_points.txt` | rendered frames three ways, A3 readings, the box reader mid-reveal, what the clip writes |
| E7 | `scripts/e7_trap.py` | `out/e7_trap.txt` | the present defect of 6.3 |
| E8 | `scripts/e8_lift1_sampled.py` | `out/e8_lift1_sampled.jsonl` | lift 1 on the sampled arm's polyline |
| E9 | `scripts/e9_cut_error.py` | `out/e9_cut_error.txt` | placement of a cut inside a chord |
| E10 | `scripts/e10_camera.py` | `out/e10_camera.jsonl` | zoom and pan |

**Revision 2's runs** (`rev2/scripts/`, `rev2/out/`): trunk is the binaries of an existing checkout
at 4a1fa4e83, nothing built, one small process at a time (load 13 to 46 at the starts).

| | script | output | what | ruling |
|---|---|---|---|---|
| R2 | `r2_closing_join.py` | `r2_closing_join.txt`; five `*_seam.png` (not filed) | the closing join under the clip: loop and square, clipped and whole | 2 |
| T1 | `t_trunk_batch.py` | `t_trunk_batch.txt` | equal samplings, different interior values | 1 |
| T2 | the same | the same | readers at the empty states: traced, sampled, `Line`; create, uncreate, flash, lagged | 4 |
| T3 | the same | `t3_stair.txt` | the stair function whole and revealed to 1% | 5 |
| T5 | the same | `t_trunk_batch.txt` | an authored start and end under `Create` | 10 |
| T6 | the same | the same | E7's traced control at frame 59 and at held frames | 9 |
| T7 | `t7_reversed_reader.py` | `t7_reversed_reader.txt` | a reader under a reversed range and an interior equal range | 4 |
| R8 | `r8_engine.py`, `r8_release.py` | `r8_engine.txt`, `.json`, `r8_release.txt`, `.json`; three `*_emulated_*.png` (not filed) | the composite reader frames, trunk and the emulated proposal against the release's updater; the release's empty states | 8, 4 |
| R3 | `r3_count_warp_reveal.py` | `r3_count_warp_reveal.txt` | the shape match over the owner's scripts (text only) | 3 |

**Another worker's runs**, folded in: `runs-3c-6/results.md` with its `scripts/` and `out/` (the release and
trunk 4a1fa4e83; its PNG frames are not filed): `MoveAlongPath` on a partly revealed plot, and a partial trim on a warped plot.

Outputs are filed as written, except that absolute paths of the machines they ran on are replaced
(`<tree>` for the checkout's root, `<measure lock>` for `tools/measure`'s lock file) and one line of a
scratch directory's removal is dropped.

The repository counts in 4.3, 4.4 and 9.3 are greps of the tree at 4a1fa4e83, each hit read in its context;
no script is kept for them.

Not run, and so not claimed:

- The proposal itself: nothing was built. The cut was computed in Python from the engine's own float64
  sampling and drawn through the engine's clip and renderer, with the function's own point at the end where
  the recommendation takes the chord's nearest point (at most 0.0082 px away in E9), and with equal ends
  written as a degenerate segment; the cost is a proxy that does more work than the cut would. B2, B5 and
  B11 rerun these on the real head.
- The closure kept through the clip: the defect is measured, the weld is not built, and no frame of the
  seam under a moving view was rendered.
- 5.5's route (sampling the visible interval inside the engine): trunk's range form is the evidence that
  the interval resolves; the engine-side route is not built.
- The follow-up head C: its price is an estimate from reading `captures.cpp` and `scene.cpp`.
- A warped plot under a partial trim was run by the other worker on trunk and the release; the refusals of
  5.6 and section 7 are designed, not built. A chained warp, and a warp starting while a partial trim is
  held, were not run on the release.
- The release with a mobject cut by hand and then revealed (the nearest equivalent of an authored trim),
  and a morph whose source is a partly revealed plot.
- A round cap at equal ends (the dot), on trunk or the release: V1's head settles it. The pinned bytes a
  reversed range moves are V1's head's to count.
- The break rules at a leading non-finite stretch (`sqrt(t)` from a negative `t_min`) on trunk.
- The owner-script count is a match of text shapes: it follows no alias, container or helper function.
- Any GPU tier, on any machine. All frames are Tier 0's CPU path.
- More than one shutter step in the rendered frames (the cost rows are at 1 and 8).
- A rendered frame under a moving camera; E10 is cost only.
- The authoring grid and the full test suites.
- The round-trip figure in 4.1 is from an inline numpy run, not a kept script.

## 13. What is decided, and what is left, by whom

Decided by the design session on Revision 2 (2026-12-13):

- **An author's trim on a traced plot is accepted under the path's rule, as run T5 shows** (section 7):
  `Create` leaves an authored start in place and overwrites the authored end; with (0.25, 0.75) nothing is
  drawn until the end passes the start, the reveal finishes at (0.25, 1), and 0.75 is not restored. Today's
  refusal of a traced plot with a trim of its own goes.
- **Head C is not scheduled.** The parameters kept through a warp's capture go in the V7 plan's residue with
  their price (5.6: about 150 lines of source and 200 of tests in V1's files, no schema change, an estimate
  from reading). Until it is built, head B refuses a partial trim under a warp by name; nothing in the
  owner's scripts or the examples meets that refusal.

Decided by main (2026-12-13):

- **4.2, as drafted.** No enum member; the fingerprint stays at version 29's; the header text stands as written. An existing hand trim under `Proportion` on a `ParametricCurve` changes its picture (one test in the repository, no scene).
- **The version rule.** No version is reserved. A head's schema version is taken when its slot is granted, in landing order, as the head's last, separate commit (V1's reversed range took 30; head B takes the next free one). No diagnostic text carries a version number.
- **`cpp/curve`'s closure contract**, its four items as 6.4 states them, binding on the weld.

Decided by C12 (through main, 2026-12-13):

- **The weld reads the draw's scene map** (6.4), with leave for A2's lines in `cpp/scene`: one function gives the value, both writers call it, and every reuse of a cut includes it by its bits, tested by one world's bits split two ways. Past the rebase switch: pending, between the unwelded cut A2 builds and a weld decided on the re-based values.
- **Leave for head B's `cpp/scene` lines**: N1's frame program names a refused path by its reason, and its verify comparisons include the reason.

Decided by V1 (2026-12-13):

- **The reversed range leaves head B.** V1 takes it for every source as its own head (#345, schema 30): after the clamp, where `TrimEnd < TrimStart`, the path is drawn and read as at `TrimEnd = TrimStart` (4.2). That head also settles the round-cap dot at equal ends against a run of the release.

Decided by C3 at execution (2026-12-13):

- **The warp refusal's name, shape and text.** `PLOT_TRIM_UNDER_WARP`, in `cpp/ir/diagnostics/c3.toml`, raised in `PLOT_UNRESOLVED`'s shape. Its fix gives the one remedy true in every refused case, the same call as the SDK's refusal: warp and reveal a path made of the plot's points, `VMobject().add_subpath(plot.points).match_style(plot)`; a test holds the two together.
- **No read is refused** (5.6): head B changes nothing a box or points read returns; the hole, older than head B, is on #2 (issuecomment-7664983952).
- **V10's ruling on the reveal rows** (section 2): ends on a vertex at float32 rounding, ends inside a chord at the curve's tolerance as 5.2's contract, and one named difference of measured size, held from below and from above by figures computed from the golden.

For #2, present on trunk whatever happens to these heads:

- a closed curve that leaves the clip box loses its closing join (6.4; A2 fixes it below the rebase switch; past it, the view cut's form is on #2, issuecomment-7667151283);
- a sampled plot with declared discontinuities under a reveal writes 7.5e7 units and the CPU reference path
  refuses the frame (6.3);
- a reveal of a warped plot draws the whole warped curve silently (5.6);
- a path under a reversed range reads an all-zero box (4.2; V1's head changes it);
- a pole plot's live box mid-reveal jumps by orders of magnitude between frames, and the two sides of a
  break stop at different heights, so a reader of the box's middle is off screen between two poles (9.2).
