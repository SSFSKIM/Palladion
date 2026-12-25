// Whole frames of a moving shutter with copies of flat pictures laid on one view in its middle (engine.shutter.lookup over
// engine.crowd), against the frame of many plain steps in which each copy is drawn among everything else, each step
// from another place in the pixels, and beside them the eight steps that such a frame has otherwise.
#include <future>

#include "crowd_flock.h"
#include "palladion/gpu/testkit.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/scene/moments.h"
#include "shutter_frames.h"

namespace palladion::render::view3d::raster_test {
namespace {
namespace tk = gpu::testkit;

struct Case {
  const char* name;
  Shot shot{};
  Shutter shutter{};
  double mean = 3, worst = 60;  // steps of 255: the root of the mean square and the largest, of what the copies change
};
void PrintTo(const Case& c, std::ostream* to) { *to << c.name; }

class CopiesOverAShutter : public ::testing::TestWithParam<Case> {
 protected:
  void SetUp() override {
    std::string why;
    dev_ = tk::open(tk::options(), &why);
    if (!dev_) {
      if (tk::required()) FAIL() << "no device: " << why;
      GTEST_SKIP() << "no device: " << why;
    }
    if (dev_->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  }
  void TearDown() override {
    pl_.reset();
    if (!dev_) return;
    EXPECT_TRUE(tk::noErrors(*dev_));
    tk::drain(dev_);
  }
  enum class How { Steps, OneView };
  /// `spread`: the steps look from places all over the pixel, or else as they are.
  void draw(const Case& c, How how, U steps, bool copies, bool spread, std::vector<std::uint8_t>& out) {
    Shutter s = c.shutter;
    const bool still = !c.shot.moves;
    if (spread) s.jitter = 2 * std::tan(kFov / 2) / float(c.shot.height);
    s.steps = how == How::OneView ? still ? 1 : 2 : steps, s.overlays = how == How::OneView ? 8 : 0;
    if (copies)
      s.more = [&](scene::DescriptionBuilder& b, std::span<const float> times) {
        for (scene::Draw3& d : flocked_->draws(c.shot, times)) b.draw3(std::move(d));
      };
    std::shared_ptr<const scene::FrameDescription> desc = shutter_frame(meshes_, s, c.shot.width, c.shot.height);
    const ResourceFn resources = [&](const ir::Hash& h) { return meshes_(h); };
    FlatPictures flat;
    if (how == How::OneView) {
      if (copies) desc = scene::with_crowds(*desc, [&](const scene::Draw3& d) { return flat.of(d, resources); });
      ASSERT_TRUE(desc);
      desc = scene::scene3_steps(*desc) == 1 ? scene::middle_of_still(*desc) : scene::with_middle(*desc);
    }
    Ask ask{.width = c.shot.width, .height = c.shot.height, .steps = steps, .two_views = how == How::OneView, .wide = how == How::OneView, .lit = true};
    ask.pools = {{"nodes", A(c.shot.width) * c.shot.height * 64}, {"tail32", 60'000}, {"tail128", 60'000}, {"tail512", 20'000}, {"lists", 4 * A(c.shot.width) * c.shot.height}};
    std::optional<NodeRef> copied;
    ask.more = [&](const auto& d, const auto&, TestStore& store, regions::Producers& producers, TodayRoots& roots) {
      const auto works = rows::works_of(*d->scene3);
      if (works.empty()) return;
      auto residents = std::make_shared<rows::Residents>(works, nullptr);
      residents->found(store.request(residents->requests()), 0);
      producers.rows = std::make_shared<const rows::FrameData>(rows::FrameData{package_, works, residents});
      if (!has_crowd(*d)) {
        producers.copies = Copies::of(producers.view, 0);
        roots.copies = [this, d, c](GraphBuilder& b) { return add_copies(b, *d, c.shot.width, c.shot.height, 0); };
        return;
      }
      const CrowdView hides{producers.shutter->margin, 1};
      producers.crowd = Crowd::of(producers.view, hides);
      roots.crowd = [this, d, c, hides](GraphBuilder& b, NodeRef surfaces, NodeRef need, std::optional<NodeRef> glass) {
        const CrowdNodes n = add_crowd_on(b, *d, c.shot.width, c.shot.height, hides, surfaces, need, glass);
        TodayRoots::Crowd to{{Input::of(n.list)}, {Input::of(n.crowd)}, {}};
        if (n.low) to.coarse.push_back(Input::of(*n.low));
        return to;
      };
    };
    Frame f;
    TestStore store(*dev_);
    ASSERT_NO_FATAL_FAILURE(instantiate_frame(*dev_, reg_, pl_, desc, meshes_, store, ask, f));
    if (const auto missing = graph::unmade(*f.inst.instance, *dev_); !missing.empty()) {
      std::promise<std::string> made;
      pl_->first(missing, [&](const std::string& refused) { made.set_value(refused); });
      ASSERT_EQ(made.get_future().get(), "");
    }
    if (how == How::OneView) ASSERT_EQ(f.ran().contains("shutter.given.middle.rigid"), true);
    if (how == How::OneView && copies) ASSERT_TRUE(f.ran().contains(crowd_kind(CrowdPlan::of(*desc, 1, 1).more, c.shutter.glass || c.shutter.cards)));
    ASSERT_NO_FATAL_FAILURE(run(*dev_, nullptr, f, out));
    out.resize(std::size_t(c.shot.width) * c.shot.height * 4);
  }
  struct Off { double mean = 0, worst = 0; };
  static Off off(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
    Off o;
    std::size_t n = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
      if (i % 4 == 3) continue;
      const double d = double(a[i]) - b[i];
      o.mean += d * d, o.worst = std::max(o.worst, std::abs(d)), ++n;
    }
    o.mean = std::sqrt(o.mean / double(n));
    return o;
  }
  static void keep(const char* name, const Shot& s, const std::vector<std::uint8_t>& p) {
    const char* const to = std::getenv("PLD_DUMP_DIR");
    if (!to) return;
    std::FILE* f = std::fopen((std::string(to) + "/" + name + ".ppm").c_str(), "wb");
    if (!f) return;
    std::fprintf(f, "P6 %u %u 255\n", s.width, s.height);
    for (std::size_t i = 0; i < p.size(); i += 4) std::fwrite(&p[i], 1, 3, f);
    std::fclose(f);
  }

  std::unique_ptr<gpu::Device> dev_;
  Meshes meshes_;
  std::optional<Flocked> flocked_;
  std::shared_ptr<const rows::Package> package_;
  std::shared_ptr<const RegistrySnapshot> reg_;
  std::shared_ptr<const Pipelines> pl_;
};

TEST_P(CopiesOverAShutter, AreThePictureOfManySteps) {
  Case c = GetParam();
  c.shot.width = 256, c.shot.height = 144;
  c.shot.stand = {0, 0, 9};  // before the camera of the room
  flocked_.emplace(c.shot, meshes_);
  ASSERT_TRUE(flocked_->tables);
  {
    package_ = rows::Package::open(std::array{flocked_->ask, flocked_->kept});
    Registry r(*registry(false, false, true, {.middle = true, .crowds = true}));
    rows::register_kind(r), register_copies_kind(r), register_copies(r), register_crowd(r);
    rows::add_rows(r, package_);
    std::string why;
    reg_ = r.freeze(&why);
    ASSERT_TRUE(reg_) << why;
    pl_ = Pipelines::begin(*reg_, *dev_, nullptr, &why);
    ASSERT_TRUE(pl_) << why;
  }
  const bool still = !c.shot.moves;
  std::vector<std::uint8_t> bare, exact, exact_bare, eight, one;
  ASSERT_NO_FATAL_FAILURE(draw(c, How::OneView, 8, true, false, one));
  ASSERT_NO_FATAL_FAILURE(draw(c, How::OneView, 8, false, false, bare));
  ASSERT_NO_FATAL_FAILURE(draw(c, How::Steps, 64, true, true, exact));
  ASSERT_NO_FATAL_FAILURE(draw(c, How::Steps, 64, false, true, exact_bare));
  ASSERT_NO_FATAL_FAILURE(draw(c, How::Steps, still ? 1 : 8, true, false, eight));
  for (const auto& [of, picture] : {std::pair{"one", &one}, {"exact", &exact}, {"eight", &eight}, {"bare", &bare}, {"exact_bare", &exact_bare}}) keep((std::string(c.name) + "-" + of).c_str(), c.shot, *picture);
  const Off mine = off(one, exact), room = off(bare, exact_bare), today = off(eight, exact), changed = off(exact, exact_bare);
  std::printf("%-22s one view %.2f, at most %.0f; without copies %.2f, at most %.0f; eight steps %.2f, at most %.0f; the copies change %.1f\n", c.name, mine.mean, mine.worst, room.mean, room.worst, today.mean, today.worst, changed.mean);
  EXPECT_GT(changed.mean, 5) << "the copies are hardly seen";
  EXPECT_LE(mine.mean, room.mean + c.mean);
  EXPECT_LE(mine.worst, std::max(room.worst, c.worst));
}

Shot still(Shot s = {}) { return s.moves = false, s; }
Shot lit(Shot s = {}) { return s.shown = false, s.light = true, s; }
INSTANTIATE_TEST_SUITE_P(Rooms, CopiesOverAShutter,
                         ::testing::Values(Case{"still", still(), {.way = 0}}, Case{"still_light", still(lit({.opacity = .7})), {.way = 0}}, Case{"still_glass", still(), {.way = 0, .glass = true}},
                                           Case{"moving", {}, {}}, Case{"over_things_at_rest", {}, {.way = 0}}, Case{"glass", {}, {.glass = true}}, Case{"cards", {}, {.cards = true, .wall = true}},
                                           Case{"overlays", {}, {.moving_overlay = true}}, Case{"overlays_glass", {}, {.moving_overlay = true, .glass = true}}, Case{"light", lit({.opacity = .7, .gives = 5}), {}},
                                           Case{"light_glass", lit({.gives = 5}), {.glass = true}}, Case{"both", {.rows = 80, .light = true}, {.glass = true}}, Case{"camera", {.shift = .1}, {.pan = true}},
                                           Case{"coarse", {.rows = 40, .picture = puff(), .large = 3, .shift = .15, .spin = .1, .lean = .05}, {.glass = true}}),
                         [](const auto& p) { return std::string(p.param.name); });

}  // namespace
}  // namespace palladion::render::view3d::raster_test
