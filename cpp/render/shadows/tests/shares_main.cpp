// pld-lamp-shares: a package's frames with how much of their lamps arrives, beside the same asked with many rays.
//
//   pld-lamp-shares look PACKAGE OUT FRAME[,FRAME...] [WIDTH HEIGHT [STEPS STEP [SHARED OWN [EXACT]]]]
//       Writes OUT-FRAME.f32 for each: 16 floats a pixel (world.h's Seen), and what the lists held.
//   pld-lamp-shares time PACKAGE FRAMES FROM [WIDTH HEIGHT [STEPS STEP [SHARED OWN]]]
//       Consecutive frames, nothing read back: each pass's milliseconds, the middle of FRAMES.
//
// One JSON object a line on standard output.
#include <chrono>
#include <fstream>
#include <iostream>
#include <sstream>

#include "palladion/eval/scene.h"
#include "palladion/render/source/package.h"
#include "world.h"

namespace palladion::render::shadows::test {
namespace {

std::vector<std::string> args;
U number(std::size_t k, U otherwise) { return k < args.size() ? U(std::stoul(args[k])) : otherwise; }

struct Opened {
  std::shared_ptr<source::SceneWorkers> workers;
  eval::Shutter shutter;
  regions::ResourceFn resources;
  std::shared_ptr<const scene::FrameDescription> describe(std::int64_t frame) const {
    ir::Diagnostics diagnostics;
    auto d = workers->describe(frame, {shutter}, diagnostics);
    for (const auto& item : diagnostics.items()) std::cerr << item.to_json() << '\n';
    return d;
  }
};
void opened(const World& w, const std::string& package, Opened& o) {
  ir::Diagnostics diagnostics;
  const auto scene = scene::OpenedScene::open_file(package, diagnostics);
  for (const auto& item : diagnostics.items()) std::cerr << item.to_json() << '\n';
  ASSERT_TRUE(scene);
  o.workers = std::make_shared<source::SceneWorkers>(scene);
  o.shutter = eval::Shutter::of(*w.settings);
  o.resources = [scene](const ir::Hash& id) { return scene->evaluator().resource(id).value_or(std::span<const std::uint8_t>{}); };
}
double middle(std::vector<double> v) {
  std::ranges::sort(v);
  return v.empty() ? 0 : v[v.size() / 2];
}

TEST(Package, LampShares) {
  const bool look = args.at(0) == "look";
  gpu::DeviceOptions options = gpu::testkit::options();
  options.rays = true;
  PLD_GPU_OPEN(dev, options);
  ASSERT_TRUE(dev->facts().rays.enabled) << gpu::rayRefusal(dev->facts());
  World w(*dev);
  w.ask->width = number(4, 1920), w.ask->height = number(5, 1080);
  w.ask->step = number(7, 0);
  w.ask->rays = {number(8, 4), number(9, 16)};
  w.ask->exact = look ? number(10, 1024) : 0, w.ask->read = look;
  if (const char* from = std::getenv("FROM")) w.ask->from = U(std::atoi(from)), w.ask->whole = true;  // the light of a first view at that step
  ASSERT_NO_FATAL_FAILURE(w.open(number(6, 1)));
  Opened o;
  ASSERT_NO_FATAL_FAILURE(opened(w, args.at(1), o));
  const auto report = [&] {
    std::string out;
    for (const auto& [name, words] : w.reports)
      if (name.starts_with("shared_rays") && words.size() > 7)
        out += ",\"" + name + "\":{\"own\":" + std::to_string(words[3]) + ",\"rest\":" + std::to_string(words[4]) + ",\"rooms\":[" + std::to_string(words[6]) + "," + std::to_string(words[7]) + "]}";
    return out;
  };
  if (look) {
    std::stringstream frames(args.at(3));
    for (std::string f; std::getline(frames, f, ',');) {
      const auto d = o.describe(std::stoll(f));
      ASSERT_TRUE(d);
      if (!casts(*d)) {
        std::printf("{\"frame\":%s,\"casts\":false}\n", f.c_str());
        continue;
      }
      ASSERT_NO_FATAL_FAILURE(w.frame(d, o.resources, o.workers->brought.formulas));
      std::ofstream out(args.at(2) + "-" + f + ".f32", std::ios::binary);
      out.write(reinterpret_cast<const char*>(w.seen.data()), std::streamsize(w.seen.size() * sizeof(Seen)));
      double off = 0;
      for (const Seen& s : w.seen) off += std::abs(s.arrives[0] - s.arrived[0]);
      std::printf("{\"frame\":%s,\"attempts\":%u,\"lamps\":%zu,\"first_lamp_mean_error\":%.6f%s}\n", f.c_str(), w.attempts, casting_lamps(*d->scene3).size(),
                  off / double(w.seen.size()), report().c_str());
      std::fflush(stdout);
    }
  } else {
    const U frames = number(2, 40);
    const std::int64_t from = number(3, 0);
    w.change = [](InstanceContext& c) { c.time_each_dispatch = true; };
    w.resolver.policy = [](const ProductRequest& r) { return r.label.starts_with(rays::kPartForm) ? Answer::Publish : Answer::Keep; };
    std::map<std::string, std::vector<double>> took;
    for (U k = 0; k < frames + 2; ++k) {
      const auto d = o.describe(from + k);
      ASSERT_TRUE(d && casts(*d)) << from + k;
      ASSERT_NO_FATAL_FAILURE(w.frame(d, o.resources, o.workers->brought.formulas));
      if (k < 2) continue;  // meshes and capacities
      std::map<std::string, double> of;
      double all = 0;
      for (const auto& [name, ns] : w.times) {
        const std::string pass = name.substr(name.find('.', name.find('#')) + 1);  // kind#node.pass
        of[pass] += double(ns) / 1e6;
        if (pass.starts_with("shadows.")) all += double(ns) / 1e6;
      }
      of["shadows"] = all;
      for (const auto& [name, ms] : of) took[name].push_back(ms);
    }
    std::printf("{\"width\":%u,\"height\":%u,\"steps\":%u,\"frames\":%u%s", w.ask->width, w.ask->height, w.settings->shutter_steps, frames, report().c_str());
    for (const auto& [name, v] : took) std::printf(",\"%s\":%.4f", name.c_str(), middle(v));
    std::printf("}\n");
  }
  EXPECT_EQ(dev->errorCount(), 0u);
}

}  // namespace
}  // namespace palladion::render::shadows::test

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  if (argc < 5 || (std::string(argv[1]) != "look" && std::string(argv[1]) != "time"))
    return std::fprintf(stderr, "usage: pld-lamp-shares look PACKAGE OUT FRAMES [WIDTH HEIGHT [STEPS STEP [SHARED OWN [EXACT]]]]\n"
                                "       pld-lamp-shares time PACKAGE FRAMES FROM [WIDTH HEIGHT [STEPS STEP [SHARED OWN]]]\n"), 2;
  palladion::render::shadows::test::args.assign(argv + 1, argv + argc);
  return RUN_ALL_TESTS();
}
