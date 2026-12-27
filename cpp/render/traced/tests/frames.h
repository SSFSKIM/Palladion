// A package's frames with all of their light, through the frame loop: for the tests and for pld-traced-frames.
#pragma once
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <vector>

#include "palladion/media/loop_sinks.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/source/sums.h"
#include "palladion/render/traced/traced.h"

namespace palladion::render::traced::test {

struct FramesAsk {
  std::uint32_t width = 480, height = 270, samples = 64, steps = 1;  // samples: 0: drawn as every other frame is, without this light
  float angle = 180;  // of the shutter, where it has steps
  std::uint32_t part = 0;  // sums a part; 0: as many as the engine takes
  bool in_parts = true;  // each frame's sum part by part (source/sums.h), or as one work
  loop::Class cls = loop::Class::Master;
  std::function<void(std::uint32_t at, std::span<const std::uint8_t> rgba)> deliver;
};
struct FramesMade {
  std::string failure;          // "" where all came out
  double seconds = 0;
  std::vector<ir::Hash> bytes;  // of each frame
};

inline std::vector<std::uint32_t> ends_of(const FramesAsk& ask) {
  if (!ask.in_parts) return {~0u};
  std::vector<std::uint32_t> out = parts_of(ask.width, ask.height, ask.samples);
  if (!ask.part) return out;
  const std::uint32_t all = out.back();
  out.clear();
  for (std::uint32_t n = ask.part; n < all; n += ask.part) out.push_back(n);
  out.push_back(all);
  return out;
}

/// An engine and what its jobs share.
class Frames {
 public:
  Frames(gpu::Device& device, std::shared_ptr<source::SceneWorkers> workers, const std::function<void(loop::EngineOptions&)>& with = {})
      : device_(device), workers_(std::move(workers)) {
    loop::EngineOptions options;
    const char* tell = std::getenv("PLD_TRACED_ATTEMPTS");
    options.onInstance = [this, tell](loop::JobId job, std::uint32_t at, bool again, const graph::Instance& i) {
      std::string of;
      std::uint32_t sums = 0;
      for (const graph::Unit& u : i.units) {
        of += " [";
        for (const std::uint32_t w : u.works) {
          const std::string kind = i.works[w].nodes.empty() ? "-" : i.works[w].nodes[0]->kind->id;
          sums += kind == kLightSum, of += (of.back() == '[' ? "" : " ") + kind.substr(kind.find('.') + 1);
        }
        of += "]";
      }
      {
        std::lock_guard l(m_);
        sums_[job][at] = sums;
      }
      if (on_sums && sums) on_sums(job, at);
      if (!tell) return;
      std::fprintf(stderr, "job %llu, position %u%s:%s\n", static_cast<unsigned long long>(job), at, again ? " again" : "", of.c_str());
      if (*tell == '2') std::fprintf(stderr, "%s\n", i.print().c_str());
    };
    if (with) with(options);
    engine_ = std::make_unique<loop::Engine>(device, std::move(options));
  }
  ~Frames() { engine_->settle(std::chrono::seconds(60)); }
  loop::Engine& engine() { return *engine_; }
  /// How many sums the job's positions made so far, each by its last instance.
  std::uint32_t sums(loop::JobId id) {
    std::lock_guard l(m_);
    std::uint32_t n = 0;
    for (const auto& [at, sums] : sums_[id]) n += sums;
    return n;
  }
  std::function<void(loop::JobId, std::uint32_t at)> on_sums;  // as an attempt that makes some is ready to; set before the first job

