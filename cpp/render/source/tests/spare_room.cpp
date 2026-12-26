// What keeps a film's frames from being drawn twice, and what it costs: the same frames through the loop, with one thing
// more in each arm. Each run's engine has learned nothing, and loads the meshes with its first frames.
//   bare:   learned sizes asked for as they are, and a window that opens at the first frame's first retry
//   spare:  the engine's own margin on learned sizes (EngineOptions::capacityMargin)
//   window: a window that opens once the first frame is clean (Config::firstAlone), as the engine runs
//   early:  views that count every link asked for (view3d::CountLinks::Requested), so that a first try that overflows
//           several pools reports them all
//   pld-source-spare PACKAGE|w3d FIRST COUNT WIDTH HEIGHT STEPS check|time|edits [LAPS]
// `check` hashes every frame and compares bytes, and the frame keys but for `early`, which is another implementation and
// so another preset; PALLADION_GPU_EXECUTOR=lavapipe runs it on the CPU. `time` takes the arms in turn, each as often in
// each place, for LAPS laps (8), with no validation and nothing read back but by the sink. `w3d` is the synthetic
// 3D shot (perf/tools/w3d) with its camera, movers and overlay moving. One line a run: `again`, the frames submitted more
// than once; `made_again`, the instances made anew before anything of them was submitted, which costs no drawing;
// `ended`, the attempts that ended undelivered, and why. Before it, what was refused. The last lines are medians.
// `edits` takes each frame as an author's edit, one after another, in an engine that keeps what it learns: `apart`, with
// a unit for each view it stores, and `hosted`, with all of them in the frame's own (EngineOptions::hostProducts). It
// compares their bytes when PLD_CHECK is set. PLD_JUMP names the last one's frame: far enough on, its needs are more
// than the engine has learned, and it is drawn again. PLD_BESIDE names the first of a master's 100 frames, which is drawn
// all the while.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>
#include <mutex>
#include <numeric>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/graph/forms.h"
#include "palladion/graph/key.h"
#include "palladion/ir/container.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/perf/w3d.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/loop/tally_view.h"
#include "palladion/render/overlay2d/frame_data.h"
#include "palladion/render/overlay2d/node.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/bridge.h"

namespace {
using namespace palladion;
using namespace palladion::render;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using U = std::uint32_t;
using Bytes = std::uint64_t;

void require(bool ok, const std::string& message) {
  if (!ok) throw std::runtime_error(message);
}

const graph::TodayRoots kRoots{{graph::OutputKind::Rgba8}, false, false};

// PackageSource's preparation, of snapshots that have no package.
class Shot final : public loop::JobSource {
 public:
  Shot(std::shared_ptr<const perf::w3d::Workload> scene, U first, const loop::EngineJob& job,
       std::shared_ptr<loop::ResidentStore> store)
      : scene_(std::move(scene)), first_(first), registry_(job.registry), preset_(job.preset), store_(std::move(store)) {}

  std::shared_ptr<const loop::Described> describe(U, U pos) override {
    ir::Diagnostics diagnostics;
    const auto description = scene::describe_snapshot(scene_->snapshot(first_ + pos), diagnostics);
    require(description != nullptr, "the shot has no frame " + std::to_string(first_ + pos));
    auto built = graph::build_today(*description, *registry_, kRoots);
    require(built.graph.has_value(), "graph construction failed");
    auto shaped = plans_.get(*built.graph, *preset_, *registry_);
    require(shaped.plan != nullptr, shaped.error);
    const auto& settings = *preset_->table.settings;
    regions::ResourceFn resources = [scene = scene_](const ir::Hash& id) -> std::span<const std::uint8_t> {
      const auto at = scene->resources().find(id);
      return at == scene->resources().end() ? std::span<const std::uint8_t>{} : at->second;
    };
    regions::Producers data;
    data.overlay = overlay2d::FrameData::make(*description);
    data.view = std::make_shared<const view3d::FrameData>(description, settings, resources, *store_);
    auto out = std::make_shared<loop::Described>();
    out->residents = data.view->residents();
    const auto bounds = view3d::footprint(data.view);
    out->contexts = {std::make_shared<const regions::FrameContext>(description, settings, std::move(resources),
                                                                  std::move(data), bounds, true)};
    out->graph = std::make_shared<const graph::Graph>(std::move(*built.graph));
    out->canonical = std::move(shaped.canonical);
    out->plan = std::move(shaped.plan);
    const auto key = graph::frame_key(*out->graph);
    for (U i = 0; i < 8; ++i) out->frameKey |= std::uint64_t(key.bytes[i]) << (8 * i);
    return out;
  }

