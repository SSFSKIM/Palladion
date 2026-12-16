// The lowered plan's charge at a fit's tight points (the coordinator's over-charge check for the sitting, 2026-12-16),
// printed for its read and judged in pld_overlay2d_test until N3 exports its generic row check, which this then calls
// (no copy of N3's judgement here: only the figures). For each of a fit's tight charges (CostCalibration::charges), the
// fit's envelope is lowered as the class's row (the candidate: its swept ranges, its swept run and production's row as
// its provisional figure, as N3's candidate_row completes the filter's), the point's frame is instantiated on the device
// (no submission), and each of the point's chunks is priced by the resolve's PassCut (PassCut::at_fs, exact in fs): at
// the dispatches the chunk recorded (a copy of the cut whose `dispatches` is that count, the charge the fit's columns
// make) and at the declared dispatches beside it. Under the fused form the two are equal (a chunk records its declared
// 1); the recorded charge must equal the fit's own charge (TightCharge::envelope_fs) exactly.
#pragma once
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

/// `fit`'s envelope completed as a lowerable row: Calibrated with its swept ranges and run, production's row of `cls` as
/// its provisional figure (outside the ranges); as calibrate_cost made it where the fit is not Calibrated.
inline graph::Cost candidate_row(const graph::check::CostCalibration& fit, gpu::DeviceClass cls) {
  graph::Cost row = fit.envelope;
  if (row.provenance != graph::Cost::Provenance::Calibrated) return row;
  if (const std::optional<graph::Cost> production = declared_cost(cost_rows(), cls))
    row.provisional = graph::Cost::Terms{production->fixed, production->unit, production->counts};
  row.swept.clear();
  for (const graph::check::SweptRange& r : fit.swept) row.swept.push_back({r.name, r.min, r.max});
  for (const graph::check::TermFit& t : fit.fit)
    if (t.name == "fixed") row.swept_run = graph::Cost::RunRange{t.run_min, t.run_max};
  return row;
}

inline std::string u128(unsigned __int128 v) {
  if (v == 0) return "0";
  std::string s;
  while (v) s.insert(s.begin(), char('0' + int(v % 10))), v /= 10;
  return s;
}

struct PlanCharge {
  std::size_t input = 0;  // the point's index in the sweep (TightCharge::input)
  std::string point;
  std::uint32_t chunks = 0;
  unsigned __int128 row_fs = 0;          // the fit's own charge (TightCharge::envelope_fs)
  unsigned __int128 at_recorded_fs = 0;  // the lowered plan, each chunk at its recorded dispatches
  unsigned __int128 at_declared_fs = 0;  // the same at the declared dispatches (PassCut::at_fs as the plan charges it)
  std::uint64_t target_ps = 0;
  long double fitted_ps = 0, headroom = 0;
  std::string error;  // the frame did not lower, or not as the point was measured
};

