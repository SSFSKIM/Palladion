// A frame's own flat 2D by each of the 2D function's two executors: the front passes on the GPU, and the CPU's records,
// which the GPU only composites. Each frame is drawn alone, as an author's preview asks for one, by both in turns; their
// pictures are compared; and what is known of the frame before it is drawn is written beside the times, since a rule that
// chooses between the two has nothing else to go by. See video.md, "Which executor on a Mac".
//   pld-source-steps PACKAGE OUTPUT WIDTH HEIGHT LAPS hardware|cpu FRAME...
// PLD_SECONDS: no further frame begins once so many have passed. PLD_PIPELINE_CACHE: video_job.h.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include <time.h>

#include "front_cost.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/media/pictures.h"
#include "palladion/render/coverage2d/frame_data.h"
#include "palladion/render/coverage2d/node.h"
#include "palladion/render/coverage2d/outline.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/render/regions/worker.h"
#include "video_job.h"

namespace {
using namespace palladion;
using namespace palladion::render;
using namespace std::chrono_literals;
using namespace source::rate;
using Clock = std::chrono::steady_clock;
using U = std::uint32_t;
using Ns = std::uint64_t;

// An author looks between two pictures: the device has come to rest when the next is asked for.
constexpr auto kRest = 50ms;

Ns clock_of(clockid_t id) {
  timespec t{};
  require(clock_gettime(id, &t) == 0, "no CPU clock");
  return Ns(t.tv_sec) * 1'000'000'000 + Ns(t.tv_nsec);
}
Ns since(Clock::time_point t) { return Ns(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - t).count()); }

struct Arm {
  const char* name;
  loop::EngineJob base;
  source::OverlayStores stores = source::OverlayStores::make();  // as a daemon keeps them over the pictures it is asked for
  std::shared_ptr<graph::PlanMemo> plans = std::make_shared<graph::PlanMemo>();
};

// One picture: from its description to its bytes on the CPU.
struct Alone {
  Ns took = 0, cpu = 0, gpu = 0;  // gpu: what any of its submissions ran in
  bool front = false;             // the front passes drew it
  std::vector<std::uint8_t> bytes;
};

// The source, with the frame's data in hand once it is described.
class Watched final : public loop::JobSource {
 public:
  explicit Watched(std::shared_ptr<loop::JobSource> of) : of_(std::move(of)) {}
  std::shared_ptr<const loop::Described> describe(U stream, U pos) override {
    auto out = of_->describe(stream, pos);
    std::lock_guard l(m_);
    if (out && out->refusal.empty() && !out->contexts.empty()) context_ = out->contexts[0];
    return out;
  }
  U frames(U stream, U pos) const override { return of_->frames(stream, pos); }
  // The records are built for whoever composites them, and for nobody else.
  bool front() const {
    std::lock_guard l(m_);
    if (!context_ || !context_->producers.coverage) return false;
    for (const auto& step : context_->producers.coverage->drawn()->overlay)
      if (step && context_->producers.coverage->find(step->hash)) return false;
    return true;
  }

 private:
  const std::shared_ptr<loop::JobSource> of_;
  mutable std::mutex m_;
  std::shared_ptr<const regions::FrameContext> context_;
};

class Previews {
 public:
  Previews(gpu::Device& device, std::shared_ptr<const scene::OpenedScene> scene, const media::VideoFormat& format, const ir::Hash& build)
      : device_(device), format_(format), makes_(std::make_shared<source::SceneWorkers>(scene, source::Brought{.blobs = media::usualBlobs()})),
        given_(std::make_shared<source::SceneWorkers>(scene, makes_->brought, "", [this](std::int64_t) { return described_; })),
        engine_(device, options()) {
    for (const char* name : {coverage2d::kFront, coverage2d::kRecords}) arms.push_back({name, prepare(device, format, build, name, false, scene->may_finish(), *makes_)});
  }

  // The frame that is drawn next, by whichever arm.
  std::shared_ptr<const scene::FrameDescription> describe(std::int64_t frame) {
    const Arm& any = arms[0];
    ir::Diagnostics diag;
    described_ = makes_->describe(frame, source::blur_of(*any.base.preset, *any.base.registry, false, source::Kept::Worlds, false), diag);
    require(described_ && !diag.has_errors(), "frame " + std::to_string(frame) + " has no description");
    return described_;
  }