  /// `made` lives until `end`.
  void begin(loop::JobId id, const std::vector<std::int64_t>& frames, const FramesAsk& ask, FramesMade& made) {
    made = {};
    made.bytes.resize(frames.size());
    source::Parts parts;
    parts.rays = parts.traced = true, parts.rows = workers_->brought.rows;
    parts.formulas = workers_->brought.formulas;
    loop::EngineJob job;
    job.registry = source::make_registry(device_.deviceClass(), parts);
    if (workers_->brought.finish) job.registry = source::add_finish(*job.registry);
    if (parts.formulas) job.registry = source::add_kernels(*job.registry, parts.formulas);
    job.preset = source::make_preset("preview", *job.registry, device_, [&](schema::PresetT& preset) {
      auto& s = *preset.settings;
      s.output_width = ask.width, s.output_height = ask.height, s.shutter_steps = ask.steps;
      if (ask.steps > 1) s.shutter_angle = ask.angle;
    });
    // What a frame waits for comes first: a machine that has none of them compiles all for ten minutes, in 25 GB of its memory.
    job.pipelines = pipelines_ = source::begin_pipelines(*job.registry, *job.preset, device_, pipelines_.get(), 2);
    job.renderEpoch = source::render_epoch(ir::blake3(std::span<const std::uint8_t>()), *job.registry, device_);
    // A source of sums asks for them while the job runs.
    const auto of = [this, frames, samples = ask.samples, registry = job.registry, preset = job.preset](std::uint32_t sums) -> std::shared_ptr<loop::JobSource> {
      graph::TodayRoots roots{{graph::OutputKind::Rgba8}};
      roots.samples = samples, roots.sums = sums;
      return std::make_shared<source::PackageSource>(workers_, frames, registry, preset, engine_->residents(), roots, source::ViewBounds::Whole, source::Positions::Frames, std::span<const ir::Hash>{}, kept_, samples ? nullptr : plans_);
    };
    if (ask.samples) {
      const auto standing = [this, preset = job.preset, registry = job.registry, epoch = job.renderEpoch](const loop::Described& d) { return engine_->standing(d, *preset, *registry, epoch); };
      const auto source = std::make_shared<source::SumsSource>(source::SumsSource::With{
          .of = of, .ends = ends_of(ask), .has = std::vector<bool>(frames.size(), true), .standing = standing});
      job.spec.streams.push_back({source->positions(), 0});
      job.spec.window = at_once(ask.width, ask.height, device_.derivedBudget().limit());
      if (ask.in_parts && !job.spec.window) {
        made.failure = "the store of products has no room for the sums of such a picture";
        return;
      }
      job.source = source;
    } else {
      job.spec.streams.push_back({std::uint32_t(frames.size()), 0});
      job.source = of(~0u);
    }
    media::LoopRawSinkOptions raw;
    raw.format = {ask.width, ask.height, {60, 1}};
    raw.deliver = [&made, deliver = ask.deliver](std::uint32_t at, std::span<const std::uint8_t> b) {
      if (at < made.bytes.size()) made.bytes[at] = ir::blake3(b);
      if (deliver) deliver(at, b);
      return true;
    };
    auto sink = media::createLoopRawSink(raw, &made.failure);
    if (!sink) return;
    made.failure.clear();
    job.spec.id = id, job.spec.cls = ask.cls;
    job.sinks.push_back(std::move(sink));
    begun_[id] = std::chrono::steady_clock::now();
    engine_->add(std::move(job));
  }
  void end(loop::JobId id, FramesMade& made) {
    if (!made.failure.empty()) return;
    if (!engine_->wait(id, std::chrono::hours(1)) || !engine_->settle(id, std::chrono::seconds(60))) {
      std::fprintf(stderr, "the job did not end\n");
      std::_Exit(2);
    }
    made.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begun_[id]).count();
    if (engine_->failure(id) != loop::Failure::None) made.failure = engine_->failureText(id), made.failure += made.failure.empty() ? "it was stopped" : "";
  }
  FramesMade draw(loop::JobId id, const std::vector<std::int64_t>& frames, const FramesAsk& ask) {
    FramesMade made;
    begin(id, frames, ask, made), end(id, made);
    return made;
  }

 private:
  gpu::Device& device_;
  const std::shared_ptr<source::SceneWorkers> workers_;
  const source::OverlayStores kept_ = source::OverlayStores::make();
  const std::shared_ptr<graph::PlanMemo> plans_ = std::make_shared<graph::PlanMemo>();
  std::map<loop::JobId, std::chrono::steady_clock::time_point> begun_;
  std::mutex m_;
  std::map<loop::JobId, std::map<std::uint32_t, std::uint32_t>> sums_;  // by position
  std::shared_ptr<const graph::Pipelines> pipelines_;  // of the job before
  std::unique_ptr<loop::Engine> engine_;
};

inline FramesMade make_frames(gpu::Device& device, const std::shared_ptr<source::SceneWorkers>& workers, const std::vector<std::int64_t>& frames, const FramesAsk& ask) {
  return Frames(device, workers).draw(1, frames, ask);
}

}  // namespace palladion::render::traced::test
