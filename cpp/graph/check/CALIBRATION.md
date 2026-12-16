# Adopting a measured Cost

A sweep fits a price. A separate check proves that lowering charges that price and that it covers production chains. A registration is **Provisional** until both checks and both after-run guards pass. A numerical refit alone is not authorization to adopt.

## Sweep caller

Link `pld_graph_calibrate_io`. The public headers under `palladion/graph/check/` are `calibrate.h` (points, fit and `TightCharge`), `calibration_checks.h` (checks), `keep_awake.h` (submission) and `calibrate_io.h` (artifact and receipts). No graph-check kinds or harness are needed.

* Supply the class, run id and named specs. The first names the one publishable row. Open a `CalibrationArtifactWriter` before measurement, add each point as measured and close immediately after the last planned point, **before** checking the row. Abandon an incomplete sweep. Fit via `calibrate_named_cost(points, specs.front())`. A passing proof binds the publishable name, recorded spec and exact ordered points; `calibrate_cost` alone is numerical only. Keep its numerical envelope while the checks run.
* Feed raw single-dispatch intervals to `single_dispatch_refusal(run, kind, ceiling_ns)` (default 25 ms). A multi-dispatch total cannot test that ceiling. If K=1 is absent, also measure the largest chunk on its own outside the fit.
* Lower the candidate on each tight input's original shape. Build `PlanCharges` keyed by `TightCharge::input`, in **fs**: sum `PassCut::at_fs(units)` over actual chunks, or multiply by K for identical chunks. Never sum rounded ps or recompute a substitute price from the fitted columns. `auto proof = check_calibration_row(fit, prices)` requires every tight input, checks exact equality and the headroom × point-rounding × tight-band bound, and withholds provenance on failure. `replay_calibration_row(fit)` prints the factors but can never issue a proof.
* If `proof.errors().empty()`, append `writer.verdict(fit_name, proof, chain_failure, &error)`. Otherwise use `writer.verdict(fit_name, envelope, reason, chain_failure, &error)` with a nonempty sweep refusal. An empty chain failure means passed; use `std::nullopt` for a chain not run in this job. A sweep cleared without its chain reads `chain-owed`; commit it as input with the row's terms registered **Provisional**, not as a checked price. Keep the full proposed bounds and fallback in the registration and return `registration.production_cost()` from the ordinary plan callback; that strips the coverage claim until adoption.

## Chain caller and commit budget

One timed job, one lane's binary, one exact gtest filter. The binary reads `PALLADION_CALIBRATION_ARTIFACT` (the job's decompressed copy). **Before measuring**, call `CalibrationChainWriter::open(path, fit_name, registration, &error)` with the row this head actually lowers, not a fresh fit. It refuses unless the sweep owes a separate chain and the class, run id, fit, exact prices, ranges and pinned fallback match. Time the registration's own row with its own bounds and fallback, not the reconstructed fit. Its `sweep()` is the source for the run id, points, spec and bracket refit. A private measurement registry may use the candidate and that pending artifact for judgement; never ship that registry.

Use a warmed `KeepAwake` on Apple and `ChainMeasurement{implementation_id, &awake, granularity}`. Supply production cuts, an unvalidated hardware device with timestamps, and `RunJudgeOptions::calibrated_bracket_ns` from the sweep. For each production shape and pass call `judge_bracketed_chain`. Its execution callback:

1. Calls `measurement.configure(context)` before instantiation (use tuning `timed=1` for node brackets). It selects the implementation and adds the controls. `select` can restrict the selected works further.
2. Refuses any `measurement.check_submission(unit)` error before submission. Submit the measured segment via `awake->execute`: the unbracketed filler immediately precedes it, no wait in between. After the wait, call the supplied observer on **every** unit before releasing its recording. Return an error string or empty success.
3. The helper repeats the callback for warmup and judged samples. Print the returned lines, including which implementation alone was bracketed and the hand-over report. Use `ChainChecks::add` with the expected number of judged brackets; require a nonempty check and no failures. Write `job.verdict(failure, &error)` once. This generates a fresh attempt id; the shell never supplies one.

**Cap: 12 commits per measured submission** (`segment_commits` in `dispatch_timing.cpp`). Each timestamp ends one commit. Count **2 hand-over + 2 empty + 2 × bracketed sites + tail**, where tail is 1 if any pass follows the last timestamp, otherwise 0. Count sites at the requested granularity, not dispatches inside a site. The filler is a separate submission: zero against this cap. Without a hand-over subtract 2. Do not drop the controls to fit a larger chain.

M3 at `0785d6c59`, `cpp/render/exprnodes/tests/calibrate_sweep.cpp` and `src/node.cpp`: one expression work per frame, Evaluate/Fixup/Flags once each, then an unbracketed capture. Fused and separate forms have the same number of pairs; extra dispatches stay inside them.

