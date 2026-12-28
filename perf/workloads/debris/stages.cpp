// pld-frame-stages: what each stage of a frame costs in the frame loop, for a package (perf/workloads/debris, counts).
//
//   pld-frame-stages serve
//       The same as the lines below, one on each line of standard input, on one device and one set of pipelines: for a
//       program that asks for many. A line that fails is answered by {"failed": why}, and the next one goes on.
//   pld-frame-stages ladder PACKAGE FIRST COUNT WIDTH HEIGHT 1|film
//       Any package, 2D or 3D, all in one: what its frames hold; a frame's describing and its making (graph, key and the
//       nodes' input) on one thread; `rate` over COUNT frames (fewer where a frame takes long); `held`, without describing
//       and making; and the GPU time of each pass over a few frames, as `passes`. (perf/workloads/counts)
//   pld-frame-stages cpu PACKAGE FIRST COUNT WIDTH HEIGHT STEPS
//       One thread, no GPU: per frame the milliseconds of describing it, of its graph and key, of the renderer's records
//       (view3d::prepare_view), of all its frame data (the records again, and each draw's mesh found), and for two views of
//       their motions; and what of describing is hashing (every draw sealed again and the section's hash); the bytes that a
//       frame's description, its records and the program hold.
//   pld-frame-stages figures PACKAGE FIRST COUNT WIDTH HEIGHT STEPS
//       No GPU: per frame the milliseconds of describing it and of bending the meshes of its figures, each at every moment of the
//       shutter, on one thread and on all; how many meshes, poses, points, joints and shape keys that is, and how many keys are on.
//   pld-frame-stages described PACKAGE FIRST COUNT WIDTH HEIGHT STEPS
//       Frames described as the loop has them, on one thread, and none drawn: the milliseconds of the first and of each after it, how many
//       nodes the last one's graph has, by kind, and on standard error why a shutter is drawn at every step.
//   pld-frame-stages rate|passes|held PACKAGE FIRST COUNT WIDTH HEIGHT STEPS [POOL WINDOW]
//       The frame loop on the GPU, the pictures staying there, as for an encoder that takes no time. `rate`: frames a second,
//       and per frame the pool's threads' time, the writing of what the passes read, the placing and the encoding of
//       commands. `held`: the same with every frame described and prepared before the clock starts, so without those stages.
//       `passes`: the GPU time of each pass, with a pair of timestamps round every one, in program order. TIMELINE names a
//       file that gets a line a submission, in the order they were made (of a ladder a file each, .rate, .held and .passes): when it had been handed over (this machine's clock, ns),
//       from when to when the card had it (the card's), and its segments: frame, unit, round, and p for one made for a product.
//   pld-frame-stages plan DEVICE WIDTH HEIGHT STEPS POOL WINDOW MODE OUT PACKAGE:FIRST:COUNT ...
//       A measuring branch's (graph/probe.h): every step between a described frame and a recorded one, by thread time, into OUT for
//       plan_cost.py. DEVICE is vulkan_core or apple_tile, drawn on by no GPU (gpu::trace), or gpu, this machine's own. MODE is
//       film:N, the packages in a row as one film's shots, N times; or edit:N or edit-kept:N, one frame at a time and of each package
//       in turn, as the pictures an author waits for, with a memo of plans each as the daemon has it, or one for all.
//   pld-frame-stages table COUNT STEPS
//       No package and no engine: the least that placing COUNT moving copies costs a processor, from a table of their places,
//       axes, sizes and rates, evaluated as the debris moves, into one 3 x 4 matrix a copy and step. The figure that a node
//       which states many copies is held against, on one thread and on all.
//
// STEPS is the shutter's: 1, 8, 8v for eight steps from two views (view3d/shutter.h), or `film`, what a finished video has
// of itself (cpp/daemon/jobs/src/loop_request.cpp, blur_of): 8v for a frame with 3D in it, and 1 for one without. One JSON
// object on standard output. With PATHS in the environment the cards are drawn from their paths, and not read as pictures
// (view3d/card_pictures.h); with TAPE the preset is `preview`, whose formulas the interpreter works out and not kernels of
// their own; with TIER0 the 2D is drawn by today's function; DUMP names a file that gets the frames' RGBA; EDGES is from how much
// on a sharp frame's edges are cleaned (view3d's kEdgeContrasts, 0 none, as a video has them; else the engine's). A package's blobs
// (meshes given over time, pictures) are read from the store PALLADION_BLOB_ROOT names, else from the user's own.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <ctime>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <mutex>
#include <iostream>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#ifdef __GLIBC__
#include <malloc.h>
#endif

#include "../../../cpp/render/source/tests/loop_rate.h"
#include "palladion/eval/scene.h"
#include "palladion/eval/skin.h"
#include "palladion/gpu/trace.h"
#include "palladion/graph/key.h"
#include "palladion/graph/probe.h"
#include "palladion/ir/container.h"
#include "palladion/ir/look.h"
#include "palladion/ir/self_check.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/media/pictures.h"
#include "palladion/render/source/film.h"
#include "palladion/render/source/package.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/regions/worker.h"
#include "palladion/render/source/setup.h"
#include "palladion/render/view3d/lit.h"
#include "palladion/render/view3d/shutter.h"
#include "palladion/render/view3d/view.h"
#include "palladion/scene/hashes.h"

namespace {
using namespace palladion;
using namespace palladion::render;
using U = std::uint32_t;
using Clock = std::chrono::steady_clock;

void require(bool ok, const std::string& why) {
  if (!ok) throw std::runtime_error(why);
}

double ms(Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }

double median(std::vector<double> v) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  return v.size() % 2 ? v[v.size() / 2] : (v[v.size() / 2 - 1] + v[v.size() / 2]) / 2;
}

double held_mb() {  // of this process, now
#ifdef __linux__
  std::ifstream f("/proc/self/statm");
  std::uint64_t all = 0, resident = 0;
  f >> all >> resident;
  return double(resident) * 4096 / 1e6;
#else
  return 0;
#endif
}

struct Row {
  std::ostringstream out;
  const char* comma = "{";
  void add(const std::string& name, double v) {
    char text[32];
    std::snprintf(text, sizeof text, "%.4g", v);
    out << comma << '"' << name << "\":" << text, comma = ",";
  }
  void add(const std::string& name, const std::string& v) { out << comma << '"' << name << "\":\"" << v << '"', comma = ","; }
  void print() { std::cout << out.str() << "}" << std::endl; }
};

// The store of what a package keeps beside it, as meshes whose points are given over time: with every blob's bytes, which the
// usual one leaves out for who doesn't ask for the whole of it.
struct Blobs final : ir::Blobs {
  Held open(const ir::Hash& id, bool) const override { return from->open(id, true); }
  std::shared_ptr<const ir::Blobs> from = media::usualBlobs();
};
std::shared_ptr<const ir::Blobs> blobs() { return std::make_shared<const Blobs>(); }

bool cards_read() { return std::getenv("PATHS") == nullptr; }
struct Given {
  std::string mode, package;
  U first = 0, count = 0, width = 0, height = 0, steps = 1;
  bool two_views = false, film = false;
  U pool = 0, window = 0;
};
graph::TodayRoots roots_of(const Given& g, graph::OutputKind output) {
  graph::TodayRoots roots{{output}, false, false, g.two_views};
  roots.cards = cards_read();
  return roots;
}

// The device and what is made once for it: a job's registry, preset and pipelines as the daemon makes them for a master
// (cpp/daemon/jobs/src/loop_request.cpp).
class Jobs {
 public:
  explicit Jobs(gpu::Device& device) : device_(device) {
    std::string why;
    build_ = ir::blake3(ir::read_file("/proc/self/exe", why).value_or(std::vector<std::uint8_t>{1}));
  }

