// The finish over 3D on a GPU: where the glow of a frame that moves lies, against the mean of finished frames of single
// moments, and what an exposure near 1 does to the light.
#include <array>
#include <cmath>

#include "palladion/gpu/testkit.h"
#include "palladion/render/loop/finish.h"
#include "palladion/render/view3d/glow.h"
#include "palladion/scene/moments.h"
#include "raster_frames.h"

namespace palladion::render::view3d::raster_test {
namespace {
namespace tk = gpu::testkit;
constexpr U kWidth = 640, kHeight = 360, kMoments = 32;

// A box from its middle and half its sides, which goes by `way` during the shutter. Display-referred, or black with `emits`.
struct Box {
  scene::Vec3 at, half, way{};
  scene::Vec4 colour{0, 0, 0, 1};
  float emits = 0, slope = 0;
};
// Something in the air: haze, or a halo so wide, which goes by `way`.
struct Mist {
  scene::Density::Kind kind;
  scene::Vec3 colour;
  float amount, size = 1;
  scene::Vec3 at{}, way{};
};
struct Shot {
  std::vector<Box> boxes;
  bool overlay = false;
  std::vector<Box> cards{};  // rectangles, which are read as pictures
  std::vector<Mist> air{};
};

// `times`: of the shutter.
std::shared_ptr<const scene::FrameDescription> frame(const Meshes& meshes, const Shot& shot, const std::vector<float>& times) {
  scene::DescriptionBuilder b;
  scene::View v;
  v.background = {0, 0, 0};
  v.frame_size = {8.f * float(kWidth) / float(kHeight), 8.f};
  v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -9, 1}, schema::Projection::Perspective, .9f, 0, .1f, 100.f});
  b.view(v);
  for (const Box& box : shot.boxes) {
    scene::Draw3 d;
    d.mesh = meshes.cube;
    for (const float t : times)
      d.model.push_back(scene::Mat4{box.half[0], 0, 0, 0, 0, box.half[1], 0, 0, 0, 0, box.half[2], 0, box.at[0] + box.way[0] * t, box.at[1] + box.way[1] * t, box.at[2] + box.way[2] * t, 1});
    if (box.way == scene::Vec3{}) d.model.resize(1);
    d.domain = box.emits ? schema::RadiometricDomain::SceneReferred : schema::RadiometricDomain::DisplayReferred;
    d.material = {box.colour, 0, 1, {box.emits, box.emits, box.emits}};
    d.translucent = box.colour[3] < 1;
    b.draw3(d);
  }
  for (const Box& c : shot.cards) {
    const float x = c.half[0], y = c.half[1];
    scene::Draw2 d;
    d.geometry = scene::GeometryRef::generated(scene::make_path32(std::vector<std::uint8_t>{0, 1, 1, 1, 4}, std::vector<scene::Vec2>{{-x, -y}, {x, -y}, {x, y}, {-x, y}}));
    d.transform = {1, 0, 0, 1, 0, 0};
    d.color = c.colour, d.opacity = 1;
    std::vector<scene::Mat4> plane;
    for (const float t : times) plane.push_back({1, 0, c.slope, 0, 0, 1, 0, 0, 0, 0, 1, 0, c.at[0] + c.way[0] * t, c.at[1] + c.way[1] * t, c.at[2] + c.way[2] * t, 1});
    if (c.way == scene::Vec3{}) plane.resize(1);
    b.card(std::move(plane), schema::RadiometricDomain::DisplayReferred, {d}, 0, true);
  }
  for (const Mist& m : shot.air) {
    scene::Density d;
    d.kind = m.kind, d.covers = m.kind == scene::Density::Kind::Haze, d.domain = schema::RadiometricDomain::SceneReferred, d.color = m.colour, d.amount = m.amount;
    if (m.kind == scene::Density::Kind::Halo) d.shape = {.1f, 0};
    for (const float t : times) {
      scene::Pose p;
      p.turn = {m.size, 0, 0, 0, 0, m.size, 0, 0, 0, 0, m.size, 0, 0, 0, 0, 1};
      for (std::size_t k = 0; k < 3; ++k) p.at[k] = double(m.at[k]) + m.way[k] * t;
      d.pose.push_back(p);
    }
    if (m.way == scene::Vec3{}) d.pose.resize(1);
    b.density(d);
  }
  if (shot.overlay) b.overlay_step({scene::Draw2{}});
  return b.finish();
}

