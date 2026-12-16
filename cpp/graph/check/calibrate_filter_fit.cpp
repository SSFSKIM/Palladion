// The test filter's fits (calibrate_filter_fit.h).
#include "calibrate_filter_fit.h"

#include <cstdio>
#include <iomanip>
#include <sstream>

namespace palladion::graph::check {

std::vector<NamedSpec> calibrate_filter_specs(const std::string& run_id, std::optional<gpu::DeviceClass> device_class) {
  std::vector<NamedSpec> out;
  for (const auto& [name, terms] :
       {std::pair<std::string, std::vector<std::string>>{std::string(kFilterRowFit), {"fixed", "taps", "texels", "depth"}},
        {std::string(kFilterComparisonFit), {"fixed", "taps", "texels"}}}) {
    NamedSpec n{name, {}};
    n.spec.terms = terms;
    n.spec.run_id = run_id;
    n.spec.device_class = device_class;
    out.push_back(std::move(n));
  }
  return out;
}

std::string check_filter_charge(const std::string& name, const TightCharge& p,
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

void print_filter_fit(const std::string& name, const CostCalibration& c) {
  const char* role = name == kFilterRowFit ? "row" : name == kFilterComparisonFit ? "comparison, not a Cost" : "not one this build fits";
  for (const std::string& l : c.lines) std::printf("calibrate-filter fit=%s (%s) %s\n", name.c_str(), role, l.c_str());
  std::printf("calibrate-filter fit=%s role=%s provenance=%s B_ns=%llu empty_ns=%s pooled_empty_ns=%llu overcharge_ns=%llu "
              "slack=%.4f tight=%zu refusal=%s\n",
              name.c_str(), role,
              name != kFilterRowFit ? "not a Cost" : c.provenance == Cost::Provenance::Calibrated ? "calibrated" : "provisional",
              (unsigned long long)c.bracket_ns, c.empty_median_ns ? std::to_string(*c.empty_median_ns).c_str() : "na",
              (unsigned long long)c.pooled_empty_median_ns, (unsigned long long)c.bracket_overcharge_ns, c.slack, c.tight.size(),
              c.refusal.empty() ? "none" : c.refusal.c_str());
  std::fflush(stdout);
}

namespace {

void replace_all(std::string& s, const std::string& from, const std::string& to) {
  for (std::size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size())) s.replace(at, from.size(), to);
}

}  // namespace

std::vector<std::string> check_filter_row(CostCalibration& row, std::span<const std::string> failures,
                                          const FilterPlanCharges* planned) {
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
    const std::string why = check_filter_charge(row.tight[i], p, plan, line);
    row.lines.push_back("calibrate " + row.run_id + ": " + line);
    if (!why.empty()) errors.push_back(why);
  }
  if (failures.empty() && errors.empty()) return errors;
  for (std::string& l : row.lines) {
    replace_all(l, ": Calibrated:", ": Provisional:");
    replace_all(l, ": Calibrated inside", ": Provisional inside");
  }
  const auto withhold = [&](const std::string& why) {
    row.refusal += (row.refusal.empty() ? "" : "; ") + why;
    row.lines.push_back("calibrate " + row.run_id + ": not Calibrated from this sitting: " + why);
  };
  for (const std::string& why : failures) withhold(why);
  for (const std::string& why : errors) withhold(why);
  row.provenance = row.envelope.provenance = Cost::Provenance::Provisional;
  row.varied.clear();
  for (auto& f : row.fit) f.calibrated = false;
  return errors;
}

