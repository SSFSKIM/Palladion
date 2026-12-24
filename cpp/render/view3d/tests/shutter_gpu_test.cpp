// engine.shutter's pictures on a GPU.
#include <array>

#include "palladion/gpu/testkit.h"
#include "shutter_frames.h"

namespace palladion::render::view3d::raster_test {
namespace {
namespace tk = gpu::testkit;
constexpr U kWidth = 640, kHeight = 360;

struct Drawer {
  gpu::Device& d;
  std::shared_ptr<const RegistrySnapshot> reg;
  std::shared_ptr<const Pipelines> pl;
  const Meshes& meshes;
  TestStore store;
  Drawer(gpu::Device& device, const Meshes& m, U fits = 64, bool tiled = false, bool under = true)
      : d(device), reg(registry(false, true, tiled, fits, under)), meshes(m), store(device) {
    std::string why;
    pl = Pipelines::warm(*reg, d, nullptr, &why);
    EXPECT_TRUE(pl) << why;
  }
  std::vector<std::uint8_t> operator()(const Shutter& s, bool two_views = false) {
    std::vector<std::uint8_t> out;
    Frame f;
    Ask ask{.width = kWidth, .height = kHeight, .steps = s.only < 0 ? s.steps : 1, .two_views = two_views};
    if (s.deep || s.glass || s.edges || s.beside || s.shapes || s.covered_shape)  // more than a cold view's pools take
      ask.pools = {{"nodes", A(kWidth) * kHeight * 16}, {"tail32", 60'000}, {"tail128", 60'000}, {"tail512", 20'000}, {"lists", A(kWidth) * kHeight}};
    [&] {
      ASSERT_NO_FATAL_FAILURE(instantiate_frame(d, reg, pl, shutter_frame(meshes, s, kWidth, kHeight), meshes, store, ask, f));
      ASSERT_EQ(f.ran().contains(s.glass || s.edges || s.beside || s.cards || s.shapes || s.covered_shape || s.deep ? "shutter.lookup" : "shutter.lookup.opaque"), two_views && !s.dims);
      ASSERT_NO_FATAL_FAILURE(run(d, nullptr, f, out));
    }();
    EXPECT_EQ(out.size(), std::size_t(kWidth) * kHeight * 4);
    out.resize(std::size_t(kWidth) * kHeight * 4);
    return out;
  }
};
double rms(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
  double sum = 0;
  for (std::size_t i = 0; i < a.size(); ++i) sum += (double(a[i]) - b[i]) * (double(a[i]) - b[i]);
  return std::sqrt(sum / double(a.size()));
}

TEST(ShutterGpu, DISABLED_EachPipeline) {
  PLD_GPU_OPEN(dev, tk::options());
  const auto reg = registry(false, true, false, 64, true);
  for (const char* id : {"shutter.lookup", "shutter.lookup.opaque"})
    for (const auto& p : reg->implementation(kShutter, id)->exec.pipelines)
      std::visit([&](const auto& d) {
        std::printf("%s %s\n", id, d.label.c_str()), std::fflush(stdout);
        if constexpr (std::is_same_v<std::decay_t<decltype(d)>, gpu::ComputePipelineDesc>) dev->computePipeline(d);
        else dev->renderPipeline(d);
      }, p);
}

TEST(ShutterGpu, DISABLED_Black) {
  PLD_GPU_OPEN(dev, tk::options());
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  for (int k = 0; k < 64; ++k) {
    const auto got = draw({.steps = 64, .only = k, .ortho = true, .air = 2});
    for (std::size_t i = 0; i < got.size(); i += 4)
      if (!got[i] && !got[i + 1] && !got[i + 2]) std::printf("black: step %d at %zu,%zu\n", k, i / 4 % kWidth, i / 4 / kWidth);
  }
}
TEST(ShutterGpu, WhatStandsStillIsAsInAFrameOfOneStep) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer plain(*dev, meshes), tiled(*dev, meshes, 64, true);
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
    for (const Shutter& s : {Shutter{.glass = true}, {.display = true, .glass = true}, {.glass = true, .display_glass = true}, {.cards = true}, {.glass = true, .cards = true}, {.shapes = true}}) {
      SCOPED_TRACE(::testing::Message() << "overlay " << overlay << " display " << s.display << " glass " << s.glass << s.display_glass << " cards " << s.cards << " shapes " << s.shapes);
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

TEST(ShutterGpu, AStillSceneUnderALightThatDimsIsOneViewUnderItsMean) {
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

// Eight steps in the middle of their parts are nearer a long exposure than two views where things move evenly and hide
// little, as in the last few; the views stand a sixteenth of the shutter beside the middle of their halves.
TEST(ShutterGpu, WhatMovesIsAboutAsNearALongExposureAsEightSteps) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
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
    EXPECT_LT(ours, 1.3 * steps);  // where it is close too: the cube never before the wall
    EXPECT_GT(steps, .25);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// What lies in the air is seen before each surface where that is at an instant, and goes by at its own pace.
TEST(ShutterGpu, TheAirIsWhereItIsAtEachInstant) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
  for (const Shutter& s : {Shutter{.air = 1}, {.air = 2}, {.way = 2, .display = true, .air = 2}, {.pan = true, .air = 1}, {.pan = true, .air = 2, .shown_air = true}, {.overlay = true, .air = 2},
                           {.glass = true, .air = 1}, {.glass = true, .air = 2}, {.way = 2, .pan = true, .glass = true, .display_glass = true, .air = 2, .shown_air = true}, {.ortho = true, .air = 2}}) {
    SCOPED_TRACE(::testing::Message() << "display " << s.display << " way " << s.way << " pan " << s.pan << " overlay " << s.overlay << " glass " << s.glass << s.display_glass
                                      << " ortho " << s.ortho << " air " << s.air << s.shown_air);
    const auto measured = [&](const Shutter& of) {
      Shutter many = of;
      many.steps = 64;
      const auto two = draw(of, true), eight = draw(of), exposure = draw(many);
      if (const char* to = std::getenv("PLD_AIR_OUT"); to && of.air)
        for (const auto& [what, bytes] : {std::pair{"two", &two}, {"eight", &eight}, {"exposure", &exposure}}) {
          const std::string file = std::string(to) + "/shutter-" + std::to_string(s.way) + std::to_string(s.pan) + std::to_string(s.glass) + std::to_string(s.overlay) + std::to_string(s.ortho) + std::to_string(s.air) + "." + what + ".ppm";
          if (FILE* f = std::fopen(file.c_str(), "wb")) {
            std::fprintf(f, "P6 %u %u 255\n", kWidth, kHeight);
            for (std::size_t i = 0; i < bytes->size(); i += 4) std::fwrite(bytes->data() + i, 1, 3, f);
            std::fclose(f);
          }
        }
      return std::array{rms(two, exposure), rms(eight, exposure)};
    };
    Shutter clear = s;
    clear.air = 0;
    const auto [ours, steps] = measured(s);
    const auto [bare, bare_steps] = measured(clear);
    std::printf("[shutter] air: rms from 64 steps: two views %.3f, eight steps %.3f; without the air %.3f, %.3f\n", ours, steps, bare, bare_steps);
    EXPECT_LE(ours, 1.1 * bare + .15);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Each step's overlay lies over that step's own part of the light: where nothing else moves the picture is that of eight
// plain steps, samples and all, and where something does it is about as near a long exposure under the same eight overlays, or nearer.
TEST(ShutterGpu, AnOverlayThatChangesLiesOverItsOwnPartOfTheShutter) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer plain(*dev, meshes), tiled(*dev, meshes, 64, true);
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
    if (s.steps == 8) EXPECT_LT(ours, 1.1 * steps);  // the exposure has eight overlays
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// Where something solid creeps past a pane, its edge has no light that is neither its own nor the pane's beside it: no
// bright rim over a dark pane on a bright ground, no dark line in a bright pane.
TEST(ShutterGpu, TheEdgeOfASolidThingBeforeGlassHasNoRim) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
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
    EXPECT_LE(ours, 20);
    EXPECT_LT(rms(two, exposure), .6);
  }
  // The still box before the pane, in tiles where nothing moves: as in a frame of one step, whatever the overlay.
  for (Shutter s : {Shutter{.overlay = true, .edges = true}, {.moving_overlay = true, .edges = true}}) {
    const auto two = draw(s, true), like = s.overlay ? [&] { s.only = 2; return draw(s); }() : draw(s);
    std::size_t differ = 0;
    std::set<std::uint8_t> values;
    for (U y = 80; y < 112; ++y)
      for (U x = 0; x < kWidth / 2 * 4; ++x) {
        const std::size_t i = std::size_t(y) * kWidth * 4 + x;
        differ += std::abs(int(two[i]) - like[i]) > 1;
        values.insert(like[i]);
      }
    std::printf("[shutter] still edges before a pane: %zu values differ by more than one code, of %zu kinds\n", differ, values.size());
    EXPECT_EQ(differ, 0u);
    EXPECT_GT(values.size(), 8u);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// What was behind a pane when a view was drawn, and is beside it by now, has none of the pane's colour: not where bars had
// hidden it in the view either, nor under an overlay for each step.
TEST(ShutterGpu, WhatComesOutFromBehindAPaneLeavesItsColour) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes);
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
    EXPECT_LT(ours, 1.3);
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

TEST(ShutterGpu, WhatBothViewsHideIsFoundUnderWhatHidesIt) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer draw(*dev, meshes), bare(*dev, meshes, 64, false, false);
  const Shutter empty{.way = 2, .turn = 0};
  for (const Shutter& s : {Shutter{.way = 2, .turn = 0, .covered = true}, {.way = 2, .turn = 0, .covered_shape = true}}) {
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

// Tiles that are given more motions than there is room for take them again: another picture, perhaps, but always the same.
TEST(ShutterGpu, WhatATileKeepsDoesNotDependOnTiming) {
  PLD_GPU_OPEN(dev, tk::options());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "registered for VulkanCore alone";
  const Meshes meshes;
  Drawer full(*dev, meshes, 1);
  const Shutter s{.way = 2, .pan = true};
  const auto first = full(s, true);
  for (int k = 0; k < 4; ++k) EXPECT_EQ(full(s, true), first);
  Drawer draw(*dev, meshes);
  EXPECT_LT(rms(draw(s, true), first), 1.);
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::view3d::raster_test
