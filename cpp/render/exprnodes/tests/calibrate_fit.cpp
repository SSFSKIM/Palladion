// engine.expr_surface's six calibration fits apart from any device (calibrate_fit.h).
#include "calibrate_fit.h"

#include <algorithm>
#include <cstdio>
#include <map>
#include <set>
#include <tuple>
#include <filesystem>
#include <fstream>
#include <iterator>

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

check::NamedSpec calibration_spec(Evaluator ev, Pass p, const std::string& run_id, std::optional<gpu::DeviceClass> cls,
                                  std::optional<std::uint32_t> dispatches) {
  check::NamedSpec n;
  n.name = calibration_fit_name(ev, p);
  n.spec.terms = calibration_terms(p);
  n.spec.dispatches = dispatches ? *dispatches : kDispatches[int(p)];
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
    row += (row.empty() ? "" : " ") + t.name + "_fs=" + std::to_string(t.envelope_fs) + (t.fitted ? "" : "(unfitted)") +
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

FixedDetermination fixed_determination(const std::string& name, std::span<const check::SweepPoint> points,
                                       const check::CostCalibration& c) {
  FixedDetermination out;
  const auto line = [&](const std::string& l) { out.lines.push_back(l); };
  std::size_t fixed = c.fit.size();
  for (std::size_t i = 0; i < c.fit.size(); ++i)
    if (c.fit[i].name == "fixed") fixed = i;
  if (c.refused || fixed == c.fit.size() || !c.fit[fixed].fitted) {
    line("calibrate-expr fixed " + name + " determined by nothing: the term was not fitted (" +
         (c.refusal.empty() ? std::string("unfitted") : c.refusal) + ")");
    out.accepted = c.provenance != graph::Cost::Provenance::Calibrated;
    return out;
  }
  // Each point once, at its larger pass's target (as N3's fit enters it).
  struct Entered {
    const check::SweepPoint* p = nullptr;
    long double target = 0;
  };
  std::map<std::pair<std::string, std::uint32_t>, Entered> entered;
  for (const check::SweepPoint& q : points) {
    if (!q.median_ps || !q.empty_median_ps) continue;
    const long double sub = (long double)std::min<std::uint64_t>(*q.empty_median_ps, c.bracket_ns * 1000) * q.brackets;
    const long double t = std::max<long double>((long double)*q.median_ps - sub, 0);
    Entered& e = entered[{q.shape, q.chunks}];
    if (!e.p || t > e.target) e = {&q, t};
  }
  const auto value = [&](const check::SweepPoint& q, const std::vector<std::uint64_t>* single, bool stage1) {
    long double row = 0, fixed_part = 0;
    for (std::size_t i = 0; i < c.fit.size(); ++i) {
      const check::TermFit& t = c.fit[i];
      const double ps = stage1 && t.raised_from_ps ? *t.raised_from_ps : t.fitted_ps;
      std::uint64_t col = 0;
      for (std::size_t k = 0; k < q.columns.size(); ++k)
        if (q.columns[k].first == t.name) col = single && k < single->size() ? (*single)[k] : q.columns[k].second;
      row += (long double)ps * col;
      if (i == fixed) fixed_part = (long double)ps * col;
    }
    return std::pair{row, fixed_part};
  };
  const auto units_of = [](const check::SweepPoint& q) -> std::uint64_t {
    for (const auto& [n, v] : q.columns)
      if (n == "unit") return q.chunks ? v / q.chunks : v;
    return 0;
  };
  const auto grid_of = [](const std::string& shape) {
    // "<ev>.<design>.<surface>.<u>x<v>[-rows].<pass>": the token before the pass.
    const auto last = shape.rfind('.');
    const auto prev = last == std::string::npos ? std::string::npos : shape.rfind('.', last - 1);
    return prev == std::string::npos ? shape : shape.substr(prev + 1, last - prev - 1);
  };
  const bool raised = c.fit[fixed].raised_from_ps.has_value();
  for (const auto& [key, e] : entered) {
    const check::SweepPoint& q = *e.p;
    const char* how = nullptr;
    long double row = 0, fixed_part = 0;
    if (auto [r1, f1] = value(q, nullptr, true); r1 <= e.target * (1 + check::kTightWithin)) how = "stage 1 tight", row = r1, fixed_part = f1;
    if (!how && raised && q.chunks == 1 && !q.chunk_columns.empty())
      if (auto [r2, f2] = value(q, &q.chunk_columns[0], false); r2 <= e.target * (1 + check::kTightWithin))
        how = "single check tight", row = r2, fixed_part = f2;
    if (!how) continue;
    const std::uint64_t units = units_of(q);
    const double share = row > 0 ? double(fixed_part / row) : 0.0;
    const bool accepting = share >= kFixedShareToAccept;
    ++out.determining, out.accepting += accepting;
    out.points.push_back({q.shape, q.chunks, double(e.target), share, std::string(how) == "single check tight"});
    out.best_share = std::max(out.best_share, share);
    char b[240];
    std::snprintf(b, sizeof b, " K=%u (sweep pass %u) grid=%s units_a_chunk=%llu %s: target %.0f ns, estimate %.0f ns, fixed share %.1f%%",
                  q.chunks, q.pass, grid_of(q.shape).c_str(), (unsigned long long)units, how, double(e.target / 1000),
                  double(row / 1000), 100 * share);
    std::string l = "calibrate-expr fixed " + name + " determined by " + q.shape + b;
    if (accepting) {
      std::snprintf(b, sizeof b, " accepting (non-fixed part %.0f ns)", double((row - fixed_part) / 1000));
      l += b;
    }
    line(l);
  }
  if (c.provenance == graph::Cost::Provenance::Calibrated && out.accepting == 0) {
    out.accepted = false;
    char b[64];
    std::snprintf(b, sizeof b, "%.1f%%", 100 * out.best_share);
    line("calibrate-expr unaccepted " + name + " term=fixed: no determining point's fixed share reaches " +
         std::to_string(int(kFixedShareToAccept * 100)) + "% (best " + b + " over " + std::to_string(out.determining) +
         " points): not accepted as Calibrated from this sitting");
  }
  char b[64], fx[64];
  std::snprintf(b, sizeof b, "%.1f%%", 100 * out.best_share);
  std::snprintf(fx, sizeof fx, "%.0f", c.fit[fixed].fitted_ps / 1000);
  line("calibrate-expr fixed " + name + " summary determining=" + std::to_string(out.determining) +
       " accepting=" + std::to_string(out.accepting) + " best_share=" + b + " fixed_fitted_ns=" + fx +
       " raised=" + (raised ? "yes" : "no") + " accepted=" + (out.accepted ? "yes" : "no"));
  return out;
}

std::vector<SittingFit> refit_sitting(const std::vector<std::string>& paths, std::string* error, bool before_verdict) {
  std::vector<SittingFit> fits;
  std::vector<check::CalibrationSpec> specs;
  std::vector<std::uint64_t> bs;
  for (const std::string& path : paths) {
    std::string e;
    std::optional<check::CalibrationArtifact> art = check::read_calibration_artifact(path, &e);
    if (!art) return *error = path + ": " + e, std::vector<SittingFit>{};
    if (art->specs.size() != 1) return *error = path + ": not one spec", std::vector<SittingFit>{};
    if (art->refused) return *error = path + ": the run is refused", std::vector<SittingFit>{};
    if (!fits.empty() && art->run_id != fits.front().art.run_id) return *error = path + ": another run", std::vector<SittingFit>{};
    SittingFit f;
    f.name = art->specs.front().name;
    bool known = false;
    check::CalibrationSpec rebuilt;
    for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel})
      for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags})
        if (calibration_fit_name(ev, p) == f.name)
          known = true, f.ev = ev, f.pass = p, rebuilt = calibration_spec(ev, p, art->run_id, art->device_class, art->specs.front().spec.dispatches).spec;
    if (!known) return *error = path + ": no fit is named " + f.name, std::vector<SittingFit>{};
    bs.push_back(check::refit_calibration(*art, f.name, rebuilt).bracket_ns);
    f.art = std::move(*art);
    specs.push_back(rebuilt);
    fits.push_back(std::move(f));
  }
  using Key = std::tuple<std::string, std::uint32_t, check::RunGranularity, std::vector<std::uint32_t>>;
  std::map<Key, std::size_t> at;
  std::vector<check::PassPoint> pooled;
  for (std::size_t i = 0; i < fits.size(); ++i)
    for (const check::SweepPoint& p : fits[i].art.points) {
      if (!p.median_ps || !p.empty_median_ps) continue;
      const Key k{p.shape, p.chunks, p.granularity, p.chunk_dispatches};
      const auto [it, fresh] = at.try_emplace(k, pooled.size());
      if (fresh) pooled.push_back({p.shape, p.chunks, p.granularity, {}});
      const std::int64_t sub = std::int64_t(std::min<std::uint64_t>(*p.empty_median_ps, bs[i] * 1000)) * p.brackets;
      pooled[it->second].readings.push_back({p.pass, *p.median_ps, std::int64_t(*p.median_ps) - sub});
    }
  const check::SittingVerdict v = check::judge_sitting(pooled);
  for (std::size_t i = 0; i < fits.size(); ++i) {
    specs[i].sitting = v;
    fits[i].c = before_verdict ? check::calibrate_cost(fits[i].art.points, specs[i])
                               : check::refit_calibration(fits[i].art, fits[i].name, specs[i]);
  }
  return fits;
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

