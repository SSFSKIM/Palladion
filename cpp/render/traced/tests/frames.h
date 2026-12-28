// A package's frames with all of their light, through the frame loop: for the tests and for pld-traced-frames.
#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <vector>

#include "palladion/graph/preset.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/source/sums.h"
#include "palladion/render/traced/traced.h"

namespace palladion::render::traced::test {

struct FramesAsk {
  std::uint32_t width = 480, height = 270, steps = 1;
  Enough enough{0, 64};  // false: drawn as every other frame is, without this light
  float angle = 180;  // of the shutter, where it has steps
  std::uint32_t at_once = 0;  // not 0: each frame's first so many sums as one work, and not one after another (source/sums.h)
  loop::Class cls = loop::Class::Master;
  std::function<void(std::uint32_t at, std::span<const std::uint8_t> rgba)> deliver;
  std::function<void(std::uint32_t at, const State&)> heard;  // of each sum on the way
};
struct FramesMade {
  std::string failure;          // "" where all came out
  double seconds = 0;
  std::vector<ir::Hash> bytes;  // of each frame
  std::vector<State> states;    // and of its sum, where it was made one after another
};

/// Sums on a device that runs no kernel (cpp/gpu/testkit's trace device, whose refusals are what counts there): it tells zeros of each,
/// and none would ever be good enough. Here the fifth of every frame is.
class Answered final : public loop::JobSource {
 public:
  explicit Answered(std::shared_ptr<source::SumsSource> of) : of_(std::move(of)) {}
  std::shared_ptr<const loop::Described> describe(std::uint32_t stream, std::uint32_t pos) override { return of_->describe(stream, pos); }
  std::uint32_t frames(std::uint32_t stream, std::uint32_t pos) const override { return of_->frames(stream, pos); }
  void told(std::uint32_t stream, std::uint32_t pos, std::span<const std::byte>) override {
    constexpr float kMany = 1e9f;
    const State::After poor{kMany, 0}, good{0, kMany}, after[]{poor, poor, poor, poor, good, good};
    State state;
    state.samples = kMany, state.places = 1, state.parts = std::uint32_t(std::size(after));
    std::vector<std::byte> words(told_bytes(state.parts));
    std::memcpy(words.data(), &state, sizeof state), std::memcpy(words.data() + sizeof state, after, sizeof after);
    of_->told(stream, pos, words);
  }

 private:
  const std::shared_ptr<source::SumsSource> of_;
};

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
          sums += is_sum(kind), of += (of.back() == '[' ? "" : " ") + kind.substr(kind.find('.') + 1);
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
    if (workers_->brought.shaders) job.registry = source::add_shaders(*job.registry, workers_->brought.shaders);
    job.preset = source::make_preset("preview", *job.registry, device_, [&](schema::PresetT& preset) {
      auto& s = *preset.settings;
      s.output_width = ask.width, s.output_height = ask.height, s.shutter_steps = ask.steps;
      if (ask.steps > 1) s.shutter_angle = ask.angle;
      if (parts.formulas && std::ranges::any_of(parts.formulas->surfaces(), [](const auto& f) { return f.error.empty() && !f.tape_error.empty(); })) {  // as the daemon has it
        s.expr_evaluator = schema::ExprEvaluator::Kernel;
        for (auto& line : preset.class_preferences)
          if (line->implementations == std::vector{std::string(graph::expr_group(schema::ExprEvaluator::Tape))}) line->implementations = {std::string(graph::expr_group(s.expr_evaluator))};
      }
    });
    // What a frame waits for comes first: a machine that has none of them compiles all for ten minutes, in 25 GB of its memory.
    job.pipelines = pipelines_ = source::begin_pipelines(*job.registry, *job.preset, device_, pipelines_.get(), 2);
    job.renderEpoch = source::render_epoch(ir::blake3(std::span<const std::uint8_t>()), *job.registry, device_);
    // A source of sums asks for them while the job runs.
    const auto of = [this, frames, registry = job.registry, preset = job.preset, plans = source::plans_of_sums()](std::uint32_t sums) -> std::shared_ptr<loop::JobSource> {
      graph::TodayRoots roots{{graph::OutputKind::Rgba8}};
      roots.sums = sums;
      return std::make_shared<source::PackageSource>(workers_, frames, registry, preset, engine_->residents(), roots, source::ViewBounds::Whole, source::Positions::Frames, std::span<const ir::Hash>{}, kept_, sums ? plans : plans_);
    };
    std::shared_ptr<source::SumsSource> sums;
    if (ask.enough && !ask.at_once) {
      const auto standing = [this, preset = job.preset, registry = job.registry, epoch = job.renderEpoch](const loop::Described& d) { return engine_->standing(d, *preset, *registry, epoch); };
      sums = std::make_shared<source::SumsSource>(source::SumsSource::With{
          .of = of, .has = std::vector<bool>(frames.size(), true), .enough = ask.enough, .most = most_sums(ask.width, ask.height, 1 << 20), .standing = standing, .heard = ask.heard});
      job.spec.streams.push_back({sums->positions(), 0});
      job.spec.streams[0].open = true;
      job.spec.window = at_once(ask.width, ask.height, device_.derivedBudget().limit());
      if (!job.spec.window) {
        made.failure = "the store of products has no room for the sums of such a picture";
        return;
      }
      job.source = sums;
      if (device_.facts().adapter.starts_with("trace ")) job.source = std::make_shared<Answered>(sums);
    } else {
      job.spec.streams.push_back({std::uint32_t(frames.size()), 0});
      job.source = of(ask.enough ? ask.at_once : 0);
    }
    media::LoopRawSinkOptions raw;
    raw.format = {ask.width, ask.height, {60, 1}};
    raw.deliver = [&made, deliver = ask.deliver, sums](std::uint32_t at, std::span<const std::uint8_t> b) {
      if (at < made.bytes.size()) made.bytes[at] = ir::blake3(b);
      if (sums) made.states.push_back(sums->state(at).value_or(State{}));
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
    if (sums) sums->begin([this, id](loop::StreamMore more) { engine_->extend(id, 0, std::move(more)); });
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
