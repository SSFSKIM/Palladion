// The lowered plan's charge at a fit's tight points (the coordinator's over-charge check for the sitting, rule 16 (ii),
// 2026-12-16), a row at a time, printed for its read and judged in pld_overlay2d_test until N3 exports its generic row
// check, which this then calls (only N3's arithmetic is mirrored here: check_filter_charge's figures and bound). For each
// of a fit's tight charges (CostCalibration::charges), the fit's envelope is lowered as the row's candidate (its swept
// ranges, its swept run and production's row as its provisional figure, as N3's candidate_row completes the filter's;
// the boundary cut's other list takes a stand-in row), the point's frame is instantiated on the device (no submission)
// through the production lowering at the class's own dispatch bound (no dispatch_ns override: the bound production's
// rows are lowered at, 8 ms on apple_tile), and the chunks that lowering EMITS for the row's own template (the fused
// row's overlay2d.resolve, a list row's overlay2d.resolve.simple or .complex) are read: their count and extents must be
// the partition the point was measured at, or the mismatch is printed and refuses the verdict (the measurement does
// not stand for the lowering production makes); where they are, each emitted chunk is priced by the template's PassCut
// (PassCut::at_fs, exact in fs) at the dispatches the matching measured chunk recorded and at the declared dispatches
// beside it. Two checks a tight point, each refusing the verdict:
// (1) the plan's estimate over the point's target is within the headroom times the point's rounding times
//     (1 + kTightWithin), the three factors printed;
// (2) the emitted chunks' charge equals the fit's own (TightCharge::envelope_fs) exactly.
#pragma once
#include <algorithm>
#include <cstdio>
#include <span>
#include <string>
#include <vector>

#include "calibrate_plan.h"
#include "capture.h"
#include "frame_fixture.h"
#include "palladion/graph/check/calibrate.h"
#include "sweep_patterns.h"

