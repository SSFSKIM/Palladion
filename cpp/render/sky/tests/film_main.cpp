// pld-lit-film: what a whole film costs on the GPU, pass by pass, drawn as `palladion master` draws it (its preset, the
// package's shaders, its formulas' kernels, its finish), one frame at a time and nothing read back.
//
//   pld-lit-film PACKAGE OUT [FIRST-LAST[/EVERY]]
//       A line of JSON for each frame on OUT: its number, whether it was drawn again, the microseconds of each pass by the
//       node's kind, its number among the frame's nodes of that kind and the pass's name, and the card's energy counter,
//       clock and power when it was done. EVERY: only runs of 8 frames, one every so many frames, each after 4 that don't count.
//   PLD_WARM=<seconds>: draws the beginning over and over before the time that counts, so that the driver has made its busy
//       kernels a second time. PLD_WHOLE=1: no pass is timed, the frame's submission alone. PLD_STEPS, PLD_SIZE=WxH.
//   PLD_PICTURES=<directory>: each frame that counts is read back and left there as <frame>.rgba, four bytes a pixel.
#include <dlfcn.h>

#include <chrono>
#include <fstream>
#include <future>
#include <iostream>
#include <map>

#include "palladion/ir/container.h"
#include "palladion/render/shadows/shadows.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "world.h"
#include "hold_view.h"
#include "../../source/tests/loop_rate.h"