 private:
  const std::shared_ptr<const perf::w3d::Workload> scene_;
  const U first_;
  const std::shared_ptr<const graph::RegistrySnapshot> registry_;
  const std::shared_ptr<const graph::ResolvedPreset> preset_;
  const std::shared_ptr<loop::ResidentStore> store_;
  graph::PlanMemo plans_;
};

loop::EngineJob prepare(gpu::Device& d, U width, U height, U steps, const ir::Hash& build, view3d::CountLinks counts, bool finish) {
  loop::EngineJob job;
  graph::Registry registry;
  graph::register_today_kinds(registry);
  graph::register_engine_forms(registry);
  graph::register_graph_tuning(registry);
  view3d::register_view3d(registry, view3d::ViewStorage::Recyclable, counts);
  regions::register_composite(registry, regions::ViewReads::ActiveTiles);
  if (d.deviceClass() != gpu::DeviceClass::AppleTile)
    regions::register_composite_views(registry, regions::ViewReads::ActiveTiles);
  overlay2d::register_overlay2d(registry);
  loop::register_output_kinds(registry);
  job.registry = registry.freeze();
  if (finish) job.registry = source::add_finish(*job.registry);
  job.preset = source::make_preset("preview", *job.registry, d, [&](schema::PresetT& preset) {
    preset.settings->output_width = width;
    preset.settings->output_height = height;
    preset.settings->shutter_steps = steps;
  });
  job.pipelines = source::warm_pipelines(*job.registry, *job.preset, d);
  job.renderEpoch = source::render_epoch(build, *job.registry, d);
  return job;
}

struct Frame {
  ir::Hash bytes;
  std::uint64_t key = 0;
};
// The raw sink, and the key each frame came with.
class Keyed final : public loop::Sink {
 public:
  Keyed(std::shared_ptr<loop::Sink> raw, std::vector<Frame>& out) : raw_(std::move(raw)), out_(out) {}
  U ring() const override { return raw_->ring(); }
  bool readsBytes() const override { return raw_->readsBytes(); }
  loop::BytesLayout bytesLayout() const override { return raw_->bytesLayout(); }
  std::shared_ptr<gpu::Surface> surface(U index) override { return raw_->surface(index); }
  void onRelease(std::function<void(U)> wake) override { raw_->onRelease(std::move(wake)); }
  void commit(const loop::Output& o) override {
    raw_->commit(o);
    if (o.position < out_.size()) out_[o.position].key = o.frameKey;
  }
  bool drain() override { return raw_->drain(); }
  U finish() override { return raw_->finish(); }
  std::string failure() const override { return raw_->failure(); }

 private:
  std::shared_ptr<loop::Sink> raw_;
  std::vector<Frame>& out_;
};

struct Arm {
  const char* name;
  loop::EngineJob base;
  U margin;
  loop::Mutation rule = loop::Mutation::None;
};
struct Run {
  std::size_t arm = 0;
  std::vector<Frame> frames;
  std::set<U> again;             // positions drawn more than once
  std::map<std::string, U> why;  // of their redraws, by the size that was too small
  U made = 0;                    // instances beyond one for each time a position was drawn
  std::set<std::string> folds;   // the composite's members that ran
  Bytes frame = 0, most = 0;     // a frame's reservation as it first got memory: the mean, the largest
  Bytes held = 0;                // the frame budget's most use, seen at a submission
  double fps = 0;
  std::vector<double> at;        // when each frame was delivered, in ms from the job's start
};

class Film {
 public:
  gpu::Device& device;
  std::vector<Arm> arms;
  std::shared_ptr<source::SceneWorkers> package;  // or
  std::shared_ptr<const perf::w3d::Workload> shot;
  U first = 0, count = 0, width = 0, height = 0;