CostCalibration as_filter_fit(const std::string& name, CostCalibration c) {
  if (name == kFilterRowFit) return c;
  // Anything else (the comparison) shares the numerical fit and never yields a Cost: no envelope, never Calibrated,
  // and its lines name no Cost or provenance.
  const bool was = c.provenance == Cost::Provenance::Calibrated;
  c.envelope = Cost{};
  c.envelope.provenance = Cost::Provenance::Provisional;
  c.provenance = Cost::Provenance::Provisional;
  c.varied.clear();
  for (TermFit& f : c.fit) f.calibrated = false;
  if (c.refusal.empty()) c.refusal = "a comparison, not a Cost";
  for (std::string& l : c.lines) {
    replace_all(l, ": the Cost's comment: fitted", ": not a Cost: fitted");
    if (was) replace_all(l, ": Calibrated: not a Cost", ": comparison: not a Cost");
    replace_all(l, ": Calibrated inside the swept ranges", ": a comparison inside the swept ranges");
    replace_all(l, ": Provisional inside the swept ranges", ": a comparison inside the swept ranges");
  }
  return c;
}

std::vector<std::pair<std::string, CostCalibration>> fit_filter_points(std::span<const SweepPoint> points,
                                                                       const std::string& run_id,
                                                                       std::optional<gpu::DeviceClass> device_class,
                                                                       bool defer_checks) {
  std::vector<std::pair<std::string, CostCalibration>> out;
  for (const NamedSpec& n : calibrate_filter_specs(run_id, device_class)) {
    CostCalibration c = as_filter_fit(n.name, calibrate_cost(points, n.spec));
    if (!defer_checks) {
      if (n.name == kFilterRowFit) check_filter_row(c, {});
      print_filter_fit(n.name, c);
    }
    out.emplace_back(n.name, std::move(c));
  }
  return out;
}

std::vector<std::pair<std::string, CostCalibration>> refit_filter_artifact(const CalibrationArtifact& a) {
  std::vector<std::pair<std::string, CostCalibration>> out;
  const auto refused = [&](const std::string& name, const std::string& why) {
    CostCalibration c;
    c.run_id = a.run_id;
    c.points = a.points.size();
    c.refused = true;
    c.refusal = "refit refused: " + why;
    c.lines.push_back("calibrate " + a.run_id + ": " + c.refusal);
    print_filter_fit(name, c);
    out.emplace_back(name, std::move(c));
  };
  const std::vector<NamedSpec> rebuilt = calibrate_filter_specs(a.run_id, a.device_class);
  for (const NamedSpec& n : rebuilt) {
    // The filter's sitting always names its class, and its specs refuse a point of another; one that names none
    // would check no point's class.
    if (!a.device_class) {
      refused(n.name, "the artifact names no device class, and the filter's fits check every point's");
      continue;
    }
    CostCalibration c = as_filter_fit(n.name, refit_calibration(a, n.name, n.spec));  // refuses a name recorded twice or not at all
    if (n.name == kFilterRowFit) {
      std::vector<std::string> failures;
      // Version 1/2 artifacts without the pending note predate this check. Once the job has promised a
      // verdict, only a completed pass can release the row; a partial append cannot look like success.
      bool pending = false;
      for (const std::string& note : a.notes) {
        if (note.starts_with(kFilterFailureNote)) failures.push_back(note.substr(kFilterFailureNote.size()));
        if (note == kFilterPending) pending = true;
        if (pending && note == kFilterPassed) pending = false;
        if (pending && note == kFilterFailed) {
          pending = false;
          if (failures.empty()) failures.emplace_back("row verdict: failed");
        }
      }
      if (pending) failures.emplace_back("row verdict: pending");
      check_filter_row(c, failures);
    }
    print_filter_fit(n.name, c);
    out.emplace_back(n.name, std::move(c));
  }
  // One to one: a recorded fit this build no longer fits is refused by name, not passed over.
  for (std::size_t i = 0; i < a.specs.size(); ++i) {
    bool known = false, first = true;
    for (const NamedSpec& n : rebuilt) known = known || n.name == a.specs[i].name;
    for (std::size_t j = 0; j < i; ++j) first = first && a.specs[j].name != a.specs[i].name;
    if (!known && first) refused(a.specs[i].name, "the recorded fit " + a.specs[i].name + " is not one this build fits");
  }
  return out;
}

}  // namespace palladion::graph::check
