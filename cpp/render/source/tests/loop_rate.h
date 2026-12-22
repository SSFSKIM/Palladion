// On-demand raw route. No instrumentation of the loop on the throughput arm.
#pragma once
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <numeric>
#include <set>
#include <sstream>
#include <stdexcept>
#include <optional>
#include <utility>

#include "fixed_store.h"
#include "rate.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/loop/tally_view.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/source/package.h"

namespace palladion::render::source::rate {

inline constexpr std::uint32_t kLongEnds = 500;  // frames compared at each end of the long job

// #636 makes register_composite take a second, defaulted ViewReads.
// Refuse the opt-in arm on older builds instead of reporting a no-op.
template<class... Args>
void active_tiles(graph::Registry& r, void (*registration)(graph::Registry&, Args...)) {
  if constexpr (sizeof...(Args) == 1)
    registration(r, Args::ActiveTiles...);
  else
    throw std::runtime_error("regions requires the #636 composite and graph support");
}

inline std::uint64_t busy(gpu::Device& device, const std::vector<gpu::Serial>& serials) {
  std::vector<std::pair<std::uint64_t, std::uint64_t>> spans;
  for (const auto serial : serials) {
    // After settle, outside the timed interval. Missing (including expired)
    // brackets invalidate a profile rather than counting as zero.
    const auto c = device.wait(serial);
    if (c.outcome != gpu::Outcome::Completed || !c.gpuStartNs || c.gpuEndNs <= c.gpuStartNs)
      throw std::runtime_error("missing submission GPU interval");
    spans.emplace_back(c.gpuStartNs, c.gpuEndNs);
  }
  std::sort(spans.begin(), spans.end());
  std::uint64_t end = 0, total = 0;
  for (auto [a, b] : spans) {
    if (b > end) total += b - std::max(a, end);
    end = std::max(end, b);
  }
  return total;
}

// What the frames of one job were made of, read through the engine's test hooks. Only in the
// untimed verify and the separate profile: a rate run installs none of it.
class Facts {
 public:
  Facts(gpu::Device& device, loop::EngineOptions& options, bool serials) : device_(device) {
    // The production choice, returned unchanged: this hook is where the loop shows the unit that holds the output.
    options.heldSlotOf = [this](const graph::Unit& unit, std::uint32_t chosen) {
      std::lock_guard l(m_);
      if (unit.continues) return chosen;  // a retry's rerun, not the frame's shape
      ++outputs_;
      least_ = std::min(least_, unit.recycling.views);
      most_ = std::max(most_, unit.recycling.views);
      if (declined_.empty()) declined_ = unit.recycling.declined;
      count_needed(unit);
      return chosen;
    };
    options.onSubmitted = [this, serials](gpu::Serial serial, const std::vector<loop::SubmittedSegment>& segments) {
      std::uint32_t live = 0;
      engine_->read([&](const loop::Core& core) { live = core.liveAttempts(); });
      std::lock_guard l(m_);
      if (serials) serials_.push_back(serial);
      for (const auto& s : segments)
        if (!s.round) units_[s.pos][s.att].insert(s.unit);
      live_ = std::max(live_, live);
      ++submissions_, liveSum_ += live;
      frame_ = std::max(frame_, device_.frameBudget().used());
      derived_ = std::max(derived_, device_.derivedBudget().used());
    };
  }
  void attach(loop::Engine& engine) { engine_ = &engine; }
  void clear() {
    std::lock_guard l(m_);
    units_.clear(), needed_.clear(), serials_.clear(), declined_.clear();
    outputs_ = most_ = live_ = 0, least_ = UINT32_MAX;
    submissions_ = liveSum_ = frame_ = derived_ = 0;
  }
  std::uint64_t peakFrame() const { return frame_; }
  const std::vector<gpu::Serial>& serials() const { return serials_; }
  std::string json(std::uint32_t count, std::uint64_t alone) const {
    std::size_t fewest = SIZE_MAX, most = 0;
    for (const auto& [pos, attempts] : units_) {
      const auto n = attempts.rbegin()->second.size();  // the latest attempt: the one that delivered
      fewest = std::min(fewest, n), most = std::max(most, n);
    }
    if (units_.size() != count || outputs_ < count) throw std::runtime_error("a delivered frame was not observed");
    std::ostringstream o;
    o << ",\"units\":[" << fewest << ',' << most << "],\"recycled_views\":[" << least_ << ',' << most_
      << "],\"recycling_declined\":" << std::quoted(declined_) << ",\"needed\":{";
    const char* comma = "";
    for (const auto& [verdict, n] : needed_) o << std::exchange(comma, ",") << std::quoted(verdict) << ':' << n;
    o << "},\"live_frames\":{\"peak\":" << live_ << ",\"mean\":" << double(liveSum_) / double(submissions_)
      << "},\"peak_frame_bytes\":" << frame_ << ",\"peak_store_bytes\":" << derived_
      << ",\"one_frame_bytes\":" << alone;
    return o.str();
  }

