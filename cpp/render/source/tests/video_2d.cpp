// A whole 2D video on the new core, as raw RGBA8 in memory: the third row of video.py. See video.md.
#include <algorithm>
#include <bit>
#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <map>
#include <mutex>
#include <numeric>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "encoded.h"
#include "keys.h"
#include "loop_rate.h"
#include "loop_threads.h"
#include "palladion/eval/scene.h"
#include "palladion/graph/key.h"
#include "palladion/graph/today.h"
#include "palladion/ir/container.h"
#ifdef PLD_LOOP_ENCODER
#include "palladion/media/loop_encoder.h"
#endif
#include "palladion/media/loop_sinks.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/coverage2d/frame_data.h"
#include "palladion/render/coverage2d/rows.h"
#include "palladion/render/overlay2d/frame_data.h"
#include "palladion/render/source/meshes.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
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
  require(error == std::errc{} && p == s.end(), "invalid number: " + std::string(s));
  return n;
}

// The source gives what each picture's rows show (source::Rows): for the check of them, and to time what it costs.
source::Rows rows_asked() { return std::getenv("PLD_ROWS") ? source::Rows::Hashed : source::Rows::None; }

// Over two pictures in a row that both have row hashes: the rows of 16 pixels whose hash changed, those whose pixels did,
// and those whose pixels alone did, which must be none. The same for the picture cut into eight strips.
struct RowCheck {
  std::uint64_t pictures = 0, compared = 0, named = 0, changed = 0, missed = 0, named_strips = 0, changed_strips = 0;

  void compare(std::shared_ptr<const loop::RowHashes> rows, std::span<const std::uint8_t> bytes, std::size_t line) {
    pictures += bool(rows);
    if (rows && last_ && rows->size() == last_->size()) {
      U named_in = 0, changed_in = 0;
      for (std::size_t r = 0; r < rows->size(); ++r) {
        const std::size_t begin = r * loop::kRowBand * line, n = std::min(loop::kRowBand * line, bytes.size() - begin);
        const bool other = (*rows)[r] != (*last_)[r];
        const bool differs = !std::ranges::equal(bytes.subspan(begin, n), std::span(before_).subspan(begin, n));
        ++compared, named += other, changed += differs, missed += differs && !other;
        named_in |= U(other) << (8 * r / rows->size()), changed_in |= U(differs) << (8 * r / rows->size());
      }
      named_strips += U(std::popcount(named_in)), changed_strips += U(std::popcount(changed_in));
    }
    last_ = std::move(rows);
    if (last_) before_.assign(bytes.begin(), bytes.end());
  }
  std::string json() const {
    std::string out = "{";
    for (const auto& [name, n] : {std::pair{"pictures", pictures}, {"compared", compared}, {"named", named}, {"changed", changed},
                                  {"missed", missed}, {"named_strips", named_strips}, {"changed_strips", changed_strips}})
      out += (out.size() > 1 ? ",\"" : "\"") + std::string(name) + "\":" + std::to_string(n);
    return out + "}";
  }

 private:
  std::shared_ptr<const loop::RowHashes> last_;
  std::vector<std::uint8_t> before_;
};