struct Drawer {
  gpu::Device& d;
  std::shared_ptr<const RegistrySnapshot> reg;
  std::shared_ptr<const Pipelines> pl;
  Meshes meshes;
  TestStore store;
  bool one;  // what moves is drawn from one view in the middle of the shutter, and not from two
  explicit Drawer(gpu::Device& device, bool one_view = false, bool air = false) : d(device), store(device), one(one_view) {
    Registry r(*registry(false, true, false, {.middle = one}, false, {}, false, air));
    loop::register_finish(r, [](FusedForm&) { return false; });
    register_glow_light(r);
    std::string why;
    reg = r.freeze(&why);
    EXPECT_TRUE(reg) << why;
    pl = Pipelines::begin(*reg, d, nullptr, &why, 0);
    EXPECT_TRUE(pl) << why;
  }
  // The picture in light, three numbers a pixel.
  std::vector<double> operator()(const Shot& shot, const std::vector<float>& times, const loop::Finish& f) {
    const bool two = times.size() > 1;
    auto desc = frame(meshes, shot, times);
    if (one && two) desc = scene::with_middle(*desc);
    Ask ask{.width = kWidth, .height = kHeight, .steps = U(times.size()), .two_views = two, .wide = two, .lit = true, .cards = shot.cards.empty() ? Ask::Cards::Paths : Ask::Cards::Pictures};
    ask.finish = [&](GraphBuilder& b, NodeRef light, const auto&, const std::optional<Seen>& seen, auto) {
      std::optional<NodeRef> source;
      if (f.spreads() || f.veils()) {
        EXPECT_TRUE(seen);
        source = add_glow_light(b, *seen, f, schema::Look::Film);
      }
      // Without a look: a look is made of the light once it is summed, so only the light is the mean of its moments.
      return loop::add_finish(b, light, source, {}, f, {});
    };
    // The composite sees the light by the exposure that the description states.
    auto with = std::make_shared<scene::FrameDescription>(*desc);
    auto stated = std::make_shared<scene::Finish>();
    stated->exposure = f.exposure;
    with->finish = std::move(stated);
    std::vector<std::uint8_t> out;
    Frame made;
    [&] {
      ASSERT_NO_FATAL_FAILURE(instantiate_frame(d, reg, pl, with, meshes, store, ask, made));
      ASSERT_NO_FATAL_FAILURE(run(d, nullptr, made, out));
    }();
    EXPECT_EQ(out.size(), std::size_t(kWidth) * kHeight * 4);
    out.resize(std::size_t(kWidth) * kHeight * 4);
    std::vector<double> light;
    light.reserve(out.size() / 4 * 3);
    for (std::size_t i = 0; i < out.size(); ++i)
      if (i % 4 != 3) light.push_back(out[i] <= 10 ? out[i] / 255. / 12.92 : std::pow((out[i] / 255. + .055) / 1.055, 2.4));
    return light;
  }
  std::vector<double> blurred(const Shot& shot, const loop::Finish& f) {
    std::vector<float> times;
    for (int k = 0, n = one ? 2 : 8; k < n; ++k) times.push_back((float(k) + .5f) / float(n));
    return (*this)(shot, times, f);
  }
  std::vector<double> moments(const Shot& shot, const loop::Finish& f, U count) {
    std::vector<double> sum(std::size_t(kWidth) * kHeight * 3);
    for (U k = 0; k < count; ++k) {
      const auto one = (*this)(shot, {(float(k) + .5f) / float(count)}, f);
      for (std::size_t i = 0; i < sum.size(); ++i) sum[i] += one[i] / count;
    }
    return sum;
  }
};
double code(double v) { return 255 * (v <= .0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - .055); }

// How far two pictures are apart, in codes.
struct Apart {
  double rms = 0, most = 0;
};
Apart apart(const std::vector<double>& a, const std::vector<double>& b) {
  Apart out;
  for (std::size_t i = 0; i < a.size(); ++i) {
    const double by = std::fabs(code(a[i]) - code(b[i]));
    out.rms += by * by, out.most = std::max(out.most, by);
  }
  out.rms = std::sqrt(out.rms / double(a.size()));
  return out;
}

