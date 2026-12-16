// GraphCost.CalibrateFilter's arm (calibrate_filter.h).
#include "calibrate_filter.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdarg>
#include <chrono>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <thread>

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

std::string fmt_line(const char* f, ...) __attribute__((format(printf, 1, 2)));
std::string fmt_line(const char* f, ...) {
  char buf[1024];
  va_list ap;
  va_start(ap, f);
  std::vsnprintf(buf, sizeof buf, f, ap);
  va_end(ap);
  return buf;
}

void production_chain_check(const Exec& base, const CalibrateFilterConfig&, CalibrateFilterResult& out) {
  std::printf("calibrate-filter production-chain check%s\n", out.measured ? "" : ": not measured");
  if (!out.measured) return;
  const auto& candidate = out.fits.front().second;  // the row, not the comparison
  if (candidate.provenance != Cost::Provenance::Calibrated) return;
  constexpr std::pair<std::uint32_t, std::uint32_t> sizes[] = {{2560, 1440}, {3840, 2160}};
  // Like the sweep, the chain verdict prices an awake device. Without the filler and hand-over pair
  // a wake penalty would look like an underestimate of work the row never claimed to cover. Production
  // wake cost is measured separately by the submission pair, reported and never fitted.
  // TODO(keepawake merge): pass the sweep's active KeepAwake pointer here and through this hook.
  out.checks = check_filter_candidate(base, candidate, out.points, sizes);
}

