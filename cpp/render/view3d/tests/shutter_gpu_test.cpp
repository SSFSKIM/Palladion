// engine.shutter's pictures on a GPU.
#include <algorithm>
#include <array>
#include <cstdlib>
#include <format>
#include <fstream>

#include "palladion/gpu/testkit.h"
#include "palladion/reference/closedform_kit.h"
#include "palladion/scene/moments.h"
#include "shutter_frames.h"

namespace palladion::render::view3d::raster_test {
namespace {
namespace tk = gpu::testkit;
namespace cf = reference::closedform;
constexpr U kWidth = 640, kHeight = 360;

struct Drawer {
  gpu::Device& d;
  std::shared_ptr<const RegistrySnapshot> reg;
  std::shared_ptr<const Pipelines> pl;
  const Meshes& meshes;
  TestStore store;
  Drawer(gpu::Device& device, const Meshes& m, ShutterOptions with = {}, bool tiled = false)
      : d(device), reg(registry(false, true, tiled, (with.middle = true, with))), meshes(m), store(device) {
    std::string why;
    pl = Pipelines::begin(*reg, d, nullptr, &why, 0);
    EXPECT_TRUE(pl) << why;
  }
  bool wide = false;  // two views by engine.shutter.lookup, and those of a step by engine.lit3d, which shades as theirs do
  schema::MovingPlaces places = schema::MovingPlaces::resting;
  bool two_moments = false;  // a frame of eight steps that is drawn from two views is described at two, and its overlays at eight
  bool middle = false;       // and with a step in the middle, for one view there
  bool behind = false;       // which has the surfaces behind its nearest ones too, where other nodes draw it
  U width = kWidth, height = kHeight, drawn = 0;
  std::vector<std::uint8_t> operator()(Shutter s, bool two_views = false) {
    std::vector<std::uint8_t> out;
    Frame f;
    Ask ask{.width = width, .height = height, .steps = s.only < 0 ? s.steps : 1, .two_views = two_views, .wide = wide, .lit = wide, .places = places};
    if (s.deep || s.glass || s.edges || s.beside || s.pane || s.shapes || s.covered_shape)  // more than a cold view's pools take
      ask.pools = {{"nodes", A(width) * height * 16}, {"tail32", 60'000}, {"tail128", 60'000}, {"tail512", 20'000}, {"lists", A(width) * height}};
    if (two_views && two_moments && s.steps == 8) {
      Shutter two = s;
      two.steps = 2, two.overlays = 8;
      if (!scene::comes_or_goes(*shutter_frame(meshes, two, width, height)->scene3)) s = two;  // as render/source describes it
    }
    const bool one = two_views && middle && s.steps == 2 && !(s.dims && s.way == 0);
    if (one && wide && behind) ask.behind = 0.f;
    [&] {
      auto described = shutter_frame(meshes, s, width, height);
      if (one) described = scene::with_middle(*described);
      ASSERT_NO_FATAL_FAILURE(instantiate_frame(d, reg, pl, described, meshes, store, ask, f));
      if (wide) {
        ASSERT_EQ(f.ran().contains(std::string("shutter.given.middle") + (one ? "" : ".two") + (s.shapes || s.covered_shape ? "" : ".rigid")), two_views && !(s.dims && s.way == 0));
      } else {
        const std::string member = one ? "shutter.middle" : "shutter.middle.two";
        ASSERT_EQ(f.ran().contains(s.glass || s.edges || s.beside || s.pane || s.cards || s.shapes || s.covered_shape || s.deep ? member : member + ".opaque"), two_views && !(s.dims && s.way == 0));
      }
      ASSERT_NO_FATAL_FAILURE(run(d, nullptr, f, out));
    }();
    EXPECT_EQ(out.size(), std::size_t(width) * height * 4);
    out.resize(std::size_t(width) * height * 4);
    if (const char* to = std::getenv("PLD_SHUTTER_OUT")) {  // each picture that a test draws, to look at: rgba, in their order
      std::string test = ::testing::UnitTest::GetInstance()->current_test_info()->name();
      std::ranges::replace(test, '/', '.');
      std::ofstream(std::format("{}/{}.{}.{}x{}.rgba", to, test, drawn++, width, height), std::ios::binary).write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size()));
    }
    return out;
  }
  std::vector<std::uint8_t> of(const std::shared_ptr<const scene::FrameDescription>& frame, U steps, bool two_views, const char* transform) {
    std::vector<std::uint8_t> out;
    Frame f;
    const Ask ask{.width = kWidth, .height = kHeight, .steps = steps, .two_views = two_views, .wide = wide, .lit = wide, .transform = transform, .places = places};
    [&] {
      ASSERT_NO_FATAL_FAILURE(instantiate_frame(d, reg, pl, frame, meshes, store, ask, f));
      ASSERT_NO_FATAL_FAILURE(run(d, nullptr, f, out));
    }();
    out.resize(std::size_t(kWidth) * kHeight * 4);
    return out;
  }
};
double rms(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
  double sum = 0;
  for (std::size_t i = 0; i < a.size(); ++i) sum += (double(a[i]) - b[i]) * (double(a[i]) - b[i]);
  return std::sqrt(sum / double(a.size()));
}

// Each by engine.shutter from a frame described at eight steps and at two, from one view in the middle, and by engine.shutter.lookup over views that
// other nodes draw and light; there of the one view also with what lies behind its nearest surfaces.
enum class Views { Own, OfTwoMoments, Middle, Given, GivenMiddle, GivenBehind };
class ShutterGpu : public ::testing::TestWithParam<Views> {
 protected:
  static bool one() { return GetParam() == Views::Middle || GetParam() == Views::GivenMiddle || behind(); }
  static bool behind() { return GetParam() == Views::GivenBehind; }
  void SetUp() override {
    const std::string test = ::testing::UnitTest::GetInstance()->current_test_info()->name();
    if (behind() && !test.starts_with("WhatBothViewsHide")) GTEST_SKIP() << "no film asks for the layer behind one view's: only that it is found there is held";
    // package.cpp's `by_itself`
    if (GetParam() == Views::Middle && (test.starts_with("TheEdgeOfASolidThingBeforeGlass") || test.starts_with("AThinThingBeforeAPane")))
      GTEST_SKIP() << "a film's frame with something transparent has its one view by itself (GivenMiddle)";
  }
  static void set(Drawer& d) { d.behind = behind(), d.wide = GetParam() == Views::Given || GetParam() == Views::GivenMiddle || behind(), d.two_moments = GetParam() == Views::OfTwoMoments || one(), d.middle = one(); }
};
std::string name_of(const ::testing::TestParamInfo<Views>& p) { return std::array{"Own", "OfTwoMoments", "Middle", "Given", "GivenMiddle", "GivenBehind"}[std::size_t(p.param)]; }
INSTANTIATE_TEST_SUITE_P(Views, ShutterGpu, ::testing::Values(Views::Own, Views::OfTwoMoments, Views::Middle, Views::Given, Views::GivenMiddle, Views::GivenBehind), name_of);

TEST_P(ShutterGpu, WhatStandsStillIsAsInAFrameOfOneStep) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer plain(*dev, meshes), tiled(*dev, meshes, {}, true);
  set(plain), set(tiled);
  for (const auto& [overlay, display, valued] : {std::array{false, false, false}, {false, true, false}, {true, false, false}, {true, true, false},
                                                 {false, false, true}, {false, true, true}, {true, false, true}, {true, true, true}}) {
    SCOPED_TRACE(::testing::Message() << "overlay " << overlay << " display " << display << " valued " << valued);
    Drawer& draw = display ? tiled : plain;
    const auto two = draw({.display = display, .overlay = overlay, .valued = valued}, true);
    const auto held = draw({.only = 2, .display = display, .overlay = overlay, .valued = valued});
    // Left of the crossing cube and its reach: a third of the frame. To a code: the views' fragments shade, the held
    // frame's kernel does (shade.slang), and a colour by value is interpolated in a larger target than the frame.
    std::size_t differ = 0;
    std::set<std::uint8_t> values;
    for (U y = 0; y < kHeight; ++y)
      for (U x = 0; x < kWidth / 3 * 4; ++x) {
        const std::size_t i = (std::size_t(y) * kWidth) * 4 + x;
        differ += std::abs(int(two[i]) - held[i]) > 1;
        values.insert(two[i]);
      }
    // The views' textures are larger than the frame, and there a corner may be put a rounding of its place away: a pixel
    // or two may have a sample more or less of a surface.
    EXPECT_LE(differ, 2 * 3u);
    EXPECT_GT(values.size(), 16u);
  }
  // Transparent surfaces and cards over them, whose light is rounded once less: a code here or there.
  for (bool overlay : {false, true})
    for (const Shutter& s : {Shutter{.glass = true}, {.display = true, .glass = true}, {.glass = true, .display_glass = true}, {.cards = true}, {.glass = true, .cards = true}, {.cards = true, .wall = true}, {.shapes = true}}) {
      SCOPED_TRACE(::testing::Message() << "overlay " << overlay << " display " << s.display << " glass " << s.glass << s.display_glass << " cards " << s.cards << s.wall << " shapes " << s.shapes);
      Shutter moving = s, one = s;
      moving.overlay = one.overlay = overlay;
      one.only = 2;
      const auto two = plain(moving, true), held = plain(one);
      std::size_t differ = 0;
      int most = 0;
      for (U y = 0; y < kHeight; ++y)
        for (U x = 0; x < kWidth / 3 * 4; ++x) {
          const std::size_t i = (std::size_t(y) * kWidth) * 4 + x;
          const int by = std::abs(int(two[i]) - held[i]);
          differ += by > 1, most = std::max(most, by);
        }
      std::printf("[shutter] still glass: %zu values differ by more than one code, at most by %d\n", differ, most);
      EXPECT_LE(differ, 2 * 3u);
    }
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(ShutterGpuOwn, AStillSceneUnderALightThatDimsIsOneViewUnderItsMean) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  for (const Shutter& s : {Shutter{.way = 0, .dims = true}, {.way = 0, .display = true, .overlay = true, .dims = true}, {.way = 0, .glass = true, .dims = true}}) {
    SCOPED_TRACE(::testing::Message() << "display " << s.display << " glass " << s.glass);
    const auto one = draw(s, true), eight = draw(s);
    Shutter held = s;
    held.dims = false;
    std::size_t differ = 0;
    int most = 0;
    for (std::size_t i = 0; i < one.size(); ++i) {
      const int by = std::abs(int(one[i]) - eight[i]);
      differ += by > 0, most = std::max(most, by);
    }
    std::printf("[shutter] dimming light: %zu of %zu values differ, at most by %d\n", differ, one.size(), most);
    EXPECT_LE(most, 1);  // the steps' radiances are each rounded once
    EXPECT_GT(rms(one, draw(held)), 5.);  // the light shows
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// How far two views may be from a long exposure where eight steps are at 1. Eight steps have eight times the samples of an
// edge, which counts where little moves; and a formula's corners go straight between the instants that it is known at.
// From one view everything goes twice as far, with the four samples that an edge has in it where two views have eight.
double allowed(const Shutter& s, bool one = false) {
  // From one view a bright gleam that runs over a surface as the camera turns stands still on it.
  if (one) return s.shapes ? s.glass ? 2.4 : 1.8 : s.close || (s.pan && s.moving_overlay) ? 1.6 : 1.4;
  return s.shapes ? 1.7 : s.ortho ? 1.3 : 1;
}

TEST_P(ShutterGpu, WhatMovesIsAboutAsNearALongExposureAsEightSteps) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  set(draw);
  for (const Shutter& s : {Shutter{}, {.display = true}, {.way = 2}, {.pan = true}, {.overlay = true}, {.glass = true}, {.way = 2, .glass = true, .display_glass = true},
                           {.cards = true}, {.pan = true, .glass = true, .cards = true}, {.way = 2, .overlay = true, .glass = true, .cards = true}, {.deep = 24}, {.deep = 120}, {.way = 2, .shapes = true}, {.way = 2, .pan = true, .glass = true, .shapes = true},
                           {.ortho = true}, {.way = 2, .ortho = true, .close = true}, {.glass = true, .ortho = true}, {.way = 2, .pan = true, .glass = true, .cards = true, .ortho = true}}) {
    SCOPED_TRACE(::testing::Message() << "display " << s.display << " way " << s.way << " pan " << s.pan << " overlay " << s.overlay << " glass " << s.glass << s.display_glass
                                      << " cards " << s.cards << " deep " << s.deep << " shapes " << s.shapes << " ortho " << s.ortho << " close " << s.close);
    const auto two = draw(s, true), eight = draw(s);
    Shutter many = s;
    many.steps = 64;
    const auto exposure = draw(many);
    const double ours = rms(two, exposure), steps = rms(eight, exposure);
    std::printf("[shutter] rms from 64 steps: two views %.3f, eight steps %.3f\n", ours, steps);
    EXPECT_LT(ours, allowed(s, one()) * steps);
    EXPECT_GT(steps, .25);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// One view is lit by the mean of the light that changes meanwhile, and what moves under it is as near a long exposure as before.
TEST_P(ShutterGpu, OneViewHasTheMeanOfALightThatDims) {
  if (!one()) GTEST_SKIP() << "two views are lit as at one step";
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  set(draw);
  const Shutter s{.dims = true};
  Shutter many = s;
  many.steps = 64;
  const auto exposure = draw(many);
  const double ours = rms(draw(s, true), exposure), steps = rms(draw(s), exposure);
  std::printf("[shutter] a light that dims: rms from 64 steps: one view %.3f, eight steps %.3f\n", ours, steps);
  EXPECT_LT(ours, allowed(s, true) * steps);
  EXPECT_GT(steps, .25);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// What goes far as one is read over all of its way: 66 px up, and 189 sideways.
TEST_P(ShutterGpu, AllThatGoesFarAsOneIsReadOverItsWholeWay) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  set(draw);
  for (const Shutter& s : {Shutter{.way = 2.45f, .pan = true, .ortho = true, .upward = true, .ground = true}, {.way = 7, .pan = true, .ortho = true, .ground = true}}) {
    SCOPED_TRACE(::testing::Message() << "way " << s.way);
    const auto two = draw(s, true), eight = draw(s);
    Shutter many = s;
    many.steps = 64;
    const auto exposure = draw(many);
    // Of a picture's rows the one that is farthest off, and all of them.
    const auto off = [&](const auto& picture) {
      const auto row = [](const auto& p, U y) { return std::vector<std::uint8_t>(p.begin() + std::size_t(y) * kWidth * 4, p.begin() + std::size_t(y + 1) * kWidth * 4); };
      double worst = 0;
      for (U y = 0; y < kHeight; ++y) worst = std::max(worst, rms(row(picture, y), row(exposure, y)));
      return std::pair{worst, rms(picture, exposure)};
    };
    const auto [row, all] = off(two);
    const auto [row8, all8] = off(eight);
    std::printf("[shutter] far: rms from 64 steps: two views %.3f, eight steps %.3f; of the worst row %.3f and %.3f\n", all, all8, row, row8);
    EXPECT_LT(all, .2 * all8);
    EXPECT_LT(row, .2 * row8);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// How far, rms in codes, a frame of 1080 rows is from 64 steps: in two views, and as eight steps. The card holds no frame of
// 64 at that size, so they are eight frames of eight, and their mean light.
std::array<double, 2> from_exposure(Drawer& draw, const Shutter& s) {
  draw.width = 1920, draw.height = 1080;
  const auto two = draw(s, true), eight = draw(s);
  const auto linear = [](double code) { return code <= .04045 * 255 ? code / 255 / 12.92 : std::pow((code / 255 + .055) / 1.055, 2.4); };
  std::vector<double> light(two.size());
  for (U k = 0; k < 8; ++k) {
    Shutter part = s;
    part.from = float(k) / 8, part.to = float(k + 1) / 8;
    const auto picture = draw(part);
    for (std::size_t i = 0; i < light.size(); ++i) light[i] += linear(picture[i]) / 8;
  }
  const auto from = [&](const auto& picture) {
    double sum = 0;
    for (std::size_t i = 0; i < light.size(); ++i) {
      const double code = 255 * (light[i] <= .0031308 ? 12.92 * light[i] : 1.055 * std::pow(light[i], 1 / 2.4) - .055);
      sum += (picture[i] - code) * (picture[i] - code);
    }
    return std::sqrt(sum / double(light.size()));
  };
  return {from(two), from(eight)};
}

// Wires about as thin as a px, at 1080 rows, where the moments of a tile lie up to 2.5 px apart. Before a wall that stands
// still they are read at closer ones, and where the wall goes with them each read covers the way to the next moment: read at
// a place each 2.5 px, both show as a comb.
TEST_P(ShutterGpu, WiresThatCrossThePictureLeaveNoComb) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  set(draw);
  for (const bool together : {false, true}) {
    const auto [ours, steps] = from_exposure(draw, {.wires = true, .together = together});
    std::printf("[shutter] wires%s: rms from 64 steps: two views %.3f, eight steps %.3f\n", together ? " with their wall" : "", ours, steps);
    // Read at places 2.5 px apart it is .39 before the still wall, and read at places alone .25 with one that goes along. One view has
    // four samples of a wire where two have eight.
    EXPECT_LT(ours, (!together ? .33 : one() ? .27 : .21) * steps);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// What is hidden by a scale of 0 and comes within the shutter has no motion out of a point: a line that is drawn on in
// stretches, the frame in which one node takes the place of them all, and, as ever, a thing that does shrink to nothing.
TEST_P(ShutterGpu, WhatAppearsDoesNotGrowOutOfAPoint) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  set(draw);
  // Out of a point they were .40 to .45, .65 and, by two moments, 1.74. The line's last 9 px, which come into sight after the
  // first view, are seen a frame later (shutter.h): that is what is left of the second. What shrinks has a size at both of two
  // moments, which don't tell when it is gone: it goes on as it went, through nothing and out again.
  for (const auto& [appears, most] : {std::pair{1, .3}, {2, .56}, {3, GetParam() == Views::OfTwoMoments || one() ? .61 : .42}}) {
    const auto [ours, steps] = from_exposure(draw, {.appears = appears});
    std::printf("[shutter] what appears, %d: rms from 64 steps: two views %.3f, eight steps %.3f\n", appears, ours, steps);
    EXPECT_LT(ours, most);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A camera that goes round: the ground goes by faster than what stands before it, and comes out from under that at one side
// between the views' instants, where both have it hidden. It is the ground that is seen then.
TEST_P(ShutterGpu, WhatComesOutFromUnderAThingIsNotThatThing) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  set(draw);
  const auto [ours, steps] = from_exposure(draw, {.pan = true, .ground = true});
  std::printf("[shutter] ground: rms from 64 steps: two views %.3f, eight steps %.3f\n", ours, steps);
  // It was 2.8. Described at two moments alone, so wide a turn of the camera is taken for a straight way.
  // Given views have the lit frames' kernels, whose places read samples where a read between texels goes by an edge.
  EXPECT_LT(ours, (GetParam() == Views::OfTwoMoments ? 1.05 : GetParam() == Views::Given ? .75 : .7) * steps);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A fence that runs away from the camera: bars as thin as a px and as near each other, before a sky that goes by hardly
// faster than they do.
TEST_P(ShutterGpu, AFenceKeepsItsBars) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  set(draw);
  const auto [ours, steps] = from_exposure(draw, {.fence = true});
  // Of light, which the look bends, the mean of eight pictures is no picture of a longer exposure: that is held against eight steps.
  const Shutter light{.fence = true, .sends = true};
  const double sent = rms(draw(light, true), draw(light));
  std::printf("[shutter] fence: rms from 64 steps: two views %.3f, eight steps %.3f; of light, two views from eight steps %.3f\n", ours, steps, sent);
  EXPECT_LT(ours, one() ? 1.55 : 1.5);  // 1.66 where motions 2 px apart count as one; of light 2.16
  EXPECT_LT(sent, 1.85);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Each step's overlay lies over that step's own part of the light: where nothing else moves the picture is that of eight
// plain steps, samples and all, and where something does it is about as near a long exposure under the same eight overlays, or nearer.
TEST_P(ShutterGpu, AnOverlayThatChangesLiesOverItsOwnPartOfTheShutter) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer plain(*dev, meshes), tiled(*dev, meshes, {}, true);
  set(plain), set(tiled);
  for (Shutter s : {Shutter{}, {.display = true}, {.glass = true}, {.display = true, .glass = true}, {.glass = true, .display_glass = true}, {.cards = true}, {.way = 2, .shapes = true},
                    {.way = 2, .covered = true}, {.way = 2, .pan = true}, {.steps = 4}}) {
    SCOPED_TRACE(::testing::Message() << "steps " << s.steps << " way " << s.way << " display " << s.display << " glass " << s.glass << s.display_glass << " cards " << s.cards
                                      << " shapes " << s.shapes << " pan " << s.pan);
    s.moving_overlay = true;
    Drawer& draw = s.display ? tiled : plain;
    const auto two = draw(s, true), eight = draw(s);
    Shutter many = s;
    many.steps = 64;
    const auto exposure = draw(many);
    std::size_t differ = 0;
    int most = 0;
    for (U y = 0; y < kHeight && !s.pan; ++y)
      for (U x = 0; x < kWidth / 3 * 4; ++x) {
        const std::size_t i = (std::size_t(y) * kWidth) * 4 + x;
        const int by = std::abs(int(two[i]) - eight[i]);
        differ += by > 1, most = std::max(most, by);
      }
    const double ours = rms(two, exposure), steps = rms(eight, exposure);
    std::printf("[shutter] under changing overlays: %zu still values differ by more than one code, at most by %d; rms from 64 steps: two views %.3f, %u steps %.3f\n",
                differ, most, ours, s.steps, steps);
    EXPECT_LE(differ, 2 * 3u);
    if (s.steps == 8) EXPECT_LT(ours, allowed(s, one()) * steps);  // the exposure has eight overlays
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Where something solid creeps past a pane, its edge has no light that is neither its own nor the pane's beside it: no
// bright rim over a dark pane on a bright ground, no dark line in a bright pane.
TEST_P(ShutterGpu, TheEdgeOfASolidThingBeforeGlassHasNoRim) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  set(draw);
  for (const float way : {.5f, 1.f, 3.f, 12.f}) {
    SCOPED_TRACE(way);
    const Shutter s{.way = way, .edges = true};
    Shutter many = s;
    many.steps = 64;
    const auto two = draw(s, true), eight = draw(s), exposure = draw(many);
    // How far a value lies outside those that the exposure has at the pixel and those beside it.
    const auto outside = [&](const std::vector<std::uint8_t>& of) {
      int most = 0;
      U where = 0;
      for (U y = 1; y + 1 < kHeight; ++y)
        for (U x = 1; x + 1 < kWidth; ++x)
          for (U c = 0; c < 3; ++c) {
            int lo = 255, hi = 0;
            for (int j = -1; j <= 1; ++j)
              for (int i = -1; i <= 1; ++i) {
                const int v = exposure[(std::size_t(int(y) + j) * kWidth + U(int(x) + i)) * 4 + c];
                lo = std::min(lo, v), hi = std::max(hi, v);
              }
            const int v = of[(std::size_t(y) * kWidth + x) * 4 + c], by = std::max(lo - v, v - hi);
            if (by > most) most = by, where = y << 16 | x;
          }
      return std::pair{most, where};
    };
    const auto [ours, at] = outside(two);
    const auto [steps, there] = outside(eight);
    std::printf("[shutter] edges before panes, way %.1f: %d codes outside what is about it at %u,%u, eight steps %d; rms %.3f and %.3f\n", way, ours, at & 0xffffu, at >> 16, steps,
                rms(two, exposure), rms(eight, exposure));
    EXPECT_LE(ours, one() ? 35 : 20);  // what is a pixel thick has four samples in one view
    EXPECT_LT(rms(two, exposure), one() ? .65 : .6);
  }
  // The still box before the pane, in tiles where nothing moves: as in a frame of one step, whatever the overlay.
  for (Shutter s : {Shutter{.overlay = true, .edges = true}, {.moving_overlay = true, .edges = true}}) {
    const auto two = draw(s, true), like = s.overlay ? [&] { s.only = 2; return draw(s); }() : draw(s);
    std::size_t differ = 0;
    int most = 0;
    std::set<std::uint8_t> values;
    for (U y = 80; y < 112; ++y)
      for (U x = 0; x < kWidth / 2 * 4; ++x) {
        const std::size_t i = std::size_t(y) * kWidth * 4 + x;
        differ += std::abs(int(two[i]) - like[i]) > 1, most = std::max(most, std::abs(int(two[i]) - like[i]));
        values.insert(like[i]);
      }
    std::printf("[shutter] still edges before a pane: %zu values differ by more than one code, by %d at most, of %zu kinds\n", differ, most, values.size());
    EXPECT_EQ(differ, 0u);
    EXPECT_GT(values.size(), 8u);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// What was behind a pane when a view was drawn, and is beside it by now, has none of the pane's colour: not where bars had
// hidden it in the view either, nor under an overlay for each step.
TEST_P(ShutterGpu, WhatComesOutFromBehindAPaneLeavesItsColour) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  set(draw);
  for (const Shutter& s : {Shutter{.beside = true}, {.moving_overlay = true, .beside = true}}) {
    const Shutter many{.steps = 64, .moving_overlay = s.moving_overlay, .beside = true};
    const auto two = draw(s, true), eight = draw(s), exposure = draw(many);
    // In the two tiles beside the pane, which goes no farther than the pixel before them.
    double ours = 0, steps = 0;
    for (U y = 0; y < kHeight; ++y)
      for (U i = (y * kWidth + 352) * 4; i < (y * kWidth + 384) * 4; ++i)
        ours += std::pow(double(two[i]) - exposure[i], 2), steps += std::pow(double(eight[i]) - exposure[i], 2);
    ours = std::sqrt(ours / (128. * kHeight)), steps = std::sqrt(steps / (128. * kHeight));
    std::printf("[shutter] beside a pane, overlay %d: rms %.3f, eight steps %.3f\n", int(s.moving_overlay), ours, steps);
    EXPECT_LT(ours, one() ? 4. : 1.3);  // 3.8, as at eight steps: one view smears the pane's edge where a bar hides it (view3d/shutter.h, its limits)
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The edge of a pane is where the pane is, whatever thin thing passes before it, or stands before it while it passes.
TEST_P(ShutterGpu, AThinThingBeforeAPaneDoesntSmearItsEdge) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  set(draw);
  for (const Shutter& s : {Shutter{.pane = 1}, {.moving_overlay = true, .pane = 1}, {.pane = 2}, {.moving_overlay = true, .pane = 2}}) {
    const Shutter many{.steps = 64, .moving_overlay = s.moving_overlay, .pane = s.pane};
    const auto two = draw(s, true), eight = draw(s), exposure = draw(many);
    double ours = 0, steps = 0;
    const U from = s.pane == 1 ? 336 : 230, to = s.pane == 1 ? 376 : 310;  // about the edge that is in the picture's middle
    for (U y = 0; y < kHeight; ++y)
      for (U i = (y * kWidth + from) * 4; i < (y * kWidth + to) * 4; ++i)
        ours += std::pow(double(two[i]) - exposure[i], 2), steps += std::pow(double(eight[i]) - exposure[i], 2);
    ours = std::sqrt(ours / (4. * (to - from) * kHeight)), steps = std::sqrt(steps / (4. * (to - from) * kHeight));
    std::printf("[shutter] thin things before a pane %d, overlay %d: rms %.3f, eight steps %.3f\n", s.pane, int(s.moving_overlay), ours, steps);
    EXPECT_LT(ours, 5.);  // 4.7, and from two views 4.6: as what is thin hides the edge in every view there is
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST_P(ShutterGpu, WhatBothViewsHideIsFoundUnderWhatHidesIt) {
  if (one() && !behind()) GTEST_SKIP() << "what one view hides is taken from beside it";
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes), bare(*dev, meshes, {.under = false});
  set(draw);
  if (one()) set(bare), bare.behind = false;
  const Shutter empty{.way = 2, .turn = 0};
  for (const Shutter& s : {Shutter{.way = 2, .turn = 0, .covered = true}, {.way = 2, .turn = 0, .covered_shape = true}}) {
  if (one() && s.covered_shape) continue;  // what bends isn't found behind another
  Shutter many = s, many_empty = empty;
  many.steps = many_empty.steps = 64;
  // How much of the small cube's own light, over the pixels it lights in a long exposure, each picture has.
  const auto lit = draw(many), unlit = draw(many_empty);
  double away = 0;  // and how far each value is from the exposure's there
  const auto has = [&](Drawer& d) {
    const auto with = d(s, true), without = d(empty, true);
    double got = 0, whole = 0, squares = 0;
    std::size_t n = 0;
    for (std::size_t i = 0; i < lit.size(); ++i)
      if (std::abs(int(lit[i]) - unlit[i]) > 3) got += std::abs(int(with[i]) - without[i]), whole += std::abs(int(lit[i]) - unlit[i]), squares += (int(with[i]) - lit[i]) * (int(with[i]) - lit[i]), ++n;
    away = std::sqrt(squares / double(n));
    EXPECT_GT(whole, 1000);
    return got / whole;
  };
  const double without = has(bare), bare_away = away, ours = has(draw);
  std::printf("[shutter] of a hidden object's light: %.3f, without the layer %.3f; rms there %.2f and %.2f\n", ours, without, away, bare_away);
  EXPECT_GT(ours, s.covered ? .9 : .6);
  EXPECT_LT(away, .7 * bare_away);
  EXPECT_LT(ours, 1.1);
  EXPECT_LT(without, .8);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// From views that other nodes draw and light the picture is nearly the same: only their shading, once a surface and not once
// a triangle, is another.
class GivenViewsGpu : public ::testing::TestWithParam<bool> {};  // from one view in the middle
INSTANTIATE_TEST_SUITE_P(Views, GivenViewsGpu, ::testing::Bool(), [](const auto& p) { return std::string(p.param ? "Middle" : "Two"); });
TEST_P(GivenViewsGpu, OfOtherNodesGiveTheSamePicture) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer own(*dev, meshes), given(*dev, meshes);
  given.wide = true;
  own.two_moments = given.two_moments = own.middle = given.middle = GetParam();
  for (Shutter s : {Shutter{}, {.display = true}, {.way = 2}, {.pan = true}, {.way = 2, .pan = true}, {.overlay = true}, {.display = true, .overlay = true}, {.moving_overlay = true},
                    {.way = 2, .turn = 0, .covered = true}, {.moving_overlay = true, .turn = 0, .covered = true}, {.ortho = true}, {.way = 2, .ortho = true, .close = true}, {.valued = true},
                    {.glass = true}, {.glass = true, .display_glass = true}, {.cards = true}, {.pan = true, .glass = true, .cards = true}, {.moving_overlay = true, .glass = true, .cards = true}, {.deep = 120},
                    {.way = 2, .shapes = true}, {.way = 2, .pan = true, .glass = true, .shapes = true}, {.way = 2, .turn = 0, .covered_shape = true}, {.glass = true, .ortho = true}, {.edges = true}, {.beside = true},
                    // Beside what crosses, still things and a still pane go along with the camera: they are read from the finished
                    // picture. The crossing pane reaches some of their tiles in the second view alone.
                    {.pan = true, .glass = true, .ortho = true}, {.way = 2, .pan = true, .glass = true, .cards = true, .ortho = true}, {.pan = true, .glass = true, .display_glass = true, .ortho = true}}) {
    SCOPED_TRACE(::testing::Message() << "display " << s.display << " way " << s.way << " pan " << s.pan << " overlay " << s.overlay << s.moving_overlay << " covered " << s.covered << " ortho " << s.ortho
                                      << " close " << s.close << " valued " << s.valued << " glass " << s.glass << s.display_glass << " cards " << s.cards << " shapes " << s.shapes);
    const auto a = own(s, true), b = given(s, true);
    Shutter many = s;
    many.steps = 64;
    const auto exposure = own(many), lit = given(many);  // each as its own views are shaded
    std::size_t differ = 0;
    int most = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
      const int by = std::abs(int(a[i]) - b[i]);
      differ += by > 1, most = std::max(most, by);
    }
    std::printf("[shutter] given views: %zu values differ by more than one code, at most by %d, rms %.3f; from 64 steps %.3f, own views %.3f\n", differ, most, rms(a, b),
                rms(b, lit), rms(a, exposure));
    // Of what is transparent, or a card, behind something solid, other nodes' one view knows nothing (view3d/shutter.h, its limits); no film
    // has cards there, nor what is transparent in this node's own.
    const bool unknown = GetParam() && (s.beside || (s.moving_overlay && s.glass && s.cards));
    EXPECT_LT(rms(b, lit), rms(a, exposure) + (unknown ? .35 : .15));
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Where the empty background goes along with what moves in front of it, tiles with a thing that doesn't turn are read from one
// view: a picture that is hardly farther from the exposure, since the background is one colour wherever it is read.
TEST_P(ShutterGpu, TheEmptyBackgroundMayGoAlongWithWhatMovesInFrontOfIt) {
  if (one()) GTEST_SKIP() << "with one view it always does";
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer apart(*dev, meshes), along(*dev, meshes, {.follows = true});
  set(apart), set(along);
  for (const Shutter& s : {Shutter{.way = .1f, .turn = 0}, {.way = .1f, .overlay = true, .turn = 0}, {.way = .1f, .moving_overlay = true, .turn = 0}, {.way = .1f, .glass = true, .turn = 0}}) {
    SCOPED_TRACE(::testing::Message() << "glass " << s.glass << " overlay " << s.overlay << s.moving_overlay);
    const auto a = apart(s, true), b = along(s, true);
    Shutter many = s;
    many.steps = 64;
    const auto exposure = apart(many);
    std::printf("[shutter] background: rms from 64 steps %.3f apart, %.3f along\n", rms(a, exposure), rms(b, exposure));
    EXPECT_NE(a, b);
    EXPECT_LT(rms(b, exposure), rms(a, exposure) + .1);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The forms that end in an encoder's samples write those of the passes they replace, to one code in a few of them: tiles of
// every kind, at the picture's edges too, where it is no multiple of a tile. By whether other nodes draw the views, and by the samples' bits.
class ShutterCodesGpu : public ::testing::TestWithParam<std::tuple<bool, FusedOutput>> {};
INSTANTIATE_TEST_SUITE_P(Views, ShutterCodesGpu, ::testing::Combine(::testing::Bool(), ::testing::Values(FusedOutput::Linear, FusedOutput::Linear10)),
                         [](const auto& p) { return std::string(std::get<0>(p.param) ? "Given" : "Own") + (std::get<1>(p.param) == FusedOutput::Linear ? "8" : "10"); });
TEST_P(ShutterCodesGpu, AreTheSamplesOfThePassesTheyReplace) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const auto [wide, form] = GetParam();
  const U bits = bits_of(form);
  const Meshes meshes;
  TestStore store(*dev);
  for (const bool tiled : {false, true}) {
    const auto reg = registry(true, false, tiled, {}, false, {}, true);
    std::string why;
    const auto pl = Pipelines::begin(*reg, *dev, nullptr, &why, 0);
    ASSERT_TRUE(pl) << why;
    for (const auto& [s, width, height] : {std::tuple{Shutter{}, 640u, 360u}, {Shutter{.display = true, .overlay = true}, 638u, 359u}, {Shutter{.pan = true}, 326u, 182u},
                                           {Shutter{.pan = true, .overlay = true, .ortho = true}, 640u, 360u}, {Shutter{.pan = true, .moving_overlay = true}, 640u, 360u},
                                           {Shutter{.glass = true, .cards = true}, 640u, 360u}, {Shutter{.overlay = true, .glass = true, .display_glass = true, .ortho = true}, 637u, 360u},
                                           {Shutter{.way = 2, .turn = 0, .covered = true}, 640u, 360u}, {Shutter{.way = 2, .glass = true, .shapes = true}, 640u, 360u}}) {
      if (tiled && !s.overlay && !s.moving_overlay) continue;
      SCOPED_TRACE(::testing::Message() << "tiled " << tiled << " " << width << "x" << height << " display " << s.display << s.display_glass << " pan " << s.pan << " ortho " << s.ortho << " overlay " << s.overlay
                                        << s.moving_overlay << " glass " << s.glass << " cards " << s.cards << " shapes " << s.shapes << " covered " << s.covered);
      Ask ask{.form = form, .width = width, .height = height, .steps = s.steps, .two_views = true, .wide = wide, .lit = wide};
      if (s.glass || s.shapes) ask.pools = {{"nodes", A(width) * height * 16}, {"tail32", 60'000}, {"tail128", 60'000}, {"tail512", 20'000}, {"lists", A(width) * height}};
      const std::string member = wide ? (s.shapes ? "shutter.given" : "shutter.given.rigid") : s.glass || s.cards || s.shapes ? "shutter.lookup" : "shutter.lookup.opaque";
      std::vector<std::uint8_t> bytes[2];
      for (const bool on : {false, true}) {
        ask.fused = on;
        Frame f;
        ASSERT_NO_FATAL_FAILURE(instantiate_frame(*dev, reg, pl, shutter_frame(meshes, s, width, height), meshes, store, ask, f));
        ASSERT_EQ(f.ran().contains(member + ".codes" + std::to_string(bits)), on);
        loop::FoldedRows rows;
        ASSERT_NO_FATAL_FAILURE(run(*dev, nullptr, f, bytes[on], nullptr, nullptr, &rows));
        const auto cells = loop::test::cells_of(bytes[on], width, height, bits);
        EXPECT_EQ(rows.rows, loop::fold_row_cells(loop::kWideCells, std::as_bytes(std::span(cells)), width, height).rows) << "fused " << on;
        EXPECT_EQ(rows.small, loop::test::small_of(bytes[on], width, height, bits)) << "fused " << on;
        bytes[on] = tight(bytes[on], bits, width, height);
      }
      ASSERT_EQ(bytes[0].size(), bytes[1].size());
      // A kernel of its own rounds a last place its own way here and there, and the look makes up to a hundred times as much of
      // it (its polynomial's terms cancel). On an L4 that is another code in up to 2193 of 345600 samples of 8 bits, in some of
      // the frames and hardly in the others: where colours are flat many pixels go over together. It is never more than one code.
      std::size_t samples = 0, differ = 0;
      int most = 0;
      for (std::size_t i = 0, size = bits > 8 ? 2 : 1; i + size <= bytes[0].size(); i += size, ++samples) {
        const auto code = [&](const auto& b) { return size == 1 ? int(b[i]) : (b[i] | b[i + 1] << 8) >> 6; };
        const int d = std::abs(code(bytes[0]) - code(bytes[1]));
        differ += d != 0, most = std::max(most, d);
      }
      if (differ) std::printf("[codes] %zu of %zu samples differ, at most by %d\n", differ, samples, most);
      EXPECT_LE(most, 1);
      EXPECT_LE(differ, samples / 100);
      EXPECT_GT(std::set(bytes[1].begin(), bytes[1].end()).size(), 16u);
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Tiles that are given more motions than there is room for take them again: another picture, perhaps, but always the same.
TEST_P(ShutterGpu, WhatATileKeepsDoesNotDependOnTiming) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer full(*dev, meshes, {.fits = 1});
  set(full);
  const Shutter s{.way = 2, .pan = true};
  const auto first = full(s, true);
  for (int k = 0; k < 4; ++k) EXPECT_EQ(full(s, true), first);
  Drawer draw(*dev, meshes);
  set(draw);
  EXPECT_LT(rms(draw(s, true), first), 1.);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A lamp that goes to the right, `wide` px and `way` px in the shutter, against what root I4 makes of it, worked out here for
// each place of the pixel from how long the lamp is there: light is averaged over the shutter, the picture over the area.
struct Crossing {
  float wide, way;
  enum Ground { Black, White, Grey, Wall } ground;  // the bare background, or a dim wall
};
constexpr const char* kLook = "film 2";
constexpr double kLamp[3] = {24, 18, 11}, kWall[3] = {.05, .045, .04};
constexpr double kTop = 100.3, kBottom = 130.6, kMiddle = 320.2;  // px
std::shared_ptr<const scene::FrameDescription> crossing(const Meshes& meshes, const Crossing& c, U steps) {
  constexpr double px = 45;  // of a unit
  scene::DescriptionBuilder b;
  scene::View v;
  const float g = c.ground == Crossing::White ? 1 : c.ground == Crossing::Grey ? .5f : 0;
  v.background = {g, g, g};
  v.frame_size = {8.f * float(kWidth) / float(kHeight), 8.f};
  v.exposure_ev100 = cf::kit::Scene::unit_exposure_ev100();
  v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -9, 1}, schema::Projection::Orthographic, 0, 8, .1f, 100.f});
  b.view(v);
  const auto box = [&](double x0, double x1, double y0, double y1, float z, const double (&light)[3], float way) {
    scene::Draw3 d;
    d.mesh = meshes.cube;
    for (U k = 0; k < (way == 0 ? 1 : steps); ++k) {
      const double at = (x0 + x1) / 2 + way * ((k + .5) / steps - .5);
      d.model.push_back(scene::Mat4{float((x1 - x0) / 2 / px), 0, 0, 0, 0, float((y1 - y0) / 2 / px), 0, 0, 0, 0, .1f, 0, float((at - kWidth / 2.) / px), float((kHeight / 2. - (y0 + y1) / 2) / px), z, 1});
    }
    d.domain = schema::RadiometricDomain::SceneReferred;
    d.material = {{0, 0, 0, 1}, 0, 1, {float(light[0]), float(light[1]), float(light[2])}};
    b.draw3(d);
  };
  if (c.ground == Crossing::Wall) box(-90, kWidth + 90, -90, kHeight + 90, -2, kWall, 0);
  box(kMiddle - c.wide / 2, kMiddle + c.wide / 2, kTop, kBottom, 0, kLamp, c.way);
  return b.finish();
}
// The part of the shutter for which the lamp is at a place.
double there(const Crossing& c, double x, double y) {
  if (y <= kTop || y >= kBottom) return 0;
  const double from = x - kMiddle - c.wide / 2, to = x - kMiddle + c.wide / 2;  // the lamp's middle less than so far from kMiddle
  if (c.way == 0) return from < 0 && to > 0;
  return std::max(0., std::min(to, c.way / 2.) - std::max(from, -c.way / 2.)) / c.way;
}
std::array<double, 3> picture_of(const Crossing& c, U x, U y, bool four, const cf::ToneMap& look) {
  std::vector<std::array<double, 2>> places = {{.375, .125}, {.875, .375}, {.125, .625}, {.625, .875}};
  if (!four) {
    places.clear();
    for (int j = 0; j < 16; ++j) for (int i = 0; i < 16; ++i) places.push_back({(i + .5) / 16, (j + .5) / 16});
  }
  const double shown = cf::srgb_decode(c.ground == Crossing::White ? 1 : c.ground == Crossing::Grey ? .5 : 0);
  cf::Rgb sum{};
  for (const auto& [i, j] : places) {
    const double part = there(c, x + i, y + j);
    static std::map<std::pair<int, double>, cf::Rgb> made;  // the look is dear, and places in a column mostly see the same
    auto [at, first] = made.try_emplace({int(c.ground), part});
    if (first) {
      cf::Exposure e;
      e.add({{}, 0, {kLamp[0], kLamp[1], kLamp[2]}}, part);
      if (c.ground == Crossing::Wall) e.add({{}, 0, {kWall[0], kWall[1], kWall[2]}}, 1 - part);
      else e.add({{shown, shown, shown}, 1, {}}, 1 - part);
      at->second = cf::place_picture(e, look);
    }
    for (int k = 0; k < 3; ++k) sum[k] += at->second[k] / double(places.size());
  }
  std::array<double, 3> code{};
  for (int k = 0; k < 3; ++k) code[std::size_t(k)] = 255 * cf::srgb_encode(std::clamp(sum[k], 0., 1.));
  return code;
}
struct Off { double mean = 0, most = 0, light = 0; };  // of the pixels that the lamp touches and those beside; `light`: of the sum of codes
Off off(const std::vector<std::uint8_t>& got, const Crossing& c, bool four, const cf::ToneMap& look) {
  Off o;
  double n = 0, ours = 0, theirs = 0;
  const U reach = U((c.wide + c.way) / 2) + 3;
  for (U y = U(kTop) - 2; y < U(kBottom) + 3; ++y)
    for (U x = U(kMiddle) - reach; x <= U(kMiddle) + reach; ++x) {
      const auto want = picture_of(c, x, y, four, look);
      for (U k = 0; k < 3; ++k, ++n) {
        const double have = got[(std::size_t(y) * kWidth + x) * 4 + k], by = std::abs(have - want[k]);
        o.mean += by, o.most = std::max(o.most, by), ours += have, theirs += want[k];
      }
    }
  o.mean /= n, o.light = (ours - theirs) / n;
  return o;
}
TEST_P(ShutterGpu, ALampThatCrossesIsTheMeanOfItsPlacesPictures) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  set(draw), draw.places = schema::MovingPlaces::full;
  const cf::ToneMap look = cf::tone_map(kLook, cf::kit::Scene::unit_exposure_ev100());
  const U described = draw.two_moments ? 2 : 8;
  for (const auto ground : {Crossing::Black, Crossing::White, Crossing::Grey, Crossing::Wall})
    for (const float wide : {.5f, 1.5f, 40.f})
      for (const float way : {0.f, .1f, .5f, 2.f, 20.f}) {
        const Crossing c{wide, way, ground};
        SCOPED_TRACE(::testing::Message() << "ground " << ground << ", " << wide << " px wide, " << way << " px");
        const auto two = draw.of(crossing(meshes, c, described), described, way != 0, kLook);
        const Off ours = off(two, c, true, look), area = off(two, c, false, look);
        Off steps;
        if (GetParam() == Views::Own && way != 0) steps = off(draw.of(crossing(meshes, c, 64), 64, false, kLook), c, true, look);
        std::printf("[shutter] a lamp before ground %d, %4.1f px wide, %4.1f px on: from the four places' picture %5.2f codes, %5.1f at most, %+5.2f in all; from the area's %5.2f; 64 steps %5.2f, %5.1f\n",
                    int(ground), double(wide), double(way), ours.mean, ours.most, ours.light, area.mean, steps.mean, steps.most);
        std::fflush(stdout);
        if (way == 0) EXPECT_LT(ours.most, 1.5);
      }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A spark: a lamp half a pixel wide before nothing. Of the codes that are left most are the views', which have four samples in a pixel and so one or two
// of the lamp, and the last pixel of its streak, which none of their samples reaches. `resting` is as `full` up
// to 1 px and as `none` from 2 px on.
TEST_P(ShutterGpu, ASparkIsAsItsLongExposureHasIt) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  set(draw);
  const cf::ToneMap look = cf::tone_map(kLook, cf::kit::Scene::unit_exposure_ev100());
  const U described = draw.two_moments ? 2 : 8;
  struct Case { float way; double full, resting, none; };  // the bounds, codes
  constexpr Case kViews[] = {{.5f, 12, 12, 12}, {1, 8.5, 8.5, 24}, {2, 12.5, 24, 24}, {6, 27, 36.5, 36.5}, {20, 14, 19, 19}};
  constexpr Case kMoments[] = {{.5f, 12, 12, 12}, {1, 8.5, 13.5, 21}, {2, 16.5, 30.5, 30.5}, {6, 14, 20.5, 20.5}, {20, 18.5, 21.5, 21.5}};
  for (const auto& [way, full, resting, none] : draw.two_moments ? kMoments : kViews) {
    const Crossing c{.5f, way, Crossing::Black};
    for (const auto places : {schema::MovingPlaces::full, schema::MovingPlaces::resting, schema::MovingPlaces::none}) {
      draw.places = places;
      const Off ours = off(draw.of(crossing(meshes, c, described), described, true, kLook), c, true, look);
      std::printf("[shutter] a spark %4.1f px on, places %s: %5.2f codes off its places' pictures, %5.1f at most, %+5.2f in all\n", double(way),
                  schema::EnumNameMovingPlaces(places), ours.mean, ours.most, ours.light);
      std::fflush(stdout);
      EXPECT_LT(ours.mean, places == schema::MovingPlaces::full ? full : places == schema::MovingPlaces::resting ? resting : none);
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Wherever between the borders of the tiles a lamp stands, its streak is the same, and so is what it uncovers: tiles choose how
// they are read by themselves, and what both views hide is drawn over the first one's samples in some of them.
TEST_P(ShutterGpu, ALampsStreakIsTheSameWhereverTheTilesLie) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  set(draw);
  constexpr double px = 45;
  constexpr U kFrom = 200;
  const auto frame = [&](U steps, U right, U down) {
    scene::DescriptionBuilder b;
    scene::View v;
    v.frame_size = {8.f * float(kWidth) / float(kHeight), 8.f};
    v.exposure_ev100 = cf::kit::Scene::unit_exposure_ev100();
    v.steps.push_back({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -9, 1}, schema::Projection::Orthographic, 0, 8, .1f, 100.f});
    b.view(v);
    const auto box = [&](double x0, double x1, double y0, double y1, float z, scene::Vec3 light, double way, double turn = 0) {
      scene::Draw3 d;
      d.mesh = meshes.cube;
      const float c = float(std::cos(turn)), s = float(std::sin(turn)), w = float((x1 - x0) / 2 / px), h = float((y1 - y0) / 2 / px);
      for (U k = 0; k < steps; ++k)
        d.model.push_back(scene::Mat4{w * c, w * s, 0, 0, -h * s, h * c, 0, 0, 0, 0, .1f, 0,
                                      float(((x0 + x1) / 2 + right + way * (k + .5) / steps - kWidth / 2.) / px), float((kHeight / 2. - (y0 + y1) / 2 - down) / px), z, 1});
      d.domain = schema::RadiometricDomain::SceneReferred, d.material = {{0, 0, 0, 1}, 0, 1, light};
      b.draw3(d);
    };
    // A lamp goes 40 px to the right; what is behind its left edge is free from .8 of the shutter on, and goes back. And a thin one at a slope.
    box(kFrom, kFrom + 150, 90, 170, 0, {24, 18, 11}, 40);
    box(kFrom + 40, kFrom + 68, 70, 190, -3, {.3f, .02f, .02f}, -6);
    box(kFrom + 20, kFrom + 140, 240, 242, 0, {24, 18, 11}, 20, .3);
    return b.finish();
  };
  const U described = draw.two_moments ? 2 : 8;
  const auto many = draw.of(frame(64, 0, 0), 64, false, kLook);
  double least = 1e30, most = 0;
  // Each pixel of the lamp comes once to every column and every row of a tile: what a tile's border does shows in the columns or rows there.
  std::array<std::array<std::array<double, 2>, 16>, 2> by{};
  for (U k = 0; k < 16; ++k) {
    const U right = k, down = k * 5 % 16;
    const auto two = draw.of(frame(described, right, down), described, true, kLook);
    double sum = 0;
    for (U y = 60; y < 280; ++y)
      for (U x = kFrom - 10; x < kFrom + 210; ++x)
        for (U c = 0; c < 3; ++c) {
          const int v = two[(std::size_t(y + down) * kWidth + x + right) * 4 + c], want = many[(std::size_t(y) * kWidth + x) * 4 + c];
          const double off = v - want, n = 220. * 220 * 3;
          sum += off * off / n;
          for (auto* of : {&by[0][(x + right) % 16], &by[1][(y + down) % 16]}) (*of)[0] += off / n, (*of)[1] += off * off / n;
        }
    least = std::min(least, std::sqrt(sum)), most = std::max(most, std::sqrt(sum));
  }
  std::printf("[shutter] a lamp at sixteen places among the tiles: rms %.3f to %.3f\n", least, most);
  EXPECT_LT(most, 1.05 * least + .02);
  for (const auto& lines : by) {
    std::array<double, 4> range{1e30, -1e30, 1e30, 0};
    for (const auto& [mean, square] : lines) range = {std::min(range[0], mean), std::max(range[1], mean), std::min(range[2], std::sqrt(square)), std::max(range[3], std::sqrt(square))};
    std::printf("[shutter] by the %s of a tile: %.3f to %.3f codes too bright, rms %.3f to %.3f\n", &lines == &by[0] ? "columns" : "rows", range[0], range[1], range[2], range[3]);
    EXPECT_LT(range[1] - range[0], .1);
    EXPECT_LT(range[3], 1.1 * range[2] + .02);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::view3d::raster_test
