// A whole 2D video on the new core, as raw RGBA8 in memory: the third row of video.py. See video.md.
#include <algorithm>
#include <charconv>
#include <deque>
#include <filesystem>
#include <iostream>
#include <map>
#include <mutex>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "fixed_store.h"
#include "loop_rate.h"
#include "loop_threads.h"
#include "palladion/eval/scene.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/key.h"
#include "palladion/ir/container.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/overlay2d/frame_data.h"
#include "palladion/render/overlay2d/node.h"
#include "palladion/render/source/package.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/math_identity.h"
#include "pixels.h"

namespace {
using namespace palladion;
using namespace palladion::render;
using namespace std::chrono_literals;
namespace rate = source::rate;
using U = std::uint32_t;

constexpr U kRing = 16;  // frames kept, as in today's renderer's rows

void require(bool ok, const std::string& message) {
  if (!ok) throw std::runtime_error(message);
}

U number(std::string_view s) {
  U n = 0;
  auto [p, error] = std::from_chars(s.begin(), s.end(), n);
  require(error == std::errc{} && p == s.end() && n, "invalid number: " + std::string(s));
  return n;
}

// Counts the overlay sections the node built, as each frame is delivered: a frame whose section is already
// published builds none. Only in the validated run.
class Counted final : public loop::JobSource {
 public:
  explicit Counted(std::shared_ptr<loop::JobSource> source) : source_(std::move(source)) {}
  std::shared_ptr<const loop::Described> describe(U stream, U pos) override {
    auto frame = source_->describe(stream, pos);
    if (frame && frame->refusal.empty()) {
      std::lock_guard l(m_);
      frames_[pos] = frame->context;
    }
    return frame;
  }
  void delivered(U pos) {
    std::lock_guard l(m_);
    const auto frame = frames_.extract(pos);
    if (frame && frame.mapped()->producers.overlay) builds_ += frame.mapped()->producers.overlay->counters().strip_builds;
  }
  std::uint64_t builds() const { return builds_; }

 private:
  std::shared_ptr<loop::JobSource> source_;
  std::mutex m_;
  std::map<U, std::shared_ptr<const regions::FrameContext>> frames_;
  std::uint64_t builds_ = 0;
};

// GPU time by node, from the graph's own timestamps (its tuning `timed`, which runs each unit in program order, so the
// total is not a production frame's). The unit with the output is named by its passes' labels; one that publishes a
// product has only that product's node in it.
class PassTimes {
 public:
  explicit PassTimes(gpu::Device& device) : device_(device) {}
  // After Facts, whose hooks it calls.
  void hook(loop::EngineOptions& options) {
    options.heldSlotOf = [this, before = std::move(options.heldSlotOf)](const graph::Unit& unit, U chosen) {
      std::vector<Bracket> found;
      std::optional<U> open;
      std::string name;
      for (U p = 0; p < unit.passes.size(); ++p) {
        if (unit.passes[p].kind == graph::PassSite::Kind::Work) {
          if (open && name.empty()) name = unit.labels.passes.at(p);
        } else if (unit.passes[p].kind == graph::PassSite::Kind::Timestamp) {
          if (open) found.push_back({*std::exchange(open, std::nullopt), p, std::exchange(name, {})});
          else open = p;
        }
      }
      {
        std::lock_guard l(m_);
        shown_[std::this_thread::get_id()] = std::move(found);
      }
      return before(unit, chosen);
    };
    options.onOutputSlots = [this, before = std::move(options.onOutputSlots)](loop::AttemptId att, U round, const auto& s) {
      {
        std::lock_guard l(m_);
        if (auto shown = shown_.extract(std::this_thread::get_id())) brackets_[att] = std::move(shown.mapped());
      }
      before(att, round, s);
    };
    options.onSubmitted = [this, before = std::move(options.onSubmitted)](gpu::Serial serial, const auto& segments) {
      before(serial, segments);
      std::lock_guard l(m_);
      for (const auto& s : segments) {
        if (s.segment) continue;
        auto named = s.producer ? decltype(brackets_)::node_type{} : brackets_.extract(s.att);
        waiting_.push_back({serial, s.pos, s.recording, named ? std::move(named.mapped()) : std::vector<Bracket>{}});
      }
      if (waiting_.size() >= 256) read(128);
    };
  }
  void clear() {
    std::lock_guard l(m_);
    waiting_.clear(), spent_.clear();
  }
  // Once settled: per node, each frame's nanoseconds, 0 where it did not run.
  std::string json(U count) {
    std::lock_guard l(m_);
    read(0);
    require(!spent_.empty(), "no node was timed");
    std::string out = ",\"node_ns\":{";
    for (const auto& [name, frames] : spent_) {
      if (out.back() != '{') out += ',';
      out += "\"" + name + "\":[";
      for (U i = 0; i < count; ++i) {
        const auto it = frames.find(i);
        out += (i ? "," : "") + std::to_string(it == frames.end() ? 0 : it->second);
      }
      out += ']';
    }
    return out + "}";
  }

