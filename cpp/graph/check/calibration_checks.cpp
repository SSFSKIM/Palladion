#include "palladion/graph/check/calibration_checks.h"

#include <algorithm>
#include <iomanip>
#include <sstream>

#include "palladion/graph/check/calibrate_io.h"

namespace palladion::graph::check {

std::string check_tight_charge(const std::string& name, const TightCharge& p,
                                std::optional<unsigned __int128> plan_fs, std::string& line) {
  const auto charge = plan_fs.value_or(p.envelope_fs);
  const auto digits = [](unsigned __int128 fs) { return LpInt::from_u128(fs).to_string(); };
  std::ostringstream out;
  out << "overcharge " << name << ": estimate_fs=" << digits(charge) << " row_fs=" << digits(p.envelope_fs)
      << " plan=" << (plan_fs ? "lowered" : "not checked");
  std::string error;
  if (p.target_ps && p.fitted_ps > 0) {
    const long double ratio = (long double)charge / (1000.L * p.target_ps);
    const long double headroom = 1 + p.headroom;
    const long double rounding = (long double)p.envelope_fs / (1000 * p.fitted_ps * headroom);
    const long double fit = p.fitted_ps / p.target_ps;
    const long double bound = headroom * rounding * (1 + kTightWithin);
    out << std::setprecision(12) << " estimate/target=" << ratio << " headroom=" << headroom
        << " rounding=" << rounding << " fit/target=" << fit << " tight_limit=" << 1 + kTightWithin
        << " bound=" << bound;
    // ratio > bound, cross-multiplied after cancelling headroom. Group the right-hand product exactly
    // as in tight-point selection so the band edge is inclusive without a floating-point tolerance.
    if (charge * p.fitted_ps > p.envelope_fs * (p.target_ps * (1 + kTightWithin))) {
      // Rounding is the row's allowance, not an independent limit. The plan/row multiplier must be one.
      const bool plan_over = charge > p.envelope_fs;
      const bool fit_over = p.fitted_ps > p.target_ps * (1 + kTightWithin);
      error = "above the overcharge bound, factor=";
      if (plan_over) error += "lowered plan/row";
      if (fit_over) error += plan_over ? " and fit/target" : "fit/target";
    }
  } else {
    out << " zero-work point";
    if (charge) error = "nonzero charge against zero work";
  }
  if (charge != p.envelope_fs) {
    if (!error.empty()) error += "; ";
    error += "lowered plan differs from the fit in fs";
  }
  line = out.str();
  return error.empty() ? "" : line + ": " + error;
}

namespace {

std::vector<std::string> check_charges(CostCalibration& row, const PlanCharges* planned) {
  std::vector<std::string> errors;
  if (row.refused) return errors;
  for (std::size_t i = 0; i < row.charges.size(); ++i) {
    const TightCharge& p = row.charges[i];
    std::optional<unsigned __int128> plan;
    if (planned) {
      if (auto it = planned->find(p.input); it != planned->end()) plan = it->second;
      else errors.push_back(row.tight[i] + ": no lowered plan charge");
    }
    std::string line;
    const std::string why = check_tight_charge(row.tight[i], p, plan, line);
    row.lines.push_back("calibrate " + row.run_id + ": " + line);
    if (!why.empty()) errors.push_back(why);
  }
  for (const auto& why : errors) withhold_calibration(row, why);
  return errors;
}

}  // namespace

void replay_calibration_row(CostCalibration& fit) { check_charges(fit, nullptr); }

MeasuredRowCheck check_calibration_row(CostCalibration& fit, const PlanCharges& lowered) {
  MeasuredRowCheck checked;
  if (fit.measurement_digest().empty()) {
    checked.errors_.push_back("a measured check requires a named sweep fit");
    withhold_calibration(fit, checked.errors_.front());
    return checked;
  }
  if (fit.refused || fit.provenance != Cost::Provenance::Calibrated ||
      fit.envelope.provenance != Cost::Provenance::Calibrated || !fit.points || fit.charges.empty() ||
      fit.tight.size() != fit.charges.size()) {
    checked.errors_.push_back("no eligible fit with tight charges");
    withhold_calibration(fit, checked.errors_.front());
    return checked;
  }
  checked.errors_ = check_charges(fit, &lowered);
  if (checked.errors_.empty()) {
    checked.measurement_digest_ = fit.measurement_digest();
    checked.row_ = fit.envelope;
  }
  return checked;
}

std::string single_dispatch_refusal(const RunTime& run, const std::string& kind, std::uint64_t ceiling_ns) {
  if (run.dispatches != 1 || !run.measured_ns || *run.measured_ns <= ceiling_ns) return {};
  const auto limit = ceiling_ns % 1'000'000 ? std::to_string(ceiling_ns) + " ns" : std::to_string(ceiling_ns / 1'000'000) + " ms";
  return "one " + kind + " dispatch measured " + std::to_string(*run.measured_ns) +
         " ns, above dispatch_ns's ceiling of " + limit;
}

void ChainMeasurement::configure(InstanceContext& ctx) const {
  ctx.empty_bracket = true;
  ctx.handover_bracket = awake != nullptr;
  ctx.time_each_pass = granularity == RunGranularity::Pass;
  ctx.bracket_only = [kind = implementation, keep = select](const Work& work) {
    return work.implementation == kind && (!keep || keep(work));
  };
}

std::string ChainMeasurement::check_submission(const Unit& unit) const {
  if (unit.empty_bracket != (awake ? 2 : 0)) return "missing calibration controls";
  const auto commits = segment_commits(unit);
  if (awake && commits.size() != 1) return "keep-awake requires one measured submission per unit";
  for (const auto n : commits)
    if (n > kCalibrationMaxCommits) return "chain submission makes " + std::to_string(n) + " commits";
  return {};
}

std::string chain_handover_line(const std::string& name, const ChainMeasurement& timing) {
  const auto& samples = timing.handovers_ns;
  std::string line = name + " hand-over samples=" + std::to_string(samples.size());
  if (samples.empty()) line += " median_ns=na min_ns=na max_ns=na";
  else {
    const auto [lo, hi] = std::minmax_element(samples.begin(), samples.end());
    const std::uint64_t ps = median_of_ns(samples);
    line += " median_ns=" + std::to_string(ps / 1000) + (ps % 1000 ? ".5" : ".0") +
            " min_ns=" + std::to_string(*lo) + " max_ns=" + std::to_string(*hi);
  }
  return line + " max_commits=" + std::to_string(timing.max_commits) + " (reported, not judged)";
}

RunJudgement judge_bracketed_chain(const gpu::Device& device, const std::string& name, const RunJudgeOptions& options,
                                   ChainMeasurement* measurement,
                                   const std::function<std::string(const ChainObserver&)>& execute) {
  const auto granularity = measurement ? measurement->granularity : RunGranularity::Node;
  RunJudgement failure;
  if (measurement && device.deviceClass() == gpu::DeviceClass::AppleTile && !measurement->awake) {
    failure.error = "no keep-awake filler for the Apple chain";
    return failure;
  }
  std::vector<std::vector<RunTime>> executions(kTimingWarmups + kTimingRepeats);
  for (auto& runs : executions) {
    const auto error = execute([&](const gpu::Device& d, const Instance& instance, std::uint32_t ui,
                                   const gpu::Recording& rec) {
      const auto times = run_times(d, instance, ui, rec, name, granularity);
      if (!times.error.empty()) failure.error = times.error;
      if (measurement) {
        for (auto count : times.commits) measurement->max_commits = std::max(measurement->max_commits, count);
        if (times.handover_ns) measurement->handovers_ns.push_back(*times.handover_ns);
        else if (measurement->awake) failure.error = "unanswered hand-over pair";
        for (const auto& t : times.runs)
          if (!t.empty && t.implementation != measurement->implementation)
            failure.error = "unexpected bracket on " + t.implementation;
      }
      runs.insert(runs.end(), times.runs.begin(), times.runs.end());
    });
    if (!error.empty()) failure.error = error;
    if (!failure.error.empty()) return failure;
  }
  auto result = judge_runs(device, name, executions, granularity, options);
  if (measurement) {
    result.lines.insert(result.lines.begin(), chain_handover_line(name, *measurement));
    result.lines.insert(result.lines.begin(), name + " bracketed: " + measurement->implementation +
                                             " only; other stages unbracketed, no verdict on them");
  }
  return result;
}

void ChainChecks::add(const std::string& name, const std::string& implementation, std::size_t expected,
                      const RunJudgement& result) {
  if (!result.error.empty()) {
    failures.push_back(name + ": " + result.error);
    return;
  }
  failures.insert(failures.end(), result.envelope_failures.begin(), result.envelope_failures.end());
  const std::size_t n = std::count_if(result.runs.begin(), result.runs.end(), [&](const RunVerdict& r) {
    return r.run.implementation == implementation && r.verdict;
  });
  judged += n;
  if (!expected || n != expected || result.unanswered)
    failures.push_back(name + ": " + std::to_string(n) + " of " + std::to_string(expected) + " " + implementation +
                       " runs judged, " + std::to_string(result.unanswered) + " unanswered brackets");
}

}  // namespace palladion::graph::check