/// The plan's charge at each of `fit`'s tight points, the points as measured (`points`, the sweep's order) and their
/// frames from the plan (`plan`, matched by shape and chunk count through `cpu`).
inline std::vector<PlanCharge> plan_charges(gpu::Device& dev, const graph::check::CostCalibration& fit,
                                            std::span<const graph::check::SweepPoint> points,
                                            const std::vector<CalPoint>& plan, const std::vector<CpuPoint>& cpu) {
  std::vector<PlanCharge> out;
  if (fit.refused || fit.charges.empty()) return out;
  const graph::Cost row = candidate_row(fit, dev.deviceClass());
  Options o;
  o.costs = {{gpu::DeviceClass::AppleTile, row}, {gpu::DeviceClass::VulkanCore, row}};
  const auto reg = registry(o, register_capture);  // the harness's (check_corpus.h's harness_registry)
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
    std::size_t i = 0;
    while (i < plan.size() && !(plan[i].shape == p.shape && cpu[i].chunks == p.chunks)) ++i;
    if (i == plan.size()) {
      done("no plan point " + p.shape + " K" + std::to_string(p.chunks));
      continue;
    }
    std::size_t unit_at = 0;
    while (unit_at < p.columns.size() && p.columns[unit_at].first != "unit") ++unit_at;
    if (unit_at == p.columns.size() || p.chunk_columns.size() != p.chunks || p.chunk_dispatches.size() != p.chunks) {
      done("the point carries no unit column or not one column set and count a chunk");
      continue;
    }
    const CalPoint& pt = plan[i];
    FrameSetup f(dev, reg, pattern(pt.pattern, pt.n, pt.width, pt.height),
                 [](const ir::Hash&) { return std::span<const std::uint8_t>{}; }, true, graph::Answer::Keep, 1, pt.width,
                 pt.height, {}, warmed, pt.wide_w);
    if (!f.error.empty()) {
      done(f.error);
      continue;
    }
    const graph::Instantiated in = graph::instantiate(f.ic);
    if (!in.instance) {
      done("not instantiated: " + in.error);
      continue;
    }
    const graph::PassCut* cut = nullptr;
    std::size_t cuts = 0;
    for (const graph::Work& w : in.instance->works) {
      if (!w.fragment) continue;
      for (std::size_t t = 0; t < w.fragment->passes.size() && t < w.cuts.size(); ++t)
        if (w.fragment->passes[t].name == kResolvePass) cut = &w.cuts[t], ++cuts;
    }
    if (cuts != 1 || !cut->estimated) {
      done(std::to_string(cuts) + " resolve cuts with an estimate, not one");
      continue;
    }
    for (std::uint32_t k = 0; k < p.chunks; ++k) {
      const std::uint64_t units = p.chunk_columns[k][unit_at];
      graph::PassCut at_recorded = *cut;
      at_recorded.dispatches = p.chunk_dispatches[k];
      pc.at_recorded_fs += at_recorded.at_fs(units);
      pc.at_declared_fs += cut->at_fs(units);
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
    if (c.at_recorded_fs != c.row_fs)
      return "tight " + c.point + ": the lowered plan charges " + u128(c.at_recorded_fs) + " fs, the fit " +
             u128(c.row_fs) + " fs (lowered plan differs from the fit in fs)";
  }
  return "";
}

/// Each charge's line (`prefix` "calibrate" at the sitting): the figures, and the charges for plan_charge_failure.
inline std::vector<PlanCharge> print_plan_charges(const std::string& prefix, gpu::Device& dev,
                                                  const graph::check::CostCalibration& fit,
                                                  std::span<const graph::check::SweepPoint> points,
                                                  const std::vector<CalPoint>& plan, const std::vector<CpuPoint>& cpu) {
  const std::vector<PlanCharge> charges = plan_charges(dev, fit, points, plan, cpu);
  for (const PlanCharge& c : charges) {
    const double ratio = c.target_ps ? double(c.at_recorded_fs) / (1000.0 * double(c.target_ps)) : 0;
    std::printf("{\"%s\": \"plan_charge\", \"point\": \"%s\", \"input\": %zu, \"chunks\": %u, \"target_ps\": %llu, "
                "\"fitted_ps\": %.6Lg, \"headroom\": %.6Lg, \"row_fs\": %s, \"plan_at_recorded_fs\": %s, "
                "\"plan_at_declared_fs\": %s, \"plan_equals_row\": %s, \"plan_over_target\": %.6f, \"error\": \"%s\"}\n",
                prefix.c_str(), c.point.c_str(), c.input, c.chunks, (unsigned long long)c.target_ps, c.fitted_ps,
                c.headroom, u128(c.row_fs).c_str(), u128(c.at_recorded_fs).c_str(), u128(c.at_declared_fs).c_str(),
                c.error.empty() && c.at_recorded_fs == c.row_fs ? "true" : "false", ratio, c.error.c_str());
  }
  std::fflush(stdout);
  return charges;
}

}  // namespace palladion::render::overlay2d::test
