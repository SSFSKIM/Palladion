// engine.lens's pictures on a GPU, against the mean of many pinholes that lie over the lens.
#include <array>
#include <cmath>
#include <numbers>

#include "palladion/gpu/testkit.h"
#include "palladion/render/view3d/lens.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/moments.h"
#include "shutter_frames.h"

namespace palladion::render::view3d::raster_test {
namespace {
namespace tk = gpu::testkit;
constexpr U kWidth = 640, kHeight = 360;
using Light = std::vector<std::array<float, 3>>;  // display-linear

struct Eye {
  double x = 0, y = 0;  // on the lens, of its radius
};
/// `d` through a lens of this diameter that is focused so far away; or from one point of it alone.
std::shared_ptr<const scene::FrameDescription> through(const scene::FrameDescription& d, double diameter, double focus, std::span<const Eye> eyes = {}) {
  auto view = std::make_shared<scene::View>(*d.view);
  if (!eyes.empty() && view->steps.size() == 1) view->steps.resize(eyes.size(), view->steps.front());
  for (std::size_t k = 0; k < view->steps.size(); ++k) {
    scene::CameraStep& c = view->steps[k];
    if (eyes.empty()) {
      c.aperture = float(diameter), c.focus = float(focus);
      continue;
    }
    const double x = eyes[k].x * diameter / 2, y = eyes[k].y * diameter / 2, half = std::tan(double(c.vertical_fov) / 2);
    c.view_from_world[12] -= float(x), c.view_from_world[13] -= float(y);
    c.shift[0] += float(x / (2 * half * focus)), c.shift[1] += float(y / (2 * half * focus));
  }
  view->hash = scene::view_hash(*view);
  auto out = std::make_shared<scene::FrameDescription>(d);
  out->view = std::move(view);
  scene::seal(*out);
  return out;
}

class LensGpu : public ::testing::Test {
 protected:
  // One device and one set of pipelines for all of them, whose shaders take minutes to make.
  struct Kept {
    std::unique_ptr<gpu::Device> dev;
    std::shared_ptr<const RegistrySnapshot> reg;
    std::shared_ptr<const Pipelines> pl;
    std::string why;
  };
  static std::unique_ptr<Kept>& kept() {
    static std::unique_ptr<Kept> it;
    return it;
  }
  static void SetUpTestSuite() {
    kept() = std::make_unique<Kept>();
    Kept& k = *kept();
    k.dev = tk::open(tk::options(), &k.why);
    if (!k.dev || k.dev->deviceClass() != gpu::DeviceClass::VulkanCore) return;
    ShutterOptions with;
    with.middle = true;
    k.reg = registry(false, true, false, with, false, {}, false, false, true);
    k.pl = Pipelines::warm(*k.reg, *k.dev, nullptr, &k.why);
  }
  static void TearDownTestSuite() { kept().reset(); }
  void SetUp() override {
    dev = kept()->dev.get(), reg = kept()->reg, pl = kept()->pl;
    if (!dev || dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone: " << kept()->why;
    ASSERT_TRUE(pl) << kept()->why;
    store = std::make_unique<TestStore>(*dev);
  }
  Light draw(const std::shared_ptr<const scene::FrameDescription>& frame, U steps, bool lens) {
    std::vector<std::uint8_t> out;
    Frame f;
    Ask ask{.width = kWidth, .height = kHeight, .steps = steps, .two_views = lens, .wide = lens, .lit = lens, .transform = "test:reinhard-w4"};
    ask.lens = lens;
    if (lens) ask.behind = lens_apart(*frame->view, kHeight);
    [&] {
      ASSERT_NO_FATAL_FAILURE(instantiate_frame(*dev, reg, pl, frame, meshes, *store, ask, f));
      ASSERT_EQ(f.ran().contains(kLens), lens);
      ASSERT_NO_FATAL_FAILURE(run(*dev, nullptr, f, out));
    }();
    out.resize(std::size_t(kWidth) * kHeight * 4);
    Light light(std::size_t(kWidth) * kHeight);
    for (std::size_t i = 0; i < light.size(); ++i)
      for (int c = 0; c < 3; ++c) {
        const float v = float(out[4 * i + c]) / 255, y = v <= .04045f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f);
        light[i][c] = shown ? y : 8 * (y - 1 + std::sqrt((1 - y) * (1 - y) + y / 4));  // this look's light: y = x (1 + x / 16) / (1 + x)
      }
    return light;
  }
  /// The mean of `frames` frames of eight pinholes each, all over the lens and the shutter, each frame at eight moments of its own.
  Light exact(Shutter s, double diameter, double focus, U frames) {
    Light sum(std::size_t(kWidth) * kHeight);
    const float first = s.from - (s.to - s.from) / float(2 * s.steps), each = (s.to - s.from) / float(s.steps), all = s.to - s.from;
    for (U turn = 0; turn < frames; ++turn) {
      s.from = first + each * (float(turn) + .5f) / float(frames), s.to = s.from + all;
      std::array<Eye, 8> eyes;
      for (U k = 0; k < 8; ++k) {
        const double i = (k * 5 % 8) * 4096. + turn, r = std::sqrt(std::fmod(.5 + i * .7548776662466927, 1.)), a = 2 * std::numbers::pi * std::fmod(.5 + i * .5698402909980532, 1.);
        eyes[k] = {r * std::cos(a), r * std::sin(a)};
      }
      const Light one = draw(through(*shutter_frame(meshes, s, kWidth, kHeight), diameter, focus, eyes), 8, false);
      for (std::size_t i = 0; i < sum.size(); ++i)
        for (int c = 0; c < 3; ++c) sum[i][c] += one[i][c] / float(frames);
    }
    return sum;
  }
  Light lensed(Shutter s, double diameter, double focus) {
    s.steps = 2;
    const auto frame = through(*shutter_frame(meshes, s, kWidth, kHeight), diameter, focus);
    return draw(scene::moving_steps(*frame) == 1 ? scene::middle_of_still(*frame) : scene::with_middle(*frame), 8, true);
  }
  bool shown = false;  // the pictures' values are what is shown, not the light that makes it: of what is display-referred, whose means are of those
  gpu::Device* dev = nullptr;
  std::shared_ptr<const RegistrySnapshot> reg;
  std::shared_ptr<const Pipelines> pl;
  const Meshes meshes;
  std::unique_ptr<TestStore> store;
};
double code(double light) { return 255 * (light <= .0031308 ? 12.92 * light : 1.055 * std::pow(light, 1 / 2.4) - .055); }
struct Off { double rms = 0, worst = 0; };  // in steps of 255, of means of 2 x 2 pixels; `worst`: the mean of the worst hundredth
Off off(const Light& a, const Light& b) {
  std::vector<double> each;
  for (U y = 0; y + 1 < kHeight; y += 2)
    for (U x = 0; x + 1 < kWidth; x += 2) {
      double square = 0;
      for (int c = 0; c < 3; ++c) {
        const auto of = [&](const Light& l) { double s = 0; for (U k = 0; k < 4; ++k) s += l[std::size_t(y + k / 2) * kWidth + x + k % 2][c] / 4; return code(s); };
        const double d = of(a) - of(b);
        square += d * d / 3;
      }
      each.push_back(square);
    }
  std::ranges::sort(each, std::greater{});
  Off out;
  for (double v : each) out.rms += v / double(each.size());
  const std::size_t worst = each.size() / 100;
  for (std::size_t i = 0; i < worst; ++i) out.worst += std::sqrt(each[i]) / double(worst);
  out.rms = std::sqrt(out.rms);
  return out;
}

TEST_F(LensGpu, WhatIsOutOfFocusIsTheMeanOfAllOfTheLens) {
  // The eye is 9 before the room's middle: focused there, behind all of it, and before it.
  // While the shutter is open a cube goes by a quarter of its width and turns by 7 degrees. What turns has the light on it that it has in the middle of the shutter:
  // by 20 degrees a face that comes into sight is off by 29 where it is worst. And what goes over a tenth of the picture has a grain where it is out of focus as well (16).
  for (const double focus : {9., 14., 5.}) {
    SCOPED_TRACE(focus);
    for (const bool moves : {false, true}) {
      const Shutter s{.way = moves ? .3f : .001f, .turn = .4f};
      const Off o = off(lensed(s, .3, focus), exact(s, .3, focus, 24));
      EXPECT_LT(o.rms, 2.5) << (moves ? "moves" : "holds still");
      EXPECT_LT(o.worst, 14) << (moves ? "moves" : "holds still");
    }
  }
}
TEST_F(LensGpu, WhatIsTransparentHasItsOwnDisc) {
  const Shutter s{.way = .3f, .glass = true};
  const Off o = off(lensed(s, .3, 7), exact(s, .3, 7, 24));
  EXPECT_LT(o.rms, 3);
  EXPECT_LT(o.worst, 16);
}
TEST_F(LensGpu, KeepsAllLightOfWhatIsSmall) {
  // A ground with small cubes on it, which are not one pixel wide where they are sharp.
  for (const bool drawn : {false, true}) {
    const Shutter s{.way = .001f, .ground = true, .drawn_ground = drawn};
    shown = drawn;
    const Light a = lensed(s, .4, 4), b = exact(s, .4, 4, 24);
    double have = 0, want = 0;
    for (std::size_t i = 0; i < a.size(); ++i) have += a[i][1], want += b[i][1];
    // Lit, their sides are darker than their fronts, and the middle of the lens doesn't see the sides that its rim does: a third of a pixel of their fifteen.
    EXPECT_NEAR(have / want, 1, drawn ? .01 : .02) << (drawn ? "display-referred" : "light");
  }
}
TEST_F(LensGpu, WhatIsInFocusIsAsWithoutALens) {
  // Discs under a hundredth of a pixel.
  const Shutter s{.way = .001f};
  const Off o = off(lensed(s, 1e-4, 9), exact(s, 0, 9, 1));
  EXPECT_LT(o.rms, .6);
  EXPECT_LT(o.worst, 3);
}
}  // namespace
}  // namespace palladion::render::view3d::raster_test
