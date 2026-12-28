// A small film of blades that are copied for the rows of a table, each bent by its own row (eval::RowForms), over a floor under a sun, a
// panel and a sky: the same bytes whoever draws it, and the same picture as of as many nodes, each bent by numbers of its own.
#include <set>

#include "blades.h"
#include "frames.h"
#include "palladion/gpu/testkit.h"
#include "palladion/render/rays/rays.h"

namespace palladion::render::sky::test {
namespace {
namespace tk = gpu::testkit;

using namespace shapes::testing::blades;

// Forty blades, two kinds. Where they stand, a ray sees one structure per kind at each moment, beside the floor.
// When their places are given over time they stay instances, even at an instant when none is flying.
TEST(FormsFrames, AFieldIsOneStructureButAFlightIsInstances) {
  for (bool travel : {false, true}) {
    Film f;
    const auto scene = f.open({.travel = travel});
    ASSERT_TRUE(scene);
    scene::Worker worker(scene);
    ir::Diagnostics said;
    for (const std::uint32_t steps : {1u, 2u, 8u}) {
      const auto d = worker.describe(1, {steps, 360}, said);
      ASSERT_TRUE(d && !said.has_errors()) << eval::test::messages(said);
      rays::Casters::Choice choice;
      choice.between = steps == 2;
      const auto casters = rays::Casters::of(d, steps, rays::kMoments, choice);
      ASSERT_TRUE(casters);
      EXPECT_EQ(casters->structures.size(), 1 + 2 * steps * (travel ? kRows : 1));
      EXPECT_EQ(casters->instances, 1 + steps * (travel ? kRows : 2));
      if (!travel) {
        std::size_t blades = 0;
        for (const auto& p : casters->parts)
          if (p.field) blades += p.field->count;
        EXPECT_EQ(blades, kRows);  // one blade per row, not one (perhaps collapsed) per child per row
      }
    }
  }
}

TEST(FormsFrames, VisibilityChangesWhileTheShutterIsOpen) {
  Film f;
  const auto scene = f.open({.changes = true});
  ASSERT_TRUE(scene);
  scene::Worker worker(scene);
  ir::Diagnostics said;
  const auto d = worker.describe(1, {8, 360}, said);
  ASSERT_TRUE(d && !said.has_errors()) << eval::test::messages(said);
  const auto casters = rays::Casters::of(d, 8);
  ASSERT_TRUE(casters);
  std::size_t changes = 0;
  d->scene3->each_draw([&](auto, const scene::Draw3& draw) {
    if (draw.copied && draw.copied->places->steps > 1) ++changes;
  });
  ASSERT_EQ(changes, 2);
  EXPECT_EQ(casters->instances, 17);
}

struct How {
  std::uint32_t steps;
  bool film;
};
void same_film(Way way, std::vector<How> hows, bool instances = false) {
  Film copied, single;
  way.copies = true;
  const auto field = copied.open(way);
  way.travel = instances, way.copies = instances;
  const auto nodes = single.open(way);
  ASSERT_TRUE(field && nodes);
  if (instances) {
    // Neither the holes nor the alternating absent rows should make this an instance-vs-instance test.
    scene::Worker worker(field);
    ir::Diagnostics said;
    const auto d = worker.describe(1, {1, 360}, said);
    ASSERT_TRUE(d && !said.has_errors()) << eval::test::messages(said);
    const auto scene = rays::Casters::of(d, 1);
    ASSERT_TRUE(scene);
    ASSERT_EQ(std::ranges::count_if(scene->parts, [](const auto& p) { return bool(p.field); }), 2);
  }
  const auto workers = [](const Film& f, const auto& scene) {
    source::Brought brought = source::brought_by(scene);
    brought.blobs = f.blobs;
    return std::make_shared<source::SceneWorkers>(scene, brought);
  };
  const auto of_field = workers(copied, field), of_nodes = workers(single, nodes);
  std::vector<std::int64_t> all;
  for (std::int64_t f = 0; f < kFrames; ++f) all.push_back(f);
  using Pictures = std::vector<std::vector<std::uint8_t>>;
  const auto draw = [&](const char* how, const auto& by, gpu::DeviceOptions options, const std::vector<std::int64_t>& frames, How h, std::vector<ir::Hash>& want, Pictures* pictures) {
    std::fprintf(stderr, "[forms] %s, %u steps%s\n", how, h.steps, h.film ? ", looked up in two views" : "");
    options.rays = true;
    PLD_GPU_OPEN(dev, options);
    if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
    FramesAsk ask{.width = instances ? 256u : 640u, .height = instances ? 144u : 360u, .steps = h.steps, .film = h.film, .angle = 360};
    std::mutex m;
    if (pictures) {
      pictures->resize(frames.size());
      ask.deliver = [&](std::uint32_t at, std::span<const std::uint8_t> bytes) {
        const std::lock_guard lock(m);
        if (at < pictures->size()) (*pictures)[at].assign(bytes.begin(), bytes.end());
      };
    }
    const auto made = make_frames(*dev, by, frames, ask);
    ASSERT_EQ(made.failure, "") << how;
    EXPECT_TRUE(tk::noErrors(*dev));
    if (want.empty()) want = made.bytes;
    std::string other;
    for (std::size_t k = 0; k < frames.size(); ++k)
      if (made.bytes[k] != want[std::size_t(frames[k])]) other += " " + std::to_string(frames[k]);
    EXPECT_EQ(other, "") << how << ", " << h.steps << (h.film ? " steps looked up in two views" : " steps");
  };
  for (const How& h : hows) {
    if (h.film && !kLit) continue;
    std::vector<ir::Hash> want, other;
    Pictures of, one;
    const gpu::DeviceOptions plain = tk::options();
    ASSERT_NO_FATAL_FAILURE(draw("in order", of_field, plain, all, h, want, &of));
    if (::testing::Test::IsSkipped()) return;
    EXPECT_EQ(std::set<ir::Hash>(want.begin(), want.end()).size(), way.sways ? all.size() : 1);
    ASSERT_NO_FATAL_FAILURE(draw("backwards", of_field, plain, {all.rbegin(), all.rend()}, h, want, nullptr));
    gpu::DeviceOptions how = plain;
    how.poison = true, how.poisonPattern = 0x7f7fffffu, how.budgets.derived = 64 << 10;  // nothing that is kept from one frame to the next
    ASSERT_NO_FATAL_FAILURE(draw("poisoned, nothing kept", of_field, how, all, h, want, nullptr));
    ASSERT_NO_FATAL_FAILURE(draw(instances ? "a moving table" : "a node each", of_nodes, plain, all, h, other, &one));
    if (const char* to = std::getenv("PLD_PICTURES"))
      for (const auto& [name, pictures] : {std::pair{"copies", &of}, std::pair{instances ? "instances" : "nodes", &one}}) {
        const std::string path = std::string(to) + "/" + name + (way.sways ? "_sways" : "_leans") + (way.mirror ? "_mirror" : "") + (way.alike ? "_alike" : "") + std::to_string(h.steps) + (h.film ? "film" : "") + ".ppm";
        if (std::FILE* out = std::fopen(path.c_str(), "wb")) {
          std::fprintf(out, "P6\n%u %u\n255\n", instances ? 256u : 640u, instances ? 144u : 360u);
          for (std::size_t i = 0; i < pictures->at(1).size(); i += 4) std::fwrite(pictures->at(1).data() + i, 1, 3, out);
          std::fclose(out);
        }
      }
    for (std::size_t f = 0; f < all.size(); ++f) {
      ASSERT_EQ(of[f].size(), one[f].size());
      std::size_t far = 0;
      double sum = 0;
      for (std::size_t i = 0; i < of[f].size(); i += 4) {
        int most = 0;
        for (std::size_t c = 0; c < 3; ++c) most = std::max(most, std::abs(int(of[f][i + c]) - int(one[f][i + c]))), sum += std::abs(int(of[f][i + c]) - int(one[f][i + c]));
        far += most > 12;
      }
      const double pixels = double(of[f].size()) / 4;
      std::fprintf(stderr, "[forms] frame %zu: %.4f %% of the pixels are apart, %.4f of 255 in the mean\n", f, 100 * double(far) / pixels, sum / 3 / pixels);
      // Not the same bytes, as of copies that keep their shape (copies_frames_gpu_test.cpp).
      EXPECT_LT(double(far) / pixels, .004) << "frame " << f << ", " << h.steps << " steps";
      EXPECT_LT(sum / 3 / pixels, .4) << "frame " << f << ", " << h.steps << " steps";
    }
  }
}

TEST(FormsFrames, AFieldBesideInstances) { same_film({.mirror = true, .perforated = true, .changes = true, .tinted = true}, {{8, true}, {1, false}}, true); }

TEST(FormsFrames, AFieldOfFixedKinds) { same_film({.mirror = true, .perforated = true, .tinted = true}, {{8, true}}, true); }

TEST(FormsFrames, BladesThatShareAFewForms) { same_film({.sways = false}, {{1, false}, {8, true}}); }
TEST(FormsFrames, BladesThatEachHaveTheirOwn) { same_film({}, {{1, false}}); }
TEST(FormsFrames, BladesThatAllBendAsOne) { same_film({.alike = true}, {{1, false}, {8, true}}); }
TEST(FormsFrames, TheyBlurAsTheySway) { same_film({}, {{8, false}, {8, true}}); }
TEST(FormsFrames, AMirrorShowsThem) { same_film({.mirror = true}, {{1, false}, {8, true}}); }

}  // namespace
}  // namespace palladion::render::sky::test