  Alone draw(Arm& arm, std::int64_t frame) {
    Alone out;
    loop::EngineJob job = arm.base;
    job.spec.id = ++last_;
    job.spec.cls = loop::Class::Edit;
    job.spec.window = 1;
    // None finds what one before it has published.
    const std::string epoch = arm.base.renderEpoch.hex() + std::to_string(last_);
    job.renderEpoch = ir::blake3({reinterpret_cast<const std::uint8_t*>(epoch.data()), epoch.size()});
    const auto source = std::make_shared<Watched>(std::make_shared<source::PackageSource>(
        given_, std::vector<std::int64_t>{frame}, arm.base.registry, arm.base.preset, engine_.residents(),
        graph::TodayRoots{{graph::OutputKind::Rgba8}, false, false, false}, source::ViewBounds::Whole, source::Positions::Frames,
        std::span<const ir::Hash>{}, arm.stores, arm.plans));
    job.source = source;
    job.spec.streams.push_back({1, 0});
    Clock::time_point begun;
    Ns cpu = 0;
    media::LoopRawSinkOptions raw;
    raw.format = format_;
    raw.deliver = [&](U, std::span<const std::uint8_t> bytes) {
      out.took = since(begun), out.cpu = clock_of(CLOCK_PROCESS_CPUTIME_ID) - cpu;
      out.bytes.assign(bytes.begin(), bytes.end());
      return true;
    };
    std::string why;
    auto sink = media::createLoopRawSink(raw, &why);
    require(sink != nullptr, why);
    job.sinks.push_back(sink);
    {
      std::lock_guard l(m_);
      serials_.clear();
    }
    std::this_thread::sleep_for(kRest);
    cpu = clock_of(CLOCK_PROCESS_CPUTIME_ID), begun = Clock::now();
    engine_.add(std::move(job));
    const bool done = engine_.wait(last_, 120s);
    if (!done || !engine_.settle(60s)) {  // with callbacks outstanding nothing may be torn down
      std::cerr << "a picture did not end and settle; nothing recorded\n";
      std::_Exit(2);
    }
    require(engine_.failure(last_) == loop::Failure::None, engine_.failureText(last_));
    require(!device_.errorCount() && !out.bytes.empty(), "no clean picture");
    out.front = source->front();
    out.gpu = busy();
    return out;
  }

  std::vector<Arm> arms;

 private:
  loop::EngineOptions options() {
    loop::EngineOptions o;
    o.onSubmitted = [this](gpu::Serial serial, const auto&) {
      std::lock_guard l(m_);
      serials_.push_back(serial);
    };
    return o;
  }
  Ns busy() {
    std::vector<std::pair<Ns, Ns>> spans;
    std::lock_guard l(m_);
    for (const gpu::Serial serial : serials_) try {
        if (const auto c = device_.wait(serial); c.gpuEndNs > c.gpuStartNs) spans.emplace_back(c.gpuStartNs, c.gpuEndNs);
      } catch (const gpu::SubmissionFailed&) {  // one without the room it needed, made again
      }
    std::ranges::sort(spans);
    Ns all = 0, end = 0;
    for (const auto& [a, b] : spans)
      if (b > end) all += b - std::max(a, end), end = b;
    return all;
  }

  gpu::Device& device_;
  const media::VideoFormat format_;
  std::shared_ptr<const scene::FrameDescription> described_;
  const std::shared_ptr<source::SceneWorkers> makes_, given_;  // given_ hands out described_
  std::mutex m_;
  std::vector<gpu::Serial> serials_;
  loop::Engine engine_;
  loop::JobId last_ = 0;
};

// What the rules price a pass at, every one of its dispatches made (graph::Cost).
Ns price(const graph::Cost& cost, std::span<const graph::Count> counts, std::uint64_t units) {
  double fs = double(cost.fixed.value()) * cost.dispatches + double(cost.unit.value()) * double(units);
  for (const auto& p : cost.counts)
    if (const auto n = std::ranges::find(counts, p.name, &graph::Count::name); n != counts.end()) fs += double(p.price.value()) * double(n->total) * (n->per_dispatch ? cost.dispatches : 1);
  return Ns(fs / 1e6);
}

// Of a frame before anything of it is drawn on the GPU, and the time of one thread for what each executor asks of the CPU.
class Figures {
 public:
  Figures(std::shared_ptr<const scene::OpenedScene> scene, const schema::PresetSettingsT& settings)
      : resources_([scene](const ir::Hash& id) -> std::span<const std::uint8_t> { return scene->evaluator().resource(id).value_or(std::span<const std::uint8_t>{}); }), settings_(settings) {}