namespace palladion::render::sky::test {
namespace {
std::vector<std::string> args;
using Clock = std::chrono::steady_clock;

/// The card's own counters, by NVIDIA's library where there is one.
struct Card {
  using Init = int (*)();
  using ByIndex = int (*)(unsigned, void**);
  using Energy = int (*)(void*, unsigned long long*);
  using One = int (*)(void*, int, unsigned*);
  using Power = int (*)(void*, unsigned*);
  void* device = nullptr;
  Energy energy = nullptr;
  One clock = nullptr;
  Power power = nullptr;
  Card() {
    void* lib = dlopen("libnvidia-ml.so.1", RTLD_NOW);
    if (!lib) return;
    const auto init = reinterpret_cast<Init>(dlsym(lib, "nvmlInit_v2"));
    const auto by = reinterpret_cast<ByIndex>(dlsym(lib, "nvmlDeviceGetHandleByIndex_v2"));
    if (!init || !by || init() || by(0, &device)) { device = nullptr; return; }
    energy = reinterpret_cast<Energy>(dlsym(lib, "nvmlDeviceGetTotalEnergyConsumption"));
    clock = reinterpret_cast<One>(dlsym(lib, "nvmlDeviceGetClockInfo"));
    power = reinterpret_cast<Power>(dlsym(lib, "nvmlDeviceGetPowerUsage"));
  }
  unsigned long long mj() const { unsigned long long v = 0; if (device && energy) energy(device, &v); return v; }
  unsigned mhz() const { unsigned v = 0; if (device && clock) clock(device, 1, &v); return v; }
  unsigned mw() const { unsigned v = 0; if (device && power) power(device, &v); return v; }
};

TEST(Package, Film) {
  gpu::DeviceOptions options = gpu::testkit::options();
  options.rays = true, options.validation = false, options.submissionTiming = true, options.timestampsPerList = 4096;
  PLD_GPU_OPEN(dev, options);
  ASSERT_TRUE(dev->facts().rays.enabled) << gpu::rayRefusal(dev->facts());
  ir::Diagnostics diagnostics;
  const auto scene = scene::OpenedScene::open_file(args.at(0), diagnostics);
  ASSERT_TRUE(scene);
  std::ofstream out(args.at(1));
  ASSERT_TRUE(out);
  const auto text = [](const char* name, const std::string& otherwise) { const char* v = std::getenv(name); return v ? std::string(v) : otherwise; };
  const U steps = U(std::stoul(text("PLD_STEPS", "8")));
  const std::string size = text("PLD_SIZE", "1920x1080");
  const bool whole = std::getenv("PLD_WHOLE") != nullptr;
  const bool dual = std::getenv("PLD_DUAL") != nullptr;
  const std::string pictures = text("PLD_PICTURES", "");

  std::vector<std::int64_t> frames;  // then whether each counts
  std::vector<bool> counted;
  std::int64_t first = 0, last = scene->duration() - 1, every = 0;
  if (args.size() > 2) {
    const std::string& r = args[2];
    first = std::stoll(r), last = std::min(last, std::int64_t(std::stoll(r.substr(r.find('-') + 1))));
    if (const auto slash = r.find('/'); slash != std::string::npos) every = std::stoll(r.substr(slash + 1));
  }
  const auto take = [&](std::int64_t f, bool counts) { frames.push_back(f), counted.push_back(counts); };
  if (!every) for (std::int64_t f = first; f <= last; ++f) take(f, f > first);
  else for (std::int64_t run = first; run + 12 <= last + 1; run += every) for (std::int64_t k = 0; k < 12; ++k) take(run + k, k > 3);
  const double warm = std::stod(text("PLD_WARM", "0"));
  const std::size_t range = std::min<std::size_t>(frames.size(), 400);
  ASSERT_GT(range, 0u);
  constexpr std::size_t kMostWarm = 1600;
  std::vector<std::int64_t> all;
  if (warm > 0) while (all.size() < kMostWarm) all.insert(all.end(), frames.begin(), frames.begin() + std::ptrdiff_t(range));
  const std::size_t warming = all.size();
  all.insert(all.end(), frames.begin(), frames.end());
  if (dual) all.insert(all.end(), frames.begin(), frames.end());

  const source::Brought brought = source::brought_by(scene);
  source::Parts parts;
  parts.lit = true, parts.rays = true, parts.two_views = steps > 1, parts.rows = brought.rows, parts.overlay = coverage2d::kGroup;
  loop::EngineJob job;
  auto registry = source::make_registry(dev->deviceClass(), parts);
  registry = source::add_kernels(*registry, brought.formulas);
  if (brought.finish) registry = source::add_finish(*registry);
  if (brought.shaders) registry = source::add_shaders(*registry, brought.shaders);
  job.registry = registry;
  job.preset = source::make_preset("master-1080p", *registry, *dev, [&](schema::PresetT& preset) {
    auto& s = *preset.settings;
    s.output_width = U(std::stoul(size)), s.output_height = U(std::stoul(size.substr(size.find('x') + 1)));
    s.shutter_steps = steps, s.shutter_angle = steps > 1 ? 180 : 360;
  });
  const auto made_at = Clock::now();
  // Ask only for what is actually dispatched. A cold warm of the entire
  // registry compiles cards in air even for a film with neither, for minutes.
  std::string why;
  job.pipelines = graph::Pipelines::begin(*registry, *dev, nullptr, &why, 4, job.preset.get(), [] { return false; });
  ASSERT_TRUE(job.pipelines) << why;
  std::fprintf(stderr, "pipelines %.1f s\n", std::chrono::duration<double>(Clock::now() - made_at).count());
  if (std::getenv("PLD_LOOP")) {
    // Production scheduler and resident store. As pld-frame-stages rate,
    // hand each encoder surface straight back; no interior timestamps.
    using namespace std::chrono_literals;
    const U w = U(std::stoul(size)), h = U(std::stoul(size.substr(size.find('x') + 1)));
    loop::Engine engine(*dev, {});
    const Card meter;
    auto workers = std::make_shared<source::SceneWorkers>(scene, brought);
    for (U id : {1u, 2u}) {
      auto run = job;
      run.spec.id = id, run.spec.window = 4;
      run.spec.streams.push_back({U(frames.size()), 0});
      run.renderEpoch = ir::blake3(std::span(job.renderEpoch.bytes).subspan(0, id));
      run.source = std::make_shared<source::PackageSource>(workers, frames, job.registry, job.preset, engine.residents(),
          graph::TodayRoots{{graph::OutputKind::Surface}, false, false, steps > 1}, source::ViewBounds::Whole, source::Positions::Frames);
      source::rate::Capture capture(U(frames.size()), w, h, true, 1);
      run.sinks.push_back(std::make_shared<source::rate::DeviceSink>(*dev, media::VideoFormat{w, h, {60, 1}}, 8, capture));
      capture.start();
      const auto start = Clock::now();
      engine.add(std::move(run));
      ASSERT_TRUE(engine.wait(id, 600s) && engine.settle(30s));
      const double wall = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
      capture.stop();
      ASSERT_EQ(engine.failure(id), loop::Failure::None) << engine.failureText(id);
      out << "{\"round\":" << id << ",\"frames\":" << frames.size() << ",\"ms\":" << wall / frames.size() << ",\"mhz\":" << meter.mhz() << "}\n";
    }
    return;
  }
  const auto store = std::make_shared<view3d::TestStore>(*dev);
  source::PackageSource source(std::make_shared<source::SceneWorkers>(scene, brought), all, job.registry, job.preset, store,
                               graph::TodayRoots{{pictures.empty() ? graph::OutputKind::Nv12 : graph::OutputKind::Rgba8}, false, false, steps > 1}, source::ViewBounds::Whole, source::Positions::Frames);
  LocalResolver resolver(*dev, dev->derivedBudget());
  HoldView prior(resolver);
  const bool names = std::getenv("PLD_NAMES") != nullptr;
  const bool hold = std::getenv("PLD_HOLD") != nullptr;
  struct Roomy final : CapacityTable {
    LocalCapacityTable of;
    std::optional<std::uint64_t> get(const CapacityId& id) const override {
      const auto v = of.get(id);
      return v && id.node.is_zero() ? std::optional(*v + *v / 8) : v;
    }
    void learn(const CapacityId& id, std::uint64_t demand) override { of.learn(id, demand); }
  } capacities;
  const Card card;
  // The next frames are described ahead, by a few threads, as the frame loop has it.
  constexpr std::size_t kAhead = 6;
  std::map<U, std::future<std::shared_ptr<const loop::Described>>> ahead;
  std::map<ir::Hash, U> last_asked;
  std::size_t known = 0;
  auto begun = Clock::now();
  std::size_t at = 0;
  for (U k = 0; k < all.size(); ++k) {
    const bool warm_up = k < warming;
    if (warm_up && k % range == 0 && std::chrono::duration<double>(Clock::now() - begun).count() >= warm) { k = U(warming) - 1; continue; }
    std::erase_if(ahead, [&](auto& of) { return of.first < k || of.first > k + kAhead; });
    for (U next = k; next <= k + kAhead && next < all.size(); ++next)
      if (!ahead.contains(next)) ahead[next] = std::async(std::launch::async, [&source, next] { return source.describe(0, next); });
    const auto f = ahead.at(k).get();
    if (std::getenv("PLD_COUNTS")) std::fprintf(stderr, "frame %lld\n", (long long)all[k]);
    ahead.erase(k);
    ASSERT_TRUE(f->refusal.empty()) << all[k] << ": " << f->refusal;
    InstanceContext ctx;
    ctx.graph = f->graph.get(), ctx.canonical = f->canonical.get(), ctx.plan = f->plan.get();
    ctx.registry = job.registry, ctx.preset = job.preset.get(), ctx.resolver = &resolver, ctx.capacities = &capacities;
    ctx.pipelines = job.pipelines, ctx.device = dev.get(), ctx.frame = f->contexts.front()->context();
    ctx.frame_at = [&](std::int32_t offset) -> const void* { return f->neighbours.at(0).at(offset)->context(); };
    ctx.node_frame = [&](const ir::Hash& node) -> const void* {
      const auto it = f->others.find(node);
      return it == f->others.end() ? nullptr : it->second->context();
    };
    const bool replay = k >= warming + frames.size();
    ctx.time_each_pass = !whole && !replay;
    if (hold || names) prior.start(ctx, all[k], names, !warm_up && !replay && std::getenv("PLD_VIEWS"));
    if (names) continue;
    for (; known < resolver.asked().size(); ++known) last_asked[resolver.asked()[known]] = k;
    std::erase_if(last_asked, [&](const auto& of) { return of.second + 2 < k && (resolver.forget(of.first), true); });
    for (U tries = 0;; ++tries) {
      ASSERT_LT(tries, k && k != warming ? 60u : 4000u);
      prior.answered.clear();
      if (tries) resolver.forget(), prior.until.clear();
      const Instantiated made = instantiate(ctx);
      ASSERT_TRUE(made.instance) << all[k] << ": " << made.error;
      const auto needed = graph::unmade(*made.instance, *dev);
      if (!needed.empty()) {
        const auto wait = Clock::now();
        ASSERT_EQ(job.pipelines->await(needed), "");
        std::fprintf(stderr, "made %zu in %.3f s\n", needed.size(), std::chrono::duration<double>(Clock::now() - wait).count());
      }
      std::vector<std::uint8_t> bytes;
      std::vector<std::pair<std::string, A>> times;
      bool again = false;
      A gpu = 0;
      const auto before = Clock::now();
      std::map<std::string, std::vector<U>> mirrors;
      ASSERT_NO_FATAL_FAILURE(run(*dev, *made.instance, ctx, capacities, bytes, again, &times, nullptr, ctx.time_each_pass ? &mirrors : nullptr, &gpu));
      if (again) continue;
      if (warm_up && k == 0) begun = Clock::now();
      if (warm_up || !counted[(k - warming) % frames.size()]) break;
      if (!pictures.empty()) {
        std::ofstream pic(pictures + "/" + std::to_string(all[k]) + ".rgba", std::ios::binary);
        ASSERT_TRUE(pic.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size())));
      }
      out << "{\"f\":" << all[k] << ",\"again\":" << tries << ",\"gpu\":" << double(gpu) / 1e3 << ",\"us\":" << std::chrono::duration<double, std::micro>(Clock::now() - before).count()
          << ",\"at\":" << std::chrono::duration<double>(Clock::now() - begun).count() << ",\"mj\":" << card.mj() << ",\"mhz\":" << card.mhz() << ",\"mw\":" << card.mw() << ",\"p\":{";
      std::map<std::string, double> of;
      for (const auto& [name, ns] : times) of[name] += double(ns) / 1e3;
      for (bool one = true; const auto& [name, us] : of) out << (std::exchange(one, false) ? "\"" : ",\"") << name << "\":" << std::round(us * 10) / 10;
      out << "},\"replay\":" << int(replay) << ",\"mirrors\":{";
      for (bool one = true; const auto& [name, v] : mirrors)
        out << (std::exchange(one, false) ? "\"" : ",\"") << name << "\":[" << v[0] << "," << v[1] << "," << v[2] << "," << v[3] << "]";
      out << "}}\n";
      ++at;
      break;
    }
  }
  std::fprintf(stderr, "%zu frames in %.1f s\n", at, std::chrono::duration<double>(Clock::now() - begun).count());
}

}  // namespace
}  // namespace palladion::render::sky::test

int main(int argc, char** argv) {
  testing::InitGoogleTest(&argc, argv);
  for (int k = 1; k < argc; ++k) palladion::render::sky::test::args.emplace_back(argv[k]);
  if (palladion::render::sky::test::args.size() < 2) {
    std::cerr << "usage: pld-lit-film PACKAGE OUT [FIRST-LAST[/EVERY]]\n";
    return 2;
  }
  return RUN_ALL_TESTS();
}
