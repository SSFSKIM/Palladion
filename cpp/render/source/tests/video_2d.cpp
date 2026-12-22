// A whole 2D video on the new core, as raw RGBA8 in memory: the third row of video.py. See video.md.
#include <algorithm>
#include <charconv>
#include <filesystem>
#include <iostream>
#include <map>
#include <mutex>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "encoded.h"
#include "fixed_store.h"
#include "loop_rate.h"
#include "loop_threads.h"
#include "palladion/eval/scene.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/key.h"
#include "palladion/graph/today.h"
#include "palladion/ir/container.h"
#ifdef PLD_LOOP_ENCODER
#include "palladion/media/loop_encoder.h"
#endif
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
  if (passes) rate::time_nodes(preset);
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
  std::optional<rate::PassTimes> nodes;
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
    // Every frame a position of its own: this row times drawing, beside a renderer that is asked for every frame too.
    job.source = std::make_shared<source::PackageSource>(workers, std::move(frames), base.registry, base.preset, store,
                                                         graph::TodayRoots{{graph::OutputKind::Rgba8}, false, false},
                                                         source::ViewBounds::Whole, source::Positions::Frames);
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

// The same video into a finished file, through the loop's own encoder: no frame passes through the CPU.
void encode([[maybe_unused]] gpu::Device& device, [[maybe_unused]] const std::shared_ptr<const scene::OpenedScene>& scene,
            [[maybe_unused]] const media::VideoFormat& format, [[maybe_unused]] U count,
            [[maybe_unused]] const std::filesystem::path& output, [[maybe_unused]] const std::string& mode,
            [[maybe_unused]] const ir::Hash& build, [[maybe_unused]] U pool, [[maybe_unused]] U window,
            [[maybe_unused]] U queueMs, [[maybe_unused]] source::Positions positions, [[maybe_unused]] bool cold,
            [[maybe_unused]] bool two) {
#ifdef PLD_LOOP_ENCODER
  constexpr U kEncoderDepth = 16;  // today's sink's: what the encoder may hold beside the job's window
  const auto movie = rate::movie_of(output), warming = rate::warm_of(output);
  for (const auto& path : {movie, warming}) require(!std::filesystem::exists(path), path.string() + " already exists");
  const loop::EngineJob base = prepare(device, format, build, false);
  auto store = std::make_shared<source::test::FixedStore>(device);
  auto workers = std::make_shared<source::SceneWorkers>(scene);

  rate::Encoded clock;
  std::string why;
  media::LoopEncoderOptions session;
  session.format = format;
  session.ring = window + kEncoderDepth;
  // The process's own, as a daemon keeps it: a cold video opens a session and no more.
  session.host = rate::Encoded::span(clock.open, [&] { return media::createLoopEncoderHost(device, &why); });
  require(session.host != nullptr, why);
  std::vector<std::shared_ptr<media::LoopEncoder>> encoders(two ? 2 : 1);
  const auto open = [&] {
    for (auto& encoder : encoders) {
      encoder = media::createLoopEncoder(device, session, &why);
      require(encoder != nullptr, why);
    }
  };
  rate::Encoded::span(clock.open, [&] {
    open();
    for (auto& encoder : encoders)
      if (why = encoder->opened(); !why.empty()) break;
  });
  require(why.empty(), why);

  rate::Used used;
  media::LoopEncoderStats stats;  // both sessions' together
  std::uint64_t starts = 0;  // starting the muxer, which today's sink does as it opens
  std::uint64_t collector = 0;  // the busier collecting thread on a CPU
  std::uint64_t held = 0;    // the second segment's bytes that waited for the first
  std::uint32_t retries = 0, drawn = 0;
  {
    loop::EngineOptions options;
    options.core.residentLimit = store->seal();
    options.poolThreads = pool;
    options.core.tq = std::uint64_t(queueMs) * 1'000'000;
    rate::LoopThreads threads;
    loop::Engine engine(device, options);
    threads.engine_made(options.poolThreads);
    const auto source_of = [&](U first, U n) {
      std::vector<std::int64_t> frames(n);
      std::iota(frames.begin(), frames.end(), first);
      return std::make_shared<source::PackageSource>(
          workers, std::move(frames), base.registry, base.preset, store,
          graph::TodayRoots{{graph::OutputKind::Surface}, false, false}, source::ViewBounds::Whole, positions);
    };
    // One job for each encoder, on a segment each with as many pictures to draw, cut between two runs of equal frames.
    const auto submit = [&](U id, U n, const std::filesystem::path& path, bool measured) {
      std::vector<std::shared_ptr<source::PackageSource>> sources{source_of(0, n)};
      const U positions_all = sources[0]->positions(), parts = std::min<U>(U(encoders.size()), positions_all);
      std::vector<U> length{n};
      if (parts == 2) {
        U cut = 0;
        for (U pos = 0; pos < positions_all / 2; ++pos) cut += sources[0]->frames(0, pos);
        sources = {source_of(0, cut), source_of(cut, n - cut)}, length = {cut, n - cut};
      }
      drawn = 0;
      for (const auto& s : sources) drawn += s->positions();
      std::uint64_t spent = 0;
      const auto begin = [&] { rate::require_counting(), used.start(), clock.start(); };
      if (measured && cold) begin(), open();
      std::vector<std::shared_ptr<media::LoopEncoderSink>> sinks;
      const auto file = rate::Encoded::span(spent, [&] {
        auto f = media::LoopFile::create(media::pinnedTool("ffmpeg"), format, path.string(), parts, &why);
        require(f != nullptr, why);
        for (U i = 0; i < parts; ++i) {
          media::LoopEncoderSinkOptions o;
          o.file = f, o.segment = i;
          sinks.push_back(media::createLoopEncoderSink(encoders[i], o, &why));
          require(sinks.back() != nullptr, why);
        }
        return f;
      });
      if (measured && !cold) begin();
      if (measured) starts = spent;
      for (U i = 0; i < parts; ++i) {
        loop::EngineJob job = base;
        job.spec.id = id + i;
        job.spec.window = window;
        if (!measured) job.renderEpoch = ir::blake3(base.renderEpoch.bytes);  // as in run()
        job.spec.streams.push_back({sources[i]->positions(), 0});
        job.source = sources[i];
        job.sinks.push_back(sinks[i]);
        engine.add(std::move(job));
      }
      bool done = true;
      U written = 0;
      for (U i = 0; i < parts; ++i) {
        done = done && engine.wait(id + i, 1700s);
        if (done) written += sinks[i]->finish();  // the engine's own call came first; this one only reads
      }
      if (measured) clock.stop(), used.stop();
      if (!done || !engine.settle(300s)) {
        std::cerr << "the video did not end and settle; nothing recorded\n";
        std::_Exit(2);
      }
      for (U i = 0; i < parts; ++i) {
        require(engine.failure(id + i) == loop::Failure::None, engine.failureText(id + i));
        require(sinks[i]->failure().empty(), sinks[i]->failure());
        if (!measured) continue;
        const media::LoopEncoderStats s = sinks[i]->stats();
        stats.coded += s.coded, stats.bitstreamBytes += s.bitstreamBytes, stats.slotsNs += s.slotsNs;
        stats.submitNs += s.submitNs, stats.submitCpuNs += s.submitCpuNs, stats.collectCpuNs += s.collectCpuNs;
        collector = std::max(collector, s.collectCpuNs);
        stats.waitNs += s.waitNs, stats.writeNs += s.writeNs;
        stats.openWaitNs = std::max(stats.openWaitNs, s.openWaitNs), stats.mostQueued = std::max(stats.mostQueued, s.mostQueued);
        if (stats.repeatsRefused.empty()) stats.repeatsRefused = s.repeatsRefused;
      }
      require(file->finished(), file->failure());
      require(!device.errorCount() && written == n, "incomplete file");
      if (measured) held = file->mostHeldBytes();
    };
    const auto counters = [&] {
      loop::CoreCounters c;
      engine.read([&](const loop::Core& core) { c = loop::counters(core); });
      return c;
    };
    submit(1, std::min(std::max(6u, 2 * window), count), warming, false);
    std::filesystem::remove(warming);
    if (cold) encoders.assign(encoders.size(), nullptr), clock.open = 0;  // the measured job opens its own, inside the clock
    const auto before = counters();
    submit(3, count, movie, true);
    const auto after = counters();
    require(!after.loadPauses, "load guard interrupted measurement");
    retries = after.retries - before.retries;
  }
  // Of two, from the first one's start to both being open: the surfaces are made one ring after the other, and the
  // sessions open beside each other.
  media::LoopEncoderOpening opening;
  for (const auto& encoder : encoders) {
    const media::LoopEncoderOpening o = encoder->opening();
    opening.readyNs = std::max(opening.readyNs, opening.surfacesNs + o.readyNs);
    opening.surfacesNs += o.surfacesNs;
    opening.hostNs = std::max(opening.hostNs, o.hostNs), opening.sessionNs = std::max(opening.sessionNs, o.sessionNs);
  }
  rate::Encoded::span(clock.close, [&] {
    encoders.clear();
    if (!cold) session.host.reset();  // a cold video did not open it either
  });
  clock.write(output, movie,
              {mode, "core", "core", scene->package_hash().hex(), device.facts().adapter, count, format.width,
               format.height, drawn, stats.bitstreamBytes},
              ",\"workers\":" + std::to_string(pool) + ",\"slots\":" + std::to_string(window) + ",\"ring\":" +
                  std::to_string(session.ring) + ",\"queue_ms\":" + std::to_string(queueMs) + ",\"retries\":" +
                  std::to_string(retries) + ",\"start_ns\":" + std::to_string(starts) + ",\"sessions\":" + std::to_string(two ? 2 : 1) + ",\"held_bytes\":" +
                  std::to_string(held) + ",\"cold\":" + (cold ? "true" : "false") +
                  ",\"opening\":{\"surfaces_ns\":" + std::to_string(opening.surfacesNs) + ",\"host_ns\":" +
                  std::to_string(opening.hostNs) + ",\"session_ns\":" + std::to_string(opening.sessionNs) + ",\"slots_ns\":" +
                  std::to_string(stats.slotsNs) + ",\"ready_ns\":" + std::to_string(opening.readyNs) + ",\"wait_ns\":" +
                  std::to_string(stats.openWaitNs) + "},\"encoder\":{\"submit_ns\":" +
                  std::to_string(stats.submitNs) + ",\"submit_cpu_ns\":" + std::to_string(stats.submitCpuNs) +
                  ",\"collect_cpu_ns\":" + std::to_string(stats.collectCpuNs) + ",\"collector_cpu_ns\":" + std::to_string(collector) + ",\"wait_ns\":" + std::to_string(stats.waitNs) + ",\"write_ns\":" +
                  std::to_string(stats.writeNs) + ",\"most_queued\":" + std::to_string(stats.mostQueued) +
                  ",\"coded\":" + std::to_string(stats.coded) + ",\"repeats_refused\":" +
                  (stats.repeatsRefused.empty() ? "false" : "true") + "}" + used.json());
#else
  throw std::runtime_error("this build has no encoder for the frame loop");
#endif
}
}  // namespace