  // `before`: the frame that a film has drawn last, null for none.
  std::string json(const std::shared_ptr<const scene::FrameDescription>& frame, const std::shared_ptr<const scene::FrameDescription>& before) {
    if (frame->overlay.empty() || !frame->overlay[0]) return "null";
    const ir::Hash step = frame->overlay[0]->hash;
    const regions::WorkerScope scope(nullptr, nullptr, &executor_);
    std::shared_ptr<const coverage2d::FrameData> data;
    // By itself, and then as the next frame of a film, whose stores hold what the one before it left: least of two.
    std::array<Ns, 4> least;
    least.fill(~Ns(0));
    for (int lap = 0; lap < 2; ++lap)
      for (const bool film : {false, true}) {
        if (film && !before) continue;
        Stores s;
        if (film) s.make(), take(before, before->overlay.empty() || !before->overlay[0] ? step : before->overlay[0]->hash, s);
        const Took t = take(frame, step, s);
        least[film] = std::min(least[film], t.records), least[2 + film] = std::min(least[2 + film], t.front);
        data = t.data;
      }
    const regions::FrameContext context(frame, settings_, resources_);
    const auto& drawn = *data->find(step);
    const auto& u = data->find_front(step)->upload;
    std::ostringstream out;
    out << "{\"steps\":" << frame->overlay.size() << ",\"over_3d\":" << (source::has_3d(*frame) ? "true" : "false")
        << ",\"points\":" << data->points(step, context) << ",\"records_cpu_ns\":" << ns(least[0]) << ",\"records_cpu_film_ns\":" << ns(least[1])
        << ",\"front_cpu_ns\":" << ns(least[2]) << ",\"front_cpu_film_ns\":" << ns(least[3]);
    if (!drawn.error.empty()) out << ",\"records_error\":" << std::quoted(drawn.error);
    else records(out, drawn);
    if (!u) out << ",\"front_refusal\":" << std::quoted(u.refusal);
    else front(out, u);
    return out.str() + "}";
  }

 private:
  struct Stores {
    std::shared_ptr<coverage2d::OutlineStore> outlines;
    std::shared_ptr<coverage2d::CpuReuse> reuse;
    std::shared_ptr<coverage2d::bin::PathStore> paths;
    std::shared_ptr<coverage2d::SoftStore> soft;
    void make() {
      outlines = std::make_shared<coverage2d::OutlineStore>(), reuse = std::make_shared<coverage2d::CpuReuse>();
      paths = std::make_shared<coverage2d::bin::PathStore>(), soft = std::make_shared<coverage2d::SoftStore>();
    }
  };
  struct Took {
    Ns records = 0, front = 0;
    std::shared_ptr<const coverage2d::FrameData> data;
  };
  static std::string ns(Ns v) { return v == ~Ns(0) ? "null" : std::to_string(v); }

  Took take(const std::shared_ptr<const scene::FrameDescription>& frame, const ir::Hash& step, const Stores& s) {
    Took out;
    const regions::FrameContext context(frame, settings_, resources_);
    out.data = coverage2d::FrameData::make(frame, s.outlines, s.reuse, s.paths, coverage2d::LightSteps::Cpu, s.soft);
    const Ns a = clock_of(CLOCK_THREAD_CPUTIME_ID);
    out.data->front(step, context);
    const Ns b = clock_of(CLOCK_THREAD_CPUTIME_ID);
    out.data->build(step, context);
    out.records = clock_of(CLOCK_THREAD_CPUTIME_ID) - b, out.front = b - a;
    return out;
  }

  static void records(std::ostringstream& out, const coverage2d::StepData& step) {
    const coverage2d::TileLists& l = step.lists;
    const auto bytes = coverage2d::stream_bytes(l, *step.drawn);
    const auto paints = step.drawn->paints();
    const auto counts = coverage2d::parts::list_counts(l);
    const auto total = [&](const char* name) { return std::ranges::find(counts, name, &graph::Count::name)->total; };
    const auto& row = *std::ranges::find(coverage2d::cost_rows(), gpu::DeviceClass::AppleTile, &coverage2d::CostRow::device_class);
    out << ",\"draws\":" << paints.draws.size() << ",\"groups\":" << (l.plain ? 0 : l.ends ? 1 : 0)
        // Where all are of one colour each the two executors promise the same bytes (Options::exact).
        << ",\"solid\":" << (std::ranges::all_of(paints.draws, [](const auto& p) { return p.kind() == PAINT_SOLID && !p.edge; }) ? "true" : "false")
        << ",\"tiles\":" << l.empty.count + l.flat.count + l.stored_tiles() << ",\"empty\":" << l.empty.count << ",\"flat\":" << l.flat.count
        << ",\"stored\":" << l.stored_tiles() << ",\"few\":" << l.few.count << ",\"many\":" << l.many.count << ",\"drawn\":" << l.drawn.count + l.lit.count + l.brush.count
        << ",\"complex\":" << total(coverage2d::kComplexTiles) << ",\"entries\":" << l.edged_work.entries << ",\"deepest\":" << l.edged_work.worst.entries
        << ",\"payload\":" << l.edged_work.payload << ",\"batch_entries\":" << l.complex_work.batch_entries << ",\"level_entries\":" << l.level_entries
        << ",\"most_level_entries\":" << l.most_level_entries << ",\"records_bytes\":" << bytes.tiles + bytes.words + bytes.paints
        << ",\"composite_priced_ns\":" << price(row.compose, counts, total(coverage2d::kTiles));
  }

