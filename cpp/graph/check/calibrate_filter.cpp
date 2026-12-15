// GraphCost.CalibrateFilter's arm (calibrate_filter.h).
#include "calibrate_filter.h"

#include <gtest/gtest.h>

#include <cstdio>
#include <map>
#include <memory>

#include "chunk_runs.h"
#include "palladion/gpu/device_class.h"

namespace palladion::graph::check {

namespace {

std::string joined(const std::vector<std::uint64_t>& v) {
  std::string s;
  for (std::uint64_t x : v) s += (s.empty() ? "" : ",") + std::to_string(x);
  return s;
}

}  // namespace

CalibrateFilterResult calibrate_filter_arm(const Exec& base, const CalibrateFilterConfig& cfg) {
  CalibrateFilterResult out;
  gpu::Device& dev = *base.device;
  const gpu::ValidationState v = dev.validationState();
  const bool trace = dev.facts().adapter.rfind("trace", 0) == 0;
  out.measured = dev.facts().timestamps && !v.on() && !trace && dev.facts().executor == gpu::Executor::Hardware;
  std::printf("calibrate-filter device class=%s validation=%s timestamps=%s run=%s\n", gpu::className(dev.deviceClass()),
              v.on() ? "on" : "off", dev.facts().timestamps ? "yes" : "no", cfg.run_id.c_str());
  if (!out.measured)
    std::printf("calibrate-filter: not a measurement (%s): the sweep runs for its integrity checks; nothing it fits is a "
                "calibration\n",
                v.on() ? "the device validates" : trace ? "the trace device" : "not a hardware executor with timestamps");
  // One set of kernels per (radius, K): the bound that cuts the filter at a chunk keeps g.source and g.encode whole.
  std::map<std::pair<std::uint32_t, std::uint32_t>, ChunkKernels> kernels;
  const auto kernels_for = [&](std::uint32_t radius, std::uint32_t k) -> const ChunkKernels* {
    auto it = kernels.find({radius, k});
    if (it == kernels.end()) {
      std::string e;
      ChunkKernels made = chunk_kernels(base, RunStage{"g.run.filter", radius}, k, &e, RunCosts::Sweep);
      if (!made.exec.pipelines) {
        ADD_FAILURE() << "calibrate-filter: radius " << radius << " K " << k << ": " << e;
        return nullptr;
      }
      it = kernels.emplace(std::pair{radius, k}, std::move(made)).first;
    }
    return &it->second;
  };
  const auto filter_only = [](const Work& w) { return w.implementation == "g.run.filter"; };
  const auto measure = [&](const std::string& shape, bool growing, std::uint32_t radius, const ChunkRun& c, std::uint32_t pass) {
    const ChunkKernels* k = kernels_for(radius, c.chunks);
    if (!k) return;
    const std::string name = "calibrate-filter." + shape + ".K" + std::to_string(c.chunks) + ".pass" + std::to_string(pass);
    const std::function<RunExecution()> once = [&]() {
      RunExecution x;
      std::string e;
      Run r = chunk_run(*k, c, name, ChunkBrackets::Once, &e);
      if (!r.build) {
        x.error = e;
        return x;
      }
      r.empty_bracket = true;
      r.bracket_only = filter_only;
      r.count_dispatches = true;
      r.recorded = std::make_shared<std::vector<std::vector<std::uint32_t>>>();
      r.waited = [&](const gpu::Device& d, const Instance& I, std::uint32_t ui, const gpu::Recording& rec) {
        x.units.push_back(run_times(d, I, ui, rec, name, RunGranularity::Node, &(*r.recorded)[ui]));
      };
      const Outcome o = execute(k->exec, r);
      if (!o.error.empty()) x.error = o.error;
      else if (const std::string s = chunk_structure(o, c); !s.empty()) x.error = s;
      return x;
    };
    SweepPoint p = measure_point(dev, once, std::uint64_t(c.chunks) * c.rows, c.chunks, pass,
                                 PointShape{shape, growing, RunGranularity::Node,
                                            [](const RunTime& r) { return r.implementation == "g.run.filter"; }});
    EXPECT_EQ(p.refusal, "") << "calibrate-filter: a point not measured";
    std::printf("calibrate-filter point shape=%s growing=%d radius=%u width=%u rows=%u chunks=%u pass=%u median_ps=%s "
                "empty_median_ps=%s samples_ns=%s empty_samples_ns=%s dispatches=%s refusal=%s\n",
                shape.c_str(), growing ? 1 : 0, radius, c.width, c.rows, c.chunks, pass,
                p.median_ps ? std::to_string(*p.median_ps).c_str() : "na",
                p.empty_median_ps ? std::to_string(*p.empty_median_ps).c_str() : "na", joined(p.samples_ns).c_str(),
                joined(p.empty_samples_ns).c_str(),
                joined(std::vector<std::uint64_t>(p.chunk_dispatches.begin(), p.chunk_dispatches.end())).c_str(),
                p.refusal.empty() ? "none" : p.refusal.c_str());
    out.points.push_back(std::move(p));
  };
  for (std::uint32_t pass = 0; pass < cfg.passes; ++pass)
    for (std::uint32_t radius : cfg.radii) {
      for (const auto [width, rows] : cfg.growing)
        for (std::uint32_t k : cfg.growing_k)
          measure("grow." + std::to_string(width) + "x" + std::to_string(rows) + ".r" + std::to_string(radius), true, radius,
                  ChunkRun{k, width, rows}, pass);
      for (const auto [width, height] : cfg.split)
        for (std::uint32_t k : cfg.split_k) {
          if (height % k) {
            ADD_FAILURE() << "calibrate-filter: " << height << " rows do not split into " << k << " equal chunks";
            continue;
          }
          measure("split." + std::to_string(width) + "x" + std::to_string(height) + ".r" + std::to_string(radius), false, radius,
                  ChunkRun{k, width, height / k}, pass);
        }
    }
  for (const auto& [name, terms] : {std::pair<std::string, std::vector<std::string>>{"fixed+taps+texels", {"fixed", "taps", "texels"}},
                                    {"fixed+taps", {"fixed", "taps"}}}) {
    CalibrationSpec spec;
    spec.terms = terms;
    spec.run_id = cfg.run_id;
    spec.device_class = dev.deviceClass();
    const CostCalibration c = calibrate_cost(out.points, spec);
    for (const std::string& l : c.lines) std::printf("calibrate-filter fit=%s %s\n", name.c_str(), l.c_str());
    std::printf("calibrate-filter fit=%s provenance=%s B_ns=%llu empty_ns=%s refusal=%s\n", name.c_str(),
                c.provenance == Cost::Provenance::Calibrated ? "calibrated" : "provisional", (unsigned long long)c.bracket_ns,
                c.empty_median_ns ? std::to_string(*c.empty_median_ns).c_str() : "na",
                c.refusal.empty() ? "none" : c.refusal.c_str());
    out.fits.push_back({name, c});
  }
  std::printf("calibrate-filter done points=%zu measurement=%s\n", out.points.size(), out.measured ? "yes" : "no");
  return out;
}

}  // namespace palladion::graph::check
