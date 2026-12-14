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
- **The traced plot is outside lift 1; the sampled plot is inside it.** A traced plot's reveal
  samples the curve again over its revealed range (`ParametricCurve`), with no cut, so lift 1 has
  nothing to prepare; the plot reveal is the next head. A sampled plot is a `SampledCurve`: a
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
| `create_plot_sampled` | 60 | 59 | 1 | 800 | 0 |
| `create_dashed_circle` | 60 | 59 | 1 | 8, 60 dashes | 0 |
| `create_dashed_rounded_rectangle` | 60 | 59 | 1 | 8, 40 dashes | 0 |

  The traced plot's reveal cuts no path: it is not counted here.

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
`wire_identical`. The attribution tree and the after tree build the same package bytes, and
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
differ apart from `schema_version`, when the reveals' lengths differ, when the attribution and
after trees build different packages, or when two trees with the same package differ in a
snapshot. `--check --fault package` (the after tree given each arm's package of the next arm) and
`--check --fault snapshot` (the last pair of trees with the same package compared one frame
apart) show that these gates stop the run: each must exit non-zero, naming the pair.

## Rows

- **2026-12-14, palladion-cpu, quiet window (load 0.09–0.29), 7 runs (21 for prepare).** Before
  3ef2968b4 (trunk with this workload), after 7444e3931 (#344, the lift of a constant evaluated
  path source). `create_plot_sampled` is 22–24% cheaper a frame at 1 and 8 steps (0.2493 → 0.1945
  ms at 8); every other arm is flat within its spread; prepare is 2–4% slower on most arms (about
  0.03 ms, once per package). The table and the raw output:
  `docs/doperpowers/ledgers/2026-12-13-p1-c3-v7-lift1-rows/`.