  struct Made {
    loop::EngineJob job;
    std::shared_ptr<const graph::ResolvedPreset> flat;  // for a film's frames without 3D
  };
  Made of(const Given& g, const source::Brought& brought, bool timed, bool pipelines) {
    auto& base = bases_[g.two_views];
    if (!base) {
      source::Parts parts;
      parts.overlay = std::getenv("TIER0") ? "tier0" : "coverage2d", parts.two_views = g.two_views, parts.cards = cards_read();
      parts.rays = device_.facts().rays.enabled;
      parts.layers = std::getenv("LAYERS") && device_.deviceClass() == gpu::DeviceClass::VulkanCore;  // a master of the daemon keeps them (loop_request.cpp, keeps_layers)
      base = source::make_registry(device_.deviceClass(), parts);
    }
    Made made;
    loop::EngineJob& job = made.job;
    job.registry = source::add_kernels(*base, brought.formulas);
    if (brought.finish) job.registry = source::add_finish(*job.registry);
    if (brought.shaders) job.registry = source::add_shaders(*job.registry, brought.shaders);
    if (brought.rows) job.registry = source::add_rows(*job.registry, brought.rows);
    if (brought.layers) job.registry = source::add_layers(*job.registry);
    const auto preset = [&](U steps) {
      return source::make_preset(std::getenv("TAPE") ? "preview" : "master-1080p", *job.registry, device_, [&](schema::PresetT& p) {
        p.settings->output_width = g.width, p.settings->output_height = g.height;
        p.settings->shutter_steps = steps, p.settings->shutter_angle = steps > 1 ? 180 : 360;
        if (const char* edges = std::getenv("EDGES"))
          for (auto& line : p.class_preferences)
            if (view3d::cleans(line->node)) line->implementations = {view3d::edge_group(std::strtof(edges, nullptr))};
        if (const char* places = std::getenv("MOVING_PLACES")) p.settings->moving_places = ir::moving_places_of(places)->id;
        if (timed) source::rate::time_nodes(p);
      });
    };
    job.preset = preset(g.steps);
    if (g.film) made.flat = preset(1);
    if (pipelines) job.pipelines = pipelines_ = source::begin_pipelines(*job.registry, *job.preset, device_, pipelines_.get(), 1, [] { return false; });  // those that a frame asks for, as a film's are
    job.renderEpoch = render::package::render_epoch(source::render_epoch(build_, *base, device_), brought.shaders.get());
    return made;
  }

 private:
  gpu::Device& device_;
  ir::Hash build_;
  std::map<bool, std::shared_ptr<const graph::RegistrySnapshot>> bases_;
  std::shared_ptr<const graph::Pipelines> pipelines_;
};

using Scene = std::shared_ptr<const scene::OpenedScene>;

// What the frames hold, at one of them: a scene that draws nothing, or not as many as its row says, is seen here.
void holds(const scene::FrameDescription& d, Row& row) {
  double overlay = 0, content = 0, glass = 0, formulas = 0;
  for (const auto& step : d.overlay)
    if (step) overlay = std::max(overlay, double(step->draws.size()));
  std::size_t draws = 0, cards = 0, lamps = 0;
  if (d.scene3) {
    draws = d.scene3->draw_count, cards = d.scene3->cards.size(), lamps = d.scene3->lamps.size();
    d.scene3->each_draw([&](U, const scene::Draw3& x) { glass += x.translucent, formulas += x.kind != scene::Draw3::Kind::Mesh; });
    for (const auto& c : d.scene3->cards) content += double(c.content->draws.size());
  }
  row.add("holds_2d", overlay), row.add("holds_3d", double(draws)), row.add("holds_glass", glass), row.add("holds_formulas", formulas);
  row.add("holds_cards", double(cards)), row.add("holds_card_paths", content), row.add("holds_lamps", double(lamps));
}

// Describing a frame, and making of the description what the loop draws (its graph, the plan and key of that, and what its
// nodes read), each on this one thread.
void frames_made(const Given& g, const Scene& scene, Row& row) {
  auto device = gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore);
  Jobs jobs(*device);
  const source::SceneWorkers workers(scene, source::Brought{.blobs = blobs()});
  const auto made = jobs.of(g, workers.brought, false, false);
  loop::Engine engine(*device, {});
  const source::FrameMaker maker(made.job.registry, made.job.preset, engine.residents(), roots_of(g, graph::OutputKind::Surface),
                                 source::ViewBounds::Whole, {}, {}, made.flat);
  const auto blur = maker.blur();
  const regions::ResourceFn resources = [scene](const ir::Hash& id) { return scene->evaluator().resource(id).value_or(std::span<const std::uint8_t>{}); };
  source::Describer worker(scene);
  view3d::ShapeCache shapes;
  const regions::WorkerScope keeps(nullptr, &shapes);  // the outlines a card's glyphs are decoded to, as each thread of the loop keeps them
  std::vector<double> describe, make;
  std::shared_ptr<const scene::FrameDescription> middle;
  const auto begun = Clock::now();
  for (U i = 0; i <= g.count && (i < 4 || ms(Clock::now() - begun) < 400); ++i) {
    double took = 0;
    const auto t0 = Clock::now();
    const auto frame = maker.make("frame", [&](ir::Diagnostics& diagnostics, std::span<const ir::Hash> drawn) {
      const auto t1 = Clock::now();
      auto d = worker.describe(g.first + i, blur, diagnostics, drawn);
      took += ms(Clock::now() - t1);
      return middle = d;
    }, resources, workers.brought);
    require(frame->refusal.empty(), frame->refusal);
    const double whole = ms(Clock::now() - t0);
    if (!i) {  // the first frame moves everything, and is no later one's cost
      row.add("first_describe_ms", took), row.add("first_make_ms", whole - took);
      continue;
    }
    describe.push_back(took), make.push_back(whole - took);
  }
  holds(*middle, row);
  row.add("describe_ms", median(describe)), row.add("make_ms", median(make)), row.add("described", double(describe.size()));
  require(engine.settle(std::chrono::seconds(60)), "the engine did not settle");
}

// Of a frame's figures alone, no GPU: describing the frame, and bending every mesh that a rig bends at each of the shutter's moments,
// which shapes::FrameData::make does, on this thread and on all; and how much there is of them.
void figures(const Given& g, const Scene& scene, Row& row) {
  auto device = gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore);
  Jobs jobs(*device);
  const auto shutter = eval::Shutter::of(*jobs.of(g, source::SceneWorkers(scene).brought, false, false).job.preset->table.settings);
  scene::Worker worker(scene);
  std::map<std::string, std::vector<double>> took;
  std::map<std::string, double> has;
  struct Pose {
    const schema::SkinData* skin;
    const std::vector<float>* bent;
  };
  for (U i = 0; i < g.count + 1; ++i) {
    ir::Diagnostics diagnostics;
    const auto t0 = Clock::now();
    const auto d = worker.describe(g.first + i, shutter, diagnostics);
    const auto t1 = Clock::now();
    require(d && d->scene3 && !diagnostics.has_errors(), "a frame is not described");
    has.clear();
    std::vector<Pose> poses;
    d->scene3->each_draw([&](U, const scene::Draw3& x) {
      if (!x.shape || !x.shape->skinned()) return;
      const scene::Shape& s = *x.shape;
      const auto* skin = flatbuffers::GetRoot<schema::SkinData>(scene->evaluator().resource(s.skin)->data());
      has["meshes"] += 1, has["vertices"] += s.vertices, has["triangles"] += s.triangles, has["moments"] += double(s.at.size());
      for (const auto& at : s.at) {
        const auto* bent = s.bent[at.from].get();
        if (!std::ranges::any_of(poses, [&](const Pose& o) { return o.skin == skin && (o.bent == bent || *o.bent == *bent); })) poses.push_back({skin, bent});
      }
    });
    for (const Pose& p : poses) {
      const std::size_t matrices = p.skin->boxes() ? 2 * std::size_t(p.skin->boxes()->size()) : 0;
      const auto keys = std::span(*p.bent).subspan(matrices);
      has["poses"] += 1, has["points"] += double(p.skin->rest()->size() / 3), has["joints"] += double(matrices / 12), has["keys"] += double(keys.size());
      has["keys_on"] += double(std::ranges::count_if(keys, [](float v) { return v != 0; })), has["told_mb"] += double(p.bent->size()) * 4e-6;
    }
    const auto bend = [&](U threads) {
      const auto from = Clock::now();
      std::atomic<std::size_t> next{0};
      const auto some = [&] {
        std::vector<float> points;
        for (std::size_t k; (k = next++) < poses.size();) eval::pose_skin(*poses[k].skin, *poses[k].bent, points);
      };
      std::vector<std::thread> pool;
      for (U k = 1; k < threads; ++k) pool.emplace_back(some);
      some();
      for (auto& t : pool) t.join();
      return ms(Clock::now() - from);
    };
    const double one = bend(1), all = bend(std::thread::hardware_concurrency());
    if (!i) {
      row.add("first_describe_ms", ms(t1 - t0));
      continue;
    }
    took["describe_ms"].push_back(ms(t1 - t0)), took["bend_ms"].push_back(one), took["bend_all_ms"].push_back(all);
  }
  for (const auto& [name, v] : took) row.add(name, median(v));
  for (const auto& [name, v] : has) row.add(name, v);
  row.add("threads", double(std::thread::hardware_concurrency())), row.add("opened_mb", held_mb());
}