  std::shared_ptr<loop::JobSource> source(const loop::EngineJob& base, const std::shared_ptr<loop::ResidentStore>& store) const {
    if (shot) return std::make_shared<Shot>(shot, first, base, store);
    std::vector<std::int64_t> asked(count);
    std::iota(asked.begin(), asked.end(), std::int64_t(first));
    return std::make_shared<source::PackageSource>(package, std::move(asked), base.registry, base.preset, store, kRoots,
                                                   source::ViewBounds::Swept, source::Positions::Frames);
  }

  struct Edit {
    ir::Hash bytes;
    double ms = 0;
    Bytes held = 0;  // the frame budget's most use at a submission
    U units = 0, hosted = 0, rounds = 0;  // of its first round: its units, and the products its frame's own unit writes
  };
  // Each frame an edit of its own, when the one before it has ended.
  std::vector<Edit> edits(bool host, bool hash) const {
    std::vector<Edit> out(count);
    std::mutex m;
    loop::EngineOptions options;
    options.hostProducts = host;
    options.onInstance = [&](loop::JobId id, U, bool, const graph::Instance& i) {
      std::lock_guard l(m);
      if (id > count) return;
      Edit& e = out[id - 1];
      if (!e.rounds) e.units = U(i.units.size()), e.hosted = U(i.units.back().products.size());
    };
    options.onSubmitted = [&](gpu::Serial, const std::vector<loop::SubmittedSegment>& segments) {
      std::lock_guard l(m);
      if (segments.front().job > count) return;
      Edit& e = out[segments.front().job - 1];
      e.held = std::max(e.held, device.frameBudget().used());
      e.rounds = std::max(e.rounds, segments.front().round + 1);
    };
    loop::Engine engine(device, options);
    std::atomic<U> filmed{0};
    const auto jobOf = [&](const Film& of, loop::JobId id, loop::Class cls, std::function<void(std::span<const std::uint8_t>)> on) {
      media::LoopRawSinkOptions raw;
      raw.format = {width, height, {30, 1}};
      raw.deliver = [on = std::move(on)](U, std::span<const std::uint8_t> bytes) { return on(bytes), true; };
      std::string why;
      loop::EngineJob job = arms.at(2).base;
      job.spec.id = id;
      job.spec.cls = cls;
      job.spec.streams.push_back({of.count, 0});
      job.source = of.source(job, engine.residents());
      job.sinks.push_back(media::createLoopRawSink(raw, &why));
      require(job.sinks.back() != nullptr, why);
      return job;
    };
    const char* beside = std::getenv("PLD_BESIDE");
    if (beside) {
      Film film = *this;
      film.first = U(std::stoul(beside)), film.count = 100;
      engine.add(jobOf(film, count + 1, loop::Class::Master, [&](auto) { ++filmed; }));
      while (filmed < 8) std::this_thread::sleep_for(1ms);
    }
    const U before = filmed;
    const auto began = Clock::now();
    for (U i = 0; i < count; ++i) {
      Film one = *this;
      one.first += i, one.count = 1;
      if (const char* jump = i + 1 == count ? std::getenv("PLD_JUMP") : nullptr) one.first = U(std::stoul(jump));
      loop::EngineJob job = jobOf(one, i + 1, loop::Class::Edit, [&, i](std::span<const std::uint8_t> bytes) {
        if (hash) out[i].bytes = ir::blake3(bytes);
      });
      const auto start = Clock::now();
      engine.add(std::move(job));
      if (!engine.wait(i + 1, 600s)) std::cerr << "an edit did not end\n", std::_Exit(2);
      out[i].ms = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
      require(engine.failure(i + 1) == loop::Failure::None, engine.failureText(i + 1));
    }
    std::string rate;
    if (beside) {
      require(filmed < 100, "the master ended before the edits");
      rate = " master_fps=" + std::to_string((filmed - before) / std::chrono::duration<double>(Clock::now() - began).count());
      engine.cancel(count + 1);
    }
    if (!engine.settle(60s)) std::cerr << "the edits did not end\n", std::_Exit(2);
    require(!device.errorCount(), "GPU errors");
    std::vector<double> clean, again;
    for (U i = 1; i < count; ++i) (out[i].rounds > 1 ? again : clean).push_back(out[i].ms);
    const auto median = [](std::vector<double>& v) {
      std::ranges::sort(v);
      return v.empty() ? 0 : (v[(v.size() - 1) / 2] + v[v.size() / 2]) / 2;
    };
    std::string units;
    for (const Edit& e : out)
      units += " " + std::to_string(e.units) + "/" + std::to_string(e.hosted) + "/" + std::to_string(e.held / 1'000'000);
    std::printf("edits arm=%s first_ms=%.1f edit_ms=%.1f retried=%zu retried_ms=%.1f%s units/hosted/MB=%s\n",
                host ? "hosted" : "apart", out[0].ms, median(clean), again.size(), median(again), rate.c_str(), units.c_str() + 1);
    std::fflush(stdout);
    return out;
  }