constexpr scene::Vec4 kBlack{0, 0, 0, 1};

// Light goes with what it is of: what a finish spreads in a frame that moves is the mean of its moments'.
void as_its_moments(Drawer& draw, const loop::Finish& f, std::initializer_list<std::pair<const char*, Shot>> shots, U moments = kMoments, double most = .1) {
  for (const auto& [name, shot] : shots) {
    SCOPED_TRACE(name);
    // Where nothing but glow is, so that how well the frame itself is blurred is no matter here, nor what the finish takes
    // from a streak, which is less than from a lamp.
    const auto with = draw.blurred(shot, f), bare = draw.blurred(shot, {}), all = draw.moments(shot, f, moments), bares = draw.moments(shot, {}, moments);
    double off = 0, glow = 0;
    std::array<double, 2> sum{};
    for (std::size_t i = 0; i < with.size(); ++i)
      if (bare[i] == 0 && bares[i] == 0) off += std::fabs(with[i] - all[i]), glow += all[i], sum[0] += with[i], sum[1] += all[i];
      // Light in the air is everywhere: there the glow is by how much the frame is another than without it, where that is right and far from white.
      else if (!shot.air.empty() && std::max(bare[i], bares[i]) < .3 && std::fabs(code(bare[i]) - code(bares[i])) < 2)
        off += std::fabs(with[i] - bare[i] - (all[i] - bares[i])), glow += std::fabs(all[i] - bares[i]), sum[0] += with[i] - bare[i], sum[1] += all[i] - bares[i];
    const Apart by = apart(with, all), blur = apart(bare, bares);
    std::printf("[glow] %s: %.3f of the glow is elsewhere, its sum %.1f for %.1f; the frame rms %.3f codes and at most %.1f, without it %.3f and %.1f\n", name, off / glow, sum[0], sum[1],
                by.rms, by.most, blur.rms, blur.most);
    EXPECT_GT(glow, 20);
    EXPECT_LT(off / glow, most);
  }
}

