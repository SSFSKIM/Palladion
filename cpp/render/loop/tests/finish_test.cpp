// The finish without a GPU: what is added to a frame's graph, the spread's design, the reference's two ways to spread light, and
// the grain at every size of the picture.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>

#include "finish_world.h"

namespace palladion::render::loop {
namespace {

using namespace graph;
using U = std::uint32_t;

TEST(Finish, AFrameThatAsksForNoneHasNoNodeOfIt) {
  const auto registry = test::finish_registry({}, false);
  const auto nodes = [&](const Finish& f, bool fixed, bool effect, bool above_white = false) {
    GraphBuilder b(*registry);
    const std::array<float, 2> size{64, 64};
    const NodeRef light = b.add("engine.composite", {Value::f32s(std::array<float, 3>{}), Value::f32s(size), Value::u32(0)}, {{Input::absent()}, {Input::absent()}});
    std::optional<NodeRef> overlay, source;
    if (fixed) overlay = b.add("engine.overlay2d", {Value::of(ir::Hash{}), Value::f32s(size), Value::f32s(std::array<float, 2>{})});
    if (f.spreads()) source = add_finish_source(b, light, f);
    const NodeRef shown = add_finish(b, light, source, overlay, f, {.above_white = above_white}, effect ? [](NodeRef x) { return x; } : std::function<NodeRef(NodeRef)>{});
    b.picture(shown);
    b.root(RootKind::Output, b.add(output_kind_id(OutputKind::Rgba8), {}, {{Input::of(shown)}}));
    const BuildResult built = b.build();
    EXPECT_TRUE(built.graph) << (built.errors.empty() ? "" : built.errors[0].to_string());
    int n = 0;
    for (const Node& node : built.graph->nodes()) n += node.kind->id == kFinish;
    return n;
  };
  EXPECT_EQ(nodes({}, false, false), 0);
  EXPECT_EQ(nodes({}, false, true), 0);
  EXPECT_EQ(nodes({}, false, false, true), 1);
  EXPECT_EQ(nodes({}, true, false), 1);  // what is fixed to the frame is always the last thing over it
  Finish f;
  f.bloom = 0.1f;
  EXPECT_EQ(nodes(f, false, false), 1);
  EXPECT_EQ(nodes(f, false, true), 2);
  f = {};
  f.grain = 0.01f;
  EXPECT_EQ(nodes(f, true, true), 1);
}

TEST(Finish, ASpreadWithoutItsSmallPictureIsRefusedByName) {
  // A picture whose form has none, and no node that makes it.
  const auto registry = test::finish_registry({}, false);
  GraphBuilder b(*registry);
  const std::array<float, 2> size{64, 64};
  Finish f;
  f.bloom = 0.1f;
  const NodeRef light = b.add("engine.composite", {Value::f32s(std::array<float, 3>{}), Value::f32s(size), Value::u32(0)}, {{Input::absent()}, {Input::absent()}});
  const NodeRef shown = add_finish(b, light, std::nullopt, std::nullopt, f, {});
  b.picture(shown);
  b.root(RootKind::Output, b.add(output_kind_id(OutputKind::Rgba8), {}, {{Input::of(shown)}}));
  const BuildResult built = b.build();
  ASSERT_TRUE(built.graph);
  std::string why;
  const auto preset = resolve_preset(*builtin_preset("preview", *registry), *registry, gpu::DeviceClass::VulkanCore, {}, &why);
  ASSERT_TRUE(preset) << why;
  std::string said;
  try {
    said = lower(canonical(*built.graph).shape, *preset, *registry).error;
  } catch (const std::exception& e) {
    said = e.what();
  }
  EXPECT_NE(said.find("small picture"), std::string::npos) << said;
}

TEST(Finish, EverySpreadHasAllOfItsLightAndItsWidth) {
  for (const U height : {97u, 360u, 540u, 720u, 971u, 972u, 1080u, 1440u, 1943u, 1944u, 2160u, 4320u}) {
    const abi::SpreadBlock d = design_spread(height * 16 / 9, height, 1, 1);
    const double unit = std::pow(height / 1080.0 / d.cell, 2), splat = (d.cell == 2 ? 4 : 1) * 5.0 / 12;
    const auto check = [&](const abi::SpreadKernel& k, int channel, double width, double have, double cell) {
      ASSERT_LE(k.reach, abi::kSpreadReach);
      double sum = 0, var = 0;
      for (int i = -int(k.reach); i <= int(k.reach); ++i) sum += k.at[std::abs(i)][channel], var += i * i * k.at[std::abs(i)][channel];
      EXPECT_NEAR(sum, 1, 1e-6) << height;
      const double want = width * width * unit, got = var * cell * cell + have + cell * cell * 5 / 12;
      // Under some 700 lines the narrowest widths are finer than the cells can hold, and stay wider.
      if (height >= 720) EXPECT_NEAR(std::sqrt(got / want), 1, 0.03) << height << " lines, " << width << " px";
    };
    check(d.narrow, 0, kBloomWidths[0].width, splat, 1);
    check(d.narrow, 1, kHalationWidths[0].width, splat, 1);
    check(d.middle, 0, kBloomWidths[1].width, splat + 3.75, 4);
    check(d.middle, 1, kHalationWidths[1].width, splat + 3.75, 4);
    check(d.wide, 0, kBloomWidths[2].width, splat + 63.75, 16);
  }
}

TEST(Finish, APixelReadsTheGlowWhereItLies) {
  for (const U px : {2u, 4u, 8u, 16u}) {
    const auto reads = design_glow_read(px);
    double width = 0, sum = 0;
    for (U i = 0; i < px; ++i) {
      const auto& r = reads[i];
      const double from = 0.5 + abi::kGlowPad + 1.0 / 2048, at = (i + 0.5) / px - 0.5;
      // A read between two cells takes from both.
      double place = 0, square = 0;
      for (const auto& [x, w] : {std::pair{r[0] - from, 1.0 - r[2]}, std::pair{r[1] - from, double(r[2])}}) {
        const double k = std::floor(x + 1e-6), f = x - k;
        EXPECT_NEAR(256 * f, std::round(256 * f), 1e-3);
        place += w * (k + f), square += w * ((1 - f) * (k - at) * (k - at) + f * (k + 1 - at) * (k + 1 - at));
      }
      EXPECT_NEAR(place, at, 1e-6);
      EXPECT_NEAR(square, 5.0 / 12, 4e-3);
      width = std::max(width, std::abs(square - 5.0 / 12)), sum += square;
    }
    std::printf("[finish] cells of %u px: the read's square width is off by %.1e at most\n", px, width);
  }
}

TEST(Finish, TheGridsSpreadLightAsItsDefinitionDoes) {
  // Lights inside and at the edges, over a faint field.
  const U width = 480, height = 1080;
  std::vector<reference::Glowing> px(std::size_t(width) * height, {0.02, 0.03, 0.05, 0});
  const auto lamp = [&](double x, double y, double r, reference::Glowing v) {
    for (U j = 0; j < height; ++j)
      for (U i = 0; i < width; ++i)
        if (std::hypot(i + 0.5 - x, j + 0.5 - y) < r) px[std::size_t(j) * width + i] = v;
  };
  lamp(200, 300, 12, {20, 12, 6, 19});
  lamp(3, 700, 9, {8, 9, 12, 11});
  lamp(400.5, 900.5, 1, {70, 70, 60, 69});
  const reference::Light exact = reference::glow_defined(width, height, px, 0.28, 0.16);
  const reference::Light grids = reference::glow_gridded(width, height, reference::records_of(width, height, px), 0.28, 0.16);
  double most = 0, at_most = 0;
  for (std::size_t i = 0; i < exact.px.size(); ++i)
    for (std::size_t c = 0; c < 3; ++c) {
      const double d = std::abs(reference::encode(std::min(exact.px[i][c], 1.0)) - reference::encode(std::min(grids.px[i][c], 1.0))) * 255;
      if (d > most) most = d, at_most = double(i);
    }
  std::printf("[finish] the grids against the definition: %.2f of 255 at most (at %d, %d)\n", most, int(at_most) % int(width), int(at_most) / int(width));
  EXPECT_LE(most, 4.0);
}

// The frame's border gets nothing back of the glow of a lamp that stands beside it: over black it falls all the way out.
TEST(Finish, ALampsGlowFallsToTheFramesBorder) {
  const U width = 480, height = 540;
  std::vector<reference::Glowing> px(std::size_t(width) * height, reference::Glowing{});
  for (U y = 268; y < 272; ++y)
    for (U x = 60; x < 64; ++x) px[std::size_t(y) * width + x] = {900, 900, 900, 899};
  const reference::Light glow = reference::glow_gridded(width, height, reference::records_of(width, height, px), 1, 1);
  for (U x = 1; x < 60; ++x) EXPECT_GE(glow.at(x, 270)[0], .995 * glow.at(x - 1, 270)[0]) << x;
}

// Of a preview too, whose narrow glow is finer than the grids can carry.
TEST(Finish, AnEvenPictureStaysEvenToItsBorder) {
  for (const U height : {180u, 320u, 540u}) {
    const U width = height;
    const std::vector<reference::Glowing> px(std::size_t(width) * height, reference::Glowing{1, 1, 1, 1});
    const reference::Light glow = reference::glow_gridded(width, height, reference::records_of(width, height, px), 1, 0);
    double least = 2, most = 0;
    for (const auto& v : glow.px) least = std::min(least, v[0]), most = std::max(most, v[0]);
    std::printf("[finish] even light at %u lines: %.3f to %.3f\n", height, least, most);
    EXPECT_GE(least, .96) << height;
    EXPECT_LE(most, 1.02) << height;
  }
}

TEST(Finish, GrainIsAlikeAtEverySizeOfThePicture) {
  // The mean over what a pixel of 1080 lines covers, or the picture itself where it is smaller.
  const auto at = [](U height) {
    double sum = 0, square = 0, beside = 0;
    const U n = 240;
    std::vector<double> v(std::size_t(n) * n);
    const double tall = height / 1080.0;
    const U by = U(std::max(std::lround(tall), 1L));
    for (U y = 0; y < n; ++y)
      for (U x = 0; x < n; ++x) {
        double m = 0;
        for (U j = 0; j < by; ++j)
          for (U i = 0; i < by; ++i) m += reference::grain(x * by + i, y * by + j, height, 42)[1] / (by * by);
        v[std::size_t(y) * n + x] = m, sum += m, square += m * m;
      }
    for (U y = 0; y < n; ++y)
      for (U x = 1; x < n; ++x) beside += v[std::size_t(y) * n + x] * v[std::size_t(y) * n + x - 1];
    const double mean = sum / (n * n), var = square / (n * n) - mean * mean;
    std::printf("[finish] grain at %u lines, seen at 1080: mean %.4f, deviation %.3f, beside its neighbour %.3f\n", height, mean, std::sqrt(var), (beside / (n * (n - 1)) - mean * mean) / var);
    return std::sqrt(var);
  };
  const double film = at(1080);
  EXPECT_NEAR(at(2160) / film, 1, 0.15);
  EXPECT_NEAR(at(3240) / film, 1, 0.2);
  at(540);
  // Another frame's is another.
  EXPECT_NE(finish_seed(0), finish_seed(1));
  double both = 0, one = 0;
  for (U i = 0; i < 4096; ++i) {
    const double a = reference::grain(i % 64, i / 64, 1080, finish_seed(0))[0], b = reference::grain(i % 64, i / 64, 1080, finish_seed(1))[0];
    both += a * b, one += a * a;
  }
  EXPECT_LT(std::abs(both / one), 0.15);
}

}  // namespace
}  // namespace palladion::render::loop