  Run run(std::size_t at, bool hash) const {
    const Arm& arm = arms.at(at);
    Run out;
    out.arm = at;
    out.frames.resize(count);
    out.at.resize(count);
    Clock::time_point start;
    std::mutex m;
    std::map<U, U> made;
    std::map<U, Bytes> charged;                             // by position, its last instance's
    std::map<U, std::set<std::pair<loop::AttemptId, U>>> drawn;  // ... the attempts and rounds that submitted
    std::map<U, std::map<graph::CapacityId, Bytes>> asked;  // by position, what its own draws have shown it needs
    loop::EngineOptions options;
    options.capacityMargin = arm.margin;
    options.core.mutation = arm.rule;
    options.onInstance = [&](loop::JobId, U pos, bool, const graph::Instance& i) {
      Bytes charge = 0;
      for (const graph::Unit& u : i.units) {
        const auto share = device.queueCharge(u.reservation);
        charge += device.frameCharge(u.reservation) + share[0] + share[1];
      }
      std::lock_guard l(m);
      ++made[pos];
      if (drawn[pos].empty()) charged[pos] = charge;
      for (const auto& [id, demand] : i.demands)
        if (std::exchange(asked[pos][id], demand) != demand) ++out.why[id.role];
      for (const graph::Work& w : i.works)
        if (const auto& id = w.implementation; id.contains("composite")) out.folds.insert(id);
    };
    options.onSubmitted = [&](gpu::Serial, const std::vector<loop::SubmittedSegment>& segments) {
      const Bytes used = device.frameBudget().used();
      std::lock_guard l(m);
      for (const loop::SubmittedSegment& s : segments) drawn[s.pos].emplace(s.att, s.round);
      out.held = std::max(out.held, used);
    };
    loop::Engine engine(device, options);
    media::LoopRawSinkOptions raw;
    raw.format = {width, height, {30, 1}};
    raw.deliver = [&](U at, std::span<const std::uint8_t> bytes) {
      if (at >= count) return false;
      out.at[at] = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
      if (hash) out.frames[at].bytes = ir::blake3(bytes);
      return true;
    };
    std::string why;
    auto sink = media::createLoopRawSink(raw, &why);
    require(sink != nullptr, why);
    loop::EngineJob job = arm.base;
    job.spec.id = 1;
    job.spec.streams.push_back({count, 0});
    job.source = source(arm.base, engine.residents());
    job.sinks.push_back(std::make_shared<Keyed>(std::move(sink), out.frames));
    start = Clock::now();
    engine.add(std::move(job));
    const bool ended = engine.wait(1, 3600s);
    out.fps = count / std::chrono::duration<double>(Clock::now() - start).count();
    if (!ended || !engine.settle(60s)) {
      std::cerr << "the job did not end\n";
      std::_Exit(2);
    }
    require(engine.failure(1) == loop::Failure::None, engine.failureText(1));
    require(!device.errorCount(), "GPU errors");
    for (const auto& [pos, by] : drawn) {
      if (by.size() > 1) out.again.insert(pos);
      out.made += made[pos] - U(by.size());
      out.frame += charged[pos] / count, out.most = std::max(out.most, charged[pos]);
    }
    std::string folds, again, short_of, lost, counts;
    engine.read([&](const loop::Core& c) {
      const loop::CoreCounters& n = loop::counters(c);
      for (const auto& [what, k] : {std::pair{"revocations", n.revocations}, {"pool_fallbacks", n.poolFallbacks},
                                    {"takeovers", n.takeovers}, {"chain_takeovers", n.chainTakeovers}})
        counts += std::string(" ") + what + "=" + std::to_string(k);
      for (const auto& [id, r] : c.attemptRecords())
        if (r.cause != loop::Cause::None) lost += (lost.empty() ? "" : ",") + std::to_string(r.pos) + ":" + loop::name(r.cause);
      for (const auto& [key, r] : c.positionRecords())
        for (const loop::StageNote& n : r.stages)
          if (!n.done) std::printf("spare   position %u attempt %llu unit %u: %s\n", std::get<2>(key),
                                   (unsigned long long)n.att, n.unit, n.reason.c_str());
    });
    for (const std::string& id : out.folds) folds += " " + id;
    for (const U pos : out.again) again += (again.empty() ? "" : ",") + std::to_string(pos);
    for (const auto& [role, n] : out.why) short_of += (short_of.empty() ? "" : ",") + role + ":" + std::to_string(n);
    std::printf("spare arm=%s frames=%u again=%zu fps=%.3f frame_B=%llu most_B=%llu held_B=%llu folds=%s first_ms=%.0f 8th_ms=%.0f "
                "short_of=%s again_at=%s made_again=%u ended=%s%s\n", arm.name, count,
                out.again.size(), out.fps, (unsigned long long)out.frame, (unsigned long long)out.most,
                (unsigned long long)out.held, folds.c_str() + !folds.empty(), out.at.front(),
                out.at[std::min(count, 8u) - 1], short_of.c_str(), again.c_str(), out.made, lost.c_str(), counts.c_str());
    std::fflush(stdout);
    return out;
  }
};
}  // namespace