std::optional<LargestSingle> largest_single_dispatch(std::span<const check::SweepPoint> points) {
  std::optional<LargestSingle> out;
  std::size_t singles = 0;
  for (const check::SweepPoint& p : points) {
    if (p.chunks != 1 || p.chunk_dispatches != std::vector<std::uint32_t>{1} || !p.median_ps || p.samples_ns.empty())
      continue;
    ++singles;
    if (out && *p.median_ps <= out->median_ps) continue;
    out = LargestSingle{p.shape, p.pass, *p.median_ps, *std::max_element(p.samples_ns.begin(), p.samples_ns.end()), 0};
  }
  if (out) out->singles = singles;
  return out;
}

std::string largest_single_line(const std::optional<LargestSingle>& l) {
  if (!l) return "calibrate-expr largest-single-dispatch point=none singles=0 (reported, never refused)";
  char line[512];
  std::snprintf(line, sizeof line,
                "calibrate-expr largest-single-dispatch point=\"%s\" K=1 pass=%u median_ns=%.1f max_ns=%llu singles=%zu "
                "(reported, never refused)",
                l->shape.c_str(), l->pass, double(l->median_ps) / 1000, (unsigned long long)l->max_ns, l->singles);
  return line;
}

std::vector<std::string> calibration_artifact_paths(const std::string& dir) {
  std::vector<std::string> out;
  for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel})
    for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags})
      out.push_back((std::filesystem::path(dir) / calibration_artifact_file(calibration_fit_name(ev, p))).string());
  return out;
}

