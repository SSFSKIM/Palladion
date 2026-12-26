// N2's list of the cuts (a throwaway branch): what the bound on one dispatch decides on a Mac, with no GPU. It describes
// frames of a package as the daemon does on Apple's class, on the trace device, and instantiates each. The lowering itself
// appends the lines (graph/instance.h, survey) to PLD_CUTS_OUT.
//   pld-source-cuts PACKAGE NAME key=value... [-- key=value...]...     each group after -- is a configuration of its own
//   w h steps angle overlay preset   the preset's; overlay: coverage2d (the daemon's) or tier0
//   store=keep|publish               whether a frame keeps what it makes (its fused forms are open then) or publishes it
//   out=rgba8|nv12|surface|surface10|none  transform=<name>  ids=0|1|alone  measured=1  tiles=1  film=1  unfused=1
//   every=N most=N frames=a,b refine=1     the frames; refine: also those around the dearest
//   caps=role:n/role:n | full        what the capacity table answers
//   lavapipe=1                       draws the frames on the CPU driver instead, by the nodes that a Mac's kinds have, so that
//                                    PLD_CAPS_OUT gets what each frame needed of its capacities
#include <cstdlib>
#include <iostream>
#include <map>
#include <numeric>
#include <set>
#include <sstream>
#include <stdexcept>

#include "palladion/eval/scene.h"
#include "palladion/gpu/trace.h"
#include "palladion/graph/instance.h"
#include "palladion/graph/key.h"
#include "../../coverage2d/tests/chunk_work.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/coverage2d/node.h"
#include "palladion/render/exprnodes/package.h"
#include "palladion/render/loop/engine.h"
#include "palladion/render/loop/outputs.h"
#include "palladion/render/source/film.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"

namespace palladion::render::coverage2d { extern std::atomic<uint64_t> runs_ns, runs_calls; }
using namespace palladion;
using namespace palladion::render;
using U = std::uint32_t;

