// The overlay's fit as the sitting (pld-overlay2d-sweep's Overlay2dSweep.Timed) and its CPU refit (pld-overlay2d-refit)
// both print it: the fit's own lines, then one summary line with B, its source and the over-charge it leaves a bracket,
// the tiny shapes' and the pooled empty medians, each intercept (its standard error and whether it qualified), each
// term (with what the single check raised it from, and its ranges), each term's swept range (the row is Calibrated
// inside them alone), the points the row meets tightly, the single check's form per pass and the slack. A Calibrated "row" fit also prints the row as cost.cpp's apple_tile initializer and B as
// kOverlay2dBracketNs, for the coordinator's read; nothing here writes a file.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <tuple>
#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/graph/check/calibrate.h"
#include "palladion/graph/check/calibrate_io.h"
#include "palladion/graph/check/dispatch_timing.h"
#include "palladion/graph/check/keep_awake.h"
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

/// The sitting's preflight as its artifacts' notes carry it (the live sweep's `preflight_sample` lines, one for each
/// execution of the preflight's tight point, in order). `samples` are the executions whose hand-over, empty and work
/// brackets were all answered, which is exactly the set the live sweep hands judge_preflight. `lines` counts the records
/// (0: the notes hold no preflight). `error` names a malformed preflight (an execution recorded twice, an index past the
/// preflight's executions or missing, a field neither a whole number nor null), which no band may come of.
struct PreflightNotes {
  std::vector<graph::check::AwakeSample> samples;
  std::size_t lines = 0;
  std::string error;
};
inline PreflightNotes preflight_of(std::span<const std::string> notes) {
  PreflightNotes out;
  // A field's value: a whole number, or null (unanswered); anything else is malformed.
  const auto field = [&](const std::string& n, const char* key, bool& bad) -> std::optional<std::uint64_t> {
    const std::string k = std::string("\"") + key + "\": ";
    const std::size_t at = n.find(k);
    if (at == std::string::npos) return bad = true, std::nullopt;
    const char* v = n.c_str() + at + k.size();
    if (std::string_view(v).starts_with("null")) return std::nullopt;
    char* stop = nullptr;
    if (*v < '0' || *v > '9') return bad = true, std::nullopt;
    const std::uint64_t x = std::strtoull(v, &stop, 10);
    if (*stop != ',' && *stop != '}') return bad = true, std::nullopt;
    return x;
  };
  std::vector<bool> seen(graph::check::kPreflightExecutions, false);
  for (const std::string& n : notes) {
    if (n.find("\"calibrate\": \"preflight_sample\"") == std::string::npos) continue;
    ++out.lines;
    bool bad = false;
    const auto i = field(n, "sample", bad);
    const auto h = field(n, "handover_ns", bad), e = field(n, "empty_ns", bad), w = field(n, "work_ns", bad);
    if (bad || !i) out.error = "a malformed preflight record: " + n;
    else if (*i >= seen.size()) out.error = "a preflight execution past its " + std::to_string(seen.size()) + ": " + n;
    else if (seen[*i]) out.error = "preflight execution " + std::to_string(*i) + " recorded twice";
    if (!out.error.empty()) return out;
    seen[*i] = true;
    if (h && e && w) out.samples.push_back({*h, *e, *w});
  }
  return out;
}
/// The between-pass band's width, N3's rule unmodified (keep_awake.h judge_preflight, calibrate.h judge_sitting): the
/// measured work spread of the sitting's own preflight, max less min of its 50 executions' work brackets, which
/// judge_sitting caps at kAwakeBandNs. Nothing else widens it: no factor, floor or margin. 0, the relative bar alone,
/// where the preflight is not 50 answered executions (judge_preflight's sample-count). The live sweep and the refit
/// both take the width from here, the sweep from the samples it measured and the refit from the same samples in the
/// artifact's notes (preflight_of), so the two judge one sitting alike.
inline std::uint64_t preflight_band_ns(std::span<const graph::check::AwakeSample> samples) {
  return graph::check::judge_preflight(samples).work_spread_ns;
}