namespace palladion::render::overlay2d::test {

/// `fit`'s envelope completed as a lowerable row: Calibrated with its swept ranges and run, production's row of `cls` (the
/// row's own: the fused one, or the list's) as its provisional figure (outside the ranges); as calibrate_cost made it
/// where the fit is not Calibrated.
inline graph::Cost candidate_row(const graph::check::CostCalibration& fit, gpu::DeviceClass cls, Row r = Row::Fused) {
  graph::Cost row = fit.envelope;
  if (row.provenance != graph::Cost::Provenance::Calibrated) return row;
  const std::optional<graph::Cost> production =
      r == Row::Fused ? declared_cost(cost_rows(), cls) : declared_list_cost(cost_rows(), cls, row_complex(r));
  if (production) row.provisional = graph::Cost::Terms{production->fixed, production->unit, production->counts};
  row.swept.clear();
  for (const graph::check::SweptRange& x : fit.swept) row.swept.push_back({x.name, x.min, x.max});
  for (const graph::check::TermFit& t : fit.fit)
    if (t.name == "fixed") row.swept_run = graph::Cost::RunRange{t.run_min, t.run_max};
  return row;
}

/// The rows a candidate is lowered under: production's for both classes, `r`'s replaced by the candidate, under the
/// form that row is a template of (the boundary cut for a list row). A list row's other list takes a STAND-IN row of a
/// femtosecond a group, which is not judged: production's would refuse a deep frame whose one group of the other list
/// its provisional figure prices past the bound.
inline Options candidate_options(const graph::Cost& candidate, Row r) {
  Options o;
  o.form = r == Row::Fused ? ResolveForm::Fused : ResolveForm::Boundary;
  graph::Cost other;
  other.unit = graph::Cost::Fs::fs(1);
  for (const CostRow& production : cost_rows()) {
    CostRow c = production;
    if (r == Row::Fused) c.cost = candidate;
    else (r == Row::Simple ? c.simple : c.complex) = candidate, (r == Row::Simple ? c.complex : c.simple) = other;
    o.costs.push_back(c);
  }
  return o;
}

inline std::string u128(unsigned __int128 v) {
  if (v == 0) return "0";
  std::string s;
  while (v) s.insert(s.begin(), char('0' + int(v % 10))), v /= 10;
  return s;
}

/// A partition's chunk extents, short: "K x n" where every chunk holds n units, else the list (at most 8, then "...").
inline std::string extents_text(const std::vector<std::uint64_t>& e) {
  if (e.empty()) return "no chunk";
  if (std::all_of(e.begin(), e.end(), [&](std::uint64_t x) { return x == e[0]; }))
    return std::to_string(e.size()) + " x " + std::to_string(e[0]);
  std::string s = std::to_string(e.size()) + " chunks [";
  for (std::size_t i = 0; i < e.size() && i < 8; ++i) s += (i ? ", " : "") + std::to_string(e[i]);
  return s + (e.size() > 8 ? ", ...]" : "]");
}

struct PlanCharge {
  std::size_t input = 0;  // the point's index in the row's points (TightCharge::input)
  std::string point;
  std::uint32_t chunks = 0;              // the point's measured K
  std::vector<std::uint64_t> measured;   // the measured chunks' extents (units), in order
  std::vector<std::uint64_t> emitted;    // the extents of the chunks the production lowering emits, in order
  unsigned __int128 row_fs = 0;          // the fit's own charge (TightCharge::envelope_fs)
  unsigned __int128 emitted_fs = 0;      // the emitted chunks at the declared dispatches (what the plan charges)
  unsigned __int128 at_recorded_fs = 0;  // the emitted chunks, each at its measured chunk's recorded dispatches (0
                                         // where the partitions differ)
  unsigned __int128 at_declared_fs = 0;  // the same at the declared dispatches (PassCut::at_fs as the plan charges it)
  std::uint64_t target_ps = 0;
  long double fitted_ps = 0, headroom = 0;
  std::string error;  // the frame did not lower, or the lowering emits another partition than the point measured
  bool partition_matches() const { return !emitted.empty() && emitted == measured; }
  /// Check (1)'s factors (N3's check_filter_charge): the plan's estimate over the target, the headroom factor
  /// (1 + headroom), the point's rounding (the fit's charge over the fitted figure times the headroom factor), and the
  /// bound they make with the tight band.
  long double ratio() const { return target_ps ? (long double)at_recorded_fs / (1000.L * target_ps) : 0; }
  long double headroom_factor() const { return 1 + headroom; }
  long double rounding() const {
    return fitted_ps > 0 ? (long double)row_fs / (1000 * fitted_ps * headroom_factor()) : 0;
  }
  long double bound() const { return headroom_factor() * rounding() * (1 + graph::check::kTightWithin); }
  /// Check (1), cross-multiplied as N3's (the band's edge inclusive, no floating-point tolerance): the estimate is
  /// within the bound; a zero-work point charges nothing.
  bool within_bound() const {
    if (!target_ps || fitted_ps <= 0) return at_recorded_fs == 0;
    return at_recorded_fs * fitted_ps <= row_fs * (target_ps * (1 + graph::check::kTightWithin));
  }
};

/// The plan's charge at each of `fit`'s tight points for `row`, the points as measured (`points`, the row's in the
/// sitting's order) and their frames from the plan (`plan`, matched through `sits` by the point's shape and chunks).
inline std::vector<PlanCharge> plan_charges(gpu::Device& dev, const graph::check::CostCalibration& fit,
                                            std::span<const graph::check::SweepPoint> points,
                                            const std::vector<CalPoint>& plan, const std::vector<SitPoint>& sits,
                                            Row r = Row::Fused) {
  std::vector<PlanCharge> out;
  if (fit.refused || fit.charges.empty()) return out;
  const auto reg = registry(candidate_options(candidate_row(fit, dev.deviceClass(), r), r), register_capture);
  std::string error;
  const auto warmed = graph::Pipelines::warm(*reg, dev, nullptr, &error);
  for (std::size_t c = 0; c < fit.charges.size(); ++c) {
    const graph::check::TightCharge& q = fit.charges[c];
    PlanCharge pc;
    pc.input = q.input;
    pc.row_fs = q.envelope_fs;
    pc.target_ps = q.target_ps;
    pc.fitted_ps = q.fitted_ps;
    pc.headroom = q.headroom;
    pc.point = c < fit.tight.size() ? fit.tight[c] : "";
    const auto done = [&](std::string why) {
      pc.error = std::move(why);
      out.push_back(pc);
    };
    if (!warmed) {
      done("the candidate's pipelines: " + error);
      continue;
    }
    if (q.input >= points.size()) {
      done("no sweep point " + std::to_string(q.input));
      continue;
    }
    const graph::check::SweepPoint& p = points[q.input];
    pc.chunks = p.chunks;
    const auto sit = std::find_if(sits.begin(), sits.end(), [&](const SitPoint& s) {
      return s.row == r && s.shape == p.shape && s.cpu.chunks == p.chunks;
    });
    if (sit == sits.end() || sit->plan >= plan.size()) {
      done("no plan point " + p.shape + " K" + std::to_string(p.chunks) + " of row " + row_name(r));
      continue;
    }
    std::size_t unit_at = 0;
    while (unit_at < p.columns.size() && p.columns[unit_at].first != "unit") ++unit_at;
    if (unit_at == p.columns.size() || p.chunk_columns.size() != p.chunks || p.chunk_dispatches.size() != p.chunks) {
      done("the point carries no unit column or not one column set and count a chunk");
      continue;
    }
    const CalPoint& pt = plan[sit->plan];
    for (std::uint32_t k = 0; k < p.chunks; ++k) pc.measured.push_back(p.chunk_columns[k][unit_at]);
    // Lowered as production lowers it: the class's own dispatch bound, no override (8 ms on apple_tile; the probes'
    // 25 ms stand-in would let the lowering emit fewer chunks than production does).
    FrameSetup f(dev, reg, point_frame(pt), [](const ir::Hash&) { return std::span<const std::uint8_t>{}; }, true,
                 graph::Answer::Keep, 1, pt.width, pt.height, {}, warmed, pt.wide_w);
    if (!f.error.empty()) {
      done(f.error);
      continue;
    }
    const graph::Instantiated in = graph::instantiate(f.ic);
    if (!in.instance) {
      done("not instantiated: " + in.error);
      continue;
    }
    // The chunks the lowering emits for the row's template, in program order, and the template's cut.
    const graph::PassCut* cut = nullptr;
    bool one_cut = true;
    for (const graph::Unit& u : in.instance->units)
      for (const graph::PassSite& site : u.passes) {
        if (site.kind != graph::PassSite::Kind::Work) continue;
        const graph::Work& w = in.instance->works[site.work];
        if (!w.fragment || site.tmpl >= w.fragment->passes.size() || w.fragment->passes[site.tmpl].name != row_pass(r))
          continue;
        const graph::PassCut* c = site.tmpl < w.cuts.size() ? &w.cuts[site.tmpl] : nullptr;
        one_cut &= c && (!cut || cut == c);
        cut = c;
        pc.emitted.push_back(site.chunk.end - site.chunk.begin);
      }
    if (!cut || !one_cut || !cut->estimated) {
      done(std::string(row_pass(r)) + ": the lowering emits no chunk of one estimated cut");
      continue;
    }
    for (const std::uint64_t units : pc.emitted) pc.emitted_fs += cut->at_fs(units);
    if (!pc.partition_matches()) {
      done("the lowering emits " + extents_text(pc.emitted) + " units of " + row_pass(r) + " (" + u128(pc.emitted_fs) +
           " fs), the point measured " + extents_text(pc.measured) +
           " (the lowered partition differs from the measured one)");
      continue;
    }
    for (std::uint32_t k = 0; k < p.chunks; ++k) {
      graph::PassCut at_recorded = *cut;
      at_recorded.dispatches = p.chunk_dispatches[k];
      pc.at_recorded_fs += at_recorded.at_fs(pc.emitted[k]);
      pc.at_declared_fs += cut->at_fs(pc.emitted[k]);
    }
    out.push_back(pc);
  }
  return out;
}

/// The sweep failure the charges make (empty: none): the first tight point whose lowered charge at its recorded
/// dispatches is not exactly the fit's own, or did not lower. At a tight point the fitted row is within kTightWithin of
/// its target, so with the plan's charge equal to the row's the over-charge is the headroom and the rounding alone;
/// a plan that charges otherwise is the finding (N3's "lowered plan differs from the fit in fs").
/// `tight` is the fit's tight-point count (CostCalibration::charges): a charge missing, or none at all, fails too.
inline std::string plan_charge_failure(const std::vector<PlanCharge>& charges, std::size_t tight) {
  if (tight == 0) return "no tight point charged: the fit holds none";
  if (charges.size() != tight)
    return "the plan charged " + std::to_string(charges.size()) + " of the fit's " + std::to_string(tight) +
           " tight points";
  for (const PlanCharge& c : charges) {
    if (!c.error.empty()) return "tight " + c.point + ": " + c.error;
    if (!c.within_bound())
      return "tight " + c.point + ": the plan's estimate over the target is above headroom x rounding x (1 + " +
             "kTightWithin) (above the overcharge bound)";
    if (c.at_recorded_fs != c.row_fs)
      return "tight " + c.point + ": the lowered plan charges " + u128(c.at_recorded_fs) + " fs, the fit " +
             u128(c.row_fs) + " fs (lowered plan differs from the fit in fs)";
  }
  return "";
}

/// Each charge's line (`prefix` "calibrate" at the sitting, `fit` the row's fit name): the figures of both checks, and
/// the charges for plan_charge_failure.
inline std::vector<PlanCharge> print_plan_charges(const std::string& prefix, const std::string& fit_name,
                                                  gpu::Device& dev, const graph::check::CostCalibration& fit,
                                                  std::span<const graph::check::SweepPoint> points,
                                                  const std::vector<CalPoint>& plan, const std::vector<SitPoint>& sits,
                                                  Row r = Row::Fused) {
  const std::vector<PlanCharge> charges = plan_charges(dev, fit, points, plan, sits, r);
  for (const PlanCharge& c : charges)
    std::printf("{\"%s\": \"plan_charge\", \"fit\": \"%s\", \"template\": \"%s\", \"point\": \"%s\", \"input\": %zu, "
                "\"chunks\": %u, \"measured\": \"%s\", \"emitted\": \"%s\", \"partition_matches\": %s, "
                "\"emitted_fs\": %s, \"target_ps\": %llu, \"fitted_ps\": %.6Lg, \"row_fs\": %s, \"plan_at_recorded_fs\": %s, "
                "\"plan_at_declared_fs\": %s, \"estimate_over_target\": %.9Lf, \"headroom_factor\": %.9Lf, "
                "\"rounding\": %.9Lf, \"tight_band\": %.9Lf, \"bound\": %.9Lf, \"within_bound\": %s, "
                "\"plan_equals_row\": %s, \"error\": \"%s\"}\n",
                prefix.c_str(), fit_name.c_str(), row_pass(r), c.point.c_str(), c.input, c.chunks,
                extents_text(c.measured).c_str(), extents_text(c.emitted).c_str(),
                c.partition_matches() ? "true" : "false", u128(c.emitted_fs).c_str(), (unsigned long long)c.target_ps, c.fitted_ps, u128(c.row_fs).c_str(), u128(c.at_recorded_fs).c_str(),
                u128(c.at_declared_fs).c_str(), c.ratio(), c.headroom_factor(), c.rounding(),
                1 + graph::check::kTightWithin, c.bound(), c.error.empty() && c.within_bound() ? "true" : "false",
                c.error.empty() && c.at_recorded_fs == c.row_fs ? "true" : "false", c.error.c_str());
  std::fflush(stdout);
  return charges;
}

}  // namespace palladion::render::overlay2d::test
