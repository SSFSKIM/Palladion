# A plot's reveal without per-frame sampling: design note (C3 V7, 2026-12-12)

For the C3 design session and, through it, the schema owner. No code was written. Every figure below comes
from a run named with it; section 12 lists scripts, outputs and what was not run.

## 1. Recommendation

**Reveal a traced plot by its node's own trim, measured on the curve's parameter, cut from the sampling the
unrevealed plot already keeps.** Four parts, in two heads.

1. **The measure is the curve's parameter, not our points and not arc length.** The pinned release reveals a
   plot by proportion of its own curves, which are uniform in the parameter. A proportion of our adaptive
   points ends 28 to 124 px from the release's end, an arc-length cut 10 to 107 px; a cut by parameter under
   the SDK's existing knots map ends within 0.18 px of it everywhere and draws within 0.0125 px of trunk's
   reveal (section 3).
2. **Schema step (version 30): on a `ParametricCurve`, `TrimMode.Proportion` means a proportion of the
   parameter range.** No new enum member. Today that combination measures the evaluator's chords, which is
   no property of the curve: a half trim of a traced plot moves 0.6 to 3.6 px when the view zooms 4x. A
   separate `Parameter` member is drafted as the alternative (section 4.3), with what it costs.
3. **The engine cuts the kept sampling.** The sampler records each vertex's parameter; a cut is a search,
   a copy and one evaluation of the function per end, and what it draws is a part of the very polyline the
   finished plot draws. No sampling per frame. A static plot's frame cost within noise: 0.343 to 0.013 ms
   a frame at 1 step, 2.70 to 0.058 at 8 (section 5).
4. **An undashed trimmed curve is clipped after its trim.** Without this the change regresses pole plots,
   and it is a defect on trunk today for sampled plots: a sampled `tan` with declared discontinuities,
   revealed by `Create`, writes |y| = 7.5e7 units and the CPU reference path refuses the frame (section 6).

Heads: **(A)** no schema, `cpp/eval` only: lift 1 reaches a `SampledCurve`, and the clip follows an undashed
trim. **(B)** schema 30: the parameter measure, the sampler's parameters, `plot/`'s `_reveal`. A lands behind
#337 and #339 while B's schema ask is read.

What this removes from the V5 hand-over: the traced plot's reveal tracker, the rewrite of its node's
components, and its dependence on the compile rollback. Its `_reveal` returns trim Changes, as the sampled
plot's does today, and V5's code is unchanged (section 7).

Decisions for the design session are listed in section 13.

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
engine's rule from that position to the drawn part is exact and closed-form, and parity with the release is
the SDK's job (the knots map, tested against the golden `v7_reveal`).

**A fraction of the parameter range, not the parameter itself.** `s = 0` is `t_min`, `s = 1` is `t_max`,
`t = t_min + s * (t_max - t_min)` in binary64 in that order. Reasons:

- `TrimStart` and `TrimEnd` have one base default each, 0 and 1. With the raw parameter those defaults would
  mean `t = 0` and `t = 1`, so every curve would have to state its ends and would count as trimmed.
- "The whole path" stays `TrimStart <= 0 and TrimEnd >= 1` in every mode. Three readers test exactly that and
  stay as they are: the engine's `draws_as_source`, V5's `_check_whole` (`animation/creation.py`) and V5's
  move along a path (`animation/movement.py:142`).
- The round trip costs nothing that shows: `s = (t - t_min) / (t_max - t_min)` written by the SDK and
  `t_min + s * (t_max - t_min)` read by the engine differ from `t` by at most 1.0e-16 of the range over the
  release's sample parameters of six ranges (inline run, section 12). A declared break (2e-8 wide) is 3e7
  ulps of `s` on [-3, 3]: the knots map's step across it is representable.

### 4.2 Recommended form: `Proportion` on a `ParametricCurve` is its parameter range

No enum member, no new refusal. The binary schema does not change, so the fingerprint is version 29's and
the number moves by the rule in `version.toml` ("what bytes a package may already hold mean"; the precedent
is version 8, a comment). Draft:

