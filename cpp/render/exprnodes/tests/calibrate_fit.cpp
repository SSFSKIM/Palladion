// engine.expr_surface's six calibration fits apart from any device (calibrate_fit.h).
#include "calibrate_fit.h"

#include <cstdio>
#include <filesystem>
#include <fstream>

namespace palladion::render::exprnodes {

namespace check = graph::check;

namespace {
const char* ev_name(Evaluator ev) { return ev == Evaluator::Tape ? "tape" : "kernel"; }
const char* p_name(Pass p) { return p == Pass::Evaluate ? "evaluate" : p == Pass::Fixup ? "fixup" : "flags"; }
const char* form_name(check::SingleForm f) {
  return f == check::SingleForm::OneDispatchRun    ? "one-dispatch-run"
         : f == check::SingleForm::WholeChunkBound ? "whole-chunk-bound"
                                                   : "none";
}
}  // namespace

std::string calibration_fit_name(Evaluator ev, Pass p) { return std::string(ev_name(ev)) + "." + p_name(p); }

std::string calibration_artifact_file(const std::string& fit_name) { return "calibrate-expr-" + fit_name + ".txt"; }

std::vector<std::string> calibration_terms(Pass p) {
  if (p == Pass::Evaluate) return {"fixed", "unit", kEvaluations, kDepth};
  if (p == Pass::Fixup) return {"fixed", "unit"};
  return {"fixed", "unit", kSeamScan};
}

check::NamedSpec calibration_spec(Evaluator ev, Pass p, const std::string& run_id, std::optional<gpu::DeviceClass> cls) {
  check::NamedSpec n;
  n.name = calibration_fit_name(ev, p);
  n.spec.terms = calibration_terms(p);
  n.spec.dispatches = kDispatches[int(p)];
  n.spec.run_id = run_id;
  n.spec.device_class = cls;
  return n;
}

std::vector<check::NamedSpec> calibration_specs(const std::string& run_id, std::optional<gpu::DeviceClass> cls) {
  std::vector<check::NamedSpec> out;
  for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel})
    for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags}) out.push_back(calibration_spec(ev, p, run_id, cls));
  return out;
}

std::optional<std::string> calibration_sitting_refused(const std::string& path) {
  std::filesystem::path dir = path;
  if (!std::filesystem::is_directory(dir)) dir = dir.parent_path();
  std::ifstream f(dir / "REFUSED");
  if (!f) return std::nullopt;
  std::string all, line;
  while (std::getline(f, line)) all += (all.empty() ? "" : "; ") + line;
  return all.empty() ? std::string("REFUSED") : all;
}

void print_calibration_fit(const std::string& name, std::size_t points, const check::CostCalibration& c) {
  for (const std::string& l : c.lines) std::printf("calibrate-expr fit %s %s\n", name.c_str(), l.c_str());
  std::string row, forms;
  for (const check::TermFit& t : c.fit) {
    row += (row.empty() ? "" : " ") + t.name + "=" + std::to_string(t.envelope_ps) + (t.fitted ? "" : "(unfitted)") +
           (t.calibrated ? "" : "(provisional" + (t.note.empty() ? std::string() : ": " + t.note) + ")");
    if (t.raised_from_ps)
      std::printf("calibrate-expr raise %s term=%s from_ps=%.3f to_ps=%.3f\n", name.c_str(), t.name.c_str(),
                  *t.raised_from_ps, t.fitted_ps);
  }
  for (const auto& [sweep, form] : c.single_forms)
    forms += (forms.empty() ? "" : ",") + std::to_string(sweep) + ":" + form_name(form);
  for (const check::BracketReading& b : c.intercepts)
    std::printf("calibrate-expr bracket %s shape=\"%s\" sweep=%u ks=%zu intercept_ns=%.1f se_ns=%.1f qualified=%d%s%s\n",
                name.c_str(), b.shape.c_str(), b.pass, b.ks, b.intercept_ns, b.se_ns, b.qualified ? 1 : 0,
                b.why.empty() ? "" : " why=", b.why.c_str());
  for (const check::SweptRange& r : c.swept)
    std::printf("calibrate-expr swept %s term=%s per=%s min=%llu max=%llu\n", name.c_str(), r.name.c_str(),
                r.per_dispatch ? "dispatch" : "chunk", (unsigned long long)r.min, (unsigned long long)r.max);
  std::printf("calibrate-expr row %s points=%zu %s single_forms=%s provenance=%s B_ns=%llu B_source=\"%s\" empty_ns=%s "
              "pooled_empty_ns=%llu overcharge_ns=%llu tight=%zu refusal=%s\n",
              name.c_str(), points, row.c_str(), forms.c_str(),
              c.provenance == graph::Cost::Provenance::Calibrated ? "calibrated" : "provisional",
              (unsigned long long)c.bracket_ns, c.bracket_source.c_str(),
              c.empty_median_ns ? std::to_string(*c.empty_median_ns).c_str() : "na",
              (unsigned long long)c.pooled_empty_median_ns, (unsigned long long)c.bracket_overcharge_ns, c.tight.size(),
              c.refusal.empty() ? "none" : c.refusal.c_str());
  if (name.find(".evaluate") == std::string::npos)
    std::printf("calibrate-expr row %s single check by the whole-chunk bound alone: %s\n", name.c_str(), kNoOneDispatch);
  std::fflush(stdout);
}

void print_sitting_verdict(const std::string& run_ids, std::size_t artifacts, const check::SittingVerdict& v) {
  const auto bound = [](const std::optional<std::string>& r) { return r ? *r : std::string("holds"); };
  std::printf("calibrate-expr sitting run=%s artifacts=%zu points=%zu disagreeing=%zu verdict=%s\n", run_ids.c_str(),
              artifacts, v.points, v.disagreeing.size(), v.refused() ? "refused" : "passes");
  std::printf("calibrate-expr sitting pairing %s\n", bound(v.pairing).c_str());
  std::printf("calibrate-expr sitting (a) %s\n", bound(v.a).c_str());
  std::printf("calibrate-expr sitting (b) %s\n", bound(v.b).c_str());
  std::printf("calibrate-expr sitting (c) %s\n", bound(v.c).c_str());
  for (const check::PassDisagreement& d : v.disagreeing) {
    std::string rs;
    for (const check::PassDisagreement::Reading& r : d.readings)
      rs += (rs.empty() ? "" : " ") + std::string("pass") + std::to_string(r.pass) + "_median_ns=" +
            std::to_string(r.median_ps / 1000) + " pass" + std::to_string(r.pass) +
            "_corrected_ns=" + std::to_string(r.corrected_ps / 1000);
    std::printf("calibrate-expr sitting disagree shape=\"%s\" K=%u %s spread=%.1f%% slower_pass=%u entered_pass=%u "
                "entered_ns=%llu\n",
                d.shape.c_str(), d.chunks, rs.c_str(), d.spread * 100, d.slower_pass, d.entered_pass,
                (unsigned long long)(d.entered_ps / 1000));
  }
  std::fflush(stdout);
}

}  // namespace palladion::render::exprnodes