 private:
  // #636's graph work adds Unit::needed; an older build reports no verdicts.
  template <class Unit>
  void count_needed(const Unit& unit) {
    if constexpr (requires { unit.needed; })
      for (const auto& in : unit.needed) ++needed_[name(in.verdict)];
  }

  gpu::Device& device_;
  loop::Engine* engine_ = nullptr;
  std::mutex m_;
  std::map<std::uint32_t, std::map<loop::AttemptId, std::set<std::uint32_t>>> units_;
  std::map<std::string, std::uint64_t> needed_;
  std::vector<gpu::Serial> serials_;
  std::string declined_;
  std::uint32_t outputs_ = 0, least_ = UINT32_MAX, most_ = 0, live_ = 0;
  std::uint64_t submissions_ = 0, liveSum_ = 0, frame_ = 0, derived_ = 0;
};

// CPU time of the engine's own threads: all but those alive before it. Linux only; for the long job.
class EngineThreads {
 public:
  EngineThreads() {
    each([&](const std::string& id, std::uint64_t) { before_.insert(id); });
    if (before_.empty()) throw std::runtime_error("the long job needs Linux's per-thread clocks");
  }
  std::uint64_t ns() const {
    std::uint64_t total = 0;
    each([&](const std::string& id, std::uint64_t t) { total += before_.contains(id) ? 0 : t; });
    return total;
  }