/// The sitting's between-pass verdict, pooled: judge_sitting over every point of the run across both list rows (the
/// live sweep's two point sets; the refit's artifacts), each (shape, K, granularity, recorded dispatches) once with
/// each pass's reading, its corrected median less its own empty median a bracket (the pairing, (a), (b) and (c) read
/// the medians as measured). The live sweep and the refit both call this one function, so the two never pool
/// differently; each row's fit takes the verdict (CalibrationSpec::sitting) for the pairing, (a) and (b), and judges
/// (c) on its own points. A point not measured (refused, or no medians) enters no pair: its fit refuses on it. Empty,
/// with `why` set, where a pass of a point is recorded twice with other figures (no one sitting's).
/// `band_ns` is preflight_band_ns of the sitting's preflight: a pair whose passes differ by more than 10% but by no
/// more than the band does not disagree.
inline std::optional<graph::check::SittingVerdict> pooled_sitting_verdict(std::span<const graph::check::SweepPoint> points,
                                                                          std::string* why, std::uint64_t band_ns = 0) {
  namespace check = graph::check;
  using Key = std::tuple<std::string, std::uint32_t, check::RunGranularity, std::vector<std::uint32_t>>;
  std::map<Key, std::size_t> index;
  std::vector<check::PassPoint> pairs;
  for (const check::SweepPoint& p : points) {
    if (!p.refusal.empty() || !p.median_ps || !p.empty_median_ps) continue;
    const auto [it, fresh] = index.try_emplace(Key{p.shape, p.chunks, p.granularity, p.chunk_dispatches}, pairs.size());
    if (fresh) pairs.push_back({p.shape, p.chunks, p.granularity, {}});
    const __int128 subtracted = __int128(*p.empty_median_ps) * __int128(p.brackets);
    const __int128 corrected = std::clamp<__int128>(__int128(*p.median_ps) - subtracted, INT64_MIN, INT64_MAX);
    std::vector<check::PassDisagreement::Reading>& rs = pairs[it->second].readings;
    const auto same = std::find_if(rs.begin(), rs.end(), [&](const auto& r) { return r.pass == p.pass; });
    if (same == rs.end()) {
      rs.push_back({p.pass, *p.median_ps, std::int64_t(corrected)});
    } else if (same->median_ps != *p.median_ps) {
      *why = p.shape + " K=" + std::to_string(p.chunks) + " pass " + std::to_string(p.pass) + " is recorded twice, at " +
             std::to_string(same->median_ps) + " ps and " + std::to_string(*p.median_ps) + " ps";
      return std::nullopt;
    }
  }
  return check::judge_sitting(pairs, band_ns);
}

inline std::string verdict_json_or_null(const std::optional<std::string>& s) {
  return s ? "\"" + *s + "\"" : std::string("null");
}
/// The pooled verdict's line (the refit's, as check.sh's logs have read it), printed by the refit and by the sitting
/// before its rows' verdicts.
inline void print_sitting_verdict(const std::string& prefix, const std::string& run_id, std::size_t artifacts,
                                  const graph::check::SittingVerdict& v) {
  std::printf("{\"%s\": \"sitting\", \"run_id\": \"%s\", \"artifacts\": %zu, \"points\": %zu, \"disagreeing\": %zu, "
              "\"pairing\": %s, \"a\": %s, \"b\": %s, \"c\": %s, \"refused\": %s, \"band_ns\": %llu}\n",
              prefix.c_str(), run_id.c_str(), artifacts, v.points, v.disagreeing.size(),
              verdict_json_or_null(v.pairing).c_str(), verdict_json_or_null(v.a).c_str(), verdict_json_or_null(v.b).c_str(),
              verdict_json_or_null(v.c).c_str(), v.refused() ? "true" : "false", (unsigned long long)v.preflight_spread_ns);
}

