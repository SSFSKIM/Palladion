// pld-exprnodes-refit <artifact directory | artifact>...: the CPU refit of engine.expr_surface's calibration sitting
// (Check.CalibrateStampFree) from its artifacts (calibrate_fit.h; N3's calibrate_io.h), on N3's exact solver. No device:
// each artifact's one spec is rebuilt through calibration_spec for the artifact's run, class and recorded D and refitted
// (refit_calibration, refused by name where the rebuilt spec is not the recorded one), and the fit printed as the
// sitting prints it. A directory stands for the six artifacts in it. The only path by which a Calibrated row reaches
// cost.cpp. Eligibility is N3's: the reader refuses a point that claims eligibility without hardware, no validation and
// timestamps, and calibrate_cost refuses an ineligible point or one of another class by name, so a validated, trace or
// non-apple_tile sitting never refits Calibrated.
// Exit 0 when every fit ran (a fit the solver refuses is a result, printed), 1 when a rebuilt spec is not the recorded
// one, 2 when an artifact does not read (or a directory lacks one of the six), 3 when the sitting was refused after its
// measurement (a REFUSED beside the artifacts, check.sh's GPU-quiet guard, or an artifact's version-2 `refused` line):
// nothing of it is fitted, 4 when the sitting's between-pass verdict (N3's judge_sitting, once over every point of the
// artifacts given, pooled: the sitting is the run, and each fit takes it as CalibrationSpec::sitting) refuses it.
// Artifacts of more than one run id are refused (2): one sitting a refit. 6 when a fix-up or flags fit's fixed term is
// accepted by none of its determining points (fixed_determination: none at 80% fixed share or more): it is not
// accepted as Calibrated from the sitting. The evaluate fits are reported alike and never gate.
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include "calibrate_fit.h"