// Counts the overlay sections the node built, as each frame is delivered: a frame whose section is already
// published builds none. Only in the validated run.
class Counted final : public loop::JobSource {
 public:
  Counted(std::shared_ptr<loop::JobSource> source, U positions) : source_(std::move(source)) {
    for (U p = 0, at = 0; p < positions; ++p) first_[at] = p, at += source_->frames(0, p);
  }
  std::shared_ptr<const loop::Described> describe(U stream, U pos) override {
    auto frame = source_->describe(stream, pos);
    if (frame && frame->refusal.empty()) {
      std::lock_guard l(m_);
      frames_[pos] = frame->context, rows_[pos] = frame->rows;
    }
    return frame;
  }
  U frames(U stream, U pos) const override { return source_->frames(stream, pos); }
  void delivered(U at, std::span<const std::uint8_t> bytes, U width) {  // a frame of the stream; a run is counted at its first
    const auto position = first_.find(at);
    if (position == first_.end()) return;
    std::lock_guard l(m_);
    const auto frame = frames_.extract(position->second);
    if (!frame) return;
    given_.compare(rows_.extract(position->second).mapped(), bytes, 4 * std::size_t(width));
    if (const auto& d = *frame.mapped()->description; rows_asked() == source::Rows::Hashed && d.overlay.size() == 1) {
      const auto start = std::chrono::steady_clock::now();
      const auto& s = frame.mapped()->settings;
      auto rows = std::make_shared<const loop::RowHashes>(coverage2d::row_hashes(d, 0, int(s.output_width), int(s.output_height), frame.mapped()->resources, {}));
      draws_ns_ += std::uint64_t((std::chrono::steady_clock::now() - start).count());
      draws_.compare(std::move(rows), bytes, 4 * std::size_t(width));
    }
    const auto& made = frame.mapped()->producers;
    std::set<ir::Hash> steps;  // equal ones are one section
    for (const auto& step : frame.mapped()->description->overlay)
      if (step && steps.insert(step->hash).second)
        builds_ += (made.overlay && made.overlay->find(step->hash)) || (made.coverage && (made.coverage->find(step->hash) || made.coverage->find_front(step->hash)));
  }
  std::uint64_t builds() const { return builds_; }
  // Of the lists the source gave, and of lists from the draws alone.
  std::string rows_json() const {
    return "{\"given\":" + given_.json() + ",\"draws\":" + draws_.json() + ",\"draws_ns\":" + std::to_string(draws_ns_) + "}";
  }
  std::uint64_t missed() const { return given_.missed + draws_.missed; }

 private:
  std::shared_ptr<loop::JobSource> source_;
  std::map<U, U> first_;  // the position whose run begins at a frame
  std::mutex m_;
  std::map<U, std::shared_ptr<const regions::FrameContext>> frames_;
  std::uint64_t builds_ = 0;

  RowCheck given_, draws_;
  std::uint64_t draws_ns_ = 0;
  std::map<U, std::shared_ptr<const loop::RowHashes>> rows_;  // of the frames not delivered yet
};

// Only draws.py asks for more than one: a video here is what every built-in preset draws, one step.
U shutter_steps() {
  const char* steps = std::getenv("PLD_SHUTTER_STEPS");
  return steps ? number(steps) : 1;
}

loop::EngineJob prepare(gpu::Device& d, const media::VideoFormat& format, const ir::Hash& build, const std::string& overlay,
                        bool passes) {
  source::Parts parts;
  parts.overlay = overlay;
  return source::make_job(d, build, "preview", [&](schema::PresetT& preset) {
    auto& settings = *preset.settings;
    settings.output_width = format.width;
    settings.output_height = format.height;
    settings.shutter_steps = shutter_steps();
    require(settings.samples_3d == 4 && settings.view_transform == "AgX" && settings.output_transform == "sRGB",
            "expected 4x AgX to sRGB");
    if (passes) rate::time_nodes(preset);
  }, parts);
}

