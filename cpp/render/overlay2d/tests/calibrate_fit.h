// The overlay's fit as the sitting (pld-overlay2d-sweep's Overlay2dSweep.Timed) and its CPU refit (pld-overlay2d-refit)
// both print it: the fit's own lines, then one summary line with B, its source and the over-charge it leaves a bracket,
// the tiny shapes' and the pooled empty medians, each intercept (its standard error and whether it qualified), each
// term (with what the single check raised it from, and its ranges), each term's swept range (the row is Calibrated
// inside them alone), the points the row meets tightly, the single check's form per pass and the slack. A Calibrated "row" fit also prints the row as cost.cpp's apple_tile initializer and B as
// kOverlay2dBracketNs, for the coordinator's read; nothing here writes a file.
#pragma once
#include <cstdio>
#include <string>

#include "palladion/graph/check/calibrate.h"
#include "palladion/graph/check/calibrate_io.h"
#include "palladion/render/overlay2d/cost.h"

namespace palladion::render::overlay2d::test {

/// What a fit holds from its artifact's checked standing (N3's typed verdicts, calibrate_io.h's calibration_status): a
/// row is Calibrated only where its artifact reads CalibrationState::Calibrated (graph-calibrate-refit --status 0).
/// ChainOwed (6) reads "fitted, chain verdict owed": the over-charge verdict passed, the chain's is still to come.
inline constexpr char kChainOwed[] = "fitted, chain verdict owed";
inline std::string overlay_status_reason(const graph::check::CalibrationStatus& s) {
  return s.state == graph::check::CalibrationState::ChainOwed ? kChainOwed : s.reason;
}
/// Withholds `fit`'s Calibrated claim (N3's withhold_calibration) unless its artifact reads Calibrated; the reason is
/// added once (refit_calibration has already withheld a v3 artifact's fit with the artifact's own reason).
inline void hold_to_status(graph::check::CostCalibration& fit, const graph::check::CalibrationStatus& s) {
  if (s.state == graph::check::CalibrationState::Calibrated) return;
  const std::string why = overlay_status_reason(s);
  if (fit.provenance == graph::Cost::Provenance::Calibrated || fit.refusal.find(why) == std::string::npos)
    graph::check::withhold_calibration(fit, why);
}

inline const char* single_form_name(graph::check::SingleForm f) {
  using F = graph::check::SingleForm;
  return f == F::OneDispatchRun ? "one_dispatch_run" : f == F::WholeChunkBound ? "whole_chunk_bound" : "none";
}

/// `prefix` starts every line ("calibrate" at the sitting, "refit" at the refit).
inline void print_overlay_fit(const std::string& prefix, const std::string& fit, const graph::check::CostCalibration& c) {
  namespace check = graph::check;
  for (const std::string& l : c.lines) std::printf("%s fit=%s %s\n", prefix.c_str(), fit.c_str(), l.c_str());
  std::string intercepts;
  for (const check::BracketReading& b : c.intercepts)
    intercepts += (intercepts.empty() ? "" : ", ") +
                  ("{\"shape\": \"" + b.shape + "\", \"pass\": " + std::to_string(b.pass) + ", \"ks\": " +
                   std::to_string(b.ks) + ", \"intercept_ns\": " + std::to_string(b.intercept_ns) + ", \"se_ns\": " +
                   std::to_string(b.se_ns) + ", \"qualified\": " + (b.qualified ? "true" : "false") + ", \"why\": \"" +
                   b.why + "\"}");
  std::string terms;
  for (const check::TermFit& t : c.fit)
    terms += (terms.empty() ? "" : ", ") +
             ("{\"term\": \"" + t.name + "\", \"fitted_ps\": " + std::to_string(t.fitted_ps) + ", \"envelope_fs\": " +
              std::to_string(t.envelope_fs) + ", \"raised_from_ps\": " +
              (t.raised_from_ps ? std::to_string(*t.raised_from_ps) : std::string("null")) + ", \"fitted\": " +
              (t.fitted ? "true" : "false") + ", \"calibrated\": " + (t.calibrated ? "true" : "false") +
              ", \"rounding\": " + (t.rounding ? std::to_string(*t.rounding) : std::string("null")) +
              ", \"note\": \"" + t.note + "\", \"run\": [" + std::to_string(t.run_min) + ", " + std::to_string(t.run_max) +
              "], \"chunk\": [" + std::to_string(t.chunk_min) + ", " + std::to_string(t.chunk_max) + "]}");
  std::string swept;
  for (const check::SweptRange& r : c.swept)
    swept += (swept.empty() ? "" : ", ") +
             ("{\"term\": \"" + r.name + "\", \"per\": \"" + (r.per_dispatch ? "dispatch" : "chunk") + "\", \"min\": " +
              std::to_string(r.min) + ", \"max\": " + std::to_string(r.max) + "}");
  std::string tight;
  for (const std::string& t : c.tight) tight += (tight.empty() ? "\"" : ", \"") + t + "\"";
  std::string forms;
  for (const auto& [pass, f] : c.single_forms)
    forms += (forms.empty() ? "" : ", ") + ("\"" + std::to_string(pass) + "\": \"" + single_form_name(f) + "\"");
  std::printf("{\"%s\": \"fit\", \"fit\": \"%s\", \"run_id\": \"%s\", \"points\": %zu, \"provenance\": \"%s\", "
              "\"B_ns\": %llu, \"B_source\": \"%s\", \"overcharge_ns\": %llu, \"empty_median_ns\": %s, "
              "\"pooled_empty_median_ns\": %llu, \"intercepts\": [%s], \"terms\": [%s], \"swept\": [%s], \"tight\": [%s], "
              "\"single_forms\": {%s}, \"slack\": %.4f, \"refused\": %s, \"refusal\": \"%s\"}\n",
              prefix.c_str(), fit.c_str(), c.run_id.c_str(), c.points,
              c.provenance == graph::Cost::Provenance::Calibrated ? "calibrated" : "provisional",
              (unsigned long long)c.bracket_ns, c.bracket_source.c_str(), (unsigned long long)c.bracket_overcharge_ns,
              c.empty_median_ns ? std::to_string(*c.empty_median_ns).c_str() : "null",
              (unsigned long long)c.pooled_empty_median_ns, intercepts.c_str(), terms.c_str(), swept.c_str(), tight.c_str(),
              forms.c_str(), c.slack, c.refused ? "true" : "false", c.refusal.c_str());
  // A Calibrated row, or one fitted whose chain verdict is owed (not Calibrated, not offered: written as such).
  const bool owed = !c.refused && c.refusal.find(kChainOwed) != std::string::npos;
  if (fit == "row" && (c.provenance == graph::Cost::Provenance::Calibrated || owed)) {
    const graph::Cost& e = c.envelope;
    std::printf("%s row (for the coordinator's read; committed only from a refit%s): run %s, B %llu ns\n", prefix.c_str(),
                owed ? "; fitted, chain verdict owed: not Calibrated, not offered" : "", c.run_id.c_str(),
                (unsigned long long)c.bracket_ns);
    // The factory form, in femtoseconds as fitted (graph::Cost::Fs): no term rounded to a whole picosecond.
    std::printf("  static const graph::Cost apple{graph::Cost::Fs::fs(%lluull), graph::Cost::Fs::fs(%lluull), {",
                (unsigned long long)e.fixed.value(), (unsigned long long)e.unit.value());
    for (std::size_t i = 0; i < e.counts.size(); ++i)
      std::printf("%s{\"%s\", graph::Cost::Fs::fs(%lluull)}", i ? ", " : "", e.counts[i].name.c_str(),
                  (unsigned long long)e.counts[i].price.value());
    std::printf("}, %u, graph::Cost::Provenance::%s};%s\n", e.dispatches, owed ? "Provisional" : "Calibrated",
                owed ? "  // fitted, chain verdict owed" : "");
    std::printf("  inline constexpr std::optional<std::uint64_t> kOverlay2dBracketNs = %lluull;\n",
                (unsigned long long)c.bracket_ns);
  }
  std::fflush(stdout);
}

}  // namespace palladion::render::overlay2d::test