int main(int argc, char** argv) {
  using namespace palladion::render::exprnodes;
  namespace check = palladion::graph::check;
  if (argc < 2) {
    std::fprintf(stderr, "usage: pld-exprnodes-refit <artifact directory | calibrate-expr-<fit>.txt>...\n");
    return 2;
  }
  for (int i = 1; i < argc; ++i)
    if (const auto why = calibration_sitting_refused(argv[i])) {
      std::printf("calibrate-expr refit %s refused: %s\n", argv[i], why->c_str());
      std::fprintf(stderr, "pld-exprnodes-refit: %s: the sitting is refused, nothing fitted: %s\n", argv[i], why->c_str());
      return 3;
    }
  std::vector<std::string> paths;
  for (int i = 1; i < argc; ++i) {
    const std::filesystem::path a = argv[i];
    if (!std::filesystem::is_directory(a)) {
      paths.push_back(a.string());
      continue;
    }
    for (const check::NamedSpec& n : calibration_specs("", std::nullopt)) {
      const std::filesystem::path f = a / calibration_artifact_file(n.name);
      if (!std::filesystem::exists(f)) {
        std::fprintf(stderr, "pld-exprnodes-refit: %s: no %s\n", a.c_str(), f.filename().c_str());
        return 2;
      }
      paths.push_back(f.string());
    }
  }
  int rc = 0;
  bool unaccepted = false;
  // First every artifact read and its spec rebuilt, with its fit's B (which the between-pass stage does not change);
  // then the sitting's verdict once, pooled; then each fit with that verdict (CalibrationSpec::sitting).
  struct Fit {
    check::CalibrationArtifact art;
    std::string path, name;
    check::CalibrationSpec rebuilt;
    std::uint64_t b_ns = 0;
  };
  std::vector<Fit> fits;
  for (const std::string& path : paths) {
    std::string error;
    const std::optional<check::CalibrationArtifact> art = check::read_calibration_artifact(path, &error);
    if (!art) {
      std::fprintf(stderr, "pld-exprnodes-refit: %s: %s\n", path.c_str(), error.c_str());
      return 2;
    }
    if (art->specs.size() != 1) {
      std::fprintf(stderr, "pld-exprnodes-refit: %s: %zu specs, not one\n", path.c_str(), art->specs.size());
      return 2;
    }
    if (art->refused) {  // version 2's `refused` line: a run the guard voided after it measured
      std::printf("calibrate-expr refit %s refused: %s\n", path.c_str(), check::calibration_refused_line(*art->refused).c_str());
      std::fprintf(stderr, "pld-exprnodes-refit: %s: the run is refused, nothing fitted\n", path.c_str());
      return 3;
    }
    if (!fits.empty() && art->run_id != fits.front().art.run_id) {
      std::fprintf(stderr, "pld-exprnodes-refit: %s: run %s beside run %s: one sitting a refit (its verdict is pooled)\n",
                   path.c_str(), art->run_id.c_str(), fits.front().art.run_id.c_str());
      return 2;
    }
    for (const std::string& n : art->notes) std::printf("calibrate-expr refit %s note: %s\n", path.c_str(), n.c_str());
    const std::string& name = art->specs.front().name;
    bool known = false;
    check::CalibrationSpec rebuilt;
    for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel})
      for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags})
        if (calibration_fit_name(ev, p) == name) known = true, rebuilt = calibration_spec(ev, p, art->run_id, art->device_class, art->specs.front().spec.dispatches).spec;
    std::printf("calibrate-expr refit %s run=%s class=%s points=%zu\n", path.c_str(), art->run_id.c_str(),
                art->device_class ? palladion::gpu::className(*art->device_class) : "na", art->points.size());
    if (!known) {
      std::fprintf(stderr, "pld-exprnodes-refit: %s: no fit of engine.expr_surface is named %s\n", path.c_str(), name.c_str());
      rc = 1;
      continue;
    }
    const std::uint64_t b_ns = check::refit_calibration(*art, name, rebuilt).bracket_ns;
    fits.push_back({*art, path, name, rebuilt, b_ns});
  }
  // The sitting's between-pass verdict, once over every point the sitting measured (all its artifacts, pooled; N3's
  // judge_sitting): each point paired across passes by shape, K, granularity and recorded dispatches, its corrected
  // medians as its fit subtracts (min(its empty median, its fit's B) a bracket).
  using Key = std::tuple<std::string, std::uint32_t, check::RunGranularity, std::vector<std::uint32_t>>;
  std::map<Key, std::size_t> at;
  std::vector<check::PassPoint> pooled;
  for (const Fit& f : fits)
    for (const check::SweepPoint& p : f.art.points) {
      if (!p.median_ps || !p.empty_median_ps) continue;
      const Key k{p.shape, p.chunks, p.granularity, p.chunk_dispatches};
      const auto [it, fresh] = at.try_emplace(k, pooled.size());
      if (fresh) pooled.push_back({p.shape, p.chunks, p.granularity, {}});
      const std::int64_t sub = std::int64_t(std::min<std::uint64_t>(*p.empty_median_ps, f.b_ns * 1000)) * p.brackets;
      pooled[it->second].readings.push_back({p.pass, *p.median_ps, std::int64_t(*p.median_ps) - sub});
    }
  const check::SittingVerdict v = check::judge_sitting(pooled);
  {
    std::vector<check::SweepPoint> all;
    for (const Fit& f : fits) all.insert(all.end(), f.art.points.begin(), f.art.points.end());
    std::printf("%s\n", largest_single_line(largest_single_dispatch(all)).c_str());
  }
  print_sitting_verdict(fits.empty() ? std::string("none") : fits.front().art.run_id, fits.size(), v);
  for (Fit& f : fits) {
    f.rebuilt.sitting = v;
    const check::CostCalibration c = check::refit_calibration(f.art, f.name, f.rebuilt);
    print_calibration_fit(f.name, f.art.points.size(), c);
    if (c.refusal.rfind("refit refused: ", 0) == 0) rc = 1;
    const FixedDetermination d = fixed_determination(f.name, f.art.points, c);
    for (const std::string& l : d.lines) std::printf("%s\n", l.c_str());
    // The evaluate rows stay off any Calibrated list (their terms carry the wake, cost.cpp): reported, not gated.
    const bool evaluate = f.name.substr(f.name.rfind('.') + 1) == "evaluate";
    if (!d.accepted && !evaluate) unaccepted = true;
  }
  if (v.refused()) rc = rc ? rc : 4;
  // A fix-up or flags fixed term no determining point's share accepts is not accepted from the sitting
  // (fixed_determination): exit 6.
  if (unaccepted) rc = rc ? rc : 6;
  return rc;
}
