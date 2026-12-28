// Whole frames of a moving shutter with copies of flat pictures laid on one view in its middle (engine.shutter.lookup over
// engine.crowd), against the frame of many plain steps, three times as fine, in which each copy is drawn among everything
// else, and beside them the eight steps that such a frame has otherwise.
#include <future>

#include "crowd_flock.h"
#include "palladion/gpu/testkit.h"
#include "palladion/render/loop/finish.h"
#include "palladion/render/view3d/copies.h"
#include "palladion/render/view3d/glow.h"
#include "palladion/render/view3d/sent_grid.h"
#include "palladion/scene/moments.h"
#include "shutter_frames.h"

namespace palladion::render::view3d::raster_test {
namespace {
namespace tk = gpu::testkit;

struct Case {
  const char* name;
  Shot shot{};
  Shutter shutter{};
  double gate = 0;  // how far a panel in the middle of the copies goes to the right in the shutter; 0: there is none
  bool clear = false;  // it lets them through
  bool sharp = false;  // none goes to the coarse layer
  float largest = 0;   // px: the longest side of an opaque one that lamps light and that is taken from the view; 0: what engine.crowd asks for
  double over = 1;     // times the eight steps' error that it may have
  float glows = 0;     // what is brighter glows; 0: there is no finish
  float lamp = 0;      // a lamp behind the copies in the place of the panel, so bright
  bool sends = false;  // the scene's surfaces send light on, another colour from each side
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
  void open(Case& c) {
    c.shot.width = 256, c.shot.height = 144;
    c.shot.stand = {0, 0, 9};  // before the camera of the room
    flocked_.emplace(c.shot, meshes_);
    ASSERT_TRUE(flocked_->tables);
    package_ = rows::Package::open(std::array{flocked_->ask, flocked_->kept});
    Registry r(*registry(false, false, true, {.middle = true, .crowds = true}));
    rows::register_kind(r), register_copies_kind(r), register_copies(r), register_crowd(r);
    if (c.glows > 0) loop::register_finish(r, [](FusedForm&) { return false; }), register_glow_light(r);
    rows::add_rows(r, package_);
    std::string why;
    reg_ = r.freeze(&why);
    ASSERT_TRUE(reg_) << why;
    pl_ = Pipelines::begin(*reg_, *dev_, nullptr, &why);
    ASSERT_TRUE(pl_) << why;
  }
  /// Of eight places about the copies: from the left red, from the right blue, and green from below; near the camera half as much of it.
  static ir::SentAround sent() {
    ir::SentAround s;
    ir::SentValue v;
    for (int k = 0; k < 8; ++k) {
      s.places.push_back({k & 1 ? 2.f : -2.f, k & 2 ? 1.5f : -1.5f, k & 4 ? 3.f : -3.f}), s.reaches.push_back(2);
      const float much = k & 4 ? .25f : .5f;
      v.at[std::size_t(k)] = {{{much, -.8f * much, 0, 0, 0}, {much, 0, -.8f * much, 0, 0}, {much, .8f * much, 0, 0, 0}}};
    }
    s.light.values = {v};
    return s;
  }
  enum class How { Steps, OneView };
  void draw(Case c, How how, U steps, bool copies, std::vector<std::uint8_t>& out, U fine = 1) {
    c.shot.width *= fine, c.shot.height *= fine, overlay_fine = fine;
    Shutter s = c.shutter;
    const bool still = !c.shot.moves;
    s.steps = how == How::OneView ? still ? 1 : 2 : steps, s.overlays = how == How::OneView ? 8 : 0;
    s.more = [&](scene::DescriptionBuilder& b, std::span<const float> times) {
      if (c.gate > 0) {
        scene::Draw3 d;
        d.mesh = meshes_.cube;
        for (const float t : times) d.model.push_back(scene::Mat4{1.2f, 0, 0, 0, 0, 2, 0, 0, 0, 0, .05f, 0, float(c.gate) * (t - .5f), 0, 1.5f, 1});
        d.domain = c.lamp > 0 ? S::RadiometricDomain::SceneReferred : S::RadiometricDomain::DisplayReferred;
        d.material = {{.5f, .1f, .6f, c.clear ? .5f : 1.f}, 0, .45f, {c.lamp, c.lamp, c.lamp}};
        if (c.lamp > 0)
          for (std::size_t k = 0; k < d.model.size(); ++k) d.model[k] = scene::Mat4{.5f, 0, 0, 0, 0, .5f, 0, 0, 0, 0, .05f, 0, 0, 0, -3, 1};
        d.translucent = c.clear;
        b.draw3(std::move(d));
      }
      if (copies)
        for (scene::Draw3& d : flocked_->draws(c.shot, times)) b.draw3(std::move(d));
      if (c.sends) b.sent(sent());
    };
    std::shared_ptr<const scene::FrameDescription> desc = shutter_frame(meshes_, s, c.shot.width, c.shot.height);
    const ResourceFn resources = [&](const ir::Hash& h) { return meshes_(h); };
    FlatPictures flat;
    if (how == How::OneView) {
      if (copies) desc = scene::with_crowds(*desc, [&](const scene::Draw3& d) {
        auto of = flat.of(d, resources);
        if (!of || !c.sharp) return of;
        auto fine = std::make_shared<scene::FlatPicture>(*of);
        fine->soft = 0;
        return std::shared_ptr<const scene::FlatPicture>(std::move(fine));
      });
      ASSERT_TRUE(desc);
      std::shared_ptr<const scene::FrameDescription> three;  // copies that move are described in the middle too
      if (copies && c.shot.moves) {
        Shutter at = s;
        at.steps = 3, at.from = s.from + .125f * (s.to - s.from), at.to = s.from + .875f * (s.to - s.from);
        three = shutter_frame(meshes_, at, c.shot.width, c.shot.height);
      }
      desc = scene::scene3_steps(*desc) == 1 ? scene::middle_of_still(*desc) : scene::with_middle(*desc, three.get());
      ASSERT_TRUE(desc);
    }
    Ask ask{.width = c.shot.width, .height = c.shot.height, .steps = steps, .two_views = how == How::OneView, .wide = how == How::OneView, .lit = true};
    ask.pools = {{"nodes", A(c.shot.width) * c.shot.height * (fine > 1 ? 24 : 64)}, {"tail32", 60'000 * fine * fine}, {"tail128", 60'000 * fine * fine}, {"tail512", 20'000 * fine * fine}, {"lists", 4 * A(c.shot.width) * c.shot.height}};
    ask.more = [&](const auto& d, const auto&, TestStore& store, regions::Producers& producers, TodayRoots& roots) {
      const auto works = rows::works_of(*d->scene3);
      if (sends(*d->scene3)) roots.sent = [d](GraphBuilder& b, U light) { return add_sent_grid(b, *d->scene3, light); };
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
      if (c.shot.opaque || c.shot.mixed) {
        producers.copies = Copies::of(producers.view, hides.margin, true);
        roots.copies = [this, d, c, hides](GraphBuilder& b) { return add_copies(b, *d, c.shot.width, c.shot.height, hides.margin, add_crowd_list(b, *d, hides)); };
      }
      auto crowd = std::make_shared<Crowd>(*Crowd::of(producers.view, hides));
      if (c.largest > 0) crowd->head.largest = c.largest;
      producers.crowd = std::move(crowd);
      roots.crowd_asks = [d, hides](GraphBuilder& b, NodeRef tiles) { return add_crowd_asks(b, *d, hides, tiles); };
      roots.crowd = [d, c, hides, roots_sent = roots.sent](GraphBuilder& b, NodeRef tiles, NodeRef solids, bool parted) {
        const CrowdNodes n = add_crowd(b, *d, c.shot.width, c.shot.height, hides, CrowdBehind{tiles, solids}, parted, {}, roots_sent);
        TodayRoots::Crowd to{{Input::of(n.list)}, {Input::of(n.crowd)}, {}, {}};
        if (n.low) to.coarse.push_back(Input::of(*n.low));
        if (n.cards) to.cards.push_back(Input::of(*n.cards));
        return to;
      };
    };
    if (c.glows > 0)
      ask.finish = [&](GraphBuilder& b, NodeRef light, const auto&, const std::optional<Seen>& seen, auto) {
        loop::Finish f;
        f.bloom = 1, f.bloom_from = c.glows;
        return loop::add_finish(b, light, add_glow_light(b, *seen, f, schema::Look::Film), {}, f, {});
      };
    Frame f;
    TestStore store(*dev_);
    ASSERT_NO_FATAL_FAILURE(instantiate_frame(*dev_, reg_, pl_, desc, meshes_, store, ask, f));
    if (const auto missing = graph::unmade(*f.inst.instance, *dev_); !missing.empty()) {
      std::promise<std::string> made;
      pl_->first(missing, [&](const std::string& refused) { made.set_value(refused); });
      ASSERT_EQ(made.get_future().get(), "");
    }
    if (how == How::OneView) ASSERT_TRUE(f.ran().contains("shutter.given.middle.rigid") || f.ran().contains("shutter.given.middle"));  // opaque copies stay among what the view may have
    if (how == How::OneView && copies) ASSERT_TRUE(f.ran().contains(crowd_kind(CrowdPlan::of(*desc, 1, 1).more, c.shutter.glass || c.shutter.cards || c.clear)));
    ASSERT_NO_FATAL_FAILURE(run(*dev_, nullptr, f, out));
    out.resize(std::size_t(c.shot.width) * c.shot.height * 4);
  }
  /// The frame of 64 steps with nine pixels for each one: each reads a picture over an area of its own size, so one of the frame's
  /// has nearly the mean over its area and no more. In codes of 255, and not rounded to them: two pictures that are each rounded are
  /// .41 of a code apart by that alone, and less where they are made alike, as the eight steps are to this one.
  static constexpr U kFine = 3;
  void truth(const Case& c, bool copies, std::vector<float>& out) {
    std::vector<std::uint8_t> fine;
    ASSERT_NO_FATAL_FAILURE(draw(c, How::Steps, c.shot.moves || c.shutter.way != 0 ? 64 : 1, copies, fine, kFine));
    const std::size_t w = c.shot.width, h = c.shot.height;
    out.assign(w * h * 4, 255);
    for (std::size_t y = 0; y < h; ++y)
      for (std::size_t x = 0; x < w; ++x)
        for (std::size_t k = 0; k < 3; ++k) {
          double sum = 0;
          for (std::size_t q = 0; q < kFine * kFine; ++q) sum += linear_of(fine[((y * kFine + q / kFine) * w * kFine + x * kFine + q % kFine) * 4 + k] / 255.);
          out[(y * w + x) * 4 + k] = float(255 * encoded(sum / (kFine * kFine)));
        }
  }
  struct Off { double mean = 0, worst = 0, share = 0; };
  /// `only`: of the pixels where two others are within `near` of each other, or of the rest.
  template <class P>
  static Off off(const P& a, const std::vector<float>& b, const std::vector<std::uint8_t>* only = nullptr, const std::vector<float>* its = nullptr, float near = 2, bool rest = false) {
    Off o;
    std::size_t n = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
      if (i % 4 == 3) continue;
      if (only) {
        bool apart = false;
        for (std::size_t k = i / 4 * 4; k < i / 4 * 4 + 3; ++k) apart = apart || std::abs(float((*only)[k]) - (*its)[k]) > near;
        if (apart != rest) continue;
      }
      const double d = double(a[i]) - b[i];
      o.mean += d * d, o.worst = std::max(o.worst, std::abs(d)), ++n;
    }
    o.mean = std::sqrt(o.mean / double(n)), o.share = double(n) / double(a.size() / 4 * 3);
    return o;
  }
  template <class P>
  static void keep(const std::string& name, const Shot& s, const P& p) {
    const char* const to = std::getenv("PLD_DUMP_DIR");
    if (!to) return;
    std::FILE* f = std::fopen((std::string(to) + "/" + name + ".ppm").c_str(), "wb");
    if (!f) return;
    std::fprintf(f, "P6 %u %u 255\n", s.width, s.height);
    for (std::size_t i = 0; i < p.size(); ++i)
      if (i % 4 != 3) std::fputc(int(std::lround(float(p[i]))), f);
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
  ASSERT_NO_FATAL_FAILURE(open(c));
  const bool still = !c.shot.moves;
  std::vector<std::uint8_t> bare, eight, one;
  std::vector<float> exact, exact_bare;
  ASSERT_NO_FATAL_FAILURE(draw(c, How::OneView, 8, true, one));
  ASSERT_NO_FATAL_FAILURE(draw(c, How::OneView, 8, false, bare));
  ASSERT_NO_FATAL_FAILURE(truth(c, true, exact));
  ASSERT_NO_FATAL_FAILURE(truth(c, false, exact_bare));
  ASSERT_NO_FATAL_FAILURE(draw(c, How::Steps, still ? 1 : 8, true, eight));
  const std::string name = c.name;
  keep(name + "-one", c.shot, one), keep(name + "-exact", c.shot, exact), keep(name + "-eight", c.shot, eight), keep(name + "-bare", c.shot, bare), keep(name + "-exact_bare", c.shot, exact_bare);
  const Off mine = off(one, exact), room = off(bare, exact_bare), today = off(eight, exact), changed = off(exact, exact_bare);
  // Where the view without copies is what it should be, all of the rest is theirs: the limit is the eight steps' own error in the same
  // case. Where it isn't, its faults have tests of their own (shutter_gpu_test.cpp), and copies add none to them.
  const Off own = off(one, exact, &bare, &exact_bare), its = off(eight, exact, &bare, &exact_bare);
  const Off faulty = off(one, exact, &bare, &exact_bare, 2, true), fault = off(bare, exact_bare, &bare, &exact_bare, 2, true);
  std::printf("%-22s one view %.2f, at most %.0f, and eight steps %.2f, at most %.0f; without copies %.2f; where the view is right, %.0f%%: %.2f of %.2f allowed, at most %.0f, and eight steps %.2f, at most %.0f; where it isn't %.2f, and %.2f without copies; the copies change %.1f\n",
              c.name, mine.mean, mine.worst, today.mean, today.worst, room.mean, 100 * own.share, own.mean, c.over * std::max(its.mean, 1.), own.worst, its.mean, its.worst, faulty.mean, fault.mean, changed.mean);
  EXPECT_GT(changed.mean, 5) << "the copies are hardly seen";
  EXPECT_LE(own.mean, c.over * std::max(its.mean, 1.)) << "where the view is right without copies; a code more or less isn't seen";
  EXPECT_LE(faulty.mean, 1.1 * std::max(fault.mean, off(eight, exact, &bare, &exact_bare, 2, true).mean)) << "where it is wrong without them";
}

// What a finish spreads of them begins where they are at each moment, though no view has them: its glow is the mean of its moments', each a frame
// of its own. And of what shines behind them it is as much less as they hide.
class CopiesThatGlow : public CopiesOverAShutter {
 protected:
  // What the finish adds, in light. As a frame has it; and of each of so many moments.
  void glow(const Case& c, How how, bool copies, std::vector<double>& out) {
    constexpr U kMoments = 32;
    const U n = how == How::OneView ? 1 : kMoments;
    out.assign(std::size_t(c.shot.width) * c.shot.height * 3, 0);
    for (U k = 0; k < n; ++k)
      for (const bool with : {true, false}) {
        Case at = c;
        if (how == How::Steps) at.shutter.from = at.shutter.to = (float(k) + .5f) / float(n);
        if (!with) at.glows = 1e6f;
        std::vector<std::uint8_t> p;
        ASSERT_NO_FATAL_FAILURE(draw(at, how, 1, copies, p));
        for (std::size_t i = 0, j = 0; i < p.size(); ++i)
          if (i % 4 != 3) out[j++] += (with ? 1 : -1) * linear_of(p[i] / 255.) / n;
      }
  }
};
TEST_P(CopiesThatGlow, AsTheMeanOfTheirMoments) {
  Case c = GetParam();
  ASSERT_NO_FATAL_FAILURE(open(c));
  std::vector<double> one, all, bare;
  ASSERT_NO_FATAL_FAILURE(glow(c, How::OneView, true, one));
  ASSERT_NO_FATAL_FAILURE(glow(c, How::Steps, true, all));
  ASSERT_NO_FATAL_FAILURE(glow(c, How::Steps, false, bare));
  double off = 0, sum = 0, its = 0, without = 0;
  for (std::size_t i = 0; i < all.size(); ++i) off += std::abs(one[i] - all[i]), sum += all[i], its += one[i], without += bare[i];
  std::printf("[glow] %s: %.3f of it is elsewhere, its sum %.1f for %.1f, and without copies %.1f\n", c.name, off / sum, its, sum, without);
  EXPECT_GT(std::abs(sum - without), .3 * std::max(sum, without)) << "the copies hardly change it";
  EXPECT_LT(off / sum, .2);
}

Shot still(Shot s = {}) { return s.moves = false, s; }
Shot lit(Shot s = {}) { return s.shown = false, s.light = true, s; }
Shot cards(Shot s = {}) { return s.opaque = true, s; }
// Opaque ones are looked at at 32 moments, a place of a pixel at eight of its own. As the places' moments are apart, a pixel's error is up to a third
// more than the eight steps' where a thing goes some ten pixels in the shutter, and half of it where it goes thirty.
INSTANTIATE_TEST_SUITE_P(Cards, CopiesOverAShutter,
                         ::testing::Values(Case{.name = "few", .shot = cards({.rows = 200}), .over = 1.2}, Case{.name = "dense", .shot = cards({.rows = 2000, .large = .25}), .over = 1.2}, Case{.name = "large", .shot = cards({.rows = 60, .large = 1}), .over = 1.2},
                                           // Of lamps' light, polished a little, turning by one radian and by three.
                                           Case{.name = "confetti", .shot = cards({.rows = 2000, .large = .1, .spin = 1, .shown = false, .light = true, .matte = true}), .largest = 4000, .over = 1.2}, Case{.name = "flutter", .shot = cards({.rows = 2000, .large = .1, .spin = 3, .shown = false, .light = true, .matte = true}), .largest = 4000, .over = 1.3},
                                           Case{.name = "wall", .shot = cards({.rows = 2000, .large = .1, .shift = .3, .from = 8, .wall = true}), .shutter = {.way = 0}, .over = 1.2}, Case{.name = "wall_slow", .shot = cards({.rows = 2000, .large = .1, .shift = .02, .from = 8, .wall = true}), .shutter = {.way = 0}, .over = 1.2},
                                           Case{.name = "leaping", .shot = cards({.rows = 300, .large = .2, .leap = 1.5}), .over = 1.5},
                                           Case{.name = "small", .shot = cards({.rows = 4000, .large = .03}), .over = 1.2}, Case{.name = "cards_glass", .shot = cards({.rows = 400}), .shutter = {.glass = true}, .over = 1.2},
                                           // A card's edge hides what lets light through behind it by whole halves of a slice, and not by the share of the pixel that it covers.
                                           Case{.name = "mixed", .shot = {.rows = 1500, .large = .1, .light = true, .mixed = true, .matte = true}, .largest = 4000, .over = 1.45}, Case{.name = "mixed_glass", .shot = {.rows = 1500, .large = .1, .light = true, .mixed = true, .matte = true}, .shutter = {.glass = true}, .largest = 4000, .over = 1.45},
                                           // The confetti in light that surfaces send on.
                                           Case{.name = "cards_sent", .shot = cards({.rows = 2000, .large = .1, .spin = 1, .shown = false, .light = true, .matte = true}), .largest = 4000, .over = 1.2, .sends = true}),
                         [](const auto& p) { return std::string(p.param.name); });
INSTANTIATE_TEST_SUITE_P(Copies, CopiesThatGlow,
                         ::testing::Values(Case{.name = "sparks", .shot = lit({.rows = 60, .large = .12, .gives = 30}), .glows = 1}, Case{.name = "sparks_glass", .shot = lit({.rows = 60, .large = .12, .gives = 30}), .shutter = {.glass = true}, .glows = 1},
                                           Case{.name = "bright_cards", .shot = cards({.rows = 100, .large = .12, .shown = false, .light = true, .gives = 30}), .largest = 4000, .glows = 1},
                                           Case{.name = "before_a_lamp", .shot = {.rows = 1500, .large = .4}, .shutter = {.way = 0}, .gate = 1, .glows = 1, .lamp = 30}),
                         [](const auto& p) { return std::string(p.param.name); });
INSTANTIATE_TEST_SUITE_P(Rooms, CopiesOverAShutter,
                         ::testing::Values(Case{"still", still(), {.way = 0}}, Case{"still_light", still(lit({.opacity = .7})), {.way = 0}}, Case{"still_glass", still(), {.way = 0, .glass = true}},
                                           Case{"moving", {}, {}}, Case{"over_things_at_rest", {}, {.way = 0}}, Case{"glass", {}, {.glass = true}}, Case{"cards", {}, {.cards = true}}, Case{.name = "gate", .shot = {.large = .5}, .shutter = {.way = 0}, .gate = 2.5}, Case{.name = "clear_gate", .shot = {.large = .5}, .shutter = {.way = 0}, .gate = 2.5, .clear = true},
                                           Case{.name = "overlays", .shutter = {.moving_overlay = true}}, Case{.name = "overlays_glass", .shutter = {.moving_overlay = true, .glass = true}}, Case{"light", lit({.opacity = .7, .gives = 5}), {}}, Case{"lamps", lit({.rows = 1500, .large = .1, .matte = true}), {}},
                                           Case{"light_glass", lit({.gives = 5}), {.glass = true}}, Case{"both", {.rows = 80, .light = true}, {.glass = true}}, Case{"camera", {.shift = .1}, {.pan = true}}, Case{.name = "leaping_leaves", .shot = {.rows = 150, .large = .25, .leap = 1.5}, .over = 3},
                                           // From their fronts alone, in a space that a mirror has turned over; without a sheen; and with a picture of its own for what they give off.
                                           Case{"one_sided", {.one_sided = true, .turned = true}, {}}, Case{"matt", lit({.rows = 1500, .large = .1, .matte = true, .specular = 0}), {}}, Case{"other_glow", lit({.gives = 3, .other = true}), {}}, Case{.name = "sent", .shot = lit({.rows = 1500, .large = .1, .matte = true}), .sends = true},
                                           Case{"floor_still", still({.rows = 400, .large = .3, .floor = 1.2}), {.way = 0}}, Case{.name = "floor", .shot = {.rows = 400, .large = .3, .shift = .2, .spin = .5, .floor = 1.2}, .shutter = {.way = 0}, .over = 1.05},
                                           Case{.name = "coarse", .shot = {.rows = 40, .picture = puff(), .large = 3, .shift = .15, .spin = .1, .lean = .05}, .shutter = {.glass = true}},
                                           Case{.name = "coarse_as_sharp", .shot = {.rows = 40, .picture = puff(), .large = 3, .shift = .15, .spin = .1, .lean = .05}, .shutter = {.glass = true}, .sharp = true},
                                           Case{.name = "coarse_facing", .shot = {.rows = 40, .picture = puff(), .large = 3, .shift = .15, .spin = 0, .lean = 0}, .shutter = {.glass = true}},
                                           Case{.name = "coarse_facing_as_sharp", .shot = {.rows = 40, .picture = puff(), .large = 3, .shift = .15, .spin = 0, .lean = 0}, .shutter = {.glass = true}, .sharp = true},
                                           Case{.name = "coarse_facing_still", .shot = {.rows = 40, .moves = false, .picture = puff(), .large = 3, .spin = 0, .lean = 0}, .shutter = {.way = 0}, .sharp = true}),
                         [](const auto& p) { return std::string(p.param.name); });

}  // namespace
}  // namespace palladion::render::view3d::raster_test