// Frames described as the loop has them, with those beside them that they read, one after another on this thread, and none drawn.
void described(const Given& g, gpu::Device& device, Jobs& jobs, const Scene& scene, Row& row) {
  auto workers = std::make_shared<source::SceneWorkers>(scene);
  const auto made = jobs.of(g, workers->brought, false, false);
  loop::Engine engine(device, {});
  std::vector<std::int64_t> frames(g.count);
  std::iota(frames.begin(), frames.end(), std::int64_t(g.first));
  const auto in_steps = std::make_shared<source::InSteps>();
  source::PackageSource from(workers, std::move(frames), made.job.registry, made.job.preset, engine.residents(), roots_of(g, graph::OutputKind::Surface),
                             source::ViewBounds::Whole, source::Positions::Frames, std::span<const ir::Hash>{}, source::OverlayStores{},
                             std::shared_ptr<graph::PlanMemo>{}, made.flat, source::Kept::All, in_steps);
  std::vector<double> took;
  for (U i = 0; i < g.count; ++i) {
    const auto t0 = Clock::now();
    const auto d = from.describe(0, i);
    took.push_back(ms(Clock::now() - t0));
    require(d->refusal.empty(), d->refusal);
    std::cerr << "frame " << g.first + i << ": " << took.back() << " ms\n";
    if (i + 1 < g.count) continue;
    std::map<std::string, U> kinds;
    for (const auto& n : d->graph->nodes()) ++kinds[n.kind->id];
    row.add("nodes", double(d->graph->nodes().size()));
    for (const auto& [kind, n] : kinds)
      if (n > 4) row.add(kind, double(n));
  }
  row.add("first_ms", took.front());
  took.erase(took.begin());
  row.add("each_ms", median(took));
  ir::Diagnostics said;
  in_steps->tell(said);
  for (const auto& item : said.items()) std::cerr << item.to_json() << '\n';
  require(engine.settle(std::chrono::seconds(60)), "the engine did not settle");
}

void cpu(const Given& g, const Scene& scene, Row& row) {
  auto device = gpu::trace::TraceDevice::running(gpu::DeviceClass::VulkanCore);
  Jobs jobs(*device);
  const loop::EngineJob job = jobs.of(g, source::SceneWorkers(scene, source::Brought{.blobs = blobs()}).brought, false, false).job;
  const auto& registry = job.registry;
  const auto& preset = job.preset;
  loop::Engine engine(*device, {});
  const auto& settings = *preset->table.settings;
  const auto shutter = eval::Shutter::of(settings);
  const view3d::ResourceFn resources = [&](const ir::Hash& id) {
    return scene->evaluator().resource(id).value_or(std::span<const std::uint8_t>{});
  };
  graph::PlanMemo plans;
  view3d::ShapeCache shapes;
  std::map<std::string, std::vector<double>> took;
  double description_mb = 0, records_mb = 0, described = 0, recorded = 0;
  const double before = held_mb();
  double worker_mb = 0;
  scene::Worker worker(scene);
  for (U i = 0; i < g.count + 1; ++i) {
    ir::Diagnostics diagnostics;
    const auto t0 = Clock::now();
    const auto d = worker.describe(g.first + i, shutter, diagnostics);
    const auto t1 = Clock::now();
    require(d && !diagnostics.has_errors(), "a frame is not described");
    graph::TodayRoots roots{{graph::OutputKind::Surface}, false, false};
    roots.two_views = g.two_views && view3d::shutter_draws(*d, g.width, g.height);
    auto built = graph::build_today(*d, *registry, roots);
    require(built.graph.has_value(), "no graph");
    const auto shaped = plans.get(*built.graph, *preset, *registry);
    require(bool(shaped.plan), shaped.error);
    require(!graph::frame_key(*built.graph).is_zero(), "no key");
    const auto t2 = Clock::now();
    { const auto p = view3d::prepare_view(*d, settings, resources, shapes); records_mb = double(std::span(p.records).size_bytes() + std::span(p.places).size_bytes() + std::span(p.looks).size_bytes()) / 1e6, recorded = double(p.list->order.size()); }
    const auto t3 = Clock::now();
    const auto data = std::make_shared<const view3d::FrameData>(d, settings, resources, *engine.residents());
    const auto t4 = Clock::now();
    if (roots.two_views) (void)view3d::ShutterData(data);
    const auto t5 = Clock::now();
    scene::Scene3 again = *d->scene3;
    again.runs.clear(), again.draw_count = 0;
    const auto t6 = Clock::now();
    for (const auto& p : d->scene3->runs) again.add(p.run->serial ? p.run : scene::make_run3(p.run->draws));  // those that are the frame's own
    const auto t7 = Clock::now();
    require(scene::scene3_hash(again) == d->scene3->hash, "the section's hash differs");
    const auto t8 = Clock::now();
    described = double(d->scene3->draw_count), description_mb = 0;
    for (const auto& p : d->scene3->runs)
      if (!p.run->serial)
        for (const auto& x : p.run->draws) description_mb += double(sizeof(x) + x.model.size() * sizeof(x.model[0])) / 1e6;
    if (!i) {  // the first frame moves everything, and is no later one's cost
      row.add("first_describe_ms", ms(t1 - t0)), worker_mb = double(worker.state_bytes()) / 1e6;
      continue;
    }
    took["describe_ms"].push_back(ms(t1 - t0)), took["graph_ms"].push_back(ms(t2 - t1));
    took["prepare_ms"].push_back(ms(t3 - t2)), took["frame_data_ms"].push_back(ms(t4 - t3));
    took["motions_ms"].push_back(ms(t5 - t4)), took["seal_ms"].push_back(ms(t7 - t6)), took["section_hash_ms"].push_back(ms(t8 - t7));
  }
  for (const auto& [name, v] : took) row.add(name, median(v));
  row.add("objects_described", described), row.add("objects_recorded", recorded);
  row.add("description_mb", description_mb), row.add("records_mb", records_mb);
  row.add("worker_mb", worker_mb), row.add("opened_mb", before);
  require(engine.settle(std::chrono::seconds(30)), "the engine did not settle");
}

