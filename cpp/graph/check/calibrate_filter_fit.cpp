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

namespace {

void replace_all(std::string& s, const std::string& from, const std::string& to) {
  for (std::size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size())) s.replace(at, from.size(), to);
}

}  // namespace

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
                                                                       std::optional<gpu::DeviceClass> device_class) {
  std::vector<std::pair<std::string, CostCalibration>> out;
  for (const NamedSpec& n : calibrate_filter_specs(run_id, device_class)) {
    CostCalibration c = as_filter_fit(n.name, calibrate_cost(points, n.spec));
    print_filter_fit(n.name, c);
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
