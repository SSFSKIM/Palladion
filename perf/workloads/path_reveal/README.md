# Path reveal: what lift 1 saves

C3 `V7`'s lift 1 makes a constant path source's spline, and the arc lengths its trim or dash reads,
once at prepare (`prepare_ops_source`, `cpp/eval/src/path_ops.cpp`, called from
`cpp/eval/src/scene.cpp`). Before it, every instant whose trim or dash offset changed made them
again. Lift 1 covers `PathResource` geometry (a Path2D's path resource, and each choice's outline of
a glyph) and a constant evaluated path: a `SampledCurve` (a plot given `samples=`) and an `ExprPath`
whose points do not vary. This workload times reveals whose trim changes from frame to frame over a
constant source, at sizes taken from real scenes.

## What the hand figures show

These are hand figures, not rows. They were taken on palladion-cpu, which is not a timed host,
under `nice -n 10` and the measurement lock, with `measure.py` as below.
- **The trees:** before is trunk `585696853`; attribution is `a57d9cc69`, a local commit that is
  never pushed (its diff is below); after is the lift's head, `00273d5be`.
- **The runs:** 7 runs per per-frame figure and 21 for prepare. The 1-minute load was 3.1 to 3.2.
- **The orbit's figures** are from a second run, taken after the orbit was corrected to the
  source's proportion (0.375), at a 1-minute load of 2.2.
- **The figure per frame** is a difference of medians, as defined under Units.

What they show:
- At real sizes, lift 1 takes about 16% off a frame of a long curve's reveal at 8 shutter steps
  and about 6% at one, and 2 to 5% off a frame of a `Write` or of a dashed shape's reveal.
- The plot arms do not change in these figures: #337's lift 1 did not reach a plot. The head after
  it reaches the sampled plot (`create_plot_sampled`); the traced plot is still not reached, and its
  reveal is the next head, the plot reveal.
- What lift 1 adds to prepare is within the spread of timing a whole process.
- The 3,600-cubic figures in #337 are about 15 times the largest real size found here (240 cubics).

## The workload

- `path_reveal.py` writes one scene per arm. Each scene's timeline is the reveal and nothing
  else. A frame cuts a path again only where its trim or dash offset moved since the last cut
  (a node whose values repeat takes its last cut from a cache); `--check` counts those.
- `measure.py` takes two or more trees (`--pld-ir label=<tree>/build/release/cpp/ir/pld-ir`).
  - For each tree, that tree's own SDK writes each arm's wire, from a copy of the script outside
    every tree, so that a site names the script alike in every wire.
  - The tree's own palladiond builds the package: the typeset and layout stages included, measured
    through the tree's `pld-measure`, under a runtime directory of the run's own.
  - It then times `pld-ir keys` on each tree's package with that tree's binary.

## The arms and where each size comes from

The census counts over the owner's Manim scripts (`~/.local/share/palladion-manim-ref/`, 3,703
files parsed): `Write(` 16,434 calls, `Create(` 14,602. Where the call's target is a direct
`MathTex`, `Tex` or `Text` with literal strings, the visible characters are counted (TeX commands
and grouping dropped).

| Arm | What | Size | Source |
|---|---|---|---|
| `write_mathtex_p50` | `Write(MathTex(...))` | 9 glyphs, 118 curves; 1 s | The median `Write(MathTex)` (12 visible characters of 5,524): `0\,\mathbf{v}_1 + 1\cdot\mathbf{0} = \mathbf{0}`, from linalg-u2c03-basis |
| `write_mathtex_p90` | `Write(MathTex(...))` | 26 glyphs, 485 curves; 2 s | The 90th percentile (24 visible characters), from ap1-u1c01-vectors-1d-motion |
| `write_text_p90` | `Write(Text(...))` | 40 glyphs, 762 curves; 2 s | The 90th percentile `Write(Text)` (41 characters of 792): "Einstein's theory: crushed to infinite density" |
| `create_orbit` | `Create` of a closed smooth curve, 4.2 s, linear | 240 cubics | S04_FixedAxis (regress-g2-w5) creates its to-scale orbit, `set_points_smoothly` over `linspace(0, TAU, 241)`, the same way. It is the largest point count written as a literal next to a `Create`. An ellipse of minor-to-major ratio 0.375 stands in for that orbit, which the scene projects at 22° of elevation. |
| `create_plot_traced` | `Create(axes.plot(x²))` | Sampled by the engine | examples/foundation_seams' `curve`. `Create(plot)` is the commonest long reveal in the census (941 calls). |
| `create_plot_sampled` | `Create(axes.plot(..., samples=801))` | 801 samples | examples/foundation_seams' `stairs` (`math.ceil` cannot be traced) |
| `create_dashed_circle` | `Create(DashedVMobject(Circle))` | 8 cubics, 60 dashes | The census's commonest explicit dashed sources and counts: `DashedVMobject(Circle(...), num_dashes=60)` (a dashed orbit), 60 being the commonest `num_dashes` |
| `create_dashed_rounded_rectangle` | `Create(DashedVMobject(RoundedRectangle))` | 8 curves, 40 dashes | `RoundedRectangle` is the commonest dashed source (311), and 40 is the next commonest count |

