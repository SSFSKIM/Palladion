// GraphCost.CalibrateFilter's arm (calibrate_filter.h).
#include "calibrate_filter.h"

#include <gtest/gtest.h>

#include <cstdio>
#include <map>
#include <memory>

#include "calibrate_filter_fit.h"
#include "chunk_runs.h"
#include "palladion/graph/check/calibrate_io.h"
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
  // The artifact (calibrate_io.h), written as each point is measured and ended before the fits run, so a fit that is
  // refused, wrong or never finishes costs a CPU refit from it (graph-calibrate-refit), never another sitting.
  // Its file name alone is printed: the directory names the machine's user.
  const std::string record_name = cfg.points_file.substr(cfg.points_file.rfind('/') + 1);
  CalibrationArtifactWriter record;
  if (!cfg.points_file.empty()) {
    std::string e;
    if (!record.open(cfg.points_file, calibrate_filter_specs(cfg.run_id, dev.deviceClass()), &e)) {
      // No measurement without the artifact that holds it: the sweep would spend the device for a fit no refit can redo.
      ADD_FAILURE() << "calibrate-filter: the artifact " << record_name << ": " << e << "; nothing is measured";
      return out;
    }
  }
  const std::size_t planned = std::size_t(cfg.passes) * cfg.radii.size() *
                              (cfg.growing.size() * cfg.growing_k.size() + cfg.split.size() * cfg.split_k.size());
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
    if (std::string e; record.is_open() && !record.failed() && !record.add(p, &e))
      ADD_FAILURE() << "calibrate-filter: the artifact " << record_name << ": " << e;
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
  // Ended only whole: every planned point written. A point skipped (its kernels, a split that does not divide) or a
  // failed write leaves the artifact without its end line, which no refit reads as complete.
  if (record.is_open()) {
    std::string e;
    if (out.points.size() != planned || record.failed()) {
      record.abandon();
      ADD_FAILURE() << "calibrate-filter: the artifact " << record_name << " is left incomplete: " << out.points.size()
                    << " of the " << planned << " planned points attempted" << (record.failed() ? " (a write failed: the artifact holds fewer)" : "");
    } else if (!record.close(&e)) {
      ADD_FAILURE() << "calibrate-filter: the artifact " << record_name << ": " << e;
    } else {
      std::printf("calibrate-filter artifact=%s points=%zu\n", record_name.c_str(), out.points.size());
      std::fflush(stdout);
    }
  }
  out.fits = fit_filter_points(out.points, cfg.run_id, dev.deviceClass());
  std::printf("calibrate-filter done points=%zu measurement=%s\n", out.points.size(), out.measured ? "yes" : "no");
  return out;
}

}  // namespace palladion::graph::check
