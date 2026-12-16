// pld-overlay2d-refit [--with-commands] <artifact>...: the CPU refit of the overlay's calibration sitting
// (pld-overlay2d-sweep's Overlay2dSweep.Timed) from its artifacts (graph/check/calibrate_io.h). No device. A sitting is
// one run id. The boundary cut's sitting writes an artifact a row (simple and complex: n4-2d-sweep-points-simple.txt,
// -complex.txt), an earlier sitting the fused row's; which row an artifact holds is read from its specs (row_of_specs).
// Every artifact named must record the same run and class; artifacts of one row must record the same specs, and their
// points are pooled. It refuses by name any point that is not an unvalidated hardware measurement on apple_tile (on top
// of the reader's and calibrate_cost's own refusals, so a Calibrated row can never come from another device), rebuilds
// each row's specs through overlay_calibration_specs for the run, class and row, refits each over its row's points
// through refit_calibration (refused by name where the rebuilt spec is not the recorded one), and prints each fit as the
// sitting does (calibrate_fit.h), with a Calibrated row's initializer for the coordinator's read. The sitting is judged
// between passes once, over every point pair of the run across every artifact (judge_sitting: its pairing, (a) too many
// disagreeing, (b) skewed to one pass, (c) a long disagreeing point), before any fit; each fit takes that verdict
// (CalibrationSpec::sitting) for the pairing, (a) and (b), and judges (c) on its own points. The verdict is printed
// first and last. It writes no file: cost.cpp's rows are committed only from this output.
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
// other specs, the fused row beside a list row), and 7 when the sitting's passes disagree past its bounds (no row comes
// from it). A fused sitting of the two-dispatch form (its specs declare 2, as 130048's) refits under the Separate form's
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

// The sitting's points as judge_sitting reads them: one a (shape, K, granularity, recorded dispatches), each pass's
// reading once across the artifacts, its corrected median less its own empty median a bracket (B is each fit's, chosen
// after; the verdict's pairing, (a), (b) and (c) read the medians as measured, and each fit prints the figure a
// disagreeing point entered it at under its own B). A pass of a point recorded twice with other figures is no one
// sitting's: `why` says so.
std::vector<check::PassPoint> sitting_pairs(const std::vector<check::SweepPoint>& points, std::string* why) {
  using Key = std::tuple<std::string, std::uint32_t, check::RunGranularity, std::vector<std::uint32_t>>;
  std::map<Key, std::size_t> index;
  std::vector<check::PassPoint> out;
  for (const check::SweepPoint& p : points) {
    const auto [it, fresh] = index.try_emplace(Key{p.shape, p.chunks, p.granularity, p.chunk_dispatches}, out.size());
    if (fresh) out.push_back({p.shape, p.chunks, p.granularity, {}});
    const __int128 subtracted = __int128(*p.empty_median_ps) * __int128(p.brackets);
    const __int128 corrected = std::clamp<__int128>(__int128(*p.median_ps) - subtracted, INT64_MIN, INT64_MAX);
    std::vector<check::PassDisagreement::Reading>& rs = out[it->second].readings;
    const auto same = std::find_if(rs.begin(), rs.end(), [&](const auto& r) { return r.pass == p.pass; });
    if (same == rs.end()) {
      rs.push_back({p.pass, *p.median_ps, std::int64_t(corrected)});
    } else if (same->median_ps != *p.median_ps) {
      *why = p.shape + " K=" + std::to_string(p.chunks) + " pass " + std::to_string(p.pass) + " is recorded twice, at " +
             std::to_string(same->median_ps) + " ps and " + std::to_string(*p.median_ps) + " ps";
      return {};
    }
  }
  return out;
}

std::string json_or_null(const std::optional<std::string>& s) { return s ? "\"" + *s + "\"" : std::string("null"); }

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
  const std::vector<check::PassPoint> pairs = sitting_pairs(all_points, &why);
  if (!why.empty()) {
    std::printf("refit refused: the artifacts are not one sitting's: %s\n", why.c_str());
    return 2;
  }
  const check::SittingVerdict v = check::judge_sitting(pairs);
  std::printf("{\"refit\": \"sitting\", \"run_id\": \"%s\", \"artifacts\": %d, \"points\": %zu, \"disagreeing\": %zu, "
              "\"pairing\": %s, \"a\": %s, \"b\": %s, \"c\": %s, \"refused\": %s}\n",
              a.run_id.c_str(), argc - first, v.points, v.disagreeing.size(), json_or_null(v.pairing).c_str(),
              json_or_null(v.a).c_str(), json_or_null(v.b).c_str(), json_or_null(v.c).c_str(), v.refused() ? "true" : "false");
  int rc = 0;
  std::map<Row, check::CostCalibration> row_fits;  // each row's "row" fit, for the bracket line
  for (const auto& [row, art] : rows) {
    // A list row's fits print under its name ("simple.row"); the fused row's as before ("row").
    const std::string prefix = row == Row::Fused ? "" : std::string(row_name(row)) + ".";
    for (const check::NamedSpec& n : overlay_calibration_specs(a.run_id, *a.device_class, form, row)) {
      check::CalibrationSpec spec = n.spec;
      spec.sitting = v;
      check::CostCalibration c = check::refit_calibration(art, n.name, spec);
      if (n.name == "row") row_fits[row] = c;
      hold_to_status(c, standing);  // Calibrated only where every artifact of the sitting reads Calibrated
      print_overlay_fit("refit", prefix + n.name, c);
      if (c.refusal.rfind("refit refused: ", 0) == 0) rc = 1;
    }
    if (row == Row::Fused) continue;
    // The commands line, and on request the with-commands fit whole (never Calibrated: a comparison).
    check::CalibrationSpec wc = overlay_calibration_spec(a.run_id, *a.device_class, with_commands_terms(row), form);
    wc.sitting = v;
    check::CostCalibration c = check::calibrate_cost(art.points, wc);
    hold_to_status(c, {check::CalibrationState::Refused, "the with-commands comparison, in no artifact's specs"});
    print_commands_line("refit", row_name(row), commands_count(row), c);
    if (with_commands) print_overlay_fit("refit", prefix + "with-commands", c);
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
  std::printf("refit sitting %s: its passes hold (%zu of %zu points disagree)\n", a.run_id.c_str(), v.disagreeing.size(),
              v.points);
  std::printf("refit standing: %s (exit %d)\n", standing.line().c_str(), int(standing.state));
  return int(standing.state);
}