namespace {
constexpr auto kClass = gpu::DeviceClass::AppleTile;

struct Config {
  std::map<std::string, std::string> v;
  std::string of(const std::string& k, const std::string& other) const {
    const auto it = v.find(k);
    return it == v.end() ? other : it->second;
  }
  U num(const std::string& k, U other) const { return v.contains(k) ? U(std::stoul(v.at(k))) : other; }
};

struct Caps final : graph::CapacityTable {
  std::map<std::string, std::uint64_t> by;
  std::uint64_t all = 0;
  std::optional<std::uint64_t> get(const graph::CapacityId& id) const override {
    if (const auto it = by.find(id.role); it != by.end()) return it->second;
    return all ? std::optional(all) : std::nullopt;
  }
  void learn(const graph::CapacityId&, std::uint64_t) override {}
};

std::vector<std::string> split(const std::string& s, char by) {
  std::vector<std::string> out;
  std::stringstream in(s);
  for (std::string x; std::getline(in, x, by);)
    if (!x.empty()) out.push_back(x);
  return out;
}

std::shared_ptr<gpu::Surface> surface_of(gpu::trace::TraceDevice& td, U w, U h, bool ten) {
  const auto x = loop::even_extent(w, h);
  gpu::PlaneDesc luma, chroma;
  luma.texture = {ten ? gpu::Format::R16Unorm : gpu::Format::R8Unorm, x.width, x.height, 1, 1, 1, gpu::kTexStorage};
  chroma.texture = {ten ? gpu::Format::RG16Unorm : gpu::Format::RG8Unorm, x.width / 2, x.height / 2, 1, 1, 1, gpu::kTexStorage};
  auto a = td.surface({luma, chroma}, "surface");
  if (!a.surface) throw std::runtime_error("no surface: " + a.what);
  return a.surface;
}

std::set<std::int64_t> frames_of(const Config& c, std::int64_t end) {
  std::set<std::int64_t> frames;
  if (c.v.contains("frames")) {
    for (const auto& f : split(c.v.at("frames"), ',')) frames.insert(std::min<std::int64_t>(std::stoll(f), end - 1));
  } else {
    const std::int64_t every = std::max<std::int64_t>({1, c.num("every", 10), c.v.contains("most") ? (end + c.num("most", 1) - 1) / c.num("most", 1) : 1});
    for (std::int64_t f = 0; f < end; f += every) frames.insert(f);
    frames.insert(end - 1);
  }
  return frames;
}

int draw_on_cpu(const std::shared_ptr<const scene::OpenedScene>& scene, const std::string& name, const Config& c) {
  std::string why;
  gpu::DeviceOptions options;
  options.adapter = "llvmpipe";
  const auto device = gpu::Device::create(options, &why);
  if (!device) throw std::runtime_error(why);
  const auto brought = source::brought_by(scene);
  source::Parts parts;
  parts.overlay = c.of("overlay", coverage2d::kGroup);
  parts.lit = parts.cards = false;
  auto registry = source::make_registry(gpu::DeviceClass::VulkanCore, parts);
  if (brought.finish) registry = source::add_finish(*registry);
  if (brought.shaders) registry = source::add_shaders(*registry, brought.shaders);
  if (brought.rows) registry = source::add_rows(*registry, brought.rows);
  const auto preset = source::make_preset("preview", *registry, *device, [&](schema::PresetT& p) {
    p.settings->output_width = c.num("w", 1920), p.settings->output_height = c.num("h", 1080);
  });
  const auto pipelines = source::warm_pipelines(*registry, *preset, *device);
  loop::EngineOptions eo;
  loop::Engine engine(*device, eo);
  const auto frames = frames_of(c, scene->duration());
  const auto workers = std::make_shared<source::SceneWorkers>(scene, brought);
  int failed = 0;
  loop::JobId id = 0;
  for (const std::int64_t f : frames) {  // a job each, so that every one says its own
    loop::EngineJob job;
    job.registry = registry, job.preset = preset, job.pipelines = pipelines;
    job.source = std::make_shared<source::PackageSource>(workers, std::vector<std::int64_t>{f}, registry, preset, engine.residents());
    media::LoopRawSinkOptions raw;
    raw.format.width = preset->table.settings->output_width, raw.format.height = preset->table.settings->output_height;
    raw.deliver = [](U, auto) { return true; };
    job.sinks.push_back(media::createLoopRawSink(raw, &why));
    job.spec.id = ++id;
    job.spec.streams.push_back({1, 0});
    graph::survey::frame(name, f);
    engine.add(std::move(job));
    if (!engine.settle(std::chrono::seconds(1200))) throw std::runtime_error("did not settle");
    if (engine.failure(id) != loop::Failure::None) ++failed, std::cout << name << " frame " << f << ": " << engine.failureText(id).substr(0, 400) << std::endl;
  }
  std::cout << name << " on lavapipe: " << frames.size() << " frames, " << failed << " failed" << std::endl;
  return failed;
}

int run(const std::shared_ptr<const scene::OpenedScene>& scene, const std::string& name, const Config& c) {
  if (c.num("lavapipe", 0)) return draw_on_cpu(scene, name, c);
  gpu::DeviceOptions options;
  options.budgets = {std::uint64_t(1) << 42, std::uint64_t(1) << 42, std::uint64_t(1) << 42, std::uint64_t(1) << 42};
  const auto td = gpu::trace::TraceDevice::create(kClass, options);
  gpu::Device& device = td->device();
  const U w = c.num("w", 1920), h = c.num("h", 1080), steps = c.num("steps", 1);
  const std::string preset_name = c.of("preset", "preview"), out = c.of("out", "rgba8");
  const auto brought = source::brought_by(scene);
  source::Parts parts;
  parts.overlay = c.of("overlay", coverage2d::kGroup);
  parts.tile_layers = c.num("tiles", 0);
  auto registry = source::add_kernels(*source::make_registry(kClass, parts), preset_name != "preview" && !brought.formulas->surfaces().empty()
                                                                                 ? brought.formulas
                                                                                 : std::make_shared<const exprnodes::Package>());
  const bool measured = c.num("measured", 0);
  if (brought.finish) registry = source::add_finish(*registry);
  if (measured) registry = source::add_meter(*registry);
  if (brought.shaders) registry = source::add_shaders(*registry, brought.shaders);
  if (brought.rows) registry = source::add_rows(*registry, brought.rows);
  const auto preset = source::make_preset(preset_name, *registry, device, [&](schema::PresetT& p) {
    auto& s = *p.settings;
    s.output_width = w, s.output_height = h;
    eval::choose_shutter(s, steps, c.num("angle", 0));
    s.output_transform = c.of("transform", "sRGB");
    if (c.num("unfused", 0)) {
      auto t = std::make_unique<schema::TuningEntryT>();
      t->name = "unfused", t->value = 1;
      p.tuning->entries.push_back(std::move(t));
    }
  });
  loop::Engine engine(device, {});
  const auto store = engine.residents();
  graph::TodayRoots roots;
  std::vector<std::shared_ptr<gpu::Surface>> surfaces;
  if (out == "rgba8") roots.outputs = {graph::OutputKind::Rgba8};
  else if (out == "nv12") roots.outputs = {graph::OutputKind::Nv12};
  else if (out == "surface") roots.outputs = {graph::OutputKind::Surface}, surfaces = {surface_of(*td, w, h, false)};
  else if (out == "surface10") roots.outputs = {graph::OutputKind::Surface10}, surfaces = {surface_of(*td, w, h, true)};
  else if (out != "none") throw std::runtime_error("no output " + out);
  const std::string ids = c.of("ids", "0");
  roots.ids = ids != "0", roots.ids_alone = ids == "alone";
  if (roots.ids_alone) roots.outputs.clear();
  roots.measured = measured;
  const bool film = c.num("film", 0), publish = c.of("store", "keep") == "publish";

  const std::int64_t end = scene->duration();
  std::set<std::int64_t> frames = frames_of(c, end);

  Caps caps;
  const std::string asked = c.of("caps", "");
  if (asked == "full") caps.all = std::uint64_t(w) * h;
  else for (const auto& x : split(asked, '/')) caps.by[x.substr(0, x.find(':'))] = std::stoull(x.substr(x.find(':') + 1));
  std::string fields = "\"scene\":\"" + name + "\"";
  std::string how;
  for (const auto& [k, v] : c.v)
    if (k != "w" && k != "h" && k != "every" && k != "most" && k != "frames" && k != "refine") how += (how.empty() ? "" : " ") + k + "=" + v;
  fields += ",\"steps\":" + std::to_string(steps) + ",\"how\":\"" + how + "\"";

  int refused = 0;
  std::uint64_t most_single = 0, most_sum = 0;
  std::int64_t at_single = 0, at_sum = 0;
  std::uint64_t held_chunks = 0, held_works = 0, wrong = 0, held_over = 0;
  double nearest = 0;
  const std::uint64_t ns0 = coverage2d::runs_ns, calls0 = coverage2d::runs_calls;
  std::uint64_t cut_ns = 0, check_ns = 0;  // of the arm with the Mac's bound
  const auto workers = std::make_shared<source::SceneWorkers>(scene, brought);
  const auto survey = [&](std::int64_t frame, const loop::Described& d) {
    const std::string line = fields + ",\"frame\":" + std::to_string(frame);
    if (!d.refusal.empty()) {
      ++refused;
      std::cout << name << " [" << how << "] " << w << "x" << h << " frame " << frame << " not described: " << d.refusal.substr(0, 400) << '\n';
      return;
    }
    graph::InstanceContext ctx;
    ctx.device = &device, ctx.graph = &*d.graph, ctx.canonical = d.canonical.get(), ctx.plan = d.plan.get(), ctx.registry = registry;
    ctx.preset = d.preset ? d.preset.get() : preset.get();
    ctx.capacities = &caps;
    ctx.surfaces = surfaces;
    ctx.frame = d.contexts.empty() ? nullptr : d.contexts[0]->context();
    ctx.frame_at = [&](std::int32_t) { return ctx.frame; };
    for (std::size_t k = 1; k < d.contexts.size(); ++k) {
      graph::InstanceContext::Context x;
      x.frame = d.contexts[k]->context();
      x.frame_at = [f = x.frame](std::int32_t) { return f; };
      ctx.contexts.push_back(std::move(x));
    }
    if (!d.others.empty())
      ctx.node_frame = [&](const ir::Hash& node) -> const void* {
        const auto it = d.others.find(node);
        return it == d.others.end() ? nullptr : it->second->context();
      };
    const auto make = [&](const char* arm) {
      graph::LocalResolver resolver(device, device.derivedBudget());
      resolver.policy = [&](const graph::ProductRequest&) { return publish ? graph::Answer::Publish : graph::Answer::Keep; };
      ctx.resolver = &resolver;
      graph::survey::label(line + ",\"arm\":\"" + arm + "\"");
      auto made = graph::instantiate(ctx);
      device.reclaim();
      return made;
    };
    constexpr std::uint64_t none = 1'000'000'000'000'000;  // 1,000 s: the bound cuts nothing, and what reads it has one
    graph::survey::bound({});
    const std::uint64_t cut0 = graph::survey::cut_ns, check0 = graph::survey::check_ns;
    auto made = make("mac");
    cut_ns += graph::survey::cut_ns - cut0, check_ns += graph::survey::check_ns - check0;
    if (!made.instance) {
      ++refused;
      std::cout << name << " [" << how << "] " << w << "x" << h << " frame " << frame << " refused: " << made.error.substr(0, 700) << '\n';
      graph::survey::bound(std::pair{graph::kAppleTileDispatchNs * 1000, none});
      made = make("no ceiling");
    }
    if (made.instance) {
      std::uint64_t single = 0, sum = 0;
      for (const graph::Work& x : made.instance->works)
        for (const graph::PassCut& p : x.cuts) single = std::max(single, p.single(p.extent)), sum += p.at(p.extent);
      if (single > most_single) most_single = single, at_single = frame;
      if (sum > most_sum) most_sum = sum, at_sum = frame;
    }
    if (made.instance && ctx.frame) {  // what each chunk of the composite holds, against what it is charged
      const auto& rc = regions::FrameContext::from(ctx.frame);
      for (const graph::Work& x : made.instance->works)
        for (std::size_t p = 0; p < x.cuts.size(); ++p) {
          if (x.implementation != coverage2d::kRecords || x.fragment->passes[p].name != coverage2d::kComposePass || x.frame != ctx.frame) continue;
          const coverage2d::StepData* step = rc.producers.coverage->find(x.nodes.front()->params[0].hash);
          const auto axis = coverage2d::test::axis_work({&step, 1});
          coverage2d::test::ChunkWork held;
          coverage2d::test::add_chunk_work(held, x.fragment->passes[p], x.cuts[p], axis, made.instance->dispatch_bound_ps, !x.cuts[p].ends.empty());
          held_over += held.over;
          held_chunks += held.chunks, nearest = std::max(nearest, held.nearest), ++held_works;
          if (!held.wrong.empty())
            ++wrong, std::cout << name << " [" << how << "] " << w << "x" << h << " frame " << frame << " WRONG " << held.wrong << std::endl;
        }
    }
    made = {};
    graph::survey::bound(std::pair{none, none});
    make("no bound");
    graph::survey::bound({});
  };

  if (film) {  // every mix of a dissolve from the scene into itself later on, whose two pictures are whole frames
    const std::vector<std::int64_t> of(frames.begin(), frames.end());
    std::vector<source::Shot> shots(2);
    for (auto& s : shots) {
      s.name = name, s.duration = end, s.open = [workers] { return workers; }, s.draws_3d = scene->draws_3d();
      s.frames = {of.front()}, s.keys = {ir::blake3(std::span<const std::uint8_t>())};
    }
    source::Passage mixing{1, {}};
    for (std::size_t k = 0; k + 1 < of.size(); ++k)
      mixing.frames.push_back({source::Mix::Frame{0, of[k]}, source::Mix::Frame{1, of[(k + of.size() / 2) % of.size()]}, {}, U(k + 1), U(of.size())});
    const U n = U(mixing.frames.size());
    source::FilmSource::With with;
    with.registry = registry, with.preset = preset, with.store = store, with.roots = roots;
    source::FilmSource whole(std::move(shots), with, {std::move(mixing)});
    for (U p = 1; p <= n && p < whole.positions(); ++p) survey(of[p - 1], *whole.describe(0, p));
    return refused;
  }
  const auto draw = [&](const std::vector<std::int64_t>& list) {
    source::PackageSource from(workers, list, registry, preset, store, roots, source::ViewBounds::Whole, source::Positions::Frames);
    for (U p = 0; p < from.positions(); ++p) survey(list[p], *from.describe(0, p));
  };
  draw({frames.begin(), frames.end()});
  if (c.num("refine", 0)) {
    std::set<std::int64_t> more;
    const std::int64_t reach = std::max<std::int64_t>(1, c.num("every", 10));
    for (const std::int64_t at : {at_single, at_sum})
      for (std::int64_t f = std::max<std::int64_t>(0, at - reach + 1); f < std::min(end, at + reach); ++f)
        if (!frames.contains(f)) more.insert(f);
    if (!more.empty()) draw({more.begin(), more.end()});
    frames.insert(more.begin(), more.end());
  }
  std::cout << name << " [" << how << "] " << w << "x" << h << ": " << frames.size() << " of " << end << " frames, refused " << refused << ", dearest pass "
            << double(most_single) / 1e9 << " ms at " << at_single << ", dearest frame " << double(most_sum) / 1e9 << " ms at " << at_sum << "; held " << held_chunks << " chunks of " << held_works << " works, " << wrong << " wrong works, " << held_over << " over the bound, nearest " << nearest << "; checked in " << double(check_ns) / 1e3 / double(std::max<std::uint64_t>(1, held_works))
            << " and cut in " << double(cut_ns) / 1e3 / double(std::max<std::uint64_t>(1, held_works)) << " us each"
            << "; runs counted " << coverage2d::runs_calls - calls0 << " times, "
            << (coverage2d::runs_calls > calls0 ? double(coverage2d::runs_ns - ns0) / 1e3 / double(coverage2d::runs_calls - calls0) : 0.) << " us each" << std::endl;
  return refused;
}
}  // namespace

int main(int argc, char** argv) try {
  if (argc < 3) throw std::runtime_error("usage: pld-source-cuts PACKAGE NAME key=value... [-- key=value...]");
  ::unsetenv("PALLADION_LOAD_CEILING");
  ir::Diagnostics diag;
  const auto scene = scene::OpenedScene::open_file(argv[1], diag);
  if (!scene) {
    for (const auto& i : diag.items()) std::cerr << i.to_json() << '\n';
    throw std::runtime_error("no scene");
  }
  std::vector<Config> all(1);
  for (int k = 3; k < argc; ++k) {
    const std::string a = argv[k];
    if (a == "--") all.emplace_back();
    else all.back().v[a.substr(0, a.find('='))] = a.substr(a.find('=') + 1);
  }
  int failed = 0;
  for (const Config& c : all) try {
      run(scene, argv[2], c);
    } catch (const std::exception& e) {
      ++failed;
      std::string how;
      for (const auto& [k, v] : c.v) how += k + "=" + v + " ";
      std::cout << argv[2] << " [" << how << "] could not run: " << e.what() << std::endl;
    }
  return failed;
} catch (const std::exception& e) {
  std::cerr << "cuts: " << e.what() << '\n';
  return 2;
}
