// The lowered plan's charge at a fit's tight points (the coordinator's over-charge check for the sitting, rule 16 (ii),
// 2026-12-16; form C as ruled 2026-12-17), a row at a time, printed for its read and judged in pld_overlay2d_test until
// N3 exports its generic row check (only N3's arithmetic is mirrored here: check_filter_charge's figures and bound).
// For each of a fit's tight charges (CostCalibration::charges), the point's frame is lowered through the graph's
// lowering (instantiated on the device, no submission) on the sweep's own path: its fixture rows and dispatch_ns = the
// point's chunk_groups (the only tuning that cuts; calibrate_plan.h's sweep_cost prices a group at 1 ns, so the bound
// forces chunks of exactly that many groups, as the sitting's rig lowered the point). The chunks it emits for the row's
// own template (the fused row's overlay2d.resolve, a list row's overlay2d.resolve.simple or .complex) must be the
// partition the point was measured at: a count or extent that differs is printed and refuses the verdict (the head's
// lowering no longer reproduces what was measured). The emitted chunks are priced by the candidate row's PassCut for
// that frame (the fit's envelope completed as N3's candidate_row completes the filter's, the boundary cut's other list
// taking a stand-in row; its PassCut read from the frame lowered under it, whose coefficients and ranges no bound moves)
// at the dispatches the matching measured chunk recorded and at the declared dispatches beside it (PassCut::at_fs, exact
// in fs). Two checks a tight point, each refusing the verdict:
// (1) the plan's estimate over the point's target is within the headroom times the point's rounding times
//     (1 + kTightWithin), the three factors printed;
// (2) the emitted chunks' charge equals the fit's own (TightCharge::envelope_fs) exactly.
// What each half of the pair checks (the coordinator's acceptance of form C, 2026-12-17): this check, that the real
// lowering path, under the sweep's fixture rows, emits the measured partition and that the candidate's PassCut prices
// those chunks exactly in fs; the production-rows probe's swept-range read (sweep_gpu_test.cpp's
// Overlay2dJudge.ProductionRowsLowerEveryFrameUnderEachForm), the rows' own cut decisions on real frames (the corpus,
// W-math and the identity frames) against the plan's swept ranges.
// Beside them, never judged: the partition production itself emits for the frame under the candidate row at the
// class's own dispatch bound (no override: 8 ms on apple_tile), and for each of its chunks whether every term's charged
// count is within the row's swept range; the chunks outside are totalled per row on a line of their own (a non-zero
// total goes to the coordinator, with the row, before the row is offered).
#pragma once
#include <algorithm>
#include <cstdio>
#include <map>
#include <optional>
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
/// row's own: the fused one, or the list's) as its provisional figure (outside the ranges), over the fit's own counts
/// (the planner refuses a provisional count the Cost does not count, and one it leaves out): each at production's price,
/// zero where production prices none (a fallback's seven terms beside production's eight); as calibrate_cost made it
/// where the fit is not Calibrated.
inline graph::Cost candidate_row(const graph::check::CostCalibration& fit, gpu::DeviceClass cls, Row r = Row::Fused) {
  graph::Cost row = fit.envelope;
  if (row.provenance != graph::Cost::Provenance::Calibrated) return row;
  const std::optional<graph::Cost> production =
      r == Row::Fused ? declared_cost(cost_rows(), cls) : declared_list_cost(cost_rows(), cls, row_complex(r));
  if (production) {
    std::vector<graph::Cost::CountPrice> counts;
    for (const graph::Cost::CountPrice& c : row.counts) {
      graph::Cost::CountPrice p{c.name, {}};
      for (const graph::Cost::CountPrice& q : production->counts)
        if (q.name == c.name) p.price = q.price;
      counts.push_back(p);
    }
    row.provisional = graph::Cost::Terms{production->fixed, production->unit, std::move(counts)};
  }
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

/// The loosest dispatch bound apple_tile holds (25 ms): the bound a frame is lowered at only to read the candidate's
/// cut where production's own bound refuses it.
inline constexpr std::uint64_t kLoosestNs = 25'000'000;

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
  std::vector<std::uint64_t> emitted;    // the extents of the chunks the sweep's lowering of the frame emits, in order
  unsigned __int128 row_fs = 0;          // the fit's own charge (TightCharge::envelope_fs)
  unsigned __int128 emitted_fs = 0;      // the emitted chunks at the declared dispatches (what the plan charges)
  unsigned __int128 at_recorded_fs = 0;  // the emitted chunks, each at its measured chunk's recorded dispatches (0
                                         // where the partitions differ)
  unsigned __int128 at_declared_fs = 0;  // the same at the declared dispatches (PassCut::at_fs as the plan charges it)
  std::uint64_t target_ps = 0;
  long double fitted_ps = 0, headroom = 0;
  std::string error;  // the frame did not lower, or the lowering emits another partition than the point measured
  bool partition_matches() const { return !emitted.empty() && emitted == measured; }
  /// The diagnostic (never judged): what production emits for the frame under the candidate row at the class's own
  /// bound, or why it does not lower it; of those chunks, how many have a term outside the row's swept range, and per
  /// term (by name) how many chunks it is outside in.
  std::vector<std::uint64_t> production;
  std::string production_error;
  std::size_t production_outside = 0;
  std::map<std::string, std::size_t> outside_by_term;
  /// Check (1)'s factors (N3's check_filter_charge): the plan's estimate over the target, the headroom factor
  /// (1 + headroom), the point's rounding (the fit's charge over the fitted figure times the headroom factor), and the
  /// bound they make with the tight band.
  long double ratio() const { return target_ps ? (long double)at_recorded_fs / (1000.L * target_ps) : 0; }
  long double headroom_factor() const { return 1 + headroom; }
  long double rounding() const {
    return fitted_ps > 0 ? (long double)row_fs / (1000 * fitted_ps * headroom_factor()) : 0;
  }
  long double bound() const { return headroom_factor() * rounding() * (1 + graph::check::kTightWithin); }
  /// Check (1), cross-multiplied as N3's (the band's edge inclusive): the estimate is within the bound; a zero-work
  /// point charges nothing. The band itself is not a binary number, and a long double is 64 bits on Apple's ARM, so the
  /// edge is met only with an allowance for rounding, 1e-12, far below any difference the band is there to judge.
  bool within_bound() const {
    if (!target_ps || fitted_ps <= 0) return at_recorded_fs == 0;
    return at_recorded_fs * fitted_ps <= row_fs * (target_ps * (1 + graph::check::kTightWithin)) * (1 + 1e-12L);
  }
};