/// A row's publishable fit at the refit, judged before anything is printed (a boundary sitting is one standing: a row
/// that does not stand rejects the pair). `refit` is refit_calibration's result, `numerical` calibrate_cost's own over
/// the same points and spec (the fit before any standing withholds it).
enum class RowFitOutcome {
  Fitted,          // the numerical fit is Calibrated: it stands, Calibrated or withheld only by its standing (awaiting
                   // its chain verdict, pending)
  Failed,          // the refit refused it by name, or the solver refused it or gave no Calibrated fit
  DigestMismatch,  // a Calibrated numerical fit whose recomputed row digest is not the checked one
};
inline constexpr char kDigestDiffers[] = "refitted row digest differs from the checked row";  // refit_calibration's
inline RowFitOutcome row_fit_outcome(const graph::check::CostCalibration& refit,
                                     const graph::check::CostCalibration& numerical) {
  if (refit.refused || numerical.refused || numerical.provenance != graph::Cost::Provenance::Calibrated)
    return RowFitOutcome::Failed;
  if (refit.refusal.find(kDigestDiffers) != std::string::npos) return RowFitOutcome::DigestMismatch;
  return RowFitOutcome::Fitted;
}
inline const char* row_fit_outcome_name(RowFitOutcome o) {
  return o == RowFitOutcome::Fitted ? "fitted" : o == RowFitOutcome::Failed ? "failed" : "digest_mismatch";
}

inline const char* single_form_name(graph::check::SingleForm f) {
  using F = graph::check::SingleForm;
  return f == F::OneDispatchRun ? "one_dispatch_run" : f == F::WholeChunkBound ? "whole_chunk_bound" : "none";
}

/// `prefix` starts every line ("calibrate" at the sitting, "refit" at the refit).
/// `selected`: the fit is its row's publishable one (the verdict's); only a selected fit prints an initializer.
inline void print_overlay_fit(const std::string& prefix, const std::string& fit, const graph::check::CostCalibration& c,
                              bool selected = true) {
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
  // The rounding report (the coordinator's rule 16 (i)): each term's rounding factor, the rounded coefficient over the
  // fit times the headroom; a term rounded up by more than kRoundingFindingAbove is a finding for the coordinator
  // before the row is offered.
  for (const check::TermFit& t : c.fit)
    if (t.rounding)
      std::printf("{\"%s\": \"rounding\", \"fit\": \"%s\", \"term\": \"%s\", \"factor\": %.9f, \"finding\": %s}\n",
                  prefix.c_str(), fit.c_str(), t.name.c_str(), *t.rounding,
                  *t.rounding > 1 + check::kRoundingFindingAbove ? "true" : "false");
  // A Calibrated row, or one fitted whose chain verdict is owed (not Calibrated, not offered: written as such): the
  // fused row's "row", a list row's "simple.row" or "complex.row".
  const bool owed = !c.refused && c.refusal.find(kChainOwed) != std::string::npos;
  const bool publishable =
      selected && (fit == "row" || fit == "simple.row" || fit == "complex.row" || fit == "simple.fallback" ||
                   fit == "complex.fallback");
  const std::string var = fit == "simple.row" || fit == "simple.fallback"     ? "apple_simple"
                          : fit == "complex.row" || fit == "complex.fallback" ? "apple_complex"
                                                                              : "apple";
  if (publishable && (c.provenance == graph::Cost::Provenance::Calibrated || owed)) {
    const graph::Cost& e = c.envelope;
    std::printf("%s row (for the coordinator's read; committed only from a refit%s): run %s, B %llu ns\n", prefix.c_str(),
                owed ? "; fitted, chain verdict owed: not Calibrated, not offered" : "", c.run_id.c_str(),
                (unsigned long long)c.bracket_ns);
    // The factory form, in femtoseconds as fitted (graph::Cost::Fs): no term rounded to a whole picosecond.
    std::printf("  static const graph::Cost %s{graph::Cost::Fs::fs(%lluull), graph::Cost::Fs::fs(%lluull), {", var.c_str(),
                (unsigned long long)e.fixed.value(), (unsigned long long)e.unit.value());
    for (std::size_t i = 0; i < e.counts.size(); ++i)
      std::printf("%s{\"%s\", graph::Cost::Fs::fs(%lluull)}", i ? ", " : "", e.counts[i].name.c_str(),
                  (unsigned long long)e.counts[i].price.value());
    std::printf("}, %u, graph::Cost::Provenance::%s};%s\n", e.dispatches, owed ? "Provisional" : "Calibrated",
                owed ? "  // fitted, chain verdict owed" : "");
    std::printf("  inline constexpr std::optional<std::uint64_t> kOverlay2dBracketNs = %lluull;  // %s's B\n",
                (unsigned long long)c.bracket_ns, fit.c_str());
  }
  std::fflush(stdout);
}

