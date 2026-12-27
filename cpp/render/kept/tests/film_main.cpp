// pld-lit-film: a film's frames as `palladion master` draws them (its preset, the package's shaders, its formulas' kernels, its
// finish), one after another, with what each costs the GPU; its light from key instants or each frame's own. Run by hand.
//
//   pld-lit-film PACKAGE OUT [FIRST-LAST[/EVERY]]
//       OUT.jsonl: a line a frame: its number, how often it was drawn again, the microseconds of its submissions and of each pass by
//       the node's kind, its number among the frame's nodes of that kind and the pass's name. EVERY: only runs of 12 frames, one
//       every so many, of which the first four don't count.
//   PLD_KEYS=1         its light is read from key instants (render/kept)
//   PLD_WAYS=32        all light but the lamps' own that comes to its places is found by whole paths (traced::kLightArrived), so many ways a place
//   PLD_ARRIVED_KEYS=64  and read from key instants, whose places have so many (render/kept/arrived.h)
//   PLD_PICTURES=DIR   writes DIR/N.ppm     PLD_RAYS=fine: many rays for every place, for a picture to compare with
//   PLD_WARM=<seconds> draws the beginning over and over before what counts     PLD_WHOLE=1: no pass is timed, the submissions alone
//   PLD_ALONE=1        nothing is kept from one frame to the next: each is drawn as if it were asked for alone
//   PLD_STEPS=8, PLD_SIZE=WxH, PLD_VALIDATE=1     PLD_PIPES=DIR: its pipelines are kept there; those alone that its frames ask for are made, by PLD_THREADS
#include <cmath>
#include <chrono>
#include <fstream>
#include <future>
#include <iostream>
#include <map>
#include <sstream>

#include "../../sky/tests/world.h"
#include "palladion/ir/container.h"
#include "palladion/render/kept/arrived.h"
#include "palladion/render/kept/kept.h"
#include "palladion/render/shadows/shadows.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"

