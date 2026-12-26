// pld-lamp-shares: a package's frames with how much of their lamps arrives, beside the same asked with many rays.
//
//   pld-lamp-shares look PACKAGE OUT FRAME[,FRAME...] [WIDTH HEIGHT [STEPS STEP [SHARED OWN [EXACT]]]]
//       Writes OUT-FRAME.f32 for each: 16 floats a pixel (world.h's Seen), and what the lists held.
//   pld-lamp-shares time PACKAGE FRAMES FROM [WIDTH HEIGHT [STEPS STEP [SHARED OWN]]]
//       Consecutive frames, nothing read back: each pass's milliseconds, the middle of FRAMES.
//
// WHOLE=1 asks over the whole shutter, for the view at STEP; FROM=k does too, of a second view whose first is at step k.
// FINE=n compares a view over the whole shutter with many rays at 8 n moments of it: STEPS is 8 n then.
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
  source::Blur blur;
  regions::ResourceFn resources;
  std::shared_ptr<const scene::FrameDescription> describe(std::int64_t frame) const {
    ir::Diagnostics diagnostics;
    auto d = workers->describe(frame, blur, diagnostics);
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
  o.blur.shutter = eval::Shutter::of(*w.settings);
  o.resources = [scene](const ir::Hash& id) { return scene->evaluator().resource(id).value_or(std::span<const std::uint8_t>{}); };
}
/// A frame of 8 n steps as one of 9, whose moments show the j-th of each n steps, and whose step 4, which none does, is
/// `view`'s.
std::shared_ptr<const scene::FrameDescription> thinned(const scene::FrameDescription& d, U n, U j, U view) {
  const auto pick = [&](auto& v, std::size_t each = 1) {
    if (v.size() != 8 * n * each) return;
    std::remove_reference_t<decltype(v)> out;
    for (U s = 0; s < 9; ++s) {
      const std::size_t at = s == 4 ? view : n * (s < 4 ? s : s - 1) + j;
      out.insert(out.end(), v.begin() + at * each, v.begin() + (at + 1) * each);
    }
    v = std::move(out);
  };
  auto out = std::make_shared<scene::FrameDescription>(d);
  auto v = std::make_shared<scene::View>(*d.view);
  auto s = std::make_shared<scene::Scene3>(*d.scene3);
  pick(v->steps), pick(s->sky.steps), pick(s->fill.steps);
  for (auto& l : s->lamps) pick(l.value.steps);
  std::vector<scene::Draw3> draws;
  s->each_draw([&](U, const scene::Draw3& w) { draws.push_back(w); });
  for (auto& w : draws) {
    pick(w.model);
    if (w.kernel.leaf_count) pick(w.kernel.params, w.kernel.leaf_count);
  }
  s->runs.clear(), s->draw_count = 0;
  if (!draws.empty()) s->add(scene::make_run3({draws.begin(), draws.end()}));
  v->hash.bytes[0] ^= U(j + 1), s->hash.bytes[0] ^= U(j + 1);
  out->view = v, out->scene3 = s;
  return out;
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
  if (std::getenv("WHOLE")) w.ask->whole = true;
  const U fine = std::getenv("FINE") ? U(std::atoi(std::getenv("FINE"))) : 0;
  std::unique_ptr<World> many;
  if (fine) {
    many = std::make_unique<World>(*dev);
    *many->ask = *w.ask;
    many->ask->step = 4, many->ask->from.reset(), many->ask->whole = true, w.ask->exact = 0;
    ASSERT_NO_FATAL_FAILURE(many->open(9));
  }
  Opened o;
  ASSERT_NO_FATAL_FAILURE(opened(w, args.at(1), o));
  // FRESH: a file of places to ask anew, or one for each frame, <FRESH>.<frame>; NODE: whose lamps they are of; FRESH_RAYS, FRESH_OWN.
  if (const char* node = std::getenv("NODE")) w.ask->node = U(std::atoi(node));
  const auto fresh_of = [&](std::int64_t frame) {
    const char* at = std::getenv("FRESH");
    if (!at) return;
    std::ifstream in(std::string(at) + "." + std::to_string(frame), std::ios::binary);
    if (!in) in = std::ifstream(at, std::ios::binary);
    U many = 0;
    in.read(reinterpret_cast<char*>(&many), 4);
    Fresh& f = fresh_places();
    f.words.resize(2 * std::size_t(many)), f.node = w.ask->node;
    in.read(reinterpret_cast<char*>(f.words.data()), std::streamsize(8 * std::size_t(many)));
    if (const char* v = std::getenv("FRESH_RAYS")) f.rays = U(std::atoi(v));
    if (const char* v = std::getenv("FRESH_OWN")) f.own = U(std::atoi(v));
    const char* enough = std::getenv("FRESH_ENOUGH");
    f.own = (f.own & 255) | U(enough ? std::atoi(enough) : 16) << 8;
  };
  const auto report = [&] {
    std::string out;
    for (const auto& [name, words] : w.reports)
      if (name.starts_with("shared_rays") && words.size() > 23)
        out += ",\"" + name + "\":{\"own\":" + std::to_string(words[3] + words[19]) + ",\"rest\":" + std::to_string(words[4]) + ",\"rooms\":[" + std::to_string(words[6]) + "," + std::to_string(words[7]) + "],\"fresh\":[" + std::to_string(words[20]) + "," + std::to_string(words[21]) + "," + std::to_string(words[22]) + "," + std::to_string(words[23]) + "]}";
    return out;
  };
  if (look) {
    std::stringstream frames(args.at(3));
    for (std::string f; std::getline(frames, f, ',');) {
      const auto d = o.describe(std::stoll(f));
      ASSERT_TRUE(d);
      fresh_of(std::stoll(f));
      if (!casts(*d)) {
        std::printf("{\"frame\":%s,\"casts\":false}\n", f.c_str());
        continue;
      }
      ASSERT_NO_FATAL_FAILURE(w.frame(d, o.resources, o.workers->brought.formulas));
      if (fine) {
        std::vector<Seen> sum(w.seen.size());
        for (U j = 0; j < fine; ++j) {
          ASSERT_NO_FATAL_FAILURE(many->frame(thinned(*d, fine, j, w.ask->step), o.resources, o.workers->brought.formulas));
          for (std::size_t k = 0; k < sum.size(); ++k)
            for (int c = 0; c < 4; ++c) sum[k].exact[c] += many->seen[k].exact[c] / float(fine), sum[k].arrived[c] += many->seen[k].arrived[c] / float(fine);
        }
        for (std::size_t k = 0; k < sum.size(); ++k) std::memcpy(w.seen[k].exact, sum[k].exact, 16), std::memcpy(w.seen[k].arrived, sum[k].arrived, 16);
      }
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
      fresh_of(from + k);
      ASSERT_NO_FATAL_FAILURE(w.frame(d, o.resources, o.workers->brought.formulas));
      if (k < 2) continue;  // meshes and capacities
      std::map<std::string, double> of;
      double all = 0;
      for (const auto& [name, ns] : w.times) {
        const std::string pass = name.substr(name.find('.', name.find('#')) + 1);  // kind#node.pass
        of[pass] += double(ns) / 1e6;
        if (!pass.starts_with("shadows.")) continue;
        all += double(ns) / 1e6;
        const std::string node = name.substr(name.find('#'), name.find('.', name.find('#')) - name.find('#'));
        of[(pass.starts_with("shadows.fresh") ? "shadows/fresh" : "shadows/whole") + node] += double(ns) / 1e6;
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