/// A list row's commands line (the coordinator's ruling of 2026-12-16, which dropped the term from the published row):
/// the commands count's range over the row's points, a chunk and a run, and its price in `with_commands` (the row's
/// terms with the commands term beside them) with the depth terms present: zero is what the ruling stood on; a
/// non-zero price is a finding for the coordinator before the row is offered (on a class first fitted, the L4 next).
inline void print_commands_line(const std::string& prefix, const std::string& row, const std::string& count,
                                const graph::check::CostCalibration& with_commands) {
  const graph::check::TermFit* t = nullptr;
  for (const graph::check::TermFit& f : with_commands.fit)
    if (f.name == count) t = &f;
  if (!t) {
    std::printf("{\"%s\": \"commands\", \"row\": \"%s\", \"count\": \"%s\", \"error\": \"no commands term fitted: %s\"}\n",
                prefix.c_str(), row.c_str(), count.c_str(), with_commands.refusal.c_str());
    std::fflush(stdout);
    return;
  }
  std::printf("{\"%s\": \"commands\", \"row\": \"%s\", \"count\": \"%s\", \"swept_chunk\": [%.0f, %.0f], "
              "\"swept_run\": [%llu, %llu], \"fitted_ps\": %.6g, \"envelope_fs\": %llu, \"with_depth_terms\": true, "
              "\"zero_priced\": %s, \"finding\": %s, \"note\": \"%s\", \"dropped_from_the_row\": "
              "\"the coordinator's ruling of 2026-12-16\"}\n",
              prefix.c_str(), row.c_str(), count.c_str(), t->chunk_min, t->chunk_max, (unsigned long long)t->run_min,
              (unsigned long long)t->run_max, t->fitted_ps, (unsigned long long)t->envelope_fs,
              t->envelope_fs == 0 ? "true" : "false", t->envelope_fs == 0 ? "false" : "true", t->note.c_str());
  std::fflush(stdout);
}

/// The sitting's B pooled over both list rows by N3's rule (calibrate.h: B = min((i), every qualifying (ii)), floored at
/// 0; pooled by the same min, never an average), over both rows' points together: (i) the empty-bracket median of the
/// growing points of the fewest units a chunk across both rows, their samples together; (ii) every intercept either fit
/// read, qualifying where its standard error is under a quarter of the pooled (i). A lane-side diagnostic until N3's v4
/// takes a given B (whose B reads (i) alone, an intercept being B plus its template's run cost): each row is still
/// fitted against its own B.
struct PooledBracket {
  std::optional<std::uint64_t> empty_ns;  // (i), none where no growing point holds an empty sample
  std::string empty_shapes;               // the growing shapes (i) is read from, each with its row
  std::size_t empty_samples = 0;
  std::optional<std::uint64_t> pooled_ns;
  std::string source;
  std::string intercepts;  // every (ii) as a JSON array: row, shape, pass, ns, se, qualified against the pooled (i)
};
inline PooledBracket pooled_bracket(std::span<const graph::check::SweepPoint> simple,
                                    std::span<const graph::check::SweepPoint> complex,
                                    const graph::check::CostCalibration& simple_fit,
                                    const graph::check::CostCalibration& complex_fit) {
  PooledBracket out;
  const std::pair<const char*, std::span<const graph::check::SweepPoint>> rows[] = {{"simple", simple}, {"complex", complex}};
  std::uint64_t fewest = ~0ull;
  for (const auto& [_, pts] : rows)
    for (const graph::check::SweepPoint& p : pts)
      if (p.growing && p.chunk_units) fewest = std::min(fewest, p.chunk_units);
  std::vector<std::uint64_t> empty;
  std::set<std::string> shapes;
  for (const auto& [name, pts] : rows)
    for (const graph::check::SweepPoint& p : pts)
      if (p.growing && p.chunk_units == fewest && !p.empty_samples_ns.empty()) {
        empty.insert(empty.end(), p.empty_samples_ns.begin(), p.empty_samples_ns.end());
        shapes.insert(std::string(name) + ":" + p.shape);
      }
  for (const std::string& x : shapes) out.empty_shapes += (out.empty_shapes.empty() ? "" : ", ") + x;
  out.empty_samples = empty.size();
  if (empty.empty()) return out;
  out.empty_ns = (graph::check::median_of_ns(empty) + 500) / 1000;  // ps to ns
  const double i_ns = double(*out.empty_ns);
  std::int64_t b = std::int64_t(*out.empty_ns);
  out.source = "(i) the empty-bracket median";
  const std::pair<const char*, const graph::check::CostCalibration*> fits[] = {{"simple", &simple_fit},
                                                                               {"complex", &complex_fit}};
  for (const auto& [name, f] : fits)
    for (const graph::check::BracketReading& r : f->intercepts) {
      const bool qualified = r.se_ns >= 0 && r.se_ns < i_ns / 4;
      char item[384];
      std::snprintf(item, sizeof item, "{\"row\": \"%s\", \"shape\": \"%s\", \"pass\": %u, \"ns\": %.1f, \"se_ns\": %.2f, "
                    "\"qualified\": %s}", name, r.shape.c_str(), r.pass, r.intercept_ns, r.se_ns, qualified ? "true" : "false");
      out.intercepts += (out.intercepts.empty() ? "" : ", ") + std::string(item);
      if (qualified && std::llround(r.intercept_ns) < b)
        b = std::llround(r.intercept_ns),
        out.source = std::string("(ii) the intercept of ") + name + ":" + r.shape + " (sweep pass " + std::to_string(r.pass) + ")";
    }
  out.pooled_ns = std::uint64_t(std::max<std::int64_t>(0, b));
  return out;
}