int main(int argc, char** argv) try {
  const std::string mode = argc >= 7 ? argv[6] : "", executor = argc >= 8 ? argv[7] : "";
  const bool encoding = mode == "encode" || mode == "encode-verify", validated = mode == "verify" || mode == "encode-verify";
  const std::string_view last = argc == 12 ? argv[11] : "";
  require((argc == 11 || argc == 12) &&
              (mode == "verify" || mode == "rate" || mode == "profile" || mode == "passes" || encoding) &&
              (executor == "hardware" || executor == "cpu") && (argc == 11 || mode == "verify" || (encoding && (last == "frames" || last == "cold" || last == "two" || last == "cold-two"))),
          "usage: pld-source-2d PACKAGE OUTPUT COUNT WIDTH HEIGHT verify|rate|profile|passes|encode|encode-verify hardware|cpu POOL_THREADS WINDOW QUEUE_MS "
          "[write:FD|compare:FD, or when encoding: frames|cold|two|cold-two]");
  std::optional<rate::Pixels> pixels;
  if (argc == 12 && !encoding) pixels.emplace(argv[11]);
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
  options.validation = validated;
  options.submissionTiming = mode == "profile" || mode == "passes";
  if (executor == "cpu") options.adapter = "llvmpipe";
  rate::name_this_thread("gpu layer");
  auto d = gpu::Device::create(options, &why);
  rate::name_this_thread("main");
  require(d != nullptr, why);
  const auto state = d->validationState();
  std::cerr << mode << " adapter=" << d->facts().adapter << " driver=" << d->facts().driver
            << " validation: api=" << state.api << " shader=" << state.shader << " " << state.detail << '\n';
  require(validated ? state.api && (d->facts().backend != gpu::Backend::Metal || state.shader) : !state.on(),
          "validated runs need full validation, and timed ones none");
  require(d->facts().executor == (executor == "cpu" ? gpu::Executor::Cpu : gpu::Executor::Hardware), "unexpected executor");
  try {
    if (encoding)  // held frames are drawn once and repeated by the writer, unless every frame is asked for
      encode(*d, scene, format, count, argv[2], mode, build, pool, window, queueMs,
             last == "frames" ? source::Positions::Frames : source::Positions::Runs, last.starts_with("cold"), last.ends_with("two"));
    else run(*d, scene, format, count, argv[2], mode, build, pool, window, queueMs, pixels ? &*pixels : nullptr);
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
