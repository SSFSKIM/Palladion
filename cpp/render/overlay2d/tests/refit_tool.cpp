// pld-overlay2d-refit [--with-commands] <artifact>...: the CPU refit of the overlay's calibration sitting
// (pld-overlay2d-sweep's Overlay2dSweep.Timed) from its artifacts (graph/check/calibrate_io.h). No device. A sitting is
// one run id. The boundary cut's sitting writes an artifact a row (simple and complex: n4-2d-sweep-points-simple.txt,
// -complex.txt), an earlier sitting the fused row's; which row an artifact holds is read from its specs (row_of_specs).
// Every artifact named must record the same run and class. A boundary sitting is exactly one simple and one complex
// artifact (a missing row, or a row named twice, is refused by name: exit 2); a fused sitting's artifacts must record
// the same specs, and their points are pooled. It refuses by name any point that is not an unvalidated hardware measurement on apple_tile (on top
// of the reader's and calibrate_cost's own refusals, so a Calibrated row can never come from another device), rebuilds
// each row's specs through overlay_calibration_specs for the run, class and row, refits each over its row's points
// through refit_calibration (refused by name where the rebuilt spec is not the recorded one), and prints each fit as the
// sitting does (calibrate_fit.h), with a Calibrated row's initializer for the coordinator's read. The sitting is judged
// between passes once, over every point pair of the run across every artifact (pooled_sitting_verdict, the one function
// the live sweep calls too; judge_sitting: its pairing, (a) too many
// disagreeing, (b) skewed to one pass, (c) a long disagreeing point), before any fit; each fit takes that verdict
// (CalibrationSpec::sitting) for the pairing, (a) and (b), and judges (c) on its own points. The verdict is printed
// first and last. Its band is the sitting's own (preflight_band_ns over the preflight samples its artifacts' notes
// carry, as the live sweep took it from the same samples); every artifact that carries them must carry the same ones. It writes no file: cost.cpp's rows are committed only from this output.
// Each list row's report also carries its commands line (the coordinator's ruling of 2026-12-16 that dropped the term):
// the commands range its points swept, a chunk and a run, and the commands price the with-commands fit gives with the
// depth terms present. --with-commands prints that fit whole (the ruling's request whenever a row is first fitted on
// another device class: a non-zero price there goes to the coordinator before that class's row is offered); it is in no
// artifact's specs and never Calibrated.
// Each artifact's checked standing (N3's typed verdicts, calibrate_io.h's calibration_status, as graph-calibrate-refit
// --status reads it) is printed first: a row is Calibrated only where every artifact of the sitting reads Calibrated;
// pending, refused, legacy (a v1 or v2 artifact, no verdict) and chain owed ("fitted, chain verdict owed") withhold it, the fit
// still run and printed as a record, and no Calibrated initializer is printed (for any row: one artifact of the sitting
// not Calibrated withholds both). The exit is the standing's, as --status's
// (the first artifact that does not read Calibrated): 0 only where every artifact reads Calibrated, the fits ran and the
// sitting holds (a fit the solver refuses is a result, printed); 3 refused (a typed refusal, a point that is not an
// unvalidated apple_tile hardware measurement, or a sitting check.sh's gpu-quiet refused after its timed run,
// calibrate_io.h's `refused when=after rule=R<n> found=...` line or a .refused sidecar: never fitted), 4 pending, 5
// legacy, 6 chain owed; before them, 1 when a rebuilt spec is not the recorded one, 2 when an artifact does not read or
// the artifacts are not one sitting's (another run or class, an artifact of no row's specs, one row's artifacts with
// other specs, the fused row beside a list row, a boundary row missing or twice), 7 when the sitting's passes disagree
// past its bounds (no row comes from it), and 8 when a boundary row's publishable fit fails (the solver's refusal or no
// Calibrated fit, or a recomputed digest that is not the checked one): both rows' fits are judged before anything
// publishable is printed, and a failing row rejects the pair, named, with no initializer of either row. A fused sitting of the two-dispatch form (its specs declare 2, as 130048's) refits under the Separate form's
// specs.
#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "calibrate_fit.h"
#include "calibrate_plan.h"
#include "palladion/gpu/device_class.h"