 private:
  struct Bracket {
    U open = 0, close = 0;
    std::string name;
  };
  struct Waiting {
    gpu::Serial serial;
    U pos;
    std::shared_ptr<gpu::Recording> recording;
    std::vector<Bracket> brackets;  // empty: a unit that publishes a product
  };
  void read(std::size_t keep) {
    for (; waiting_.size() > keep; waiting_.pop_front()) {
      auto& w = waiting_.front();
      device_.wait(w.serial);
      if (w.brackets.empty()) {
        std::optional<U> open;
        for (U p = 0; p < 256; ++p)
          if (w.recording->timestamp(p)) {
            if (open) w.brackets.push_back({*std::exchange(open, std::nullopt), p, "published product"});
            else open = p;
          }
      }
      for (const auto& b : w.brackets) {
        const auto from = w.recording->timestamp(b.open), to = w.recording->timestamp(b.close);
        require(from && to && *to != gpu::kTimestampNotYet && *to >= *from, "a node's timestamps are missing");
        spent_[b.name][w.pos] += *to - *from;
      }
    }
  }

  gpu::Device& device_;
  std::mutex m_;
  std::map<std::thread::id, std::vector<Bracket>> shown_;
  std::map<loop::AttemptId, std::vector<Bracket>> brackets_;
  std::deque<Waiting> waiting_;
  std::map<std::string, std::map<U, std::uint64_t>> spent_;
};

loop::EngineJob prepare(gpu::Device& d, const media::VideoFormat& format, const ir::Hash& build, bool passes) {
  loop::EngineJob job;
  graph::Registry registry;
  graph::register_today_kinds(registry);
  graph::register_engine_forms(registry);
  graph::register_graph_tuning(registry);
  view3d::register_view3d(registry);
  regions::register_composite(registry);
  overlay2d::register_overlay2d(registry);
  loop::register_output_kinds(registry);
  job.registry = registry.freeze();
  auto preset = graph::builtin_preset("preview", *job.registry).value();
  auto& settings = *preset.settings;
  settings.output_width = format.width;
  settings.output_height = format.height;
  settings.shutter_steps = 1;
  require(settings.samples_3d == 4 && settings.view_transform == "AgX" && settings.output_transform == "sRGB",
          "expected 4x AgX to sRGB");
  if (passes) {
    auto timed = std::make_unique<schema::TuningEntryT>();
    timed->name = "timed", timed->value = 1;
    if (!preset.tuning) preset.tuning = std::make_unique<schema::TuningT>();
    preset.tuning->entries.push_back(std::move(timed));
  }
  std::string why;
  auto resolved = graph::resolve_preset(preset, *job.registry, d.deviceClass(), d.facts(), &why);
  require(resolved.has_value(), why);
  job.preset = std::make_shared<const graph::ResolvedPreset>(std::move(*resolved));
  job.pipelines = graph::Pipelines::warm(*job.registry, d, nullptr, &why);
  require(job.pipelines != nullptr, why);
  job.renderEpoch = graph::render_epoch({build, job.registry->content_hash(), build,
                                         graph::device_fingerprint_hash(d.facts()), scene::math_library_identity()});
  return job;
}

void run(gpu::Device& device, const std::shared_ptr<const scene::OpenedScene>& scene, const media::VideoFormat& format,
         U count, const std::filesystem::path& output, const std::string& asked, const ir::Hash& build, U pool, U window, U queueMs,
         rate::Pixels* pixels) {
  const bool passes = asked == "passes";  // a profile that also times every node, and so runs in another order
  const std::string mode = passes ? "profile" : asked;
  const bool verify = mode == "verify", profile = mode == "profile";
  const loop::EngineJob base = prepare(device, format, build, passes);
  // Nothing in a 2D frame is resident. A shot with a mesh is refused by the mesh's name.
  auto store = std::make_shared<source::test::FixedStore>(device);
  auto workers = std::make_shared<source::SceneWorkers>(scene);

  loop::EngineOptions options;
  options.core.residentLimit = store->seal();
  options.poolThreads = pool;
  options.core.tq = std::uint64_t(queueMs) * 1'000'000;
  std::optional<rate::Facts> facts;
  std::optional<rate::GpuTimes> times;
  if (verify || profile) facts.emplace(device, options);
  if (profile) times.emplace(device), times->hook(options);
  std::optional<PassTimes> nodes;
  if (passes) nodes.emplace(device), nodes->hook(options);
  rate::LoopThreads threads;
  loop::Engine engine(device, options);
  threads.engine_made(options.poolThreads);
  if (facts) facts->attach(engine);

  rate::Used used;
  std::uint64_t builds = 0;
  auto submit = [&](U id, U n, rate::Capture& capture, bool measured) {
    loop::EngineJob job = base;
    job.spec.id = id;
    job.spec.window = window;
    job.spec.streams.push_back({n, 0});
    // The warm-up draws the video's own first frames. Under another epoch, so that it leaves none of their products.
    if (!measured) job.renderEpoch = ir::blake3(base.renderEpoch.bytes);
    std::vector<std::int64_t> frames(n);
    std::iota(frames.begin(), frames.end(), 0);
    job.source = std::make_shared<source::PackageSource>(workers, std::move(frames), base.registry, base.preset, store);
    std::shared_ptr<Counted> counted;
    if (verify) job.source = counted = std::make_shared<Counted>(job.source);
    media::LoopRawSinkOptions raw;
    raw.format = format;
    if (measured && profile)
      raw.deliver = [&](U pos, auto bytes) {
        if (!pos) rate::name_this_thread("stream");
        const bool ok = capture.deliver(pos, bytes);
        threads.sample(capture.copy_cpu());
        return ok;
      };
    else if (verify)
      raw.deliver = [&, counted](U pos, auto bytes) {
        counted->delivered(pos);
        return capture.deliver(pos, bytes) && (!measured || !pixels || pixels->frame(bytes));
      };
    else
      raw.deliver = [&](U pos, auto bytes) {
        if (!pos) rate::name_this_thread("stream");
        return capture.deliver(pos, bytes);
      };
    std::string why;
    auto sink = media::createLoopRawSink(raw, &why);
    require(sink != nullptr, why);
    job.sinks.push_back(sink);
    if (measured) rate::require_counting(), used.start();
    capture.start();
    engine.add(std::move(job));
    // Settle before anything can throw, so the engine is never torn down with callbacks outstanding.
    const bool done = engine.wait(id, 1700s);
    capture.stop();
    if (measured) used.stop();
    if (!done || !engine.settle(300s)) {
      std::cerr << "the video did not end and settle; nothing recorded\n";
      std::_Exit(2);
    }
    require(engine.failure(id) == loop::Failure::None, engine.failureText(id));
    capture.check();
    require(!device.errorCount() && sink->finish() == n, "unclean raw delivery");
    if (counted && measured) builds = counted->builds();
  };
  auto counters = [&] {
    loop::CoreCounters c;
    engine.read([&](const loop::Core& core) { c = loop::counters(core); });
    return c;
  };
  rate::Capture measured(count, format.width, format.height, !verify, kRing);
  const U warm = std::min(std::max(6u, 2 * window), count);  // twice what a job holds, as in the 3D program
  rate::Capture warming(warm, format.width, format.height, false);
  submit(1, warm, warming, false);
  if (facts) facts->clear();
  if (times) times->clear();
  if (nodes) nodes->clear();
  if (profile) threads.reserve(count);
  const auto before = counters();
  submit(2, count, measured, true);
  const auto after = counters();
  require(!after.loadPauses, "load guard interrupted measurement");

  std::string extra = ",\"row\":\"core\",\"drawn\":" + std::to_string(count) +
                      ",\"reused\":0,\"queue_ms\":" + std::to_string(queueMs) + used.json();
  if (facts) extra += facts->json(count, 0);
  if (verify) extra += ",\"overlay_builds\":" + std::to_string(builds);
  if (pixels) extra += pixels->json();
  if (profile) times->finish(), extra += threads.json() + times->json();
  if (nodes) extra += nodes->json(count);
  measured.write(output, mode, "core", scene->package_hash().hex(), device.facts().adapter, window, pool,
                 times ? times->busy() : 0, after.retries - before.retries, extra);
}
}  // namespace