// The times of a job's deliveries, in milliseconds: a job begins one frame at a time and each thread of the pool makes a
// scene of its own, so what a long video costs a frame is read past its first third.
struct Deliveries {
  Clock::time_point begun;
  std::vector<double> at;
  void tick() { at.push_back(ms(Clock::now() - begun)); }
  double steady() const {
    const std::size_t from = at.size() / 3;
    return at.size() < 6 ? at.back() / double(at.size()) : (at.back() - at[from]) / double(at.size() - 1 - from);
  }
};

// An encoder's surfaces without the encoder, as source::rate's: each is let go as its frame is committed.
class Stays final : public loop::Sink {
 public:
  Stays(gpu::Device& d, const media::VideoFormat& f, U ring, Deliveries& times) : times_(times) {
    gpu::PlaneDesc plane;
    plane.kind = gpu::SlotKind::Bytes;
    plane.bytes = loop::linear_surface_bytes(f.width, f.height);
    for (U i = 0; i < ring; ++i) {
      auto x = gpu::exportableSurface(d, {plane}, "debris ring");
      require(x.surface != nullptr, "no surface: " + x.what);
      surfaces_.push_back(std::move(x.surface));
    }
  }
  U ring() const override { return U(surfaces_.size()); }
  std::shared_ptr<gpu::Surface> surface(U i) override { return surfaces_.at(i); }
  void onRelease(std::function<void(U)> wake) override { wake_ = std::move(wake); }
  void commit(const loop::Output& o) override {
    times_.tick(), ++done_;
    surfaces_.at(U(o.surface))->released();
    if (wake_) wake_(U(o.surface));
  }
  bool drain() override { return false; }
  U finish() override { return done_; }

 private:
  Deliveries& times_;
  std::vector<std::shared_ptr<gpu::Surface>> surfaces_;
  std::function<void(U)> wake_;
  U done_ = 0;
};

double thread_ms() {  // this thread's processor time
#ifdef __linux__
  timespec t{};
  ::clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return double(t.tv_sec) * 1e3 + double(t.tv_nsec) / 1e6;
#else
  return ms(Clock::now().time_since_epoch());
#endif
}

// What describing and making the frames takes the loop's threads, which do it at once: beside the same on one thread this
// shows what they lose to one another.
class Timed final : public loop::JobSource {
 public:
  Timed(std::shared_ptr<loop::JobSource> from, std::atomic<std::uint64_t>& ns) : from_(std::move(from)), ns_(ns) {}
  std::shared_ptr<const loop::Described> describe(U stream, U pos) override {
    const double t = thread_ms();
    auto out = from_->describe(stream, pos);
    ns_ += std::uint64_t((thread_ms() - t) * 1e6);
    return out;
  }
  std::uint32_t frames(U stream, U pos) const override { return from_->frames(stream, pos); }

 private:
  const std::shared_ptr<loop::JobSource> from_;
  std::atomic<std::uint64_t>& ns_;
};

// Every frame described before the clock starts.
class Held final : public loop::JobSource {
 public:
  Held(const std::shared_ptr<loop::JobSource>& from, U count) {
    for (U i = 0; i < count; ++i) {
      frames_.push_back(from->describe(0, i));
      require(frames_.back()->refusal.empty(), frames_.back()->refusal);
    }
  }
  std::shared_ptr<const loop::Described> describe(U, U pos) override { return frames_.at(pos); }

 private:
  std::vector<std::shared_ptr<const loop::Described>> frames_;
};

// Draws the package's frames in an engine of its own, and says what they took. `mode`: rate, held or passes.
void drawn(const Given& g, const std::string& mode, gpu::Device& device, Jobs& jobs, const Scene& scene, Row& row, const std::string& prefix = "") {
  const bool passes = mode == "passes";
  auto workers = std::make_shared<source::SceneWorkers>(scene, source::Brought{.blobs = blobs()});
  const auto made = jobs.of(g, workers->brought, passes, true);
  const loop::EngineJob& base = made.job;
  const auto add = [&](const std::string& name, const auto& v) { row.add(prefix + name, v); };

  loop::EngineOptions options;
  options.poolThreads = g.pool;
  if (passes) options.onContext = [](graph::InstanceContext& c) { c.time_each_dispatch = true; };
  const char* const lines = std::getenv("TIMELINE");
  source::rate::GpuTimes times(device, lines != nullptr);
  times.hook(options);
  std::optional<source::rate::PassTimes> spent;
  if (passes) spent.emplace(device, 32), spent->hook(options);
  std::uint64_t frame_bytes = 0;
  std::mutex m;
  options.onSubmitted = [&, before = std::move(options.onSubmitted)](gpu::Serial s, const auto& segments) {
    if (before) before(s, segments);
    std::lock_guard l(m);
    frame_bytes = std::max(frame_bytes, device.frameBudget().used());
  };
  source::rate::LoopThreads threads;
  loop::Engine engine(device, options);
  threads.engine_made(engine.poolThreads());
  const media::VideoFormat format{g.width, g.height, {30, 1}};
  const char* dump = std::getenv("DUMP");
  const bool stays = !dump && device.facts().backend != gpu::Backend::Metal;  // DeviceSink's surfaces are Vulkan's: elsewhere the host reads them
  const U window = g.window ? g.window : passes ? 2 : loop::defaultWindow(engine.poolThreads(), 1);
  source::rate::Used used;
  std::atomic<std::uint64_t> describing{0};
  const std::uint64_t errors = device.errorCount();
  // Returns the milliseconds of a frame, past the job's beginning.
  const auto run = [&](U id, U n, bool measured) -> double {
    std::vector<std::int64_t> frames(n);
    std::iota(frames.begin(), frames.end(), std::int64_t(g.first));
    loop::EngineJob job = base;
    job.renderEpoch = ir::blake3(std::span(base.renderEpoch.bytes).subspan(0, 31 - id));  // no product of another job's
    job.spec.id = id, job.spec.window = window;
    job.spec.streams.push_back({n, 0});
    std::shared_ptr<loop::JobSource> from = std::make_shared<source::PackageSource>(
        workers, std::move(frames), base.registry, base.preset, engine.residents(),
        roots_of(g, stays ? graph::OutputKind::Surface : graph::OutputKind::Rgba8), source::ViewBounds::Whole,
        source::Positions::Frames, std::span<const ir::Hash>{}, source::OverlayStores{}, std::shared_ptr<graph::PlanMemo>{}, made.flat);
    if (mode == "held") from = std::make_shared<Held>(from, n);
    else from = std::make_shared<Timed>(from, describing);
    describing = 0;
    job.source = from;
    Deliveries delivered;
    std::string why;
    if (stays) {
      job.sinks.push_back(std::make_shared<Stays>(device, format, window + 4, delivered));
    } else {
      media::LoopRawSinkOptions raw;
      raw.format = format, raw.deliver = [&, measured](U, std::span<const std::uint8_t> bytes) {
        if (dump && measured) std::ofstream(dump, std::ios::binary | std::ios::app).write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
        return delivered.tick(), true;
      };
      job.sinks.push_back(media::createLoopRawSink(raw, &why));
      require(job.sinks.back() != nullptr, why);
    }
    from.reset();
    const auto records = engine.recordTimes();
    if (measured) used.start(), times.clear();
    if (measured && spent) spent->clear();
    const auto t0 = delivered.begun = Clock::now();
    engine.add(std::move(job));
    const bool ended = engine.wait(id, std::chrono::seconds(900));
    const double wall = ms(Clock::now() - t0);
    if (measured) used.stop();
    if (!ended || !engine.settle(std::chrono::seconds(300))) {
      std::cerr << "the job did not end and settle\n";
      std::_Exit(2);
    }
    require(engine.failure(id) == loop::Failure::None, engine.failureText(id));
    require(device.errorCount() == errors, "GPU errors");
    require(delivered.at.size() == n, "a frame is missing");
    if (!measured) return delivered.steady();
    const auto now = engine.recordTimes();
    times.finish(lines ? lines + (g.mode == "ladder" ? "." + mode : std::string()) : std::string());
    add("frames", double(n)), add("pool", double(engine.poolThreads())), add("window", double(window));
    add("frame_ms", delivered.steady()), add("first_ms", delivered.at.front()), add("whole_ms", wall / n);
    add("gpu_busy", double(times.busy()) / 1e6 / wall), add("gpu_ms", double(times.busy()) / 1e6 / n);
    add("made_again", double(times.again())), add("loop_describe_ms", double(describing) / 1e6 / n);
    add("write_ms", double(now.writeNs - records.writeNs) / 1e6 / n), add("place_ms", double(now.placeNs - records.placeNs) / 1e6 / n);
    add("encode_ms", double(now.encodeNs - records.encodeNs) / 1e6 / n), add("units", double(now.units - records.units) / n);
    return delivered.steady();
  };
  const bool ladder = g.mode == "ladder";
  const U warm = std::min(g.count, std::max(4u, std::min(window, 12u)));
  const double about = run(1, warm, false);
  // A ladder has many rungs: half a second of frames says enough, but never fewer than what fills the window twice.
  const U many = !ladder ? g.count : passes ? std::min(g.count, 6u) : std::clamp(U(500 / std::max(about, .01)), std::min(g.count, 2 * window), g.count);
  run(2, many, true);
  if (!ladder || mode == "rate") {
    add("gpu_frames_mb", double(frame_bytes) / 1e6), add("gpu_meshes_mb", double(device.residentBudget().used()) / 1e6);
    add("gpu_products_mb", double(device.derivedBudget().used()) / 1e6), add("held_mb", held_mb());
    row.out << used.json();
  }
  if (spent) row.out << (ladder ? spent->sums(many) : spent->json(g.count));
}
// ---- plan: what comes between a described frame and a recorded one ------------------------------------------------------