```
/// How TrimStart and TrimEnd measure a path (C3 AD8). Both clamp to [0, 1]; the path is drawn whole where
/// TrimStart <= 0 and TrimEnd >= 1, and not at all where TrimEnd < TrimStart or either is NaN.
enum TrimMode : ubyte {
  /// A proportion of the source's own curves: Manim's proportion of curves (pointwise_become_partial) for
  /// a source whose curves are its verbs (a PathResource, an ExprPath, a Morph, a SampledCurve's segments).
  /// A ParametricCurve has no curves of its own: its chords are the evaluator's (FD11) and change with the
  /// view. On one, from schema 30, it is a proportion s of the parameter range in the direction the range
  /// is given, t = t_min + s (t_max - t_min) in binary64 in that order, and the visible part is the part
  /// of the frame's sampling (the whole range sampled at the frame's tolerance, as with no trim) that lies
  /// over the closed interval [t(TrimStart), t(TrimEnd)]:
  /// - of each continuous piece, the vertices whose parameters lie in the interval, in order;
  /// - at an end that falls strictly between two consecutive vertices' parameters, the point of their
  ///   chord nearest the curve's own point at that parameter (evaluated as the vertices are: the same
  ///   time, inputs and reads), so what is shown is a part of the whole sampling's polyline;
  /// - an end that falls in a break (between two pieces, or where the curve is not finite) adds nothing: the
  ///   piece before it is shown to its last vertex and the piece after it from its first;
  /// - a piece that would show a single point shows nothing, and so does TrimEnd <= TrimStart.
  /// The end lies within the sampling's tolerance of the curve's point, whatever the sampling's density, so
  /// it does not move with the view by more than that. The trim is taken at each shutter step from that
  /// step's TrimStart and TrimEnd and that step's sampling. Which alpha of an animation is which s
  /// (Manim's proportion of curves for a plot) is the SDK's to state.
  /// With a Dash, the dashes are laid along the whole sampling as before and the trim keeps what lies
  /// between those two points of it.
  /// While a Warp clip holds the node's geometry (active or held), the path is the warp's, a fixed set of
  /// curves, and the trim is a proportion of those, as on any path.
  Proportion = 0,
  ArcLength = 1,   // a proportion of the arc length (of a ParametricCurve: of its sampling's)
}
```

Why this over a new member: by the plan's own precedent ("a clip that is a member of the curve in the
schema: the same result for a schema version and an author's knob nobody needs"), a `Parameter` member is a
knob whose other position, `Proportion` on chords, is the defect of section 3. This form removes that state
instead of standing a mode beside it. It also moves the fewest bytes: an unrevealed plot's wire does not
change at all (section 9), `python/palladion/core` is untouched, and `plot/`'s `_reveal` needs no write to
the node.

What it changes that the alternative does not: a package that already trims a `ParametricCurve` under
`Proportion` draws a different part of it (the parameter's share instead of the chords'). No SDK path
writes that today except an author setting `plot.node.trim_end`, and no example or pinned scene does
(searched: section 9).

### 4.3 Alternative: a `Parameter` member

Take this if the schema owner wants each enum value to mean one thing on every source.

```
enum TrimMode : ubyte {
  Proportion = 0,  // Manim's proportion of curves (pointwise_become_partial)
  ArcLength = 1,   // a proportion of the arc length
  /// (schema 30) A ParametricCurve's only: a proportion s of its parameter range ... [the rule of 4.2,
  /// word for word]. Refused at validation on any other source.
  Parameter = 2,
}
```

- Valid on `ParametricCurve` alone. On `PathResource`, `SampledCurve`, `ExprPath`, `Morph`, `LatticeLines`
  and `StepTrail` it is refused at validation by `check_path_ops` (`cpp/eval/src/path_ops.cpp`) with
  `PACKAGE_INVALID`: "node N: its trim mode is Parameter, a proportion of a ParametricCurve's parameter
  range, and its source is a <member>". (`LatticeLines` and `StepTrail` already refuse any trim.) A Glyph has
  no trim mode.