namespace {

using namespace palladion;
namespace check = graph::check;

}  // namespace

int main(int argc, char** argv) {
  using namespace palladion::render::overlay2d::test;
  using palladion::render::overlay2d::form_dispatches;
  using palladion::render::overlay2d::ResolveForm;
  int first = 1;
  const bool with_commands = argc > 1 && std::string(argv[1]) == "--with-commands";
  if (with_commands) ++first;
  if (argc <= first) {
    std::fprintf(stderr, "usage: pld-overlay2d-refit [--with-commands] <n4-2d-sweep-points*.txt>... (one run id's artifacts)\n");
    return 2;
  }
  // Per row, the first artifact of it with every artifact's points of that row; and the standing of the first artifact
  // (of any row) that does not read Calibrated, which holds every row (a sitting's rows are offered together or not).
  std::map<Row, check::CalibrationArtifact> rows;
  std::vector<check::SweepPoint> all_points;
  std::optional<check::CalibrationArtifact> run;  // the first artifact read: the run and class every other must share
  std::optional<PreflightNotes> preflight;  // the sitting's preflight, from the artifacts' notes
  check::CalibrationStatus standing{check::CalibrationState::Calibrated, ""};
  for (int i = first; i < argc; ++i) {
    const char* path = argv[i];
    const check::CalibrationStatus status = check::calibration_status(path);
    const std::string name = std::string(path).substr(std::string(path).rfind('/') + 1);
    std::printf("refit status: %s %s%s\n", name.c_str(), status.line().c_str(),
                status.state == check::CalibrationState::ChainOwed ? " (fitted, chain verdict owed)" : "");
    if (standing.state == check::CalibrationState::Calibrated && status.state != check::CalibrationState::Calibrated)
      standing = status;
    // An artifact a 48fd61a32-era check.sh refused after its timed run carries its refusal beside it, as
    // <artifact>.refused (format 1 has no refused line): refused alike.
    if (std::ifstream marked(std::string(path) + ".refused"); marked) {
      std::string line, why;
      while (std::getline(marked, line)) why += (why.empty() ? "" : "; ") + line;
      std::printf("refit refused: the sitting was refused (%s.refused: %s); no fit is run\n", path, why.c_str());
      return 3;
    }
    std::string error;
    std::optional<check::CalibrationArtifact> a = check::read_calibration_artifact(path, &error);
    if (!a) {
      std::fprintf(stderr, "pld-overlay2d-refit: %s: %s\n", path, error.c_str());
      return 2;
    }
    for (const std::string& n : a->notes) std::printf("refit note: %s\n", n.c_str());
    // The sitting's preflight, as this artifact's notes carry it: one sitting's artifacts carry one preflight, every
    // artifact the same records or none of them any.
    {
      PreflightNotes pf = preflight_of(a->notes);
      if (!pf.error.empty()) {
        std::fprintf(stderr, "pld-overlay2d-refit: %s: %s\n", path, pf.error.c_str());
        return 2;
      }
      const auto same = [](const check::AwakeSample& x, const check::AwakeSample& y) {
        return x.handover_ns == y.handover_ns && x.empty_ns == y.empty_ns && x.work_ns == y.work_ns;
      };
      if (preflight && (preflight->lines != pf.lines ||
                        !std::equal(preflight->samples.begin(), preflight->samples.end(), pf.samples.begin(),
                                    pf.samples.end(), same))) {
        std::fprintf(stderr, "pld-overlay2d-refit: %s carries %s preflight than %s: not one sitting's\n", path,
                     pf.lines ? (preflight->lines ? "another" : "a") : "no", argv[first]);
        return 2;
      }
      preflight = std::move(pf);
    }
    if (a->refused) {
      std::printf("refit refused: the sitting was refused %s it measured (gpu-quiet %s: %s); no fit is run\n",
                  a->refused->when.c_str(), a->refused->rule.c_str(), a->refused->found.c_str());
      return 3;
    }
    const std::optional<Row> row = row_of_specs(a->specs);
    std::string why;
    if (!row) why = "its specs are no row's (no \"row\" spec of the simple, complex or fused terms)";
    else if (run && a->run_id != run->run_id) why = "run " + a->run_id + ", not " + run->run_id;
    else if (run && a->device_class != run->device_class) why = "another device class";
    else if (!rows.empty() && (*row == Row::Fused) != rows.count(Row::Fused) > 0)
      why = "the fused row beside a list row (one sitting is of one form)";
    else if (*row != Row::Fused && rows.count(*row))
      why = "a second artifact of row " + std::string(row_name(*row)) +
            " (a boundary sitting is exactly one simple and one complex artifact)";
    else if (rows.count(*row)) {
      const check::CalibrationArtifact& same = rows.at(*row);
      if (a->specs.size() != same.specs.size()) why = "another set of specs for row " + std::string(row_name(*row));
      for (std::size_t s = 0; why.empty() && s < a->specs.size(); ++s)
        if (a->specs[s].name != same.specs[s].name ||
            !check::calibration_spec_mismatch(same.specs[s].spec, a->specs[s].spec).empty())
          why = "another spec " + a->specs[s].name + " for row " + row_name(*row);
    }
    if (!why.empty()) {
      std::fprintf(stderr, "pld-overlay2d-refit: %s is not the sitting's of %s: %s\n", path, argv[first], why.c_str());
      return 2;
    }
    if (!run) run = *a;
    all_points.insert(all_points.end(), a->points.begin(), a->points.end());
    auto [it, fresh] = rows.try_emplace(*row, *a);
    if (!fresh) it->second.points.insert(it->second.points.end(), a->points.begin(), a->points.end());
  }
  const check::CalibrationArtifact& a = *run;
  const bool boundary = !rows.count(Row::Fused);
  // A boundary sitting's rows are offered together or not at all: both artifacts, one run, or no fit.
  for (const Row r : {Row::Simple, Row::Complex})
    if (boundary && !rows.count(r)) {
      std::fprintf(stderr, "pld-overlay2d-refit: the boundary sitting %s has no artifact of row %s (it is exactly one "
                   "simple and one complex artifact of one run)\n", a.run_id.c_str(), row_name(r));
      return 2;
    }
  const ResolveForm form = boundary ? ResolveForm::Boundary
                           : !rows.at(Row::Fused).specs.empty() &&
                                   rows.at(Row::Fused).specs.front().spec.dispatches == form_dispatches(ResolveForm::Separate)
                               ? ResolveForm::Separate
                               : ResolveForm::Fused;
  std::string row_list;
  for (const auto& [r, _] : rows) row_list += (row_list.empty() ? "" : ",") + std::string(row_name(r));
  std::printf("refit run=%s class=%s artifacts=%d points=%zu rows=%s form=%s standing=%s\n", a.run_id.c_str(),
              a.device_class ? gpu::className(*a.device_class) : "na", argc - first, all_points.size(), row_list.c_str(),
              palladion::render::overlay2d::form_name(form), standing.line().c_str());
  std::size_t ineligible = 0;
  for (std::size_t i = 0; i < all_points.size(); ++i) {
    const check::SweepPoint& p = all_points[i];
    std::string why;
    if (p.device_class != gpu::DeviceClass::AppleTile)
      why = std::string("not apple_tile (") + (p.device_class ? gpu::className(*p.device_class) : "no class") + ")";
    else if (p.validated) why = "measured under validation";
    else if (p.executor != "hardware") why = "not a hardware executor (" + p.executor + ")";
    else if (!p.timestamps) why = "no timestamps";
    else if (!p.eligible) why = "not eligible as measured";
    if (why.empty()) continue;
    if (++ineligible <= 8)
      std::printf("refit refused: point %zu (%s, K %u, pass %u): %s\n", i, p.shape.c_str(), p.chunks, p.pass, why.c_str());
  }
  if (ineligible) {
    std::printf("refit refused: %zu of %zu points are not unvalidated apple_tile hardware measurements; no fit is run\n",
                ineligible, all_points.size());
    return 3;
  }
  if (a.device_class != gpu::DeviceClass::AppleTile) {
    std::printf("refit refused: the artifact's class is not apple_tile\n");
    return 3;
  }
  // The sitting's verdict, once over every pair of the run across every artifact: it, not any one fit's points, says
  // whether a row may come of it; each fit takes it.
  std::string why;
  const std::uint64_t band = preflight ? preflight_band_ns(preflight->samples) : 0;
  std::printf("refit band: %llu ns from %zu answered preflight samples (preflight_band_ns: their work spread; judge_sitting "
              "caps it at %llu ns; 0 is the relative bar alone)\n",
              (unsigned long long)band, preflight ? preflight->samples.size() : std::size_t(0),
              (unsigned long long)check::kAwakeBandNs);
  const std::optional<check::SittingVerdict> pooled = pooled_sitting_verdict(all_points, &why, band);
  if (!pooled) {
    std::printf("refit refused: the artifacts are not one sitting's: %s\n", why.c_str());
    return 2;
  }
  const check::SittingVerdict& v = *pooled;
  print_sitting_verdict("refit", a.run_id, std::size_t(argc - first), v);
  // Every fit first, printed only once each row's publishable fit is judged: a boundary sitting is one standing, so a
  // row whose fit fails (the solver's refusal, a refit refused by name, or a recomputed digest that is not the checked
  // one) rejects the pair, and no initializer of the other row is printed beside it.
  int rc = 0;
  struct Fit {
    Row row;
    std::string name;
    check::CostCalibration c;
    bool selected = false;  // the row's publishable fit: the only one that prints an initializer
  };
  std::vector<Fit> fits;
  std::map<Row, check::CostCalibration> row_fits;  // each row's "row" fit, for the bracket line
  std::map<Row, check::CostCalibration> with_commands_fits;
  std::string rejected;  // the pair's rejection, naming each failing row ("" where both rows' fits stand)
  for (const auto& [row, art] : rows) {
    // Every spec, refitted, "fallback" only where the artifact records it (one written before the fallback records "row"
    // and "no-depth" alone; any other spec it lacks is refused by name, as before);
    // the fit to validate is the one the artifact's verdict names (art.row_name: the sitting chose it by
    // publishable_fit, and the refit checks that choice rather than choosing again), and by publishable_fit only where
    // the artifact names none. The others are held as comparisons.
    std::vector<check::NamedSpec> specs;
    for (check::NamedSpec& n : overlay_calibration_specs(a.run_id, *a.device_class, form, row))
      if (n.name != kFallbackFit ||
          std::ranges::any_of(art.specs, [&](const check::NamedSpec& r) { return r.name == n.name; }))
        specs.push_back(std::move(n));
    std::map<std::string, check::CostCalibration> refits;
    std::map<std::string, RowFitOutcome> outcomes;
    for (const check::NamedSpec& n : specs) {
      check::CalibrationSpec spec = n.spec;
      spec.sitting = v;
      check::CostCalibration c = check::refit_calibration(art, n.name, spec);
      if (c.refusal.rfind("refit refused: ", 0) == 0) rc = 1;
      if (n.name == "row" || n.name == kFallbackFit) outcomes[n.name] = row_fit_outcome(c, check::calibrate_cost(art.points, spec));
      refits[n.name] = std::move(c);
    }
    // A fit the sitting did not check never stands in for the one it did: a named fit that is not fitted (a "fallback"
    // whose digest differs) rejects the pair.
    const std::string chosen = outcomes.count(art.row_name)
                                   ? art.row_name
                                   : publishable_fit(specs, [&](const std::string& n) {
                                       return outcomes.at(n) == RowFitOutcome::Fitted;
                                     });
    const RowFitOutcome o = outcomes.at(chosen);
    const check::CostCalibration& pc = refits.at(chosen);
    row_fits[row] = pc;
    std::printf("{\"refit\": \"row_outcome\", \"row\": \"%s\", \"fit\": \"%s\", \"outcome\": \"%s\"}\n",
                row_name(row), chosen.c_str(), row_fit_outcome_name(o));
    if (boundary && o != RowFitOutcome::Fitted)
      rejected += (rejected.empty() ? "" : "; ") + std::string("row ") + row_name(row) + " " + row_fit_outcome_name(o) +
                  (pc.refusal.empty() ? "" : " (" + pc.refusal + ")");
    for (const check::NamedSpec& n : specs) {
      check::CostCalibration c = std::move(refits.at(n.name));
      if (n.name != chosen && (n.name == "row" || n.name == kFallbackFit))
        hold_to_status(c, {check::CalibrationState::Refused,
                           "not the publishable fit (" + chosen + " is, by the ruling's preference)"});
      fits.push_back({row, n.name, std::move(c), n.name == chosen});
    }
    if (row == Row::Fused) continue;
    // The commands line, and on request the with-commands fit whole (never Calibrated: a comparison).
    check::CalibrationSpec wc = overlay_calibration_spec(a.run_id, *a.device_class, with_commands_terms(row), form);
    wc.sitting = v;
    check::CostCalibration c = check::calibrate_cost(art.points, wc);
    hold_to_status(c, {check::CalibrationState::Refused, "the with-commands comparison, in no artifact's specs"});
    with_commands_fits[row] = std::move(c);
  }
  for (Fit& f : fits) {
    hold_to_status(f.c, standing);  // Calibrated only where every artifact of the sitting reads Calibrated
    if (!rejected.empty()) hold_to_status(f.c, {check::CalibrationState::Refused, "the pair is rejected: " + rejected});
    // A list row's fits print under its name ("simple.row"); the fused row's as before ("row").
    print_overlay_fit("refit", (f.row == Row::Fused ? "" : std::string(row_name(f.row)) + ".") + f.name, f.c, f.selected);
  }
  for (const auto& [row, c] : with_commands_fits) {
    print_commands_line("refit", row_name(row), commands_count(row), c);
    if (with_commands) print_overlay_fit("refit", std::string(row_name(row)) + ".with-commands", c);
  }
  // The bracket line (each row's own B, the pooled B, their difference against the preflight's empty-bracket spread),
  // as the sitting prints it, the spread read from the preflight's sample notes.
  if (rows.count(Row::Simple) && rows.count(Row::Complex)) {
    std::optional<std::uint64_t> lo, hi;
    for (const std::string& n : rows.at(Row::Simple).notes) {
      if (n.find("\"calibrate\": \"preflight_sample\"") == std::string::npos) continue;
      const std::size_t at = n.find("\"empty_ns\": ");
      if (at == std::string::npos) continue;
      const char* v = n.c_str() + at + 12;
      if (*v < '0' || *v > '9') continue;  // null: unanswered
      const std::uint64_t x = std::strtoull(v, nullptr, 10);
      lo = std::min(lo.value_or(x), x), hi = std::max(hi.value_or(x), x);
    }
    print_bracket_line("refit", rows.at(Row::Simple).points, rows.at(Row::Complex).points, row_fits[Row::Simple],
                       row_fits[Row::Complex], lo ? std::optional<std::uint64_t>(*hi - *lo) : std::nullopt);
  }
  if (rc) return rc;
  if (v.refused()) {
    std::printf("refit refused: the sitting %s: its passes disagree past its bounds (%zu of %zu points): %s; no row comes "
                "of it\n",
                a.run_id.c_str(), v.disagreeing.size(), v.points, v.refusal().c_str());
    return 7;
  }
  if (!rejected.empty()) {
    std::printf("refit refused: the boundary pair of %s is rejected: %s; neither row comes of it\n", a.run_id.c_str(),
                rejected.c_str());
    return 8;
  }
  std::printf("refit sitting %s: its passes hold (%zu of %zu points disagree)\n", a.run_id.c_str(), v.disagreeing.size(),
              v.points);
  std::printf("refit standing: %s (exit %d)\n", standing.line().c_str(), int(standing.state));
  return int(standing.state);
}
