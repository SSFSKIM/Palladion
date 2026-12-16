// The test filter's fits (calibrate_filter_fit.h).
#include "calibrate_filter_fit.h"

#include <cstdio>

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

CostCalibration as_filter_fit(const std::string& name, CostCalibration c) {
  if (name == kFilterRowFit) return c;
  return as_comparison(std::move(c));
}

std::vector<std::pair<std::string, CostCalibration>> fit_filter_points(std::span<const SweepPoint> points,
                                                                       const std::string& run_id,
                                                                       std::optional<gpu::DeviceClass> device_class,
                                                                       bool defer_checks) {
  std::vector<std::pair<std::string, CostCalibration>> out;
  for (const NamedSpec& n : calibrate_filter_specs(run_id, device_class)) {
    CostCalibration c = as_filter_fit(n.name, calibrate_cost(points, n.spec));
    if (!defer_checks) {
      if (n.name == kFilterRowFit) check_calibration_row(c, {});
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
    if (n.name == kFilterRowFit) check_calibration_row(c, {});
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