// Notes each position's plan and the order its nodes were made in, as the frames are described.
class Noted final : public loop::JobSource {
 public:
  Noted(std::shared_ptr<loop::JobSource> from, std::ostream& out, std::mutex& m, U round, std::map<const graph::Plan*, U>& plans)
      : from_(std::move(from)), out_(out), m_(m), round_(round), plans_(plans) {}
  std::shared_ptr<const loop::Described> describe(U stream, U pos) override {
    auto d = from_->describe(stream, pos);
    std::lock_guard l(m_);
    kept_.push_back(d->plan);  // so that no other plan ever has its address
    const U plan = d->plan ? plans_.emplace(d->plan.get(), U(plans_.size())).first->second : UINT32_MAX;
    out_ << "P\t" << round_ << '\t' << pos << '\t' << plan << '\t' << (d->plan ? d->plan->nodes.size() : 0) << '\t' << (d->plan ? d->plan->hash().hex() : "") << '\t'
         << (d->graph ? d->graph->order_key().hex() : "") << '\t' << d->name << d->refusal << '\n';
    return d;
  }
  std::uint32_t frames(U stream, U pos) const override { return from_->frames(stream, pos); }

 private:
  const std::shared_ptr<loop::JobSource> from_;
  std::ostream& out_;
  std::mutex& m_;
  const U round_;
  std::map<const graph::Plan*, U>& plans_;
  std::vector<std::shared_ptr<const graph::Plan>> kept_;
};

double process_ms() {
  timespec t{};
  ::clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
  return double(t.tv_sec) * 1e3 + double(t.tv_nsec) / 1e6;
}

// The frames of the packages in a row, each package a shot, drawn `rounds` times by one engine, each time as a job of its own.
// `edit`: a round is one frame of the next package, as a picture that an author waits for, and `kept` says whether one memo of
// plans serves them all.
void planned(const Given& g, gpu::Device& device, Jobs& jobs, const std::vector<std::string>& shots_asked, U rounds, bool edit, bool kept, std::ostream& out) {
  struct Part {
    Scene scene;
    std::shared_ptr<source::SceneWorkers> workers;
    std::string name;
    std::int64_t first = 0, count = 0;
  };
  std::vector<Part> parts;
  std::vector<source::Brought> brought;
  for (const std::string& asked : shots_asked) {
    const auto b = asked.rfind(':'), a = asked.rfind(':', b - 1);
    require(a != asked.npos && b != asked.npos && b > a, "a shot is PACKAGE:FIRST:COUNT, and not " + asked);
    Part p;
    ir::Diagnostics said;
    p.scene = scene::OpenedScene::open_file(asked.substr(0, a), said);
    require(p.scene && !said.has_errors(), "no such package: " + asked);
    p.first = std::stoll(asked.substr(a + 1, b - a - 1)), p.count = std::stoll(asked.substr(b + 1));
    if (!p.count) p.count = p.scene->duration() - p.first;
    require(p.first + p.count <= p.scene->duration(), asked + " has " + std::to_string(p.scene->duration()) + " frames");
    p.workers = std::make_shared<source::SceneWorkers>(p.scene);
    p.name = "shot " + std::to_string(parts.size());
    brought.push_back(p.workers->brought);
    parts.push_back(std::move(p));
  }
  const auto made = jobs.of(g, source::join(brought), false, true);
  {  // what a span reads of itself, and what it costs the one round it
    graph::probe::on = true;
    std::vector<double> own, round;
    for (int i = 0; i < 200; ++i) {
      { const graph::probe::Span a("a"); for (int k = 0; k < 50; ++k) const graph::probe::Span b("b"); }
      double inner = 0, outer = 0;
      for (const auto& r : graph::probe::take()) (r.name[0] == 'b' ? inner : outer) += double(r.ns);
      own.push_back(inner / 50), round.push_back(outer / 50);
    }
    out << "K\t" << median(own) << '\t' << median(round) << '\n';
    graph::probe::on = false;
  }
  loop::EngineOptions options;
  options.poolThreads = g.pool;
  std::uint64_t retries = 0;
  std::mutex m;
  options.onInstance = [&](loop::JobId job, U pos, bool retry, const graph::Instance& i) {
    std::size_t passes = 0, slots = 0;
    for (const auto& u : i.units) passes += u.graph.passes.size(), slots += u.graph.slots.size();
    std::lock_guard l(m);
    retries += retry;
    out << "I\t" << job - 1 << '\t' << pos << '\t' << retry << '\t' << i.units.size() << '\t' << i.works.size() << '\t' << passes << '\t' << slots << '\n';
  };
  loop::Engine engine(device, options);
  const media::VideoFormat format{g.width, g.height, {30, 1}};
  const bool stays = !edit && std::string(device.facts().adapter).find("trace") == std::string::npos && device.facts().backend == gpu::Backend::Vulkan && !std::getenv("BYTES");
  auto stores = source::OverlayStores::make();
  if (edit && !kept) stores.plans = nullptr;
  std::map<const graph::Plan*, U> plans;
  std::vector<std::shared_ptr<loop::JobSource>> sources;
  for (U round = 0; round < rounds; ++round) {
    auto roots = roots_of(g, stays ? graph::OutputKind::Surface : graph::OutputKind::Rgba8);
    std::shared_ptr<loop::JobSource> from;
    U positions = 0;
    std::vector<U> starts;
    if (edit) {
      const Part& p = parts[round % parts.size()];
      from = std::make_shared<source::PackageSource>(p.workers, std::vector<std::int64_t>{p.first}, made.job.registry, made.job.preset, engine.residents(), roots, source::ViewBounds::Whole,
                                                     source::Positions::Frames, std::span<const ir::Hash>{}, stores, nullptr, made.flat);
      positions = 1;
    } else {
      std::vector<source::Shot> shots;
      for (const Part& p : parts) {
        source::Shot s;
        s.name = p.name, s.duration = p.scene->duration();
        for (std::int64_t f = 0; f < p.count; ++f) {
          s.frames.push_back(p.first + f);
          std::array<std::uint8_t, 8> of{};
          for (int k = 0; k < 8; ++k) of[k] = std::uint8_t(std::uint64_t(f) >> 8 * k);
          s.keys.push_back(ir::blake3(of));  // each a position of its own
        }
        s.open = [w = p.workers] { return w; };
        s.draws_3d = p.scene->draws_3d();
        shots.push_back(std::move(s));
      }
      source::FilmSource::With with{.registry = made.job.registry, .preset = made.job.preset, .flat = made.flat, .store = engine.residents(), .roots = roots, .kept = stores};
      auto film = std::make_shared<source::FilmSource>(std::move(shots), std::move(with));
      positions = film->positions(), starts = film->starts();
      from = std::move(film);
    }
    loop::EngineJob job = made.job;
    if (!edit) job.renderEpoch = ir::blake3(std::span(made.job.renderEpoch.bytes).subspan(0, 31 - round % 30));  // no product of the round before
    job.spec.id = round + 1, job.spec.cls = edit ? loop::Class::Edit : loop::Class::Master;
    job.spec.window = std::min(positions, g.window ? g.window : loop::defaultWindow(engine.poolThreads(), 1));
    job.spec.streams.push_back({positions, 0});
    job.spec.streams[0].starts = starts;
    job.source = std::make_shared<Noted>(from, out, m, round, plans);
    from.reset();
    Deliveries delivered;
    std::string why;
    if (stays) {
      job.sinks.push_back(std::make_shared<Stays>(device, format, job.spec.window + 4, delivered));
    } else {
      media::LoopRawSinkOptions raw;
      raw.format = format, raw.deliver = [&](U, std::span<const std::uint8_t>) { return delivered.tick(), true; };
      job.sinks.push_back(media::createLoopRawSink(raw, &why));
      require(job.sinks.back() != nullptr, why);
    }
    graph::probe::on = !std::getenv("NO_PROBE");
    const double cpu = process_ms();
    const auto t0 = delivered.begun = Clock::now();
    const auto begun = graph::probe::steady();
    engine.add(std::move(job));
    require(engine.wait(round + 1, std::chrono::seconds(3000)), "a round did not end");
    const double wall = ms(Clock::now() - t0);
    require(engine.settle(std::chrono::seconds(300)), "the engine did not settle");
    graph::probe::on = false;
    require(engine.failure(round + 1) == loop::Failure::None, engine.failureText(round + 1));
    out << "C\t" << round << '\t' << positions << '\t' << wall << '\t' << process_ms() - cpu << '\t' << delivered.at.front() << '\t' << begun << '\t' << retries << '\n';
    for (std::size_t i = 0; i < delivered.at.size(); ++i) out << "T\t" << round << '\t' << i << '\t' << delivered.at[i] << '\n';  // ms from the job's beginning
    for (const auto& r : graph::probe::take())
      out << "R\t" << round << '\t' << (r.pos == UINT32_MAX ? -1 : int(r.pos)) << '\t' << r.phase << '\t' << r.name << '\t' << r.ns << '\t' << r.spans << '\t' << r.from << '\t' << r.to << '\n';
  }
}

