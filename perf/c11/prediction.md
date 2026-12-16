# How well do benchmarks predict another production?

Start with a deliberately simple baseline that can lose. This experiment
predicts **typical wall time for one file** and chooses between two arms
at matched settings. Test against productions not consulted for tuning.
It cannot predict an eight-minute master from a short shot, a native
resolution from thumbnails, or a different machine's performance.

```sh
b() { tools/env python3 -B perf/c11/bench.py "$@"; }
b forecast "$DEVELOPMENT" "$HOLDOUT_SPEC" "$NEW_DIRECTORY"
# Record the returned plan digest in the experiment record before collecting
# any holdout results. Run NEW_DIRECTORY/plan.json, not the input spec.
b score "$DEVELOPMENT" "$NEW_DIRECTORY"
```

Development and evaluation use the [normal plan and observations](README.md).
One representative or production file per project, no concurrent offers,
one common pair of arms. Set `split` to development or holdout, plus:

- `project`, `origin` and `asset_family` identify the project and the
  groups that would make examples dependent. No repeats within or between
  sets. Group related episodes **before** choosing a representative.
  Editorial judgment is needed: unique strings cannot establish
  independence. The unfiltered two-shot development sample is not itself
  a holdout set, and the reserved math series is only one style.
- `family` identifies the workload class; `clock` identifies the exact
  wall interval; `rate` is a positive [numerator, denominator]. Declare all
  active settings. Other than identifiers, split and length, case fields
  match exactly within a prediction cell. No silent fallback to another
  family, preset, resolution, clock or budget. This first model does not
  extrapolate across settings. Use comparable lengths; it has no explicit
  startup term.

For each arm take the median of each matching development project's
typical ns per position, then multiply by the held-out position count.
Typical times are the existing matched comparison's median estimates,
not aggregate delivered rates. A predicted tie defaults to the declared
control. The new plan binds both forecasts and training digests. The
scorer recomputes them and rejects mismatched builds, machine, driver,
boot or incomplete data. A digest alone cannot prove when someone saw
a result. Preserve the pre-run commitment outside the result directory.
If evaluation informs tuning, retire that holdout for future tests.

- `wape` is total absolute time error divided by total observed time.
  `project_mape` averages absolute relative errors with equal project
  weights. All errors are fractions. These describe the evaluated mix,
  not studio-wide weights.
- `project_mape_interval` is a descriptive central 95% percentile bootstrap
  of the project mean (2,000 draws, seed 11), conditional on the fitted
  model. No interval with one project. With few groups expect unstable
  endpoints; identical errors can give a degenerate range. This assumes
  independently sampled origins and says nothing about unrepresented
  styles, machine variation or uncertainty from choosing the training set.
- Ranking accuracy uses only non-tied predictions with an observed
  direction resolved by the paired comparison. Report decided and total
  counts together. Regret includes **every** project: observed typical
  cost of the predicted choice minus the lower observed cost, even when
  the margin is unresolved. It is a descriptive cost, not a proof of a loss.

The automated checks use deliberately invented costs to exercise wrong
choices, ties, leakage and missing evidence. No holdout measurements or
prediction accuracy are claimed by shipping this tool.