void run(gpu::Device& device, const std::shared_ptr<const scene::OpenedScene>& scene, const media::VideoFormat& format,
         U count, const std::filesystem::path& output, const std::string& asked, const ir::Hash& build, U pool, U window, U queueMs, U ahead,
         const std::string& overlay, source::Positions positions, std::span<const ir::Hash> keys, rate::Pixels* pixels) {
  const bool passes = asked == "passes";  // a profile that also times every node, and so runs in another order
  const std::string mode = passes ? "profile" : asked;
  const bool verify = mode == "verify", profile = mode == "profile";
  const loop::EngineJob base = prepare(device, format, build, overlay, passes);
  auto store = std::make_shared<source::PreloadedStore>(device);
  store->load(*scene);
  auto workers = std::make_shared<source::SceneWorkers>(scene);

  loop::EngineOptions options;
  options.core.residentLimit = store->seal();
  options.poolThreads = pool;
  options.core.tq = std::uint64_t(queueMs) * 1'000'000;
  options.mastersAhead = ahead;
  std::optional<rate::Facts> facts;
  std::optional<rate::GpuTimes> times;
  if (verify || profile) facts.emplace(device, options);
  if (profile) times.emplace(device), times->hook(options);
  std::optional<rate::PassTimes> nodes;
  if (passes) nodes.emplace(device), nodes->hook(options);
  rate::LoopThreads threads;
  loop::Engine engine(device, options);
  threads.engine_made(engine.poolThreads());
  if (facts) facts->attach(engine);

  rate::Used used;
  std::uint64_t builds = 0;
  std::string rows;
  U drawn = 0;  // the measured job's positions: each is drawn once
  auto submit = [&](U id, U n, rate::Capture& capture, bool measured) {
    loop::EngineJob job = base;
    job.spec.id = id;
    job.spec.window = window;
    // The warm-up draws the video's own first frames. Under another epoch, so that it leaves none of their products.
    if (!measured) job.renderEpoch = ir::blake3(base.renderEpoch.bytes);
    std::vector<std::int64_t> frames(n);
    std::iota(frames.begin(), frames.end(), 0);
    // The warm-up draws every frame: its runs could be fewer than a job holds at once.
    const auto packaged = std::make_shared<source::PackageSource>(
        workers, std::move(frames), base.registry, base.preset, store,
        graph::TodayRoots{{graph::OutputKind::Rgba8}, false, false}, source::ViewBounds::Whole,
        measured ? positions : source::Positions::Frames, keys.first(keys.empty() ? 0 : n), rows_asked());
    job.spec.streams.push_back({packaged->positions(), 0});
    if (measured) drawn = packaged->positions();
    job.source = packaged;
    std::shared_ptr<Counted> counted;
    if (verify) job.source = counted = std::make_shared<Counted>(packaged, packaged->positions());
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
        counted->delivered(pos, bytes, format.width);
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
    if (counted && measured) builds = counted->builds(), rows = counted->rows_json();
    require(!counted || !counted->missed(), "pixels changed in a row whose hash did not: " + (counted ? counted->rows_json() : ""));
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

  std::string extra = ",\"row\":\"core\",\"overlay\":\"" + overlay + "\",\"drawn\":" + std::to_string(drawn) +
                      ",\"reused\":" + std::to_string(count - drawn) + ",\"queue_ms\":" + std::to_string(queueMs) + ",\"ahead\":" + std::to_string(ahead) +
                      ",\"positions\":\"" + (positions == source::Positions::Runs ? "runs" : "frames") + "\"" + used.json();
  if (facts) extra += facts->json(drawn, 0);
  if (verify) extra += ",\"overlay_builds\":" + std::to_string(builds) + ",\"rows\":" + rows;
  if (pixels) extra += pixels->json();
  if (profile) times->finish(), extra += threads.json() + times->json();
  if (nodes) extra += nodes->json(drawn);
  measured.write(output, mode, "core", scene->package_hash().hex(), device.facts().adapter, window, engine.poolThreads(),
                 times ? times->busy() : 0, after.retries - before.retries, extra);
}

constexpr U kEncoderDepth = 16;  // today's sink's: what the encoder may hold beside the job's window

// The same video into a finished file, through the loop's own encoder: no frame passes through the CPU.
void encode([[maybe_unused]] gpu::Device& device, [[maybe_unused]] const std::shared_ptr<const scene::OpenedScene>& scene,
            [[maybe_unused]] const media::VideoFormat& format, [[maybe_unused]] U count,
            [[maybe_unused]] const std::filesystem::path& output, [[maybe_unused]] const std::string& mode,
            [[maybe_unused]] const ir::Hash& build, [[maybe_unused]] U pool, [[maybe_unused]] U window,
            [[maybe_unused]] U queueMs, [[maybe_unused]] U ahead, [[maybe_unused]] const std::string& overlay,
            [[maybe_unused]] source::Positions positions, [[maybe_unused]] std::span<const ir::Hash> keys, [[maybe_unused]] bool cold, [[maybe_unused]] bool two, [[maybe_unused]] bool strips) {
#ifdef PLD_LOOP_ENCODER
  const auto movie = rate::movie_of(output), warming = rate::warm_of(output);
  for (const auto& path : {movie, warming}) require(!std::filesystem::exists(path), path.string() + " already exists");
  const loop::EngineJob base = prepare(device, format, build, overlay, false);
  auto store = std::make_shared<source::PreloadedStore>(device);
  auto workers = std::make_shared<source::SceneWorkers>(scene);

  rate::Encoded clock;
  std::string why;
  media::LoopEncoderOptions session;
  session.format = format;
  session.ring = window + kEncoderDepth;
  session.strips = strips;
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
    options.mastersAhead = ahead;
    rate::LoopThreads threads;
    loop::Engine engine(device, options);
    threads.engine_made(engine.poolThreads());
    const auto source_of = [&](U first, U n) {
      std::vector<std::int64_t> frames(n);
      std::iota(frames.begin(), frames.end(), first);
      return std::make_shared<source::PackageSource>(
          workers, std::move(frames), base.registry, base.preset, store,
          graph::TodayRoots{{format.bits == 10 ? graph::OutputKind::Surface10 : graph::OutputKind::Surface}, false, false}, source::ViewBounds::Whole, positions,
          keys.empty() ? keys : keys.subspan(first, n), strips ? source::Rows::Hashed : rows_asked());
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
        stats.equal += s.equal, stats.inStrips += s.inStrips, stats.strips += s.strips;
        if (stats.stripsRefused.empty()) stats.stripsRefused = s.stripsRefused;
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
              ",\"overlay\":\"" + overlay + "\",\"workers\":" + std::to_string(pool) + ",\"slots\":" + std::to_string(window) + ",\"ring\":" +
                  std::to_string(session.ring) + ",\"queue_ms\":" + std::to_string(queueMs) + ",\"ahead\":" + std::to_string(ahead) + ",\"retries\":" +
                  std::to_string(retries) + ",\"start_ns\":" + std::to_string(starts) + ",\"bits\":" + std::to_string(format.bits) + ",\"sessions\":" + std::to_string(two ? 2 : 1) + ",\"held_bytes\":" +
                  std::to_string(held) + ",\"cold\":" + (cold ? "true" : "false") +
                  ",\"opening\":{\"surfaces_ns\":" + std::to_string(opening.surfacesNs) + ",\"host_ns\":" +
                  std::to_string(opening.hostNs) + ",\"session_ns\":" + std::to_string(opening.sessionNs) + ",\"slots_ns\":" +
                  std::to_string(stats.slotsNs) + ",\"ready_ns\":" + std::to_string(opening.readyNs) + ",\"wait_ns\":" +
                  std::to_string(stats.openWaitNs) + "},\"encoder\":{\"submit_ns\":" +
                  std::to_string(stats.submitNs) + ",\"submit_cpu_ns\":" + std::to_string(stats.submitCpuNs) +
                  ",\"collect_cpu_ns\":" + std::to_string(stats.collectCpuNs) + ",\"collector_cpu_ns\":" + std::to_string(collector) + ",\"wait_ns\":" + std::to_string(stats.waitNs) + ",\"write_ns\":" +
                  std::to_string(stats.writeNs) + ",\"most_queued\":" + std::to_string(stats.mostQueued) +
                  ",\"coded\":" + std::to_string(stats.coded) + ",\"equal\":" + std::to_string(stats.equal) + ",\"in_strips\":" +
                  std::to_string(stats.inStrips) + ",\"strips\":" + std::to_string(stats.strips) + ",\"strips_refused\":" +
                  (stats.stripsRefused.empty() ? "false" : "true") + ",\"repeats_refused\":" +
                  (stats.repeatsRefused.empty() ? "false" : "true") + "}" + used.json());
#else
  throw std::runtime_error("this build has no encoder for the frame loop");
#endif
}
}  // namespace

