// Classroom submission and delivery check. Run via classroom.py.
#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <iostream>
#include <numeric>
#include <stdexcept>
#include <string_view>

#include "loop_rate.h"
#include "palladion/eval/scene.h"
#include "palladion/gpu/trace.h"
#include "palladion/graph/key.h"
#include "palladion/ir/container.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/loop/finish.h"
#include "palladion/render/loop/fused_outputs.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/regions/reference.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/view3d/glow.h"
#include "palladion/render/view3d/raster_outputs.h"
#include "palladion/shaders/pld_loop_present_shaders.h"

namespace {
using namespace palladion;
using namespace palladion::render;
using namespace std::chrono_literals;
namespace fs = std::filesystem;
using U = std::uint32_t;

void require(bool ok, const std::string& message) {
  if (!ok) throw std::runtime_error(message);
}

U number(std::string_view s) {
  U n = 0;
  auto [p, error] = std::from_chars(s.begin(), s.end(), n);
  require(error == std::errc{} && p == s.end(), "invalid number: " + std::string(s));
  return n;
}

// Both production sinks consume exactly the same hold before commit
// returns. Never reconstruct an output or select the slot ourselves.
class Capture final : public loop::Sink {
 public:
  Capture(const media::VideoFormat& format, const fs::path& base) {
    std::string why;
    require(fs::create_directory(base), "output directory already exists");
    file_.open(base / "graph.rgba", std::ios::binary);
    require(file_.is_open(), "cannot open raw output");
    media::LoopReadbackSinkOptions video;
    video.format = format;
    video.output = (base / "movie.mkv").string();
    movie_ = media::createLoopReadbackSink(video, &why);
    require(movie_ != nullptr, why);
    media::LoopRawSinkOptions o;
    o.format = format;
    o.deliver = [this](U, std::span<const std::uint8_t> bytes) {
      return bool(file_.write(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    };
    raw_ = media::createLoopRawSink(o, &why);
    require(raw_ != nullptr, why);
  }

  U ring() const override { return raw_->ring(); }
  bool readsBytes() const override { return raw_->readsBytes(); }
  loop::BytesLayout bytesLayout() const override { return raw_->bytesLayout(); }
  std::shared_ptr<gpu::Surface> surface(U i) override { return raw_->surface(i); }
  void onRelease(std::function<void(U)> f) override { raw_->onRelease(std::move(f)); }
  bool drain() override { return raw_->drain(); }
  void commit(const loop::Output& output) override {
    raw_->commit(output);
    movie_->commit(output);
  }
  U finish() override {
    movie_->finish();
    return raw_->finish();
  }
  std::string failure() const override {
    const auto why = raw_->failure();
    return !why.empty() ? why : movie_->failure();
  }
  void check(U count) {
    file_.close();
    require(bool(file_), "cannot close raw output");
    require(failure().empty(), failure());
    require(raw_->finish() == count && movie_->finish() == count, "short delivery");
  }

 private:
  std::ofstream file_;
  std::shared_ptr<loop::Sink> raw_, movie_;
};

using MakeSource = std::function<std::shared_ptr<source::PackageSource>(const loop::Engine&)>;
void run(gpu::Device& d, loop::EngineJob job, const MakeSource& make_source, const media::VideoFormat& format,
         const fs::path& out, U window) {
  const U count = job.spec.streams.at(0).positions;
  job.spec.window = window;
  auto sink = std::make_shared<Capture>(format, out / ("window-" + std::to_string(window)));
  job.sinks.push_back(sink);
  loop::EngineOptions options;
  loop::Engine* driver = nullptr;
  std::atomic<U> peak{0};
  options.onSubmitted = [&](gpu::Serial, const auto&) {
    driver->read([&](const loop::Core& core) { peak = std::max(peak.load(), core.liveAttempts()); });
  };
  loop::Engine engine(d, options);
  driver = &engine;
  job.source = make_source(engine);
  const auto id = job.spec.id;
  engine.add(std::move(job));
  if (!engine.settle(120s)) {
    std::cerr << "window=" << window << " did not settle; peak live attempts at submission=" << peak
              << " (check first-admission memory pressure)\n";
    std::_Exit(2);  // no teardown while callbacks can still reach the engine
  }
  require(engine.failure(id) == loop::Failure::None, engine.failureText(id));
  sink->check(count);
  std::cerr << "window=" << window << " peak live attempts at submission=" << peak << " delivered=" << count << '\n';
  require(window == 1 ? peak == 1 : peak > 1, "did not exercise the requested overlap");
  require(d.residentBudget().used() > 0, "its meshes stay for another job");
  require(engine.holding().holds == 0 && engine.holding().described == 0, "leaked holds or descriptions");
}

// Same ABI, sizing and cuts as the real kind. The control has only one pipeline, with 8x8 groups,
// independent of which output pipeline and group dimensions production selects on this device.
void register_old_encode(graph::Registry& registry) {
  loop::register_output_forms(registry);
  auto output = loop::output_implementation_of(graph::OutputKind::Rgba8);
  output.id = "control.writeFinal";
  auto module = loop::present::present();
  output.exec.modules = {module};
  output.exec.pipelines = {gpu::ComputePipelineDesc{module, "csWriteFinal", output.id}};
  output.exec.record = [](graph::RecordContext& c) {
    auto* e = c.open();
    if (!e) return;
    const loop::abi::Rgba8 p{e->address(c.uses[1][0]), c.width, c.height, U(c.chunk.begin),
                             U(c.chunk.end - c.chunk.begin), e->handle(c.uses[0][0])};
    e->dispatch(c.pipelines[0], &p, sizeof p, (c.width + 7) / 8, (p.rows + 7) / 8);
    e->end();
  };
  std::string why;
  require(registry.add_implementation(output, &why), why);
  for (auto cls : output.classes) require(registry.prefer(output.kind, cls, {output.id}, &why), why);
}

void exercise(gpu::Device& d, const std::shared_ptr<const scene::OpenedScene>& scene,
              const fs::path& out, U first, U count, const media::VideoFormat& format, U steps,
              std::string_view mode, const ir::Hash& build, std::string_view arm, U pool, U window, U queueMs, U ahead) {
  source::Parts parts;
  parts.under = !arm.ends_with("views2-");
  parts.two_views = !parts.under || arm.ends_with("2");
  parts.lit = arm.ends_with("lit") || arm.ends_with("given2");
  if (arm == "regions") parts.reads = regions::ViewReads::ActiveTiles;
  // The controls restore the arithmetic of the composite or the output, which a form holds in one kernel of its own.
  if (mode == "default-contraction" || mode == "both") {
    parts.folds = [](graph::Registry& r) { regions::testing::default_contraction(r); };
    parts.outputs = [](graph::Registry& r) { loop::register_output_kinds(r); };
  }
  if (mode == "old-encode" || mode == "both") parts.outputs = register_old_encode;
  // Every view stored and read back, whatever a frame of one step could do without it.
  if (arm.ends_with("stored"))
    parts.outputs = [](graph::Registry& r) { loop::register_output_kinds(r), loop::register_fused_outputs(r); };
  if (scene->may_finish())
    parts.outputs = [own = parts.outputs](graph::Registry& r) {
      if (own) own(r);
      else loop::register_output_kinds(r), loop::register_fused_outputs(r), view3d::register_raster_outputs(r);
      loop::register_finish(r), view3d::register_glow_light(r);
    };
  if (const char* overlay = std::getenv("PLD_OVERLAY")) parts.overlay = overlay;  // as in tests/warm.cpp
  // No persistent cache. The witness binary embeds its shader pack and colour code.
  loop::EngineJob job = source::make_job(d, build, "preview", [&](schema::PresetT& preset) {
    auto& settings = *preset.settings;
    settings.output_width = format.width;
    settings.output_height = format.height;
    settings.shutter_steps = steps;
    require(settings.samples_3d == 4 && settings.view_transform.empty() && settings.output_transform == "sRGB",
            "expected 4x AgX to sRGB");
    if (mode == "passes") source::rate::time_nodes(preset);
  }, parts);
  std::string why;
  job.spec.id = 1;
  job.spec.streams.push_back({count, 0});
  if (!arm.empty())
    return source::rate::run(d, job, scene, first, format, out, mode == "lavapipe" ? "verify" : mode, arm, pool, window, queueMs,
                             ahead);
  std::vector<std::int64_t> frames(count);
  std::iota(frames.begin(), frames.end(), std::int64_t(first));
  auto workers = std::make_shared<source::SceneWorkers>(scene);
  const MakeSource make_source = [&](const loop::Engine& engine) {
    return std::make_shared<source::PackageSource>(workers, frames, job.registry, job.preset, engine.residents(),
                                                   graph::TodayRoots{{graph::OutputKind::Rgba8}, false, false},
                                                   source::ViewBounds::Whole, source::Positions::Frames);
  };
  std::optional<loop::Engine> describing(std::in_place, d, loop::EngineOptions{});  // it has no job, and loads nothing
  auto source = make_source(*describing);
  std::vector<ir::Hash> expected;
  scene::Worker oracle(scene);
  for (U pos = 0; pos < count; ++pos) {
    auto value = oracle.describe_oracle(frames[pos], {steps});
    require(value && !value->scene3->runs.empty(), "expected a Classroom view");
    expected.push_back(value->digest);
    auto desc = source->describe(0, pos);
    require(desc->refusal.empty(), desc->refusal);
    require(desc->residents && desc->residents->size() && desc->contexts[0]->producers.view &&
            desc->contexts[0]->description->digest == expected.back(), "preflight differs from N1");
  }
  std::cerr << "package=" << scene->package_hash().hex() << " preset=" << job.preset->key.hex()
            << " preview 4x AgX sRGB " << format.width << 'x' << format.height << " shutter_steps=" << steps
            << " first=" << first << " count=" << count << '\n';
  // Two independent calls in reverse order while previous frames are still pinned.
  auto last = std::async(std::launch::async, [&] { return source->describe(0, count - 1); });
  auto head = source->describe(0, 0);
  auto tail = last.get();
  require(head->refusal.empty() && tail->refusal.empty() &&
          head->contexts[0]->description->digest == expected.front() && tail->contexts[0]->description->digest == expected.back()
          && head->frameKey != tail->frameKey, "position order changed a frame or its key");
  head.reset();
  tail.reset();
  source.reset();
  require(!d.residentBudget().used(), "a description loaded something");
  describing.reset();
  if (mode == "trace") {
    // Trace executes no shaders and cannot produce the view's pool
    // report. Exercise a real refusal, never invent GPU counters.
    job.spec.window = 1;
    media::LoopRawSinkOptions raw;
    raw.format = format;
    raw.deliver = [](U, auto) { return false; };
    auto sink = media::createLoopRawSink(raw, &why);
    require(sink != nullptr, why);
    job.sinks.push_back(sink);
    loop::EngineOptions options;
    options.core.residentLimit = 1;
    loop::Engine engine(d, options);
    job.source = make_source(engine);
    const auto id = job.spec.id;
    engine.add(std::move(job));
    if (!engine.settle(30s)) std::_Exit(2);
    const std::string text = engine.failureText(id);
    require(engine.failure(id) == loop::Failure::Impossible && text.contains("over the resident limit") &&
            text.contains("view3d.mesh") && sink->finish() == 0, "expected a refusal by name without delivery: " + text);
    return;
  }
  for (U window : {1u, 3u}) {
    run(d, job, make_source, format, out, window);
    d.wait(d.mark());
    d.reclaim();
    require(!d.errorCount() && !d.residentBudget().used(), "device errors, or an engine that is gone left its meshes");
  }
}
}  // namespace

int main(int argc, char** argv) try {
  require((argc >= 9 && argc <= 10) || argc == 14, "usage: pld-first-3d PACKAGE OUTPUT FIRST COUNT WIDTH HEIGHT STEPS "
                                  "trace|lavapipe|hardware|default-contraction|old-encode|both or "
                                  "verify|lavapipe|rate|profile|passes plain|regions [POOL_THREADS WINDOW QUEUE_MS AHEAD] or long plain|kept");
  const U first = number(argv[3]), count = number(argv[4]), steps = number(argv[7]);
  const media::VideoFormat format{number(argv[5]), number(argv[6]), {30, 1}};
  const std::string_view mode(argv[8]);
  const bool trace = mode == "trace";
  const bool control = mode == "default-contraction" || mode == "old-encode" || mode == "both";
  // stored: each view is stored, whatever a frame of one step could do without it. surface, surface-stored: the frames
  // stay on the device, as an encoder there takes them, with no encoder running.
  // views2, surface-views2: a moving shutter from two views and a lookup in place of one view for every step. With a -:
  // what both views hide is not looked for.
  // given2, surface-given2: the same from views that nodes of their own draw and light, as a frame with shadows has them.
  // lit, surface-lit: each view shaded from its surfaces, with no shadow.
  const std::string_view arm = argc >= 10 ? argv[9] : "";
  const bool set = argc == 14;
  const U pool = set ? number(argv[10]) : 3, window = set ? number(argv[11]) : 3, queueMs = set ? number(argv[12]) : 4,
          ahead = set ? number(argv[13]) : loop::EngineOptions{}.mastersAhead;
  require(pool && window && queueMs, "the loop needs a pool thread, a frame in flight and room on the queue");
  const bool timed = mode == "rate" || mode == "profile" || mode == "passes";
  // The long job runs on the CPU executor: its question is the loop's own cost as a job grows. Its arms differ in the
  // product store only: plain, a store of a few frames, as at 1080p on a 24 GB device; kept, one that never fills.
  const bool lengthy = mode == "long";
  require(argc == 9 ? trace || mode == "lavapipe" || mode == "hardware" || control
            : lengthy ? (arm == "plain" || arm == "kept") && count >= 4 * source::rate::kLongEnds
                      : (timed || mode == "verify" || mode == "lavapipe") && (arm == "plain" || arm == "regions" || arm == "stored" || arm == "views2" || arm == "views2-" || arm == "given2" || arm == "lit" ||
                                                                                          (timed && arm.starts_with("surface"))),
          "unknown executor or rate arm");
  require(media::validate(format).empty() && count >= 3 && steps, "invalid movie settings");
  ir::Diagnostics diag;
  auto scene = scene::OpenedScene::open_file(argv[1], diag);
  for (const auto& item : diag.items()) std::cerr << item.to_json() << '\n';
  require(scene && !diag.has_errors() && !scene->package_hash().is_zero(), "expected a built package");
  const auto& grid = scene->evaluator().grid();
  require(grid.num() == 30 * grid.den() && std::int64_t(first) + count <= scene->duration(), "wrong frame range or fps");
  std::string why;
  const auto build = ir::blake3(ir::read_file(argv[0], why).value());
  gpu::DeviceOptions options;
  options.validation = !trace && !timed && !lengthy;
  options.submissionTiming = mode == "profile" || mode == "passes";
  if (mode == "lavapipe" || lengthy) options.adapter = "llvmpipe";
  // About six frames of eight views, at 64 bytes a pixel for so small a view.
  if (lengthy)
    options.budgets.derived = arm == "kept" ? std::uint64_t(64) << 30
                                            : std::uint64_t(6) * 8 * 72 * format.width * format.height;
  source::rate::name_this_thread("gpu layer");
  auto d = trace ? gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore)
                 : gpu::Device::create(options, &why);
  source::rate::name_this_thread("main");
  require(d != nullptr, why);
  auto state = d->validationState();
  std::cerr << mode << " adapter=" << d->facts().adapter << " driver=" << d->facts().driver
            << " validation: api=" << state.api << " shader=" << state.shader << " " << state.detail << '\n';
  if (!trace) {
    if (timed || lengthy)
      require(!state.on(), "validation is active during a rate run");
    else
      require(state.api && (d->facts().backend != gpu::Backend::Metal || state.shader), "validation required");
    require(d->facts().executor == (mode == "lavapipe" || lengthy ? gpu::Executor::Cpu : gpu::Executor::Hardware),
            "unexpected executor");
  }
  try {
    exercise(*d, scene, argv[2], first, count, format, steps, mode, build, arm, pool, window, queueMs, ahead);
    d->wait(d->mark());
    require(!d->errorCount(), "GPU errors after teardown");
  } catch (...) {
    for (const auto& e : d->errors(0).incidents) std::cerr << e.codeName << ": " << e.text << '\n';
    d->wait(d->mark());
    throw;
  }
  return 0;
} catch (const std::exception& e) {
  std::cerr << "first-3d: " << e.what() << '\n';
  return 1;
}