  static void front(std::ostringstream& out, const coverage2d::bin::Upload& u) {
    using namespace coverage2d::parts;
    const auto& b = u.bounds;
    const char* slow = too_long(u);
    out << ",\"front_folds\":" << (u.folds ? "true" : "false") << ",\"front_too_long\":" << (slow ? "\"" + std::string(slow) + "\"" : "null")
        << ",\"front_draws\":" << u.draws.size() << ",\"path_words\":" << u.path_words << ",\"verbs\":" << b.verbs << ",\"chords\":" << b.chords
        << ",\"path_tiles\":" << b.path_tiles << ",\"incidences\":" << b.incidences << ",\"edged\":" << b.edged << ",\"edge_pixels\":" << b.edge_pixels
        << ",\"max_entries\":" << b.max_entries << ",\"deep_tiles\":" << b.deep_tiles << ",\"held\":" << b.held << ",\"steps_weight\":" << b.steps_weight
        << ",\"max_steps_weight\":" << b.max_steps_weight << ",\"front_bytes\":" << u.draws.size() * sizeof(coverage2d::bin::Draw) + 4 * u.tables.size() + 4ull * u.path_words;
    Ns all = 0, dispatches = 0;
    out << ",\"front_priced\":{";
    for (U k = 0, n = 0; k < kAllKernels; ++k) {
      if ((!u.folds && k >= kKernels) || k == FlatIds) continue;  // the ids are drawn for nobody here
      const Timed t = coverage2d::parts::timed(Kernel(k), u);
      if (k > Edged && k != FoldAny) continue;  // Edged is priced for all of its kind, and the kernels by runs as those they stand for
      out << (n++ ? "," : "") << '"' << kNames[k] << "\":[" << t.parts << ',' << t.ns << ']';
      all += t.parts * t.ns, dispatches += t.parts;
    }
    out << "},\"front_priced_ns\":" << all << ",\"front_dispatches\":" << dispatches;
  }
  static constexpr const char* kNames[] = {"draws", "bases", "chords", "count", "rows", "offsets", "place", "records", "tiles", "batches", "any", "flat_ids",
                                           "fold", "fold_deep", "cover", "pixels", "cover_deep", "lay", "levels", "", "", "", "", "", "", "", "", "", "", "fold_any"};
  static_assert(std::size(kNames) == coverage2d::parts::FoldAny + 1);

  coverage2d::CpuExecutor executor_;
  const regions::ResourceFn resources_;
  const schema::PresetSettingsT settings_;
};

// How far two pictures of the same frame lie apart, in codes of 255.
struct Apart {
  std::uint64_t pixels = 0, past_one = 0;
  U worst = 0, x = 0, y = 0;
};
Apart apart(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b, U width) {
  require(a.size() == b.size() && a.size() % 4 == 0, "the pictures' sizes differ");
  Apart out;
  if (!std::memcmp(a.data(), b.data(), a.size())) return out;
  for (std::size_t i = 0; i < a.size(); i += 4) {
    U most = 0;
    for (std::size_t c = 0; c < 4; ++c) most = std::max(most, U(std::abs(int(a[i + c]) - int(b[i + c]))));
    out.pixels += most > 0, out.past_one += most > 1;
    if (most > out.worst) out.worst = most, out.x = U(i / 4 % width), out.y = U(i / 4 / width);
  }
  return out;
}

void write(std::ostream& out, const Alone& first, const std::vector<Alone>& later, bool steady) {
  const auto list = [&](const char* name, Ns Alone::* of) {
    out << '"' << name << "\":[" << first.*of;
    for (const Alone& a : later) out << ',' << a.*of;
    out << "],";
  };
  out << '{';
  list("ns", &Alone::took), list("cpu_ns", &Alone::cpu), list("gpu_ns", &Alone::gpu);
  out << "\"front\":" << (first.front ? "true" : "false") << ",\"steady\":" << (steady ? "true" : "false") << '}';
}
}  // namespace