/// The sitting's bracket line (the coordinator's interim, 2026-12-16): the empty-bracket reading (i) on its own, every
/// intercept (ii) by row and shape, the pooled B, and each row's own B against it; a row's B apart from the pooled B
/// by more than the preflight's empty-bracket spread (max less min of its empty brackets; none where no preflight ran)
/// is a printed finding, most likely the row's run cost showing through (ii).
inline void print_bracket_line(const std::string& prefix, std::span<const graph::check::SweepPoint> simple,
                               std::span<const graph::check::SweepPoint> complex,
                               const graph::check::CostCalibration& simple_fit,
                               const graph::check::CostCalibration& complex_fit,
                               std::optional<std::uint64_t> preflight_empty_spread_ns) {
  const PooledBracket p = pooled_bracket(simple, complex, simple_fit, complex_fit);
  const auto off = [&](std::uint64_t own) -> std::optional<std::uint64_t> {
    if (!p.pooled_ns) return std::nullopt;
    return own > *p.pooled_ns ? own - *p.pooled_ns : *p.pooled_ns - own;
  };
  const auto finding = [&](std::optional<std::uint64_t> d) {
    return d && preflight_empty_spread_ns && *d > *preflight_empty_spread_ns;
  };
  const auto num = [](std::optional<std::uint64_t> v) { return v ? std::to_string(*v) : std::string("null"); };
  const std::optional<std::uint64_t> ds = off(simple_fit.bracket_ns), dc = off(complex_fit.bracket_ns);
  const bool any = finding(ds) || finding(dc);
  std::printf("{\"%s\": \"bracket\", \"empty_bracket_ns\": %s, \"empty_bracket_samples\": %zu, "
              "\"empty_bracket_shapes\": \"%s\", \"intercepts\": [%s], \"pooled_B_ns\": %s, \"pooled_source\": \"%s\", "
              "\"simple_B_ns\": %llu, \"simple_off_pooled_ns\": %s, \"complex_B_ns\": %llu, \"complex_off_pooled_ns\": %s, "
              "\"preflight_empty_spread_ns\": %s, \"finding\": %s%s, \"fitted_against\": \"each row's own B (a given B "
              "lands with N3's v4)\"}\n",
              prefix.c_str(), num(p.empty_ns).c_str(), p.empty_samples, p.empty_shapes.c_str(), p.intercepts.c_str(),
              num(p.pooled_ns).c_str(), p.source.c_str(), (unsigned long long)simple_fit.bracket_ns, num(ds).c_str(),
              (unsigned long long)complex_fit.bracket_ns, num(dc).c_str(), num(preflight_empty_spread_ns).c_str(),
              any ? "true" : "false",
              any ? ", \"finding_reads\": \"a row's B apart from the pooled B past the empty-bracket spread: most likely "
                    "run cost showing through (ii)\"" : "");
  std::fflush(stdout);
}

}  // namespace palladion::render::overlay2d::test
