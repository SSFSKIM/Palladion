// pld-sky-times: what a package's frames cost on the GPU, pass by pass, one frame at a time and nothing read back.
//
//   pld-sky-times PACKAGE FRAMES [WIDTH HEIGHT [STEPS [GROUP]]]
//       FRAMES: first-last. STEPS: past 1, blurred as a film's
//       frames are. GROUP: choose.h's. A line of JSON on standard output: of the frames in which
//       no key view was lit, each node's milliseconds, the middle of theirs, and each pass's; and
//       the middle of what the key views cost, where one was; the mean of all frames, and the slowest; "span", from the first
//       pass's begin to the last one's end, less than the sum where passes run together; and how many of each kind of
//       structure and of key views were built in one; and each node by itself, where a frame has several of a kind; and what
//       asked for a frame again, with how much; and what each node of the last frame reported. UNLIT=1: without shadows, as if the device had no rays. PLD_PRESET=<name>: another than
//       "preview"; a master evaluates formulas by kernels of their own.
//       MIRROR: one of mirror.h's qualities. BESIDE=0: what is mirrored is not shared with the frames beside each; else their records are kept
//       from frame to frame, and each makes the one that is new to it.
//       PLD_LEAST: goes through FRAMES so many times and counts the least of each frame's times, on a card that others use too.
//       PLD_SIZES=1: print the ray nodes' memory slots for the first frame, in bytes, on stderr.
//       PALLADION_BLOB_ROOT: where the files lie that the package names, shapes by samples among them; else the usual store.
//       EDGES: from how much on a sharp frame's edges are cleaned, one of view.h's kEdgeContrasts.
#include <chrono>
#include <iostream>
#include <map>
#include <numeric>

#include "palladion/graph/neighbours.h"
#include "palladion/ir/container.h"
#include "palladion/media/pictures.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "choose.h"
#include "palladion/render/view3d/lit.h"
#include "world.h"