const char* calibration_state_phrase(check::CalibrationState s) {
  switch (s) {
    case check::CalibrationState::Calibrated: return "calibrated";
    case check::CalibrationState::ChainOwed: return "fitted, chain verdict owed";
    case check::CalibrationState::Pending: return "sweep verdict pending";
    case check::CalibrationState::Refused: return "refused";
    case check::CalibrationState::Legacy: return "legacy record, no verdict";
    case check::CalibrationState::Unreadable: return "unreadable";
  }
  return "unreadable";
}

SittingStatus sitting_status(const std::vector<std::string>& paths) {
  SittingStatus out;
  // Least first: the sitting is no further along than its least gating artifact.
  constexpr check::CalibrationState order[] = {check::CalibrationState::Unreadable, check::CalibrationState::Refused,
                                               check::CalibrationState::Pending, check::CalibrationState::Legacy,
                                               check::CalibrationState::ChainOwed, check::CalibrationState::Calibrated};
  const auto rank = [&](check::CalibrationState s) {
    for (std::size_t i = 0; i < std::size(order); ++i)
      if (order[i] == s) return i;
    return std::size_t(0);
  };
  std::size_t least = std::size(order) - 1;
  for (const std::string& path : paths) {
    const check::CalibrationStatus st = check::calibration_status(path);
    out.lines.push_back("calibrate-expr status " + std::filesystem::path(path).filename().string() + " " + st.line() +
                        " state=\"" + calibration_state_phrase(st.state) + "\"");
    least = std::min(least, rank(st.state));
  }
  out.state = paths.empty() ? check::CalibrationState::Unreadable : order[least];
  // The whole sitting: one artifact of each of the six fits, one run id.
  std::map<std::string, std::size_t> seen;
  std::set<std::string> runs;
  std::string unread, foreign;
  for (const std::string& path : paths) {
    std::string e;
    const auto art = check::read_calibration_artifact(path, &e);
    if (!art || art->specs.size() != 1) {
      unread += (unread.empty() ? "" : ",") + std::filesystem::path(path).filename().string();
      continue;
    }
    ++seen[art->specs.front().name];
    runs.insert(art->run_id);
  }
  std::string missing, twice;
  for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel})
    for (Pass p : {Pass::Evaluate, Pass::Fixup, Pass::Flags}) {
      const std::string n = calibration_fit_name(ev, p);
      const auto it = seen.find(n);
      const std::size_t c = it == seen.end() ? 0 : it->second;
      if (c == 0) missing += (missing.empty() ? "" : ",") + n;
      if (c > 1) twice += (twice.empty() ? "" : ",") + n + "x" + std::to_string(c);
      if (it != seen.end()) seen.erase(it);
    }
  for (const auto& [n, c] : seen) foreign += (foreign.empty() ? "" : ",") + n;
  const auto why = [&](const char* what, const std::string& v) {
    if (!v.empty()) out.incomplete += (out.incomplete.empty() ? "" : "; ") + std::string(what) + " " + v;
  };
  why("missing", missing);
  why("twice", twice);
  why("not a fit of engine.expr_surface:", foreign);
  why("not read:", unread);
  if (runs.size() > 1) {
    std::string r;
    for (const std::string& x : runs) r += (r.empty() ? "" : ",") + x;
    why("runs", r);
  }
  out.lines.push_back(std::string("calibrate-expr status sitting state=\"") + out.phrase() + "\" exit=" +
                      std::to_string(out.exit()) +
                      (out.exit() == int(check::CalibrationState::Calibrated) ? "" : ": no row of it is Calibrated") +
                      (out.incomplete.empty() ? "" : " (not the whole sitting: " + out.incomplete + ")"));
  return out;
}

const char* SittingStatus::phrase() const {
  return exit() == kIncompleteSittingExit ? "incomplete sitting" : calibration_state_phrase(state);
}

}  // namespace palladion::render::exprnodes