void overcharge_check(const CalibrateFilterConfig&, CalibrateFilterResult& out) {
  std::printf("calibrate-filter overcharge check\n");
  for (auto& [name, fit] : out.fits) {
    if (name == kFilterRowFit) {
      const auto* plans = fit.provenance == Cost::Provenance::Calibrated ? &out.checks.planned : nullptr;
      for (const auto& failure : check_filter_row(fit, out.checks.failures, plans)) {
        ADD_FAILURE() << failure;
        out.checks.failures.push_back(failure);
      }
    }
    print_filter_fit(name, fit);
  }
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
  bool ended = false;
  if (!cfg.points_file.empty()) {
    std::string e;
    if (!record.open(cfg.points_file, calibrate_filter_specs(cfg.run_id, dev.deviceClass()), &e)) {
      // No measurement without the artifact that holds it: the sweep would spend the device for a fit no refit can redo.
      ADD_FAILURE() << "calibrate-filter: the artifact " << record_name << ": " << e << "; nothing is measured";
      return out;
    }
  }
  // A line the sitting prints beside its points (the warm-up's), kept in the artifact as a note for the refit to print.
  const auto note = [&](const std::string& line) {
    std::printf("%s\n", line.c_str());
    std::fflush(stdout);
    std::string e;
    if ((record.is_open() && !record.failed() && !record.note(line, &e)) ||
        (ended && !append_calibration_note(cfg.points_file, line, &e)))
      ADD_FAILURE() << "calibrate-filter: the artifact " << record_name << ": " << e;
  };
  const std::size_t planned = planned_points(cfg);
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
  const std::function<bool(const RunTime&)> select =[](const RunTime& r) { return r.implementation == "g.run.filter"; };
  // One execution of a run (its K chunks bracketed once, beside the empty pair), as measure_point calls it.
  const auto once_for = [&](const ChunkKernels* k, const ChunkRun& c, const std::string& name) -> std::function<RunExecution()> {
    return [&, k, c, name]() {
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
  };
  const auto name_of = [](const std::string& shape, std::uint32_t k, const std::string& pass) {
    return "calibrate-filter." + shape + ".K" + std::to_string(k) + "." + pass;
  };
  const auto grow_name = [](std::uint32_t width, std::uint32_t rows, std::uint32_t radius) {
    return "grow." + std::to_string(width) + "x" + std::to_string(rows) + ".r" + std::to_string(radius);
  };
  const auto split_name = [](std::uint32_t width, std::uint32_t height, std::uint32_t radius) {
    return "split." + std::to_string(width) + "x" + std::to_string(height) + ".r" + std::to_string(radius);
  };
  // The warm-up (before pass 0): the sweep's heaviest run (its largest radius over its largest split raster, the
  // fewest chunks; else its largest growing run) measured again until two successive medians agree within
  // kWarmupAgreement, bounded at cfg.warmup_ms. Nothing of it is a point; its figures are printed.
  {
    std::uint32_t radius = 0;
    for (std::uint32_t r : cfg.radii) radius = std::max(radius, r);
    std::optional<ChunkRun> heavy;
    std::string shape;
    if (!cfg.split.empty() && !cfg.split_k.empty()) {
      auto [w, h] = cfg.split.front();
      for (const auto [sw, sh] : cfg.split)
        if (std::uint64_t(sw) * sh > std::uint64_t(w) * h) w = sw, h = sh;
      const std::uint32_t k = *std::min_element(cfg.split_k.begin(), cfg.split_k.end());
      if (h % k == 0) heavy = ChunkRun{k, w, h / k}, shape = split_name(w, h, radius);
    } else if (!cfg.growing.empty() && !cfg.growing_k.empty()) {
      const auto [w, rows] = cfg.growing.back();
      heavy = ChunkRun{*std::max_element(cfg.growing_k.begin(), cfg.growing_k.end()), w, rows}, shape = grow_name(w, rows, radius);
    }
    const ChunkKernels* k = heavy ? kernels_for(radius, heavy->chunks) : nullptr;
    if (k) {
      const auto start = std::chrono::steady_clock::now();
      const auto elapsed_ms = [&] {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
      };
      std::optional<std::uint64_t> last;
      bool settled = false;
      std::uint32_t rounds = 0;
      std::string why;  // why it did not settle, where it ended otherwise than by the bound before a round
      // At least one round; a round that ends past the bound cannot settle.
      do {
        // No round starts past the bound (the first always runs).
        if (rounds > 0 && elapsed_ms() > double(cfg.warmup_ms)) {
          why = fmt_line(" (the bound of %u ms passed before round %u)", cfg.warmup_ms, rounds + 1);
          break;
        }
        const SweepPoint w = measure_point(dev, once_for(k, *heavy, name_of(shape, heavy->chunks, "warmup")),
                                           std::uint64_t(heavy->chunks) * heavy->rows, heavy->chunks, 0,
                                           PointShape{shape, false, RunGranularity::Node, select});
        const double at = elapsed_ms();
        ++rounds;
        if (!w.median_ps) {
          note(fmt_line("calibrate-filter warmup shape=%s K=%u round=%u refusal=%s", shape.c_str(), heavy->chunks, rounds,
                        w.refusal.c_str()));
          why = " (round " + std::to_string(rounds) + " was refused)";
          break;
        }
        note(fmt_line("calibrate-filter warmup shape=%s K=%u round=%u median_ns=%.0f elapsed_ms=%.0f", shape.c_str(),
                      heavy->chunks, rounds, double(*w.median_ps) / 1000.0, at));
        if (at > double(cfg.warmup_ms)) {
          why = fmt_line(" (the round ended at %.0f ms, past the %u ms bound)", at, cfg.warmup_ms);
          break;
        }
        if (last) {
          const double lo = double(std::min(*last, *w.median_ps)), hi = double(std::max(*last, *w.median_ps));
          settled = hi <= lo * (1 + kWarmupAgreement);
        }
        last = w.median_ps;
      } while (!settled);
      note(fmt_line("calibrate-filter warmup %s%s after %u rounds, %.0f ms (two successive medians within %.0f%%, bounded at %u ms)",
                    settled ? "settled" : "not settled", why.c_str(), rounds, elapsed_ms(), kWarmupAgreement * 100,
                    cfg.warmup_ms));
    }
  }
  const auto measure = [&](const std::string& shape, bool growing, std::uint32_t radius, const ChunkRun& c, std::uint32_t pass) {
    const ChunkKernels* k = kernels_for(radius, c.chunks);
    if (!k) return;
    SweepPoint p = measure_point(dev, once_for(k, c, name_of(shape, c.chunks, "pass" + std::to_string(pass))),
                                 std::uint64_t(c.chunks) * c.rows, c.chunks, pass,
                                 PointShape{shape, growing, RunGranularity::Node, select});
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
  // Every radius either list names, ascending: the tiny shape at its radii, the others at `radii`.
  std::vector<std::uint32_t> every = cfg.radii;
  if (cfg.tiny) every.insert(every.end(), cfg.tiny_radii.begin(), cfg.tiny_radii.end());
  std::sort(every.begin(), every.end());
  every.erase(std::unique(every.begin(), every.end()), every.end());
  const auto has = [](const std::vector<std::uint32_t>& v, std::uint32_t r) { return std::find(v.begin(), v.end(), r) != v.end(); };
  for (std::uint32_t pass = 0; pass < cfg.passes; ++pass)
    for (std::uint32_t radius : every) {
      if (cfg.tiny && has(cfg.tiny_radii, radius))
        for (std::uint32_t k : cfg.tiny_k)
          measure(grow_name(cfg.tiny->first, cfg.tiny->second, radius), true, radius, ChunkRun{k, cfg.tiny->first, cfg.tiny->second},
                  pass);
      if (!has(cfg.radii, radius)) continue;
      for (const auto [width, rows] : cfg.growing)
        for (std::uint32_t k : cfg.growing_k) measure(grow_name(width, rows, radius), true, radius, ChunkRun{k, width, rows}, pass);
      for (const auto [width, height] : cfg.split)
        for (std::uint32_t k : cfg.split_k) {
          if (height % k) {
            ADD_FAILURE() << "calibrate-filter: " << height << " rows do not split into " << k << " equal chunks";
            continue;
          }
          measure(split_name(width, height, radius), false, radius, ChunkRun{k, width, height / k}, pass);
        }
    }
  // Stage order: no GPU work between the last sweep point and the seal. Everything after the seal
  // appends, so a stop during either check leaves a readable sweep but never an unchecked Calibrated row.
  note(kFilterPending);
  if (record.is_open()) {
    std::string e;
    if (out.points.size() != planned || record.failed()) {
      record.abandon();
      ADD_FAILURE() << "calibrate-filter: the artifact " << record_name << " is left incomplete: " << out.points.size()
                    << " of the " << planned << " planned points attempted" << (record.failed() ? " (a write failed: the artifact holds fewer)" : "");
    } else if (!record.close(&e)) {
      ADD_FAILURE() << "calibrate-filter: the artifact " << record_name << ": " << e;
    } else {
      ended = true;
      std::printf("calibrate-filter artifact=%s points=%zu\n", record_name.c_str(), out.points.size());
      std::fflush(stdout);
    }
  }
  if (!cfg.points_file.empty() && !ended) return out;
  out.fits = fit_filter_points(out.points, cfg.run_id, dev.deviceClass(), /*defer_checks=*/true);
  production_chain_check(base, cfg, out);
  overcharge_check(cfg, out);
  for (const auto& failure : out.checks.failures) note(std::string(kFilterFailureNote) + failure);
  if (!out.measured) note("calibrate-filter row verdict: not measured");
  else note(out.fits.front().second.provenance == Cost::Provenance::Calibrated ? kFilterPassed : kFilterFailed);
  // The cold arm (reported, never fitted, no point): after the last pass the device idles cold_idle_ms (only where it
  // measures), then one mid-size run (the first split raster at the middle radius, the middle split K) is executed
  // once; its one answered filter bracket against the same point's median in the last pass. Its line is printed, and
  // appended to an ended artifact as a note after the end line, for the refit to print.
  if (!cfg.split.empty() && !cfg.split_k.empty() && !cfg.radii.empty()) {
    const std::uint32_t radius = cfg.radii[cfg.radii.size() / 2], k = cfg.split_k[cfg.split_k.size() / 2];
    const auto [w, h] = cfg.split.front();
    const std::string shape = split_name(w, h, radius);
    const ChunkKernels* kk = h % k == 0 ? kernels_for(radius, k) : nullptr;
    std::optional<std::uint64_t> warm;
    for (const SweepPoint& p : out.points)
      if (p.shape == shape && p.chunks == k && p.pass + 1 == cfg.passes) warm = p.median_ps;
    if (kk) {
      const std::uint32_t idle = out.measured ? cfg.cold_idle_ms : 0;
      std::this_thread::sleep_for(std::chrono::milliseconds(idle));
      const RunExecution x = once_for(kk, ChunkRun{k, w, h / k}, name_of(shape, k, "cold"))();
      std::string refusal = x.error;
      std::size_t brackets = 0;
      std::optional<std::uint64_t> first;
      for (const RunTimes& u : x.units) {
        if (!u.error.empty() && refusal.empty()) refusal = u.error;
        for (const RunTime& r : u.runs)
          if (!r.empty && select(r)) ++brackets, first = r.measured_ns;
      }
      if (refusal.empty() && brackets != 1) refusal = std::to_string(brackets) + " filter brackets, not one";
      else if (refusal.empty() && !first) refusal = "its filter bracket was not answered (a missing stamp)";
      std::string line = fmt_line("calibrate-filter cold shape=%s K=%u idle_ms=%u ", shape.c_str(), k, idle);
      if (!refusal.empty()) line += "refused: " + refusal;
      else
        line += "first_ns=" + std::to_string(*first) + " warm_median_ns=" + (warm ? fmt_line("%.0f", double(*warm) / 1000.0) : "na") +
                " ratio=" + (warm && *warm ? fmt_line("%.3f", double(*first) * 1000.0 / double(*warm)) : "na");
      line += " (reported, never fitted)";
      std::printf("%s\n", line.c_str());
      std::fflush(stdout);
      if (std::string e; ended && !append_calibration_note(cfg.points_file, line, &e))
        ADD_FAILURE() << "calibrate-filter: the artifact " << record_name << ": " << e;
    }
  }
  std::printf("calibrate-filter done points=%zu measurement=%s\n", out.points.size(), out.measured ? "yes" : "no");
  return out;
}

}  // namespace palladion::graph::check