- **No moving dash offset.** No owner script moves a dash offset (`dash_offset` appears in none
  of them), so the dash arms are the real case: `Create` of a dashed shape, whose trim moves at
  every frame over the dashed constant source.
- **The sampled plot is inside lift 1; the traced plot is cut since the plot reveal.** Before the
  plot reveal (#389), a traced plot's reveal sampled the curve again over its revealed range
  (`ParametricCurve`), with no cut, so lift 1 had nothing to prepare. Since it, the reveal is the
  node's own trim, measured on the curve's parameter range and cut from the sampling the unrevealed
  plot keeps. A sampled plot is a `SampledCurve`: a
  constant path made at prepare whose trim cuts it, and lift 1 prepares its spline as it does a
  path resource's.
- **What is cut per frame.** The counts are read from the built package, frame by frame at
  each frame's start; `measure.py --check` prints them (`trimmed_*`, `dashed`, `changing`).
  - `trimmed_resources` and `trimmed_curves` are every path the reveal trims: a path resource's,
    a `SampledCurve`'s or an `ExprPath`'s.
  - `changing` counts, per frame, the nodes whose trim or dash offset moved since the frame
    before and that are not drawn whole: only these are cut again at one shutter step. A glyph
    waiting under `Write`'s lag holds its trim, so it is not counted.
  - `Write` draws each glyph's outline in the first half of that glyph's own progress and only
    fills it in the second half. The last outline is therefore done halfway through the last
    glyph's progress, and the reveal's last frames cut nothing (`tail_frames`).
  - Every scene runs at 60 fps, and `Write`'s run time is Manim's default for the block's length.

| Arm | Frames | Frames that cut | Nodes cut per frame, mean (max) | Curves cut per frame, mean (max) | Fill-only tail |
|---|---|---|---|---|---|
| `write_mathtex_p50` | 60 | 48 | 1.75 (3) | 23 (48) | 11 |
| `write_mathtex_p90` | 120 | 107 | 2.69 (4) | 50 (93) | 12 |
| `write_text_p90` | 120 | 107 | 4.11 (5) | 78 (113) | 12 |
| `create_orbit` | 252 | 251 | 1 | 240 | 0 |
| `create_plot_traced` | 60 | 59 | 1 | 163 | 0 |
| `create_plot_sampled` | 60 | 59 | 1 | 800 | 0 |
| `create_dashed_circle` | 60 | 59 | 1 | 8, 60 dashes | 0 |
| `create_dashed_rounded_rectangle` | 60 | 59 | 1 | 8, 40 dashes | 0 |

  The traced plot's row is the plot reveal's (#389, at `c96da96a5`; `measure.py --check` with that
  tree first): its reveal is its node's own trim, cut at every frame from the sampling the
  unrevealed plot keeps, and its curves are that sampling's segments.

## Units

**A row's main figure** is ms per frame of `pld-ir keys`, timed by static_paths' method.
- What it covers: the evaluation, the snapshot and the frame key, on one thread, with
  `PALLADION_SELF_CHECK=0`, at 1 and 8 shutter steps.
- How it is computed, as static_paths does: a difference of medians, not a median of paired
  differences. Over R runs, with T(0..F) the time of `keys --frames 0:F+1` and T(0) the time of
  `keys --frames 0:1`, per frame = (median of T(0..F) − median of T(0)) / F. F is the reveal's
  frames after frame 0, so every timed frame is inside the reveal. The trees alternate within each
  run.

**The cost side** is prepare.
- What it covers: the time of `keys --frames 0:0`, which reads the package, verifies it in full
  and creates the evaluator, with no frame. It is the median of `--prep-runs` runs, interleaved
  the same way.
- What isolates lift 1's share: the difference between the attribution tree and the after tree
  (below), whose packages are the same bytes. The process start is in both, so a difference
  smaller than the run-to-run spread is reported as such.

**Not measured:** GPU time, rasterisation, encoding, and the daemon's render path.

## The trees

- **before**: trunk without lift 1.
- **after**: the head that carries lift 1.
- **attribution**: the head with lift 1's two `prepare_ops_source` calls taken out. Every source is
  then cut by the per-call spline, as `apply_path_ops` does for an unprepared source. This
  separates lift 1 from everything else that differs between trunk and the head.

The attribution tree is a measurement-only local commit, never pushed. Its diff against the head:

```diff
--- a/cpp/eval/src/scene.cpp
+++ b/cpp/eval/src/scene.cpp
@@ -356,7 +356,6 @@ class Preparer {
   void ops_on_resource(std::uint32_t i) {
     NodePrep& p = e_.nodes[i];
     p.ops_source = std::make_shared<EvaluatedPath>(evaluated_path(*p.path_data));
-    prepare_ops_source(p.ops, p.ops_source);  // its spline, made here and not per frame (C3 V7's lift 1)
     const bool varies = path_ops_tracked_.count(i) || p.base[std::size_t(S::PropertyId::TrimStart)].program ||
                         p.base[std::size_t(S::PropertyId::TrimEnd)].program;
     if (!p.ops.dash && varies) e_.ops_on_resources.push_back(i);  // nodes are prepared in order
@@ -800,7 +799,7 @@ bool Preparer::geometry(std::uint32_t i) {
         if (chooses) {
           NodePrep::GlyphItem item{hash, k == 0 ? p.local_bounds : path_data_bounds(*data), data, nullptr};
           if (p.ops.any && k == 0) item.ops_source = p.ops_source;
-          if (p.ops.any && k) prepare_ops_source(p.ops, item.ops_source = std::make_shared<EvaluatedPath>(evaluated_path(*data)));
+          if (p.ops.any && k) item.ops_source = std::make_shared<EvaluatedPath>(evaluated_path(*data));
           p.choice_items.push_back(std::move(item));
         }
       }
```

**Same workload bytes.** For every arm, the trees' wires are byte-identical apart from
`schema_version`'s four bytes (trunk 28, the head 29); `measure.py` checks this and prints
`wire_identical`. An arm whose wire a head changes on purpose is named with its reason in
`measure.py`'s `WIRE_CHANGED`, and its row says so (`wire_exempt`): `create_plot_traced`, whose
reveal the plot reveal writes as the node's trim where trunk wrote a tracker's range. The
attribution tree and the after tree build the same package bytes, and
`measure.py` checks that their snapshot hashes agree at every frame, at 1 and 8 steps
(`same_snapshots_attribution_after`).

## Reproducing

From a checkout root, inside `tools/env`, with each tree's release build of `pld-ir`, `palladiond`
and `pld-measure`. The timed part takes the machine's measurement lock itself, through
`tools/measure`:

    python3 perf/workloads/path_reveal/measure.py \
        --pld-ir before=<trunk>/build/release/cpp/ir/pld-ir \
        --pld-ir attribution=<head without the two calls>/build/release/cpp/ir/pld-ir \
        --pld-ir after=build/release/cpp/ir/pld-ir [--arm NAME]... [--runs 7] [--prep-runs 21]

`--check` builds every arm in every tree once, untimed and without the lock, and prints the
identity checks and the sizes. It refuses a label given twice, or fewer than two trees. Either
mode stops, naming the arm and the trees, when the wires
differ apart from `schema_version` (an arm in `WIRE_CHANGED` excepted), when the reveals' lengths
differ, when the attribution and after trees build different packages, or when two trees with the
same package differ in a snapshot. `--check --fault package` (the after tree given each arm's
package of the next arm) and `--check --fault snapshot` (the last pair of trees with the same
package compared one frame apart) show that these gates stop the run: each must exit non-zero,
naming the pair.

## Rows

- **2026-12-14, palladion-cpu, quiet window (load 0.09–0.29), 7 runs (21 for prepare).** Before
  3ef2968b4 (trunk with this workload), after 7444e3931 (#344, the lift of a constant evaluated
  path source). `create_plot_sampled` is 22–24% cheaper a frame at 1 and 8 steps (0.2493 → 0.1945
  ms at 8); every other arm is flat within its spread; prepare is 2–4% slower on most arms (about
  0.03 ms, once per package). The table and the raw output:
  `docs/doperpowers/ledgers/2026-12-13-p1-c3-v7-lift1-rows/`.
- **2026-12-14, palladion-cpu, run `b11-c96da96a54cd-w1845`, 7 runs (21 for prepare).** One-minute
  load 0.00 at the start (18:17:35Z) and 0.15 at the end (18:17:47Z), 12 s. Before
  700b824ff537f525c9d3dd54ca5cdf0a97d77de0 (main at the twenty-ninth landing), after
  c96da96a54cdbc712b8f7a3adf12ad44c3a7cf3d (#389, the plot reveal, over it). The plot reveal makes
  `create_plot_traced`'s frame 0.3499 → 0.0264 ms at 1 step and 2.674 → 0.0853 ms at 8, its
  per-run ranges disjoint at both, and its prepare 1.404 → 1.228 ms (interquartile ranges disjoint).
  The 7 controls show no resolved change a frame: before's and after's ranges overlap on every one
  at both step counts. Prepare's interquartile ranges are also disjoint, lower after, on three
  controls (`write_mathtex_p90`, `write_text_p90`, `create_dashed_circle`). The raw output, with
  host paths replaced:
  `docs/doperpowers/ledgers/2026-12-13-p1-c3-v7-plot-reveal/headB/out/b11-c96da96a54cd-w1845.txt`.

  Per frame, ms: median [range over the 7 runs]. Prepare, ms: median [interquartile range over the 21].

  | Arm | 1 step, before | 1 step, after | 8 steps, before | 8 steps, after | Prepare, before | Prepare, after |
  |---|---|---|---|---|---|---|
  | `write_mathtex_p50` | 0.0255 [0.023, 0.0267] | 0.0255 [0.0248, 0.0269] | 0.1186 [0.1167, 0.1216] | 0.1186 [0.1178, 0.1203] | 1.548 [1.529, 1.59] | 1.571 [1.532, 1.586] |
  | `write_mathtex_p90` | 0.0508 [0.0499, 0.0511] | 0.051 [0.0503, 0.0518] | 0.2947 [0.2911, 0.2959] | 0.2919 [0.2895, 0.2948] | 2.644 [2.588, 2.671] | 2.55 [2.51, 2.583] |
  | `write_text_p90` | 0.0712 [0.0709, 0.0722] | 0.0716 [0.0706, 0.0735] | 0.4362 [0.4313, 0.4391] | 0.4353 [0.433, 0.4366] | 3.466 [3.448, 3.498] | 3.321 [3.279, 3.358] |
  | `create_orbit` | 0.0226 [0.0206, 0.0231] | 0.0225 [0.0209, 0.0254] | 0.0959 [0.0946, 0.0968] | 0.0965 [0.0951, 0.0973] | 1.09 [1.038, 1.111] | 1.105 [1.054, 1.117] |
  | `create_plot_traced` | 0.3499 [0.3486, 0.3512] | 0.0264 [0.0249, 0.0272] | 2.674 [2.6567, 2.7842] | 0.0853 [0.079, 0.089] | 1.404 [1.35, 1.423] | 1.228 [1.178, 1.243] |
  | `create_plot_sampled` | 0.0348 [0.0341, 0.0358] | 0.0345 [0.0329, 0.0359] | 0.1683 [0.1655, 0.1692] | 0.1667 [0.1652, 0.1701] | 1.258 [1.217, 1.278] | 1.268 [1.231, 1.277] |
  | `create_dashed_circle` | 0.0873 [0.0859, 0.0888] | 0.0865 [0.0841, 0.0937] | 0.618 [0.6163, 0.6281] | 0.6185 [0.6113, 0.622] | 1.817 [1.789, 1.851] | 1.755 [1.711, 1.774] |
  | `create_dashed_rounded_rectangle` | 0.0433 [0.0413, 0.0464] | 0.0437 [0.0429, 0.045] | 0.2864 [0.2843, 0.3] | 0.2844 [0.2833, 0.2903] | 1.586 [1.536, 1.603] | 1.545 [1.534, 1.552] |