// `count` frames of a package described in order on this thread, as a film's are, each with those beside it: every step's time a frame.
void described(const Given& g, gpu::Device& device, const std::string& package, U first, U count) {
  ir::Diagnostics said;
  const Scene scene = scene::OpenedScene::open_file(package, said);
  require(scene && !said.has_errors(), "no such package: " + package);
  loop::Engine engine(device, {});
  Jobs jobs(device);
  const auto workers = std::make_shared<source::SceneWorkers>(scene);
  const auto made = jobs.of(g, workers->brought, false, false);
  if (!count) count = U(scene->duration()) - first;
  std::vector<std::int64_t> frames;
  for (U i = 0; i < count; ++i) frames.push_back(std::int64_t(first) + i);
  source::PackageSource from(workers, frames, made.job.registry, made.job.preset, engine.residents(), roots_of(g, graph::OutputKind::Surface), source::ViewBounds::Whole,
                             source::Positions::Frames, std::span<const ir::Hash>{}, source::OverlayStores::make(), nullptr, made.flat);
  std::map<std::string, std::vector<double>> took;
  std::map<std::string, std::size_t> times;
  std::vector<double> whole, nodes, beside;
  graph::probe::on = true, graph::probe::phase = "describe";
  std::vector<std::shared_ptr<const loop::Described>> hold;
  for (U i = 0; i < count; ++i) {
    (void)graph::probe::take();
    const double t0 = process_ms();
    { const graph::probe::Span all("other"); hold.push_back(from.describe(0, i)); }
    const double ms = process_ms() - t0;
    if (!hold.back()->refusal.empty()) return void(std::cout << "refused " << hold.back()->refusal << std::endl);
    if (hold.size() > 8) hold.erase(hold.begin());
    if (i < 8) continue;  // the first ones describe those beside them too
    std::map<std::string, double> sums;
    for (const auto& r : graph::probe::take()) sums[r.name] += (double(r.ns) - 250 - 350. * r.spans) / 1000, ++times[r.name];
    for (const auto& [name, us] : sums) took[name].push_back(us);
    whole.push_back(ms), nodes.push_back(double(hold.back()->graph->nodes().size()));
    beside.push_back(double(std::ranges::count_if(hold.back()->graph->nodes(), [](const graph::Node& n) { return n.frame != 0; })));
  }
  graph::probe::on = false;
  std::cout << "== " << package.substr(package.rfind('/') + 1) << " steps " << g.steps << (g.film ? " film" : "") << ": " << median(whole) << " ms a frame, " << median(nodes) << " nodes, "
            << median(beside) << " of other frames, " << hold.back()->contexts.size() << " contexts" << std::endl;
  for (const auto& [name, v] : took) std::printf("   %-20s %9.0f us  x%.1f\n", name.c_str(), median(v), double(times[name]) / double(whole.size()));
  std::fflush(stdout);
  hold.clear();
  require(engine.settle(std::chrono::seconds(60)), "the engine did not settle");
}

// `count` pictures of a package, each described as an edit's is: by workers and a source of its own. `serial`: as one of two frames,
// whose neighbours are described one after another. The time until it is there, and all threads' together.
void alone(const Given& g, gpu::Device& device, const std::string& package, U first, U count) {
  ir::Diagnostics said;
  const Scene scene = scene::OpenedScene::open_file(package, said);
  std::string why;
  for (const auto& item : said.items()) why += "\n" + item.to_json();
  require(scene && !said.has_errors(), "no such package: " + package + why);
  loop::Engine engine(device, {});
  Jobs jobs(device);
  const auto stores = source::OverlayStores::make();
  const auto made = jobs.of(g, source::SceneWorkers(scene).brought, false, false);
  std::vector<double> wall[2], cpu[2], stays[2];
  const auto in_use = [] {
#ifdef __GLIBC__
    const auto m = ::mallinfo2();
    return double(m.uordblks + m.hblkhd) / 1e6;
#else
    return 0.;
#endif
  };
  const U warm = count > 8 ? 4 : 1;
  const bool scrubbed = std::getenv("SCRUB");  // one scene that stays open, not one opened anew for each picture
  std::shared_ptr<source::SceneWorkers> open[2];
  for (U i = 0; i < count + warm; ++i)
    for (const int serial : {int(i % 2), int(1 - i % 2)}) {
      source::PackageSource::set_threads_beside(serial ? 0 : loop::usableCpus());
      const double held = in_use();
      if (!open[serial] || !scrubbed) open[serial] = std::make_shared<source::SceneWorkers>(scene);
      const auto workers = open[serial];
      const auto t0 = Clock::now();
      const double c0 = process_ms();
      {
        source::PackageSource from(workers, {std::int64_t(first) + i * 3}, made.job.registry, made.job.preset, engine.residents(), roots_of(g, graph::OutputKind::Rgba8), source::ViewBounds::Whole,
                                   source::Positions::Frames, std::span<const ir::Hash>{}, stores, nullptr, made.flat);
        const auto d = from.describe(0, 0);
        if (!d->refusal.empty()) return void(std::cout << "refused " << d->refusal << std::endl);
        if (i >= warm) wall[serial].push_back(ms(Clock::now() - t0)), cpu[serial].push_back(process_ms() - c0);
      }
      if (i >= warm) stays[serial].push_back(in_use() - held);
    }
  std::cout << "ALONE " << package.substr(package.rfind('/') + 1) << " steps " << g.steps << (g.film ? " film" : "") << ": one after another " << median(wall[1]) << " ms (processor " << median(cpu[1])
            << ", stays " << median(stays[1]) << " MB), at once " << median(wall[0]) << " ms (processor " << median(cpu[0]) << ", stays " << median(stays[0]) << " MB)" << std::endl;
  require(engine.settle(std::chrono::seconds(60)), "the engine did not settle");
}