 private:
  template <class F>
  static void each(F&& f) {
    std::error_code ignored;
    for (const auto& task : std::filesystem::directory_iterator("/proc/self/task", ignored)) {
      std::uint64_t t = 0;
      if (std::ifstream(task.path() / "schedstat") >> t) f(task.path().filename().string(), t);
    }
  }
  std::set<std::string> before_;
};

inline void run(gpu::Device& device, loop::EngineJob base, const std::shared_ptr<const scene::OpenedScene>& scene,
                std::uint32_t first, const media::VideoFormat& format, const std::filesystem::path& output,
                std::string_view mode, std::string_view arm) {
  constexpr std::uint32_t warm = 6, window = 3;
  if (first < warm) throw std::invalid_argument("need six preceding warm frames");
  const auto count = base.spec.streams.at(0).positions;
  auto store = std::make_shared<test::FixedStore>(device);
  auto workers = std::make_shared<SceneWorkers>(scene);
  auto source = [&](std::uint32_t start, std::uint32_t n) {
    std::vector<std::int64_t> frames(n);
    std::iota(frames.begin(), frames.end(), std::int64_t(start));
    return std::make_shared<PackageSource>(workers, std::move(frames), base.registry, base.preset, store,
        graph::TodayRoots{{graph::OutputKind::Rgba8}}, arm == "regions" ? ViewBounds::Swept : ViewBounds::Whole);
  };
  {
    auto preload = source(first - warm, warm + count);
    std::uint32_t local = 0, single = 0;
    for (std::uint32_t i = 0; i < warm + count; ++i) {
      auto frame = preload->describe(0, i);
      if (!frame->refusal.empty()) throw std::runtime_error(frame->refusal);
      if (i >= warm) {
        local += frame->context->local();
        single += frame->context->single_run();
      }
    }
    std::cerr << arm << " preflight: " << count << " frames, local folds=" << local
              << " single-run folds=" << single << '\n';
  }
  loop::EngineOptions options;
  options.core.residentLimit = store->seal();
  std::optional<Facts> facts;
  if (mode == "verify" || mode == "profile") facts.emplace(device, options, mode == "profile");
  std::optional<EngineThreads> threads;
  if (mode == "long") threads.emplace();
  std::vector<std::uint64_t> cpuAt;  // the long job's: as its first and last 500 frames begin and end
  loop::Engine engine(device, options);
  if (facts) facts->attach(engine);
  auto submit = [&](std::uint32_t id, std::uint32_t start, std::uint32_t n, Capture& capture, std::uint32_t inFlight = window) {
    loop::EngineJob job = base;
    job.spec.id = id;
    job.spec.window = inFlight;
    job.spec.streams.at(0).positions = n;
    job.source = source(start, n);
    media::LoopRawSinkOptions raw;
    raw.format = format;
    if (threads)
      raw.deliver = [&, n](auto pos, auto bytes) {
        if (n == count && (pos == 0 || pos == kLongEnds || pos == n - 1 - kLongEnds || pos == n - 1))
          cpuAt.push_back(threads->ns());
        return capture.deliver(pos, bytes);
      };
    else
      raw.deliver = [&capture](auto pos, auto bytes) { return capture.deliver(pos, bytes); };
    std::string why;
    auto sink = media::createLoopRawSink(raw, &why);
    if (!sink) throw std::runtime_error(why);
    job.sinks.push_back(sink);
    capture.start();
    engine.add(std::move(job));
    // The job ends once its sink has finished: stop the clocks there, not at settle's 1 ms poll.
    // Settle before anything can throw, so the engine is never torn down with callbacks outstanding.
    const bool ended = engine.wait(id, std::chrono::seconds(300));
    capture.stop();
    if (!ended || !engine.settle(std::chrono::seconds(300))) {
      std::cerr << "rate job did not end and settle; no rate recorded\n";
      std::_Exit(2);
    }
    if (engine.failure(id) != loop::Failure::None) throw std::runtime_error(engine.failureText(id));
    capture.check();
    if (device.errorCount() || sink->finish() != n) throw std::runtime_error("unclean raw delivery");
  };
  auto counts = [&] {
    loop::CoreCounters c;
    engine.read([&](const loop::Core& core) { c = loop::counters(core); });
    return c;
  };
  Capture measured(count, format.width, format.height, mode != "verify");
  Capture priming(warm, format.width, format.height, false);
  submit(1, first - warm, warm, priming);
  // One frame by itself, after one that teaches the capacities: what a frame is charged with no other in flight.
  std::uint64_t alone = 0;
  if (mode == "verify" && first >= warm + 2) {
    for (std::uint32_t k : {2u, 1u}) {
      Capture one(1, format.width, format.height, false);
      facts->clear();
      submit(2 + k, first - warm - k, 1, one, 1);
    }
    alone = facts->peakFrame();
  }
  const auto before = counts();
  if (facts) facts->clear();
  submit(2, first, count, measured);
  const auto after = counts();
  if (after.loadPauses) throw std::runtime_error("load guard interrupted measurement");
  std::string extra;
  if (facts) extra = facts->json(count, alone);
  if (threads) {
    if (cpuAt.size() != 4) throw std::runtime_error("missing engine CPU samples");
    std::ostringstream o;
    o << ",\"engine_cpu_ns\":[" << cpuAt[0] << ',' << cpuAt[1] << ',' << cpuAt[2] << ',' << cpuAt[3] << ']';
    extra = o.str();
  }
  measured.write(output, mode, arm, scene->package_hash().hex(), device.facts().adapter, window, options.poolThreads,
                 facts ? busy(device, facts->serials()) : 0, after.retries - before.retries, extra);
}

}  // namespace palladion::render::source::rate
