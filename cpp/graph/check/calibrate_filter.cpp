// GraphCost.CalibrateFilter's arm (calibrate_filter.h).
#include "calibrate_filter.h"
#include "frame_admit.h"
#include "take.h"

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
#include "palladion/graph/check/keep_awake.h"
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

void production_chain_check(const Exec& base, const KeepAwake* awake, CalibrateFilterResult& out) {
  std::printf("calibrate-filter production-chain check%s\n", out.measured ? "" : ": not measured");
  if (!out.measured) return;
  const auto& candidate = out.fits.front().second;  // the row, not the comparison
  if (candidate.provenance != Cost::Provenance::Calibrated) return;
  constexpr std::pair<std::uint32_t, std::uint32_t> sizes[] = {{2560, 1440}, {3840, 2160}};
  // Like the sweep, the chain verdict prices an awake device. Without the filler and hand-over pair
  // a wake penalty would look like an underestimate of work the row never claimed to cover. Production
  // wake cost is measured separately by the submission pair, reported and never fitted.
  out.checks = check_filter_candidate(base, candidate, out.points, sizes, awake);
}

}  // namespace

void finish_filter_checks(CalibrateFilterResult& out, CalibrationArtifactWriter* record) {
  std::printf("calibrate-filter overcharge check\n");
  auto& [name, fit] = out.fits.front();
  const Cost candidate = fit.envelope;  // before check_filter_row can withdraw provenance
  const bool checked = out.measured && fit.provenance == Cost::Provenance::Calibrated;
  std::string sweep_failure;
  if (!out.measured) sweep_failure = "not measured";
  else if (!checked) sweep_failure = fit.refusal.empty() ? "no calibrated fit" : fit.refusal;
  std::optional<std::string> chain_failure;
  if (checked) {
    if (!out.checks.judged && out.checks.failures.empty()) out.checks.failures.emplace_back("no production filter judged");
    chain_failure = out.checks.failures.empty() ? "" : out.checks.failures.front();
  }
  for (const auto& failure : check_filter_row(fit, out.checks.failures, checked ? &out.checks.planned : nullptr)) {
    if (sweep_failure.empty()) sweep_failure = failure;
    ADD_FAILURE() << failure;
    out.checks.failures.push_back(failure);
  }
  for (const auto& [label, result] : out.fits) print_filter_fit(label, result);
  if (record) {
    std::string error;
    if (!record->verdict(name, candidate, sweep_failure, chain_failure, &error))
      ADD_FAILURE() << "calibrate-filter: " << error;
  }
  std::printf("calibrate-filter row verdict: %s preflight_spread_ns=%llu\n",
              !out.measured ? "not measured" : fit.provenance == Cost::Provenance::Calibrated ? "passed" : "failed",
              (unsigned long long)fit.preflight_spread_ns);
}

std::string filter_dispatch_refusal(const RunTime& t) {
  if (t.dispatches != 1 || !t.measured_ns || *t.measured_ns <= kDispatchNsCeiling) return {};
  return "one filter dispatch measured " + std::to_string(*t.measured_ns) + " ns, above dispatch_ns's ceiling of " +
         std::to_string(kDispatchNsCeiling / 1'000'000) + " ms";
}