int main(int argc, char** argv) try {
  const std::string executor = argc > 6 ? argv[6] : "";
  require(argc > 7 && (executor == "hardware" || executor == "cpu"), "usage: pld-source-steps PACKAGE OUTPUT WIDTH HEIGHT LAPS hardware|cpu FRAME...");
  const std::filesystem::path output = argv[2];
  require(!std::filesystem::exists(output), output.string() + " already exists");
  const U laps = number(argv[5]);
  require(laps > 1, "the first picture of each executor is warm-up for its stores: two laps at least");
  ir::Diagnostics diag;
  auto scene = scene::OpenedScene::open_file(argv[1], diag);
  for (const auto& item : diag.items()) std::cerr << item.to_json() << '\n';
  require(scene && !diag.has_errors(), "expected a built package");
  const auto& grid = scene->evaluator().grid();
  const media::VideoFormat format{number(argv[3]), number(argv[4]), {U(grid.num()), U(grid.den())}, 8};
  require(media::validate(format).empty(), "invalid size");
  std::string why;
  const auto build = ir::blake3(ir::read_file(argv[0], why).value());
  gpu::DeviceOptions options;
  options.validation = false;
  options.submissionTiming = true;
  if (executor == "cpu") options.adapter = "llvmpipe";
  options.pipelineCache = kept_pipelines();
  auto device = gpu::Device::create(options, &why);
  require(device != nullptr, why);
  require(!device->validationState().on(), "a timed run is not validated");
  std::cerr << "steps adapter=" << device->facts().adapter << " driver=" << device->facts().driver << '\n';

  std::ostringstream rows;
  U different = 0;
  {
    Previews previews(*device, scene, format, build);
    Figures figures(scene, *previews.arms[0].base.preset->table.settings);
    const auto frames = [&] {
      std::vector<std::int64_t> all;
      for (int a = 7; a < argc; ++a) all.push_back(number(argv[a]));
      return all;
    }();
    previews.describe(frames[0]);
    for (Arm& arm : previews.arms) previews.draw(arm, frames[0]);  // the engine's first of its kind
    const char* bound = std::getenv("PLD_SECONDS");
    const auto began = Clock::now();
    for (std::size_t i = 0; i < frames.size(); ++i) {
      if (i && bound && since(began) > Ns(number(bound)) * 1'000'000'000) break;  // what is drawn is told
      const std::int64_t f = frames[i];
      const auto before = f ? previews.describe(f - 1) : nullptr;
      const auto described = previews.describe(f);
      std::array<std::vector<Alone>, 2> drawn;
      std::array<bool, 2> steady{true, true};
      for (U lap = 0; lap < laps; ++lap)
        for (std::size_t k = 0; k < 2; ++k) {
          const std::size_t arm = (i + lap + k) % 2;  // each goes first in every other lap
          Alone a = previews.draw(previews.arms[arm], f);
          if (lap) steady[arm] = steady[arm] && a.bytes == drawn[arm][0].bytes, a.bytes = {};
          drawn[arm].push_back(std::move(a));
        }
      const Apart d = apart(drawn[0][0].bytes, drawn[1][0].bytes, format.width);
      different += d.pixels > 0;
      rows << (i ? "," : "") << "\n{\"frame\":" << f << ",\"figures\":" << figures.json(described, before);
      for (std::size_t k = 0; k < 2; ++k) {
        const Alone first = std::move(drawn[k][0]);
        drawn[k].erase(drawn[k].begin());
        rows << (k ? ",\"records\":" : ",\"front\":");
        write(rows, first, drawn[k], steady[k]);
      }
      rows << ",\"apart\":{\"pixels\":" << d.pixels << ",\"past_one\":" << d.past_one << ",\"worst\":" << d.worst << ",\"at\":[" << d.x << ',' << d.y << "]}}";
    }
  }
  device->wait(device->mark());
  require(!device->errorCount(), "GPU errors after teardown");
  std::ofstream f;
  f.exceptions(std::ios::failbit | std::ios::badbit);
  f.open(output);
  f << "{\"package\":\"" << scene->package_hash().hex() << "\",\"adapter\":" << std::quoted(device->facts().adapter) << ",\"width\":" << format.width
    << ",\"height\":" << format.height << ",\"laps\":" << laps << ",\"different\":" << different << ",\"frames\":[" << rows.str() << "]}\n";
  f.close();
  return 0;
} catch (const std::exception& e) {
  std::cerr << "source-steps: " << e.what() << '\n';
  return 1;
}