| Measured chain | exprnodes.tape sites | exprnodes.kernel sites | Awake commits |
|---|---:|---:|---:|
| Tape rows, all five surfaces including the preflight | 3 | 0 | 11 |
| Tape steps, sqrt edge including both occupancy runs | 3 | 0 | 11 |
| Kernel rows, all five surfaces | 0 | 3 | 11 |
| Kernel steps, sqrt edge | 0 | 3 | 11 |

None needs a site dropped. With the capture tail, a fourth pair would make 13. Two selected expression works of the same implementation would make 17: bracket three fewer sites by selecting just one work's three templates, then rotate the selection on the same graph. If a different implementation is present, leave it unbracketed when measuring this one.

## Timed wrappers

Use a `timed = true` mini job (gate announcement settle), building the lane binary and `graph-calibrate-refit` beside it. For a separate chain from another lane, with absolute paths and from any directory:

```bash
"$repo/cpp/graph/check/run_calibrate_chain.sh" "$bin/other-check" OtherLane.ProductionChain \
  "$repo/$lane/calibration/$row.$run.points.txt.gz" "$out"
```

This wrapper takes the measurement lock, verifies status 6 on the decompressed copy, waits for quiet, runs the test, checks quiet again and writes only to the output directory. The input stays immutable. N3's `graph-cost-calibrate-filter-chain` in `ci/jobs.d/n3.toml` shows the wiring. The gate has no per-job variable forwarding: update the default artifact path when staging a new sweep, or set `PLD_CALIBRATION_INPUT` on the executing host. The current default is the ruled v2 file; it deliberately refuses **before** GPU measurement.

For a lane's own sweep wrapper, source `"$repo/cpp/graph/check/gpu_quiet.sh"` under `tools/measure`. `gpu_quiet_settle` waits out build load, refuses competing CI and performs `gpu_quiet_read before`. A busy before-read exits 75 without measuring. Immediately after the binary, still under the lock, call `gpu_quiet_read after`. If it fails append `refused when=after rule=$gpu_quiet_rule found=<gpu_quiet_pct of gpu_quiet_found>` to the copy and fail the job. Never clear that run. Only after a quiet read:

```bash
graph-calibrate-refit --guard-clear "$artifact"        # sweep, including an inline chain
graph-calibrate-refit --guard-clear-chain "$artifact"  # separate chain only
```

If the binary failed, insert `--refusal-only` before the path and preserve job failure. Only a negative receipt is then allowed. `graph-calibrate-refit --status "$artifact"` must return **0** to adopt; 2 unreadable, 3 refused, 4 pending, 5 legacy, 6 chain owed.

## Registration and the v3 switch

Commit `gzip -9n -c "$checked_copy" > "$lane/calibration/$row.$run.points.txt.gz"`. Replace the staged chain-owed file, if any. Put a `CalibrationRegistration` in `Executable::calibrations` for each class and row, including shape-dependent and fused rows: row name, class, exact `Cost` returned by the plan callback, run id, repository-relative artifact path, `calibration_row_digest(cost)`, empty ruling and `calibration_range_digest(cost)`. Pin both digest strings as constants at adoption, not calls evaluated against the current declaration. The second digest covers the per-term ranges, run range and fallback. The reader independently reconstructs ranges from the frozen sweep: fixed is the declared dispatch count, other terms use the chunk columns at one dispatch, runs use summed actual dispatch counts. The v2/v3 files do not store the production fallback (the sweep can use K-dependent prices); its independent pin lives in the registration. Register the lane in `adoption_test.cpp`. Lowering matches the entire declared cost and class; the CPU test checks status, class, run, and the three-way digest match. Evidence never enters plan bytes or the render loop. A raw v2 artifact remains legacy even where its registered row is accepted by ruling.

To replace the ruled Apple filter, in **one adoption commit**:

1. Confirm the new v3 output reads calibrated, commit its gzip as above, and point the demo job at the new path. Update the registered terms, swept ranges, run range, fallback, run id and both digests in `kinds.cpp`, B in `kinds.h`, and the formula/label expectations in `check_test.cpp`. Leave the ruling empty. The old ruling fails as soon as a checked sibling exists for this row.
2. Delete `ruling_e4_2026_12_16_whole_ps_replay` and the legacy adoption branch in `adoption.cpp`, plus the ruling-specific tests. Remove the superseded gzip. Keep historical numerical readers; legacy is not a checked status.
3. Run `ctest --preset release -R '^pld_graph_'` with the new registration. The adoption output must name the new run and digest.

Unused size fallback: if an artifact exceeds about 50 KB compressed, retain the sealed header, run, spec, pending, end, verdict and receipt records with the seal digest. That would require a separate compact reader: it cannot re-hash missing points or reproduce a numerical fit. Do not truncate a normal artifact; today's reader rejects it.