int main(int argc, char** argv) try {
  const std::string mode = argc >= 7 ? argv[6] : "", executor = argc >= 8 ? argv[7] : "";
  require((argc == 11 || argc == 12) && (mode == "verify" || mode == "rate" || mode == "profile" || mode == "passes") &&
              (executor == "hardware" || executor == "cpu") && (argc == 11 || mode == "verify"),
          "usage: pld-source-2d PACKAGE OUTPUT COUNT WIDTH HEIGHT verify|rate|profile|passes hardware|cpu POOL_THREADS WINDOW QUEUE_MS "
          "[write:FD|compare:FD]");
  std::optional<rate::Pixels> pixels;
  if (argc == 12) pixels.emplace(argv[11]);
  const U pool = number(argv[8]), window = number(argv[9]), queueMs = number(argv[10]);
  ir::Diagnostics diag;
  auto scene = scene::OpenedScene::open_file(argv[1], diag);
  for (const auto& item : diag.items()) std::cerr << item.to_json() << '\n';
  require(scene && !diag.has_errors() && !scene->package_hash().is_zero(), "expected a built package");
  const auto& grid = scene->evaluator().grid();
  const media::VideoFormat format{number(argv[4]), number(argv[5]), {U(grid.num()), U(grid.den())}};
  const U count = number(argv[3]);
  require(media::validate(format).empty() && count <= scene->duration(), "invalid video settings");
  std::string why;
  const auto build = ir::blake3(ir::read_file(argv[0], why).value());
  gpu::DeviceOptions options;
  options.validation = mode == "verify";
  options.submissionTiming = mode == "profile" || mode == "passes";
  if (executor == "cpu") options.adapter = "llvmpipe";
  rate::name_this_thread("gpu layer");
  auto d = gpu::Device::create(options, &why);
  rate::name_this_thread("main");
  require(d != nullptr, why);
  const auto state = d->validationState();
  std::cerr << mode << " adapter=" << d->facts().adapter << " driver=" << d->facts().driver
            << " validation: api=" << state.api << " shader=" << state.shader << " " << state.detail << '\n';
  require(mode == "verify" ? state.api && (d->facts().backend != gpu::Backend::Metal || state.shader) : !state.on(),
          "validated runs need full validation, and timed ones none");
  require(d->facts().executor == (executor == "cpu" ? gpu::Executor::Cpu : gpu::Executor::Hardware), "unexpected executor");
  try {
    run(*d, scene, format, count, argv[2], mode, build, pool, window, queueMs, pixels ? &*pixels : nullptr);
    d->wait(d->mark());
    require(!d->errorCount(), "GPU errors after teardown");
  } catch (...) {
    for (const auto& e : d->errors(0).incidents) std::cerr << e.codeName << ": " << e.text << '\n';
    d->wait(d->mark());
    throw;
  }
  return 0;
} catch (const std::exception& e) {
  std::cerr << "source-2d: " << e.what() << '\n';
  return 1;
}