int main(int argc, char** argv) try {
  const std::string mode = argc >= 7 ? argv[6] : "", executor = argc >= 8 ? argv[7] : "";
  const std::string overlay = argc >= 14 ? argv[12] : "";
  std::string_view how = argc >= 14 ? argv[13] : "";
  const U bits = how.ends_with("-10") ? 10 : 8;
  if (bits == 10) how.remove_suffix(3);
  const bool encoding = mode == "encode" || mode == "encode-verify", validated = mode == "verify" || mode == "encode-verify";
  require((executor == "hardware" || executor == "cpu") && (encoding || bits == 8) &&
              (how == "frames" || how == "runs" || (encoding && (how == "cold" || how == "two" || how == "cold-two" || how == "strips" || how == "cold-strips"))) &&
              (argc == 14 || (argc == 15 && mode == "verify")) &&
              (encoding || mode == "verify" || mode == "rate" || mode == "profile" || mode == "passes"),
          "usage: pld-source-2d PACKAGE OUTPUT COUNT WIDTH HEIGHT MODE hardware|cpu POOL_THREADS WINDOW QUEUE_MS AHEAD "
          "tier0|coverage2d|coverage2d.front|coverage2d.records HOW [write:FD|compare:FD], where MODE is verify, rate, profile or passes and HOW "
          "frames or runs, or MODE is encode or encode-verify and HOW those or cold, two, cold-two, strips or cold-strips, with "
          "-10 behind it for samples of 10 bits");
  std::optional<rate::Pixels> pixels;
  if (argc == 15) pixels.emplace(argv[14]);
  // A finished file draws a run of equal frames once and the writer repeats it, unless every frame is asked for.
  const auto positions = how == "frames" ? source::Positions::Frames : source::Positions::Runs;
  const U pool = number(argv[8]), window = number(argv[9]), queueMs = number(argv[10]), ahead = number(argv[11]);
  require(pool && window && queueMs, "the loop needs a pool thread, a frame in flight and room on the queue");
  ir::Diagnostics diag;
  auto scene = scene::OpenedScene::open_file(argv[1], diag);
  for (const auto& item : diag.items()) std::cerr << item.to_json() << '\n';
  require(scene && !diag.has_errors() && !scene->package_hash().is_zero(), "expected a built package");
  const auto& grid = scene->evaluator().grid();
  const media::VideoFormat format{number(argv[4]), number(argv[5]), {U(grid.num()), U(grid.den())}, bits};
  const U count = number(argv[3]);
  require(media::validate(format).empty() && count <= scene->duration(), "invalid video settings");
  // The frames' keys, as the daemon has them before it draws: from another opened scene, so that the timed one is new to
  // every frame, and before any clock starts.
  std::vector<ir::Hash> keys;
  if (positions == source::Positions::Runs) {
    source::SceneWorkers planning(scene::OpenedScene::open_file(argv[1], diag));
    keys = source::digests(planning, 0, count, {shutter_steps()});
  }
  std::string why;
  const auto build = ir::blake3(ir::read_file(argv[0], why).value());
  gpu::DeviceOptions options;
  options.validation = validated;
  options.submissionTiming = mode == "profile" || mode == "passes";
  if (executor == "cpu") options.adapter = "llvmpipe";
  // Room for the rings by name: the default is a share of what other processes leave of the device's memory.
  if (encoding)
    options.budgets.surface = (how.ends_with("two") ? 2ull : 1ull) * (window + kEncoderDepth) *
                              (loop::linear_surface_bytes(format.width, format.height, format.bits) + (1u << 20));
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
    if (encoding)
      encode(*d, scene, format, count, argv[2], mode, build, pool, window, queueMs, ahead, overlay, positions, keys, how.starts_with("cold"),
             how.ends_with("two"), how.ends_with("strips"));
    else run(*d, scene, format, count, argv[2], mode, build, pool, window, queueMs, ahead, overlay, positions, keys, pixels ? &*pixels : nullptr);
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