- The fingerprint changes; `python/palladion/ir/schema_fb.py` is regenerated; `python/palladion/core/nodes.py`
  gains `"parameter"` in `TRIM_MODES` (main's file).
- `plot/` must put the mode on the node. At construction is the only stateless place, and then every traced
  plot's wire gains the field: `foundation_seams`' pinned digest moves although nothing in it is revealed.
  At the reveal instead, the write joins the compile's transaction, which is the dependence on the rollback
  this design otherwise removes.
- `Proportion` on a `ParametricCurve` stays legal and view-dependent unless it is also refused.

## 5. The engine's cut

### 5.1 What exists and what is added

A constant `ParametricCurve` already keeps one sampling per tolerance exponent for the evaluator's life
(`NodePrep::Samplings::by_exponent`, `cpp/eval/src/scene_impl.h`), and one that varies by its reads keeps its
last (`LastSampling`). An unrevealed plot is sampled once per exponent today. Trunk's reveal defeats both
only because the range form makes the curve read a tracker that moves every frame. With the reveal as a
trim, the plot stays the constant curve it was, so the existing slots hold and the trim runs after them, in
the place `run_geometry` already applies path operations.

Added:

- **The sampling keeps each vertex's parameter.** `sample_curve` knows it at every `w.point(...)`; it
  returns a `params` array parallel to the points, kept beside the path in `NodePrep::Sampling`. 8 bytes a
  vertex, needed only for a node with path operations.
- **The cut.** For each end: `t` from `s`; a binary search over `params` (direction-aware for a descending
  range) for the piece and chord; where `t` is strictly inside a chord, one `Program::evaluate` at `t`
  (the sampler's own `at`), and the end is the point of that chord nearest it. The vertices between are
  copied. An end in a break adds nothing. `complete` is the sampling's. The existing one-entry cache of
  `apply_path_ops` (same source object, same trim bits) serves a held trim, and `draws_as_source` returns
  the sampling itself once the trim is whole.

Our sampling has no cubic: it is MoveTo and LineTo only (`plot.h`), so "a cut inside a curve" is a cut inside
a chord.

### 5.2 Where the cut inside a chord is placed, and its error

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
  that no certificate covers. It stayed within 0.0082 px of the curve in these runs; the bound I can give is
  twice the tolerance, and only where the curve advances along the chord. That would leave `range.cpp`'s
  bound and the contract's "within the tolerance" each needing a new argument for one chord. Not taken.
- **The linear share is rejected**: a certificate bounds a chord's distance from the curve, not where along
  the chord the parameter sits, so an unevenly traversed curve drifts (0.56 px here, with chords 82 px long).

The two sound placements differ from each other by at most the tolerance, well inside the 0.0125 px by
which the cut's interior differs from trunk's (two samplings of one curve, each within the tolerance). The
rendered frames of sections 6.2 and 9.1 emulate the cut with the function's own point at the end, so they
stand for the recommended placement to within that 0.0082 px.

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

The first row reproduces the controller's 0.35 and 2.71. The proxy is a static plot's frame within the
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
A dashed curve stays whole (clipping hundreds of dashes is not needed here and its test stays).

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
Head A's `!p.ops.dash` fixes it. For issue #2 whatever happens to this head.

## 7. The SDK side and the V5 hand-over

`python/palladion/plot/functions.py`, `ParametricFunction._reveal` today: a sampled plot returns `trim_start`
and `trim_end` Changes whose values are `_piecewise(shares, _clamped(f(p)))`. A traced plot makes a tracker
on its first call (`_reveal_share`), and its Change's value function rewrites `node.components` into the
range form inside the compile's transaction (`ranged()`, `_with_param`, `node._range_form_of`).

**After:** the traced branch is the sampled branch with `shares = [(a, (t - t_min) / (t_max - t_min)) for a, t
in self._manim_curve_knots()]`. One code path, no state. Deleted: the tracker and `_reveal_share`, `ranged()`,
`_with_param`, `_range_form_of`, `visible_range`, the `_copied` override, and the refusal of a traced plot
with a trim of its own (its reason, "its trim would cut the revealed range, not the curve", is gone; a plot
then follows the rule a path follows). A plot whose range reads a value (`x_range=(a, tracker.value)`) is
unchanged: still refused for a reveal, still sampled as its end moves.

V5's callers, read in `python/palladion/animation/`:

| caller | what it asks | after |
|---|---|---|
| `ShowPartial._set_up` (`creation.py:104`), via `_revealed` | `m._reveal(start, end)` per drawn member, inside `_prepare`, again at each hand-over | the same call; the answer is two-at-most trim Changes, equal every time it is asked |
| `Create`, `Uncreate` | end only; `Uncreate` by the reversed rate | `trim_end` 0 to 1, or 1 to 0; at 0 nothing is drawn (`TrimEnd <= TrimStart`), as the range form draws nothing at `end == a` |
| `DrawBorderThenFill._set_up` (`creation.py:351`), `Write` | `_revealed(m, None, _border_end)` and paint Changes on `m._paint_nodes()` | trim and paint now land on the same node |
| `ShowPassingFlash._set_up` (`indication.py:222`) | both ends, and `m._reveal(0, 1)` for the finish, keyed by `(node, prop)` | two Changes, two keys, both found |
| `_check_whole` (`creation.py:139`) | writers and held values of the trim, or of a tracker carrying `visible_range` | takes its existing trim branch; the `ranged` branch (lines 154-163 and 181) is dead and V5 may delete it |
| `movement.py:142` | a path's trim covers [0, 1] before a move along it | now sees a revealed plot's trim; today the tracker hides it |

What could break, each checked against the code read:

- **A second build of the same scene.** Nothing of the plot is written at the reveal, so there is nothing to
  restore. The plan's sentence that the plot's `_reveal` "waits for" the rollback that follows reads (#127)
  stops applying. `test_a_refused_reveal_leaves_the_scene_as_it_was` holds trivially.
- **Compile rollback of the trackers.** There are none.
- **`_reveal` asked twice in one hand-over.** A pure function of the handle's constants.
- **A group holding a plot.** `drawn_members` gives the plot as a member with points; each member's progress
  is `anim.alpha(p, i, n)`, an expression, and `_piecewise` already builds its `where` chain from one (the
  sampled branch does this today). One `where` for a plain plot, up to three knots a declared piece.
- **`Uncreate` then `Create`.** Refused by `_check_whole` through the trim branch, as a path's is; the test
  exists and its message does not change.
- **A copy.** No tracker to re-make; `test_a_copy_of_a_compiled_plot_makes_its_own_tracker` is removed.
- **A dashed plot.** `DashedVMobject(plot)` is built from Manim's points as a path resource
  (`geometry/dashed.py:401-405`), never a `ParametricCurve`, so `Create`'s dash-by-dash route is untouched.
- **A warped plot.** `ApplyMatrix`, `Homotopy`, `ApplyWave` and `Wiggle` build on a graph (the authoring
  grid's `graph` cells), and a warp replaces the node's geometry before path operations run
  (`run_geometry`). A reveal that ends before the warp is whole by then and is drawn as its source in any
  mode. A partial trim while a warp holds the geometry (`Uncreate` or `ShowPassingFlash` after
  `ApplyMatrix`) is a proportion of the warped path's curves, by 4.2's last sentence: it is stable, since
  the warp captured one sampling, and it is not Manim's measure. Reading `run_geometry`, trunk's range form
  cannot reveal there at all, since the held warp replaces whatever the range sampled; I did not run that
  case. Keeping the parameters through a warp (it maps chord i to cubic i) would make it Manim's; recorded,
  not in these heads.
- **Behaviour that does change, for the design session:** (a) an author's own trim on a traced plot is no
  longer refused at a reveal and now means a share of the parameter range; (b) a traced plot whose node is
  put in `ArcLength` mode is refused for a reveal, as a sampled one is today, where trunk reveals it by its
  range regardless (`test_a_traced_plot_trimmed_by_arc_length_reveals_its_range`); (c) `MoveAlongPath`'s
  check of a path's trim (`movement.py:142`) now sees a plot's reveal, which the tracker hid from it.

## 8. Every file, by owner

| owner | file | change | size |
|---|---|---|---|
| main (schema) | `cpp/ir/schema/package.fbs` | `TrimMode`'s comment (4.2) | about 20 comment lines; no binary change |
| main | `cpp/ir/schema/version.toml` | 29 to 30, fingerprint unchanged | 1 line |
| main | `python/palladion/ir/schema_fb.py`, `python/palladion/core/` | none in the recommended form (4.3: a regenerated enum and one line in `TRIM_MODES`) | 0 |
| main | `cpp/curve/` | none: the cut reads the curve's program, so it lives in `cpp/eval` | 0 |
| V1 (`cpp/eval` shared) | `src/plot.cpp`, `include/.../plot.h` | `sample_curve` also returns each vertex's parameter | about 20 lines |
| V1 | `src/scene_impl.h` | `NodePrep::Sampling` holds `params` | about 6 |
| V1 | `src/scene.cpp` | the three sampling sites keep `params` (about 12); the path-operations branch of `run_geometry` calls the parameter cut for a curve (about 10); `clips_curve`: `!p.ops.any` to `!p.ops.dash` and its comment (head A); `Preparer::geometry`: `prepare_ops_source` for a constant `Kind::Path` source (head A, about 3) | about 35 |
| V1 | `src/path_ops.cpp`, `include/.../path_ops.h` | the cut by parameter, sharing `compute`'s early returns and cache; with a dash, the span on the sampling | about 80 |
| V1 | `include/.../scene.h` | the `Kind::Path` comment | 3 |
| V1 | `src/range.cpp`, `src/static_path.cpp`, `src/validate.cpp` | none. `range.cpp` refuses a curve's points for a box read (`path_of`, `Geo::Curve`) and bounds its footprint from the whole curve inflated by the tolerance, which contains a cut that is part of the sampling; `static_path.cpp` already lists the trim among geometry's inputs | 0 |
| V7 with V1's read (`K5.d`'s writer) | `src/frame_snapshot.cpp` | no edit. A trimmed curve becomes a `clipped_curve`, so it now takes that flag's four routes there: `drawn_once` (348), `rebased_draws` (456), `keeps_plain` (536), `drawn_path` (1007). Each already reads the node's path and local bounds after path operations, which is what the cut needs | 0 lines; one test of a trimmed curve past K5.d's switch |
| V7 with V1's read | `include/.../curve_clip.h` | the contract's exemption paragraph (6.1) | about 10 comment lines |
| V1, V7 | `cpp/eval/tests/` | `plot_test` (parameters parallel to points), `path_ops_test` (inside a chord, at a vertex, in a break, across pieces, a descending range, NaN, whole, empty, held), `curve_clip_test` (a trimmed pole curve is clipped; the dashed test stays), `curve_reuse_test` (no sampling while the trim moves, by `curve_samplings()`) | about 250 |
| N1 | `cpp/scene/src/worker.cpp`, `varies.cpp`, `open.cpp`, `writer.cpp` | **none.** Nothing in `cpp/scene` reads the trim mode. The geometry memo's key (`worker.cpp` `geometry_key`) already holds `TrimStart`, `TrimEnd`, `DashOffset` where `p.ops.any`, the curve's tolerance exponent, the step's reads and the instant where the geometry reads time: every input of the cut. `varies.cpp` counts the trim properties among `kGeometryProps`. `open.cpp:180` already sends a trimmed curve's step through the memo. `writer.cpp` reads `prep(i).clipped_curve` at 227, 261 and 549, whose value changes for a trimmed curve but whose reading does not | 0 lines of source; one corpus case (a trimmed curve under a moving view, clipped) is worth N1's adding, about 20 lines. M3b's edits to `writer.cpp` and `worker.cpp` do not meet this change |
| V7 | `python/palladion/plot/functions.py` | section 7; the module docstring's reveal paragraph | about -70, +15 |
| V7 | `python/palladion/plot/tests/test_reveal.py` | 13 lines over about 10 tests read the tracker form (`_revealed_ends`, `_reveal_share`, `t_range == (0, 1)`); rewritten to read the trim. The engine test `test_a_mid_reveal_frame_draws_the_half_range_plot` compares ends at 1e-5 units, and the end is now within the tolerance (1.2e-4 units; measured 6e-5): its bound becomes the tolerance | about 120 |
| V7 (#339) | `perf/workloads/path_reveal/measure.py`, `README.md` | the traced arm's wire differs between trees by design: `wire_identical` exempts it by name and the README says why; the rows | about 15 |
| V5 | `python/palladion/animation/creation.py` | none required; the dead `ranged` branch, optional | 0, or -8 |
| V10 | `tests/parity/authoring/outcomes.toml` | the `graph` cells of `Create`, `DrawBorderThenFill`, `ShowPassingFlash` (two), `Uncreate`, `Unwrite`, `Write` read "builds" today and are expected to stay; rerun, edit only a cell that moves | 0 expected |
| design session | `docs/doperpowers/plans/2026-12-05-p1-c3-v7-plots.md` | M2's "Create on a plot" bullets and the "Left whole" bullet | |

## 9. What moves on trunk, and how each is re-established

Searched: every Python file under `python/`, `tests/`, `examples/`, `perf/` and `cpp/` that builds a plot
(`.plot(`, `FunctionGraph(`, `ParametricFunction(`, `plot_parametric_curve(`, `plot_polar_graph(`), for a
reveal of it.

| what | does it move | re-established by |
|---|---|---|
| A scene that reveals a traced plot: its wire holds trim clips on the plot's node where it held a tracker node, its clip and the range-form expressions | yes, every one | frames, below |
| `examples/foundation_seams`, digest pinned in `python/palladion/timeline/tests/test_supported_bytes.py` | **no** in the recommended form: its two plots come on by `FadeIn` (`scene.py:167-168`), not `Create`, and an unrevealed plot's wire is untouched. Yes under 4.3 with the mode set at construction | under 4.3 only: `pld-ir keys` equal at every frame before and after (a run), then a new digest |
| The other four supported examples | no: none builds a plot | |
| `perf/workloads/path_reveal`, arm `create_plot_traced` (#339): `measure.py` requires the trees' wires identical apart from the version | yes | the frames below at the arm's parameters; the check exempts the arm by name |
| `tests/parity/camera/s14` (the owner's `S14_P14Solve`, which has `Create(par)` on a traced parabola) | no: the registered comparison builds calls 18 to 22 from an authored state, and the `Create` is a call before the stretch (`scene.py:205`, `:254`); its quantities are the dots | when the whole translation builds, its own registered frames |
| `tests/parity/authoring`: `graph` under the seven reveal classes | the wires move; the outcomes are judged at the last frame by draws, else pixels | the grid's own run: at the end the trim is whole, so the node draws the unrevealed plot's sampling itself |
| `tests/parity/goldens/v7_reveal.json` | no: it is the release's numbers | the test that reads it now reads the trim's value through the knots map |
| `python/palladion/plot/tests/test_reveal.py` | its assertions on the tracker form | rewritten (section 8) |
| A package that trims a `ParametricCurve` by `Proportion` by hand | its picture, to the parameter's share | none found in examples or pinned scenes |

### 9.1 The frames, from a run

`scripts/e6b_engine.py` (engine, palladion-cpu) and `scripts/e6_release.py` (the release's Cairo raster, this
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
codes on any pixel). At the registered proportions the proposal and trunk are equally close to the release
(0.043 to 0.059 px). At the one frame where they differ most, frame 83 of `sin`, the proposal is the closer
to the release: 0.012 px on the whole box and 0.024 in the end window, against trunk's 0.235 and 0.239. The
plot's anchor box differs by 0.0002 px between the two at that frame (the reader below), so the curve has
not moved; the reading takes a column as ink above 0.05 coverage, and a 9-code difference at the stroke's
tip is enough to move its edge column. That explanation is an inference, not checked pixel by pixel. At
alpha 1 the proposal's frame is trunk's, pixel for pixel, in all seven cases.

### 9.2 A reader that could amplify a small difference

What can read a plot mid-reveal: the schema has four read channels, `Property`, `World`, `AnchorBox` and
`PointsBox` (`package.fbs:88-104`). There is no boundary-point channel: a box is a minimum and a maximum over
points, continuous in them, with no tie to break. The SDK's placement at build (`next_to`, `get_end`,
`get_boundary_point` on the handle) reads Manim's control points, computed in Python when the plot is made
(`_manim_points`), which this change does not touch; `add_updater` is refused by name on this trunk
(`MANIM_IDIOM`, from a probe). So the tick head's failure, a last-bit change selecting another point among
equals, has no route here. The live route is the box: `mob.live` and `a.always.next_to(b, ...)`
(`mobject/handle.py:443-452`) are expressions of the engine's evaluated state.

Run, in `scripts/e6b_engine.py`: a dot whose translation is `next_to(plot, RIGHT, buff=0.1)` written
directly on the plot node's live anchor box (`node.read_box("anchor", k)`, the channel itself rather than
`.live`'s lowering), its world translation at each compared frame, in trunk's reveal and in the emulated
proposal.

- **Smooth plots** (`sin`, `x*x`, `exp`, short `sin`; 58 frames): the dot differs by at most 0.0027 px.
- **A plot with a pole, once the reveal has crossed it: the reader differs without bound, and trunk's value
  is the unstable one.** A box read sees the whole curve, never the clip. On trunk the dot's y, for `tan`
  with breaks declared, is -8.1e9 units at frame 59, -8.3e10 at 60, +1.3e9 at 61, +3.0e9 at 62, -2.5e7 at
  66: the height of the excursion beside the pole is set by where a break search over a range that moves
  every frame happens to stop. In the proposal it is 5.48e8 at every frame from 59 to 181, then 0.0 from 182
  (the box symmetric about both poles): the unrevealed plot's own box, because the revealed part is a
  prefix of one sampling. Neither is on screen. Anything placed against a pole plot's live box mid-reveal is
  already 1e7 units and more away on trunk and jumps by orders of magnitude between frames; under the
  proposal it is as far away and still. This is a named difference to record, and the one place the change
  moves a value by more than the tolerance.
- A reader that thresholds a box (`where(box > c, ...)`) can flip one frame apart. It can equally on trunk
  under any change of view, since trunk's box moves by the same tolerance with the exponent.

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

About a third at 1 step and two fifths at 8. **Recommendation: its own small head, A, first.** It needs no
schema and no judgement of pictures: the spline made once is the spline made per frame, so the snapshots are
the same bytes, which `measure.py`'s `same_snapshots` check shows between a tree with the call and one
without. Head A also carries the clip after an undashed trim, which is the fix for 6.3 and the thing head B
stands on. Its measure is `path_reveal`'s `create_plot_sampled` arm.

Head A's call site is general: any constant source held as `Kind::Path` in `NodePrep::geometry` (a
`SampledCurve`; an `ExprPath` realized once). So:

- **`ExprPath`**, constant points: served by head A's lift. With points that vary per instant, its spline
  cannot be made ahead; not served, and not asked for. Its verbs are Manim's curves, so `Proportion` is
  already the right measure and the parameter measure does not apply to it.
- **Implicit curves** (`ImplicitFunction`): a `VMobject` of the contour found at build, a path resource.
  Lift 1 in #337 already serves it. Nothing here.
- **A plot whose range reads a value** (`x_range=(a, tracker.value)`): explicitly not served. It has no
  fixed whole range to sample once, and stays sampled on each frame its end moves. With the parameter
  measure, the cheap way to drive a reveal by a value is the plot's own trim over a range of numbers.
- **A dashed `ParametricCurve`** written natively: its trim follows the new measure (4.2's last sentence).
  Manim's dashes "of equal parameter steps" on one are still counted on the evaluator's chords, the same
  kind of defect as section 3's; recorded, not in these heads.

## 11. Acceptance as properties, and the order of landing

Head A (no schema):

- A1. A `SampledCurve` under a moving trim makes no spline per frame; every frame's snapshot hash equals the
  tree's without the call, at 1 and 8 steps (`same_snapshots`).
- A2. An undashed trimmed curve is drawn cut to the box: the case of 6.3 writes no point beyond the box,
  the CPU reference path draws every frame of it, and its last frame is the never-revealed plot's frame.
  A dashed curve is left whole, and `ADashedPoleKeepsItsDashesAsTheViewMoves` passes unchanged.
- A3. `path_reveal`: `create_plot_sampled` moves (expected near 0.026 and 0.12 ms); every other arm's
  before and after are within the runs' spread.

Head B (schema 30):

- B1. While the view holds, a traced plot's reveal samples its function once: `curve_samplings()` does not
  rise after the first frame over the whole reveal, at 1 and 8 steps. Under a zoom it rises once per
  tolerance exponent met, and under a pan not at all, exactly as for the same plot never revealed.
- B2. The picture: section 9.1's comparison, rerun on the built head (the real cut in place of the
  emulation), at the registered proportions and between them, for the smooth cases, the short last curve,
  declared breaks and a traced pole. Against trunk: within one pixel by A3's reading at every frame. Against
  the release: no farther than trunk at any registered proportion. The golden `v7_reveal` holds through the
  trim's value.
- B3. The contract for a continuous function during the reveal: at every alpha, every drawn vertex but the
  ends is a vertex of the unrevealed plot's sampling for that view, in order, and each end lies on a chord
  of it. So the certificate holds on what is drawn, its breaks are that plot's breaks vertex for vertex,
  and a reveal crossing a break draws nothing in it. At alpha 1 the node's geometry is that sampling itself
  (the same object, the same bytes, clipped the same).
- B4. A half trim of a traced plot ends at the same local point at two view scales (section 3's check,
  which fails today).
- B5. The hand-over: a second `to_wire()` of the same scene gives the same bytes; `_reveal` writes nothing
  to the plot; the reader of 9.2 gives the smooth cases within the tolerance, and the pole case is recorded
  as a named difference.
- B6. `path_reveal`: `create_plot_traced` moves (0.35 to about 0.02 ms at 1 step, 2.71 to about 0.06 at 8);
  the other seven arms do not, `create_plot_sampled` included once A is its "before".

Order: #337 (schema 29, lift 1's function) and #339 (the workload) first; then A, which calls #337's
`prepare_ops_source` and records its row in #339's README; then B at the next free schema number. B's schema
ask can be read while A lands.

## 12. Evidence index

Under `~/.local/share/palladion-c3/v7/plot-reveal/`. The engine ran on palladion-cpu through `tools/on` from
my worktree `c3-v7-reveal-note` (detached at 8ea4b5d39, #339's head, which holds #337's 00273d5be), niced,
its one-minute load checked under 60 in the same command (6.9 to 44 across the runs), under its own
`PALLADION_RUNTIME_DIR`. E2 and E4 used the lift1-row tree's `pld-ir` read-only (synced at 4a1fa4e83: no
difference from 8ea4b5d39 under `cpp/` or `python/palladion`); E6b to E10 used my own release build of
`pld-ir`, `pld-overlay-pdl` and `pld-tier0` (30 MB). The release ran in `~/.local/share/palladion-spikes/s2/venv`
on this MacBook, single process.

| | script | output | what |
|---|---|---|---|
| E1 | `scripts/e1_release.py` | `out/e1_release.json` | the release's `Create` at 338 alphas, 8 cases |
| E2 | `scripts/e2_engine.py`, `e2_analyse.py` | `out/e2_engine.json.gz`, `out/e2_analysis.txt` | the engine's samplings and trunk's 240 reveal frames; five cuts against the release |
| E4 | `scripts/e4_cost.py` | `out/e4_cost.jsonl` | cost rows, 9 arms, `tools/measure` |
| E6b | `scripts/e6b_engine.py`, `e6_release.py` | `out/e6b_engine.txt`, `.json`, `out/e6_release.json`, `out/e6_compare.txt`, `out/e6b_clip_points.txt` | rendered frames three ways, A3 readings, the box reader, what the clip writes |
| E7 | `scripts/e7_trap.py` | `out/e7_trap.txt` | the present defect |
| E8 | `scripts/e8_lift1_sampled.py` | `out/e8_lift1_sampled.jsonl` | lift 1 on the sampled arm's polyline |
| E9 | `scripts/e9_cut_error.py` | `out/e9_cut_error.txt` | placement of a cut inside a chord |
| E10 | `scripts/e10_camera.py` | `out/e10_camera.jsonl` | zoom and pan |

Not run, and so not claimed:

- The proposal itself: nothing was built. The cut was computed in Python from the engine's own float64
  sampling and drawn through the engine's clip and renderer, with the function's own point at the end where
  the recommendation takes the chord's nearest point (at most 0.0082 px away in E9); the cost is a proxy
  that does more work than the cut would. B2 and B6 rerun both on the real head.
- A warped plot under a partial trim, on trunk or emulated (section 7).
- Any GPU tier, on any machine. All frames are Tier 0's CPU path.
- More than one shutter step in the rendered frames (the cost rows are at 1 and 8).
- A rendered frame under a moving camera; E10 is cost only.
- The authoring grid and the full test suites.
- The round-trip figure in 4.1 is from an inline numpy run, not a kept script.

palladion-cpu's free disk read 59 GB at my first command, 23 GB when my build started and 46 GB when I
finished: below the 50 GB floor in `.doperpowers/repo-facts.md` for part of that time. My build added 30 MB
(`du`), so the movement is other sessions'. My checkout and scratch directory there, and my local worktree,
are removed; `scripts/e6b_clip_points.py` and `scripts/probe_trim_unclipped.py` are the two small readers
behind `out/e6b_clip_points.txt` and the first sighting of the unclipped trim.

## 13. For the design session to decide

1. **The form of the schema step:** 4.2 (recommended) or 4.3. Everything else in this note holds under
   either; 4.3 adds main's two Python files, the refusal, and `foundation_seams`' digest.
2. **The clip after an undashed trim** (6.1): V7's decision with V1's read, by where the text lives. It
   changes a bullet C1 decided, with C1's order kept; C1 has closed, so the session may want to rule that the
   narrowing is V7's to make.
3. **Two behaviours of `plot/` that change** (section 7, last bullet): an author's trim on a traced plot is
   accepted and means the parameter's share; `ArcLength` on a traced plot refuses a reveal.
4. **The pole plot's live box mid-reveal** (9.2) as a named difference.
5. **A dashed native `ParametricCurve` under a trim:** built as 4.2 says, or refused at load in head B and
   built when someone writes one. Nothing in `plot/` produces it.
6. **A partial trim on a warped plot** (section 7): the warped path's curves, as drafted, with the parity
   of that reveal left as a recorded gap; or refused at the reveal's check until the parameters are kept
   through a warp.