/// The sweep's fixture rows on both classes (calibrate_plan.h's sweep_cost per row), under `form`: the boundary cut is
/// the sitting's; the fused form and the separate arm are the pair's.
inline Options sweep_costs(ResolveForm form = ResolveForm::Boundary) {
  Options o;
  o.form = form;
  for (gpu::DeviceClass c : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
    o.costs.push_back({c, sweep_cost(Row::Fused), sweep_cost(Row::Simple), sweep_cost(Row::Complex)});
  return o;
}

/// A plan point's frame: every lowering of it, under any rows and bound, reads one FrameData, so its strips (nearly all
/// of a lowering's time, and the same under any of them) are built once, as a frame held in the loop builds them.
struct PointFrame {
  std::shared_ptr<const scene::FrameDescription> d;
  std::shared_ptr<const FrameData> data;
  explicit PointFrame(const CalPoint& pt) : d(point_frame(pt)), data(FrameData::make(*d, pt.wide_w)) {}
};

/// A frame lowered for one template: the extents of the chunks emitted for it, in program order, and its cut.
struct Lowered {
  std::string error;
  std::vector<std::uint64_t> extents;
  std::optional<graph::PassCut> cut;
};
inline Lowered lower_for(gpu::Device& dev, const std::shared_ptr<const graph::RegistrySnapshot>& reg,
                         const std::shared_ptr<const graph::Pipelines>& warmed, const CalPoint& pt,
                         const PointFrame& frame, std::vector<std::pair<std::string, std::uint64_t>> tuning,
                         const char* pass) {
  Lowered l;
  FrameSetup f(dev, reg, frame.d, [](const ir::Hash&) { return std::span<const std::uint8_t>{}; }, true,
               graph::Answer::Keep, 1, pt.width, pt.height, std::move(tuning), warmed, pt.wide_w, frame.data);
  if (!f.error.empty()) return l.error = f.error, l;
  const graph::Instantiated in = graph::instantiate(f.ic);
  if (!in.instance) return l.error = "not instantiated: " + in.error, l;
  const graph::PassCut* cut = nullptr;
  bool one_cut = true;
  for (const graph::Unit& u : in.instance->units)
    for (const graph::PassSite& site : u.passes) {
      if (site.kind != graph::PassSite::Kind::Work) continue;
      const graph::Work& w = in.instance->works[site.work];
      if (!w.fragment || site.tmpl >= w.fragment->passes.size() || w.fragment->passes[site.tmpl].name != pass) continue;
      const graph::PassCut* c = site.tmpl < w.cuts.size() ? &w.cuts[site.tmpl] : nullptr;
      one_cut &= c && (!cut || cut == c);
      cut = c;
      l.extents.push_back(site.chunk.end - site.chunk.begin);
    }
  if (!cut || !one_cut || !cut->estimated) return l.error = std::string(pass) + ": no chunk of one estimated cut", l;
  l.cut = *cut;
  return l;
}

/// The names of a cut's swept terms, by PassCut::swept's index: 0 the fixed term, 1 the unit term, 2 + i the row's
/// counts in order (`row`'s, the Cost the cut was made from).
inline std::string swept_term_name(const graph::Cost& row, std::size_t i) {
  return i == 0 ? "fixed" : i == 1 ? "unit" : i - 2 < row.counts.size() ? row.counts[i - 2].name : "term " + std::to_string(i);
}

/// The terms of a chunk of `units` above the cut's swept range, by swept index: each term's charged count (a chunk's at
/// the declared dispatches; a per-dispatch count's, a dispatch) against its range's maximum.
inline std::vector<std::size_t> outside_swept(const graph::PassCut& cut, std::uint64_t units) {
  std::vector<std::size_t> out;
  const std::vector<std::uint64_t> chunk = cut.charged(units), one = cut.charged(units, 1);
  for (std::size_t i = 0; i < cut.swept.size() && i < chunk.size(); ++i) {
    if (!cut.swept[i].ranged) continue;
    const bool per_dispatch = i >= 2 && i - 2 < cut.terms.size() && cut.terms[i - 2].per_dispatch;
    if ((per_dispatch ? one[i] : chunk[i]) > cut.swept[i].max) out.push_back(i);
  }
  return out;
}

/// The plan's charge at each of a fit's tight points for `row`, the points as measured (`points`, the row's in the
/// sitting's order) and their frames from the plan (`plan`, matched through `sits` by the point's shape and chunks); a
/// result per fit of `fits`, which are charged together so that a frame tight in several is built once. A frame measured
/// in both passes is lowered once a fit (the sweep's own lowering once in all), and is freed before the next is built:
/// a row's frames held together take some 1.5 GB.
inline std::vector<std::vector<PlanCharge>> plan_charges(gpu::Device& dev,
                                                         std::span<const graph::check::CostCalibration> fits,
                                                         std::span<const graph::check::SweepPoint> points,
                                                         const std::vector<CalPoint>& plan,
                                                         const std::vector<SitPoint>& sits, Row r = Row::Fused) {
  struct Rows {
    graph::Cost cost;  // a candidate's own row (its terms' names)
    std::shared_ptr<const graph::RegistrySnapshot> reg;
    std::shared_ptr<const graph::Pipelines> warmed;
    std::string error;
    std::map<std::size_t, Lowered> at_bound, at_loosest;  // by plan index
    Rows(gpu::Device& dev, const Options& o, graph::Cost row = {}) : cost(std::move(row)), reg(registry(o, register_capture)) {
      warmed = graph::Pipelines::warm(*reg, dev, nullptr, &error);
    }
  };
  std::vector<std::vector<PlanCharge>> out(fits.size());
  std::vector<std::optional<Rows>> candidates(fits.size());
  std::size_t charges = 0;
  for (std::size_t f = 0; f < fits.size(); ++f) {
    if (fits[f].refused || fits[f].charges.empty()) continue;
    const graph::Cost row = candidate_row(fits[f], dev.deviceClass(), r);
    candidates[f].emplace(dev, candidate_options(row, r), row);
    charges = std::max(charges, fits[f].charges.size());
  }
  if (!charges) return out;
  Rows sweep(dev, sweep_costs(r == Row::Fused ? ResolveForm::Fused : ResolveForm::Boundary));
  for (std::size_t c = 0; c < charges; ++c) {
    std::map<std::size_t, PointFrame> frames;  // this charge's, by plan index: one, where the fits' tight points agree
    const auto lowered = [&](Rows& rows, std::map<std::size_t, Lowered>& done, std::size_t i,
                             std::vector<std::pair<std::string, std::uint64_t>> tuning) -> const Lowered& {
      const auto [at, fresh] = done.try_emplace(i);
      if (fresh)
        at->second = lower_for(dev, rows.reg, rows.warmed, plan[i], frames.try_emplace(i, plan[i]).first->second,
                               std::move(tuning), row_pass(r));
      return at->second;
    };
    for (std::size_t f = 0; f < fits.size(); ++f) {
      const graph::check::CostCalibration& fit = fits[f];
      if (!candidates[f] || c >= fit.charges.size()) continue;
      Rows& candidate = *candidates[f];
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
        out[f].push_back(pc);
      };
      if (!candidate.warmed || !sweep.warmed) {
        done(!candidate.warmed ? "the candidate's pipelines: " + candidate.error : "the sweep's pipelines: " + sweep.error);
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
      // The diagnostic first (never judged): production's own partition under the candidate at the class's bound.
      const Lowered& production = lowered(candidate, candidate.at_bound, sit->plan, {});
      pc.production = production.extents;
      pc.production_error = production.error;
      if (production.cut)
        for (const std::uint64_t units : production.extents) {
          const std::vector<std::size_t> outside = outside_swept(*production.cut, units);
          if (!outside.empty()) ++pc.production_outside;
          for (const std::size_t i : outside) ++pc.outside_by_term[swept_term_name(candidate.cost, i)];
        }
      // The sweep's lowering of the frame: its fixture rows, dispatch_ns = chunk_groups (1 ns a group).
      const Lowered& swept =
          lowered(sweep, sweep.at_bound, sit->plan, {{"dispatch_ns", pt.chunk_groups * kSweepUnitPs / 1000}});
      if (!swept.error.empty()) {
        done("the sweep's lowering: " + swept.error);
        continue;
      }
      pc.emitted = swept.extents;
      // The candidate's cut for the frame (its coefficients and ranges), read from the frame lowered under it at the
      // loosest bound the class holds (no bound moves a coefficient; the loosest lowers the deepest point).
      const Lowered& priced =
          production.cut ? production
                         : lowered(candidate, candidate.at_loosest, sit->plan, {{"dispatch_ns", kLoosestNs}});
      if (!priced.cut) {
        done("the candidate's lowering: " + priced.error);
        continue;
      }
      const graph::PassCut& cut = *priced.cut;
      for (const std::uint64_t units : pc.emitted) pc.emitted_fs += cut.at_fs(units);
      if (!pc.partition_matches()) {
        done("the lowering emits " + extents_text(pc.emitted) + " units of " + row_pass(r) + " (" +
             u128(pc.emitted_fs) + " fs), the point measured " + extents_text(pc.measured) +
             " (the lowered partition differs from the measured one)");
        continue;
      }
      for (std::uint32_t k = 0; k < p.chunks; ++k) {
        graph::PassCut at_recorded = cut;
        at_recorded.dispatches = p.chunk_dispatches[k];
        pc.at_recorded_fs += at_recorded.at_fs(pc.emitted[k]);
        pc.at_declared_fs += cut.at_fs(pc.emitted[k]);
      }
      out[f].push_back(pc);
    }
  }
  return out;
}
/// The same for one fit.
inline std::vector<PlanCharge> plan_charges(gpu::Device& dev, const graph::check::CostCalibration& fit,
                                            std::span<const graph::check::SweepPoint> points,
                                            const std::vector<CalPoint>& plan, const std::vector<SitPoint>& sits,
                                            Row r = Row::Fused) {
  return plan_charges(dev, std::span(&fit, 1), points, plan, sits, r).front();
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

/// Each charge's line (`prefix` "calibrate" at the sitting, `fit` the row's fit name): the figures of both checks.
inline void print_plan_charges(const std::string& prefix, const std::string& fit_name,
                               const graph::check::CostCalibration& fit, const std::vector<PlanCharge>& charges,
                               Row r = Row::Fused) {
  for (const PlanCharge& c : charges)
    std::printf("{\"%s\": \"plan_charge\", \"fit\": \"%s\", \"template\": \"%s\", \"point\": \"%s\", \"input\": %zu, "
                "\"chunks\": %u, \"measured\": \"%s\", \"emitted\": \"%s\", \"partition_matches\": %s, "
                "\"emitted_fs\": %s, \"target_ps\": %llu, \"fitted_ps\": %.6Lg, \"row_fs\": %s, \"plan_at_recorded_fs\": %s, "
                "\"plan_at_declared_fs\": %s, \"estimate_over_target\": %.9Lf, \"headroom_factor\": %.9Lf, "
                "\"rounding\": %.9Lf, \"tight_band\": %.9Lf, \"bound\": %.9Lf, \"within_bound\": %s, "
                "\"plan_equals_row\": %s, \"error\": \"%s\", \"production\": \"%s\", \"production_outside_swept\": %zu, "
                "\"production_error\": \"%s\"}\n",
                prefix.c_str(), fit_name.c_str(), row_pass(r), c.point.c_str(), c.input, c.chunks,
                extents_text(c.measured).c_str(), extents_text(c.emitted).c_str(),
                c.partition_matches() ? "true" : "false", u128(c.emitted_fs).c_str(), (unsigned long long)c.target_ps, c.fitted_ps, u128(c.row_fs).c_str(), u128(c.at_recorded_fs).c_str(),
                u128(c.at_declared_fs).c_str(), c.ratio(), c.headroom_factor(), c.rounding(),
                1 + graph::check::kTightWithin, c.bound(), c.error.empty() && c.within_bound() ? "true" : "false",
                c.error.empty() && c.at_recorded_fs == c.row_fs ? "true" : "false", c.error.c_str(),
                extents_text(c.production).c_str(), c.production_outside, c.production_error.c_str());
  // The row's diagnostic total (never judged): production's chunks at the tight points' frames outside the row's swept
  // ranges, per term, beside every term's swept range.
  std::size_t chunks = 0, outside = 0, unlowered = 0;
  std::map<std::string, std::size_t> by_term;
  for (const PlanCharge& c : charges) {
    chunks += c.production.size();
    outside += c.production_outside;
    unlowered += c.production_error.empty() ? 0 : 1;
    for (const auto& [t, n] : c.outside_by_term) by_term[t] += n;
  }
  std::string terms, ranges;
  for (const auto& [t, n] : by_term) terms += (terms.empty() ? "" : ", ") + ("\"" + t + "\": " + std::to_string(n));
  for (const graph::check::SweptRange& x : fit.swept)
    ranges += (ranges.empty() ? "" : ", ") +
              ("\"" + x.name + "\": [" + std::to_string(x.min) + ", " + std::to_string(x.max) + "]");
  std::printf("{\"%s\": \"production_outside_swept\", \"fit\": \"%s\", \"template\": \"%s\", \"tight_points\": %zu, "
              "\"production_chunks\": %zu, \"outside_chunks\": %zu, \"not_lowered\": %zu, \"outside_by_term\": {%s}, "
              "\"swept\": {%s}}\n",
              prefix.c_str(), fit_name.c_str(), row_pass(r), charges.size(), chunks, outside, unlowered, terms.c_str(),
              ranges.c_str());
  std::fflush(stdout);
}

}  // namespace palladion::render::overlay2d::test