int main(int argc, char** argv) try {
  require(argc == 8 || argc == 9, "usage: pld-source-spare PACKAGE|w3d FIRST COUNT WIDTH HEIGHT STEPS check|time|edits [LAPS]");
  const auto number = [&](int i) { return U(std::stoul(argv[i])); };
  const std::string what = argv[1], mode = argv[7];
  require(mode == "check" || mode == "time" || mode == "edits", "check, time or edits?");
  const bool edits = mode == "edits", check = mode == "check" || (edits && std::getenv("PLD_CHECK"));
  const U steps = number(6), laps = argc == 9 ? number(8) : check ? 1 : 8;
  std::string why;
  gpu::DeviceOptions options;
  options.validation = check;
  const char* executor = std::getenv("PALLADION_GPU_EXECUTOR");
  const bool cpu = executor && std::string(executor) == "lavapipe";
  if (cpu) options.adapter = "llvmpipe";
  auto device = gpu::Device::create(options, &why);
  require(device != nullptr, why);
  require(cpu || device->facts().executor == gpu::Executor::Hardware, "expected a GPU");
  require(device->validationState().on() == check, "validation is not as asked");
  Film film{*device, {}, {}, {}, number(2), number(3), number(4), number(5)};
  if (what == "w3d") {
    film.shot = std::make_shared<const perf::w3d::Workload>(perf::w3d::Options{.frames = 417, .steps = steps});
  } else {
    ir::Diagnostics diag;
    auto scene = scene::OpenedScene::open_file(what, diag);
    for (const auto& item : diag.items()) std::cerr << item.to_json() << '\n';
    require(scene != nullptr, "the package does not open");
    film.package = std::make_shared<source::SceneWorkers>(scene);
  }
  {
    const auto build = ir::blake3(ir::read_file(argv[0], why).value());
    const auto base = [&](view3d::CountLinks counts) { return prepare(*device, film.width, film.height, steps, build, counts, film.package && film.package->brought.finish); };
    const loop::EngineJob today = base(view3d::CountLinks::Granted);
    const U margin = loop::EngineOptions{}.capacityMargin;
    constexpr auto kAtRetry = loop::Mutation::WindowOpensAtRetry;
    film.arms = {{"bare", today, 0, kAtRetry}, {"spare", today, margin, kAtRetry}, {"window", today, margin},
                 {"early", base(view3d::CountLinks::Requested), margin}};
  }
  std::printf("spare %s first=%u count=%u %ux%u steps=%u adapter=%s\n", what.c_str(), film.first, film.count, film.width,
              film.height, steps, device->facts().adapter.c_str());
  if (edits) {
    if (!check) film.edits(true, false);  // the device's own warm-up, not counted
    std::vector<Film::Edit> was;
    U differ = 0;
    for (U lap = 0; lap < laps; ++lap)
      for (const bool host : {lap % 2 == 1, lap % 2 == 0}) {
        const auto now = film.edits(host, check);
        for (U k = 0; k < was.size(); ++k) differ += now[k].bytes != was[k].bytes;
        was = now;
      }
    if (check) std::printf("edits bytes differ in %u frames\n", differ);
    device->wait(device->mark());
    return differ > 0;
  }
  std::vector<Run> runs;
  if (!check) film.run(2, false);  // the device's own warm-up, not counted
  for (U lap = 0; lap < laps; ++lap)  // four laps: every arm in every place, and after every other arm
    for (const std::size_t arm : {0, 1, 3, 2}) runs.push_back(film.run((arm + lap) % 4, check));
  U bytes = 0, keys = 0;
  for (const Run& r : runs)
    for (U k = 0; k < film.count; ++k) {
      bytes += r.frames[k].bytes != runs.front().frames[k].bytes;
      keys += r.arm != 3 && r.frames[k].key != runs.front().frames[k].key;
    }
  for (std::size_t arm = 0; arm < film.arms.size(); ++arm) {
    std::vector<double> fps, eighth;
    std::size_t again = 0;
    for (const Run& r : runs)
      if (r.arm == arm) fps.push_back(r.fps), eighth.push_back(r.at[std::min(film.count, 8u) - 1]), again += r.again.size();
    const auto median = [](std::vector<double>& v) {
      std::ranges::sort(v);
      return (v[(v.size() - 1) / 2] + v[v.size() / 2]) / 2;
    };
    const double n = double(fps.size());
    std::printf("spare median arm=%s laps=%.0f fps=%.3f 8th_ms=%.0f again=%.1f of %u\n", film.arms[arm].name, n, median(fps),
                median(eighth), double(again) / n, film.count);
  }
  if (check) std::printf("spare bytes differ in %u frames\n", bytes);
  std::printf("spare keys differ in %u frames\n", keys);
  device->wait(device->mark());
  return bytes || keys;
} catch (const std::exception& e) {
  std::cerr << "spare: " << e.what() << '\n';
  return 1;
}