// Every frame of each package planned twice over by one memo, each time with a registry of its own, as a daemon that keeps the
// memo meets a package again: what the memo gives is lowered again and compared (PlanMemo, under self_check). Nothing is drawn.
void compared(const Given& g, gpu::Device& device, const std::vector<std::string>& packages) {
  ir::set_self_check(true);
  loop::Engine engine(device, {});
  const auto stores = source::OverlayStores::make();
  const auto memo = std::make_shared<graph::PlanMemo>();
  std::vector<std::unique_ptr<Jobs>> jobs;  // alive to the end: the memo tells registries apart by address
  std::vector<source::FrameMaker> makers;
  const U every = std::getenv("EVERY") ? U(std::atoi(std::getenv("EVERY"))) : 1;
  std::size_t differ = 0, refused = 0;
  std::set<const graph::Plan*> seen;
  std::vector<std::shared_ptr<const graph::Plan>> held;
  const auto bytes_of = [&]([[maybe_unused]] std::size_t from) -> std::size_t {  // of the plans from there on, copied
#ifdef __GLIBC__
    std::vector<graph::Plan> copies;
    copies.reserve(held.size() - from);
    const std::size_t before = ::mallinfo2().uordblks;
    for (std::size_t i = from; i < held.size(); ++i) copies.push_back(*held[i]);
    return (::mallinfo2().uordblks - before) / std::max<std::size_t>(1, copies.size());
#else
    return 0;
#endif
  };
  const auto nodes_of = [&](std::size_t from) {
    std::size_t n = 0;
    for (std::size_t i = from; i < held.size(); ++i) n += held[i]->nodes.size();
    return n / std::max<std::size_t>(1, held.size() - from);
  };
  std::size_t stale = 0;
  for (const std::string& package : packages) try {  // one that an earlier builder made may lack what this engine reads: counted and passed over
    ir::set_self_check(true);
    ir::Diagnostics said;
    const Scene scene = scene::OpenedScene::open_file(package, said);
    require(scene && !said.has_errors(), "no such package: " + package);
    const source::SceneWorkers workers(scene);
    const regions::ResourceFn resources = [scene](const ir::Hash& id) { return scene->evaluator().resource(id).value_or(std::span<const std::uint8_t>{}); };
    std::uint64_t frames = 0, last[4] = {memo->order_hits(), memo->hits(), memo->misses(), memo->compared()};
    std::string why;
    const std::size_t shapes = held.size();
    for (int round = 0; round < 2; ++round) {
      jobs.push_back(std::make_unique<Jobs>(device));
      const auto made = jobs.back()->of(g, workers.brought, false, false);
      for (const auto kind : {graph::OutputKind::Rgba8, graph::OutputKind::Surface}) {
        const auto& maker = makers.emplace_back(made.job.registry, made.job.preset, engine.residents(), roots_of(g, kind), source::ViewBounds::Whole, stores, memo, made.flat);
        const auto blur = maker.blur();
        source::Describer worker(scene);
        for (std::int64_t f = 0; f < scene->duration(); f += every) {
          std::shared_ptr<loop::Described> d;
          try {
            d = maker.make("frame", [&](ir::Diagnostics& diagnostics, std::span<const ir::Hash> drawn) { ir::set_self_check(false);  // the scene's own checks are its tests' business
              auto made = worker.describe(f, blur, diagnostics, drawn);
              ir::set_self_check(true);
              return made; }, resources, workers.brought);
          } catch (const std::logic_error& e) {
            ++differ, why = e.what();
            continue;
          }
          ++frames;
          if (!d->refusal.empty()) ++refused, why = d->refusal;
          else if (d->plan && seen.insert(d->plan.get()).second) held.push_back(d->plan);
        }
      }
    }
    std::cout << "V\t" << package.substr(package.rfind('/') + 1) << '\t' << frames << '\t' << held.size() - shapes << '\t' << memo->order_hits() - last[0] << '\t' << memo->hits() - last[1] << '\t'
              << memo->misses() - last[2] << '\t' << memo->compared() - last[3] << '\t' << bytes_of(shapes) << '\t' << nodes_of(shapes) << '\t' << why << std::endl;
  } catch (const std::runtime_error& e) {
    ++stale;
    std::cout << "STALE\t" << package.substr(package.rfind('/') + 1) << '\t' << e.what() << std::endl;
  }
  std::cout << "ALL\tframes' plans " << held.size() << "\torder hits " << memo->order_hits() << "\tshape hits " << memo->hits() << "\tlowered " << memo->misses() << "\tcompared " << memo->compared()
            << "\tdiffer " << differ << "\trefused " << refused << "\tstale " << stale << std::endl;
  makers.clear();
  require(engine.settle(std::chrono::seconds(60)), "the engine did not settle");
  require(!differ, "plans differ");
}
}  // namespace

// The debris field as columns: what a copy's place is made of, and its pose at a time.
void table(U count, U steps, Row& row) {
  std::vector<std::vector<float>> column(13, std::vector<float>(count));  // place, way, axis, size, phase, rate, spare
  for (U c = 0; c < column.size(); ++c)
    for (U i = 0; i < count; ++i) column[c][i] = float((i * 2654435761u + c * 40503u) % 10007) / 10007.f + .01f;
  std::vector<float> out(std::size_t(count) * steps * 12);
  const auto place = [&](double t, U step, U from, U to) {
    for (U i = from; i < to; ++i) {
      const auto at = [&](U c) { return column[c][i]; };
      const float a = at(10) + at(11) * float(t), s = std::sin(a), c = std::cos(a), d = 1 - c, size = at(9);
      const float x = at(6), y = at(7), z = at(8), swing = std::sin(at(11) * float(t) * .5f + at(10));
      const float m[12] = {size * (x * x * d + c), size * (x * y * d - z * s), size * (x * z * d + y * s), at(0) + at(3) * swing,
                           size * (x * y * d + z * s), size * (y * y * d + c), size * (y * z * d - x * s), at(1) + at(4) * swing,
                           size * (x * z * d - y * s), size * (y * z * d + x * s), size * (z * z * d + c), at(2) + at(5) * swing};
      std::copy_n(m, 12, out.data() + (std::size_t(step) * count + i) * 12);
    }
  };
  const auto timed = [&](U threads) {
    std::vector<double> took;
    for (U frame = 0; frame < 30; ++frame) {
      const auto from = Clock::now();
      std::vector<std::thread> pool;
      const auto part = [&](U k) {
        for (U s = 0; s < steps; ++s) place((frame + s / 16.) / 30., s, U(std::uint64_t(count) * k / threads), U(std::uint64_t(count) * (k + 1) / threads));
      };
      for (U k = 1; k < threads; ++k) pool.emplace_back(part, k);
      part(0);
      for (auto& t : pool) t.join();
      took.push_back(ms(Clock::now() - from));
    }
    return median(took);
  };
  row.add("count", double(count)), row.add("ms_1", timed(1)), row.add("wall_ms_all", timed(std::thread::hardware_concurrency()));
  row.add("mb", double(out.size() * sizeof(float)) / 1e6), row.add("columns_mb", double(count) * 12 * 4 / 1e6);
  float sum = 0;
  for (std::size_t i = 0; i < out.size(); i += 997) sum += out[i];
  row.add("sum", sum);
}