namespace palladion::render::kept::test {
namespace {
using namespace graph;
using sky::test::A;
using sky::test::U;
std::vector<std::string> args;
using Clock = std::chrono::steady_clock;
std::string text(const char* name, const std::string& otherwise) {
  const char* v = std::getenv(name);
  return v ? std::string(v) : otherwise;
}

TEST(Package, Film) {
  gpu::DeviceOptions options = gpu::testkit::options();
  options.rays = true, options.validation = std::getenv("PLD_VALIDATE") != nullptr, options.pipelineCache = text("PLD_PIPES", "");
  PLD_GPU_OPEN(dev, options);
  ASSERT_TRUE(dev->facts().rays.enabled) << gpu::rayRefusal(dev->facts());
  ir::Diagnostics diagnostics;
  const auto scene = scene::OpenedScene::open_file(args.at(0), diagnostics);
  ASSERT_TRUE(scene);
  std::ofstream out(args.at(1) + ".jsonl");
  ASSERT_TRUE(out);
  const U steps = U(std::stoul(text("PLD_STEPS", "8")));
  const std::string size = text("PLD_SIZE", "1920x1080"), pictures = text("PLD_PICTURES", "");
  const U width = U(std::stoul(size)), height = U(std::stoul(size.substr(size.find('x') + 1)));
  const bool keys = text("PLD_KEYS", "0") == "1", whole = text("PLD_WHOLE", "0") == "1", fine = text("PLD_RAYS", "frame") == "fine", alone = text("PLD_ALONE", "0") == "1";

  std::vector<std::int64_t> frames;  // then whether each counts
  std::vector<bool> counted;
  std::int64_t first = 0, last = scene->duration() - 1, every = 0;
  if (args.size() > 2) {
    const std::string& r = args[2];
    first = std::stoll(r), last = std::min(last, std::int64_t(std::stoll(r.substr(r.find('-') + 1))));
    if (const auto slash = r.find('/'); slash != std::string::npos) every = std::stoll(r.substr(slash + 1));
  }
  if (!every) for (std::int64_t f = first; f <= last; ++f) frames.push_back(f), counted.push_back(true);
  else for (std::int64_t run = first; run + 12 <= last + 1; run += every) for (std::int64_t k = 0; k < 12; ++k) frames.push_back(run + k), counted.push_back(k > 3);
  const double warm = std::stod(text("PLD_WARM", "0"));
  const std::size_t range = std::min<std::size_t>(frames.size(), 400);
  std::vector<std::int64_t> all;
  if (warm > 0) while (all.size() < 20'000) all.insert(all.end(), frames.begin(), frames.begin() + std::ptrdiff_t(range));
  const std::size_t warming = all.size();
  all.insert(all.end(), frames.begin(), frames.end());

  const source::Brought brought = source::brought_by(scene);
  source::Parts parts;
  parts.lit = true, parts.rays = true, parts.light_keys = keys, parts.two_views = steps > 1, parts.rows = brought.rows, parts.overlay = coverage2d::kGroup;
  auto registry = source::make_registry(dev->deviceClass(), parts);
  registry = source::add_kernels(*registry, brought.formulas);
  if (brought.finish) registry = source::add_finish(*registry);
  if (brought.shaders) registry = source::add_shaders(*registry, brought.shaders);
  ASSERT_TRUE(registry);
  const auto preset = source::make_preset("master-1080p", *registry, *dev, [&](schema::PresetT& p) {
    p.settings->output_width = width, p.settings->output_height = height, p.settings->shutter_steps = steps, p.settings->shutter_angle = steps > 1 ? 180 : 360;
    const auto name = [&](const char* kind, const std::string& group) {
      auto line = std::make_unique<schema::ClassPreferenceT>();
      line->node = kind, line->device_class = schema_class(dev->deviceClass()), line->implementations = {group};
      std::erase_if(p.class_preferences, [&](const auto& l) { return l->node == line->node; });
      p.class_preferences.push_back(std::move(line));
    };
    if (const std::string ways = text("PLD_WAYS", ""); !ways.empty()) name("engine.light_arrived", "paths." + ways);
    if (const std::string ways = text("PLD_ARRIVED_KEYS", ""); !ways.empty()) name(kArrivedKey, ways);
    if (!fine) return;
    for (auto& line : p.class_preferences) {
      if (line->node == shadows::kLampSharesKind || line->node == shadows::kLampSharesFromFirst) line->implementations = {"shared_rays.4.32"};
      if (line->node == sky::kSkyLight || line->node == sky::kSkyNow || line->node == sky::kKeyLight || line->node == sky::kSkyLightOfKey) line->implementations = {"1080.32.256"};
    }
  });
  const auto pipelines = source::begin_pipelines(*registry, *preset, *dev, nullptr, U(std::stoul(text("PLD_THREADS", "4"))), [] { return false; });
  const auto store = std::make_shared<view3d::TestStore>(*dev);
  graph::TodayRoots roots{{pictures.empty() ? graph::OutputKind::Nv12 : graph::OutputKind::Rgba8}, false, false, steps > 1};
  source::PackageSource source(std::make_shared<source::SceneWorkers>(scene, brought), all, registry, preset, store, roots, source::ViewBounds::Whole, source::Positions::Frames);
  auto resolver = std::make_unique<LocalResolver>(*dev, dev->derivedBudget());
  struct Roomy final : CapacityTable {
    LocalCapacityTable of;
    std::optional<std::uint64_t> get(const CapacityId& id) const override {
      const auto v = of.get(id);
      return v && id.node.is_zero() ? std::optional(*v + *v / 8) : v;
    }
    void learn(const CapacityId& id, std::uint64_t demand) override { of.learn(id, demand); }
  } capacities;
  // The next frames are described ahead, by a few threads, as the frame loop has it.
  constexpr std::size_t kAhead = 6;
  std::map<U, std::future<std::shared_ptr<const loop::Described>>> ahead;
  std::map<ir::Hash, U> last_asked;
  std::size_t known = 0, drawn = 0;
  const auto begun = Clock::now();
  for (U k = 0; k < all.size(); ++k) {
    const bool warm_up = k < warming;
    if (warm_up && k % range == 0 && std::chrono::duration<double>(Clock::now() - begun).count() >= warm) { k = U(warming) - 1; continue; }
    std::erase_if(ahead, [&](auto& of) { return of.first < k || of.first > k + kAhead; });
    for (U next = k; next <= k + kAhead && next < all.size(); ++next)
      if (!ahead.contains(next)) ahead[next] = std::async(std::launch::async, [&source, next] { return source.describe(0, next); });
    const auto f = ahead.at(k).get();
    ahead.erase(k);
    ASSERT_TRUE(f->refusal.empty()) << all[k] << ": " << f->refusal;
    if (alone) resolver = std::make_unique<LocalResolver>(*dev, dev->derivedBudget()), known = 0, last_asked.clear();
    InstanceContext ctx;
    ctx.graph = f->graph.get(), ctx.canonical = f->canonical.get(), ctx.plan = f->plan.get();
    ctx.registry = registry, ctx.preset = preset.get(), ctx.resolver = resolver.get(), ctx.capacities = &capacities;
    ctx.pipelines = pipelines, ctx.device = dev.get(), ctx.frame = f->contexts.front()->context();
    if (!f->neighbours.empty())  // what its glossy things mirror is told by the frames beside it too
      ctx.frame_at = [&](std::int32_t offset) -> const void* {
        const auto it = f->neighbours[0].find(offset);
        return it == f->neighbours[0].end() ? nullptr : it->second->context();
      };
    ctx.node_frame = [&](const ir::Hash& node) -> const void* {
      const auto it = f->others.find(node);
      return it == f->others.end() ? nullptr : it->second->context();
    };
    ctx.time_each_pass = !whole;
    for (; known < resolver->asked().size(); ++known) last_asked[resolver->asked()[known]] = k;
    std::erase_if(last_asked, [&](const auto& of) { return of.second + 2 < k && (resolver->forget(of.first), true); });
    for (U tries = 0;; ++tries) {
      ASSERT_LT(tries, 4000u);
      if (tries) resolver->forget();
      const Instantiated made = instantiate(ctx);
      ASSERT_TRUE(made.instance) << all[k] << ": " << made.error;
      std::vector<std::uint8_t> bytes;
      std::vector<std::pair<std::string, A>> times;
      std::map<std::string, std::vector<U>> said;
      bool again = false;
      A gpu = 0;
      const auto before = Clock::now();
      ASSERT_NO_FATAL_FAILURE(sky::test::run(*dev, *made.instance, ctx, capacities, bytes, again, &times, nullptr, &said, &gpu));
      if (again) continue;
      if (warm_up || !counted[k - warming]) break;
      out << "{\"f\":" << all[k] << ",\"again\":" << tries << ",\"gpu\":" << double(gpu) / 1e3 << ",\"us\":" << std::chrono::duration<double, std::micro>(Clock::now() - before).count() << ",\"p\":{";
      std::map<std::string, double> of;
      for (const auto& [name, ns] : times) of[name] += double(ns) / 1e3;
      for (bool one = true; const auto& [name, us] : of) out << (std::exchange(one, false) ? "\"" : ",\"") << name << "\":" << std::round(us * 10) / 10;
      out << "},\"kept\":{";
      for (bool one = true; const auto& [name, words] : said)
        if (name.find("light_kept") != std::string::npos || name.find("arrived_kept") != std::string::npos || name.find("lamp_shares") != std::string::npos || name.find("sky_light") != std::string::npos) {
          out << (std::exchange(one, false) ? "\"" : ",\"") << name << "\":[";
          for (std::size_t w = 0; w < words.size(); ++w) out << (w ? "," : "") << words[w];
          out << "]";
        }
      out << "}}\n";
      ++drawn;
      if (pictures.empty()) break;
      ASSERT_EQ(bytes.size(), std::size_t(width) * height * 4);
      std::ofstream file(pictures + "/" + std::to_string(all[k]) + ".ppm", std::ios::binary);
      file << "P6\n" << width << " " << height << "\n255\n";
      std::vector<std::uint8_t> rgb(std::size_t(width) * height * 3);
      for (std::size_t p = 0; p < rgb.size() / 3; ++p) std::memcpy(&rgb[3 * p], &bytes[4 * p], 3);
      file.write(reinterpret_cast<const char*>(rgb.data()), std::streamsize(rgb.size()));
      break;
    }
  }
  std::fprintf(stderr, "%zu frames in %.1f s\n", drawn, std::chrono::duration<double>(Clock::now() - begun).count());
}

}  // namespace
}  // namespace palladion::render::kept::test

int main(int argc, char** argv) {
  testing::InitGoogleTest(&argc, argv);
  for (int k = 1; k < argc; ++k) palladion::render::kept::test::args.emplace_back(argv[k]);
  if (palladion::render::kept::test::args.size() < 2) return std::cerr << "usage: pld-lit-film PACKAGE OUT [FIRST-LAST[/EVERY]]\n", 2;
  return RUN_ALL_TESTS();
}
