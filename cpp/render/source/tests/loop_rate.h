// On-demand raw route. No instrumentation of the loop on the throughput arm.
#pragma once
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <utility>

#include "fixed_store.h"
#include "rate.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/loop/tally_view.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/source/package.h"

namespace palladion::render::source::rate {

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
  std::vector<gpu::Serial> serials;
  if (mode == "profile")
    options.onSubmitted = [&](gpu::Serial serial, const auto&) { serials.push_back(serial); };
  loop::Engine engine(device, options);
  auto submit = [&](std::uint32_t id, std::uint32_t start, std::uint32_t n, Capture& capture) {
    loop::EngineJob job = base;
    job.spec.id = id;
    job.spec.window = window;
    job.spec.streams.at(0).positions = n;
    job.source = source(start, n);
    media::LoopRawSinkOptions raw;
    raw.format = format;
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
  const auto before = counts();
  serials.clear();
  submit(2, first, count, measured);
  const auto after = counts();
  if (after.loadPauses) throw std::runtime_error("load guard interrupted measurement");
  measured.write(output, mode, arm, scene->package_hash().hex(), device.facts().adapter, window, options.poolThreads,
                 busy(device, serials), after.retries - before.retries);
}

}  // namespace palladion::render::source::rate