// A lamp that crosses the frame before a wall and behind a post; one that comes in late in the shutter, from farther than a view's
// own half needs; a wide one that goes away; what the overlay gives, which stands still over a wall that moves; a pane that stands
// still and glows before one; and one that moves behind a still pane.
class GlowGpu : public ::testing::TestWithParam<bool> {};
INSTANTIATE_TEST_SUITE_P(Views, GlowGpu, ::testing::Bool(), [](const auto& i) { return i.param ? "One" : "Two"; });
TEST_P(GlowGpu, OfWhatMovesIsTheMeanOfItsMoments) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  Drawer draw(*dev, GetParam());
  loop::Finish bloom;
  bloom.bloom = 1, bloom.bloom_from = .1f;
  const Box wall{{-2, 0, -1}, {9, 5, .1f}, {4, 0, 0}, kBlack};
  as_its_moments(draw, bloom, {
      {"a lamp crosses behind a post", {{{{-3.4f, .5f, 0}, {.4f, .4f, .15f}, {4, 0, 0}, kBlack, 4}, {{-1, 0, 1}, {.3f, 3, .1f}, {}, kBlack}}}},
      {"it comes in late", {{{{-9.4f, .5f, 0}, {.25f, .4f, .15f}, {3.4f, 0, 0}, kBlack, 4}}}},
      {"it goes away", {{{{0, 0, 0}, {1.6f, 1.6f, .1f}, {0, 0, -5}, kBlack, 4}}}},
      {"an overlay over a wall that moves", {{wall}, true}},
      {"a pane that glows before a wall that moves", {{wall, {{1, .5f, 1}, {.8f, .5f, .05f}, {}, {.02f, .02f, .02f, .98f}, 4}}}},
      {"a lamp behind a pane", {{{{-1.5f, .5f, 0}, {.4f, .4f, .15f}, {3, 0, 0}, kBlack, 4}, {{0, .5f, 1}, {3, .8f, .05f}, {}, {.02f, .02f, .02f, .3f}}}}},
  }, kMoments, GetParam() ? .6 : .1);  // one view has nothing of a lamp that is hidden in the middle of the shutter (.58), nor how large one was before it went away (.16)
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Cards that are read as pictures are in no view of a frame that moves: one hides a lamp in its turn, whether that moves or not,
// one lets a part of it through, and one glows itself, as what is drawn does: from white on.
TEST(GlowGpu, CardsHideWhatGlowsInTheirTurn) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  Drawer draw(*dev);
  loop::Finish bloom;
  bloom.bloom = 1, bloom.bloom_from = .1f;
  as_its_moments(draw, bloom, {
      {"a card passes before a lamp that stands", {{{{0, .5f, 0}, {.5f, .5f, .1f}, {}, kBlack, 4}}, false, {{{-2.5f, .5f, 1}, {1, 1.5f, 0}, {4, 0, 0}, kBlack}}}},
      {"a lamp crosses behind a card that is seen through, and before another", {{{{-2.5f, .5f, 0}, {.4f, .4f, .15f}, {4, 0, 0}, kBlack, 4}}, false, {{{0, .5f, 1}, {.8f, 1.5f, 0}, {}, {0, 0, 0, .5f}}, {{1, .5f, -1}, {3, 2, 0}, {.5f, 0, 0}, kBlack}}}},
  });
  bloom.exposure = 4;
  as_its_moments(draw, bloom, {
      {"a card that glows, partly behind a post", {{{{-1, 0, 1}, {.3f, 3, .1f}, {}, kBlack}}, false, {{{-2, .5f, 0}, {.8f, .5f, 0}, {3, 0, 0}, {1, .9f, .7f, 1}}}}},
  });
  loop::Finish veil;
  veil.glare = .02f;
  as_its_moments(draw, veil, {
      {"a card passes before an arc", {{{{0, .5f, 0}, {.3f, .3f, .1f}, {}, kBlack, 900}}, false, {{{-2.5f, .5f, 1}, {1, 1.5f, 0}, {4, 0, 0}, kBlack}}}},
  }, 16, .15);
  veil.glare = .1f, veil.bloom = 1, veil.bloom_from = 80, veil.exposure = 40;  // less than that is lost in the picture's steps of a code
  as_its_moments(draw, veil, {
      {"a card whose veil begins before its bloom", {{{{-1, 0, 1}, {.3f, 3, .1f}, {}, kBlack}}, false, {{{-2, .5f, 0}, {.8f, .5f, 0}, {3, 0, 0}, {1, .9f, .7f, 1}}}}},
  }, 16, .15);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The views of a frame that moves have the light as it leaves things: the air dims what glows of it, and glows itself.
