// The test filter's fits (calibrate_filter_fit.h).
#include "calibrate_filter_fit.h"

#include <cstdio>

namespace palladion::graph::check {

std::vector<NamedSpec> calibrate_filter_specs(const std::string& run_id, std::optional<gpu::DeviceClass> device_class) {
  std::vector<NamedSpec> out;
  for (const auto& [name, terms] : {std::pair<std::string, std::vector<std::string>>{"fixed+taps+texels", {"fixed", "taps", "texels"}},
                                    {"fixed+taps", {"fixed", "taps"}}}) {
    NamedSpec n{name, {}};
    n.spec.terms = terms;
    n.spec.run_id = run_id;
    n.spec.device_class = device_class;
    out.push_back(std::move(n));
  }
  return out;
}

void print_filter_fit(const std::string& name, const CostCalibration& c) {
  for (const std::string& l : c.lines) std::printf("calibrate-filter fit=%s %s\n", name.c_str(), l.c_str());
  std::printf("calibrate-filter fit=%s provenance=%s B_ns=%llu empty_ns=%s refusal=%s\n", name.c_str(),
              c.provenance == Cost::Provenance::Calibrated ? "calibrated" : "provisional", (unsigned long long)c.bracket_ns,
              c.empty_median_ns ? std::to_string(*c.empty_median_ns).c_str() : "na",
              c.refusal.empty() ? "none" : c.refusal.c_str());
  std::fflush(stdout);
}

std::vector<std::pair<std::string, CostCalibration>> fit_filter_points(std::span<const SweepPoint> points,
                                                                       const std::string& run_id,
                                                                       std::optional<gpu::DeviceClass> device_class) {
  std::vector<std::pair<std::string, CostCalibration>> out;
  for (const NamedSpec& n : calibrate_filter_specs(run_id, device_class)) {
    CostCalibration c = calibrate_cost(points, n.spec);
    print_filter_fit(n.name, c);
    out.emplace_back(n.name, std::move(c));
  }
  return out;
}

std::vector<std::pair<std::string, CostCalibration>> refit_filter_artifact(const CalibrationArtifact& a) {
  std::vector<std::pair<std::string, CostCalibration>> out;
  for (const NamedSpec& n : calibrate_filter_specs(a.run_id, a.device_class)) {
    CostCalibration c = refit_calibration(a, n.name, n.spec);
    print_filter_fit(n.name, c);
    out.emplace_back(n.name, std::move(c));
  }
  return out;
}

}  // namespace palladion::graph::check
