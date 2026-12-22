# Cut plots: clipped curves under a still and a panning view

The packages behind C3's K5.d cost rows and C12 N1's cut-plot rows (`cost_plotscut_*`, `cost_plotsxcut_*`): 20 unfilled `SampledCurve`s of 10^4 samples each under a view group, every one a clipped curve. `cost_plots_scene.py`'s docstring says what each mode and variant draws and why: the sines stay inside the plot clip's box, the steep cubics (`plotscut`) and the long near-horizontal lines (`plotsxcut`) are cut at its y and x edges, and under the pan a cut plot's draws pass K5.d's switch.

## Building the packages

From a tree's root, after its release build of `pld-ir`, with `OUT` a directory of the run's own:

```
for v in still pan; do for m in plotscut plotsxcut; do
  tools/env python3 perf/workloads/cut_plots/cost_plots_scene.py $OUT $v $m &&
  build/release/cpp/ir/pld-ir build $OUT/cost_${m}_${v}.wire -o $OUT/cost_${m}_${v}.pldn
done; done
```

The scenes hold no text, so `pld-ir build` makes the package without a daemon. Mode `plots` (the sines alone, nothing cut) is the control.

`create_plot_sampled`, the sampled plot's `Create` that N1's rows measure beside these, comes from `tools/env python3 perf/workloads/path_reveal/path_reveal.py $OUT create_plot_sampled --package build/release/cpp/ir/pld-ir`. Its `--package` builds through the tree's own `palladiond` (under a runtime directory the script makes and removes), so it needs the release `palladiond` and `pld-measure` as well as `pld-ir`.

## Comparing two trees

A wire records the script that built it as a site: its path from the tree's root when it runs from inside a tree, its file name when it runs from outside. To compare two trees' packages byte for byte, run each tree's SDK on one copy of the script kept outside both trees, as `path_reveal`'s `measure.py` does. The frames do not depend on the site.

## Where the figures are

- C3's K5.d cost rows: `docs/doperpowers/plans/2026-12-12-p1-c3-v7-k5d-fused-bounds.md`.
- N1's rows on these packages: `docs/doperpowers/plans/2026-12-11-p1-c12-n1-frame-values.report.md` ("`C3`'s cut plots", C-C, and the `M3c` retake).