TEST_P(GlowGpu, TheAirDimsWhatGlowsAndGlowsItself) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  Drawer draw(*dev, GetParam(), true);
  loop::Finish bloom;
  bloom.bloom = 1, bloom.bloom_from = .1f;
  using Kind = scene::Density::Kind;
  const Box lamp{{-3.4f, .5f, 0}, {.4f, .4f, .15f}, {4, 0, 0}, kBlack, 4}, post{{-1, 0, 1}, {.3f, 3, .1f}, {}, kBlack}, wall{{-2, 0, -1}, {9, 5, .1f}, {4, 0, 0}, kBlack};
  as_its_moments(draw, bloom, {
      {"a lamp crosses behind a post in dark smoke", {{lamp, post}, false, {}, {{Kind::Haze, {0, 0, 0}, .12f}}}},
      {"it crosses in bright haze", {{lamp, post, wall}, false, {}, {{Kind::Haze, {.3f, .28f, .25f}, .08f}}}},
      {"a halo goes by behind a post", {{post, wall}, false, {}, {{Kind::Halo, {1, .8f, .6f}, .5f, 1.5f, {-1.5f, .5f, 0}, {.2f, 0, 0}}}}},
      {"it crosses far from a small light in the air", {{lamp}, false, {}, {{Kind::Halo, {1, .8f, .6f}, .3f, .4f, {4, -2, 0}}}}},
      {"it crosses behind a pane, in haze", {{lamp, {{0, .5f, 1}, {3, .8f, .05f}, {}, {.02f, .02f, .02f, .3f}}}, false, {}, {{Kind::Haze, {.1f, .1f, .1f}, .08f}}}},
  }, kMoments, GetParam() ? .75 : .15);  // one view has nothing of a lamp that is hidden in the middle of the shutter, as without air, and the smoke takes from the rest (.72)
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A bright stripe travels one pixel a moment. Moving its way along by a pixel must not switch its glow off.
TEST(GlowGpu, AThinStripeGlowsAtEveryPhase) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  Drawer draw(*dev);
  loop::Finish bloom;
  bloom.bloom = 1, bloom.bloom_from = .1f, bloom.exposure = 4;
  const float px = 18 * std::tan(.45f) / kHeight;
  for (U axis : {0u, 1u}) {
    std::array<double, 4> sum{};
    for (U phase = 0; phase < 4; ++phase) {
      Box stripe{{0, 0, 0}, {}, {}, {1, 1, 1, 1}};
      const float along = axis ? -px : px;
      stripe.at[axis] = (float(phase) - 7.5f) * along;
      stripe.half[axis] = .5f * px, stripe.half[1 - axis] = 80 * px;
      stripe.way[axis] = 16 * along;
      const auto with = draw.blurred({{}, false, {stripe}}, bloom);
      for (U y = 0; y < kHeight; ++y)
        for (U x = 0; x < kWidth; ++x)
          if (std::abs(int(axis ? y : x) - int(axis ? kHeight : kWidth) / 2 - int(phase)) > 12)
            sum[phase] += with[3 * (y * kWidth + x)];  // light outside its way
    }
    std::printf("[glow] stripe along %u: %.3f %.3f %.3f %.3f\n", axis, sum[0], sum[1], sum[2], sum[3]);
    EXPECT_GT(std::ranges::min(sum), .85 * std::ranges::max(sum)) << axis;
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(GlowGpu, ALeaningCardTravelsWithTheLampItHides) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  Drawer draw(*dev);
  loop::Finish bloom;
  bloom.bloom = 1, bloom.bloom_from = .1f;
  const Shot shot{{{{-2, 0, 0}, {.2f, .2f, .05f}, {4, 0, 0}, kBlack, 4}}, false, {{{-2, 0, .6f}, {1.4f, 1, 0}, {4, 0, 0}, kBlack, 0, -.8f}}};
  const auto bare = draw.blurred(shot, {});
  EXPECT_EQ(*std::ranges::max_element(bare), 0.);
  EXPECT_EQ(apart(draw.blurred(shot, bloom), bare).most, 0.);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A veil starts from light that is hundreds of times brighter, which is summed apart.
TEST_P(GlowGpu, AVeilOfWhatMovesIsTheMeanOfItsMoments) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  Drawer draw(*dev, GetParam());
  loop::Finish f;
  f.glare = .02f;
  as_its_moments(draw, f, {
      {"an arc crosses behind a post and a pane", {{{{-3.4f, .5f, 0}, {.2f, .2f, .1f}, {4, 0, 0}, kBlack, 900}, {{-1, 0, 1}, {.3f, 3, .1f}, {}, kBlack}, {{.6f, .5f, 1}, {.7f, .8f, .05f}, {}, {.02f, .02f, .02f, .1f}}}}},
  }, 16, .15);  // they lie 10 px apart, and a veil is steepest beside its light
  EXPECT_TRUE(tk::noErrors(*dev));
}

// An exposure that a half cannot tell from 1 is none, in a frame of one step and in one that moves.
TEST_P(GlowGpu, AnExposureNextToOneChangesNoLight) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  Drawer draw(*dev, GetParam());
  const Shot shot{{{{-1.5f, .5f, 0}, {1, 1, 1}, {1, 0, 0}, kBlack, .7f}}};
  loop::Finish next;
  next.exposure = 1.0002f;
  for (const bool moves : {false, true}) {
    const auto of = [&](const loop::Finish& f) { return moves ? draw.blurred(shot, f) : draw(shot, {.5f}, f); };
    const auto light = of({});
    EXPECT_GT(*std::ranges::max_element(light), .1);
    EXPECT_LE(apart(of(next), light).most, 1.01) << moves;
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::view3d::raster_test