namespace palladion::render::sky::test {
namespace {
std::vector<std::string> args;
double middle(const std::map<std::size_t, double>& of) {
  std::vector<double> v;
  for (const auto& [at, ms] : of) v.push_back(ms);
  std::ranges::sort(v);
  return v.empty() ? 0 : v[v.size() / 2];
}

TEST(Package, Times) {
  gpu::DeviceOptions options = gpu::testkit::options();
  options.rays = true, options.validation = false;
  PLD_GPU_OPEN(dev, options);
  ASSERT_TRUE(dev->facts().rays.enabled) << gpu::rayRefusal(dev->facts());
  ir::Diagnostics diagnostics;
  const auto scene = scene::OpenedScene::open_file(args.at(0), diagnostics);
  ASSERT_TRUE(scene);
  const auto dash = args.at(1).find('-');
  std::vector<std::int64_t> frames;
  for (std::int64_t f = std::stoll(args[1]); f <= std::stoll(args[1].substr(dash + 1)); ++f) frames.push_back(f);
  // PLD_WARM: draws the range over and over for so many seconds before the time that counts. A driver may make a kernel that runs
  // often a second time while it runs (NVIDIA's does, some 5 to 12 s after a process starts), and the two need not be as fast.
  const char* const asked_warm = std::getenv("PLD_WARM");
  const double warm = asked_warm ? std::stod(asked_warm) : 0;
  const std::size_t range = frames.size();
  const std::size_t turns = std::getenv("PLD_LEAST") ? std::max(std::stoul(std::getenv("PLD_LEAST")), 1ul) : 1;
  constexpr std::size_t kMostWarm = 20'000;
  while ((warm > 0 && frames.size() < kMostWarm) || frames.size() < range * turns) frames.insert(frames.end(), frames.begin(), frames.begin() + std::ptrdiff_t(range));
  auto begun = std::chrono::steady_clock::now();
  std::size_t first_timed = 0;  // of the range that counts, whose first frame does not
  bool timing = warm <= 0;
  const auto number = [&](std::size_t k, U otherwise) { return k < args.size() ? U(std::stoul(args[k])) : otherwise; };
  const std::string group = args.size() > 5 ? args[5] : "";
  source::Parts parts;
  const source::Brought brought = source::brought_by(scene);
  const U steps = number(4, 1);
  parts.mirrors = !std::getenv("QUICK");  // as --light quick
  parts.overlay = "coverage2d", parts.lit = !std::getenv("UNLIT"), parts.two_views = steps > 1, parts.rows = brought.rows, parts.shaders = brought.shaders, parts.formulas = brought.formulas;
  if (!scene->views().empty()) parts.overlay = "coverage2d.front", parts.layers = true;  // which show pictures, as the daemon's do
  const bool compiled = std::ranges::any_of(brought.formulas->surfaces(), [](const auto& s) { return s.error.empty() && !s.tape_error.empty(); });  // as the daemon has it
  const char* const named = std::getenv("PLD_PRESET");
  const std::function<void(schema::PresetT&)> change = [&](schema::PresetT& preset) {
    auto& s = *preset.settings;
    s.output_width = number(2, 1920), s.output_height = number(3, 1080), s.shutter_steps = steps, s.shutter_angle = steps > 1 ? 180 : s.shutter_angle;
    choose(preset, group);
    if (compiled) s.expr_evaluator = schema::ExprEvaluator::Kernel;
    const char* const mirror = std::getenv("MIRROR");
    const char* const edges = std::getenv("EDGES");
    for (auto& line : preset.class_preferences) {
      if (compiled && line->implementations == std::vector{std::string(graph::expr_group(schema::ExprEvaluator::Tape))}) line->implementations = {std::string(graph::expr_group(s.expr_evaluator))};
      if (edges && view3d::cleans(line->node)) line->implementations = {view3d::edge_group(std::strtof(edges, nullptr))};
      if (mirror && (line->node == kSkyMirror || line->node == kMirrorRays)) line->implementations = {mirror};
      if (line->node != graph::kRecord) continue;
      if (const char* const beside = std::getenv("BESIDE"); beside && std::string_view(beside) == "0") line->implementations.clear();
      else if (mirror) line->implementations = {mirror};
    }
  };
  parts.rays = dev->facts().rays.enabled;
  loop::EngineJob job;
  job.registry = source::make_registry(dev->deviceClass(), parts);
  if (parts.formulas) job.registry = source::add_kernels(*job.registry, parts.formulas);
  if (scene->may_finish()) job.registry = source::add_finish(*job.registry);
  if (parts.shaders) job.registry = source::add_shaders(*job.registry, parts.shaders);
  job.preset = source::make_preset(named ? named : "preview", *job.registry, *dev, change);
  std::string refused;
  job.pipelines = Pipelines::begin(*job.registry, *dev, nullptr, &refused, 0, &*job.preset);  // what these frames ask for, not the whole registry's
  ASSERT_TRUE(job.pipelines) << refused;
  const auto store = std::make_shared<view3d::TestStore>(*dev);
  source::PackageSource source(std::make_shared<source::SceneWorkers>(scene, source::Brought{.blobs = media::usualBlobs()}), frames, job.registry, job.preset, store,
                               graph::TodayRoots{{graph::OutputKind::Rgba8}, false, false, steps > 1}, source::ViewBounds::Whole, source::Positions::Frames);
  LocalResolver resolver(*dev, dev->derivedBudget());
  // With room to spare, as the frame loop has it: a need that grows by a little in every frame would have each drawn twice.
  struct Roomy final : CapacityTable {
    LocalCapacityTable of;
    std::optional<std::uint64_t> get(const CapacityId& id) const override {
      const auto v = of.get(id);
      return v && id.node.is_zero() ? std::optional(*v + *v / 8) : v;
    }
    void learn(const CapacityId& id, std::uint64_t demand) override { of.learn(id, demand); }
  } capacities;
  std::map<ir::Hash, U> last;  // when a product was last asked for: this resolver puts nothing away by itself
  using Times = std::map<std::size_t, double>;  // by the frame's place in the range, the least where it comes more than once
  std::map<std::string, Times> nodes, passes, keys, each;
  Times all, every, whole;
  std::map<std::string, U> why;
  std::map<std::string, std::vector<U>> said;
  std::size_t known = 0;
  std::map<std::string, U> built;  // what is kept from frame to frame, made in all of them
  for (U k = 0; k < frames.size(); ++k) {
    if (timing && k == first_timed + range * turns) break;
    if (!timing && k == range) begun = std::chrono::steady_clock::now();  // its pipelines are made
    if (!timing && k >= range && k % range == 0 && std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count() >= warm) timing = true, first_timed = k;
    const bool counts = timing && (k - first_timed) % range != 0;
    const auto put = [&](Times& to, double ms) {
      const auto [at, fresh] = to.try_emplace((k - first_timed) % range, ms);
      if (!fresh) at->second = std::min(at->second, ms);
    };
    const auto f = source.describe(0, k);
    ASSERT_TRUE(f->refusal.empty()) << f->refusal;
    InstanceContext ctx;
    ctx.graph = f->graph.get(), ctx.canonical = f->canonical.get(), ctx.plan = f->plan.get();
    ctx.registry = job.registry, ctx.preset = job.preset.get(), ctx.resolver = &resolver, ctx.capacities = &capacities;
    ctx.pipelines = job.pipelines, ctx.device = dev.get(), ctx.frame = f->contexts.front()->context();
    const auto beside = [&](std::size_t of) {
      return [&f, of](std::int32_t offset) -> const void* { return f->neighbours.at(of).at(offset)->context(); };
    };
    ctx.frame_at = beside(0);
    for (std::size_t c = 1; c < std::max(f->contexts.size(), f->neighbours.size()); ++c)  // the views that it shows
      ctx.contexts.push_back({c < f->contexts.size() ? f->contexts[c]->context() : nullptr, beside(c)});
    ctx.node_frame = [&](const ir::Hash& node) -> const void* {
      const auto it = f->others.find(node);
      return it == f->others.end() ? nullptr : it->second->context();
    };
    ctx.time_each_pass = true;
    if (k % range == 0) resolver.forget(), last.clear();  // the range over again, and not what was kept of its last turn
    for (; known < resolver.asked().size(); ++known) last[resolver.asked()[known]] = k;
    std::erase_if(last, [&](const auto& of) { return of.second + 2 < k && (resolver.forget(of.first), true); });
    for (U tries = 0;; ++tries) {
      ASSERT_LT(tries, k ? 9u : 4000u);  // the first finds the size of each mesh's structure
      if (tries) resolver.forget();
      const Instantiated made = instantiate(ctx);
      ASSERT_TRUE(made.instance) << made.error;
      if (!k && !tries && std::getenv("PLD_SIZES"))
        for (const Unit& u : made.instance->units)
          for (std::size_t s = 0; s < std::min(u.labels.slots.size(), u.graph.slots.size()); ++s) {
            const auto& label = u.labels.slots[s];
            if (label.contains("_rays") || label.contains("field_"))
              std::fprintf(stderr, "[rays] %s %llu bytes\n", label.c_str(), static_cast<unsigned long long>(u.graph.slots[s].bytes));
          }
      std::vector<std::uint8_t> bytes;
      said.clear();
      std::vector<std::pair<std::string, A>> times;
      bool again = false;
      A span = 0;
      for (const Unit& u : made.instance->units)
        for (const U w : u.works)
          if (const auto& of = made.instance->works[w].nodes; counts && !of.empty())
            if (const std::string& kind = of[0]->kind->id; kind == rays::kMeshRays || kind == rays::kSurfaceRays || kind == rays::kSceneRays || kind == kKeyLight) ++built[kind];
      ASSERT_NO_FATAL_FAILURE(run(*dev, *made.instance, ctx, capacities, bytes, again, &times, counts ? &why : nullptr, &said, &span));
      if (again) continue;
      if (!counts) break;  // the first builds what the others find
      std::map<std::string, double> of, one, own;
      double sum = 0;
      for (const auto& [name, ns] : times) {
        const std::string node = name.substr(0, name.find('#')), pass = name.substr(std::min(name.find('.', name.find('#')), name.size()));
        of[node] += double(ns) / 1e6, sum += double(ns) / 1e6;
        own[std::getenv("PLD_EACH") ? name : name.substr(0, name.size() - pass.size())] += double(ns) / 1e6;
        one[node + pass] += double(ns) / 1e6;
      }
      const bool lit = std::ranges::any_of(times, [](const auto& t) { return t.first.starts_with(kKeyLight); });
      for (const auto& [name, ms] : of) put((lit ? keys : nodes)[name], ms);
      for (const auto& [name, ms] : own) put(each[name], ms);
      put(every, sum), put(whole, double(span) / 1e6);
      if (!lit) put(all, sum);
      for (const auto& [name, ms] : one)
        if (!lit || name.starts_with(kKeyLight)) put(passes[name], ms);
      break;
    }
  }
  ASSERT_TRUE(timing) << "PLD_WARM is longer than " << kMostWarm << " frames take";
  frames.resize(range);
  const auto say = [](const char* what, const std::map<std::string, Times>& of) {
    std::printf(",\"%s\":{", what);
    bool first = true;
    for (const auto& [name, ms] : of) std::printf("%s\"%s\":[%.3f,%zu]", std::exchange(first, false) ? "" : ",", name.c_str(), middle(ms), ms.size());
    std::printf("}");
  };
  std::printf("{\"frames\":%zu,\"without_a_key_view\":%zu,\"ms\":%.3f,\"mean_of_all\":%.3f", frames.size() - 1, all.size(), middle(all),
              std::accumulate(every.begin(), every.end(), 0.0, [](double sum, const auto& of) { return sum + of.second; }) / double(every.size()));
  std::printf(",\"span\":%.3f,\"span_mean\":%.3f", middle(whole), std::accumulate(whole.begin(), whole.end(), 0.0, [](double sum, const auto& of) { return sum + of.second; }) / double(whole.size()));
  // As resolved, and not as asked for: the preset, and who evaluates its formulas.
  std::printf(",\"preset\":\"%s\",\"formulas\":\"%s\"", job.preset->table.name.c_str(), schema::EnumNameExprEvaluator(job.preset->table.settings->expr_evaluator));
  const auto slowest = std::ranges::max_element(every, {}, &Times::value_type::second);
  std::printf(",\"slowest\":[%lld,%.3f]", static_cast<long long>(frames[slowest->first]), slowest->second);
  for (const auto& [kind, n] : built) std::printf(",\"%s a frame\":%.3f", kind.c_str(), double(n) / double((frames.size() - 1) * turns));
  say("nodes", nodes), say("with_a_key_view", keys), say("passes", passes), say("each", each);
  std::printf(",\"again\":{");
  for (bool first = true; const auto& [name, n] : why) std::printf("%s\"%s\":%u", std::exchange(first, false) ? "" : ",", name.c_str(), n);
  std::printf("},\"said\":{");
  for (bool first = true; const auto& [name, words] : said) {
    std::printf("%s\"%s\":[", std::exchange(first, false) ? "" : ",", name.c_str());
    for (std::size_t w = 0; w < words.size(); ++w) std::printf(w ? ",%u" : "%u", words[w]);
    std::printf("]");
  }
  std::printf("}}\n");
}

}  // namespace
}  // namespace palladion::render::sky::test

int main(int argc, char** argv) {
  testing::InitGoogleTest(&argc, argv);
  for (int k = 1; k < argc; ++k) palladion::render::sky::test::args.emplace_back(argv[k]);
  if (palladion::render::sky::test::args.size() < 2) {
    std::cerr << "usage: pld-sky-times PACKAGE FIRST-LAST [WIDTH HEIGHT [STEPS [GROUP]]]   (PLD_WARM=<seconds> first; PLD_EACH=1: the passes of each node)\n";
    return 2;
  }
  return RUN_ALL_TESTS();
}
