// Job-only checks of the fitted filter against the actual lowering and the production chains.
#include "calibrate_filter.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <unistd.h>

#include "arms.h"

namespace palladion::graph::check {
namespace {

// Complete the numerical envelope for lowering. As in kinds.cpp, outside the sweep the provisional
// fallback is the Taps placeholder. The fixed column counts dispatches, the other ranges are per chunk.
Cost candidate_row(const CostCalibration& fit) {
  Cost row = fit.envelope;
  const Cost fallback = placeholder_cost();
  row.provisional = Cost::Terms{fallback.fixed, fallback.unit,
                                {{"taps", Cost::Fs::fs(kPlaceholderTexelPs * 1000)}, {"texels", {}}, {"depth", {}}}};
  for (const SweptRange& r : fit.swept) row.swept.push_back({r.name, r.min, r.max});
  for (const TermFit& t : fit.fit)
    if (t.name == "fixed") row.swept_run = Cost::RunRange{t.run_min, t.run_max};
  return row;
}

// Rebuild from the shape, independently of the fitted counts. Evaluate K equal chunks through the
// production cut even when the default dispatch bound would choose another K. No GPU submission.
std::string inspect_point(const Exec& ex, const SweepPoint& p, unsigned __int128& price) {
  std::uint32_t w = 0, h = 0, radius = 0;
  // growing marks participation in the intercept fit, not geometry (the K=128 endpoint is excluded).
  const bool grow = p.shape.starts_with("grow.");
  if (std::sscanf(p.shape.c_str(), grow ? "grow.%ux%u.r%u" : "split.%ux%u.r%u", &w, &h, &radius) != 3 ||
      !w || !h || !p.chunks || p.extent > UINT32_MAX || p.extent % p.chunks ||
      p.extent != std::uint64_t(h) * (grow ? p.chunks : 1))
    return "not a filter shape with K equal chunks";
  Run r = run_of({"tight", {{"g.run.filter", radius}}}, "tight." + p.shape, w, std::uint32_t(p.extent), {{"band_bytes", 0}});
  std::size_t cuts = 0;
  r.inspect_only = [&](const Instance& instance) {
    for (const Work& work : instance.works)
      if (work.implementation == "g.run.filter")
        for (const PassCut& cut : work.cuts) {
          ++cuts;
          price = p.chunks * cut.at_fs(p.extent / p.chunks);
        }
  };
  const Outcome o = execute(ex, r);
  if (!o.error.empty()) return o.error;
  return cuts == 1 ? "" : std::to_string(cuts) + " filter cuts, not one";
}

}  // namespace

FilterChecks check_filter_candidate(const Exec& base, const CostCalibration& candidate, std::span<const SweepPoint> points,
                                    std::span<const std::pair<std::uint32_t, std::uint32_t>> sizes,
                                    const KeepAwake* awake, const std::string& artifact_path,
                                    const CalibrationRegistration* declared) {
  FilterChecks out;
  std::string error;
  // A diagnostic without an output directory needs real, private evidence for the lifetime
  // of its measurement registry. Never publish or clear that sweep.
  struct Scratch {
    std::string path;
    ~Scratch() { if (!path.empty()) std::remove(path.c_str()); }
  } scratch;
  const auto cls = base.device->deviceClass();
  if (artifact_path.empty()) {
    auto path = (std::filesystem::temp_directory_path() / "calibration-diagnostic-XXXXXX").string();
    const int fd = ::mkstemp(path.data());
    if (fd < 0) {
      out.failures.emplace_back("could not create private calibration artifact");
      return out;
    }
    ::close(fd);
    scratch.path = path;
    if (!write_calibration_artifact(path, calibrate_filter_specs(candidate.run_id, cls), points, &error)) {
      out.failures.push_back(error);
      return out;
    }
  }
  CalibrationRegistration trial;
  if (declared) {
    // The separate job prices the exact registered terms, ranges and fallback checked before
    // measurement. Only this private copy is enabled for the envelope judgement.
    trial = *declared;
    trial.row.provenance = Cost::Provenance::Calibrated;
  } else {
    trial = {"g.run.filter", cls, candidate_row(candidate), candidate.run_id, {},
             calibration_row_digest(candidate.envelope), {}, {}};
    trial.range_digest = calibration_range_digest(trial.row);
  }
  trial.artifact_path = artifact_path.empty() ? scratch.path : artifact_path;
  const Exec ex = runs_exec(base, &error, std::nullopt, RunCosts::Taps, trial);
  if (!ex.pipelines) {
    out.failures.push_back("production-chain pipelines: " + error);
    return out;
  }
  RunJudgeOptions options;
  options.calibrated_bracket_ns = candidate.bracket_ns;
  for (int pass = 0; pass < 2; ++pass)
    for (const auto [w, h] : sizes)
      for (const RunChain& ch : run_chains()) {
        const std::string name = "production-chain " + ch.name + " " + std::to_string(w) + "x" + std::to_string(h) +
                                 " pass " + std::to_string(pass);
        ChainMeasurement timing{"g.run.filter", awake};
        const auto j = judge_chain(ex, ch, name, w, h, options, &timing);
        for (const auto& line : j.lines) std::printf("%s\n", line.c_str());
        const auto filters = std::count_if(ch.stages.begin(), ch.stages.end(), [](const RunStage& s) {
          return s.kind == "g.run.filter";
        });
        out.add(name, timing.implementation, filters, j);
      }
  for (const TightCharge& q : candidate.charges) {
    if (q.input >= points.size()) {
      out.failures.push_back("missing tight sweep input " + std::to_string(q.input));
      continue;
    }
    const SweepPoint& p = points[q.input];
    unsigned __int128 price = 0;
    const std::string why = inspect_point(ex, p, price);
    if (why.empty()) out.planned.emplace(q.input, price);
    else out.failures.push_back("tight " + p.shape + " K=" + std::to_string(p.chunks) + ": " + why);
  }
  return out;
}

}  // namespace palladion::graph::check