int main(int argc, char** argv) try {
  if (argc == 4 && std::string(argv[1]) == "table") {
    Row row;
    table(U(std::stoul(argv[2])), U(std::stoul(argv[3])), row);
    row.print();
    return 0;
  }
  if (argc >= 11 && std::string(argv[1]) == "plan") {
    const std::string on = argv[2], mode = argv[8], steps = argv[5], how = mode.substr(0, mode.find(':'));
    Given g{.mode = "plan", .width = U(std::stoul(argv[3])), .height = U(std::stoul(argv[4]))};
    g.film = steps == "film", g.two_views = g.film || steps.ends_with('v'), g.steps = g.film ? 8 : U(std::stoul(steps));
    g.pool = U(std::stoul(argv[6])), g.window = U(std::stoul(argv[7]));
    require(how == "film" || how == "edit" || how == "edit-kept", "no mode " + mode);
    std::shared_ptr<gpu::Device> device;
    if (on == "gpu") {
      gpu::DeviceOptions o;
      o.rays = true;
      if (const char* kept = std::getenv("PALLADION_STAGES_PIPELINES")) o.pipelineCache = kept;
      std::string why;
      device = gpu::Device::create(o, &why);
      require(device != nullptr, why);
    } else {
      gpu::DeviceOptions o;
      o.rays = true;
      ::setenv("PLD_BELIEVE", "1", 1);
      device = gpu::trace::TraceDevice::running(on == "apple_tile" ? gpu::DeviceClass::AppleTile : gpu::DeviceClass::VulkanCore, o);
    }
    std::ofstream out(argv[9]);
    out << "D\t" << on << '\t' << device->facts().adapter << '\t' << device->facts().rays.enabled << '\t' << g.width << '\t' << g.height << '\t' << steps << '\t' << mode << '\n';
    Jobs made(*device);
    planned(g, *device, made, {argv + 10, argv + argc}, U(std::stoul(mode.substr(mode.find(':') + 1))), how != "film", how == "edit-kept", out);
    device->wait(device->mark());
    return 0;
  }
  if (argc >= 7 && std::string(argv[1]) == "plans") {  // plans vulkan_core|apple_tile W H STEPS PACKAGE...
    const std::string on = argv[2], steps = argv[5];
    Given g{.mode = "plans", .width = U(std::stoul(argv[3])), .height = U(std::stoul(argv[4]))};
    g.film = steps == "film", g.two_views = g.film || steps.ends_with('v'), g.steps = g.film ? 8 : U(std::stoul(steps));
    gpu::DeviceOptions o;
    o.rays = true;
    const auto device = gpu::trace::TraceDevice::running(on == "apple_tile" ? gpu::DeviceClass::AppleTile : gpu::DeviceClass::VulkanCore, o);
    compared(g, *device, {argv + 6, argv + argc});
    return 0;
  }
  if (argc >= 9 && (std::string(argv[1]) == "described" || std::string(argv[1]) == "alone")) {  // described vulkan_core|apple_tile W H STEPS PACKAGE FIRST COUNT
    const std::string on = argv[2], steps = argv[5];
    Given g{.mode = "described", .width = U(std::stoul(argv[3])), .height = U(std::stoul(argv[4]))};
    g.film = steps == "film", g.two_views = g.film || steps.ends_with('v'), g.steps = g.film ? 8 : U(std::stoul(steps));
    gpu::DeviceOptions o;
    o.rays = true;
    const auto device = gpu::trace::TraceDevice::running(on == "apple_tile" ? gpu::DeviceClass::AppleTile : gpu::DeviceClass::VulkanCore, o);
    const U first = U(std::stoul(argv[7])), count = U(std::stoul(argv[8]));
    if (std::string(argv[1]) == "alone") alone(g, *device, argv[6], first, count);
    else described(g, *device, argv[6], first, count);
    return 0;
  }
  // One device for all that a program asks for, made at the first line that draws.
  std::unique_ptr<gpu::Device> device;
  std::optional<Jobs> jobs;
  const auto open_device = [&] {
    if (device) return;
    gpu::DeviceOptions o;
    o.submissionTiming = true, o.timestampsPerList = 4096;
    o.rays = true;  // where it has them, as the daemon's: without, a scene is drawn without its shadows
    if (const char* kept = std::getenv("PALLADION_STAGES_PIPELINES")) o.pipelineCache = kept;
    if (const char* adapter = std::getenv("PALLADION_GPU_ADAPTER")) o.adapter = adapter;
    std::string why;
    device = gpu::Device::create(o, &why);
    require(device != nullptr, why);
    jobs.emplace(*device);
  };
  const auto answer = [&](const std::vector<std::string>& a) {
    require(a.size() == 7 || a.size() == 9, "usage: pld-frame-stages ladder|cpu|figures|described|rate|held|passes PACKAGE FIRST COUNT WIDTH HEIGHT 1|8|8v|film [POOL WINDOW], or serve");
    const auto number = [&](std::size_t i) { return U(std::stoul(a[i])); };
    Given g{.mode = a[0], .package = a[1], .first = number(2), .count = number(3), .width = number(4), .height = number(5)};
    g.film = a[6] == "film", g.two_views = g.film || a[6].ends_with('v'), g.steps = g.film ? 8 : number(6);
    if (a.size() == 9) g.pool = number(7), g.window = number(8);
    const bool ladder = g.mode == "ladder";
    require(ladder || g.mode == "cpu" || g.mode == "figures" || g.mode == "described" || g.mode == "rate" || g.mode == "held" || g.mode == "passes", "no mode " + g.mode);
    Row row;
    row.add("mode", g.mode), row.add("steps", a[6]), row.add("width", g.width);
    ir::Diagnostics diagnostics;
    const auto t0 = Clock::now();
    const Scene scene = scene::OpenedScene::open_file(g.package, diagnostics);
    row.add("open_ms", ms(Clock::now() - t0));
    std::string why;
    for (const auto& item : diagnostics.items()) why += item.to_json() + "\n";
    require(scene && !diagnostics.has_errors() && g.first + g.count < scene->duration(), "no such package or frames\n" + why);
    if (g.mode == "cpu") return cpu(g, scene, row), row.print();
    if (g.mode == "figures") return figures(g, scene, row), row.print();
    if (ladder) frames_made(g, scene, row);
    open_device();
    if (g.mode == "described") return described(g, *device, *jobs, scene, row), row.print();
    if (!ladder) return row.add("adapter", device->facts().adapter), drawn(g, g.mode, *device, *jobs, scene, row), row.print();
    drawn(g, "rate", *device, *jobs, scene, row);
    drawn(g, "held", *device, *jobs, scene, row, "held_");
    drawn(g, "passes", *device, *jobs, scene, row, "passes_");
    row.print();
  };
  if (argc == 2 && std::string(argv[1]) == "serve") {
    for (std::string line; std::getline(std::cin, line);) try {
        std::istringstream words(line);
        answer({std::istream_iterator<std::string>(words), {}});
      } catch (const std::exception& e) {
        Row row;
        std::string why = e.what();
        for (char& c : why) c = c == '"' ? '\'' : c == '\\' ? '/' : c < ' ' ? ' ' : c;
        row.add("failed", why), row.print();
      }
  } else {
    answer({argv + 1, argv + argc});
  }
  if (device) device->wait(device->mark());
  return 0;
} catch (const std::exception& e) {
  std::cerr << "pld-frame-stages: " << e.what() << '\n';
  return 1;
}