CalibrateFilterResult calibrate_filter_arm(const Exec& base, const CalibrateFilterConfig& cfg) {
  CalibrateFilterResult out;
  gpu::Device& dev = *base.device;
  const gpu::ValidationState v = dev.validationState();
  const bool trace = dev.facts().adapter.rfind("trace", 0) == 0;
  out.measured = dev.facts().timestamps && !v.on() && !trace && dev.facts().executor == gpu::Executor::Hardware;
  std::printf("calibrate-filter device class=%s validation=%s timestamps=%s run=%s\n", gpu::className(dev.deviceClass()),
              v.on() ? "on" : "off", dev.facts().timestamps ? "yes" : "no", cfg.run_id.c_str());
  if (!out.measured)
    std::printf("calibrate-filter: not a measurement (%s): integrity checks only; nothing fitted here is a "
                "calibration\n",
                v.on() ? "the device validates" : trace ? "the trace device" : "not a hardware executor with timestamps");
  // The artifact (calibrate_io.h), written as each point is measured and ended before the fits run, so a fit that is
  // refused, wrong or never finishes costs a CPU refit from it (graph-calibrate-refit), never another sitting.
  // Its file name alone is printed: the directory names the machine's user.
  const std::string record_name = cfg.points_file.substr(cfg.points_file.rfind('/') + 1);
  CalibrationArtifactWriter record;
  bool ended = false;
  if (!cfg.points_file.empty() && !cfg.validate_only && !cfg.preflight_only) {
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
  std::optional<KeepAwake> awake;
  if (dev.deviceClass() == gpu::DeviceClass::AppleTile) awake.emplace(dev, base.settle);
  std::vector<std::uint64_t> handovers;
  // Never retry a dispatch over the ceiling, not even in warm-up. Leave an interrupted sweep incomplete.
  std::string ceiling;
  const auto report_handovers = [&] {
    if (handovers.empty()) {
      if (awake) note("calibrate-filter hand-over samples=0 median_ns=na min_ns=na max_ns=na");
      return;
    }
    std::ranges::sort(handovers);
    const auto n = handovers.size();
    note(fmt_line("calibrate-filter hand-over samples=%zu median_ns=%.1f min_ns=%.0f max_ns=%.0f (reported, never fitted)",
                  n, (double(handovers[(n - 1) / 2]) + double(handovers[n / 2])) / 2, double(handovers.front()),
                  double(handovers.back())));
  };
  const auto pairs = [&] {
    for (bool separate : {true, false}) {
      // One take (take.h): an arm whose frames waited for room is void and re-taken; a failed one fails by name.
      const Taken<SubmissionArm> taken =
          take<SubmissionArm>("calibrate-filter submission-pair", [&](std::uint64_t& waits) {
            std::string e;
            SubmissionArm a = awake->submission_arm(separate, e);
            waits = a.waits;
            if (!e.empty()) return Measured<SubmissionArm>::failed(e);
            return Measured<SubmissionArm>::ok(a);
          });
      if (!taken.value) {
        ADD_FAILURE() << taken.error;
        return;
      }
      if (taken.voided)
        note(fmt_line("calibrate-filter submission-pair: %u arm(s) voided (their frames waited for room), re-taken",
                      taken.voided));
      const SubmissionArm& arm = *taken.value;
      note(fmt_line("calibrate-filter submission-pair segments=2 submissions=%u wall_including_filler_ns=%.0f "
                    "handover_sum_ns=%.0f empty_sum_ns=%.0f work_sum_ns=%.0f (reported, never fitted)",
                    arm.submissions, double(arm.wall_ns), double(arm.sums.handover_ns), double(arm.sums.empty_ns),
                    double(arm.sums.work_ns)));
    }
  };
  const auto filter_only = [](const Work& w) { return w.implementation == "g.run.filter"; };
  const std::function<bool(const RunTime&)> select =[](const RunTime& r) { return r.implementation == "g.run.filter"; };
  // One execution of a run (its K chunks bracketed once, beside the empty pair), as measure_point calls it.
  enum class Arm { Sweep, Cold, Preflight };
  // `idle_ms`: the idle each attempt sleeps before its workload runs (the cold point's), so a retake of a take that
  // waited for room, which the waited attempt has warmed, is cold again.
  const auto once_for = [&](const ChunkKernels* k, const ChunkRun& c, const std::string& name, Arm arm = Arm::Sweep,
                            std::uint32_t idle_ms = 0) -> std::function<RunExecution()> {
    // One execution is one take (take.h): every check of its figures is made inside it (the hook's stamps and
    // commits, its dispatches, the outcome and its structure), and one whose frames waited for room is void and
    // re-taken. Its hand-over is kept with the take and committed only once the take is accepted, so no voided or
    // failed execution's figure reaches a median.
    struct Execution {
      RunExecution x;
      std::optional<std::uint64_t> handover;
    };
    const auto once = [&, k, c, name, arm, idle_ms](std::uint64_t& waits) -> Measured<Execution> {
      if (idle_ms) std::this_thread::sleep_for(std::chrono::milliseconds(idle_ms));
      Execution ex;
      RunExecution& x = ex.x;
      std::string e;
      Run r = chunk_run(*k, c, name, ChunkBrackets::Once, &e);
      if (!r.build) return Measured<Execution>::failed(e);
      r.empty_bracket = true;
      if (awake && arm != Arm::Cold) r.awake = &*awake;
      r.bracket_only = filter_only;
      r.count_dispatches = true;
      r.recorded = std::make_shared<std::vector<std::vector<std::uint32_t>>>();
      r.waited = [&](const gpu::Device& d, const Instance& I, std::uint32_t ui, const gpu::Recording& rec) {
        x.units.push_back(run_times(d, I, ui, rec, name, RunGranularity::Node, &(*r.recorded)[ui]));
        const RunTimes& t = x.units.back();
        if (!t.error.empty()) x.error = t.error;
        else if (r.awake) {
          // H, B and the filter are three pairs. g.encode follows the closing stamp.
          static_assert(7 < kCalibrationMaxCommits);
          if (t.commits.size() != 1 || t.commits.front() != 7 || I.units[ui].empty_bracket != 2)
            x.error = name + ": expected the hand-over and seven commits in one measured submission";
          else if (t.handover_ns) ex.handover = *t.handover_ns;
          // run_times names an invalid hand-over bracket itself (t.error); none here is a device that reports no
          // timestamps, which only the preflight's validation run (Arm::Preflight, under validate_only) may be.
          else if (arm != Arm::Preflight) x.error = name + ": the device reports no timestamps: no hand-over measured";
        }
        if (out.measured && arm != Arm::Cold) {
          for (const auto& interval : t.runs) {
            if (!select(interval)) continue;
            if (const auto why = filter_dispatch_refusal(interval); !why.empty()) {
              x.error = ceiling = name + ": " + why;
              ADD_FAILURE() << "calibrate-filter: refused: " << ceiling;
            }
          }
        }
      };
      const Outcome o = execute(k->exec, r);
      waits = o.room_waits;
      if (!o.error.empty()) x.error = o.error;
      else if (const std::string s = chunk_structure(o, c); !s.empty()) x.error = s;
      if (!x.error.empty()) return Measured<Execution>::failed(x.error);
      return Measured<Execution>::ok(std::move(ex));
    };
    return [&, once, name]() {
      const Taken<Execution> t = take<Execution>(name, once);
      if (t.voided) note(fmt_line("%s: %u execution(s) voided (their frames waited for room), re-taken", name.c_str(), t.voided));
      RunExecution x;
      if (!t.value) {
        x.error = t.error;
        return x;
      }
      if (t.value->handover) handovers.push_back(*t.value->handover);
      return t.value->x;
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
  // One dispatch of the tight tiny point of sitting 124225. Validation exercises the queue forms
  // directly, not their statistics; a validation failure stops the next process from being launched.
  const auto tight = [&]() -> RunExecution {
    const auto* k = kernels_for(3, 1);
    if (!k) return {{}, "preflight: missing kernels"};
    return once_for(k, {1, 80, 2}, "calibrate-filter.preflight", Arm::Preflight)();
  };
  if (cfg.validate_only) {
    const auto x = tight();
    EXPECT_EQ(x.error, "");
    if (awake && x.error.empty()) pairs();
    return out;
  }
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
      // The warm-up's budget used so far: the wall time since it began, every round's waits for room and retakes
      // included. A bound on the loop, printed as the budget used; never a timing of the work.
      const auto start = std::chrono::steady_clock::now();
      const auto budget_used_ms = [&] {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
      };
      std::optional<std::uint64_t> last;
      bool settled = false;
      std::uint32_t rounds = 0;
      std::string why;  // why it did not settle, where it ended otherwise than by the bound before a round
      // At least one round; a round that ends past the bound cannot settle.
      do {
        // No round starts past the bound (the first always runs).
        if (rounds > 0 && budget_used_ms() > double(cfg.warmup_ms)) {
          why = fmt_line(" (the bound of %u ms passed before round %u)", cfg.warmup_ms, rounds + 1);
          break;
        }
        const SweepPoint w = measure_point(dev, once_for(k, *heavy, name_of(shape, heavy->chunks, "warmup")),
                                           std::uint64_t(heavy->chunks) * heavy->rows, heavy->chunks, 0,
                                           PointShape{shape, false, RunGranularity::Node, select});
        const double at = budget_used_ms();
        ++rounds;
        if (!w.median_ps) {
          note(fmt_line("calibrate-filter warmup shape=%s K=%u round=%u refusal=%s", shape.c_str(), heavy->chunks, rounds,
                        w.refusal.c_str()));
          why = " (round " + std::to_string(rounds) + " was refused)";
          break;
        }
        note(fmt_line("calibrate-filter warmup shape=%s K=%u round=%u median_ns=%.0f budget_used_ms=%.0f", shape.c_str(),
                      heavy->chunks, rounds, double(*w.median_ps) / 1000.0, at));
        if (at > double(cfg.warmup_ms)) {
          why = fmt_line(" (the round ended with %.0f ms of the budget used, past the %u ms bound)", at, cfg.warmup_ms);
          break;
        }
        if (last) {
          const double lo = double(std::min(*last, *w.median_ps)), hi = double(std::max(*last, *w.median_ps));
          settled = hi <= lo * (1 + kWarmupAgreement);
        }
        last = w.median_ps;
      } while (!settled);
      note(fmt_line("calibrate-filter warmup %s%s after %u rounds, budget used %.0f ms including waits and retakes (not a "
                    "timing; two successive medians within %.0f%%, bounded at %u ms)",
                    settled ? "settled" : "not settled", why.c_str(), rounds, budget_used_ms(), kWarmupAgreement * 100,
                    cfg.warmup_ms));
    }
  }
  if (!ceiling.empty()) return out;
  // Truly cold (reported only): no filler. Compare to its matching warm point once pass 1 exists.
  std::function<void()> cold_report;
  if (!cfg.preflight_only && !cfg.split.empty() && !cfg.split_k.empty() && !cfg.radii.empty()) {
    const std::uint32_t radius = cfg.radii[cfg.radii.size() / 2], k = cfg.split_k[cfg.split_k.size() / 2];
    const auto [w, h] = cfg.split.front();
    const std::string shape = split_name(w, h, radius);
    const ChunkKernels* kk = h % k == 0 ? kernels_for(radius, k) : nullptr;
    if (kk) {
      // Every attempt of the cold take sleeps its idle first (once_for's idle_ms): a retake after a wait is cold too.
      const std::uint32_t idle = out.measured ? cfg.cold_idle_ms : 0;
      const RunExecution x = once_for(kk, ChunkRun{k, w, h / k}, name_of(shape, k, "cold"), Arm::Cold, idle)();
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
      cold_report = [&, first, refusal, shape, k, idle] {
        std::optional<std::uint64_t> warm;
        for (const SweepPoint& p : out.points)
          if (p.shape == shape && p.chunks == k && p.pass + 1 == cfg.passes) warm = p.median_ps;
        std::string line = fmt_line("calibrate-filter cold shape=%s K=%u idle_ms=%u ", shape.c_str(), k, idle);
        if (!refusal.empty()) line += "refused: " + refusal;
        else
          line += "first_ns=" + std::to_string(*first) + " warm_median_ns=" + (warm ? fmt_line("%.0f", double(*warm) / 1000.0) : "na") +
                  " ratio=" + (warm && *warm ? fmt_line("%.3f", double(*first) * 1000.0 / double(*warm)) : "na");
        line += " (reported, never fitted)";
        note(line);
      };
    }
  }
  std::uint64_t preflight_spread_ns = 0;
  if (awake) {
    // Standalone, including recording and release: no CPU timing call separates the paired submits.
    std::vector<std::uint64_t> costs;
    std::string error;
    // Each wall sample is one take (take.h): one whose filler waited for room is void and re-taken, so no waited
    // sample reaches the median; a failed one (an error, no wall time) fails by name at once.
    std::uint32_t voided_walls = 0;
    for (std::size_t i = 0; i < kTimingRepeats && error.empty(); ++i) {
      const Taken<std::uint64_t> w =
          take<std::uint64_t>("calibrate-filter preflight filler wall", [&](std::uint64_t& waits) {
            std::string e;
            const std::uint64_t ns = awake->filler_wall_ns(e, &waits);
            if (!e.empty()) return Measured<std::uint64_t>::failed(e);
            if (!ns) return Measured<std::uint64_t>::failed("calibrate-filter preflight filler wall: no wall time");
            return Measured<std::uint64_t>::ok(ns);
          });
      voided_walls += w.voided;
      if (w.value) costs.push_back(*w.value);
      else error = w.error;
    }
    if (voided_walls)
      note(fmt_line("calibrate-filter preflight: %u filler wall sample(s) voided (the filler waited for room), re-taken",
                    voided_walls));
    if (!error.empty()) {
      ADD_FAILURE() << error;
      return out;
    }
    std::ranges::sort(costs);
    const auto cost = costs[costs.size() / 2];
    note(fmt_line("calibrate-filter preflight filler_rounds=%u wall_median_ns=%.0f wall_samples_ns=%s finding=%s",
                  awake->rounds(), double(cost), joined(costs).c_str(),
                  cost < 3'000'000 || cost > 4'000'000 ? "filler-outside-3-4-ms" : "none"));
    std::vector<AwakeSample> samples;
    std::vector<std::string> table;
    const auto ns = [](std::optional<std::uint64_t> x) { return x ? std::to_string(*x) : "na"; };
    for (std::size_t i = 0; i < kPreflightExecutions; ++i) {
      const auto x = tight();
      if (!x.error.empty() || x.units.size() != 1) {
        error = x.error.empty() ? "expected one unit" : x.error;
        break;
      }
      const RunTimes& t = x.units.front();
      if (t.runs.size() != 2 || !t.runs[0].empty || !select(t.runs[1])) {
        error = "missing empty or filter bracket";
        break;
      }
      const auto h = t.handover_ns, empty = t.runs[0].measured_ns, work = t.runs[1].measured_ns;
      table.push_back(fmt_line("calibrate-filter preflight sample=%zu handover_ns=%s empty_ns=%s work_ns=%s", i,
                               ns(h).c_str(), ns(empty).c_str(), ns(work).c_str()));
      if (h && empty && work) samples.push_back({*h, *empty, *work});
    }
    for (const auto& line : table) note(line);
    const auto v = judge_preflight(samples);
    preflight_spread_ns = v.work_spread_ns;
    if (samples.size() != kPreflightExecutions)
      note(fmt_line("calibrate-filter preflight verdict=sample-count shape=grow.80x2.r3 K=1 answered=%zu/%zu",
                    samples.size(), kPreflightExecutions));
    else
      note(fmt_line("calibrate-filter preflight verdict=%s shape=grow.80x2.r3 K=1 floor_ns=%.0f within_20us=%zu/%zu "
                    "required=95%% empty_median_ns=%.1f required_lt_ns=10000", v.verdict.c_str(), double(v.floor_ns),
                    v.within, samples.size(), v.empty_median_ns));
    if (cfg.preflight_only || v.verdict != "pass") {
      report_handovers();
      if (!error.empty()) ADD_FAILURE() << "preflight: " << error;
      if (cfg.preflight_only) {
        if (error.empty()) pairs();
      } else {
        std::string e;
        if (record.is_open() && !record.close(&e, ArtifactRefusal{"after", "preflight", v.verdict}))
          ADD_FAILURE() << "calibrate-filter: " << e;
        ADD_FAILURE() << "calibrate-filter: refused after preflight: " << v.verdict << "; nothing fitted";
      }
      return out;
    }
  }
  const auto measure = [&](const std::string& shape, bool equal_chunks, std::uint32_t radius, const ChunkRun& c, std::uint32_t pass) {
    if (!ceiling.empty()) return;
    const ChunkKernels* k = kernels_for(radius, c.chunks);
    if (!k) return;
    // Persist this choice on every shape, including tiny ones: K=128 extends the range but neither
    // its empty bracket nor its work median may influence B, at this sitting or in a CPU refit.
    const bool growing = equal_chunks && c.chunks != 128;
    SweepPoint p = measure_point(dev, once_for(k, c, name_of(shape, c.chunks, "pass" + std::to_string(pass))),
                                 std::uint64_t(c.chunks) * c.rows, c.chunks, pass,
                                 PointShape{shape, growing, RunGranularity::Node, select});
    EXPECT_EQ(p.refusal, "") << "calibrate-filter: a point not measured";
    std::printf("calibrate-filter point shape=%s growing=%d radius=%u width=%u rows=%u chunks=%u pass=%u median_ps=%s "
                "empty_median_ps=%s samples_ns=%s empty_samples_ns=%s dispatches=%s commits=%u refusal=%s\n",
                shape.c_str(), growing ? 1 : 0, radius, c.width, c.rows, c.chunks, pass,
                p.median_ps ? std::to_string(*p.median_ps).c_str() : "na",
                p.empty_median_ps ? std::to_string(*p.empty_median_ps).c_str() : "na", joined(p.samples_ns).c_str(),
                joined(p.empty_samples_ns).c_str(),
                joined(std::vector<std::uint64_t>(p.chunk_dispatches.begin(), p.chunk_dispatches.end())).c_str(), awake ? 7u : 5u,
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
  // Every growing chunk is the same size, and every split chunk is a subset of the raster at the
  // smallest K. Check that largest chunk alone against the single-dispatch ceiling, never a multi-chunk
  // total. Each default shape already measures K=1. A custom sweep missing it gets one diagnostic
  // (same stamp/commit cap as a point), outside the fit and before its first multi-chunk run.
  const auto guard = [&](const std::string& shape, std::uint32_t radius, std::uint32_t width,
                         std::uint32_t rows, const std::vector<std::uint32_t>& ks) {
    if (ks.empty() || has(ks, 1)) return true;
    const auto* k = kernels_for(radius, 1);
    if (!k) return false;
    // A split chunk uses a raster of its own height: identical taps per pixel, only clamped-halo locality differs.
    const auto x = once_for(k, {1, width, rows}, name_of(shape, 1, "ceiling"))();
    if (x.error.empty() && x.units.size() == 1)
      for (const auto& t : x.units.front().runs)
        if (select(t) && t.dispatches == 1 && t.measured_ns) {
          note(fmt_line("calibrate-filter ceiling diagnostic shape=%s rows=%u K=1 measured_ns=%.0f (not fitted)",
                        shape.c_str(), rows, double(*t.measured_ns)));
          return true;
        }
    ADD_FAILURE() << "calibrate-filter: " << shape << ": single-dispatch ceiling diagnostic failed: "
                  << (x.error.empty() ? "no answered single bracket" : x.error);
    return false;
  };
  for (std::uint32_t radius : every) {
    if (cfg.tiny && has(cfg.tiny_radii, radius)) {
      const auto [w, rows] = *cfg.tiny;
      if (!guard(grow_name(w, rows, radius), radius, w, rows, cfg.tiny_k)) return out;
    }
    if (!has(cfg.radii, radius)) continue;
    for (const auto [w, rows] : cfg.growing)
      if (!guard(grow_name(w, rows, radius), radius, w, rows, cfg.growing_k)) return out;
    for (const auto [w, h] : cfg.split) {
      std::uint32_t largest = 0;
      for (const auto k : cfg.split_k)
        if (k && h % k == 0) largest = std::max(largest, h / k);
      if (largest && !guard(split_name(w, h, radius), radius, w, largest, cfg.split_k)) return out;
    }
  }
  for (std::uint32_t pass = 0; pass < cfg.passes; ++pass)
    for (std::uint32_t radius : every) {
      if (cfg.tiny && has(cfg.tiny_radii, radius))
        for (std::uint32_t k : cfg.tiny_k)
          measure(grow_name(cfg.tiny->first, cfg.tiny->second, radius), true, radius, ChunkRun{k, cfg.tiny->first, cfg.tiny->second},
                  pass);
      if (!has(cfg.radii, radius)) continue;
      for (const auto [width, rows] : cfg.growing)
        for (std::uint32_t k : cfg.growing_k)
          measure(grow_name(width, rows, radius), true, radius, ChunkRun{k, width, rows}, pass);
      for (const auto [width, height] : cfg.split)
        for (std::uint32_t k : cfg.split_k) {
          if (height % k) {
            ADD_FAILURE() << "calibrate-filter: " << height << " rows do not split into " << k << " equal chunks";
            continue;
          }
          measure(split_name(width, height, radius), false, radius, ChunkRun{k, width, height / k}, pass);
        }
    }
  if (!ceiling.empty()) return out;
  // Stage order: no GPU work between the last sweep point and the seal. Everything after the seal
  // appends, so a stop during either check leaves a readable sweep but never an unchecked Calibrated row.
  std::printf("calibrate-filter row verdict: pending\n");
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
  report_handovers();
  out.fits = fit_filter_points(out.points, cfg.run_id, dev.deviceClass(), /*defer_checks=*/true, preflight_spread_ns);
  production_chain_check(base, awake ? &*awake : nullptr, out);
  finish_filter_checks(out, ended ? &record : nullptr);
  for (const auto& failure : out.checks.failures) note("calibrate-filter row failed: " + failure);
  if (awake) pairs();
  if (cold_report) cold_report();
  std::printf("calibrate-filter done points=%zu measurement=%s\n", out.points.size(), out.measured ? "yes" : "no");
  return out;
}

}  // namespace palladion::graph::check
